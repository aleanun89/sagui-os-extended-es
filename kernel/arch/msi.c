// SPDX-License-Identifier: GPL-2.0-or-later
/* msi.c - MSI y MSI-X de los dispositivos PCI hacia el APIC local de la CPU 0 (D519). Ver msi.h.
 *
 * Escrito desde las especificaciones (PCI Local Bus 3.0, cap. 6.8; Intel SDM vol. 3, 10.11
 * «Message Signalled Interrupts»); la secuencia de encendido del MSI-X (función enmascarada,
 * entrada programada y enmascarada, quitar la máscara de la función, INTx apagado, quitar la
 * máscara de la entrada) es la misma que hace Linux (drivers/pci/msi/), sin copiar código.
 *
 * Reglas para no dejar un equipo real sin USB ni sonido:
 *   - nada se enciende si el APIC local no es utilizable (CPUID, IA32_APIC_BASE.EN, sin x2APIC)
 *     o si se apagó con kconfig msi=no / --sin-msi o en el modo rescate;
 *   - si algo no cuadra (capacidad rota, BAR de la tabla que no es de memoria o no se puede mapear,
 *     la entrada no se lee de vuelta) se deja el MSI apagado y el driver sigue como antes;
 *   - el driver comprueba con msi_provar() que la interrupción llega; si no, aquí se apaga;
 *   - un vector que da más de MSI_LIMITE_TORMENTA interrupciones en un segundo se enmascara unos
 *     segundos (como las líneas, D244): el driver sondea mientras tanto. */
#include "msi.h"
#include "lapic.h"
#include "cpu.h"
#include "cpu_dados.h"
#include "console.h"
#include "msr.h"
#include "kconf.h"
#include "bootinfo.h"
#include "paginacao.h"
#include "info_hardware.h"
#include "texto.h"

#define PCI_COMANDO        0x04
#define PCI_CMD_MEM        (1u << 1)
#define PCI_CMD_MAESTRO    (1u << 2)
#define PCI_CMD_SEM_INTX   (1u << 10)
#define PCI_STATUS_CAPS    (1u << 20)   /* en el dword 0x04 (registro de estado, bit 4) */
#define CAP_MSI            0x05
#define CAP_MSIX           0x11

/* Control del MSI (bits 16-31 del dword de la capacidad). */
#define MSI_CTL_EN         (1u << 16)
#define MSI_CTL_MME        (7u << 20)
#define MSI_CTL_64         (1u << 23)
#define MSI_CTL_MASCARA    (1u << 24)
/* Control del MSI-X. */
#define MSIX_CTL_EN        (1u << 31)
#define MSIX_CTL_FUNC_MASC (1u << 30)

#define MSI_ENDERECO       0xFEE00000u
#define PROVA_MS           50u
#define MSI_LIMITE_TORMENTA 20000u
#define MAPAS_MAX          8

typedef struct {
    bool     usado;
    pci_disp_t pci;
    const char *nome;
    bool   (*atender)(void *ctx);
    void    *ctx;
    uint8_t  tipo, cap;
    bool     msi64, masc_vetor;
    bool     intx_desligado_antes;     /* el bit 10 del comando estaba puesto antes de msi_ligar */
    uint16_t n_tabela;                 /* MSI-X: entradas de la tabla */
    volatile uint32_t *entrada;        /* MSI-X: la entrada 0 de la tabla (mapeada) */
    volatile uint32_t contagem;
    /* vigilante de tormentas (D244) */
    uint64_t jan_t0;
    uint32_t jan_n0, taxa, tormentas, espera_ms;
    uint64_t mascarada_ate;
    bool     mascarada;
} msi_t;

static msi_t msis[MSI_MAX];
static bool iniciado, disponivel;
static const char *motivo_nao = "sin mirar";
static uint8_t apic_cpu0;
static uint16_t mascaradas;            /* bit i = el vector i está enmascarado por una tormenta */

/* Las tablas de MSI-X ya mapeadas (la ventana del kernel solo avanza: un mapa por función). */
static struct { uint8_t b, d, f; fis_t fis; volatile uint32_t *v; } mapas[MAPAS_MAX];
static int n_mapas;

