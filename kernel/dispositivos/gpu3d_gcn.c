// SPDX-License-Identifier: GPL-2.0-or-later
/* gpu3d_gcn.c - 3D por la GPU en la APU AMD Carrizo (Radeon R6 del HP EliteBook 745 G3, 1002:9874), debajo de la capa
 * común gpu3d (D638; la capa es la de la D285). De serie desde la D640 («kconfig gfx_gcn» automático o 3d; «no» lo apaga): solo se usa si sale la escena del arranque.
 *
 * El anillo GFX lo pone en marcha el driver del 2D al arrancar (acel_gcn_gfx.c, D618-D634); aquí va lo que se dibuja
 * por él, con la lógica pura en gcn_3d.c:
 *   - la memoria del 3D (hasta 32 MB de la memoria robada, detrás de la zona del GFX, VMID 0): los primeros 8 MB para
 *     los destinos de color (la CPU los lee por la RAM con caché, tras CLFLUSH); el resto, sombreadores, vértices, Z y
 *     texturas. La CPU escribe por el BAR 0 (WC) y avisa al HDP;
 *   - los dibujos se juntan en un lote (estado solo si cambia, los vértices en su búfer, un DRAW por petición) que se
 *     entrega al anillo con una valla EOP al final; nadie espera a la valla hasta que hace falta (leer el cuadro,
 *     cambiar una textura, el búfer de vértices lleno), y entonces con plazo y cediendo la CPU (gpu3d_respirar): aquí
 *     no se duerme (D637);
 *   - sombreadores fijos hechos a mano (gcn3d_vs, gcn3d_ps): el VS transforma de píxeles a recorte; el PS es color,
 *     o textura por color, más especular, con prueba de alfa y niebla; cada variante del PS se monta la primera vez
 *     que se pide y se queda en su trozo;
 *   - Z de 16 o 24 bits en mosaico 1D (la CPU no lo ve), mezcla, máscaras, tijera;
 *   - si una valla no llega en su plazo: diagnóstico, anillo parado (el 2D sigue por el SDMA) y G3D_FALHA: la capa
 *     apaga el 3D y SaguiGL sigue por software.
 * La autoprueba del arranque (gpu3d_gcn_arranque, con gfx_gcn=3d) dibuja la escena de gcn_3d.h en un destino de 64x64
 * y la compara píxel a píxel con la referencia calculada por la CPU; lo de v2 (alfa, niebla) solo se anuncia si sale.
 * «acel2d gcn escena» la repite a mano, con los contadores de la tubería de cada dibujo en el registro.
 *
 * gpu3d v3 (D640): los búferes de vértices y de índices del programa viven en un bloque de la memoria del 3D (b_vbm,
 * repartido por huecos con g3d_vbmonte_t) y la GPU los transforma con el VS de gcn3d_vs3 (24 variantes, cada una
 * en su trozo, montada la primera vez que se pide): las matrices y lo demás de la TRANSF van en un bloque de constantes
 * de 256 bytes en el búfer de vértices de paso; el recorte, la vista y el descarte de caras los hace el hardware. La
 * GPU solo lee cada array hasta donde la capa comprobó (NUM_RECORDS) y solo los índices del dibujo. La capa lo pone a
 * prueba contra la CPU (autoprueba v3) antes de anunciarlo a los programas.
 *
 * Qué toca: por MMIO, solo lo del anillo (acel_gcn_gfx.c); por el anillo, registros de contexto y de sombreadores. Los
 * cuatro recortes van siempre al tamaño del destino: la GPU no puede escribir fuera de su memoria. */
#include "gpu3d.h"
#include "console.h"
#include "gcn_3d.h"
#include "gcn_v4d.h"
#include "gcn_gfx.h"
#include "gcn_tri.h"
#include "kconf.h"
#include "prazo.h"
#include "texto.h"
#include "video.h"
#include "sistema.h"   /* usuario_ok (D642) */
#include "paginacao.h" /* D677: la ventana móvil de la zona grande */
#include "wc.h"
#include "crc32c.h"

#define VB_BYTES     (1024u * 1024u)
#define SH_TROZOS    64u       /* 2 VS fijos, 24 del VS de v3 (D640) y 38 variantes del PS */
#define VBM_MAX      (16u << 20)   /* D640: el montón de los búferes residentes: la mitad de lo libre, hasta 16 MB */
#define VBM_MIN      (256u << 10)
#define VBM_GUARDA   64u       /* sin repartir al final del montón: una carga de 16 bytes que empiece en el último vértice no sale de él */
#define SH_BYTES     (SH_TROZOS * GCN3D_SOMBRA_BYTES)
#define MAX_ALVO     2048
#define MAX_TEX      2048
#define LOTE_DW      GCN_GFX_3D_LOTE_MAX
#define RESERVA_DW   (GCN3D_ESTADO_DW + GCN3D_TEXTURA_DW + GCN3D_DESENHO_DW + GCN3D_INV_DW + GCN3D_V3_SAIR_DW + G4V4_SAIR_DW + 3u * G3D_AJUSTES_MAX + 16u)

static gcn_gfx_mem3d_t mem;
static bool ligado, cena_bem, cena_feita;
static g3d_arena_t arena_v, arena_g;       /* destinos de color (legibles) y lo demás */
static g3d_buffer_t b_sh, b_vb, b_cor, b_z, b_tex[GPU3D_TEXTURAS];
static uint32_t lote[LOTE_DW];
static gcn_pm4_t lt;
static uint32_t ult_vala, vb_usado;
static gcn3d_alvo_t alvo;
static bool tem_alvo;
static gcn3d_estado_t est_posto;
static int est_tex, est_vs;                /* la textura (hueco, -1 ninguna) y el VS del último estado mandado */
static uint32_t est_samp;
static bool est_valido;
static uint32_t ps_chave[SH_TROZOS];       /* [0], [1]: los VS; del 2 en adelante, PS: bits | func << 8 | 0x80000000 */
static gcn3d_comb_t ps_comb[SH_TROZOS];    /* con GCN3D_PS_COMB, la combinación de ese trozo */
static uint32_t ps_n;
static bool sh_sujo;                       /* se escribió un sombreador: invalidar la caché de instrucciones antes de usarlo */
static bool carga_smu;
static uint32_t n_entregas, n_desenhos, n_esperas, n_ler, us_max_espera;
/* D638 (medidas en el 745 G3): las cuentas desde la última «acel2d gcn cuentas» y la traza de las llamadas. */
static uint32_t n_apres_mal;             /* presentaciones con píxeles distintos */
static bool apres_ativa;                /* presentar directo: apagado de serie (D638: corrompió la pantalla del 745 G3) */
/* D685: presentar directo un recurso v4 (el framebuffer por defecto de SaguiGL 2.0), de serie; lo quitan «acel2d gcn
 * presentar-no», «inicio 28ffc 400000» y la comprobación de la copia si la pantalla no tiene lo copiado */
static bool apres_v4_nao, apres_v4_mal;
#define DEP_SEM_APRES_V4 0x400000u
static struct { uint32_t desenhos, vertices, estados, entregas, esperas, us_espera, tex, tex_kb, us_tex, ler, us_ler, us_ler_valla, apres, us_apres, limpar;
                uint32_t desenhos3, vertices3, transf3, subidas3, kb3; } ct;
static int traza;
/* D640 (gpu3d v3). */
static g3d_buffer_t b_vbm;                 /* el bloque de los búferes residentes (arena_g) */
static g3d_vbmonte_t vbm;
static uint32_t vs3_feito;                 /* bit i: la variante i del VS de v3 está montada en su trozo (GCN3D_VS_V3 + i) */
static bool modo_v3;                       /* el rasterizador está como lo dejó un dibujo v3 (recorte, descarte, vista) */
static bool raster3_valido;                /* ... y con la vista y el descarte de t3_posto */
static bool const3_valido;                 /* el bloque de constantes de t3_posto sigue en el búfer de paso (const3_mc) */
static uint64_t const3_mc;
static gpu3d_transf_t t3_posto;
static bool v3_pend;                       /* hay dibujos v3 mandados sin esperar: la GPU puede estar leyendo el montón */
static uint32_t dep;                       /* banderas de gpu3d-gcn.conf («inicio 28ffc N», se suman; no es un registro) */
#define DEP_REG        0x28FFCu
#define DEP_SEM_V3     0x01u               /* no anunciar v3 */
#define DEP_SINC       0x04u               /* los 8 primeros dibujos v3, esperados y con los contadores de la tubería */
#define DEP_DESC_INV   0x08u               /* el descarte de caras con la otra convención */
#define DEP_SEM_IDX    0x10u               /* v3 sin índices */
#define DEP_V4_SINC    0x20u               /* D642: los 16 primeros dibujos v4, esperados y con los contadores de la tubería */
#define DEP_COM_V4     0x40u               /* D642: anunciar v4 (EXPERIMENTAL) */
#define DEP_SEM_V4     0x80u               /* D642: no anunciar v4 aunque la máquina esté confirmada */
/* D642 (gpu3d v4, gpu3d_gcn_v4.inc): los bits 0x100 a 0x4000 de las banderas son G4V4_SEM_* << 8 (piezas del traductor apagadas). */
static uint32_t v4_pos;                    /* lo usado del anillo de los dibujos v4: vuelve a 0 cuando la GPU termina con todo */
static uint32_t v4_dcor, v4_dze;           /* el destino v4 puesto (0: ninguno o el de v1) */
static uint32_t v4_ger = 1;                /* sube con cada espera: un destino dibujado en esta «generación» aún puede estar en las cachés de la GPU */
static bool estado_v4;                     /* la GPU tiene el estado de un dibujo v4: v1-v3 reponen lo suyo (g4v4_sair) */
static void v4_zerar(void);
static void v4_detalle(const char *fase);
static void v4_historia(const char *por);  /* D677: los últimos dibujos v4, al registro (si una valla no llega) */
static uint32_t v4_livre_grande(void);     /* D677: lo libre de la zona grande (bytes) */
static bool kc_sujo;                       /* D677: tras una espera, la caché escalar (K$) puede tener datos de antes del anillo de v4 */
#define DEP_V4_SINC_TUDO 0x200000u         /* D677: cada dibujo v4 esperado (para dar con el que cuelga la GPU; lento) */
static uint32_t v3_dibujos, v3_vertices, v3_transf, v3_subidas, v3_kb, v3_montes, v3_vs_gerados, v3_sinc;
#define TRAZA(...) do { if (traza > 0) { traza--; klog("[GPU3D] gcn: 3d traza: " __VA_ARGS__); } } while (0)
static uint32_t us_de(uint64_t t0) { uint32_t khz = hw_tsc_khz(); return khz ? (uint32_t)((prazo_tsc() - t0) * 1000u / khz) : 0; }

/* D390: lo que /sistema/conf/gpu3d-gcn.conf puede tocar (en bytes, como los demás drivers): registros de contexto
 * (0x28000-0x28FFC) y de sombreadores (0xB000-0xBFFC), por el anillo. Nunca los que dicen DÓNDE escribe o lee la GPU
 * (bases del CB y del DB, recortes, direcciones de los sombreadores): esos se quitan en aj_proibido. */
static const g3d_faixa_t faixas[] = { { 0x28000u, 0x28FFCu }, { 0xB000u, 0xBFFCu } };

