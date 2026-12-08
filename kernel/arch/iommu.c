// SPDX-License-Identifier: GPL-3.0-only
/* iommu.c - IOMMU de Intel (VT-d) y de AMD (AMD-Vi): informe y modo vigilante (D632). Ver iommu.h.
 *
 * Referencias (solo para los formatos, el código es propio): Intel Virtualization Technology for Directed
 * I/O, Architecture Specification (rev. 3.x/4.x: DMAR, registros, tablas raíz y de contexto, tablas de
 * segundo nivel, registros de fallos); AMD I/O Virtualization Technology (IOMMU) Specification (48882:
 * IVRS, tabla de dispositivos, registro de eventos, tablas de páginas).
 *
 * Todo corre en la CPU 0 (modelo maestro/esclavo, D164). Las tablas (raíz, contexto, páginas, tabla de
 * dispositivos de AMD) se piden en memoria baja (memfisica_alocar: la dirección física sirve de puntero)
 * y no se liberan nunca: con la traducción encendida, liberarlas dejaría a las unidades leyendo basura. */
#include "iommu.h"
#include "console.h"
#include "info_hardware.h"
#include "memoria.h"
#include "paginacao.h"
#include "bootinfo.h"
#include "pci.h"
#include "processo.h"
#include "relogio.h"
#include "vfs.h"
#include "permisos.h"
#include "texto.h"
#include "cpu.h"

#define CONF "/sistema/conf/iommu.conf"
#define PAG  4096u
#define M2   0x200000ull

/* ------------------------------------------------------------ tablas ACPI copiadas antes de la paginación */

#define TAB_MAX 16384u
static uint8_t  dmar[TAB_MAX], ivrs[TAB_MAX];
static uint32_t dmar_n, ivrs_n;

static uint32_t copiar_tabela(const char *sig, uint8_t *dest)
{
    const info_acpi_t *a = hw_acpi();
    if (!a || !a->achou) return 0;
    for (uint32_t i = 0; i < a->qtd; i++) {
        if (memcmp(a->tabela[i].assinatura, sig, 4) != 0) continue;
        const uint8_t *t = (const uint8_t *)a->tabela[i].endereco;
        uint32_t n = a->tabela[i].tamanho;
        if (!t || n < 48) return 0;
        if (n > TAB_MAX) n = TAB_MAX;   /* lo que no cabe se ignora (con 16 KB caben de sobra) */
        memcpy(dest, t, n);
        return n;
    }
    return 0;
}

void iommu_capturar(void)
{
    dmar_n = copiar_tabela("DMAR", dmar);
    ivrs_n = copiar_tabela("IVRS", ivrs);
}

static inline uint16_t le16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
static inline uint64_t le64(const uint8_t *p) { return (uint64_t)le32(p) | ((uint64_t)le32(p + 4) << 32); }

/* ------------------------------------------------------------ configuración */

enum { MODO_NO, MODO_INFORMAR, MODO_VIGILAR };
static int  modo = MODO_INFORMAR;
static bool cfg_graficos, cfg_prueba = true;

static void ler_conf(void)
{
    uint8_t *d = NULL;
    uint32_t n = 0;
    if (vfs_ler_inteiro(CONF, &d, &n) < 0 || !d) return;
    uint32_t i = 0;
    while (i < n) {
        while (i < n && (d[i] == ' ' || d[i] == '\t' || d[i] == '\r' || d[i] == '\n')) i++;
        if (i >= n) break;
        if (d[i] == '#') { while (i < n && d[i] != '\n') i++; continue; }
        char k[16], v[16];
        int a = 0;
        while (i < n && d[i] != ' ' && d[i] != '\t' && d[i] != '=' && d[i] != '\n' && d[i] != '\r') { if (a < 15) k[a++] = (char)d[i]; i++; }
        k[a] = 0;
        while (i < n && (d[i] == ' ' || d[i] == '\t' || d[i] == '=')) i++;
        a = 0;
        while (i < n && d[i] != ' ' && d[i] != '\t' && d[i] != '\n' && d[i] != '\r' && d[i] != '#') { if (a < 15) v[a++] = (char)d[i]; i++; }
        v[a] = 0;
        while (i < n && d[i] != '\n') i++;
        bool si = txt_compara(v, "si") == 0 || txt_compara(v, "sí") == 0 || txt_compara(v, "1") == 0;
        if (txt_compara(k, "modo") == 0) {
            if (txt_compara(v, "no") == 0) modo = MODO_NO;
            else if (txt_compara(v, "vigilar") == 0) modo = MODO_VIGILAR;
            else if (txt_compara(v, "informar") == 0) modo = MODO_INFORMAR;
            else klog("[IOMMU] %s: modo «%s» desconocido (no, informar o vigilar): se queda en informar\n", CONF, v);
        } else if (txt_compara(k, "graficos") == 0) cfg_graficos = si;
        else if (txt_compara(k, "prueba") == 0) cfg_prueba = si;
        else if (k[0]) klog("[IOMMU] %s: clave «%s» desconocida\n", CONF, k);
    }
    kfree(d);
}

/* ------------------------------------------------------------ tiempo y caché */