static inline uint64_t tsc(void)
{
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

static bool interrupcoes_ligadas(void)
{
    uint32_t f;
    __asm__ volatile("pushf; pop %0" : "=r"(f));
    return (f & 0x200) != 0;
}

static msi_t *de(int h) { return h >= 0 && h < (int)MSI_MAX && msis[h].usado ? &msis[h] : NULL; }

/* ------------------------------------------------------------ ¿se puede? */

void msi_iniciar(void)
{
    if (iniciado) return;
    iniciado = true;
    disponivel = false;
    if (kconf_cab(CAB_IRQ_OPC) & CAB_IRQ_SIN_MSI) motivo_nao = "apagado (kconfig msi=no o --sin-msi)";
    else if (info_boot.opcoes & OPC_BOOT_RESCATE) motivo_nao = "apagado en el modo rescate";
    else if (cpu_atual() != 0) motivo_nao = "no se inicio en la CPU 0";
    else {
        uint32_t a = 1, b, c, d;
        __asm__ volatile("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d));
        uint64_t base = 0;
        bool leu = msr_ler_seguro(0x1B, &base);
        if (!(d & (1u << 9))) motivo_nao = "la CPU no tiene APIC local (CPUID)";
        else if (leu && !(base & (1u << 11))) motivo_nao = "el APIC local esta apagado en IA32_APIC_BASE";
        else if (leu && (base & (1u << 10))) motivo_nao = "el APIC local esta en modo x2APIC (no se usa)";
        else {
            /* El APIC tiene que aceptar mensajes: encendido por software. Si la BIOS lo dejó apagado,
             * se enciende en «cable virtual» (LINT0 en ExtINT): el 8259 sigue entregando igual (D164). */
            if (!lapic_ativar_principal())
                klog("[MSI] el APIC local de la CPU 0 estaba apagado: encendido en modo cable virtual\n");
            uint32_t svr = lapic_ler(LAPIC_SVR), tpr = lapic_ler(LAPIC_TPR) & 0xFF;
            if (!(svr & 0x100)) motivo_nao = "el APIC local no se ha encendido (SVR)";
            else if (tpr >= MSI_VETOR_BASE) motivo_nao = "la prioridad de tareas del APIC local tapa los vectores del MSI";
            else {
                apic_cpu0 = (uint8_t)lapic_id();
                disponivel = true;
                motivo_nao = "";
            }
        }
    }
    if (disponivel)
        klog("[MSI] disponible: mensajes al APIC %u (CPU 0), vectores %x-%x\n", apic_cpu0, MSI_VETOR_BASE,
             MSI_VETOR_BASE + MSI_MAX - 1);
    else
        klog("[MSI] no se usa: %s (los drivers siguen con INTx o sondeo)\n", motivo_nao);
}

bool msi_disponivel(const char **motivo)
{
    msi_iniciar();
    if (motivo) *motivo = motivo_nao;
    return disponivel;
}

/* ------------------------------------------------------------ capacidades */

static uint8_t procurar_cap(const pci_disp_t *d, uint8_t id)
{
    if (!(pci_le32(d, PCI_COMANDO) & PCI_STATUS_CAPS)) return 0;
    uint8_t p = (uint8_t)(pci_le32(d, 0x34) & 0xFC);
    for (int volta = 0; p >= 0x40 && volta < 48; volta++) {
        uint32_t v = pci_le32(d, p);
        if (v == 0xFFFFFFFFu) return 0;
        if ((uint8_t)v == id) return p;
        p = (uint8_t)((v >> 8) & 0xFC);
    }
    return 0;
}

/* Deja MSI y MSI-X apagados (lo que hubiera dejado la BIOS o un intento anterior). */
static void apagar_os_dois(const pci_disp_t *d)
{
    uint8_t c = procurar_cap(d, CAP_MSI);
    if (c) {
        uint32_t v = pci_le32(d, c);
        if (v & MSI_CTL_EN) pci_escreve32(d, c, v & ~MSI_CTL_EN);
    }
    c = procurar_cap(d, CAP_MSIX);
    if (c) {
        uint32_t v = pci_le32(d, c);
        if (v & MSIX_CTL_EN) pci_escreve32(d, c, v & ~(MSIX_CTL_EN | MSIX_CTL_FUNC_MASC));
    }
}

/* La dirección física de la BAR "bir" (0-5); 0 si no es de memoria o no vale. */
static fis_t barra(const pci_disp_t *d, uint32_t bir)
{
    if (bir > 5) return 0;
    uint32_t b = pci_le32(d, (uint8_t)(0x10 + 4 * bir));
    if (b & 1) return 0;                               /* de E/S: la tabla no puede estar ahí */
    fis_t base = b & ~0xFu;
    if ((b & 6) == 4) {
        if (bir == 5) return 0;
        base |= (fis_t)pci_le32(d, (uint8_t)(0x14 + 4 * bir)) << 32;
    }
    return base;
}

static volatile uint32_t *mapa_tabela(const pci_disp_t *d, fis_t fis)
{
    for (int i = 0; i < n_mapas; i++)
        if (mapas[i].b == d->barramento && mapas[i].d == d->dispositivo && mapas[i].f == d->funcao && mapas[i].fis == fis)
            return mapas[i].v;
    if (n_mapas >= MAPAS_MAX) return NULL;
    /* Una página: la entrada 0 y las siguientes (todas se dejan enmascaradas). Sin caché, como
     * cualquier MMIO (D510: con PAE si está por encima de 4 GB; 0 si no se puede). */
    uint32_t v = janela_mapear_tipo(fis, 4096 - ((uint32_t)fis & 0xFFFu), PG_PCD | PG_PWT);
    if (!v) return NULL;
    mapas[n_mapas].b = d->barramento; mapas[n_mapas].d = d->dispositivo; mapas[n_mapas].f = d->funcao;
    mapas[n_mapas].fis = fis;
    mapas[n_mapas].v = (volatile uint32_t *)v;
    return mapas[n_mapas++].v;
}

static uint32_t endereco_msg(void) { return MSI_ENDERECO | ((uint32_t)apic_cpu0 << 12); }   /* destino físico, sin RH */
static uint32_t dado_msg(uint8_t vetor) { return vetor; }                                     /* fijo, flanco */

/* ------------------------------------------------------------ encender y apagar */

static bool ligar_msix(msi_t *m, uint8_t vetor)
{
    const pci_disp_t *d = &m->pci;
    uint32_t v = pci_le32(d, m->cap);
    m->n_tabela = (uint16_t)(((v >> 16) & 0x7FF) + 1);
    uint32_t t = pci_le32(d, (uint8_t)(m->cap + 4));
    uint32_t bir = t & 7, desl = t & ~7u;
    fis_t b = barra(d, bir);
    if (!b) { klog("[MSI] %s: la tabla de MSI-X esta en la BAR%u, que no es de memoria\n", m->nome, bir); return false; }
    volatile uint32_t *tab = mapa_tabela(d, b + desl);
    if (!tab) {
        klog("[MSI] %s: no se ha podido mapear la tabla de MSI-X (BAR%u %x:%08x + %x)\n", m->nome, bir,
             (uint32_t)(b >> 32), (uint32_t)b, desl);
        return false;
    }
    /* Función enmascarada y MSI-X encendido: así se programa la tabla sin que salga nada. */
    pci_escreve32(d, m->cap, (v & ~MSIX_CTL_EN) | MSIX_CTL_EN | MSIX_CTL_FUNC_MASC);
    uint32_t n_pag = (4096 - (desl & 0xFFFu)) / 16;
    for (uint32_t i = 1; i < m->n_tabela && i < n_pag; i++) tab[i * 4 + 3] |= 1u;   /* las demás, enmascaradas */
    tab[3] = 1u;
    tab[0] = endereco_msg();
    tab[1] = 0;
    tab[2] = dado_msg(vetor);
    if (tab[0] != endereco_msg() || tab[2] != dado_msg(vetor)) {
        klog("[MSI] %s: la entrada 0 de la tabla de MSI-X no se lee de vuelta (%x %x)\n", m->nome, tab[0], tab[2]);
        pci_escreve32(d, m->cap, pci_le32(d, m->cap) & ~(MSIX_CTL_EN | MSIX_CTL_FUNC_MASC));
        return false;
    }
    m->entrada = tab;
    pci_escreve32(d, m->cap, (pci_le32(d, m->cap) & ~MSIX_CTL_FUNC_MASC) | MSIX_CTL_EN);
    return true;
}

static bool ligar_msi(msi_t *m, uint8_t vetor)
{
    const pci_disp_t *d = &m->pci;
    uint32_t v = pci_le32(d, m->cap);
    m->msi64 = (v & MSI_CTL_64) != 0;
    m->masc_vetor = (v & MSI_CTL_MASCARA) != 0;
    uint8_t r_dado = (uint8_t)(m->cap + (m->msi64 ? 0x0C : 0x08));
    pci_escreve32(d, (uint8_t)(m->cap + 4), endereco_msg());
    if (m->msi64) pci_escreve32(d, (uint8_t)(m->cap + 8), 0);
    pci_escreve32(d, r_dado, (pci_le32(d, r_dado) & 0xFFFF0000u) | dado_msg(vetor));
    if ((pci_le32(d, (uint8_t)(m->cap + 4)) & ~3u) != endereco_msg() || (pci_le32(d, r_dado) & 0xFFFF) != dado_msg(vetor)) {
        klog("[MSI] %s: la direccion o el dato del MSI no se leen de vuelta\n", m->nome);
        return false;
    }
    if (m->masc_vetor) {
        uint8_t r_masc = (uint8_t)(m->cap + (m->msi64 ? 0x10 : 0x0C));
        pci_escreve32(d, r_masc, pci_le32(d, r_masc) & ~1u);
    }
    pci_escreve32(d, m->cap, (v & ~MSI_CTL_MME) | MSI_CTL_EN);   /* un solo vector */
    return true;
}

int msi_ligar(const pci_disp_t *d, const char *nome, bool (*atender)(void *ctx), void *ctx, uint32_t opcoes)
{
    if (!nome) nome = "PCI";
    if (!msi_disponivel(NULL)) return -1;
    if (!d || !atender) return -1;
    if (cpu_atual() != 0) { klog("[MSI] %s: msi_ligar fuera de la CPU 0: no se usa\n", nome); return -1; }
    uint8_t cx = (opcoes & MSI_SO_MSI) ? 0 : procurar_cap(d, CAP_MSIX);
    uint8_t cm = (opcoes & MSI_SO_MSIX) ? 0 : procurar_cap(d, CAP_MSI);
    if (!cx && !cm) {
        klog("[MSI] %s %02x:%02x.%x: sin capacidad MSI ni MSI-X\n", nome, d->barramento, d->dispositivo, d->funcao);
        return -1;
    }
    int h = -1;
    for (uint32_t i = 0; i < MSI_MAX; i++) if (!msis[i].usado) { h = (int)i; break; }
    if (h < 0) { klog("[MSI] %s: no quedan vectores libres (%u)\n", nome, MSI_MAX); return -1; }
    uint8_t vetor = (uint8_t)(MSI_VETOR_BASE + (uint32_t)h);

    bool i0 = int_salva_desliga();
    msi_t *m = &msis[h];
    memset(m, 0, sizeof *m);
    m->pci = *d;
    m->nome = nome;
    m->atender = atender;
    m->ctx = ctx;
    uint32_t cmd = pci_le32(d, PCI_COMANDO);
    m->intx_desligado_antes = (cmd & PCI_CMD_SEM_INTX) != 0;
    apagar_os_dois(d);
    /* El mensaje es una escritura de la función en la memoria: necesita el maestro del bus (y la
     * memoria, para la tabla del MSI-X). */
    pci_escreve32(d, PCI_COMANDO, (cmd & 0xFFFFu) | PCI_CMD_MEM | PCI_CMD_MAESTRO);
    bool ok = false;
    if (cx) { m->cap = cx; m->tipo = MSI_MSIX; ok = ligar_msix(m, vetor); }
    if (!ok && cm) { m->cap = cm; m->tipo = MSI_MSI; m->entrada = NULL; ok = ligar_msi(m, vetor); }
    if (!ok) {
        apagar_os_dois(d);
        pci_escreve32(d, PCI_COMANDO, (pci_le32(d, PCI_COMANDO) & 0xFFFFu & ~PCI_CMD_SEM_INTX) |
                                      (m->intx_desligado_antes ? PCI_CMD_SEM_INTX : 0));
        m->usado = false;
        int_restaura(i0);
        klog("[MSI] %s %02x:%02x.%x: no se ha podido encender (se sigue sin MSI)\n", nome, d->barramento, d->dispositivo,
             d->funcao);
        return -1;
    }
    /* El INTx de la función, apagado: con el MSI encendido no debería usarlo, pero así una línea
     * compartida no recibe nada de ella. */
    pci_escreve32(d, PCI_COMANDO, (pci_le32(d, PCI_COMANDO) & 0xFFFFu) | PCI_CMD_SEM_INTX);
    m->usado = true;
    if (m->tipo == MSI_MSIX) m->entrada[3] = 0;   /* la entrada 0, sin máscara: ya puede llegar */
    int_restaura(i0);
    if (m->tipo == MSI_MSIX)
        klog("[MSI] %s %02x:%02x.%x: MSI-X (%u entradas en la tabla) -> vector %x, APIC %u\n", nome, d->barramento,
             d->dispositivo, d->funcao, m->n_tabela, vetor, apic_cpu0);
    else
        klog("[MSI] %s %02x:%02x.%x: MSI (%s%s) -> vector %x, APIC %u\n", nome, d->barramento, d->dispositivo, d->funcao,
             m->msi64 ? "64 bits" : "32 bits", m->masc_vetor ? ", con mascara" : "", vetor, apic_cpu0);
    return h;
}

void msi_desligar(int h)
{
    msi_t *m = de(h);
    if (!m) return;
    bool i0 = int_salva_desliga();
    const pci_disp_t *d = &m->pci;
    if (m->tipo == MSI_MSIX && m->entrada) m->entrada[3] |= 1u;
    apagar_os_dois(d);
    pci_escreve32(d, PCI_COMANDO, (pci_le32(d, PCI_COMANDO) & 0xFFFFu & ~PCI_CMD_SEM_INTX) |
                                  (m->intx_desligado_antes ? PCI_CMD_SEM_INTX : 0));
    m->usado = false;
    mascaradas &= (uint16_t)~(1u << h);
    int_restaura(i0);
}

void msi_desligar_todos(void)
{
    for (int h = 0; h < (int)MSI_MAX; h++) if (msis[h].usado) msi_desligar(h);
}

static void mascarar_hw(msi_t *m, bool masc)
{
    const pci_disp_t *d = &m->pci;
    if (m->tipo == MSI_MSIX && m->entrada) {
        if (masc) m->entrada[3] |= 1u; else m->entrada[3] &= ~1u;
    } else if (m->tipo == MSI_MSI && m->masc_vetor) {
        uint8_t r = (uint8_t)(m->cap + (m->msi64 ? 0x10 : 0x0C));
        uint32_t v = pci_le32(d, r);
        pci_escreve32(d, r, masc ? (v | 1u) : (v & ~1u));
    } else if (m->tipo == MSI_MSI) {
        /* Sin máscara por vector: se apaga el MSI (con el INTx apagado, el dispositivo calla). */
        uint32_t v = pci_le32(d, m->cap);
        pci_escreve32(d, m->cap, masc ? (v & ~MSI_CTL_EN) : (v | MSI_CTL_EN));
    }
}

void msi_mascarar(int h, bool mascarada)
{
    msi_t *m = de(h);
    if (!m) return;
    bool i0 = int_salva_desliga();
    mascarar_hw(m, mascarada);
    int_restaura(i0);
}

uint8_t  msi_vetor(int h)        { return de(h) ? (uint8_t)(MSI_VETOR_BASE + (uint32_t)h) : 0; }
uint8_t  msi_tipo(int h)         { msi_t *m = de(h); return m ? m->tipo : MSI_NENHUM; }
uint32_t msi_contagem(int h)     { msi_t *m = de(h); return m ? m->contagem : 0; }
const char *msi_nome(int h)      { msi_t *m = de(h); return m ? m->nome : ""; }
uint8_t  msi_apic(void)          { return apic_cpu0; }
const char *msi_nome_tipo(int h) { msi_t *m = de(h); return !m ? "" : m->tipo == MSI_MSIX ? "MSI-X" : "MSI"; }

int msi_da_funcao(uint8_t bus, uint8_t disp, uint8_t fun)
{
    for (int h = 0; h < (int)MSI_MAX; h++)
        if (msis[h].usado && msis[h].pci.barramento == bus && msis[h].pci.dispositivo == disp && msis[h].pci.funcao == fun)
            return h;
    return -1;
}

uint32_t msi_por_segundo(int h)
{
    msi_t *m = de(h);
    if (!m) return 0;
    uint32_t khz = hw_tsc_khz();
    if (khz && m->jan_t0) {
        uint64_t dt = tsc() - m->jan_t0;
        if (dt >= (uint64_t)khz * 1000) {
            m->taxa = (uint32_t)((uint64_t)(m->contagem - m->jan_n0) * 1000 * khz / dt);
            m->jan_t0 = tsc(); m->jan_n0 = m->contagem;
        }
    }
    return m->taxa;
}

/* ------------------------------------------------------------ la interrupción */

static void tormenta(msi_t *m, int h, uint32_t por_s)
{
    uint32_t khz = hw_tsc_khz();
    if (!khz) return;
    if (!m->espera_ms) m->espera_ms = 5000;
    else if (m->espera_ms < 40000) m->espera_ms *= 2;
    mascarar_hw(m, true);
    m->mascarada = true;
    m->mascarada_ate = tsc() + (uint64_t)khz * m->espera_ms;
    mascaradas |= (uint16_t)(1u << h);
    m->tormentas++;
    klog("[MSI] tormenta en el vector %x (%s, %u/s): enmascarado; el driver sondea y se reintenta en %u s\n",
         MSI_VETOR_BASE + (uint32_t)h, m->nome, por_s, m->espera_ms / 1000);
}

/* En cada interrupción de un vector: cada 256, ¿pasó el segundo? Si hubo más del límite, tormenta. */
static void medir(msi_t *m, int h)
{
    uint32_t khz = hw_tsc_khz();
    if (!khz) return;
    uint64_t agora = tsc();
    if (!m->jan_t0) { m->jan_t0 = agora; m->jan_n0 = m->contagem; return; }
    uint64_t dt = agora - m->jan_t0;
    uint32_t n = m->contagem - m->jan_n0;
    if (dt >= (uint64_t)khz * 1000) {
        m->taxa = (uint32_t)((uint64_t)n * 1000 * khz / (dt ? dt : 1));
        m->jan_t0 = agora; m->jan_n0 = m->contagem;
    } else if (n >= MSI_LIMITE_TORMENTA) {
        uint32_t por_s = (uint32_t)((uint64_t)n * 1000 * khz / (dt ? dt : 1));
        m->taxa = por_s;
        m->jan_t0 = agora; m->jan_n0 = m->contagem;
        tormenta(m, h, por_s);
    }
}

/* Desde el despachador en cada IRQ de línea (el tic llega siempre): los vectores enmascarados por
 * una tormenta que ya cumplieron su plazo vuelven. Barato si no hay ninguno. */
void msi_vigiar(void)
{
    if (!mascaradas) return;
    uint64_t agora = tsc();
    for (int h = 0; h < (int)MSI_MAX; h++) {
        msi_t *m = &msis[h];
        if (!((mascaradas >> h) & 1)) continue;
        if (!m->usado) { mascaradas &= (uint16_t)~(1u << h); continue; }
        if (agora < m->mascarada_ate) continue;
        mascaradas &= (uint16_t)~(1u << h);
        m->mascarada = false;
        m->jan_t0 = agora; m->jan_n0 = m->contagem;
        mascarar_hw(m, false);
        klog("[MSI] vector %x (%s) desenmascarado: se vuelve a probar\n", MSI_VETOR_BASE + (uint32_t)h, m->nome);
    }
}

bool msi_atender_vetor(uint8_t v)
{
    if (!msi_e_vetor(v)) return false;
    int h = (int)(v - MSI_VETOR_BASE);
    msi_t *m = &msis[h];
    if (!m->usado || !m->atender) return false;      /* sin dueño (apagado hace un momento): solo el EOI */
    m->contagem++;
    if (!(m->contagem & 255)) medir(m, h);
    return m->atender(m->ctx);
}

/* ------------------------------------------------------------ la autoprueba */

static bool esperar_contador(const irq_sonda_t *s, uint32_t antes)
{
    uint32_t khz = hw_tsc_khz();
    if (!khz) {
        for (uint32_t i = 0; i < 5000000u; i++) {      /* sin TSC medido (no pasa en el arranque normal) */
            if (s->contador(s->ctx) != antes) return true;
            __asm__ volatile("pause");
        }
        return s->contador(s->ctx) != antes;
    }
    uint64_t limite = tsc() + (uint64_t)khz * PROVA_MS;
    while (tsc() < limite) {
        if (s->contador(s->ctx) != antes) return true;
        __asm__ volatile("pause");
    }
    return s->contador(s->ctx) != antes;
}

static void pausa_ms(uint32_t ms)
{
    uint32_t khz = hw_tsc_khz();
    if (!khz) { for (uint32_t i = 0; i < ms * 100000u; i++) __asm__ volatile("pause"); return; }
    uint64_t limite = tsc() + (uint64_t)khz * ms;
    while (tsc() < limite) __asm__ volatile("pause");
}

bool msi_provar(int h, const irq_sonda_t *s)
{
    msi_t *m = de(h);
    if (!m || !s || !s->provocar || !s->contador || !s->terminar) return false;
    const char *nome = m->nome;
    uint8_t vetor = (uint8_t)(MSI_VETOR_BASE + (uint32_t)h);
    const char *tipo = msi_nome_tipo(h);
    if (!interrupcoes_ligadas() || cpu_atual() != 0) {
        klog("[MSI] %s: autoprueba imposible (%s): se apaga el %s\n", nome,
             cpu_atual() != 0 ? "fuera de la CPU 0" : "interrupciones apagadas", tipo);
        msi_desligar(h);
        return false;
    }
    /* --irq-prueba msi-muda: el vector se deja enmascarado durante la prueba, así que la interrupción
     * no llega de verdad y se ve la vuelta atrás. */
    bool simular = (cabecalho_boot[CAB_IRQ_PRUEBA] & IRQ_PRUEBA_MSI_MUDA) != 0;
    if (simular) msi_mascarar(h, true);
    bool ok = false, ocupado = false;
    uint64_t t0 = tsc();
    for (int t = 0, tentativas = 0; t < 2 && tentativas < 22; tentativas++) {
        uint32_t antes = s->contador(s->ctx);
        if (!s->provocar(s->ctx)) { ocupado = true; pausa_ms(10); continue; }
        ocupado = false;
        t++;
        ok = esperar_contador(s, antes);
        s->terminar(s->ctx, ok);
        if (ok) break;
    }
    uint32_t khz = hw_tsc_khz();
    uint32_t ms = khz ? (uint32_t)((tsc() - t0) / khz) : 0;
    if (ok) {
        klog("[MSI] %s: autoprueba ok: el %s llega al vector %x (%u ms, %u atendidas)\n", nome, tipo, vetor, ms,
             m->contagem);
        return true;
    }
    if (ocupado)
        klog("[MSI] %s: autoprueba imposible (dispositivo ocupado %u ms): se apaga el %s\n", nome, ms, tipo);
    else
        klog("[MSI] %s: autoprueba: el %s no llega al vector %x en %u ms%s: se apaga y se vuelve a lo de antes\n", nome,
             tipo, vetor, PROVA_MS, simular ? " (simulado, --irq-prueba msi-muda)" : "");
    msi_desligar(h);
    return false;
}