static bool aj_proibido(uint32_t r)   /* r en palabras */
{
    /* Revisión D638: también DB_DEPTH_VIEW (0xA002; SLICE_START lleva el Z a otra «rebanada», fuera de su búfer) y
     * PA_SU_HARDWARE_SCREEN_OFFSET (0xA08D; desplaza las coordenadas de pantalla que limitan los recortes). */
    return (r >= 0xA318u && r <= 0xA38Fu) || r == 0xA002u || r == 0xA005u || r == 0xA08Du || (r >= 0xA00Cu && r <= 0xA017u) || r == 0xA081u || r == 0xA082u ||
           r == 0xA090u || r == 0xA091u || r == 0xA094u || r == 0xA095u || r == 0x2C08u || r == 0x2C09u || r == 0x2C48u || r == 0x2C49u ||
           (r >= 0x2C0Cu && r <= 0x2C1Bu) || (r >= 0x2C4Cu && r <= 0x2C5Bu) || r == DEP_REG / 4u;
}

static void ajustes_por(int quando)
{
    for (int i = 0; i < gpu3d_ajustes.n; i++)
        if (gpu3d_ajustes.quando[i] == quando && !aj_proibido(gpu3d_ajustes.reg[i] / 4u))
            gcn_pm4_reg_idx(&lt, gpu3d_ajustes.reg[i] / 4u, gcn_tri_idx(gpu3d_ajustes.reg[i] / 4u), gpu3d_ajustes.val[i]);
}

/* ------------------------------------------------------------------ memoria */

static void escrever(volatile uint8_t *d, const void *o, uint32_t bytes)
{
    volatile uint32_t *dd = (volatile uint32_t *)d;
    const uint32_t *oo = (const uint32_t *)o;
    for (uint32_t i = 0; i < bytes / 4u; i++) dd[i] = oo[i];
}

/* La vista con caché de un trozo de la zona legible, sin líneas viejas (lo escribió la GPU, que no pasa por la caché). */
static const volatile uint32_t *vista_lei(const g3d_buffer_t *b, uint32_t bytes)
{
    uint32_t off = (uint32_t)(b->gpu - mem.mc);
    if (off + bytes > mem.lei_bytes) return NULL;
    uint32_t a = (uint32_t)(mem.lei + off) & ~63u, fim = (uint32_t)(mem.lei + off) + bytes;
    __asm__ volatile("mfence" ::: "memory");
    for (; a < fim; a += 64u) __asm__ volatile("clflush (%0)" :: "r"(a) : "memory");
    __asm__ volatile("mfence" ::: "memory");
    return (const volatile uint32_t *)(mem.lei + off);
}

/* D640: copia bytes sueltos (los búferes de vértices del programa no tienen por qué ir alineados). */
static void escrever_b(volatile uint8_t *d, const uint8_t *o, uint32_t n)
{
    uint32_t i = 0;
    if (!((uint32_t)d & 3u))
        for (; i + 4u <= n; i += 4u)
            *(volatile uint32_t *)(d + i) = (uint32_t)o[i] | (uint32_t)o[i + 1u] << 8 | (uint32_t)o[i + 2u] << 16 | (uint32_t)o[i + 3u] << 24;
    for (; i < n; i++) d[i] = o[i];
}

static void soltar(g3d_buffer_t *b)
{
    if (!b->usado) return;
    g3d_buffer_soltar(b->gpu - mem.mc < mem.lei_bytes ? &arena_v : &arena_g, b);
}

/* ------------------------------------------------------------------ D677: la zona grande, por una ventana móvil
 * La zona grande (mem.x_*: casi toda la memoria robada, solo APU) no tiene ventana fija en el kernel (las ventanas son
 * 128 MB para todo, D049): la CPU la ve por su dirección física de RAM a través de JX_BYTES de ventana que se vuelven a
 * mapear en cada uso (y se invalida el TLB de esta CPU: otra CPU pudo moverla desde la última vez; con el cerrojo
 * general solo una a la vez está aquí). Para escribir, WC si la PAT lo da (si no, sin caché); para leer, con caché
 * (WB), y quien lee hace CLFLUSH antes y después (la GPU escribe sin pasar por la caché de la CPU, D618). */
#define JX_BYTES   (4u << 20)
#define JX_TROZO   (JX_BYTES - 4096u)      /* lo más que se pide de una vez (el principio puede no ir alineado a página) */
static uint32_t jx_virt, n_jx_pags;

static volatile uint8_t *jx_ver(uint64_t mc, uint32_t bytes, bool escrita)
{
    if (!mem.x_bytes || !bytes || mc < mem.x_mc || mc - mem.x_mc > mem.x_bytes || bytes > mem.x_bytes - (uint32_t)(mc - mem.x_mc)) return NULL;
    if (!jx_virt) jx_virt = janela_reservar(JX_BYTES);
    if (!jx_virt) return NULL;
    uint64_t fis = mem.x_fis + (mc - mem.x_mc);
    uint32_t ini = (uint32_t)fis & 0xFFFu, pags = (ini + bytes + 0xFFFu) >> 12;
    if (pags > (JX_BYTES >> 12)) return NULL;
    uint32_t tipo = !escrita ? 0u : wc_ativo() && wc_via()[0] == 'P' ? PG_PWT : PG_PCD | PG_PWT;
    for (uint32_t i = 0; i < pags; i++) {
        janela_soltar(jx_virt + i * 4096u);           /* quita lo de antes e invalida el TLB de esta CPU */
        janela_pagina(jx_virt + i * 4096u, (fis & ~(uint64_t)0xFFFu) + (uint64_t)i * 4096u, tipo);
    }
    n_jx_pags += pags;
    return (volatile uint8_t *)(jx_virt + ini);
}

/* Sin líneas de la caché de la CPU en [p, p + bytes) (antes de leer lo que escribió la GPU, y después, para no dejar
 * nada con caché de una página que luego se escribe por WC). */
static void jx_vaciar(volatile const uint8_t *p, uint32_t bytes)
{
    uint32_t a = (uint32_t)p & ~63u, fim = (uint32_t)p + bytes;
    __asm__ volatile("mfence" ::: "memory");
    for (; a < fim; a += 64u) __asm__ volatile("clflush (%0)" :: "r"(a) : "memory");
    __asm__ volatile("mfence" ::: "memory");
}

/* ------------------------------------------------------------------ entregas y vallas */

static void lote_novo(void) { gcn_pm4_iniciar(&lt, lote, LOTE_DW - GCN_GFX_3D_VALLA_DW); }

static int falhou(const char *que)
{
    klog("[GPU3D] gcn: 3d: %s: se apaga el 3D (%u entregas, %u dibujos)\n", que, n_entregas, n_desenhos);
    v4_historia(que);          /* D677: qué iba en las entregas que no terminaron */
    gcn_gfx_3d_fallo(que);     /* registros, diagnóstico del CP y anillo parado; sin efecto si ya lo estaba */
    ligado = false;
    tem_alvo = false;
    return G3D_FALHA;
}

static bool vala_esperar(uint32_t s, uint32_t ms)
{
    if (!s) return true;
    uint64_t t0 = prazo_tsc();
    prazo_t p = prazo_ms(ms);
    n_esperas++;
    while (!gcn_gfx_3d_valla(s)) {
        if (!gcn_gfx_ativo()) return false;
        if (prazo_vencido(&p)) return gcn_gfx_3d_valla(s);
        gpu3d_respirar();
    }
    uint32_t us = us_de(t0);
    if (us > us_max_espera) us_max_espera = us;
    ct.esperas++; ct.us_espera += us;
    return true;
}

/* Manda el lote (si hay algo) con su valla; si el anillo está lleno espera, con plazo, a que la GPU lo consuma. */
static bool submeter(void)
{
    if (!ligado) return false;
    if (!lt.n) return true;
    if (lt.erro) { klog("[GPU3D] gcn: 3d: el lote se desbordo (%u palabras)\n", lt.n); return false; }
    lt.cap = LOTE_DW;
    prazo_t p = prazo_ms(GPU3D_PRAZO_MS);
    uint32_t s;
    while (!(s = gcn_gfx_3d_entregar(&lt))) {
        if (!gcn_gfx_ativo() || prazo_vencido(&p)) return false;
        gpu3d_respirar();
    }
    ult_vala = s;
    n_entregas++; ct.entregas++;
    lote_novo();
    if (!carga_smu) { carga_smu = true; gcn_smu_carga_3d(true); }
    return true;
}

/* Todo lo mandado, terminado (lo dibujado está en la memoria y las cachés de la GPU, vacías). */
static int terminar(uint32_t ms)
{
    if (!ligado) return G3D_FALHA;
    if (!submeter()) return falhou("el anillo no admite la entrega");
    if (!vala_esperar(ult_vala, ms)) return falhou("la valla no llega en el plazo");
    vb_usado = 0;
    const3_valido = false;     /* D640: el bloque de constantes estaba en ese búfer */
    v3_pend = false;
    v4_pos = 0;                /* D642: el anillo de v4 */
    v4_ger++;
    kc_sujo = true;            /* D677: lo siguiente del anillo de v4 va a direcciones que la K$ pudo guardar */
    return G3D_OK;
}

static bool garantir(uint32_t dw)
{
    if (lt.n + dw <= lt.cap) return true;
    return submeter();
}

/* ------------------------------------------------------------------ sombreadores */

static uint64_t sh_mc(uint32_t i) { return b_sh.gpu + i * GCN3D_SOMBRA_BYTES; }

static bool sh_por(uint32_t i, const uint32_t *p, uint32_t n)
{
    static uint32_t t[GCN3D_SOMBRA_BYTES / 4u];
    if (!n || n > GCN3D_SOMBRA_DW) return false;
    for (uint32_t k = 0; k < GCN3D_SOMBRA_BYTES / 4u; k++) t[k] = k < n ? p[k] : 0u;
    escrever(b_sh.cpu + i * GCN3D_SOMBRA_BYTES, t, GCN3D_SOMBRA_BYTES);
    gcn_gfx_3d_escrito();
    sh_sujo = true;
    return true;
}

/* El trozo del PS de esa variante (lo monta si hace falta). < 0: no se puede. */
static int ps_trozo(uint32_t bits, uint32_t func, const gcn3d_comb_t *comb)
{
    static uint32_t w[GCN3D_SOMBRA_DW];
    uint32_t chave = 0x80000000u | bits | func << 8;
    for (uint32_t i = GCN3D_N_VS; i < ps_n; i++)
        if (ps_chave[i] == chave && (!(bits & GCN3D_PS_COMB) || !memcmp(&ps_comb[i], comb, sizeof *comb))) return (int)i;
    if (ps_n >= SH_TROZOS) {
        /* Sin sitio: que la GPU termine con los que hay y se empieza de nuevo. */
        if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return -1;
        ps_n = GCN3D_N_VS;
        est_valido = false;
    }
    uint32_t n = gcn3d_ps_comb(w, GCN3D_SOMBRA_DW, bits, func, comb);
    if (!n || !sh_por(ps_n, w, n)) return -1;
    ps_chave[ps_n] = chave;
    memcpy(&ps_comb[ps_n], comb, sizeof *comb);
    return (int)ps_n++;
}

/* ------------------------------------------------------------------ encendido */