static inline uint64_t tsc(void)
{
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

/* Espera a que cond(ctx) sea verdad, como mucho "ms" milisegundos (con el TSC; sin medida, por vueltas). */
static bool esperar(bool (*cond)(void *), void *ctx, uint32_t ms)
{
    uint32_t khz = hw_tsc_khz();
    uint64_t fim = tsc() + (uint64_t)(khz ? khz : 1000000u) * ms;
    for (uint32_t vueltas = 0;; vueltas++) {
        if (cond(ctx)) return true;
        if (tsc() > fim || (!khz && vueltas > 100000000u)) return cond(ctx);
        __asm__ volatile("pause");
    }
}

static void vaciar_caches(void) { __asm__ volatile("wbinvd" ::: "memory"); }

static uint8_t *pagina_nova(void)
{
    uint32_t p = memfisica_alocar();
    if (p) memset((void *)p, 0, PAG);
    return (uint8_t *)p;
}

/* ------------------------------------------------------------ el mapa identidad */

/* Zonas que pueden ser destino de un DMA legítimo: todo el E820 (RAM y reservado: el firmware y la memoria
 * robada de la gráfica están ahí), las zonas que el ACPI reserva para dispositivos (RMRR, IVMD) y el primer MB. */
#define ZONAS_MAX (MAPA_MAX + 32)
typedef struct { uint64_t ini, fim; } zona_t;   /* [ini, fim) */
static zona_t zonas[ZONAS_MAX];
static int    n_zonas;

static void zona_mais(uint64_t ini, uint64_t fim)
{
    if (fim <= ini || n_zonas >= ZONAS_MAX) return;
    zonas[n_zonas].ini = ini & ~(M2 - 1);
    zonas[n_zonas].fim = (fim + M2 - 1) & ~(M2 - 1);
    n_zonas++;
}

static void zonas_do_e820(void)
{
    n_zonas = 0;
    zona_mais(0, 0x100000);
    for (uint32_t i = 0; i < info_boot.mapa_qtd && i < MAPA_MAX; i++)
        zona_mais(mapa_memoria[i].base, mapa_memoria[i].base + mapa_memoria[i].tamanho);
}

static uint64_t zonas_topo(void)
{
    uint64_t t = 0;
    for (int i = 0; i < n_zonas; i++) if (zonas[i].fim > t) t = zonas[i].fim;
    return t;
}

/* Construye las tablas de páginas del mapa identidad en bloques de 2 MB: "niveis" (3 o 4) con hojas de 2 MB
 * en el nivel 2. Las entradas cambian entre Intel y AMD:
 *   Intel (segundo nivel): bit 0 lectura, bit 1 escritura, bit 7 página grande (hoja de 2 MB);
 *   AMD: bit 0 presente, bits 11:9 el nivel siguiente (0 = hoja), bit 61 lectura, bit 62 escritura. */
static bool amd_formato;
static uint32_t paginas_tabela;

static uint64_t entrada(uint64_t fis, int nivel_seguinte, bool folha)
{
    if (amd_formato)
        return fis | 1ull | ((uint64_t)(folha ? 0 : nivel_seguinte) << 9) | (1ull << 61) | (1ull << 62);
    return fis | 3ull | (folha ? (1ull << 7) : 0);
}

static uint8_t *identidade_construir(int niveis)
{
    uint8_t *topo = pagina_nova();
    if (!topo) return NULL;
    paginas_tabela = 1;
    for (int z = 0; z < n_zonas; z++) {
        for (uint64_t a = zonas[z].ini; a < zonas[z].fim; a += M2) {
            uint8_t *t = topo;
            for (int nivel = niveis; nivel > 2; nivel--) {
                uint32_t idx = (uint32_t)(a >> (12 + 9 * (nivel - 1))) & 511u;
                uint64_t *e = (uint64_t *)t + idx;
                if (!(*e & 1)) {
                    uint8_t *nova = pagina_nova();
                    if (!nova) return NULL;
                    paginas_tabela++;
                    *e = entrada((uint32_t)nova, nivel - 1, false);
                }
                t = (uint8_t *)(uint32_t)(*e & 0x000FFFFFFFFFF000ull);
            }
            uint64_t *e = (uint64_t *)t + ((uint32_t)(a >> 21) & 511u);
            *e = entrada(a, 0, true);
        }
    }
    return topo;
}

/* ------------------------------------------------------------ estado común */

typedef struct {
    int      tipo;           /* IOMMU_INTEL o IOMMU_AMD */
    uint64_t base;           /* registros (MMIO) */
    volatile uint8_t *r;     /* mapeados sin caché */
    bool     ligada;         /* la encendió SaguiOS */
    bool     do_firmware;    /* ya estaba encendida al arrancar: no se toca */
    bool     so_graficos;    /* Intel: solo cubre la gráfica integrada */
    /* Intel */
    uint64_t cap, ecap;
    uint32_t gcmd;           /* bits persistentes de GCMD (TE, QIE, IRE, CFI) */
    uint32_t fro, nfr, iro;
    /* AMD */
    uint16_t devid;
    uint8_t *evlog;
    uint32_t ev_cab;
} unidade_t;

#define UNID_MAX 8
static unidade_t unid[UNID_MAX];
static int       n_unid;
static uint32_t  n_fallos;
static bool      vigiando;

int      iommu_tipo(void)      { return n_unid ? unid[0].tipo : IOMMU_NENHUM; }
int      iommu_unidades(void)  { return n_unid; }
bool     iommu_vigilando(void) { return vigiando; }
uint32_t iommu_fallos(void)    { return n_fallos; }

static inline uint32_t r32(unidade_t *u, uint32_t o)              { return *(volatile uint32_t *)(u->r + o); }
static inline void     w32(unidade_t *u, uint32_t o, uint32_t v)  { *(volatile uint32_t *)(u->r + o) = v; }
static inline uint64_t r64(unidade_t *u, uint32_t o)              { uint32_t lo = r32(u, o); return ((uint64_t)r32(u, o + 4) << 32) | lo; }
static inline void     w64(unidade_t *u, uint32_t o, uint64_t v)  { w32(u, o, (uint32_t)v); w32(u, o + 4, (uint32_t)(v >> 32)); }

static const char *bdf(uint16_t id)
{
    static char b[4][12];
    static int k;
    char *s = b[k++ & 3];
    snformatar(s, 12, "%02x:%02x.%x", id >> 8, (id >> 3) & 31, id & 7);
    return s;
}

/* El bus más alto que hay que cubrir (los dispositivos enumerados y lo que digan las tablas). */
static uint32_t bus_max;
static void ver_bus(uint32_t b) { if (b > bus_max && b < 256) bus_max = b; }

static void buses_pci(void)
{
    static pci_disp_t v[256];
    int n = pci_listar(v, 256);
    for (int i = 0; i < n; i++) ver_bus(v[i].barramento);
}

/* ============================================================ Intel VT-d */

#define VTD_VER    0x00
#define VTD_CAP    0x08
#define VTD_ECAP   0x10
#define VTD_GCMD   0x18
#define VTD_GSTS   0x1C
#define VTD_RTADDR 0x20
#define VTD_CCMD   0x28
#define VTD_FSTS   0x34
#define VTD_FECTL  0x38
#define GS_TES   (1u << 31)
#define GS_RTPS  (1u << 30)
#define GS_WBFS  (1u << 27)
#define GC_TE    (1u << 31)
#define GC_SRTP  (1u << 30)
#define GC_WBF   (1u << 27)

static const char *escopo_tipo(uint8_t t)
{
    switch (t) {
    case 1: return "dispositivo";
    case 2: return "puente";
    case 3: return "IOAPIC";
    case 4: return "HPET";
    case 5: return "ACPI";
    default: return "?";
    }
}

/* Recorre los «device scope» de una estructura: apunta los buses y, si "texto", los describe. Devuelve
 * cuántos hay y, en "so_gfx", si el único es el 00:02.0 (la gráfica integrada). */
static int escopos(const uint8_t *p, const uint8_t *fim, char *texto, uint32_t max, bool *so_gfx)
{
    int n = 0;
    uint32_t usado = 0;
    bool gfx = false;
    if (texto && max) texto[0] = 0;
    while (p + 6 <= fim) {
        uint8_t t = p[0], len = p[1];
        if (len < 6 || p + len > fim) break;
        uint8_t bus = p[5];
        ver_bus(bus);
        uint8_t dev = len >= 8 ? p[6] : 0, fn = len >= 8 ? p[7] : 0;
        if (t == 1 && bus == 0 && dev == 2 && fn == 0) gfx = true;
        if (texto && usado + 32 < max)
            usado += (uint32_t)snformatar(texto + usado, max - usado, "%s%s %02x:%02x.%x", n ? ", " : "", escopo_tipo(t), bus, dev, fn);
        n++;
        p += len;
    }
    if (so_gfx) *so_gfx = gfx && n == 1;
    return n;
}

static void vtd_informar(unidade_t *u, uint8_t flags, const uint8_t *esc, const uint8_t *fim)
{
    uint32_t ver = r32(u, VTD_VER), gsts = r32(u, VTD_GSTS);
    u->cap = r64(u, VTD_CAP);
    u->ecap = r64(u, VTD_ECAP);
    u->fro = (uint32_t)((u->cap >> 24) & 0x3FF) * 16u;
    u->nfr = (uint32_t)((u->cap >> 40) & 0xFF) + 1u;
    u->iro = (uint32_t)((u->ecap >> 8) & 0x3FF) * 16u;
    uint32_t sagaw = (uint32_t)(u->cap >> 8) & 0x1F, mgaw = (uint32_t)((u->cap >> 16) & 0x3F) + 1, sllps = (uint32_t)(u->cap >> 34) & 0xF;
    char txt[200];
    int ne = escopos(esc, fim, txt, sizeof txt, &u->so_graficos);
    u->do_firmware = (gsts & GS_TES) != 0;
    klog("[IOMMU] VT-d %u.%u en %x%08x: niveles %s%s%s, direcciones de %u bits, paginas grandes%s%s, %u registros de fallos, "
         "coherente %s, remapeo de interrupciones %s, cola de invalidacion %s, paso directo %s; traduccion %s\n",
         (ver >> 4) & 0xF, ver & 0xF, (uint32_t)(u->base >> 32), (uint32_t)u->base,
         (sagaw & 2) ? "3" : "", (sagaw & 6) == 6 ? "/" : "", (sagaw & 4) ? "4" : "", mgaw,
         (sllps & 1) ? " 2M" : "", (sllps & 2) ? " 1G" : (sllps ? "" : " ninguna"), u->nfr,
         (u->ecap & 1) ? "si" : "no", (u->ecap & 8) ? "si" : "no", (u->ecap & 2) ? "si" : "no", (u->ecap & 64) ? "si" : "no",
         u->do_firmware ? "ENCENDIDA por el firmware" : "apagada");
    klog("[IOMMU]   cubre: %s%s%s\n", (flags & 1) ? "todo lo demas del segmento (INCLUDE_PCI_ALL)" : "",
         (flags & 1) && ne ? "; " : "", ne ? txt : ((flags & 1) ? "" : "(nada)"));
}

static void dmar_ler(void)
{
    if (!dmar_n) return;
    klog("[IOMMU] tabla DMAR (%u bytes): direcciones de %u bits, banderas %02x (%s%s)\n", dmar_n, dmar[36] + 1, dmar[37],
         (dmar[37] & 1) ? "remapeo de interrupciones; " : "", (dmar[37] & 4) ? "protege el DMA del firmware" : "sin proteccion del DMA del firmware");
    uint32_t o = 48;
    while (o + 4 <= dmar_n) {
        const uint8_t *s = dmar + o;
        uint16_t tipo = le16(s), len = le16(s + 2);
        if (len < 4 || o + len > dmar_n) break;
        if (tipo == 0 && len >= 16 && n_unid < UNID_MAX) {   /* DRHD */
            unidade_t *u = &unid[n_unid];
            memset(u, 0, sizeof *u);
            u->tipo = IOMMU_INTEL;
            u->base = le64(s + 8);
            u->r = (volatile uint8_t *)janela_mapear_tipo(u->base, PAG, PG_PCD | PG_PWT);
            if (!u->r) klog("[IOMMU] VT-d en %x%08x: no se pudo mapear\n", (uint32_t)(u->base >> 32), (uint32_t)u->base);
            else { n_unid++; vtd_informar(u, s[4], s + 16, s + len); }
        } else if (tipo == 1 && len >= 24) {   /* RMRR */
            uint64_t ini = le64(s + 8), fim = le64(s + 16) + 1;
            char txt[200];
            escopos(s + 24, s + len, txt, sizeof txt, NULL);
            klog("[IOMMU]   zona reservada (RMRR) %x%08x-%x%08x para %s\n", (uint32_t)(ini >> 32), (uint32_t)ini,
                 (uint32_t)((fim - 1) >> 32), (uint32_t)(fim - 1), txt);
            zona_mais(ini, fim);
        } else if (tipo == 2) klog("[IOMMU]   ATSR (servicios de traduccion de los puertos raiz)\n");
        o += len;
    }
}

static bool vtd_gsts_bit(void *c) { unidade_t *u = c; return (r32(u, VTD_GSTS) & u->gcmd) == u->gcmd; }
static uint32_t gsts_espera;
static bool vtd_gsts(void *c) { unidade_t *u = c; return (r32(u, VTD_GSTS) & gsts_espera) == gsts_espera; }
static bool vtd_wbf(void *c) { unidade_t *u = c; return !(r32(u, VTD_GSTS) & GS_WBFS); }
static bool vtd_ccmd(void *c) { unidade_t *u = c; return !(r32(u, VTD_CCMD + 4) & (1u << 31)); }
static bool vtd_iotlb(void *c) { unidade_t *u = c; return !(r32(u, u->iro + 12) & (1u << 31)); }

static uint8_t *vtd_raiz;
static int      vtd_niveis;

/* La tabla raíz (256 buses) y las de contexto (256 funciones por bus) de los buses 0..bus_max: todas las
 * funciones con el mismo dominio (1) y el mapa identidad. */
static bool vtd_tabelas(uint8_t *pt)
{
    vtd_raiz = pagina_nova();
    if (!vtd_raiz) return false;
    uint64_t aw = vtd_niveis == 4 ? 2 : 1;
    for (uint32_t b = 0; b <= bus_max; b++) {
        uint8_t *ctx = pagina_nova();
        if (!ctx) return false;
        for (int f = 0; f < 256; f++) {
            uint64_t *e = (uint64_t *)(ctx + f * 16);
            e[0] = (uint32_t)pt | 1ull;            /* presente; TT 0: traducir con la tabla de segundo nivel */
            e[1] = aw | (1ull << 8);               /* AW; dominio 1 */
        }
        uint64_t *re = (uint64_t *)(vtd_raiz + b * 16);
        re[0] = (uint32_t)ctx | 1ull;
    }
    return true;
}

static bool vtd_ligar(unidade_t *u)
{
    w32(u, VTD_FECTL, 1u << 31);                 /* sin interrupción de fallos: se leen por sondeo */
    if (u->cap & (1ull << 4)) {                  /* RWBF: vaciar el búfer de escritura */
        w32(u, VTD_GCMD, u->gcmd | GC_WBF);
        if (!esperar(vtd_wbf, u, 100)) { klog("[IOMMU] VT-d %x: el vaciado del bufer de escritura no termina\n", (uint32_t)u->base); return false; }
    }
    w64(u, VTD_RTADDR, (uint32_t)vtd_raiz);
    w32(u, VTD_GCMD, u->gcmd | GC_SRTP);
    gsts_espera = GS_RTPS;
    if (!esperar(vtd_gsts, u, 100)) { klog("[IOMMU] VT-d %x: no acepta la tabla raiz\n", (uint32_t)u->base); return false; }
    /* invalidación global del contexto y de la IOTLB (por registros) */
    w32(u, VTD_CCMD, 0);
    w32(u, VTD_CCMD + 4, (1u << 31) | (1u << 29));
    if (!esperar(vtd_ccmd, u, 100)) { klog("[IOMMU] VT-d %x: la invalidacion del contexto no termina\n", (uint32_t)u->base); return false; }
    w32(u, u->iro + 8, 0);
    w32(u, u->iro + 12, (1u << 31) | (1u << 28) | (1u << 17) | (1u << 16));
    if (!esperar(vtd_iotlb, u, 100)) { klog("[IOMMU] VT-d %x: la invalidacion de la IOTLB no termina\n", (uint32_t)u->base); return false; }
    u->gcmd |= GC_TE;
    w32(u, VTD_GCMD, u->gcmd);
    if (!esperar(vtd_gsts_bit, u, 100)) {
        u->gcmd &= ~GC_TE;
        w32(u, VTD_GCMD, u->gcmd);
        klog("[IOMMU] VT-d %x: la traduccion no se enciende (GSTS %08x)\n", (uint32_t)u->base, r32(u, VTD_GSTS));
        return false;
    }
    return true;
}

static const char *vtd_motivo(uint32_t fr)
{
    switch (fr) {
    case 1: return "sin entrada raiz";
    case 2: return "sin entrada de contexto";
    case 3: return "contexto no valido";
    case 4: return "direccion fuera del ancho";
    case 5: return "escritura no permitida";
    case 6: return "lectura no permitida";
    case 7: return "error al leer la tabla de paginas";
    default: return "otro";
    }
}

static void vtd_fallos(unidade_t *u)
{
    uint32_t fsts = r32(u, VTD_FSTS);
    if (!(fsts & 3)) return;
    for (uint32_t i = 0; i < u->nfr; i++) {
        uint32_t o = u->fro + i * 16;
        uint32_t alto = r32(u, o + 12);
        if (!(alto & (1u << 31))) continue;
        uint64_t fi = r64(u, o) & ~0xFFFull;
        uint32_t sid = r32(u, o + 8) & 0xFFFF, fr = alto & 0xFF;
        n_fallos++;
        klog("[IOMMU] FALLO de DMA: %s %s en %x%08x (%s, motivo %u)\n", bdf((uint16_t)sid), (alto & (1u << 30)) ? "lee" : "escribe",
             (uint32_t)(fi >> 32), (uint32_t)fi, vtd_motivo(fr), fr);
        w32(u, o + 12, 1u << 31);
    }
    if (fsts & 1) { klog("[IOMMU] VT-d %x: se perdieron fallos (desbordamiento)\n", (uint32_t)u->base); w32(u, VTD_FSTS, 1); }
}

/* ============================================================ AMD-Vi */

#define AMD_DEVTAB   0x0000
#define AMD_CMDBUF   0x0008
#define AMD_EVLOG    0x0010
#define AMD_CONTROL  0x0018
#define AMD_EFR      0x0030
#define AMD_CMD_HEAD 0x2000
#define AMD_CMD_TAIL 0x2008
#define AMD_EV_HEAD  0x2010
#define AMD_EV_TAIL  0x2018
#define AMD_STATUS   0x2020
#define AMD_MMIO     0x4000u

static uint32_t amd_devid_max;
static void ver_devid(uint32_t d) { if (d > amd_devid_max && d < 0x10000) amd_devid_max = d; ver_bus(d >> 8); }

static int ivhd_entradas(const uint8_t *p, const uint8_t *fim, int *n_esp)
{
    int n = 0;
    *n_esp = 0;
    while (p < fim) {
        uint8_t t = p[0];
        uint32_t tam = t < 0x40 ? 4 : (t < 0x80 ? 8 : 0);
        if (t == 0xF0) tam = p + 22 <= fim ? 22u + p[21] : 0;
        if (!tam || p + tam > fim) break;
        if (t != 0 && t != 1) ver_devid(le16(p + 1));
        if (t == 0x42 || t == 0x43) ver_devid(le16(p + 5));
        if (t == 0x48) (*n_esp)++;
        n++;
        p += tam;
    }
    return n;
}

static void ivrs_ler(void)
{
    if (!ivrs_n) return;
    uint32_t info = le32(ivrs + 36);
    klog("[IOMMU] tabla IVRS (%u bytes): direcciones virtuales de %u bits, fisicas de %u%s\n", ivrs_n,
         (info >> 15) & 0x7F, (info >> 8) & 0x7F, (info & 1) ? ", con remapeo de interrupciones (x2APIC)" : "");
    uint32_t o = 48;
    while (o + 4 <= ivrs_n) {
        const uint8_t *s = ivrs + o;
        uint8_t tipo = s[0];
        uint16_t len = le16(s + 2);
        if (len < 4 || o + len > ivrs_n) break;
        if ((tipo == 0x10 || tipo == 0x11 || tipo == 0x40) && len >= 24) {
            uint64_t base = le64(s + 8);
            int ja = -1;
            for (int i = 0; i < n_unid; i++) if (unid[i].tipo == IOMMU_AMD && unid[i].base == base) ja = i;
            uint32_t ini = tipo == 0x10 ? 24 : 40;
            int n_esp;
            int ne = ivhd_entradas(s + ini, s + len, &n_esp);
            uint16_t devid = le16(s + 4);
            ver_devid(devid);
            if (ja < 0 && n_unid < UNID_MAX) {
                unidade_t *u = &unid[n_unid];
                memset(u, 0, sizeof *u);
                u->tipo = IOMMU_AMD;
                u->base = base;
                u->devid = devid;
                u->r = (volatile uint8_t *)janela_mapear_tipo(base, AMD_MMIO, PG_PCD | PG_PWT);
                if (!u->r) { klog("[IOMMU] AMD-Vi en %x%08x: no se pudo mapear\n", (uint32_t)(base >> 32), (uint32_t)base); o += len; continue; }
                n_unid++;
                uint64_t ctl = r64(u, AMD_CONTROL), efr = r64(u, AMD_EFR);
                u->do_firmware = (ctl & 1) != 0;
                klog("[IOMMU] AMD-Vi en %x%08x (dispositivo %s, IVHD %02x): funciones %x%08x, %d entradas de dispositivos (%d IOAPIC/HPET); traduccion %s\n",
                     (uint32_t)(base >> 32), (uint32_t)base, bdf(devid), tipo, (uint32_t)(efr >> 32), (uint32_t)efr, ne, n_esp,
                     u->do_firmware ? "ENCENDIDA por el firmware" : "apagada");
            } else if (ja >= 0)
                klog("[IOMMU]   la misma unidad tambien en un IVHD %02x (%d entradas)\n", tipo, ne);
        } else if (tipo >= 0x20 && tipo <= 0x22 && len >= 32) {   /* IVMD */
            uint64_t ini = le64(s + 16), tam = le64(s + 24);
            klog("[IOMMU]   zona reservada (IVMD %02x) %x%08x, %u KB, para %s\n", tipo, (uint32_t)(ini >> 32), (uint32_t)ini,
                 (uint32_t)(tam >> 10), tipo == 0x20 ? "todos" : bdf(le16(s + 4)));
            zona_mais(ini, ini + tam);
        }
        o += len;
    }
}

static uint8_t *amd_pt, *amd_devtab;
static uint32_t amd_devtab_pag;

static bool amd_tabelas(void)
{
    uint32_t entradas = ((amd_devid_max + 1) + 127) & ~127u;
    amd_devtab_pag = entradas / 128;
    if (amd_devtab_pag > 512) amd_devtab_pag = 512;
    uint32_t p = memfisica_alocar_seguidas(amd_devtab_pag);
    if (!p) return false;
    amd_devtab = (uint8_t *)p;
    memset(amd_devtab, 0, amd_devtab_pag * PAG);
    for (uint32_t d = 0; d < amd_devtab_pag * 128; d++) {
        uint64_t *e = (uint64_t *)(amd_devtab + d * 32);
        /* V, TV, 3 niveles, la tabla identidad, lectura y escritura; dominio 1. IV = 0: las interrupciones pasan
         * sin remapear (ni MSI ni IOAPIC cambian). */
        e[0] = 1ull | 2ull | (3ull << 9) | (uint32_t)amd_pt | (1ull << 61) | (1ull << 62);
        e[1] = 1ull;
    }
    return true;
}

static bool amd_ligar(unidade_t *u)
{
    uint8_t *cmd = pagina_nova(), *ev = pagina_nova();
    if (!cmd || !ev) return false;
    u->evlog = ev;
    u->ev_cab = 0;
    w64(u, AMD_DEVTAB, (uint32_t)amd_devtab | (amd_devtab_pag - 1));
    w64(u, AMD_CMDBUF, (uint32_t)cmd | (8ull << 56));   /* 256 órdenes */
    w64(u, AMD_EVLOG, (uint32_t)ev | (8ull << 56));     /* 256 eventos */
    w64(u, AMD_CMD_HEAD, 0); w64(u, AMD_CMD_TAIL, 0);
    w64(u, AMD_EV_HEAD, 0);  w64(u, AMD_EV_TAIL, 0);
    w32(u, AMD_STATUS, 7);                             /* borrar desbordamiento e indicadores */
    uint64_t ctl = r64(u, AMD_CONTROL);
    ctl |= (1ull << 2) | (1ull << 10) | (1ull << 12);  /* registro de eventos, coherente, búfer de órdenes */
    w64(u, AMD_CONTROL, ctl);
    ctl |= 1ull;                                       /* IommuEn */
    w64(u, AMD_CONTROL, ctl);
    if (!(r64(u, AMD_CONTROL) & 1)) { klog("[IOMMU] AMD-Vi %x: no se enciende\n", (uint32_t)u->base); return false; }
    return true;
}

static void amd_fallos(unidade_t *u)
{
    if (!u->evlog) return;
    uint32_t cauda = r32(u, AMD_EV_TAIL) & 0x7FFF0;
    while (u->ev_cab != cauda) {
        const uint32_t *e = (const uint32_t *)(u->evlog + u->ev_cab);
        uint32_t cod = e[1] >> 28;
        uint64_t addr = ((uint64_t)e[3] << 32) | e[2];
        n_fallos++;
        if (cod == 2)
            klog("[IOMMU] FALLO de DMA: %s %s en %x%08x (pagina no presente o sin permiso, banderas %03x)\n", bdf((uint16_t)e[0]),
                 (e[1] & (1u << 21)) ? "escribe" : "lee", (uint32_t)(addr >> 32), (uint32_t)addr, (e[1] >> 16) & 0xFFF);
        else
            klog("[IOMMU] evento AMD-Vi %u de %s en %x%08x (%08x %08x %08x %08x)\n", cod, bdf((uint16_t)e[0]),
                 (uint32_t)(addr >> 32), (uint32_t)addr, e[0], e[1], e[2], e[3]);
        u->ev_cab = (u->ev_cab + 16) % PAG;
        w64(u, AMD_EV_HEAD, u->ev_cab);
    }
    uint32_t st = r32(u, AMD_STATUS);
    if (st & 1) {
        klog("[IOMMU] AMD-Vi %x: se perdieron eventos (desbordamiento): se vuelve a encender el registro\n", (uint32_t)u->base);
        uint64_t ctl = r64(u, AMD_CONTROL);
        w64(u, AMD_CONTROL, ctl & ~(1ull << 2));
        w32(u, AMD_STATUS, 1);
        w64(u, AMD_CONTROL, ctl);
    }
}

/* ============================================================ vigilancia */

static void revisar(void)
{
    for (int i = 0; i < n_unid; i++) {
        if (!unid[i].ligada) continue;
        if (unid[i].tipo == IOMMU_INTEL) vtd_fallos(&unid[i]);
        else amd_fallos(&unid[i]);
    }
}

static void dormir_1s(void)
{
    static const char canal = 0;
    int_desliga();
    processo_atual()->acordar_em = relogio_tiques() + TIQUES_POR_SEGUNDO;
    bloquear(&canal);
    ceder();
    processo_atual()->acordar_em = 0;
    int_liga();
}

static void tarefa_vigia(void *arg)
{
    (void)arg;
    for (;;) {
        dormir_1s();
        revisar();
    }
}

/* ------------------------------------------------------------ autoprueba con el «edu» de QEMU (1234:11e8) */

/* El edu tiene su propio dominio (2), preparado antes de encender la traducción: solo dos páginas de 4 KB
 * (a y b). Un DMA del edu a una tercera página de RAM (c), que existe pero no está en su mapa, tiene que
 * pararse: se comprueba que c no cambia y que el fallo queda anotado. (El AMD-Vi de QEMU para el DMA a una
 * entrada vacía sin escribir ningún evento; el VT-d de QEMU y el hardware real sí lo anotan.) Solo QEMU
 * tiene edu: en una máquina real nada de esto se hace. */
static volatile uint32_t *edu_r;
static pci_disp_t edu_d;
static bool       edu_ha;
static uint16_t   edu_sid;
static uint8_t   *edu_a, *edu_b, *edu_c;

static bool edu_livre(void *c) { (void)c; return !(edu_r[0x98 / 4] & 1); }

static bool edu_dma(uint32_t orig_lo, uint32_t dest_lo, uint32_t n, uint32_t cmd)
{
    edu_r[0x80 / 4] = orig_lo; edu_r[0x84 / 4] = 0;
    edu_r[0x88 / 4] = dest_lo; edu_r[0x8C / 4] = 0;
    edu_r[0x90 / 4] = n;       edu_r[0x94 / 4] = 0;
    edu_r[0x98 / 4] = cmd;     edu_r[0x9C / 4] = 0;
    return esperar(edu_livre, NULL, 2000);   /* el edu hace el DMA con un temporizador de 100 ms */
}

/* Una página de 4 KB (identidad) en una tabla de "niveis" niveles. */
static bool mapa_4k(uint8_t *topo, int niveis, uint32_t a)
{
    uint8_t *t = topo;
    for (int nivel = niveis; nivel > 1; nivel--) {
        uint64_t *e = (uint64_t *)t + ((a >> (12 + 9 * (nivel - 1))) & 511u);
        if (!(*e & 1)) {
            uint8_t *nova = pagina_nova();
            if (!nova) return false;
            *e = entrada((uint32_t)nova, nivel - 1, false);
        }
        t = (uint8_t *)(uint32_t)(*e & 0x000FFFFFFFFFF000ull);
    }
    uint64_t *e = (uint64_t *)t + ((a >> 12) & 511u);
    *e = amd_formato ? ((uint64_t)a | 1ull | (1ull << 61) | (1ull << 62)) : ((uint64_t)a | 3ull);
    return true;
}

static void edu_preparar(int niveis)
{
    static pci_disp_t v[256];
    int n = pci_listar(v, 256);
    for (int i = 0; i < n; i++) if (v[i].fabricante == 0x1234 && v[i].modelo == 0x11E8) { edu_d = v[i]; edu_ha = true; }
    if (!edu_ha) return;
    edu_ha = false;
    edu_sid = (uint16_t)((edu_d.barramento << 8) | (edu_d.dispositivo << 3) | edu_d.funcao);
    edu_a = pagina_nova(); edu_b = pagina_nova(); edu_c = pagina_nova();
    uint8_t *topo = pagina_nova();
    if (!edu_a || !edu_b || !edu_c || !topo) return;
    if (!mapa_4k(topo, niveis, (uint32_t)edu_a) || !mapa_4k(topo, niveis, (uint32_t)edu_b)) return;
    if (!amd_formato) {
        if (!vtd_raiz || (edu_sid >> 8) > bus_max) return;
        uint64_t *re = (uint64_t *)(vtd_raiz + (edu_sid >> 8) * 16);
        uint64_t *e = (uint64_t *)(uint32_t)(re[0] & ~0xFFFull) + (edu_sid & 0xFF) * 2;
        e[0] = (uint32_t)topo | 1ull;
        e[1] = (niveis == 4 ? 2ull : 1ull) | (2ull << 8);              /* dominio 2 */
    } else {
        if (!amd_devtab || edu_sid >= amd_devtab_pag * 128) return;
        uint64_t *e = (uint64_t *)(amd_devtab + edu_sid * 32);
        e[0] = 1ull | 2ull | ((uint64_t)niveis << 9) | (uint32_t)topo | (1ull << 61) | (1ull << 62);
        e[1] = 2ull;                                                   /* dominio 2 */
    }
    edu_ha = true;
}

static void autoprueba(void)
{
    if (!edu_ha) return;
    pci_disp_t *d = &edu_d;
    uint32_t bar = pci_le32(d, 0x10) & ~0xFu;
    pci_escreve32(d, 0x04, (pci_le32(d, 0x04) | 0x6u) & 0xFFFFu);   /* memoria y bus master */
    edu_r = (volatile uint32_t *)janela_mapear_tipo(bar, PAG, PG_PCD | PG_PWT);
    if (!edu_r) return;
    /* 1) un DMA bueno: RAM (a) -> edu -> RAM (b) */
    for (int i = 0; i < 64; i++) edu_a[i] = (uint8_t)(0x5A ^ i);
    vaciar_caches();
    bool ok = edu_dma((uint32_t)edu_a, 0x40000, 64, 1) && edu_dma(0x40000, (uint32_t)edu_b, 64, 3);
    vaciar_caches();
    ok = ok && memcmp(edu_a, edu_b, 64) == 0;
    klog("[IOMMU] autoprueba (edu %s): DMA dentro del mapa %s\n", bdf(edu_sid), ok ? "BIEN (los 64 bytes van y vuelven iguales)" : "FALLO");
    /* 2) un DMA malo: edu -> RAM (c), que no está en el mapa del edu */
    memset(edu_c, 0xA5, 64);
    vaciar_caches();
    uint32_t antes = n_fallos;
    edu_dma(0x40000, (uint32_t)edu_c, 64, 3);
    vaciar_caches();
    revisar();
    bool intacta = true;
    for (int i = 0; i < 64; i++) if (edu_c[i] != 0xA5) intacta = false;
    bool anotado = n_fallos > antes;
    klog("[IOMMU] autoprueba: DMA a una pagina fuera del mapa (%x): %s\n", (uint32_t)edu_c,
         !intacta ? "NO se paro: la pagina cambio (MAL)"
         : anotado ? "PARADO y anotado (BIEN)"
         : "PARADO (la pagina no cambio), sin fallo anotado");
}

/* ------------------------------------------------------------ arranque */

void iommu_iniciar(void)
{
    if (permisos_modo_rescate()) modo = MODO_NO;
    else ler_conf();
    if (!dmar_n && !ivrs_n) { klog("[IOMMU] ni DMAR ni IVRS en el ACPI: sin IOMMU (o apagado en la BIOS)\n"); return; }
    if (modo == MODO_NO) { klog("[IOMMU] apagado (modo no en %s o modo rescate)\n", CONF); return; }
    zonas_do_e820();
    bus_max = 0;
    buses_pci();
    dmar_ler();
    ivrs_ler();
    if (!n_unid) { klog("[IOMMU] ninguna unidad utilizable\n"); return; }
    if (modo != MODO_VIGILAR) {
        klog("[IOMMU] modo informar: no se enciende nada (para vigilar el DMA: «modo vigilar» en %s)\n", CONF);
        return;
    }
    uint64_t topo = zonas_topo();
    int tipo = unid[0].tipo;
    amd_formato = tipo == IOMMU_AMD;
    int niveis = 3;
    if (topo > (1ull << 39)) niveis = 4;
    if (tipo == IOMMU_INTEL) {
        for (int i = 0; i < n_unid; i++) {
            uint32_t sagaw = (uint32_t)(unid[i].cap >> 8) & 0x1F, sllps = (uint32_t)(unid[i].cap >> 34) & 1;
            if (!sllps) { klog("[IOMMU] VT-d %x: sin paginas de 2 MB: no se vigila (haria falta un mapa de 4 KB)\n", (uint32_t)unid[i].base); return; }
            if (niveis == 3 && !(sagaw & 2)) niveis = 4;
            if (niveis == 4 && !(sagaw & 4)) { klog("[IOMMU] VT-d %x: no admite %d niveles\n", (uint32_t)unid[i].base, niveis); return; }
        }
    } else if (niveis > 3) { klog("[IOMMU] AMD-Vi: memoria por encima de 512 GB: no se vigila\n"); return; }
    uint8_t *pt = identidade_construir(niveis);
    if (!pt) { klog("[IOMMU] sin memoria para las tablas\n"); return; }
    bool tabelas_ok;
    if (tipo == IOMMU_INTEL) { vtd_niveis = niveis; tabelas_ok = vtd_tabelas(pt); }
    else { amd_pt = pt; tabelas_ok = amd_tabelas(); }
    if (!tabelas_ok) { klog("[IOMMU] sin memoria para las tablas\n"); return; }
    if (cfg_prueba) edu_preparar(niveis);
    vaciar_caches();
    klog("[IOMMU] mapa identidad: %d zonas hasta %u MB, %d niveles, %u paginas de tablas; buses 0-%u%s\n", n_zonas,
         (uint32_t)(topo >> 20), niveis, paginas_tabela, bus_max, tipo == IOMMU_AMD ? "" : "");
    int ligadas = 0;
    for (int i = 0; i < n_unid; i++) {
        unidade_t *u = &unid[i];
        if (u->tipo != tipo) continue;
        if (u->do_firmware) { klog("[IOMMU] %x: la dejo encendida el firmware: no se toca\n", (uint32_t)u->base); continue; }
        if (u->tipo == IOMMU_INTEL && u->so_graficos && !cfg_graficos) {
            klog("[IOMMU] VT-d %x: solo cubre la grafica integrada: no se vigila (graficos si en %s para hacerlo)\n", (uint32_t)u->base, CONF);
            continue;
        }
        u->ligada = u->tipo == IOMMU_INTEL ? vtd_ligar(u) : amd_ligar(u);
        if (u->ligada) ligadas++;
    }
    if (!ligadas) { klog("[IOMMU] ninguna unidad encendida\n"); return; }
    vigiando = true;
    klog("[IOMMU] modo vigilar: %d unidad(es) traduciendo el DMA con el mapa identidad; los fallos salen como «[IOMMU] FALLO de DMA»\n", ligadas);
    if (cfg_prueba) autoprueba();
    tarefa_kernel("iommu", tarefa_vigia, NULL);
}