/* El 3D en marcha sobre el anillo (que solo arranca en Carrizo 1002:9874: acel_gcn_sdma.c). */
static int ligar(char *m, int nm)
{
#ifdef SAGUI_SEM_FIRMWARE
    snformatar(m, (size_t)nm, "esta compilacion no lleva firmware (SEM_FIRMWARE=1): sin microcodigo no hay anillo GFX");
    return G3D_NAO;
#else
    if (!hw_tsc_khz()) { snformatar(m, (size_t)nm, "sin TSC medido para los plazos de la GPU"); return G3D_NAO; }
    ligado = false;
    if (!gcn_gfx_3d_tomar(&mem, m, nm)) return G3D_NAO;
    if (mem.lei_bytes >= mem.bytes || mem.bytes - mem.lei_bytes < SH_BYTES + VB_BYTES + (1u << 20)) {
        snformatar(m, (size_t)nm, "la memoria del 3D es pequena (%u KB)", mem.bytes >> 10);
        return G3D_NAO;
    }
    g3d_arena_iniciar(&arena_v, mem.mc, (uint8_t *)mem.esc, mem.lei_bytes);
    g3d_arena_iniciar(&arena_g, mem.mc + mem.lei_bytes, (uint8_t *)mem.esc + mem.lei_bytes, mem.bytes - mem.lei_bytes);
    b_sh = b_vb = b_cor = b_z = b_vbm = (g3d_buffer_t){ 0 };
    g3d_vbmonte_iniciar(&vbm, 0);
    v4_zerar();                /* D642: las zonas de v4 eran de las arenas de antes */
    vs3_feito = 0;
    modo_v3 = raster3_valido = const3_valido = v3_pend = false;
    v3_dibujos = v3_vertices = v3_transf = v3_subidas = v3_kb = v3_montes = v3_vs_gerados = v3_sinc = 0;
    dep = 0;
    for (int i = 0; i < gpu3d_ajustes.n; i++) if (gpu3d_ajustes.reg[i] == DEP_REG) dep = gpu3d_ajustes.val[i];
    if (dep) klog("[GPU3D] gcn: 3d: banderas de gpu3d-gcn.conf (D640): %x\n", dep);
    for (int i = 0; i < GPU3D_TEXTURAS; i++) b_tex[i] = (g3d_buffer_t){ 0 };
    if (!g3d_buffer_criar(&arena_g, &b_sh, G3D_BUF_LOTE, SH_BYTES, 4096) || !g3d_buffer_criar(&arena_g, &b_vb, G3D_BUF_LOTE, VB_BYTES, 4096)) {
        snformatar(m, (size_t)nm, "sin sitio para los sombreadores y los vertices");
        return G3D_NAO;
    }
    /* Los sombreadores de vértices y una palabra de prueba leída de vuelta por el BAR 0. */
    uint32_t w[GCN3D_SOMBRA_DW];
    ligado = true;
    for (uint32_t i = 0; i < GCN3D_VS_V3; i++) {
        uint32_t n = gcn3d_vs(w, GCN3D_SOMBRA_DW, i);
        if (!sh_por(i, w, n)) { ligado = false; snformatar(m, (size_t)nm, "el sombreador de vertices %u no se monta", i); return G3D_NAO; }
        ps_chave[i] = i;
    }
    ps_n = GCN3D_N_VS;
    if (*(volatile uint32_t *)(b_sh.cpu + (GCN3D_VS_V3 - 1u) * GCN3D_SOMBRA_BYTES) != w[0]) {
        ligado = false;
        snformatar(m, (size_t)nm, "la memoria del 3D no guarda lo escrito (esperado %x)", w[0]);
        return G3D_NAO;
    }
    /* El contexto a cero (D634) y el estado fijo, con su valla. */
    tem_alvo = est_valido = false;
    vb_usado = 0; ult_vala = 0;
    n_entregas = n_desenhos = n_esperas = n_ler = us_max_espera = 0;
    lote_novo();
    gcn3d_invalidar_sombras(&lt);   /* los trozos pueden traer otro código de un encendido anterior */
    gcn_tri_zerar(&lt);
    gcn3d_base(&lt);
    ajustes_por(G3D_AJ_INICIO);
    uint32_t dw = lt.n;
    if (terminar(GPU3D_PRAZO_MS) != G3D_OK) {
        snformatar(m, (size_t)nm, "el CP no termina el estado fijo del 3D (%u palabras); anillo parado", dw);
        return G3D_FALHA;
    }
    klog("[GPU3D] gcn: 3d: encendido: estado fijo de %u palabras aceptado; sombreadores en el MC %x:%x, vertices en %x:%x (%u KB), "
         "%u KB para destinos y %u KB para Z y texturas\n", dw, (uint32_t)(b_sh.gpu >> 32), (uint32_t)b_sh.gpu, (uint32_t)(b_vb.gpu >> 32),
         (uint32_t)b_vb.gpu, VB_BYTES >> 10, (uint32_t)(g3d_arena_livre(&arena_v) >> 10), (uint32_t)(g3d_arena_livre(&arena_g) >> 10));
    return G3D_OK;
#endif
}

static int gcn_iniciar(const pci_disp_t *d, int geracao, const acel_tela_t *t, uint32_t variante, char *m, int nm)
{
    (void)geracao; (void)t; (void)variante;
    if (!d || d->fabricante != 0x1002 || d->modelo != 0x9874) {
        snformatar(m, (size_t)nm, "el 3D de GCN solo esta hecho para Carrizo 1002:9874");
        return G3D_NAO;
    }
    if (gcn_gfx_modo(kconf_valor(KC_GFX_GCN)) != 4) { snformatar(m, (size_t)nm, "kconfig gfx_gcn no es 3d (de serie lo es): hace falta reiniciar con 3d"); return G3D_NAO; }
    return ligar(m, nm);
}

static void gcn_desligar(void)
{
    if (ligado && gcn_gfx_ativo()) {
        /* Que termine lo pendiente (con plazo); el anillo sigue en marcha para el «clock gating» y la próxima vez. */
        if (submeter()) (void)vala_esperar(ult_vala, 200);
    }
    if (carga_smu) { carga_smu = false; gcn_smu_carga_3d(false); }
    ligado = false;
    tem_alvo = est_valido = false;
    b_vbm = (g3d_buffer_t){ 0 };
    g3d_vbmonte_iniciar(&vbm, 0);
    v4_zerar();
    klog("[GPU3D] gcn: 3d: apagado (%u entregas, %u dibujos, %u esperas, la mas larga %u us, %u cuadros leidos); el anillo GFX %s\n",
         n_entregas, n_desenhos, n_esperas, us_max_espera, n_ler, gcn_gfx_ativo() ? "sigue en marcha" : "esta parado");
}

static void gcn_detalle(const char *fase)
{
    gcn_gfx_3d_log(fase);
    klog("[GPU3D] gcn: 3d, %s: %s; destino %ux%u (paso %u, Z %u bits%s), %u variantes del PS, %u entregas, %u dibujos, %u esperas (max %u us), "
         "lote %u palabras, vertices %u KB\n", fase, ligado ? "encendido" : "apagado", tem_alvo ? alvo.larg : 0u, tem_alvo ? alvo.alt : 0u,
         tem_alvo ? alvo.passo_px : 0u, tem_alvo && alvo.z_mc ? alvo.zbits : 0u, tem_alvo && !alvo.z_mc ? ": sin Z" : "", ps_n - GCN3D_N_VS,
         n_entregas, n_desenhos, n_esperas, us_max_espera, lt.n, vb_usado >> 10);
    klog("[GPU3D] gcn: 3d, %s: v3 (D640): banderas %x; %u dibujos desde buferes (%u vertices), %u transformaciones, %u subidas (%u KB); monton %u KB "
         "(%u usados en %u buferes, %u creados); %u variantes del VS montadas (mascara %x)%s\n", fase, dep, v3_dibujos, v3_vertices, v3_transf,
         v3_subidas, v3_kb, b_vbm.usado ? vbm.total >> 10 : 0u, vbm.usado >> 10, (uint32_t)vbm.n, v3_montes, v3_vs_gerados, vs3_feito,
         modo_v3 ? "; el rasterizador esta en v3" : "");
    v4_detalle(fase);
    gcn_gfx_detalle(fase);
}

static void gcn_memoria(uint32_t *total_kb, uint32_t *livre_kb)
{
    *total_kb = (mem.bytes >> 10) + (mem.x_bytes >> 10);        /* D677: con la zona grande */
    *livre_kb = ligado ? (uint32_t)((g3d_arena_livre(&arena_v) + g3d_arena_livre(&arena_g)) >> 10) + (v4_livre_grande() >> 10) : 0;
}

/* ------------------------------------------------------------------ destino, texturas y dibujos */

static int gcn_esperar(g3d_vala_t vala, uint32_t ms)
{
    (void)vala;   /* la última valla cubre todas las anteriores */
    return terminar(ms > GPU3D_PRAZO_MS ? GPU3D_PRAZO_MS : ms ? ms : GPU3D_PRAZO_MS);
}

static int gcn_alvo(int larg, int alt, int zbits)
{
    if (!ligado) return G3D_FALHA;
    if (larg < 1 || alt < 1 || larg > MAX_ALVO || alt > MAX_ALVO) return G3D_NAO;
    if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
    soltar(&b_cor);
    soltar(&b_z);
    tem_alvo = false;
    uint32_t passo = ((uint32_t)larg + 63u) & ~63u, alt_buf = ((uint32_t)alt + 7u) & ~7u;
    zbits = zbits == 16 ? 16 : 24;
    if (!g3d_buffer_criar(&arena_v, &b_cor, G3D_BUF_ALVO, passo * alt_buf * 4u, 4096)) return G3D_NAO;
    if (!g3d_buffer_criar(&arena_g, &b_z, G3D_BUF_Z, passo * alt_buf * (zbits == 16 ? 2u : 4u), 4096)) { soltar(&b_cor); return G3D_NAO; }
    b_z.cpu = NULL;   /* en mosaico: la CPU no lo toca */
    b_cor.passo = passo * 4u; b_cor.larg = larg; b_cor.alt = alt; b_cor.bpp = 32;
    alvo = (gcn3d_alvo_t){ b_cor.gpu, passo, (uint32_t)larg, (uint32_t)alt, alt_buf, b_z.gpu, (uint32_t)zbits, false };
    if (!garantir(GCN3D_ALVO_DW)) return falhou("el anillo no admite la entrega");
    if (!gcn3d_alvo(&lt, &alvo)) { soltar(&b_cor); soltar(&b_z); lote_novo(); return G3D_NAO; }
    TRAZA("destino %dx%d (paso %u), Z %d bits; color en %x, Z en %x\n", larg, alt, passo, zbits, (uint32_t)b_cor.gpu, (uint32_t)b_z.gpu);
    tem_alvo = true;
    est_valido = false;
    raster3_valido = false;    /* D640: el destino puso su vista */
    v4_dcor = v4_dze = 0;      /* D642: el destino ya no es un recurso de v4 */
    return G3D_OK;
}

/* Pone el estado (y la textura) si cambió. tex: hueco o -1. samp: env_s | env_t << 2 | lin_mag << 4 | lin_min << 5. */
static int por_estado(const gcn3d_estado_t *e, int tex, uint32_t samp, uint32_t vs)
{
    if (est_valido && est_tex == tex && est_vs == (int)vs && (tex < 0 || est_samp == samp) && !memcmp(&est_posto, e, sizeof *e)) return G3D_OK;
    if (vs >= GCN3D_VS_V3 && !(vs3_feito & 1u << (vs - GCN3D_VS_V3))) {
        /* D640: la variante del VS de v3, a su trozo (nadie lo usa todavía: no hay que esperar a la GPU). */
        static uint32_t w3[GCN3D_SOMBRA_DW];
        uint32_t n = gcn3d_vs3(w3, GCN3D_SOMBRA_DW, vs - GCN3D_VS_V3);
        if (!n || !sh_por(vs, w3, n)) return G3D_NAO;
        vs3_feito |= 1u << (vs - GCN3D_VS_V3);
        v3_vs_gerados++;
    }
    int tz = ps_trozo(e->ps, e->ps & GCN3D_PS_ALFA ? e->func_alfa : 0u, &e->comb);
    if (tz < 0) return ligado ? G3D_NAO : G3D_FALHA;
    if (!garantir(RESERVA_DW)) return falhou("el anillo no admite la entrega");
    if (sh_sujo) { gcn3d_invalidar_sombras(&lt); sh_sujo = false; }
    if (estado_v4) { g4v4_sair(&lt, &alvo); estado_v4 = false; modo_v3 = raster3_valido = false; }   /* D642: lo que tocó el último dibujo v4 */
    if (vs < GCN3D_VS_V3 && modo_v3) { gcn3d_v3_sair(&lt, &alvo); modo_v3 = false; }   /* D640: los vértices vuelven a venir en píxeles */
    gcn3d_progs_t pr = { sh_mc(vs), sh_mc((uint32_t)tz) };
    gcn3d_estado(&lt, &alvo, e, &pr, vs);
    if (tex >= 0) {
        uint32_t td[8], sd[4];
        const g3d_buffer_t *t = &b_tex[tex];
        gcn3d_tdesc(td, t->gpu, (uint32_t)t->larg, (uint32_t)t->alt, t->passo / 4u);
        gcn3d_sdesc(sd, samp & 3u, (samp >> 2) & 3u, (samp & 16u) != 0, (samp & 32u) != 0);
        gcn3d_textura(&lt, td, sd);
    }
    ajustes_por(G3D_AJ_DIBUJO);
    ct.estados++;
    TRAZA("estado: textura %d (%dx%d en %x), muestreador %x, PS %x (trozo %d), Z %d/%d func %u, mezcla %d (%u, %u), mascara %x, VS %u\n", tex,
          tex >= 0 ? b_tex[tex].larg : 0, tex >= 0 ? b_tex[tex].alt : 0, tex >= 0 ? (uint32_t)b_tex[tex].gpu : 0u, samp, e->ps, tz, e->z_teste, e->z_escrita,
          e->z_func, e->mezcla, e->orig_rgb, e->dest_rgb, e->mascara_cor, vs);
    memcpy(&est_posto, e, sizeof *e); est_tex = tex; est_samp = samp; est_vs = (int)vs; est_valido = true;
    return G3D_OK;
}

/* Copia los vértices a su búfer (esperando a la GPU si está lleno) y encola el dibujo. */
static int vertices(const void *v, int n, uint32_t vs)
{
    uint32_t bytes = (uint32_t)n * gcn3d_vert_bytes(vs), ocupa = (bytes + 63u) & ~63u;
    if (ocupa > b_vb.bytes) return G3D_NAO;
    if (vb_usado + ocupa > b_vb.bytes && terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
    if (!garantir(GCN3D_DESENHO_DW)) return falhou("el anillo no admite la entrega");
    escrever(b_vb.cpu + vb_usado, v, bytes);
    gcn_gfx_3d_escrito();
    gcn3d_desenho(&lt, b_vb.gpu + vb_usado, (uint32_t)n, vs);
    if (traza > 0) {
        /* la caja de los vértices (x, y son las dos primeras palabras de cada uno, en los dos formatos) */
        int32_t x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
        const uint32_t *w = (const uint32_t *)v;
        uint32_t pal = gcn3d_vert_bytes(vs) / 4u;
        for (int i = 0; i < n; i++) {
            int32_t x = g3d_fixo_de_float(w[(uint32_t)i * pal], 0), y = g3d_fixo_de_float(w[(uint32_t)i * pal + 1u], 0);
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
        TRAZA("dibujo: %d vertices en (%d,%d)-(%d,%d), color del primero %x, textura %d\n", n, x0, y0, x1, y1, w[4], est_tex);
    }
    vb_usado += ocupa;
    n_desenhos++; ct.desenhos++; ct.vertices += (uint32_t)n;
    return G3D_OK;
}

static void quad_v1(gpu3d_vert_t q[6], uint32_t larg, uint32_t alt, uint32_t z, uint32_t cor)
{
    uint32_t x1 = gcn3d_f_razao(larg, 1), y1 = gcn3d_f_razao(alt, 1), um = 0x3F800000u;
    q[0] = (gpu3d_vert_t){ 0, 0, z, um, cor, 0, 0, 0 };
    q[1] = (gpu3d_vert_t){ x1, 0, z, um, cor, 0, 0, 0 };
    q[2] = (gpu3d_vert_t){ 0, y1, z, um, cor, 0, 0, 0 };
    q[3] = q[2]; q[4] = q[1];
    q[5] = (gpu3d_vert_t){ x1, y1, z, um, cor, 0, 0, 0 };
}

/* Borrar es dibujar un rectángulo que siempre pasa la prueba de Z y la escribe. */
static int limpar_com(uint32_t mascara, uint32_t cor, uint32_t z_f, uint32_t masc_cor, bool tijera, uint32_t tx, uint32_t ty, uint32_t tl, uint32_t ta)
{
    if (!ligado || !tem_alvo) return G3D_FALHA;
    if (!(mascara & 3u)) return G3D_OK;
    ct.limpar++;
    TRAZA("limpiar: mascara %x, color %x\n", mascara, cor);
    gcn3d_estado_t e;
    memset(&e, 0, sizeof e);
    e.z_teste = e.z_escrita = (mascara & 2u) != 0;
    e.z_func = 7;
    e.mascara_cor = (mascara & 1u) ? (uint8_t)masc_cor : 0;
    e.tijera = tijera; e.tx = (uint16_t)tx; e.ty = (uint16_t)ty; e.tl = (uint16_t)tl; e.ta = (uint16_t)ta;
    int r = por_estado(&e, -1, 0, GCN3D_VS_V1);
    if (r != G3D_OK) return r;
    gpu3d_vert_t q[6];
    quad_v1(q, alvo.larg, alvo.alt, z_f, cor);
    return vertices(q, 6, GCN3D_VS_V1);
}

static int gcn_limpar(uint32_t mascara, uint32_t cor) { return limpar_com(mascara, cor | 0xFF000000u, 0x3F800000u, 0xF, false, 0, 0, 0, 0); }

/* Una textura ARGB8888 (nivel único) a su hueco. */
static int tex_subir(int vaga, int larg, int alt, const uint32_t *argb)
{
    if (!ligado) return G3D_FALHA;
    if (vaga < 0 || vaga >= GPU3D_TEXTURAS) return G3D_NAO;
    g3d_buffer_t *b = &b_tex[vaga];
    if (!argb && vaga == GPU3D_TEXTURAS - 1 && carga_smu) {
        /* La capa suelta los huecos, del primero al último, cuando el programa cierra el motor: el suelo de la SCLK a reposo. */
        carga_smu = false;
        gcn_smu_carga_3d(false);
    }
    if (!argb && !b->usado) return G3D_OK;
    if (argb && (larg < 1 || alt < 1 || larg > MAX_TEX || alt > MAX_TEX)) return G3D_NAO;
    /* Que la GPU no esté leyendo la textura mientras se cambia o se suelta. */
    uint64_t t0 = prazo_tsc();
    if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
    est_valido = false;
    uint32_t passo = ((uint32_t)larg + 63u) & ~63u;
    if (argb && b->usado && b->larg == larg && b->alt == alt) { /* mismo tamaño: se reescribe en su sitio */ }
    else {
        soltar(b);
        if (!argb) return G3D_OK;
        if (!g3d_buffer_criar(&arena_g, b, G3D_BUF_TEXTURA, (uint64_t)passo * (((uint32_t)alt + 7u) & ~7u) * 4u, 4096) &&
            !g3d_buffer_criar(&arena_v, b, G3D_BUF_TEXTURA, (uint64_t)passo * (((uint32_t)alt + 7u) & ~7u) * 4u, 4096)) return G3D_NAO;
        b->passo = passo * 4u; b->larg = larg; b->alt = alt; b->bpp = 32;
    }
    for (int y = 0; y < alt; y++) escrever(b->cpu + (uint32_t)y * b->passo, argb + y * larg, (uint32_t)larg * 4u);
    gcn_gfx_3d_escrito();
    ct.tex++; ct.tex_kb += (uint32_t)(larg * alt) >> 8; ct.us_tex += us_de(t0);
    TRAZA("textura: hueco %d, %dx%d (paso %u) en %x, primer pixel %x, del medio %x\n", vaga, larg, alt, passo, (uint32_t)b->gpu, argb[0],
          argb[(alt / 2) * larg + larg / 2]);
    return G3D_OK;
}

static int gcn_textura(int vaga, int larg, int alt, const uint32_t *argb) { return tex_subir(vaga, larg, alt, argb); }

static int gcn_desenhar(const gpu3d_estado_t *s, const gpu3d_vert_t *v, int n, g3d_vala_t *vala)
{
    static const uint8_t zf[3] = { 1, 3, 7 };
    if (!ligado || !tem_alvo) return G3D_FALHA;
    if (n <= 0) return G3D_OK;
    gcn3d_estado_t e;
    memset(&e, 0, sizeof e);
    int tex = (s->flags & G3D_TEXTURA) && s->textura < GPU3D_TEXTURAS && b_tex[s->textura].usado ? s->textura : -1;
    e.z_teste = (s->flags & G3D_Z_TESTE) != 0; e.z_escrita = (s->flags & G3D_Z_ESCRITA) != 0;
    e.z_func = zf[s->func_z <= 2 ? s->func_z : 0];
    e.mezcla = (s->flags & G3D_MEZCLA) != 0;
    e.orig_rgb = e.orig_a = s->mez_orig & 3; e.dest_rgb = e.dest_a = s->mez_dest & 3;
    e.mascara_cor = 0xF;
    e.ps = tex >= 0 ? GCN3D_PS_TEX : 0;
    uint32_t samp = (s->flags & G3D_TEX_REPETE_S ? 0u : 1u) | (s->flags & G3D_TEX_REPETE_T ? 0u : 1u) << 2 | (s->flags & G3D_TEX_LINEAR ? 48u : 0u);
    int r = por_estado(&e, tex, samp, GCN3D_VS_V1);
    if (r != G3D_OK) return r;
    r = vertices(v, n, GCN3D_VS_V1);
    if (r != G3D_OK) return r;
    if (vala) {
        if (!submeter()) return falhou("el anillo no admite la entrega");
        *vala = ult_vala;
    }
    return G3D_OK;
}

/* Espera a lo pendiente y copia el destino (0x00RRGGBB) a la RAM. */
static int gcn_ler(uint32_t *dest, int passo_px)
{
    if (!ligado || !tem_alvo) return G3D_FALHA;
    if (v4_dcor) return G3D_NAO;   /* D642: el destino puesto es un recurso de v4 (se lee con V4_LER), no b_cor */
    uint64_t t0 = prazo_tsc();
    if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
    ct.us_ler_valla += us_de(t0);
    const volatile uint32_t *s = vista_lei(&b_cor, alvo.passo_px * alvo.alt * 4u);
    if (!s) return G3D_NAO;
    for (uint32_t y = 0; y < alvo.alt; y++) {
        uint32_t *d = dest + y * (uint32_t)passo_px;
        const volatile uint32_t *o = s + y * alvo.passo_px;
        for (uint32_t x = 0; x < alvo.larg; x++) d[x] = o[x] & 0x00FFFFFFu;
    }
    n_ler++; ct.ler++; ct.us_ler += us_de(t0);
    TRAZA("leer el cuadro: %ux%u en %u us\n", alvo.larg, alvo.alt, us_de(t0));
    return G3D_OK;
}

/* D390: lo que la CPU ve del destino: el color, por la RAM con caché (la capa vacía la caché al escribir y al leer). */
static void gcn_vistas(g3d_vista_t *c, g3d_vista_t *z)
{
    (void)z;
    if (!ligado || !tem_alvo || !b_cor.usado || v4_dcor) return;
    uint32_t off = (uint32_t)(b_cor.gpu - mem.mc);
    if (off + alvo.passo_px * alvo.alt_buf * 4u > mem.lei_bytes) return;
    *c = (g3d_vista_t){ mem.lei + off, alvo.passo_px * 4u, (int)alvo.larg, (int)alvo.alt, 32, 0, 0, true };
}

/* ------------------------------------------------------------------ D432: presentar en la pantalla sin volver a la RAM
 *
 * Como en las Radeon anteriores (gpu3d_evergreen.c): la GPU copia (escalando) el destino del 3D, o una textura, a la
 * superficie que muestra el CRTC, que está en la misma memoria robada y es BGRX lineal: sirve de destino de color con
 * el índice 8 de la tabla de mosaicos si su paso es múltiplo de 64 píxeles. Pasos: lo pendiente con su valla; destino =
 * la pantalla, sin Z (los cuatro recortes a su tamaño visible); bandas negras si se piden y el rectángulo con la fuente
 * como textura; otra valla esperada; y el destino del programa otra vez. De la pantalla no se toca ningún registro. */
static const char *apres_porque = "sin mirar";
static uint32_t apres_n;

static bool tela_serve_v4(void);
static bool tela_serve(void)
{
    if (!apres_ativa) { apres_porque = "apagado de serie en este driver («acel2d gcn presentar-si» y «gpu3d apagar; gpu3d encender» para probarlo)"; return false; }
    return tela_serve_v4();
}
/* D685: lo que pide la pantalla para ser destino de color (sin mirar si v1 lo tiene permitido) */
static bool tela_serve_v4(void)
{
    if (!ligado) { apres_porque = "el 3D no esta encendido"; return false; }
    if (!mem.tela_larg || !mem.tela_alt || (mem.tela_passo_px & 63u) || mem.tela_larg > mem.tela_passo_px || (mem.tela_mc & 0xFFu) || mem.tela_alt > 8192u) {
        apres_porque = "la pantalla no es lineal con el paso multiplo de 64 pixeles"; return false;
    }
    if (video_largura() != mem.tela_larg || video_altura() != mem.tela_alt || video_pitch() != mem.tela_passo_px * 4u || !video_formato_direto() || video_bpp() != 32) {
        apres_porque = "el modo de video no es el del encendido (o no es de 32 bits)"; return false;
    }
    apres_porque = "se puede";
    return true;
}

static int v4_apresentar(const g3d_apres_t *p);    /* D685: en gpu3d_gcn_v4.inc */
static int gcn_apresentar(const g3d_apres_t *p)
{
    bool serve = tela_serve();
    if (!p) {
        klog("[GPU3D] gcn: 3d presentar (D432): %s (pantalla en el MC %x:%x, paso %u, %ux%u)\n", apres_porque, (uint32_t)(mem.tela_mc >> 32),
             (uint32_t)mem.tela_mc, mem.tela_passo_px, mem.tela_larg, mem.tela_alt);
        return serve ? G3D_OK : G3D_NAO;
    }
    if (!ligado) return G3D_FALHA;
    if (p->v4rec) return v4_apresentar(p);          /* D685 */
    if (!serve || !tem_alvo || v4_dcor) return G3D_NAO;
    int src = -1;
    if (p->vaga >= 0) {
        if (p->vaga >= GPU3D_TEXTURAS || !b_tex[p->vaga].usado) return G3D_NAO;
        src = p->vaga;
    }
    uint64_t t0 = prazo_tsc();
    /* 1. Lo dibujado hasta ahora, a la memoria. */
    if (terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
    /* 2. La pantalla como destino (sin Z) y la copia. El destino del 3D hace de textura por el último hueco, prestado. */
    gcn3d_alvo_t meu = alvo, tl = { mem.tela_mc, mem.tela_passo_px, mem.tela_larg, mem.tela_alt, (mem.tela_alt + 7u) & ~7u, 0, 0, false };
    g3d_buffer_t guardado = b_tex[GPU3D_TEXTURAS - 1];
    int r = G3D_OK;
    if (!garantir(GCN3D_ALVO_DW) || !gcn3d_alvo(&lt, &tl)) return falhou("el destino de la pantalla no se pudo mandar");
    alvo = tl;
    est_valido = false;
    raster3_valido = false;
    gcn3d_estado_t e;
    memset(&e, 0, sizeof e);
    e.mascara_cor = 0xF;
    gpu3d_vert_t q[6];
    if (p->flags & G3D_APRES_BANDAS) {
        int rr[4][4], n = g3d_apres_bandas(p, (int)tl.larg, (int)tl.alt, rr);
        if (n) r = por_estado(&e, -1, 0, GCN3D_VS_V1);
        for (int i = 0; i < n && r == G3D_OK; i++) {
            g3d_quad_cor(rr[i][0], rr[i][1], rr[i][2], rr[i][3], 0xFF000000u, q);
            r = vertices(q, 6, GCN3D_VS_V1);
        }
    }
    if (r == G3D_OK) {
        if (src < 0) { b_tex[GPU3D_TEXTURAS - 1] = b_cor; src = GPU3D_TEXTURAS - 1; }
        e.ps = GCN3D_PS_TEX | GCN3D_PS_SUBST | GCN3D_PS_PREV_A;
        r = por_estado(&e, src, 1u | 1u << 2 | (p->flags & G3D_APRES_LINEAR ? 48u : 0u), GCN3D_VS_V1);
        if (r == G3D_OK) {
            g3d_apres_quad(p, b_tex[src].larg, b_tex[src].alt, q);
            r = vertices(q, 6, GCN3D_VS_V1);
        }
    }
    /* 3. La valla, esperada con plazo: la copia está en la pantalla. */
    if (r == G3D_OK) r = terminar(GPU3D_PRAZO_MS);
    b_tex[GPU3D_TEXTURAS - 1] = guardado;
    if (!ligado) return G3D_FALHA;
    /* 4. El destino del programa, para lo que venga. */
    alvo = meu;
    est_valido = false;
    raster3_valido = false;
    if (!garantir(GCN3D_ALVO_DW) || !gcn3d_alvo(&lt, &alvo)) return falhou("el destino del programa no se pudo reponer");
    if (r != G3D_OK) return r;
    ct.apres++; ct.us_apres += us_de(t0);
    /* Comprobación (las tres primeras y una de cada 512, solo copias 1:1): 64 píxeles de la pantalla contra la fuente. */
    if ((apres_n < 3u || !(apres_n & 511u)) && p->ol == p->dl && p->oa == p->da && video_placa()) {
        const g3d_buffer_t *f = p->vaga >= 0 ? &b_tex[p->vaga] : &b_cor;
        const volatile uint32_t *pt = (const volatile uint32_t *)video_placa(), *pf = (const volatile uint32_t *)f->cpu;
        uint32_t dif = 0, lx = 0, ly = 0, lt_ = 0, lf = 0;
        gcn_gfx_3d_invalidar();
        for (uint32_t k = 0; k < 64u && pf; k++) {
            uint32_t x = (k * 37u + 5u) % (uint32_t)p->ol, y = (k * 53u + 3u) % (uint32_t)p->oa;
            uint32_t a = pt[(p->dy + y) * mem.tela_passo_px + p->dx + x] & 0x00FFFFFFu, b = pf[(p->oy + y) * (f->passo / 4u) + p->ox + x] & 0x00FFFFFFu;
            if (a != b && !dif++) { lx = x; ly = y; lt_ = a; lf = b; }
        }
        if (dif) n_apres_mal++;
        if (dif || apres_n < 3u)
            klog("[GPU3D] gcn: 3d presentar: comprobacion de la copia %u: %u de 64 pixeles distintos%s (el primero en %u,%u: pantalla %x, fuente %x)\n", apres_n, dif,
                 dif ? ": LA PANTALLA NO TIENE LO COPIADO" : "", lx, ly, lt_, lf);
    }
    if (!apres_n++)
        klog("[GPU3D] gcn: 3d presentar (D432): primera copia a la pantalla: fuente %s %dx%d -> pantalla en el MC %x:%x paso %u (%ux%u), destino %dx%d+%d+%d, en %u us\n",
             p->vaga >= 0 ? "una textura" : "el destino del 3D", p->ol, p->oa, (uint32_t)(mem.tela_mc >> 32), (uint32_t)mem.tela_mc, mem.tela_passo_px,
             mem.tela_larg, mem.tela_alt, p->dl, p->da, p->dx, p->dy, us_de(t0));
    TRAZA("presentar: %dx%d+%d+%d -> %dx%d+%d+%d en %u us\n", p->ol, p->oa, p->ox, p->oy, p->dl, p->da, p->dx, p->dy, us_de(t0));
    return G3D_OK;
}

/* ------------------------------------------------------------------ gpu3d v2 (lo que cabe en los sombreadores fijos) */

static void gcn_capacidades(gpu3d_capas_t *c)
{
    /* Solo con la escena de la autoprueba superada (prueba el alfa y la niebla en este hardware). Una unidad de textura
     * con cualquier combinación menos DOT3; lo demás (varias unidades, esténcil, mipmaps) lo dibuja SaguiGL. */
    if (!cena_bem) return;
    c->bits = G3D_CAP_V2 | G3D_CAP_COMBINAR | G3D_CAP_ALFA_TESTE | G3D_CAP_TIJERA | G3D_CAP_MASCARAS | G3D_CAP_Z_FUNCS | G3D_CAP_MEZCLA_EXT | G3D_CAP_MEZCLA_SEP |
              G3D_CAP_MEZCLA_EQ | G3D_CAP_NEBLINA | G3D_CAP_TEX_NPOT | G3D_CAP_LIMPAR2;
    c->unidades = 1;
    c->max_lado = MAX_TEX;
    c->formatos = 1u << G3D_FMT_ARGB8888;
    c->zbits = 3;
    c->estencil_bits = 0;
    /* D640: v3. La capa lo dibuja contra la CPU (autoprueba v3) antes de dejar que se use; si no cuadra, sigue v2. */
    if (!(dep & DEP_SEM_V3)) {
        c->bits3 = G3D_C3_V3 | G3D_C3_NEBLINA | G3D_C3_TEX_MAT | G3D_C3_TIRAS | G3D_C3_COR_FLOAT | (dep & DEP_SEM_IDX ? 0u : G3D_C3_INDICES);
        c->vbufs = GPU3D_VBUFS;
    } else klog("[GPU3D] gcn: 3d: v3 (D640) sin anunciar: lo quita gpu3d-gcn.conf\n");
}

_Static_assert(GCN3D_CB_SUBST == G3D_CB_SUBSTITUIR && GCN3D_CB_MODULAR == G3D_CB_MODULAR && GCN3D_CB_SOMAR == G3D_CB_SOMAR &&
               GCN3D_CB_SOMAR_S == G3D_CB_SOMAR_SINAL && GCN3D_CB_INTERP == G3D_CB_INTERPOLAR && GCN3D_CB_SUBTRAIR == G3D_CB_SUBTRAIR &&
               GCN3D_FT_TEX == G3D_FT_TEXTURA && GCN3D_FT_CONST == G3D_FT_CONSTANTE && GCN3D_FT_PRIM == G3D_FT_PRIMARIA &&
               GCN3D_FT_ANT == G3D_FT_ANTERIOR && GCN3D_OPD_COR == G3D_OPD_COR && GCN3D_OPD_INV_COR == G3D_OPD_UM_MENOS_COR &&
               GCN3D_OPD_ALFA == G3D_OPD_ALFA && GCN3D_OPD_INV_ALFA == G3D_OPD_UM_MENOS_ALFA, "gcn_3d.h: los numeros de la combinacion son los de abi.h");

static bool unidade_fixa(const gpu3d_unidade_t *u, uint32_t *bits);

/* La unidad 0 en bits del PS (y, si no es de las fijas, su combinación general en *k); false si no se puede. */
static bool unidade_ps(const gpu3d_unidade_t *u, uint32_t *bits, gcn3d_comb_t *k)
{
    if (unidade_fixa(u, bits)) return true;
    if (u->rgb_func > G3D_CB_SUBTRAIR || u->alfa_func > G3D_CB_SUBTRAIR) return false;   /* DOT3: no */
    memset(k, 0, sizeof *k);
    k->rgb_func = u->rgb_func; k->a_func = u->alfa_func; k->rgb_esc = u->rgb_escala; k->a_esc = u->alfa_escala;
    for (int i = 0; i < 3; i++) { k->rgb_f[i] = u->rgb_fonte[i]; k->rgb_o[i] = u->rgb_opd[i]; k->a_f[i] = u->alfa_fonte[i]; k->a_o[i] = u->alfa_opd[i]; }
    k->constante = u->constante;
    if (!gcn3d_comb_normalizar(k)) return false;
    *bits = GCN3D_PS_TEX | GCN3D_PS_COMB;
    return true;
}

/* Las combinaciones fijas (modular o sustituir, las de los modos clásicos): el PS corto. */
static bool unidade_fixa(const gpu3d_unidade_t *u, uint32_t *bits)
{
    uint32_t b = GCN3D_PS_TEX;
    /* RGB: textura sola, o textura x (anterior | primaria); alfa: lo mismo, o el anterior tal cual. */
    bool t0 = u->rgb_fonte[0] == G3D_FT_TEXTURA, t1 = u->rgb_fonte[1] == G3D_FT_TEXTURA;
    bool p0 = u->rgb_fonte[0] == G3D_FT_ANTERIOR || u->rgb_fonte[0] == G3D_FT_PRIMARIA, p1 = u->rgb_fonte[1] == G3D_FT_ANTERIOR || u->rgb_fonte[1] == G3D_FT_PRIMARIA;
    if (u->rgb_escala != 1 || u->alfa_escala != 1) return false;
    if (u->rgb_func == G3D_CB_SUBSTITUIR && t0 && u->rgb_opd[0] == G3D_OPD_COR) b |= GCN3D_PS_SUBST;
    else if (u->rgb_func == G3D_CB_MODULAR && ((t0 && p1) || (p0 && t1)) && u->rgb_opd[0] == G3D_OPD_COR && u->rgb_opd[1] == G3D_OPD_COR) { }
    else return false;
    t0 = u->alfa_fonte[0] == G3D_FT_TEXTURA; t1 = u->alfa_fonte[1] == G3D_FT_TEXTURA;
    p0 = u->alfa_fonte[0] == G3D_FT_ANTERIOR || u->alfa_fonte[0] == G3D_FT_PRIMARIA; p1 = u->alfa_fonte[1] == G3D_FT_ANTERIOR || u->alfa_fonte[1] == G3D_FT_PRIMARIA;
    if (u->alfa_func == G3D_CB_SUBSTITUIR && t0 && u->alfa_opd[0] == G3D_OPD_ALFA) b |= GCN3D_PS_SUBST_A;
    else if (u->alfa_func == G3D_CB_SUBSTITUIR && p0 && u->alfa_opd[0] == G3D_OPD_ALFA) b |= GCN3D_PS_PREV_A;
    else if (u->alfa_func == G3D_CB_MODULAR && ((t0 && p1) || (p0 && t1)) && u->alfa_opd[0] == G3D_OPD_ALFA && u->alfa_opd[1] == G3D_OPD_ALFA) { }
    else return false;
    *bits = b;
    return true;
}

/* El ESTADO2 de la capa en el estado de aquí (y su textura y muestreador). G3D_OK, o G3D_NAO si no cabe en los
 * sombreadores fijos (lo dibuja SaguiGL). */
static int estado2_de(const gpu3d_estado2_t *s, gcn3d_estado_t *e, int *tex, uint32_t *samp)
{
    if (s->flags & (G3D2_ESTENCIL | G3D2_LOGICA)) return G3D_NAO;
    memset(e, 0, sizeof *e);
    *tex = -1;
    *samp = 0;
    if (s->unidades > 1) return G3D_NAO;
    if (s->unidades == 1 && s->u[0].ativa) {
        const gpu3d_unidade_t *u = &s->u[0];
        if (u->tipo != G3D_TEX_2D || u->vaga >= GPU3D_TEXTURAS || !b_tex[u->vaga].usado || u->coord != 0 || u->env_s > G3D_ENV_BORDE ||
            u->env_t > G3D_ENV_BORDE || !unidade_ps(u, &e->ps, &e->comb)) return G3D_NAO;
        *tex = u->vaga;
        *samp = (uint32_t)u->env_s | (uint32_t)u->env_t << 2 | (u->filtro & G3D_FIL_LINEAR_MAG ? 16u : 0u) | (u->filtro & G3D_FIL_LINEAR_MIN ? 32u : 0u);
    }
    e->z_teste = (s->flags & G3D2_Z_TESTE) != 0; e->z_escrita = (s->flags & G3D2_Z_ESCRITA) != 0;
    e->z_func = s->func_z & 7;
    e->mezcla = (s->flags & G3D2_MEZCLA) != 0;
    if (e->mezcla) {
        if (s->mez_orig_rgb > 10 || s->mez_dest_rgb > 10 || s->mez_orig_alfa > 10 || s->mez_dest_alfa > 10 || s->mez_eq_rgb > 2 || s->mez_eq_alfa > 2) return G3D_NAO;
        e->orig_rgb = s->mez_orig_rgb; e->dest_rgb = s->mez_dest_rgb; e->orig_a = s->mez_orig_alfa; e->dest_a = s->mez_dest_alfa;
        e->eq_rgb = s->mez_eq_rgb; e->eq_a = s->mez_eq_alfa;
    }
    e->mascara_cor = s->mascara_cor & 0xF;
    if (s->flags & G3D2_TIJERA) { e->tijera = true; e->tx = s->tijera_x; e->ty = s->tijera_y; e->tl = s->tijera_l; e->ta = s->tijera_a; }
    if ((s->flags & G3D2_ALFA_TESTE) && (s->func_alfa & 7) != G3D_CMP_SEMPRE) {
        e->ps |= GCN3D_PS_ALFA; e->func_alfa = s->func_alfa & 7; e->ref_alfa_f = gcn3d_f_razao(s->ref_alfa, 255);
    }
    if (s->flags & G3D2_NEBLINA) {
        e->ps |= GCN3D_PS_NEBLINA;
        for (int c = 0; c < 3; c++) e->neblina_f[c] = gcn3d_f_razao((s->cor_neblina >> (16 - 8 * c)) & 0xFFu, 255);
    }
    return G3D_OK;
}

static int gcn_desenhar2(const gpu3d_estado2_t *s, const gpu3d_vert2_t *v, int n, g3d_vala_t *vala)
{
    if (!ligado || !tem_alvo) return G3D_FALHA;
    if (n <= 0) return G3D_OK;
    gcn3d_estado_t e;
    int tex;
    uint32_t samp;
    if (estado2_de(s, &e, &tex, &samp) != G3D_OK) return G3D_NAO;
    int r = por_estado(&e, tex, samp, GCN3D_VS_V2);
    if (r != G3D_OK) return r;
    r = vertices(v, n, GCN3D_VS_V2);
    if (r != G3D_OK) return r;
    if (vala) {
        if (!submeter()) return falhou("el anillo no admite la entrega");
        *vala = ult_vala;
    }
    return G3D_OK;
}

/* ------------------------------------------------------------------ gpu3d v3 (D640): búferes residentes y transformación */

static int gcn_vbuf(int vaga, uint32_t bytes, uint32_t desloc, const void *dados, uint32_t n)
{
    if (!ligado) return G3D_FALHA;
    if (vaga < 0 || vaga >= GPU3D_VBUFS) return G3D_NAO;
    if (!dados && !bytes && !vbm.tam[vaga]) return G3D_OK;
    /* Un dibujo mandado puede estar leyendo ese búfer (o el sitio que va a ocupar): que termine, con plazo. */
    if (v3_pend && terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
    if (dados) {
        if (!b_vbm.usado || !vbm.tam[vaga] || desloc > vbm.tam[vaga] || n > vbm.tam[vaga] - desloc) return G3D_NAO;
        escrever_b(b_vbm.cpu + vbm.off[vaga] + desloc, (const uint8_t *)dados, n);
        gcn_gfx_3d_escrito();
        v3_subidas++; v3_kb += n >> 10;
        ct.subidas3++; ct.kb3 += n >> 10;
        return G3D_OK;
    }
    g3d_vbmonte_soltar(&vbm, vaga);
    if (!bytes) {
        if (b_vbm.usado && !vbm.n) soltar(&b_vbm);   /* nadie usa búferes: la memoria vuelve a las texturas */
        return G3D_OK;
    }
    if (!b_vbm.usado) {
        uint64_t livre = g3d_arena_livre(&arena_g) / 2u;
        uint32_t t = livre > VBM_MAX ? VBM_MAX : (uint32_t)livre & ~(VBM_MIN - 1u);
        for (; t >= VBM_MIN; t = (t / 2u) & ~(VBM_MIN - 1u))
            if (g3d_buffer_criar(&arena_g, &b_vbm, G3D_BUF_VERTICES, t, 4096)) break;
        if (t < VBM_MIN) return G3D_NAO;
        g3d_vbmonte_iniciar(&vbm, t - VBM_GUARDA);
        if (!v3_montes++) klog("[GPU3D] gcn: 3d v3: monton de vertices de %u KB en el MC %x:%x\n", t >> 10, (uint32_t)(b_vbm.gpu >> 32), (uint32_t)b_vbm.gpu);
    }
    if (!g3d_vbmonte_criar(&vbm, vaga, bytes)) {
        if (!vbm.n) soltar(&b_vbm);
        return G3D_NAO;      /* la capa expulsa el búfer que lleva más tiempo sin usarse y repite */
    }
    return G3D_OK;
}

/* Un array del dibujo: dónde empieza («primeiro» vértices más allá) y cuánto puede leer la GPU: hasta el final del
 * vértice «ult», que tiene que caber en su hueco (la capa ya comprobó que cabe en lo subido). */
static bool atrib3(gcn3d_v3_atrib_t *o, const gpu3d_atrib_t *a, uint32_t primeiro, uint32_t ult)
{
    static const uint8_t fmt[6] = { 0xFF, 0xFF, GCN3D_FMT_FLOAT2, GCN3D_FMT_FLOAT3, GCN3D_FMT_FLOAT4, GCN3D_FMT_RGBA8 };
    if (a->formato > G3D_AT_UBYTE4N || fmt[a->formato] == 0xFF || a->vaga >= GPU3D_VBUFS || !vbm.tam[a->vaga] || a->passo < 4 || (a->passo & 3) ||
        (a->desloc & 3u)) return false;
    uint64_t des = (uint64_t)a->desloc + (uint64_t)primeiro * a->passo, precisa = (uint64_t)ult * a->passo + gcn3d_fmt_bytes(fmt[a->formato]);
    if (des + precisa > vbm.tam[a->vaga]) return false;
    *o = (gcn3d_v3_atrib_t){ b_vbm.gpu + vbm.off[a->vaga] + des, (uint32_t)precisa, a->passo, fmt[a->formato] };
    return true;
}

static int gcn_desenhar3(const g3d_desenho3_t *d, g3d_vala_t *vala)
{
    if (!ligado || !tem_alvo) return G3D_FALHA;
    const gpu3d_transf_t *t = d->t;
    const gpu3d_desenho3_t *g = &d->d;
    bool idx = g->indices != GPU3D_SEM_INDICES;
    if (!b_vbm.usado || (t->flags & G3D3_LUZ) || ((t->flags & G3D3_NEBLINA) && t->neb_modo != G3D_NEB_LINEAR) || g->modo > G3D_PRIM_ABANICO || g->n < 3 ||
        g->n > GPU3D_MAX_VERT3 || (g->modo == G3D_PRIM_TRIANGULOS && g->n % 3u) || t->descarte > G3D_DESC_NEG || (idx && (dep & DEP_SEM_IDX))) return G3D_NAO;
    /* la parte de los píxeles: la de v2 */
    gcn3d_estado_t e;
    int tex;
    uint32_t samp, var = 0;
    if (estado2_de(d->e, &e, &tex, &samp) != G3D_OK) return G3D_NAO;
    /* los arrays: sin índices empiezan en «primeiro» y la GPU lee n vértices; con índices, hasta el mayor del búfer */
    gcn3d_v3_atrib_t at[3] = { { 0, 0, 0, 0 }, { 0, 0, 0, 0 }, { 0, 0, 0, 0 } };
    uint32_t prim = idx ? 0u : g->primeiro, ult = idx ? d->max_vert : g->n - 1u;
    if (g->pos.formato == G3D_AT_UBYTE4N || !atrib3(&at[0], &g->pos, prim, ult)) return G3D_NAO;
    if (g->cor_a.formato == G3D_AT_NADA) var |= GCN3D_V3_COR_CONST;
    else if ((g->cor_a.formato != G3D_AT_UBYTE4N && g->cor_a.formato != G3D_AT_FLOAT4) || !atrib3(&at[1], &g->cor_a, prim, ult)) return G3D_NAO;
    if (tex < 0 || g->tc[0].formato == G3D_AT_NADA) var |= GCN3D_V3_TC_CONST;
    else if (g->tc[0].formato == G3D_AT_UBYTE4N || !atrib3(&at[2], &g->tc[0], prim, ult)) return G3D_NAO;
    if (tex >= 0 && (t->flags & G3D3_TEX_MAT(0))) var |= GCN3D_V3_TEX_MAT;
    if (t->flags & G3D3_NEBLINA) var |= GCN3D_V3_NEB(t->flags & G3D3_NEB_MEZCLADA ? 2u : 1u);
    /* los índices: solo los del dibujo, dentro de lo subido a su hueco */
    uint64_t idx_mc = 0;
    if (idx) {
        uint64_t fim = ((uint64_t)g->primeiro + g->n) * 2u;
        if (g->indices >= GPU3D_VBUFS || !vbm.tam[g->indices] || fim > vbm.tam[g->indices] || fim > d->bytes_indices) return G3D_NAO;
        idx_mc = b_vbm.gpu + vbm.off[g->indices] + g->primeiro * 2u;
    }
    int r = por_estado(&e, tex, samp, GCN3D_VS_V3 + var);
    if (r != G3D_OK) return r;
    /* las constantes de la transformación, al búfer de paso (otra vez si cambió o si el búfer volvió a empezar) */
    if (!const3_valido || memcmp(t, &t3_posto, sizeof *t)) {
        static uint32_t c[GCN3D_V3_CONST_DW];
        if (vb_usado + GCN3D_V3_CONST_BYTES > b_vb.bytes && terminar(GPU3D_PRAZO_MS) != G3D_OK) return G3D_FALHA;
        gcn3d_v3_transf_t k = { t->mvp, t->mv, t->flags & G3D3_TEX_MAT(0) ? t->tex[0] : NULL, t->tc_const[0], t->neb_a, t->neb_b, t->neb_cor, t->cor };
        gcn3d_v3_consts(c, &k);
        escrever(b_vb.cpu + vb_usado, c, GCN3D_V3_CONST_BYTES);
        gcn_gfx_3d_escrito();
        const3_mc = b_vb.gpu + vb_usado;
        vb_usado += GCN3D_V3_CONST_BYTES;
        memcpy(&t3_posto, t, sizeof *t);
        const3_valido = true;
        raster3_valido = false;
        v3_transf++; ct.transf3++;
    }
    bool sinc = (dep & DEP_SINC) && v3_sinc < 8u;
    if (!garantir(GCN3D_V3_RASTER_DW + GCN3D_DESENHO3_DW + (sinc ? 64u : 0u))) return falhou("el anillo no admite la entrega");
    if (!modo_v3 || !raster3_valido) {
        gcn3d_v3_raster(&lt, t->vp_escala, t->vp_desloc, t->descarte, (dep & DEP_DESC_INV) != 0);
        modo_v3 = raster3_valido = true;
    }
    if (sinc) gcn_gfx_3d_estat(&lt, false);
    gcn3d_desenho3(&lt, at, const3_mc, g->modo, g->n, idx_mc, g->n);
    v3_pend = true;
    n_desenhos++; ct.desenhos3++; ct.vertices3 += g->n;
    v3_vertices += g->n;
    if (!v3_dibujos++)
        klog("[GPU3D] gcn: 3d v3: primer dibujo desde buferes: %u %s (modo %u), variante %x del VS, posicion en %x (%u bytes, paso %u), "
             "constantes en %x, vista %x %x / %x %x, descarte %u\n", g->n, idx ? "indices" : "vertices", g->modo, var, (uint32_t)at[0].mc, at[0].bytes,
             at[0].passo, (uint32_t)const3_mc, t->vp_escala[0], t->vp_desloc[0], t->vp_escala[1], t->vp_desloc[1], t->descarte);
    TRAZA("dibujo v3: %u %s (modo %u), variante %x, textura %d\n", g->n, idx ? "indices" : "vertices", g->modo, var, tex);
    if (sinc) {
        uint32_t st[11];
        gcn_gfx_3d_estat(&lt, true);
        r = terminar(GPU3D_PRAZO_MS);
        if (r == G3D_OK) gcn_gfx_3d_estat_ler(st);
        klog("[GPU3D] gcn: 3d v3 sinc %u: %u %s (modo %u, variante %x): %s", v3_sinc++, g->n, idx ? "indices" : "vertices", g->modo, var,
             r == G3D_OK ? "bien" : "LA GPU NO TERMINA\n");
        if (r != G3D_OK) return r;
        klog("; IA %u vertices y %u primitivas, VS %u, recorte entran %u y salen %u, PS %u pixeles\n", st[GCN_ESTAT_IA_VERT], st[GCN_ESTAT_IA_PRIM],
             st[GCN_ESTAT_VS], st[GCN_ESTAT_C_INV], st[GCN_ESTAT_C_PRIM], st[GCN_ESTAT_PS]);
    }
    if (vala) {
        if (!submeter()) return falhou("el anillo no admite la entrega");
        *vala = ult_vala;
    }
    return G3D_OK;
}

static int gcn_textura2(const gpu3d_textura2_t *t)
{
    if (!t->dados) return tex_subir((int)t->vaga, 0, 0, NULL);
    if (t->formato != G3D_FMT_ARGB8888 || t->tipo != G3D_TEX_2D || t->face != 0) return G3D_NAO;
    if (t->nivel != 0) return G3D_OK;   /* sin mipmaps: los demás niveles no se usan (no se anuncian) */
    if (t->bytes < (uint64_t)t->larg * t->alt * 4u) return G3D_NAO;
    return tex_subir((int)t->vaga, (int)t->larg, (int)t->alt, (const uint32_t *)t->dados);
}

static int gcn_limpar2(const gpu3d_limpar2_t *l)
{
    if (l->mascara & G3D_LIMPA_EST) return G3D_NAO;
    return limpar_com(l->mascara & 3u, l->cor, gcn3d_f_razao(l->z > 0xFFFFFFu ? 0xFFFFFFu : l->z, 0xFFFFFFu), l->mascara_cor, l->tijera != 0,
                      l->tx, l->ty, l->tl, l->ta);
}

/* ------------------------------------------------------------------ la escena de la autoprueba */

static uint32_t cena_px[GCN3D_CENA_PX];

static void cena_tuberia(uint32_t i)
{
    uint32_t d[11];
    gcn_gfx_3d_estat_ler(d);
    klog("[GPU3D] gcn: escena, dibujo %u: IA %u vertices y %u primitivas, VS %u, recorte entran %u y salen %u, PS %u pixeles\n", i, d[GCN_ESTAT_IA_VERT],
         d[GCN_ESTAT_IA_PRIM], d[GCN_ESTAT_VS], d[GCN_ESTAT_C_INV], d[GCN_ESTAT_C_PRIM], d[GCN_ESTAT_PS]);
}

/* Dibuja la escena con las mismas funciones que usa la capa y la compara. detalle: cada dibujo en su entrega, con los
 * contadores de la tubería. true si sale; en *vivo, si el 3D sigue encendido. */
static bool cena(bool detalle, char *m, int nm)
{
    static uint32_t vv[GCN3D_CENA_VERTS * 8u];
    static const char *const zonas[7] = { "textura", "liso", "cuadrado con Z", "mezcla", "alfa que no debe salir", "alfa que pasa", "niebla" };
    uint32_t tx[GCN3D_CENA_TEX * GCN3D_CENA_TEX];
    gcn3d_cena_des_t ds[GCN3D_CENA_DESENHOS];
    uint64_t t0 = prazo_tsc();
    gcn3d_cena_textura(tx);
    gcn3d_cena_vertices(vv, ds);
    if (gcn_alvo(GCN3D_CENA_LADO, GCN3D_CENA_LADO, 24) != G3D_OK) { snformatar(m, (size_t)nm, "el destino de la escena no se pudo crear"); return false; }
    if (tex_subir(0, GCN3D_CENA_TEX, GCN3D_CENA_TEX, tx) != G3D_OK) { snformatar(m, (size_t)nm, "la textura de la escena no se pudo subir"); return false; }
    /* La CPU deja una marca en el destino: si sigue ahí, la GPU no escribió. */
    g3d_vista_t c = { 0 }, z;
    gcn_vistas(&c, &z);
    if (c.cpu) {
        g3d_vista_encher(&c, G3D_SENTINELA_COR);
        (void)vista_lei(&b_cor, alvo.passo_px * alvo.alt * 4u);
    }
    if (gcn_limpar(3, GCN3D_CENA_FUNDO) != G3D_OK) { snformatar(m, (size_t)nm, "el borrado de la escena no se pudo mandar"); return false; }
    if (detalle && terminar(GPU3D_PRAZO_MS) != G3D_OK) { snformatar(m, (size_t)nm, "el borrado de la escena no termina; anillo parado"); return false; }
    for (uint32_t i = 0; i < GCN3D_CENA_DESENHOS; i++) {
        gcn3d_estado_t e;
        memset(&e, 0, sizeof e);
        e.z_teste = e.z_escrita = ds[i].z; e.z_func = 1;
        e.mezcla = ds[i].mezcla; e.orig_rgb = e.orig_a = G3D_F_ALFA; e.dest_rgb = e.dest_a = G3D_F_UM_MENOS_ALFA;
        e.mascara_cor = 0xF;
        e.ps = (ds[i].tex ? GCN3D_PS_TEX : 0u) | (ds[i].alfa ? GCN3D_PS_ALFA : 0u) | (ds[i].neblina ? GCN3D_PS_NEBLINA : 0u);
        e.func_alfa = G3D_CMP_MAIOR; e.ref_alfa_f = ds[i].alfa ? GCN3D_CENA_REF_ALFA : 0u;
        if (ds[i].neblina) { e.neblina_f[0] = e.neblina_f[1] = 0; e.neblina_f[2] = 0x3F800000u; }
        int r = por_estado(&e, ds[i].tex ? 0 : -1, 1u | 1u << 2, GCN3D_VS_V1);
        if (r == G3D_OK && detalle) gcn_gfx_3d_estat(&lt, false);
        if (r == G3D_OK) r = vertices(vv + ds[i].primeiro * 8u, (int)ds[i].n, GCN3D_VS_V1);
        if (r == G3D_OK && detalle) { gcn_gfx_3d_estat(&lt, true); r = terminar(GPU3D_PRAZO_MS); }
        if (r != G3D_OK) { snformatar(m, (size_t)nm, "el dibujo %u de la escena %s", i, ligado ? "no se pudo mandar" : "no termina; anillo parado"); return false; }
        if (detalle) cena_tuberia(i);
    }
    if (gcn_ler(cena_px, GCN3D_CENA_LADO) != G3D_OK) { snformatar(m, (size_t)nm, "la escena no termina o no se puede leer%s", ligado ? "" : "; anillo parado"); return false; }
    uint32_t us = hw_tsc_khz() ? (uint32_t)((prazo_tsc() - t0) * 1000u / hw_tsc_khz()) : 0;
    gcn3d_cena_res_t r;
    gcn3d_cena_comparar(cena_px, &r);
    /* Lo mismo leído por el BAR 0 (sin caché): las dos vistas de la memoria tienen que coincidir. */
    uint32_t dif = 0, marca = 0;
    for (uint32_t y = 0; y < GCN3D_CENA_LADO; y++)
        for (uint32_t x = 0; x < GCN3D_CENA_LADO; x++) {
            uint32_t p = ((volatile uint32_t *)b_cor.cpu)[y * alvo.passo_px + x] & 0x00FFFFFFu;
            if (p != cena_px[y * GCN3D_CENA_LADO + x]) dif++;
            if (cena_px[y * GCN3D_CENA_LADO + x] == G3D_SENTINELA_COR) marca++;
        }
    klog("[GPU3D] gcn: escena (%s): %u pixeles iguales a la referencia y %u distintos (%u con el color del borrado, %u con la marca de la CPU) en %u us; "
         "esquina %x, (32,8) %x, (40,40) %x, (16,48) %x; por el BAR 0, %u distintos de lo leido por la RAM\n", detalle ? "por pasos" : "de una vez",
         r.iguais, r.diferentes, r.fundo, marca, us, cena_px[0], cena_px[8u * 64u + 32u], cena_px[40u * 64u + 40u], cena_px[48u * 64u + 16u], dif);
    if (!r.bem) {
        char l[33];
        klog("[GPU3D] gcn: escena: el primero distinto en %u,%u: leido %x, esperado %x; por zonas:", r.x, r.y, r.lido, r.esperado);
        for (uint32_t i = 0; i < 7u; i++) klog(" %s %u%s", zonas[i], r.por_zona[i], i < 6u ? "," : "\n");
        klog("[GPU3D] gcn: escena, el destino (un caracter por 2x4 pixeles; . igual, X distinto):\n");
        for (uint32_t f = 0; f < 16u; f++) { gcn3d_cena_linha(cena_px, f, l); klog("[GPU3D] gcn:   %s\n", l); }
        snformatar(m, (size_t)nm, "%u pixeles distintos de la referencia (el primero en %u,%u: %x por %x)", r.diferentes, r.x, r.y, r.lido, r.esperado);
        return false;
    }
    if (dif) { snformatar(m, (size_t)nm, "lo leido por la RAM y por el BAR 0 no coincide (%u pixeles)", dif); return false; }
    return true;
}

static bool cena_correr(bool detalle, const char *quando)
{
    char m[160] = "";
    bool estava = ligado;
    if (!ligado && ligar(m, sizeof m) != G3D_OK) {
        klog("[GPU3D] gcn: escena (%s): FALLO: el 3D no se enciende: %s\n", quando, m);
        return false;
    }
    bool ok = cena(detalle, m, sizeof m);
    if (ok && ligado) {
        /* Otra vez con las variantes del PS en otros trozos (montadas al revés): cada trozo pasa a tener otro código. Si la
         * caché de instrucciones no se invalidara, unas ondas correrían el sombreador viejo (pasó en el 745 G3). */
        static const gcn3d_comb_t sem = { 0 };
        if (terminar(GPU3D_PRAZO_MS) == G3D_OK) {
            ps_n = GCN3D_N_VS;
            est_valido = false;
            (void)ps_trozo(GCN3D_PS_NEBLINA, 0, &sem);
            (void)ps_trozo(GCN3D_PS_ALFA, G3D_CMP_MAIOR, &sem);
            (void)ps_trozo(GCN3D_PS_TEX, 0, &sem);
            ok = cena(false, m, sizeof m);
            if (!ok) { char m2[160]; snformatar(m2, sizeof m2, "con los sombreadores en otros trozos: %s", m); snformatar(m, sizeof m, "%s", m2); }
        } else ok = false;
    }
    cena_feita = true;
    cena_bem = ok;
    if (ok) klog("[GPU3D] gcn: escena (%s): BIEN: %u pixeles dibujados por la GPU iguales a la referencia (vertices de un bufer, textura, Z, mezcla, "
                 "alfa y niebla; %u dibujos; y otra vez con los sombreadores en otros trozos)\n", quando, GCN3D_CENA_PX, GCN3D_CENA_DESENHOS);
    else klog("[GPU3D] gcn: escena (%s): FALLO: %s; el anillo %s\n", quando, m, gcn_gfx_ativo() ? "sigue en marcha" : "esta parado");
    if (ligado) {
        (void)tex_subir(0, 0, 0, NULL);
        if (!estava) gcn_desligar();
        else tem_alvo = false;   /* quien lo tuviera abierto pedirá su destino otra vez */
    }
    return ok;
}

/* Al arrancar con «kconfig gfx_gcn=3d», con el anillo ya en marcha (acel_gcn_sdma.c). */
void gpu3d_gcn_arranque(void)
{
    (void)cena_correr(false, "al arrancar");
}

/* «acel2d gcn escena» (0) y «acel2d gcn escena-pasos» (1): la escena a mano, con el anillo en marcha (también con
 * gfx_gcn=anillo o triangulo: quien lo pide ya eligió probar el GFX) y el motor 3D libre. */
bool gpu3d_gcn_op(int op)
{
    if (!gcn_gfx_ativo()) { klog("[GPU3D] gcn: escena: el anillo GFX no esta en marcha (kconfig gfx_gcn=3d, o anillo o triangulo, y reiniciar)\n"); return false; }
    if (ligado) { klog("[GPU3D] gcn: escena: el 3D esta en uso (cierra el programa o «gpu3d apagar»)\n"); return false; }
    return cena_correr(op == 1, op == 1 ? "a mano, por pasos" : "a mano");
}

/* «acel2d gcn traza» (2): las 300 llamadas siguientes al driver, al registro. «acel2d gcn cuentas» (3): tiempos y
 * cuentas desde la última vez (y a cero). «presentar-si» (4) y «presentar-no» (5): permitir la copia directa a la pantalla. */
bool gpu3d_gcn_medidas(int op)
{
    if (op == 2) { traza = 300; klog("[GPU3D] gcn: 3d traza: las 300 llamadas siguientes\n"); return true; }
    if (op == 4 || op == 5) {
        apres_ativa = op == 4;
        apres_v4_nao = op == 5;        /* D685: también el de v4 (ese vale ya, sin volver a encender) */
        if (op == 4) apres_v4_mal = false;
        klog("[GPU3D] gcn: 3d presentar directo (D432): %s; vale desde el proximo «gpu3d encender» (el de v4, D685: %s, ya)\n",
             apres_ativa ? "PERMITIDO (prueba)" : "apagado", apres_v4_nao ? "apagado" : "permitido");
        return true;
    }
    gcn_gfx_3d_log("cuentas");
    klog("[GPU3D] gcn: 3d cuentas: presentaciones con pixeles distintos: %u\n", n_apres_mal);
    klog("[GPU3D] gcn: 3d cuentas: %u dibujos (%u vertices, %u cambios de estado), %u limpiezas, %u entregas, %u esperas (%u us en total), "
         "%u texturas subidas (%u KB, %u us), %u cuadros leidos (%u us, de ellos %u esperando la valla), %u presentados (%u us)\n", ct.desenhos, ct.vertices,
         ct.estados, ct.limpar, ct.entregas, ct.esperas, ct.us_espera, ct.tex, ct.tex_kb, ct.us_tex, ct.ler, ct.us_ler, ct.us_ler_valla, ct.apres, ct.us_apres);
    klog("[GPU3D] gcn: 3d cuentas: v3 (D640): %u dibujos desde buferes (%u vertices), %u transformaciones, %u subidas (%u KB); monton %u KB, %u usados en %u buferes\n",
         ct.desenhos3, ct.vertices3, ct.transf3, ct.subidas3, ct.kb3, b_vbm.usado ? vbm.total >> 10 : 0u, vbm.usado >> 10, (uint32_t)vbm.n);
    memset(&ct, 0, sizeof ct);
    return true;
}

#include "gpu3d_gcn_v4.inc"

/* Para la capa: ¿se eligió el 3D de GCN y pasó la escena del arranque? */
int gpu3d_gcn_disponible(void) { return gcn_gfx_modo(kconf_valor(KC_GFX_GCN)) != 4 ? 0 : !gcn_gfx_ativo() ? 1 : cena_feita && !cena_bem ? 2 : 3; }

const gpu3d_driver_t gpu3d_gcn = {
    "gcn", gcn_iniciar, gcn_alvo, gcn_limpar, gcn_textura, gcn_desenhar, gcn_esperar, gcn_ler, gcn_desligar, gcn_detalle, gcn_memoria,
    "gcn", faixas, (int)(sizeof faixas / sizeof faixas[0]), gcn_vistas,
    gcn_capacidades, gcn_desenhar2, gcn_textura2, gcn_limpar2, NULL,
    gcn_apresentar,                 /* D432 */
    gcn_vbuf, gcn_desenhar3,        /* D640: gpu3d v3 */
    &gcn_v4,                        /* D642: gpu3d v4 */
};
