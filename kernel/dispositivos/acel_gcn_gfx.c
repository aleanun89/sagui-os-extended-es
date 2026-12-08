// SPDX-License-Identifier: GPL-2.0-or-later
/* acel_gcn_gfx.c - el anillo GFX de Carrizo (gfx8) para el 3D de la r3c (D618). Ver gcn_gfx.h.
 *
 * Como Linux 4.13 gfx_v8_0.c con fw_load_type 0 (la carga directa que ya funcionó con el SDMA en la r2):
 *   1. solo leer: CP, GRBM y RLC (si la GPU está ocupada o lee todo unos, no se toca nada);
 *   2. el microcódigo del PFP, el CE y el ME del ramdisk (cabecera, tamaño y CRC-32 de linux-firmware);
 *   3. guardar lo que se va a cambiar, parar el CP (HALT, 50 us) y cargarlo (gcn_cp_carregar);
 *   4. el anillo 0 (gfx_v8_0_cp_gfx_resume): VMID 0, sin doorbell ni interrupciones, puntero de lectura a la página de
 *      control; arrancar el CP y mandar el arranque del GFX (gfx_v8_0_cp_gfx_start sin la tabla del estado limpio);
 *   5. pruebas, cada una con su plazo y su línea: SCRATCH_REG0 por SET_UCONFIG_REG (gfx_v8_0_ring_test_ring),
 *      WRITE_DATA a la página de control y una valla EVENT_WRITE_EOP; después, lo que tarda una valla vacía.
 * D625 (fallo en el 745 G3, 2026-12-04: el PFP se quedaba ocupado en el arranque con el RLC parado y el «clock/power
 * gating» de la BIOS encendidos, y el reintento no podía salir bien con el CP ya colgado): antes del CP, como
 * gfx_v8_0_hw_init, los relojes (MGCG forzado, CGCG y PG fuera) y el RLC en marcha si estaba parado; el puntero de
 * escritura también en memoria (CP_RB_WPTR_POLL_ADDR); la prueba 0 manda solo el registro, sin el arranque del GFX, para
 * separar «el CP no lee el anillo» de «se cuelga en el arranque»; y si el CP se queda colgado, su reinicio
 * (gfx_v8_0_soft_reset) antes de dejarlo todo como estaba. Si algo falla: el CP parado y todo como estaba.
 * El anillo, la página de control y lo demás van en la memoria robada (VRAM del MC, VMID 0): el CP los lee igual que el
 * SDMA lee su anillo en la r2, con la GART encendida o sin ella.
 * D629 (segunda prueba en el 745 G3: con D625 la prueba 0 sigue sin pasar, CPF_STALLED_STAT1 = RING_FETCHING_DATA y
 * las tres cabeceras deadbeef: el CPF pidió el anillo y ni el PFP ni el ME decodificaron nada): a diferencia del SDMA,
 * el CP lee la memoria por la caché L2 del GFX (TCIU -> TCC -> MC), que la BIOS nunca usa. Ahora, como
 * gfx_v8_0_init_golden_registers y gfx_v8_0_gpu_init: los registros «de oro» de Carrizo (TCC_CTRL, TCC_EXE_DISABLE,
 * TCP_ADDR_CONFIG, TCP_CHAN_STEER_LO, GB_ADDR_CONFIG si no cuadra con el HDP, GRBM_GFX_INDEX en difusión...), el MEC
 * parado (gfx_v8_0_cp_compute_enable(false)) y GMCON_DEBUG sin GFX_STALL si la BIOS lo dejó puesto; todo se guarda y
 * vuelve. Y más diagnóstico: el camino de memoria del GFX antes de tocar nada, el microcódigo leído de vuelta, el CP
 * recién soltado sin paquetes, y al fallar la cola del CP (CSF_STAT, ROQ_AVAIL, ROQ_RB_STAT...) con una conclusión
 * («no le llegan los datos» frente a «el PFP no los toma»).
 * D629, tercera prueba (el PFP no toma el anillo; la lectura de vuelta resultó no valer: UCODE_DATA da la última palabra
 * escrita; RLC_STAT y RLC_GPM_STAT no cambian al encender el RLC): con el SMU (sin «smu_gcn=no»), el GFX se mantiene
 * encendido (VDDGFX y CU sin apagarse) antes del RLC; si la prueba 0 falla con lo cargado por registros, el CP se para
 * (y se reinicia si se colgó), el microcódigo del CE, el PFP, el ME y el RLC se carga por el SMU como Linux en Carrizo
 * (smu8_request_smu_load_fw) y se prueba otra vez. Al soltar, las funciones del SMU vuelven como estaban.
 * D629, cuarta prueba (con lo del SMU el CP consume el anillo, pero SET_UCONFIG_REG no deja nada en SCRATCH_REG0): las
 * pruebas 0 y 1 mandan varias formas de escribir, cada una sola con su plazo y su línea (SET_UCONFIG_REG, WRITE_DATA a un
 * registro por el ME y por el PFP, WRITE_DATA a la memoria, la valla EOP y COPY_DATA del registro a la memoria), la 1
 * tras el arranque del GFX; y del RLC, si su reloj cuenta y si su microcódigo contesta al modo seguro. */
#include "acel2d.h"
#include "console.h"
#include "gcn_gfx.h"
#include "gcn_pm4.h"
#include "gcn_isa.h"
#include "gcn_smu8.h"
#include "gcn_tri.h"
#include "texto.h"

#define R(x)              ((x) * 4u)       /* registro en palabras -> desplazamiento en el BAR 5 */
#define ANEL_DW           (GCN_GFX_ANEL_BYTES / 4u)
#define ALINHAR_DW        256u             /* gfx_v8_0_ring_funcs_gfx.align_mask + 1 */
#define CTRL_RPTR         (GCN_GFX_CTRL / 4u)
#define CTRL_WPTR         (CTRL_RPTR + 8u)    /* D625: copia del puntero de escritura (CP_RB_WPTR_POLL_ADDR) */
#define CTRL_DADOS        (CTRL_RPTR + 64u)
#define CTRL_VALLA        (CTRL_RPTR + 128u)
#define CTRL_COPIA        (CTRL_RPTR + 192u)   /* D629: COPY_DATA de SCRATCH_REG0 */
#define CTRL_ESTAT        (CTRL_RPTR + 256u)   /* D634: dos muestras de los contadores de la tubería (22 palabras cada una) */
#define CTRL_REGS         (CTRL_RPTR + 320u)   /* D634: registros leídos por el CP con COPY_DATA */
/* D634 (revisión): lo del triángulo cabe en la zona libre y en la página de control, sin pisar la carga del SMU. */
_Static_assert(GCN_TRI_OFF_VS >= GCN_GFX_LIVRE && GCN_TRI_OFF_PS2 + 512u <= GCN_TRI_OFF_ALVO &&
               GCN_TRI_OFF_ALVO + GCN_TRI_PIXELS * 4u <= GCN_GFX_SMU_TOC, "la disposicion del triangulo en la zona del GFX");
_Static_assert(CTRL_ESTAT + GCN_TRI_ESTAT_BYTES / 2u <= CTRL_REGS && CTRL_REGS + 6u <= CTRL_RPTR + 1024u,
               "las muestras de los contadores y los registros leidos por el CP, dentro de la pagina de control");
#define PRAZO_MS          10u              /* adev->usec_timeout de amdgpu: 100 ms; aquí 10, el CP contesta en us */
#define RASTER_CARRIZO    0x00000002u
#define MAX_CONTEXTOS     8u               /* gfx.config.max_hw_contexts de Carrizo */

static gcn_gfx_ctx_t cx;
static bool ativo, programado, rlc_ligado_aqui;
static uint32_t wptr, seq, est_vallas, est_falhas;
static uint32_t us_valla_vazia;
/* Lo que había antes (para dejarlo igual). */
static uint32_t o_me_cntl, o_rb_cntl, o_rb_base, o_rb_base_hi, o_rptr_addr, o_rptr_addr_hi, o_int_cntl, o_doorbell;
static uint32_t o_rb_vmid, o_wptr_delay, o_max_ctx, o_rlc_cntl, o_poll_lo, o_poll_hi, o_wptr;
static gcn_gfx_relogios_t relogios;   /* D625: CG, PG y POLL_CNTL de la BIOS */
static bool relogios_fixados;
static gcn_gfx_ouro_t ouro;           /* D629: los registros de oro y lo que había */
static uint32_t o_mec_cntl, o_gmcon;  /* D629: MEC y GMCON_DEBUG de la BIOS */
static bool mec_parado_aqui, gmcon_tocado;
static bool smu_gfx_aqui;            /* D629: el SMU mantiene el GFX encendido a petición nuestra (vuelve al soltar) */
static uint32_t o_tile8, o_fifo;     /* D634: GB_TILE_MODE8 y PA_SC_FIFO_SIZE como estaban (en frío, basura de la BIOS;
                                      * tras un reinicio en caliente, el 4 de la sesión anterior: los dos dan igual, solo el
                                      * triángulo usa el índice 8 y el SDMA y la pantalla no leen la tabla de mosaicos) */
static bool tri_tocado;
static bool tri_pronto;              /* D637: el triángulo salió BIEN y su estado sigue puesto: se puede repetir el dibujo */
static gcn_cg_t cg;                  /* D637: el «clock gating» del GFX encendido aquí (vuelve en devolver()) */
static gcn_fw_t fw_pfp, fw_ce, fw_me, fw_rlc;
static const uint8_t *b_pfp, *b_ce, *b_me, *b_rlc;

static void parar_cp(void);
static bool esperar_que(bool reg, uint32_t i, uint32_t masc, uint32_t v, bool igual, uint32_t *us, uint32_t *ultimo);
/* D629: nunca fuera de la ventana del BAR 5 (antes, con 128 KB mapeados, se leía y escribía la memoria de al lado). */
static inline uint32_t rd(uint32_t reg_dw) { return R(reg_dw) < GCN_GFX_MMIO_TAM ? *(volatile uint32_t *)(cx.mmio + R(reg_dw)) : 0xFFFFFFFFu; }
static inline void wr(uint32_t reg_dw, uint32_t v) { if (R(reg_dw) < GCN_GFX_MMIO_TAM) *(volatile uint32_t *)(cx.mmio + R(reg_dw)) = v; }

/* Pausa con el TSC, acotada también por vueltas (si el TSC no se conoce, us_desde da 0). */
static void pausa(uint32_t us)
{
    uint64_t t0 = cx.tsc();
    for (uint32_t i = 0; i < 4000000u && cx.us_desde(t0) < us; i++) __asm__ volatile("pause");
}

static uint32_t io_rd(void *c, uint32_t r) { (void)c; return rd(r); }
static void io_wr(void *c, uint32_t r, uint32_t v) { (void)c; wr(r, v); }
static void io_pausa(void *c, uint32_t us) { (void)c; pausa(us); }
static const gcn_cp_io_t cp_io = { NULL, io_rd, io_wr, io_pausa };

static uint32_t ctrl(uint32_t i) { cx.hdp_invalidar(); return cx.cpu[i]; }

static void estado(const char *que)
{
    cx.hdp_invalidar();
    klog("[GPU3D] gcn: %s: CP_ME_CNTL %x, CP_STAT %x, GRBM_STATUS %x, GRBM_STATUS2 %x, RLC_CNTL %x, RLC_STAT %x, RB0_CNTL %x, "
         "RB0_BASE %x:%x, RPTR %x (en memoria %x), WPTR %x, SCRATCH_REG0 %x\n", que, rd(GCN_mmCP_ME_CNTL), rd(GCN_mmCP_STAT),
         rd(GCN_mmGRBM_STATUS), rd(GCN_mmGRBM_STATUS2), rd(GCN_mmRLC_CNTL), rd(GCN_mmRLC_STAT), rd(GCN_mmCP_RB0_CNTL),
         rd(GCN_mmCP_RB0_BASE_HI), rd(GCN_mmCP_RB0_BASE), rd(GCN_mmCP_RB0_RPTR), cx.cpu[CTRL_RPTR], rd(GCN_mmCP_RB0_WPTR),
         rd(GCN_mmSCRATCH_REG0));
}

/* D625: lo que dice el CP por dentro cuando no avanza (solo lee): qué bloques están ocupados y la última cabecera
 * que vio cada parte (PFP, ME, CE): dice en qué paquete se ha quedado. */
static void diagnostico(const char *que)
{
    char n[160];
    uint32_t st = rd(GCN_mmCP_STAT), hp = rd(GCN_mmCP_PFP_HEADER_DUMP), hm = rd(GCN_mmCP_ME_HEADER_DUMP), hc = rd(GCN_mmCP_CE_HEADER_DUMP);
    gcn_cp_stat_nomes(st, n, sizeof n);
    klog("[GPU3D] gcn: CP por dentro (%s): CP_STAT %x (ocupados: %s), CP_BUSY_STAT %x, CP_STALLED_STAT1/2/3 %x %x %x, "
         "CPF_STATUS %x, CPF_BUSY_STAT %x, CPF_STALLED_STAT1 %x\n", que, st, n, rd(GCN_mmCP_BUSY_STAT), rd(GCN_mmCP_STALLED_STAT1),
         rd(GCN_mmCP_STALLED_STAT2), rd(GCN_mmCP_STALLED_STAT3), rd(GCN_mmCP_CPF_STATUS), rd(GCN_mmCP_CPF_BUSY_STAT),
         rd(GCN_mmCP_CPF_STALLED_STAT1));
    klog("[GPU3D] gcn: ultima cabecera vista: PFP %x (%s), ME %x (%s), CE %x (%s); RLC_CNTL %x, CGCG_CGLS_CTRL %x, PG_CNTL %x, "
         "MGCG_OVERRIDE %x\n", hp, gcn_pm4_nome(hp), hm, gcn_pm4_nome(hm), hc, gcn_pm4_nome(hc), rd(GCN_mmRLC_CNTL),
         rd(GCN_mmRLC_CGCG_CGLS_CTRL), rd(GCN_mmRLC_PG_CNTL), rd(GCN_mmRLC_CGTT_MGCG_OVERRIDE));
    /* D629: las colas del CP (si el anillo llegó o no), otras tres lecturas de las cabeceras (pueden ser una cola de las
     * últimas) y lo que dice la memoria virtual (un fallo del contexto 0 diría que el CP leyó fuera). */
    gcn_cp_foto_t f = { st, rd(GCN_mmCP_CSF_STAT), rd(GCN_mmCP_ROQ_AVAIL), rd(GCN_mmCP_ROQ_RB_STAT), rd(GCN_mmCP_CE_ROQ_RB_STAT),
                        rd(GCN_mmCP_MEQ_AVAIL), rd(GCN_mmCP_CPF_STALLED_STAT1), hp, hm, hc, rd(GCN_mmCP_RB0_RPTR), wptr };
    klog("[GPU3D] gcn: colas del CP (%s): CSF_STAT %x (%u lecturas pedidas, %u huecos), ROQ_AVAIL %x (%u palabras del anillo "
         "en la cola del PFP), ROQ_RB_STAT %x, CE_ROQ_RB_STAT %x, MEQ_AVAIL %x, MEQ_STAT %x\n", que, f.csf_stat,
         (f.csf_stat >> 8) & 0x1FFu, f.csf_stat & 0xFu, f.roq_avail, f.roq_avail & 0x7FFu, f.roq_rb, f.ce_roq_rb, f.meq_avail,
         rd(GCN_mmCP_MEQ_STAT));
    klog("[GPU3D] gcn: mas del CP (%s): STQ_AVAIL %x, CNTX_STAT %x, ROQ_THRESHOLDS %x, MEQ_THRESHOLDS %x, CP_MEC_CNTL %x, "
         "CPC_STATUS %x\n", que, rd(GCN_mmCP_STQ_AVAIL), rd(GCN_mmCP_CNTX_STAT), rd(GCN_mmCP_ROQ_THRESHOLDS),
         rd(GCN_mmCP_MEQ_THRESHOLDS), rd(GCN_mmCP_MEC_CNTL), rd(GCN_mmCP_CPC_STATUS));
    uint32_t hp2 = rd(GCN_mmCP_PFP_HEADER_DUMP), hp3 = rd(GCN_mmCP_PFP_HEADER_DUMP), hm2 = rd(GCN_mmCP_ME_HEADER_DUMP);
    uint32_t hm3 = rd(GCN_mmCP_ME_HEADER_DUMP);
    klog("[GPU3D] gcn: memoria (%s): VM_CONTEXT0 fallo %x (cliente %x, direccion %x), GMCON_DEBUG %x, RLC_GPM_STAT %x, "
         "CP_PWR_CNTL %x, cabeceras otra vez: PFP %x %x, ME %x %x\n", que, rd(GCN_mmVM_CTX0_FALHA_ESTADO),
         rd(GCN_mmVM_CTX0_FALHA_CLIENTE), rd(GCN_mmVM_CTX0_FALHA_END), rd(GCN_mmGMCON_DEBUG), rd(GCN_mmRLC_GPM_STAT),
         rd(GCN_mmCP_PWR_CNTL), hp2, hp3, hm2, hm3);
    char c[256];
    gcn_cp_diagnosticar(&f, c, sizeof c);
    klog("[GPU3D] gcn: conclusion (%s): %s\n", que, c);
    /* D629, cuarta prueba: CP_STALLED_STAT1 por nombres y MEQ_STAT partido (MEQ_RPTR 9:0, MEQ_WPTR 25:16: iguales = la
     * cola del ME vacía, todo lo que le pasó el PFP ya lo tomó). */
    uint32_t s1 = rd(GCN_mmCP_STALLED_STAT1), mq = rd(GCN_mmCP_MEQ_STAT);
    gcn_cp_parado_nomes(s1, c, sizeof c);
    klog("[GPU3D] gcn: CP_STALLED_STAT1 %x (%s); MEQ_STAT %x: el ME leyo %u de %u palabras de su cola%s\n", s1, c, mq, mq & 0x3FFu,
         (mq >> 16) & 0x3FFu, (mq & 0x3FFu) == ((mq >> 16) & 0x3FFu) ? " (vacia: el ME tomo todo lo que le paso el PFP)" : "");
}

/* D629: si el GFX está encendido (solo lee). RLC_GPM_STAT lo escribe el microcódigo del RLC: con el RLC parado (como lo
 * deja la BIOS) es lo que quedó del último arranque y no vale; si cambia tras encender el RLC, sí. VDDGFX lo da el SMU. */
static void energia_gfx(const char *que)
{
    uint32_t g = rd(GCN_mmRLC_GPM_STAT), v = cx.vid_gfx ? cx.vid_gfx() : 0xFFFFFFFFu;
    bool rlc = (rd(GCN_mmRLC_CNTL) & GCN_RLC_F32) != 0;
    char t[48];
    if (v == 0xFFFFFFFFu) snformatar(t, sizeof t, "sin saber (sin el SMU)");
    else snformatar(t, sizeof t, "%u mV (VID %x)", (6200u - (v >> 24) * 25u) / 4u, v >> 24);
    klog("[GPU3D] gcn: energia del GFX (%s): VDDGFX %s; RLC_GPM_STAT %x (segun el RLC: GFX %s, reloj %s%s), RLC_CNTL %x, "
         "RLC_STAT %x\n", que, t, g, (g & 2u) ? "encendido" : "APAGADO", (g & 4u) ? "encendido" : "APAGADO",
         rlc ? "" : "; el RLC esta parado: no vale", rd(GCN_mmRLC_CNTL), rd(GCN_mmRLC_STAT));
}

/* D629: el camino de memoria del GFX (solo lee): lo que el CP necesita para leer el anillo y que el SDMA no usa. */
static void memoria_gfx(const char *que)
{
    klog("[GPU3D] gcn: memoria del GFX (%s): GMCON_DEBUG %x, GB_ADDR_CONFIG %x (HDP %x, DMIF %x), TCC_CTRL %x, TCC_EXE_DISABLE %x, "
         "TCP_ADDR_CONFIG %x, TCP_CHAN_STEER %x:%x, GRBM_CNTL %x, GRBM_GFX_INDEX %x\n", que, rd(GCN_mmGMCON_DEBUG),
         rd(GCN_mmGB_ADDR_CONFIG), rd(GCN_mmHDP_ADDR_CONFIG), rd(GCN_mmDMIF_ADDR_CALC), rd(GCN_mmTCC_CTRL), rd(GCN_mmTCC_EXE_DISABLE),
         rd(GCN_mmTCP_ADDR_CONFIG), rd(GCN_mmTCP_CHAN_STEER_HI), rd(GCN_mmTCP_CHAN_STEER_LO), rd(GCN_mmGRBM_CNTL), rd(GCN_mmGRBM_GFX_INDEX));
    klog("[GPU3D] gcn: memoria virtual del GFX (%s): L1_TLB_CNTL %x, VM_CONTEXT0_CNTL %x, apertura %x-%x, ATC apertura0 %x-%x "
         "(CNTL %x), ATC_L2_CNTL %x\n", que, rd(GCN_mmMC_VM_MX_L1_TLB_CNTL), rd(GCN_mmVM_CONTEXT0_CNTL), rd(GCN_mmMC_VM_SYS_APERT_LOW),
         rd(GCN_mmMC_VM_SYS_APERT_HIGH), rd(GCN_mmATC_VM_APERT0_LOW), rd(GCN_mmATC_VM_APERT0_HIGH), rd(GCN_mmATC_VM_APERT0_CNTL),
         rd(GCN_mmATC_L2_CNTL));
    energia_gfx(que);
    klog("[GPU3D] gcn: relojes del GFX (%s): CP_PWR_CNTL %x, CP_MEM_SLP_CNTL %x, CP_MEC_CNTL %x, CGTT_CP %x, CGTT_CPF %x, "
         "CGTT_TCI %x, TCC_CGTT %x\n", que, rd(GCN_mmCP_PWR_CNTL), rd(GCN_mmCP_MEM_SLP_CNTL), rd(GCN_mmCP_MEC_CNTL),
         rd(GCN_mmCGTT_CP_CLK_CTRL), rd(GCN_mmCGTT_CPF_CLK_CTRL), rd(GCN_mmCGTT_TCI_CLK_CTRL), rd(GCN_mmTCC_CGTT_SCLK_CTRL));
}

/* D629: los registros de oro, el MEC parado y GMCON_DEBUG sin GFX_STALL (con el CP parado, tras los relojes). */
static void fixar_ouro(void)
{
    uint32_t n = gcn_gfx_ouro_aplicar(&cp_io, &ouro);
    klog("[GPU3D] gcn: registros de oro de Carrizo (gfx_v8_0_init_golden_registers): %u de %u cambiados%s\n", n, ouro.n,
         n ? " (antes -> ahora, leido de vuelta):" : " (la BIOS ya los tenia)");
    /* Seis por línea (el registro del kernel corta a 512 caracteres). */
    char l[400];
    uint32_t k = 0, c = 0;
    for (uint32_t i = 0; i <= ouro.n; i++) {
        if (i < ouro.n && ouro.antes[i] != ouro.depois[i]) {
            snformatar(l + k, sizeof l - k, "%s%s %x -> %x", k ? ", " : "", gcn_gfx_ouro_nome(ouro.reg[i]), ouro.antes[i], rd(ouro.reg[i]));
            while (l[k]) k++;
            c++;
        }
        if (c && (c == 6 || i == ouro.n)) { klog("[GPU3D] gcn:   %s\n", l); k = c = 0; l[0] = 0; }
    }
    o_mec_cntl = rd(GCN_mmCP_MEC_CNTL);
    mec_parado_aqui = (o_mec_cntl & GCN_MEC_PARADO) != GCN_MEC_PARADO;
    if (mec_parado_aqui) {
        wr(GCN_mmCP_MEC_CNTL, o_mec_cntl | GCN_MEC_PARADO);
        pausa(50);
    }
    o_gmcon = rd(GCN_mmGMCON_DEBUG);
    gmcon_tocado = o_gmcon != 0xFFFFFFFFu && (o_gmcon & GCN_GMCON_GFX_PARAR);
    if (gmcon_tocado) wr(GCN_mmGMCON_DEBUG, o_gmcon & ~GCN_GMCON_GFX_PARAR);
    if (mec_parado_aqui) klog("[GPU3D] gcn: MEC parado como gfx_v8_0_cp_compute_enable(false): CP_MEC_CNTL %x -> %x\n", o_mec_cntl,
                              rd(GCN_mmCP_MEC_CNTL));
    if (gmcon_tocado) klog("[GPU3D] gcn: GMCON_DEBUG %x -> %x: la BIOS dejo GFX_STALL/GFX_CLEAR (el GFX no podia leer la memoria)\n",
                           o_gmcon, rd(GCN_mmGMCON_DEBUG));
}

static void devolver_ouro(void)
{
    if (gmcon_tocado) { wr(GCN_mmGMCON_DEBUG, o_gmcon); gmcon_tocado = false; }
    if (mec_parado_aqui) { wr(GCN_mmCP_MEC_CNTL, o_mec_cntl); mec_parado_aqui = false; }
    gcn_gfx_ouro_devolver(&cp_io, &ouro);
}

/* D625: si el CP se ha quedado colgado (GRBM_STATUS/2 ocupados con el CP parado), su reinicio como
 * gfx_v8_0_soft_reset; si no, nada. Con el CP y el RLC parados. */
static void reiniciar_se_colgado(const char *que)
{
    uint32_t g = rd(GCN_mmGRBM_STATUS), g2 = rd(GCN_mmGRBM_STATUS2), bits = gcn_cp_reinicio_bits(g, g2);
    if (!bits) return;
    gcn_cp_reiniciar(&cp_io, bits);
    klog("[GPU3D] gcn: el CP estaba colgado %s (GRBM_STATUS %x, GRBM_STATUS2 %x): reiniciado (GRBM_SOFT_RESET %x); ahora "
         "CP_STAT %x, GRBM_STATUS %x, GRBM_STATUS2 %x\n", que, g, g2, bits, rd(GCN_mmCP_STAT), rd(GCN_mmGRBM_STATUS), rd(GCN_mmGRBM_STATUS2));
}

/* D629: el microcódigo del CP leído de vuelta (el del RLC no: con el RLC en marcha no se toca su puerto), con una línea de resumen y otra con lo que dice si la lectura
 * es fiable (las cuatro primeras palabras, ADDR tras leer y si lo leído está en otro sitio de la imagen). true si las
 * tres del CP coinciden enteras. */
static bool ler_todos(const char *que)
{
    gcn_cp_lido_t lp, lc, lm;
    gcn_cp_ler_de_volta(&cp_io, GCN_mmCP_PFP_UCODE_ADDR, GCN_mmCP_PFP_UCODE_DATA, &fw_pfp, b_pfp, &lp);
    gcn_cp_ler_de_volta(&cp_io, GCN_mmCP_CE_UCODE_ADDR, GCN_mmCP_CE_UCODE_DATA, &fw_ce, b_ce, &lc);
    gcn_cp_ler_de_volta(&cp_io, GCN_mmCP_ME_RAM_WADDR, GCN_mmCP_ME_RAM_DATA, &fw_me, b_me, &lm);
    bool ok = lp.iguais == lp.total && lc.iguais == lc.total && lm.iguais == lm.total;
    bool eco = lp.eco && lc.eco && lm.eco;
    klog("[GPU3D] gcn: microcodigo leido de vuelta (%s): PFP %u/%u iguales, CE %u/%u, ME %u/%u: %s\n", que, lp.iguais,
         lp.total, lc.iguais, lc.total, lm.iguais, lm.total,
         ok ? "BIEN, el CP tiene el microcodigo cargado" : eco ? "NO SIRVE: UCODE_DATA devuelve la ultima palabra escrita, no la "
         "memoria del microcodigo (no se sabe si se quedo)" : "DISTINTO (o no se quedo, o esta lectura no vale: ver la linea de abajo)");
    if (!ok && !eco)
        klog("[GPU3D] gcn:   primeras lecturas: PFP %x %x %x %x (ADDR luego %x, lo leido esta en la imagen desde %x), CE %x %x %x %x "
             "(ADDR %x, desde %x), ME %x %x %x %x (ADDR %x, desde %x); deberian ser PFP %x, CE %x, ME %x\n", lp.amostra[0],
             lp.amostra[1], lp.amostra[2], lp.amostra[3], lp.addr_fim, lp.desvio, lc.amostra[0], lc.amostra[1], lc.amostra[2],
             lc.amostra[3], lc.addr_fim, lc.desvio, lm.amostra[0], lm.amostra[1], lm.amostra[2], lm.amostra[3], lm.addr_fim,
             lm.desvio, lp.primeira == 0 ? lp.esperado : 0u, lc.primeira == 0 ? lc.esperado : 0u, lm.primeira == 0 ? lm.esperado : 0u);
    return ok;
}

static uint64_t relogio_gpu(void)
{
    wr(GCN_mmRLC_CAPTURAR_RELOGIO, 1);   /* gfx_v8_0_get_gpu_clock_counter */
    return (uint64_t)rd(GCN_mmRLC_RELOGIO_LSB) | (uint64_t)rd(GCN_mmRLC_RELOGIO_MSB) << 32;
}

/* D629, cuarta prueba (RLC_STAT y RLC_GPM_STAT no cambian ni con el RLC cargado por el SMU: puede que esos dos los
 * escriba el microcódigo y no la lógica): dos preguntas que no dependen de ellos. El contador de reloj de la GPU
 * (RLC_CAPTURE_GPU_CLOCK_COUNT, gfx_v8_0_get_gpu_clock_counter): si avanza, el bloque del RLC tiene reloj. Y el modo
 * seguro (iceland_enter_rlc_safe_mode, el que usa Linux en Carrizo): RLC_SAFE_MODE con CMD 1 y MESSAGE 1; quien baja
 * CMD es el microcódigo del RLC, así que si baja, corre. Se sale como iceland_exit_rlc_safe_mode (CMD 1, MESSAGE 0); si
 * no contesta, se retira la petición (RLC_SAFE_MODE a 0). Cada espera con su plazo. Solo con el RLC en marcha. */
static void rlc_sondar(const char *que)
{
    uint64_t c0 = relogio_gpu();
    pausa(100);
    uint64_t c1 = relogio_gpu();
    uint32_t sm0 = rd(GCN_mmRLC_SAFE_MODE), us_e = 0, us_s = 0, x = 0;
    bool entrou = false, saiu = false;
    wr(GCN_mmRLC_SAFE_MODE, GCN_RLC_SEGURO_CMD | 1u << 1);
    entrou = esperar_que(true, GCN_mmRLC_SAFE_MODE, GCN_RLC_SEGURO_CMD, 0, true, &us_e, &x);
    uint32_t gpm = rd(GCN_mmRLC_GPM_STAT), sm1 = x;
    if (entrou) {
        wr(GCN_mmRLC_SAFE_MODE, GCN_RLC_SEGURO_CMD);
        saiu = esperar_que(true, GCN_mmRLC_SAFE_MODE, GCN_RLC_SEGURO_CMD, 0, true, &us_s, &x);
    }
    if (!saiu) wr(GCN_mmRLC_SAFE_MODE, 0);
    klog("[GPU3D] gcn: RLC por dentro (%s): reloj de la GPU %x:%x -> %x:%x en 100 us (%s); modo seguro: %s en %u us "
         "(RLC_SAFE_MODE %x -> %x, RLC_GPM_STAT %x: GFX %s, reloj %s)%s%s; RLC_SAFE_MODE ahora %x\n", que, (uint32_t)(c0 >> 32),
         (uint32_t)c0, (uint32_t)(c1 >> 32), (uint32_t)c1, c1 != c0 ? "avanza: el RLC tiene reloj" : "QUIETO: el RLC sin reloj o el contador no va",
         entrou ? "contesta (su microcodigo CORRE)" : "NO CONTESTA (su microcodigo no corre)", us_e, sm0, sm1, gpm,
         (gpm & 2u) ? "encendido" : "APAGADO", (gpm & 4u) ? "encendido" : "APAGADO", entrou ? ", salida " : "",
         entrou ? (saiu ? "bien" : "SIN RESPUESTA") : "", rd(GCN_mmRLC_SAFE_MODE));
}

/* D629: ¿corre el microcódigo del RLC? Solo si lo encendimos aquí (si la BIOS lo dejó en marcha, no se sabe). */
static void rlc_corre(const char *que, uint32_t stat0, uint32_t gpm0)
{
    if (!rlc_ligado_aqui) return;
    pausa(1000);
    uint32_t s = rd(GCN_mmRLC_STAT), g = rd(GCN_mmRLC_GPM_STAT);
    klog("[GPU3D] gcn: RLC %s: RLC_STAT %x -> %x, RLC_GPM_STAT %x -> %x: %s\n", que, stat0, s, gpm0, g,
         s != stat0 || g != gpm0 ? "cambian, su microcodigo corre" : "NO CAMBIAN (puede que solo los escriba su microcodigo: "
         "lo dice la linea de abajo)");
    rlc_sondar(que);
}

static inline uint32_t le32b(const uint8_t *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }

/* Una imagen (sin la cabecera) en la zona, desde *off (en bytes, páginas de 4 KB); false si no cabe. */
static bool zona_imagem(uint32_t *off, const gcn_fw_t *f, const uint8_t *b, uint32_t id, smu8_tarefa_t *t)
{
    uint32_t pag = (f->ucode_bytes + 4095u) & ~4095u;
    if (!f->ucode_bytes || *off + pag > GCN_GFX_BYTES) return false;
    for (uint32_t i = 0; i < f->ucode_bytes / 4u; i++) cx.cpu[*off / 4u + i] = le32b(b + f->ucode_desloc + 4u * i);
    *t = (smu8_tarefa_t){ id, cx.mc + *off, f->ucode_bytes };
    *off += pag;
    return true;
}

/* D629 (tercera prueba: lo leído de vuelta no era lo cargado): la carga por el SMU, como Linux en Carrizo
 * (smu8_request_smu_load_fw): CE, PFP, ME y, si el RLC lo encendimos aquí, RLC_G (con el RLC parado; después se
 * reinicia y se enciende sin cargarlo, como gfx_v8_0_rlc_resume con AMDGPU_FW_LOAD_SMU). Con el CP parado. Si el SMU
 * falla, se sigue igual (la prueba 0 lo dirá y todo vuelve a como estaba). */
static bool carregar_por_smu(char *m, int nm)
{
    bool rlc = rlc_ligado_aqui;
    smu8_tarefa_t t[4];
    uint32_t n = 0, off = GCN_GFX_SMU_UCODE, toc[SMU8_TOC_PALAVRAS(4)];
    parar_cp();
    if (rlc) gcn_rlc_parar(&cp_io);
    bool cabe = zona_imagem(&off, &fw_ce, b_ce, SMU8_UC_CE, &t[n++]) && zona_imagem(&off, &fw_pfp, b_pfp, SMU8_UC_PFP, &t[n++]) &&
                zona_imagem(&off, &fw_me, b_me, SMU8_UC_ME, &t[n++]);
    if (cabe && rlc) cabe = zona_imagem(&off, &fw_rlc, b_rlc, SMU8_UC_RLC_G, &t[n++]);
    uint32_t np = cabe ? smu8_toc_montar(toc, SMU8_TOC_PALAVRAS(4), t, n) : 0;
    bool ok = false;
    if (!np) snformatar(m, (size_t)nm, "las imagenes no caben en la zona del GFX (%u KB)", GCN_GFX_BYTES >> 10);
    else {
        for (uint32_t i = 0; i < np; i++) cx.cpu[GCN_GFX_SMU_TOC / 4u + i] = toc[i];
        cx.hdp_vaciar();
        cx.hdp_invalidar();
        uint32_t mascara = SMU8_UC_BIT(SMU8_UC_CE) | SMU8_UC_BIT(SMU8_UC_PFP) | SMU8_UC_BIT(SMU8_UC_ME) | (rlc ? SMU8_UC_BIT(SMU8_UC_RLC_G) : 0u);
        klog("[GPU3D] gcn: carga por el SMU: tabla de %u tareas en el MC %x:%x (primera palabra %x leida por el BAR), imagenes "
             "hasta %u KB de la zona\n", n, (uint32_t)((cx.mc + GCN_GFX_SMU_TOC) >> 32), (uint32_t)(cx.mc + GCN_GFX_SMU_TOC),
             cx.cpu[GCN_GFX_SMU_TOC / 4u + 8u], off >> 10);
        ok = cx.smu_carregar(cx.mc + GCN_GFX_SMU_TOC, mascara, m, nm);
    }
    if (rlc) {
        bool r = gcn_rlc_arrancar(&cp_io, ok ? NULL : &fw_rlc, ok ? NULL : b_rlc);
        klog("[GPU3D] gcn: RLC reiniciado y en marcha otra vez (%s): %s, RLC_CNTL %x\n", ok ? "cargado por el SMU" : "cargado por registros",
             r ? "bien" : "NO", rd(GCN_mmRLC_CNTL));
        if (!r) rlc_ligado_aqui = false;
    }
    return ok;
}

/* El microcódigo de un bloque: del ramdisk, la cabecera y que sea el de linux-firmware. */
static bool fw_ler(const char *rel, bool rlc, gcn_fw_t *f, const uint8_t **b, char *m, int nm)
{
    uint32_t n = 0;
    *b = cx.firmware(rel, &n, m, nm);
    if (!*b) return false;
    if (!gcn_fw_analisar_gfx(*b, n, 8, rlc, f, m, nm)) return false;
    if (!gcn_fw_conhecido(rel, n, f->crc32)) {
        snformatar(m, (size_t)nm, "%s no es el de linux-firmware 20241110 (%u bytes, CRC-32 %x)", rel, n, f->crc32);
        return false;
    }
    return true;
}

static void parar_cp(void)
{
    wr(GCN_mmCP_ME_CNTL, rd(GCN_mmCP_ME_CNTL) | GCN_CP_ME_CNTL_PARADO);
    pausa(50);
}

/* Todo como estaba (con el CP parado). */
static void devolver(void)
{
    /* D637: el «clock gating» que se hubiera encendido, fuera antes de parar nada (necesita el RLC corriendo). */
    tri_pronto = false;
    if (cg.ligado) {
        char mc[96];
        mc[0] = 0;
        bool okc = gcn_cg_desligar(&cp_io, &cg, mc, sizeof mc);
        klog("[GPU3D] gcn: «clock gating» del GFX apagado al soltar: %s%s (MGCG_OVERRIDE %x, CGCG_CGLS_CTRL %x)\n", okc ? "bien" : "CON AVISO: ",
             okc ? "" : mc, rd(GCN_mmRLC_CGTT_MGCG_OVERRIDE), rd(GCN_mmRLC_CGCG_CGLS_CTRL));
    }
    parar_cp();
    /* D625: primero el RLC parado (gfx_v8_0_pre_soft_reset) y, si el CP se quedó colgado, su reinicio: si no, la BIOS
     * se quedaría con el PFP ocupado para siempre (CP_STAT 90008200 en el 745 G3 tras el primer intento). */
    if (rlc_ligado_aqui) gcn_rlc_parar(&cp_io);
    reiniciar_se_colgado("al soltarlo");
    wr(GCN_mmCP_INT_CNTL_RING0, o_int_cntl);
    wr(GCN_mmCP_RB_DOORBELL_CTRL, o_doorbell);
    wr(GCN_mmCP_RB0_CNTL, o_rb_cntl | GCN_RB_RPTR_WR_ENA);   /* D625: los punteros como estaban */
    wr(GCN_mmCP_RB0_WPTR, o_wptr);
    wr(GCN_mmCP_RB0_CNTL, o_rb_cntl);
    wr(GCN_mmCP_RB0_BASE, o_rb_base);
    wr(GCN_mmCP_RB0_BASE_HI, o_rb_base_hi);
    wr(GCN_mmCP_RB0_RPTR_ADDR, o_rptr_addr);
    wr(GCN_mmCP_RB0_RPTR_ADDR_HI, o_rptr_addr_hi);
    wr(GCN_mmCP_RB_VMID, o_rb_vmid);
    wr(GCN_mmCP_RB_WPTR_DELAY, o_wptr_delay);
    wr(GCN_mmCP_MAX_CONTEXT, o_max_ctx);
    wr(GCN_mmCP_RB_WPTR_POLL_ADDR_LO, o_poll_lo);
    wr(GCN_mmCP_RB_WPTR_POLL_ADDR_HI, o_poll_hi);
    if (tri_tocado) {   /* D634: lo que cambió el triángulo */
        wr(GCN_mmGB_TILE_MODE8, o_tile8);
        wr(GCN_mmPA_SC_FIFO_SIZE, o_fifo);
        tri_tocado = false;
    }
    devolver_ouro();   /* D629: GMCON_DEBUG, MEC y registros de oro como estaban */
    if (smu_gfx_aqui) {   /* D629: las funciones del SMU que apagan el GFX, como estaban (con el CP y el RLC parados) */
        smu_gfx_aqui = false;
        if (cx.smu_gfx_soltar) cx.smu_gfx_soltar();
    }
    if (rlc_ligado_aqui) {
        wr(GCN_mmRLC_CNTL, o_rlc_cntl);   /* parado, como lo dejó la BIOS */
        rlc_ligado_aqui = false;
    }
    /* Después el «clock gating» y el «power gating» como los dejó la BIOS (con el RLC parado no hacen nada). */
    if (relogios_fixados) {
        gcn_gfx_relogios_devolver(&cp_io, &relogios);
        relogios_fixados = false;
    }
    /* El CP se queda parado aunque la BIOS lo hubiera dejado en marcha (no debería): con otro microcódigo y otro anillo,
     * soltarlo podría ejecutar cualquier cosa. El resto de CP_ME_CNTL, como estaba. */
    wr(GCN_mmCP_ME_CNTL, o_me_cntl | GCN_CP_ME_CNTL_PARADO);
    programado = false;
}

/* El anillo 0 con el CP parado (gfx_v8_0_cp_gfx_resume). */
static void ligar_anel(void)
{
    uint32_t cntl = gcn_cp_rb_cntl(GCN_GFX_ANEL_BYTES);
    uint64_t rptr_mc = cx.mc + GCN_GFX_CTRL;
    for (uint32_t i = 0; i < ANEL_DW; i++) cx.cpu[i] = GCN_PM4_NOP_1;   /* amdgpu_ring_clear_ring */
    for (uint32_t i = 0; i < 1024u; i++) cx.cpu[CTRL_RPTR + i] = 0;
    cx.hdp_vaciar();
    wr(GCN_mmCP_RB_WPTR_DELAY, 0);
    wr(GCN_mmCP_RB_VMID, 0);
    wr(GCN_mmCP_RB0_CNTL, cntl);
    wr(GCN_mmCP_RB0_CNTL, cntl | GCN_RB_RPTR_WR_ENA);
    wptr = 0;
    wr(GCN_mmCP_RB0_WPTR, 0);
    wr(GCN_mmCP_RB0_RPTR_ADDR, (uint32_t)rptr_mc);
    wr(GCN_mmCP_RB0_RPTR_ADDR_HI, (uint32_t)(rptr_mc >> 32) & 0xFFu);
    /* D625: la copia del puntero de escritura en memoria (gfx_v8_0_cp_gfx_resume la pone siempre; la BIOS deja basura y
     * el CP la sondea tras IDLE_POLL_COUNT): enviar() la mantiene igual que el registro. */
    wr(GCN_mmCP_RB_WPTR_POLL_ADDR_LO, (uint32_t)(cx.mc + CTRL_WPTR * 4u));
    wr(GCN_mmCP_RB_WPTR_POLL_ADDR_HI, (uint32_t)((cx.mc + CTRL_WPTR * 4u) >> 32));
    pausa(1000);
    wr(GCN_mmCP_RB0_CNTL, cntl);
    wr(GCN_mmCP_RB0_BASE, (uint32_t)(cx.mc >> 8));
    wr(GCN_mmCP_RB0_BASE_HI, (uint32_t)(cx.mc >> 40));
    wr(GCN_mmCP_RB_DOORBELL_CTRL, 0);        /* sin doorbell: el puntero de escritura por el registro */
    wr(GCN_mmCP_INT_CNTL_RING0, 0);          /* sin interrupciones (no hay manejador del IH) */
    wr(GCN_mmCP_MAX_CONTEXT, MAX_CONTEXTOS - 1u);
    wr(GCN_mmCP_ENDIAN_SWAP, 0);
    wr(GCN_mmCP_DEVICE_ID, 1);
}

/* Copia los paquetes al anillo, rellena con NOP hasta la alineación (amdgpu_ring_commit) y mueve el puntero. */
static bool enviar(const uint32_t *p, uint32_t n)
{
    uint32_t pad = (ALINHAR_DW - ((wptr + n) & (ALINHAR_DW - 1u))) & (ALINHAR_DW - 1u);
    uint32_t rptr = rd(GCN_mmCP_RB0_RPTR) & (ANEL_DW - 1u);
    uint32_t livre = (rptr - wptr - 1u) & (ANEL_DW - 1u);
    if (n + pad > livre) return false;
    for (uint32_t i = 0; i < n; i++) cx.cpu[(wptr + i) & (ANEL_DW - 1u)] = p[i];
    for (uint32_t i = 0; i < pad; i++) cx.cpu[(wptr + n + i) & (ANEL_DW - 1u)] = GCN_PM4_NOP_1;
    wptr = (wptr + n + pad) & (ANEL_DW - 1u);
    cx.cpu[CTRL_WPTR] = wptr;   /* D625: la copia que sondea el CP, antes que el registro */
    cx.hdp_vaciar();
    wr(GCN_mmCP_RB0_WPTR, wptr);
    return true;
}

/* Espera, con plazo, a que un registro (reg) o una palabra de la página de control valga «v» en los bits de «masc» (o,
 * con igual = false, a que deje de valerlo). En *ultimo, lo último leído. */
static bool esperar_que(bool reg, uint32_t i, uint32_t masc, uint32_t v, bool igual, uint32_t *us, uint32_t *ultimo)
{
    uint64_t t0 = cx.tsc();
    acel_prazo_t pz;
    acel_prazo(&pz, PRAZO_MS);
    for (;;) {
        uint32_t x = reg ? rd(i) : ctrl(i);
        if (ultimo) *ultimo = x;
        if (((x & masc) == v) == igual) { *us = cx.us_desde(t0); return true; }
        if (acel_prazo_esgotado(&pz)) { *us = cx.us_desde(t0); return false; }
    }
}

/* Espera a que una palabra de la página de control valga «v». */
static bool esperar(uint32_t i, uint32_t v, uint32_t *us) { return esperar_que(false, i, 0xFFFFFFFFu, v, true, us, NULL); }

/* Arranca el CP con el anillo puesto (gfx_v8_0_cp_gfx_enable(true)). */
static void arrancar_cp(void)
{
    wr(GCN_mmCP_ME_CNTL, rd(GCN_mmCP_ME_CNTL) & ~GCN_CP_ME_CNTL_PARADO);
    pausa(50);
}

/* D629, cuarta prueba (745 G3: con lo cargado por el SMU el CP ya consume el anillo, RPTR = WPTR, CP_STAT 0 y el ME vio
 * SET_UCONFIG_REG, pero SCRATCH_REG0 sigue con lo que puso la CPU): varias formas de escribir, cada una sola en el
 * anillo, con su plazo y su línea, para saber cuál llega. La dirección del paquete es la de Linux (mmSCRATCH_REG0 0xC040
 * menos PACKET3_SET_UCONFIG_REG_START 0xC000 = 0x40): no es eso. */
enum { V_UCONFIG, V_REG_ME, V_REG_PFP, V_MEM, V_VALLA, V_COPIA, V_N };
#define V_TODAS       ((1u << V_N) - 1u)
#define V_REGISTRO    (1u << V_UCONFIG | 1u << V_REG_ME | 1u << V_REG_PFP)
#define V_ATASCADO    0x80000000u   /* el CP no terminó un paquete: las demás no se probaron */
static const char *const v_nome[V_N] = {
    "SET_UCONFIG_REG a SCRATCH_REG0 (gfx_v8_0_ring_test_ring)", "WRITE_DATA del ME a SCRATCH_REG1",
    "WRITE_DATA del PFP a SCRATCH_REG2 (gfx_v8_0_ring_emit_wreg)", "WRITE_DATA del ME a la memoria",
    "valla EVENT_WRITE_EOP a la memoria", "COPY_DATA de SCRATCH_REG0 a la memoria (lo que el CP lee ahi)" };
static const char *const v_curto[V_N] = { "UCONFIG", "WRITE_DATA-registro-ME", "WRITE_DATA-registro-PFP", "WRITE_DATA-memoria",
                                          "valla-EOP", "COPY_DATA" };

static void v_nomes(uint32_t bits, char *t, uint32_t nt)
{
    uint32_t k = 0;
    t[0] = 0;
    for (int i = 0; i < V_N; i++)
        if (bits & (1u << i)) { snformatar(t + k, nt - k, "%s%s", k ? " " : "", v_curto[i]); while (t[k]) k++; }
    if (!k) snformatar(t, nt, "ninguna");
}

/* ¿Ha terminado el CP lo que hay en el anillo? (RPTR alcanza WPTR y CP_STAT 0), con plazo para cada cosa.
 * D629 (sexta prueba en el 745 G3, 2026-12-08): el RPTR llega a WPTR cuando el PFP ha leído el paquete, pero el ME aún lo
 * está haciendo (CP_STAT 90008200 en ese instante y 0 poco después, con el ME habiendo leído 38 de 38 palabras): mirar
 * CP_STAT una sola vez justo después daba «NO LO TERMINA» con el CP sano. Ahora se espera, con plazo, a que quede libre. */
static bool cp_terminou(void)
{
    uint32_t us = 0, x;
    return esperar_que(true, GCN_mmCP_RB0_RPTR, ANEL_DW - 1u, wptr, true, &us, &x) &&
           esperar_que(true, GCN_mmCP_STAT, 0xFFFFFFFFu, 0u, true, &us, &x);
}

/* Una variante de la prueba «n»: true si llegó. *atascado: el CP no terminó el paquete en el plazo. */
static bool variante(int n, bool com_inicio, int k, bool *atascado)
{
    uint32_t buf[16], us = 0, lido = 0, valor = 0x5A600000u | (uint32_t)n << 8 | (uint32_t)k, alvo, marca = 0xCAFEDEADu;
    bool reg = k <= V_REG_PFP, ok;
    gcn_pm4_t b;
    gcn_pm4_iniciar(&b, buf, 16);
    switch (k) {
    case V_UCONFIG: alvo = GCN_mmSCRATCH_REG0; gcn_pm4_reg(&b, alvo, valor); break;
    case V_REG_ME:  alvo = GCN_mmSCRATCH_REG1; gcn_pm4_escrever_reg(&b, alvo, valor, false); break;
    case V_REG_PFP: alvo = GCN_mmSCRATCH_REG2; gcn_pm4_escrever_reg(&b, alvo, valor, true); break;
    case V_MEM:     alvo = CTRL_DADOS; gcn_pm4_escrever(&b, cx.mc + alvo * 4u, &valor, 1); break;
    case V_VALLA:   alvo = CTRL_VALLA; valor = ++seq; marca = 0; gcn_pm4_valla(&b, cx.mc + alvo * 4u, valor); break;
    default:        alvo = CTRL_COPIA; marca = 0x0BADC0DEu; valor = rd(GCN_mmSCRATCH_REG0);
                    gcn_pm4_copiar_reg(&b, GCN_mmSCRATCH_REG0, cx.mc + alvo * 4u); break;
    }
    if (reg) wr(alvo, marca);
    else { cx.cpu[alvo] = marca; cx.hdp_vaciar(); }
    *atascado = false;
    if (b.erro || !enviar(buf, b.n)) {
        klog("[GPU3D] gcn: prueba %d%c: sin sitio en el anillo\n", n, 'a' + k);
        return false;
    }
    /* COPY_DATA: vale cualquier cosa distinta de la marca; luego se compara con lo que lee la CPU. */
    ok = esperar_que(reg, alvo, 0xFFFFFFFFu, k == V_COPIA ? marca : valor, k != V_COPIA, &us, &lido);
    if (ok && k == V_COPIA) ok = lido == valor;
    if (ok && k == V_VALLA) est_vallas++;
    if (!ok) {
        /* Lo que falte del paquete, con su propio plazo (en el 745 G3 el CP consume y no escribe). */
        uint32_t us2 = 0, x;
        (void)esperar_que(true, GCN_mmCP_RB0_RPTR, ANEL_DW - 1u, wptr, true, &us2, &x);
        *atascado = !cp_terminou();
    }
    uint32_t hm = rd(GCN_mmCP_ME_HEADER_DUMP);
    klog("[GPU3D] gcn: prueba %d%c (%s), %s: %s en %u us (leido %x, esperado %x; RPTR %x, WPTR %x, CP_STAT %x, ME vio %x %s)%s\n", n,
         'a' + k, com_inicio ? "tras el arranque del GFX" : "sin el arranque", v_nome[k], ok ? "bien" : "FALLO", us, lido, valor,
         rd(GCN_mmCP_RB0_RPTR), wptr, rd(GCN_mmCP_STAT), hm, gcn_pm4_nome(hm),
         ok ? "" : *atascado ? ": EL CP NO TERMINA ESTE PAQUETE" : k == V_COPIA ? ": el CP lee otra cosa que la CPU" :
         ": el CP lo consumio y no llego");
    return ok;
}

/* La prueba «n»: con el arranque del GFX delante o sin él (D625: la prueba 0 solo escribe; si no pasa ni eso, el CP no
 * lee el anillo; si pasa y la 1 no, se cuelga en el arranque), y después las variantes. Devuelve las que llegaron (bits
 * 1 << V_*), con V_ATASCADO si el CP se quedó con un paquete. */
static uint32_t provar_variantes(int n, bool com_inicio)
{
    char t[160], f[160], q[40];
    uint32_t bem = 0;
    snformatar(q, sizeof q, "prueba %d", n);
    if (com_inicio) {
        uint32_t buf[48], us = 0, x;
        gcn_pm4_t b;
        gcn_pm4_iniciar(&b, buf, 48);
        gcn_pm4_inicio_gfx(&b, cx.carrizo ? RASTER_CARRIZO : 0u, 0u);
        if (b.erro || !enviar(buf, b.n)) { klog("[GPU3D] gcn: prueba %d: el arranque del GFX no cabe\n", n); return V_ATASCADO; }
        bool ok = esperar_que(true, GCN_mmCP_RB0_RPTR, ANEL_DW - 1u, wptr, true, &us, &x) && cp_terminou();
        klog("[GPU3D] gcn: prueba %d: arranque del GFX (PREAMBLE_CNTL, CONTEXT_CONTROL, PA_SC_RASTER_CONFIG, CLEAR_STATE, SET_BASE del "
             "CE; %u palabras): %s en %u us (RPTR %x, WPTR %x, CP_STAT %x)\n", n, b.n, ok ? "terminado" : "NO LO TERMINA", us,
             rd(GCN_mmCP_RB0_RPTR), wptr, rd(GCN_mmCP_STAT));
        if (!ok) {
            estado("tras el arranque del GFX");
            diagnostico(q);
            return V_ATASCADO;
        }
    }
    for (int k = 0; k < V_N; k++) {
        bool atascado = false;
        if (variante(n, com_inicio, k, &atascado)) bem |= 1u << k;
        else if (atascado) {
            klog("[GPU3D] gcn: prueba %d: el CP se ha quedado con la %d%c; las demas no se prueban\n", n, n, 'a' + k);
            estado(n ? "tras la prueba 1 fallida" : "tras la prueba 0 fallida");
            diagnostico(q);
            return bem | V_ATASCADO;
        }
    }
    v_nomes(bem, t, sizeof t);
    v_nomes(V_TODAS & ~bem, f, sizeof f);
    klog("[GPU3D] gcn: prueba %d (%s): llegan %s; no llegan %s\n", n, com_inicio ? "tras el arranque del GFX" : "sin el arranque", t, f);
    if (bem != V_TODAS) {
        estado(n ? "tras la prueba 1 fallida" : "tras la prueba 0 fallida");
        diagnostico(q);
    }
    return bem;
}

/* Medida: 16 vallas seguidas, cada una esperada (lo que cuesta ir y volver con el anillo vacío). */
static bool medir_vallas(char *m, int nm)
{
    uint32_t buf[32], us = 0, total = 0, maximo = 0;
    gcn_pm4_t b;
    for (int k = 0; k < 16; k++) {
        gcn_pm4_iniciar(&b, buf, 32);
        gcn_pm4_valla(&b, cx.mc + CTRL_VALLA * 4u, ++seq);
        if (b.erro || !enviar(buf, b.n) || !esperar(CTRL_VALLA, seq, &us)) {
            snformatar(m, (size_t)nm, "la valla %d de la medida no llega", k);
            return false;
        }
        est_vallas++;
        total += us;
        if (us > maximo) maximo = us;
    }
    us_valla_vazia = total / 16u;
    klog("[GPU3D] gcn: medida: una valla con el anillo vacio, %u us de media (maximo %u)\n", us_valla_vazia, maximo);
    return true;
}

/* El anillo puesto, el CP soltado (1 ms sin paquetes) y la prueba 0 (las variantes sin el arranque del GFX). «como»:
 * cómo se cargó el microcódigo, para el registro. Devuelve lo de provar_variantes. */
static uint32_t anel_e_prova0(const char *como)
{
    ligar_anel();
    klog("[GPU3D] gcn: anillo GFX 0 de %u KB en el MC %x:%x (RB0_CNTL %x), puntero de lectura en %x:%x, el de escritura tambien "
         "en %x:%x, sin doorbell ni interrupciones; microcodigo %s\n", GCN_GFX_ANEL_BYTES >> 10, (uint32_t)(cx.mc >> 32), (uint32_t)cx.mc,
         rd(GCN_mmCP_RB0_CNTL), (uint32_t)((cx.mc + GCN_GFX_CTRL) >> 32), (uint32_t)(cx.mc + GCN_GFX_CTRL),
         rd(GCN_mmCP_RB_WPTR_POLL_ADDR_HI), rd(GCN_mmCP_RB_WPTR_POLL_ADDR_LO), como);
    arrancar_cp();
    /* D629: el CP recién soltado, sin ningún paquete (WPTR 0): debe quedarse quieto. Si ya está ocupado, o el microcódigo
     * no arranca o se ha quedado leyendo la copia del puntero de escritura (CP_RB_WPTR_POLL_ADDR, la primera lectura de
     * memoria que hace el CP): CSF_STAT y ROQ_AVAIL lo distinguen. */
    pausa(1000);
    char n[160];
    uint32_t st = rd(GCN_mmCP_STAT);
    gcn_cp_stat_nomes(st, n, sizeof n);
    klog("[GPU3D] gcn: CP soltado y sin paquetes (1 ms): CP_STAT %x (%s), CPF_STATUS %x, CSF_STAT %x, ROQ_AVAIL %x, ROQ_RB_STAT %x, "
         "RPTR %x, GRBM_STATUS %x, RLC_GPM_STAT %x%s\n", st, n, rd(GCN_mmCP_CPF_STATUS), rd(GCN_mmCP_CSF_STAT), rd(GCN_mmCP_ROQ_AVAIL),
         rd(GCN_mmCP_ROQ_RB_STAT), rd(GCN_mmCP_RB0_RPTR), rd(GCN_mmGRBM_STATUS), rd(GCN_mmRLC_GPM_STAT),
         st ? ": YA OCUPADO SIN PAQUETES (o el microcodigo no arranca, o se queda leyendo la copia del puntero de "
              "escritura en memoria: si CSF_STAT pide lecturas, es la memoria)" : "");
    return provar_variantes(0, false);
}

bool gcn_gfx_iniciar(const gcn_gfx_ctx_t *c, char *m, int nm)
{
    if (programado) gcn_gfx_parar("se vuelve a encender");
    cx = *c;
    if (!cx.mmio || !cx.cpu || (cx.mc & 0xFFFFu) || !cx.firmware || !cx.tsc || !cx.us_desde) {
        snformatar(m, (size_t)nm, "faltan la zona o los registros");
        return false;
    }
    /* 1. Solo leer. */
    estado("antes (BIOS)");
    uint32_t grbm = rd(GCN_mmGRBM_STATUS), me = rd(GCN_mmCP_ME_CNTL);
    if (grbm == 0xFFFFFFFFu || me == 0xFFFFFFFFu) { snformatar(m, (size_t)nm, "los registros del CP leen todo unos"); return false; }
    if ((grbm & GCN_GRBM_GUI_ATIVO) && !(me & GCN_CP_ME_CNTL_PARADO)) {
        snformatar(m, (size_t)nm, "la GPU esta ocupada y el CP en marcha (GRBM_STATUS %x): no se toca", grbm);
        return false;
    }
    memoria_gfx("antes (BIOS)");   /* D629 */
    /* 2. El microcódigo (el del RLC solo se usa si el RLC está parado). */
    if (!fw_ler("amdgpu/carrizo_pfp.bin", false, &fw_pfp, &b_pfp, m, nm) || !fw_ler("amdgpu/carrizo_ce.bin", false, &fw_ce, &b_ce, m, nm) ||
        !fw_ler("amdgpu/carrizo_me.bin", false, &fw_me, &b_me, m, nm))
        return false;
    char mr[96];
    bool hay_rlc = fw_ler("amdgpu/carrizo_rlc.bin", true, &fw_rlc, &b_rlc, mr, sizeof mr);
    klog("[GPU3D] gcn: microcodigo del CP: PFP version %u (%u bytes), CE %u (%u), ME %u (%u); RLC %s%u\n", fw_pfp.versao,
         fw_pfp.ucode_bytes, fw_ce.versao, fw_ce.ucode_bytes, fw_me.versao, fw_me.ucode_bytes, hay_rlc ? "version " : "sin el: ",
         hay_rlc ? fw_rlc.versao : 0u);
    /* 3. Guardar lo que se va a cambiar. */
    o_me_cntl = me; o_rb_cntl = rd(GCN_mmCP_RB0_CNTL); o_rb_base = rd(GCN_mmCP_RB0_BASE); o_rb_base_hi = rd(GCN_mmCP_RB0_BASE_HI);
    o_rptr_addr = rd(GCN_mmCP_RB0_RPTR_ADDR); o_rptr_addr_hi = rd(GCN_mmCP_RB0_RPTR_ADDR_HI); o_int_cntl = rd(GCN_mmCP_INT_CNTL_RING0);
    o_doorbell = rd(GCN_mmCP_RB_DOORBELL_CTRL); o_rb_vmid = rd(GCN_mmCP_RB_VMID); o_wptr_delay = rd(GCN_mmCP_RB_WPTR_DELAY);
    o_max_ctx = rd(GCN_mmCP_MAX_CONTEXT); o_rlc_cntl = rd(GCN_mmRLC_CNTL);
    o_poll_lo = rd(GCN_mmCP_RB_WPTR_POLL_ADDR_LO); o_poll_hi = rd(GCN_mmCP_RB_WPTR_POLL_ADDR_HI); o_wptr = rd(GCN_mmCP_RB0_WPTR);
    programado = true;
    rlc_ligado_aqui = false;
    /* 4. D625, como gfx_v8_0_hw_init: el CP parado, los relojes (cz_mgcg_cgcg_init y cz_golden_settings_a11: MGCG
     * forzado, CGCG y CGLS fuera; gfx_v8_0_rlc_resume: PG fuera) y el RLC en marcha ANTES que el CP. Si el CP ya
     * estaba colgado (otro intento en este arranque), su reinicio antes de cargarlo. */
    parar_cp();
    gcn_gfx_relogios_fixar(&cp_io, &relogios);
    relogios_fixados = true;
    klog("[GPU3D] gcn: relojes como Linux antes del CP: MGCG_OVERRIDE %x -> %x, CGCG_CGLS_CTRL %x -> %x, PG_CNTL %x -> %x, "
         "WPTR_POLL_CNTL %x -> %x\n", relogios.mgcg, rd(GCN_mmRLC_CGTT_MGCG_OVERRIDE), relogios.cgcg, rd(GCN_mmRLC_CGCG_CGLS_CTRL),
         relogios.pg, rd(GCN_mmRLC_PG_CNTL), relogios.poll_cntl, rd(GCN_mmCP_RB_WPTR_POLL_CNTL));
    fixar_ouro();   /* D629: TCC/TCP/GB_ADDR_CONFIG..., MEC parado, GMCON_DEBUG */
    memoria_gfx("con los de oro");
    reiniciar_se_colgado("antes de cargarlo");
    /* D629 (tercera prueba: RLC_GPM_STAT «GFX apagado»): que el SMU no apague el GFX mientras lo usamos, antes de cargar
     * nada (en Linux, la parte del SMU va antes que la del GFX). */
    smu_gfx_aqui = false;
    if (cx.smu_gfx_manter) {
        char ms[96];
        smu_gfx_aqui = cx.smu_gfx_manter(ms, sizeof ms);
        if (!smu_gfx_aqui) klog("[GPU3D] gcn: el SMU no mantiene el GFX encendido (%s): se sigue\n", ms);
        energia_gfx("tras pedirselo al SMU");
    } else klog("[GPU3D] gcn: sin el SMU (kconfig smu_gcn=no o no contesta): ni el GFX encendido ni la carga por el SMU\n");
    uint32_t rlc_stat0 = rd(GCN_mmRLC_STAT), gpm_stat0 = rd(GCN_mmRLC_GPM_STAT);   /* D629: ¿corre el RLC? */
    if (o_rlc_cntl & GCN_RLC_F32) klog("[GPU3D] gcn: el RLC ya estaba en marcha (RLC_CNTL %x): no se toca\n", o_rlc_cntl);
    else if (!hay_rlc) klog("[GPU3D] gcn: el RLC esta parado y no hay su microcodigo (%s): se sigue sin el\n", mr);
    else if (gcn_rlc_arrancar(&cp_io, &fw_rlc, b_rlc)) {
        rlc_ligado_aqui = true;
        klog("[GPU3D] gcn: RLC reiniciado, cargado y en marcha antes que el CP (RLC_CNTL %x -> %x, RLC_STAT %x, GRBM_SOFT_RESET %x)\n",
             o_rlc_cntl, rd(GCN_mmRLC_CNTL), rd(GCN_mmRLC_STAT), rd(GCN_mmGRBM_SOFT_RESET));
    }
    /* D629: con el RLC ya en marcha y el CP aún sin cargar, quien llama puede medir algo que dependa del RLC (el DPM de
     * la SCLK con smu_gcn=libre). */
    if (cx.com_rlc && (rd(GCN_mmRLC_CNTL) & GCN_RLC_F32)) cx.com_rlc();
    uint64_t t0 = cx.tsc();
    gcn_cp_carregar(&cp_io, &fw_pfp, b_pfp, &fw_ce, b_ce, &fw_me, b_me);
    klog("[GPU3D] gcn: CP parado y microcodigo cargado en %u us (CP_ME_CNTL %x)\n", cx.us_desde(t0), rd(GCN_mmCP_ME_CNTL));
    /* D629: leído de vuelta (si no coincide, o el CP no deja leerlo, o no se quedó) y si el RLC corre (RLC_STAT y
     * RLC_GPM_STAT los escribe su microcódigo: si siguen como los dejó la BIOS tras encenderlo, no corre). */
    rlc_corre("cargado por registros", rlc_stat0, gpm_stat0);
    bool lido_ok = ler_todos("cargado por registros");
    /* 5 y 6. El anillo y la prueba 0 con lo cargado por registros. D629 (tercera prueba): si no pasa y hay SMU, el CP se
     * para (y se reinicia si se colgó), se carga como Linux en Carrizo por el SMU y se prueba otra vez: así un arranque dice
     * si bastaba con el GFX encendido o hacía falta la carga por el SMU. */
    uint32_t v0 = anel_e_prova0("cargado por registros");
    if (!(v0 & V_TODAS) && !lido_ok && cx.smu_carregar) {
        char ms[128];
        parar_cp();
        if (rlc_ligado_aqui) gcn_rlc_parar(&cp_io);
        reiniciar_se_colgado("tras la prueba con lo cargado por registros");
        bool smu_ok = carregar_por_smu(ms, sizeof ms);
        if (!smu_ok) {
            klog("[GPU3D] gcn: la carga por el SMU no salio: %s (se carga otra vez por registros y se prueba)\n", ms);
            gcn_cp_carregar(&cp_io, &fw_pfp, b_pfp, &fw_ce, b_ce, &fw_me, b_me);
        }
        rlc_corre(smu_ok ? "cargado por el SMU" : "otra vez por registros", rlc_stat0, gpm_stat0);
        (void)ler_todos(smu_ok ? "cargado por el SMU" : "tras intentarlo por el SMU");
        energia_gfx("tras la carga por el SMU");
        v0 = anel_e_prova0(smu_ok ? "cargado por el SMU" : "otra vez por registros");
    } else if (!(v0 & V_TODAS) && !lido_ok) klog("[GPU3D] gcn: sin el SMU no se puede probar la carga como Linux\n");
    /* D629, cuarta prueba: la prueba 1 (el arranque del GFX y las mismas variantes) siempre que el CP no se haya quedado
     * con un paquete, aunque en la 0 no llegara nada: así un arranque dice también si el arranque del GFX lo cambia. Para
     * usar el anillo hacen falta un registro (SET_UCONFIG_REG: el 3D lo usa), la memoria y la valla. */
    uint32_t v1 = 0;
    bool ok = false;
    char t[160];
    if (v0 & V_ATASCADO) snformatar(m, (size_t)nm, "el CP no ejecuta el anillo (prueba 0%s)", (v0 & V_TODAS) ? ", a medias" : "");
    else {
        v1 = provar_variantes(1, true);
        uint32_t falta = (1u << V_UCONFIG | 1u << V_MEM | 1u << V_VALLA) & ~v1;
        ok = !(v1 & V_ATASCADO) && !falta;
        if (v1 & V_ATASCADO) snformatar(m, (size_t)nm, "el CP se queda en la prueba 1 (tras el arranque del GFX)");
        else if (falta) {
            v_nomes(falta, t, sizeof t);
            snformatar(m, (size_t)nm, "%s; no llegan: %s", v0 & V_TODAS ? "el CP ejecuta el anillo" : "el CP consume el anillo y no "
                       "llega nada en la prueba 0", t);
        }
    }
    if (ok) ok = medir_vallas(m, nm);
    if (!ok) {
        est_falhas++;
        devolver();
        estado("parado y como estaba");
        return false;
    }
    ativo = true;
    v_nomes(V_TODAS & ~(v0 & v1), t, sizeof t);
    klog("[GPU3D] gcn: anillo GFX en marcha (%s)%s; variantes que no llegaron en alguna prueba: %s\n", cx.carrizo ? "Carrizo" : "Stoney",
         rlc_ligado_aqui ? ", con el RLC encendido aqui" : "", t);
    return true;
}

void gcn_gfx_parar(const char *porque)
{
    if (!programado) return;
    if (ativo) {
        /* Que termine lo que haya (una valla), con plazo; si no, se para igual. */
        uint32_t buf[16], us = 0;
        gcn_pm4_t b;
        gcn_pm4_iniciar(&b, buf, 16);
        gcn_pm4_valla(&b, cx.mc + CTRL_VALLA * 4u, ++seq);
        if (b.erro || !enviar(buf, b.n) || !esperar(CTRL_VALLA, seq, &us)) est_falhas++;
    }
    ativo = false;
    devolver();
    klog("[GPU3D] gcn: anillo GFX parado (%s): %u vallas, %u fallos; CP_ME_CNTL %x, RLC_CNTL %x\n", porque, est_vallas, est_falhas,
         rd(GCN_mmCP_ME_CNTL), rd(GCN_mmRLC_CNTL));
}

void gcn_gfx_detalle(const char *fase)
{
    if (!cx.mmio) return;
    char q[64];
    snformatar(q, sizeof q, "detalle (%s, %s)", fase, ativo ? "en marcha" : "parado");
    estado(q);
    klog("[GPU3D] gcn: cuentas: %u vallas, %u fallos, valla vacia %u us\n", est_vallas, est_falhas, us_valla_vazia);
}

bool gcn_gfx_ativo(void) { return ativo; }

/* ------------------------------------------------------------------------------------------------------------------
 * D634: el primer triángulo (gcn_tri.h). Tres entregas, cada una terminada en una valla EOP con su plazo:
 *   A. el estado (CONTEXT_CONTROL y todos los registros de contexto y de sombreadores), sin dibujar: si esto no
 *      termina, es un registro; después se leen de vuelta por MMIO y se dice cuáles no coinciden;
 *   B. VGT_PRIMITIVE_TYPE y DRAW_INDEX_AUTO de 3 vértices; la valla (CACHE_FLUSH_AND_INV_TS) vacía las cachés del CB;
 *      se lee el destino por el BAR 0 y se compara píxel a píxel;
 *   C. solo si B no dio los píxeles: FLUSH_AND_INV_CB_PIXEL_DATA y SURFACE_SYNC del CB 0, y se lee otra vez (dice si
 *      era la caché del CB o es que no se dibujó).
 * Antes, por MMIO: GB_TILE_MODE8 = lineal alineado (el destino lo usa; la BIOS no rellena la tabla de mosaicos) y, solo
 * si la BIOS lo dejó a 0, PA_SC_FIFO_SIZE como Linux; los dos vuelven al parar el anillo. */
static uint32_t tri_px[GCN_TRI_PIXELS];
static uint32_t tri_buf[1024];
static gcn_tri_reg_t tri_tab[GCN_TRI_REGS_MAX];

static void tri_grbm(const char *que)
{
    klog("[GPU3D] gcn: triangulo, %s: GRBM_STATUS %x, GRBM_STATUS2 %x, GRBM_STATUS_SE0 %x, CP_STAT %x, RPTR %x, WPTR %x, "
         "VM_CONTEXT0 fallo %x (direccion %x)\n", que, rd(GCN_mmGRBM_STATUS), rd(GCN_mmGRBM_STATUS2), rd(GCN_mmGRBM_STATUS_SE0),
         rd(GCN_mmCP_STAT), rd(GCN_mmCP_RB0_RPTR), wptr, rd(GCN_mmVM_CTX0_FALHA_ESTADO), rd(GCN_mmVM_CTX0_FALHA_END));
}

/* Añade la valla, lo manda y espera. false si no cabe o la valla no llega en el plazo. */
static bool tri_entregar(const char *que, gcn_pm4_t *b)
{
    uint32_t us = 0, n = b->n;
    gcn_pm4_valla(b, cx.mc + CTRL_VALLA * 4u, ++seq);
    if (b->erro || !enviar(b->p, b->n)) {
        klog("[GPU3D] gcn: triangulo, %s: los paquetes no caben (%u palabras)\n", que, b->n);
        return false;
    }
    bool ok = esperar(CTRL_VALLA, seq, &us);
    if (ok) est_vallas++;
    else est_falhas++;
    klog("[GPU3D] gcn: triangulo, %s (%u palabras y la valla): %s en %u us (RPTR %x, WPTR %x, CP_STAT %x, GRBM_STATUS %x)\n", que, n,
         ok ? "terminado" : "NO TERMINA", us, rd(GCN_mmCP_RB0_RPTR), wptr, rd(GCN_mmCP_STAT), rd(GCN_mmGRBM_STATUS));
    return ok;
}

/* Lee el destino por el BAR 0 y lo compara. */
static void tri_ler(const char *que, gcn_tri_res_t *r)
{
    static const char *const esp[4] = { "", ", pero REFLEJADO en x", ", pero REFLEJADO en y", ", pero REFLEJADO en x y en y" };
    cx.hdp_invalidar();
    for (uint32_t i = 0; i < GCN_TRI_PIXELS; i++) tri_px[i] = cx.cpu[GCN_TRI_OFF_ALVO / 4u + i];
    gcn_tri_avaliar(tri_px, r);
    klog("[GPU3D] gcn: triangulo, leido %s: %u pixeles del color, %u de fondo, %u otros (el primero %x en %u,%u); %u fuera de "
         "sitio%s; esquina %x, (8,8) %x, (40,40) %x, final %x (color esperado %x, fondo %x)\n", que, r->cor, r->fundo, r->outros,
         r->outro_valor, r->outro_x, r->outro_y, r->erros, r->cor && r->espelho ? esp[r->espelho] : "", tri_px[0],
         tri_px[8u * GCN_TRI_LADO + 8u], tri_px[40u * GCN_TRI_LADO + 40u], tri_px[GCN_TRI_PIXELS - 1u], GCN_TRI_COR, GCN_TRI_FUNDO);
}

/* D634: hasta dónde llegó el dibujo: los contadores de la tubería antes y después (los 32 bits bajos de cada uno). */
static uint32_t tri_ps_ult;   /* invocaciones del PS del último dibujo */
static void tri_tuberia(void)
{
    uint32_t d[11];
    cx.hdp_invalidar();
    for (uint32_t i = 0; i < 11u; i++) d[i] = cx.cpu[CTRL_ESTAT + GCN_TRI_ESTAT_BYTES / 4u + 2u * i] - cx.cpu[CTRL_ESTAT + 2u * i];
    tri_ps_ult = d[GCN_ESTAT_PS];
    const char *que = !d[GCN_ESTAT_IA_VERT] ? "el dibujo no produjo vertices: el IA/VGT no lo tomo (tipo de primitiva, indices)" :
                      !d[GCN_ESTAT_VS] ? "hay vertices pero el VS no corrio (su direccion, RSRC, las CU)" :
                      !d[GCN_ESTAT_C_INV] ? "el VS corrio pero no llego ninguna primitiva al recorte" :
                      !d[GCN_ESTAT_C_PRIM] ? "el recorte descarto el triangulo (posiciones del VS, ventana, caras)" :
                      !d[GCN_ESTAT_PS] ? "el triangulo paso el recorte pero no cubrio ningun pixel (recortes, mascara de muestras)" :
                      "el PS corrio: si no hay pixeles, es el CB (formato, mascaras, destino) o la lectura";
    klog("[GPU3D] gcn: triangulo, tuberia (contadores despues menos antes): IA %u vertices y %u primitivas, VS %u, recorte entran %u "
         "y salen %u, PS %u pixeles: %s (segunda muestra, primera palabra %x)\n", d[GCN_ESTAT_IA_VERT], d[GCN_ESTAT_IA_PRIM], d[GCN_ESTAT_VS],
         d[GCN_ESTAT_C_INV], d[GCN_ESTAT_C_PRIM], d[GCN_ESTAT_PS], que, cx.cpu[CTRL_ESTAT + GCN_TRI_ESTAT_BYTES / 4u]);
}

static void tri_mapa(void)
{
    char l[33];
    klog("[GPU3D] gcn: triangulo, el destino (un pixel de cada 2x4; # color, . fondo, ? otro):\n");
    for (uint32_t f = 0; f < 16u; f++) {
        gcn_tri_linha(tri_px, f, l);
        klog("[GPU3D] gcn:   %s\n", l);
    }
}

/* Un sombreador a la zona, con relleno a cero; false si lo leído de vuelta no es lo escrito. */
static bool tri_sombra(uint32_t off, const uint32_t *p, uint32_t n)
{
    for (uint32_t i = 0; i < GCN_TRI_SOMBRA_BYTES / 4u; i++) cx.cpu[off / 4u + i] = i < n ? p[i] : 0u;
    cx.hdp_vaciar();
    cx.hdp_invalidar();
    for (uint32_t i = 0; i < n; i++)
        if (cx.cpu[off / 4u + i] != p[i]) return false;
    return true;
}

/* D634 (segunda prueba en el 745 G3: IA 3 vértices, VS 3, el recorte deja pasar el triángulo y el PS no corre ni una
 * vez): como el dibujo termina en microsegundos y no cuelga nada, si el triángulo de base no sale se prueban en el mismo
 * arranque unas variantes, cada una con el estado completo de nuevo, lo suyo encima, su dibujo con los contadores y una
 * línea; la que dé píxeles dice qué le falta al estado de base. Si una no termina, se para el anillo como siempre. */
typedef struct {
    const char *nome;
    uint32_t prim, nvert;
    bool vs_fixo, ps32;
    uint32_t n, reg[5], val[5];
} tri_exp_t;
static const tri_exp_t tri_exps[] = {
    { "lista de rectangulos (como las pruebas de libdrm): el cuadrado entero", GCN_PRIM_RETANGULOS, 3, false, false, 0, { 0 }, { 0 } },
    { "un punto de 16x16 con un VS de posicion fija (sin el indice del vertice)", GCN_PRIM_PONTOS, 1, true, false, 2,
      { 0xA280u, 0xA281u }, { 0x00800080u, 0xFFFF0000u } },
    { "PA_SC_MODE_CNTL_1 a 0 (como estaba)", GCN_PRIM_TRIANGULOS, 3, false, false, 1, { 0xA293u }, { 0 } },
    /* Los demás recortes siguen al tamaño del destino: nunca se escribe fuera de su memoria. */
    { "sin el recorte de la ventana (PA_SC_MODE_CNTL_0 0)", GCN_PRIM_TRIANGULOS, 3, false, false, 1, { 0xA292u }, { 0 } },
    { "sin recorte de geometria (CLIP_DISABLE)", GCN_PRIM_TRIANGULOS, 3, false, false, 1, { 0xA204u }, { 0x00010000u } },
    { "HiZ y HiS forzados apagados y DB_SHADER_CONTROL 0", GCN_PRIM_TRIANGULOS, 3, false, false, 2, { 0xA003u, 0xA203u }, { 0x00000015u, 0 } },
    { "PS que exporta 32 bits por canal (COL_FORMAT 32_ABGR)", GCN_PRIM_TRIANGULOS, 3, false, true, 1, { 0xA1C5u }, { 9u } },
    { "ventana con la y al reves y caras al otro lado", GCN_PRIM_TRIANGULOS, 3, false, false, 2, { 0xA111u, 0xA205u }, { 0xC2000000u, 0x00000004u } },
    { "PIX_CENTER 0 y sin EDGERULE ni DB_EQAA", GCN_PRIM_TRIANGULOS, 3, false, false, 3, { 0xA2F9u, 0xA08Cu, 0xA201u }, { 0x0000002Cu, 0xAA99AAAAu, 0 } },
};
#define N_TRI_EXPS ((uint32_t)(sizeof tri_exps / sizeof tri_exps[0]))

/* Devuelve los bits de las variantes que dieron algún píxel; false en *vivo si una colgó (anillo ya parado). */
static uint32_t tri_experimentos(const gcn_tri_end_t *e, bool *vivo)
{
    uint32_t bem = 0, vs2[16], ps2[16], nv = gcn_isa_vs_fixo(vs2, 16), np = gcn_isa_ps_plano32(ps2, 16);
    *vivo = true;
    if (!nv || !np) return 0;
    for (uint32_t i = 0; i < 128u; i++) {
        cx.cpu[GCN_TRI_OFF_VS2 / 4u + i] = i < nv ? vs2[i] : 0u;
        cx.cpu[GCN_TRI_OFF_PS2 / 4u + i] = i < np ? ps2[i] : 0u;
    }
    for (uint32_t x = 0; x < N_TRI_EXPS; x++) {
        const tri_exp_t *t = &tri_exps[x];
        gcn_pm4_t b;
        gcn_tri_res_t r;
        char q[24];
        snformatar(q, sizeof q, "variante %u", x + 1u);
        for (uint32_t i = 0; i < GCN_TRI_PIXELS; i++) cx.cpu[GCN_TRI_OFF_ALVO / 4u + i] = GCN_TRI_FUNDO;
        for (uint32_t i = 0; i < 2u * GCN_TRI_ESTAT_BYTES / 4u; i++) cx.cpu[CTRL_ESTAT + i] = 0;
        cx.hdp_vaciar();
        gcn_pm4_iniciar(&b, tri_buf, 512);
        gcn_tri_estado(&b, e);
        for (uint32_t i = 0; i < t->n; i++) gcn_pm4_reg(&b, t->reg[i], t->val[i]);
        if (t->vs_fixo) gcn_pm4_reg(&b, GCN_mmSPI_SHADER_PGM_LO_VS, (uint32_t)((cx.mc + GCN_TRI_OFF_VS2) >> 8));
        if (t->ps32) gcn_pm4_reg(&b, GCN_mmSPI_SHADER_PGM_LO_PS, (uint32_t)((cx.mc + GCN_TRI_OFF_PS2) >> 8));
        gcn_tri_desenho_prim(&b, t->prim, t->nvert, cx.mc + CTRL_ESTAT * 4u);
        if (!tri_entregar(q, &b)) {
            tri_grbm(q);
            estado("una variante del triangulo no termina");
            diagnostico(q);
            gcn_gfx_parar("una variante del triangulo no termina");
            *vivo = false;
            return bem;
        }
        tri_tuberia();
        cx.hdp_invalidar();
        for (uint32_t i = 0; i < GCN_TRI_PIXELS; i++) tri_px[i] = cx.cpu[GCN_TRI_OFF_ALVO / 4u + i];
        gcn_tri_avaliar(tri_px, &r);
        bool algo = r.cor || r.outros;
        klog("[GPU3D] gcn: triangulo, variante %u (%s): PS %u, %u pixeles del color, %u de fondo, %u otros (el primero %x en %u,%u): %s\n",
             x + 1u, t->nome, tri_ps_ult, r.cor, r.fundo, r.outros, r.outro_valor, r.outro_x, r.outro_y, algo ? "SALEN PIXELES" : "nada");
        if (algo) {
            if (!bem) tri_mapa();
            bem |= 1u << x;
        }
    }
    klog("[GPU3D] gcn: triangulo, variantes que dan pixeles (bits): %x de %u probadas\n", bem, N_TRI_EXPS);
    return bem;
}

bool gcn_gfx_triangulo(char *m, int nm)
{
    if (!ativo) { snformatar(m, (size_t)nm, "el anillo GFX no esta en marcha"); return false; }
    gcn_tri_end_t e = { cx.mc + GCN_TRI_OFF_VS, cx.mc + GCN_TRI_OFF_PS, cx.mc + GCN_TRI_OFF_ALVO };
    uint32_t vs[32], ps[32], nvs = gcn_isa_vs_id(vs, 32), nps = gcn_isa_ps_plano(ps, 32);
    uint32_t nt = gcn_tri_tabela(&e, tri_tab, GCN_TRI_REGS_MAX);
    if (!nvs || !nps || !nt) { snformatar(m, (size_t)nm, "los sombreadores o la tabla del estado no se montan"); return false; }
    /* 1. Lo que hay (solo leer) y los dos registros de configuración. */
    uint32_t t8 = rd(GCN_mmGB_TILE_MODE8), fifo = rd(GCN_mmPA_SC_FIFO_SIZE);
    klog("[GPU3D] gcn: triangulo, antes: CC_RB_BACKEND_DISABLE %x, GC_USER_RB_BACKEND_DISABLE %x, GB_ADDR_CONFIG %x, GRBM_GFX_INDEX %x, "
         "PA_SC_FIFO_SIZE %x, GB_TILE_MODE0 %x, GB_TILE_MODE8 %x, PA_SC_RASTER_CONFIG %x\n", rd(GCN_mmCC_RB_BACKEND_DISABLE),
         rd(GCN_mmGC_USER_RB_BACKEND_DISABLE), rd(GCN_mmGB_ADDR_CONFIG), rd(GCN_mmGRBM_GFX_INDEX), fifo, rd(GCN_mmGB_TILE_MODE0), t8,
         rd(GCN_mmPA_SC_RASTER_CONFIG));
    if (!tri_tocado) { o_tile8 = t8; o_fifo = fifo; tri_tocado = true; }
    wr(GCN_mmGB_TILE_MODE8, GCN_TILE_LINEAR_ALINHADO);
    if (fifo == 0) wr(GCN_mmPA_SC_FIFO_SIZE, GCN_FIFO_SIZE_LINUX);
    klog("[GPU3D] gcn: triangulo, configuracion: GB_TILE_MODE8 %x -> %x (lineal alineado, para el destino), PA_SC_FIFO_SIZE %x -> %x%s\n",
         t8, rd(GCN_mmGB_TILE_MODE8), fifo, rd(GCN_mmPA_SC_FIFO_SIZE), fifo ? " (el de la BIOS, sin tocar)" : " (estaba a 0: el de Linux)");
    /* 2. La memoria: sombreadores y el destino con el color de fondo. */
    bool mem_ok = tri_sombra(GCN_TRI_OFF_VS, vs, nvs) && tri_sombra(GCN_TRI_OFF_PS, ps, nps);
    for (uint32_t i = 0; i < GCN_TRI_PIXELS; i++) cx.cpu[GCN_TRI_OFF_ALVO / 4u + i] = GCN_TRI_FUNDO;
    cx.hdp_vaciar();
    cx.hdp_invalidar();
    mem_ok = mem_ok && cx.cpu[GCN_TRI_OFF_ALVO / 4u] == GCN_TRI_FUNDO && cx.cpu[GCN_TRI_OFF_ALVO / 4u + GCN_TRI_PIXELS - 1u] == GCN_TRI_FUNDO;
    klog("[GPU3D] gcn: triangulo, memoria: VS de %u palabras en el MC %x:%x (primera %x), PS de %u en %x:%x (primera %x), destino "
         "%ux%u RGBA8 en %x:%x relleno con %x: %s\n", nvs, (uint32_t)(e.vs_mc >> 32), (uint32_t)e.vs_mc, vs[0], nps,
         (uint32_t)(e.ps_mc >> 32), (uint32_t)e.ps_mc, ps[0], GCN_TRI_LADO, GCN_TRI_LADO, (uint32_t)(e.alvo_mc >> 32),
         (uint32_t)e.alvo_mc, GCN_TRI_FUNDO, mem_ok ? "bien" : "LO LEIDO NO ES LO ESCRITO");
    if (!mem_ok) { snformatar(m, (size_t)nm, "la zona del triangulo no guarda lo escrito"); return false; }
    /* 3. A0 (tras la segunda prueba en el 745 G3): todos los registros de contexto a 0, y A: el estado, sin dibujar. */
    gcn_pm4_t b;
    gcn_pm4_iniciar(&b, tri_buf, 1024);
    gcn_tri_zerar(&b);
    if (!tri_entregar("A0, los registros de contexto a cero", &b)) {
        tri_grbm("A0");
        estado("el contexto a cero no termina");
        diagnostico("triangulo A0");
        gcn_gfx_parar("el contexto a cero del triangulo no termina");
        snformatar(m, (size_t)nm, "el CP no termina de poner el contexto a cero; anillo parado");
        return false;
    }
    gcn_pm4_iniciar(&b, tri_buf, 512);
    gcn_tri_estado(&b, &e);
    if (!tri_entregar("A, el estado", &b)) {
        tri_grbm("A");
        estado("el estado del triangulo no termina");
        diagnostico("triangulo A");
        gcn_gfx_parar("el estado del triangulo no termina");
        snformatar(m, (size_t)nm, "el CP no termina el estado del triangulo (%u registros); anillo parado", nt);
        return false;
    }
    /* Leídos de vuelta por MMIO: cuántos coinciden y los primeros que no. D634 (primera prueba en el 745 G3: 36 de 117, con
     * basura en los de contexto): por MMIO se lee OTRO contexto del que escribe el CP (hay 8), así que los de contexto se
     * cuentan aparte de los de sombreadores (que no van por contexto) y no son un fallo. */
    uint32_t dif = 0, dif_sh = 0, n_sh = 0, k = 0;
    char l[400];
    l[0] = 0;
    for (uint32_t i = 0; i < nt; i++) {
        bool sh = tri_tab[i].reg < GCN_REG_SH_FIM;
        uint32_t v = rd(tri_tab[i].reg);
        if (sh) n_sh++;
        if (v == tri_tab[i].valor) continue;
        if (sh) dif_sh++;
        if (dif++ < 4u) { snformatar(l + k, sizeof l - k, "%s%s %x (mandado %x)", k ? ", " : "", tri_tab[i].nome, v, tri_tab[i].valor); while (l[k]) k++; }
    }
    klog("[GPU3D] gcn: triangulo, estado leido de vuelta por MMIO: de sombreadores %u de %u, de contexto %u de %u (por MMIO se lee "
         "otro contexto: no es un fallo)%s%s\n", n_sh - dif_sh, n_sh, nt - n_sh - (dif - dif_sh), nt - n_sh, dif ? "; distintos: " : "", l);
    /* Y unos pocos leídos por el propio CP (COPY_DATA de registro a memoria, lo de la prueba 1f): lo que él ve. */
    static const struct { uint32_t reg; const char *nome; } pelo_cp[] = {
        { GCN_mmCB_COLOR0_BASE, "CB_COLOR0_BASE" }, { GCN_mmCB_COLOR0_INFO, "CB_COLOR0_INFO" }, { 0xA08Eu, "CB_TARGET_MASK" },
        { 0xA095u, "PA_SC_VPORT_SCISSOR_0_BR" }, { GCN_mmIA_MULTI_VGT_PARAM, "IA_MULTI_VGT_PARAM" },
        { GCN_mmSPI_SHADER_PGM_LO_VS, "SPI_SHADER_PGM_LO_VS" } };
    gcn_pm4_iniciar(&b, tri_buf, 512);
    for (uint32_t i = 0; i < 6u; i++) { cx.cpu[CTRL_REGS + i] = 0x0BADC0DEu; gcn_pm4_copiar_reg(&b, pelo_cp[i].reg, cx.mc + (CTRL_REGS + i) * 4u); }
    cx.hdp_vaciar();
    if (tri_entregar("A2, registros leidos por el CP (COPY_DATA)", &b)) {
        k = 0;
        l[0] = 0;
        cx.hdp_invalidar();
        for (uint32_t i = 0; i < 6u; i++) {
            uint32_t esp = 0;
            for (uint32_t j = 0; j < nt; j++) if (tri_tab[j].reg == pelo_cp[i].reg) esp = tri_tab[j].valor;
            snformatar(l + k, sizeof l - k, "%s%s %x (mandado %x)", k ? ", " : "", pelo_cp[i].nome, cx.cpu[CTRL_REGS + i], esp);
            while (l[k]) k++;
        }
        klog("[GPU3D] gcn: triangulo, segun el CP: %s\n", l);
    } else {
        tri_grbm("A2");
        diagnostico("triangulo A2");
        gcn_gfx_parar("la lectura de registros por el CP no termina");
        snformatar(m, (size_t)nm, "el CP no termina COPY_DATA de los registros del triangulo; anillo parado");
        return false;
    }
    /* 4. B: el dibujo. */
    gcn_tri_res_t r;
    gcn_pm4_iniciar(&b, tri_buf, 512);
    for (uint32_t i = 0; i < 2u * GCN_TRI_ESTAT_BYTES / 4u; i++) cx.cpu[CTRL_ESTAT + i] = 0;
    cx.hdp_vaciar();
    gcn_tri_desenho(&b, cx.mc + CTRL_ESTAT * 4u);
    if (!tri_entregar("B, el dibujo (DRAW_INDEX_AUTO de 3 vertices)", &b)) {
        tri_grbm("B");
        estado("el dibujo del triangulo no termina");
        diagnostico("triangulo B");
        tri_tuberia();
        tri_ler("con el dibujo sin terminar", &r);
        gcn_gfx_parar("el dibujo del triangulo no termina");
        snformatar(m, (size_t)nm, "la GPU no termina el dibujo (%u pixeles del color); anillo parado", r.cor);
        return false;
    }
    tri_grbm("tras el dibujo");
    tri_tuberia();
    tri_ler("tras la valla", &r);
    /* 5. C: solo si no salió. */
    if (!r.bem) {
        gcn_pm4_iniciar(&b, tri_buf, 512);
        gcn_pm4_sincronizar_cb(&b);
        if (!tri_entregar("C, SURFACE_SYNC del CB", &b)) {
            tri_grbm("C");
            estado("SURFACE_SYNC no termina");
            diagnostico("triangulo C");
            gcn_gfx_parar("SURFACE_SYNC del triangulo no termina");
            snformatar(m, (size_t)nm, "SURFACE_SYNC no termina; anillo parado");
            return false;
        }
        tri_ler("tras SURFACE_SYNC", &r);
    }
    tri_mapa();
    if (!r.bem) {
        bool vivo = true;
        gcn_tri_res_t r0 = r;
        uint32_t ve = tri_experimentos(&e, &vivo);
        r = r0;
        if (!vivo) { snformatar(m, (size_t)nm, "el triangulo no sale y una variante no termina (dieron pixeles: %x); anillo parado", ve); return false; }
        diagnostico("triangulo sin los pixeles");
        snformatar(m, (size_t)nm, "%s (%u del color, %u de fondo, %u otros, %u fuera de sitio)", !r.cor && !r.outros ? "la GPU termina "
                   "y el destino sigue intacto" : r.outros && !r.cor ? "la GPU escribe pero no el color esperado" : "el triangulo no "
                   "sale donde debe", r.cor, r.fundo, r.outros, r.erros);
        klog("[GPU3D] gcn: triangulo: FALLO: %s; el anillo sigue en marcha\n", m);
        return false;
    }
    klog("[GPU3D] gcn: triangulo: BIEN: %u pixeles del color %x dentro y %u de fondo fuera, dibujados por la GPU (VS y PS propios; "
         "PA_SC_MODE_CNTL_1 %x)\n", r.cor, tri_px[0], r.fundo, GCN_SC_MODE_CNTL_1_LINEAL);
    tri_pronto = true;
    return true;
}

/* ------------------------------------------------------------------------------------------------------------------
 * D637: energía del GFX. El «clock gating» (gcn_pm4.c, gcn_cg_*) con el anillo en marcha, y una carga de prueba: el
 * dibujo del triángulo repetido (muchos DRAW_INDEX_AUTO por entrega, cada entrega con su valla y su plazo) para medir
 * la SCLK, la actividad y la temperatura con el GFX trabajando. */
static const char *cg_texto(uint32_t f, char *t, uint32_t nt)
{
    snformatar(t, nt, "%s%s%s%s%s%s%s%s", f & GCN_CG_MGCG ? "MGCG " : "", f & GCN_CG_CGCG ? "CGCG " : "", f & GCN_CG_CGLS ? "CGLS " : "",
               f & GCN_CG_CGTS ? "CGTS " : "", f & GCN_CG_CGTS_LS ? "CGTS-LS " : "", f & GCN_CG_RLC_LS ? "RLC-LS " : "",
               f & GCN_CG_CP_LS ? "CP-LS " : "", f ? "" : "ninguno ");
    return t;
}

uint32_t gcn_gfx_cg_estado(void) { return ativo ? gcn_cg_ler(&cp_io) : 0u; }
bool gcn_gfx_cg_ligado(void) { return cg.ligado; }

void gcn_gfx_energia_log(const char *que)
{
    if (!cx.mmio || !programado) { klog("[GPU3D] gcn: energia (%s): el anillo GFX no esta en marcha\n", que); return; }
    char t[64];
    uint32_t g = rd(GCN_mmRLC_GPM_STAT);
    klog("[GPU3D] gcn: energia (%s): «clock gating» %s(%s); MGCG_OVERRIDE %x, CGCG_CGLS_CTRL %x, CGTS_SM_CTRL %x, RLC_MEM_SLP %x, "
         "CP_MEM_SLP %x, CP_INT_CNTL_RING0 %x, RLC_PG_CNTL %x, RLC_GPM_STAT %x (GFX %s, reloj %s), IH_RB_CNTL %x, IH_CNTL %x, "
         "GRBM_STATUS %x\n", que, cg_texto(gcn_cg_ler(&cp_io), t, sizeof t), cg.ligado ? "encendido aqui" : "como al arrancar el anillo",
         rd(GCN_mmRLC_CGTT_MGCG_OVERRIDE), rd(GCN_mmRLC_CGCG_CGLS_CTRL), rd(GCN_mmCGTS_SM_CTRL_REG), rd(GCN_mmRLC_MEM_SLP_CNTL),
         rd(GCN_mmCP_MEM_SLP_CNTL), rd(GCN_mmCP_INT_CNTL_RING0), rd(GCN_mmRLC_PG_CNTL), g, (g & GCN_GPM_GFX_ENERGIA) ? "encendido" : "APAGADO",
         (g & GCN_GPM_GFX_RELOGIO) ? "encendido" : "parado", rd(GCN_mmIH_RB_CNTL), rd(GCN_mmIH_CNTL), rd(GCN_mmGRBM_STATUS));
}

/* Una valla sola, para comprobar que el anillo sigue vivo tras cambiar los relojes. */
static bool valla_viva(uint32_t *us)
{
    uint32_t buf[16];
    gcn_pm4_t b;
    gcn_pm4_iniciar(&b, buf, 16);
    gcn_pm4_valla(&b, cx.mc + CTRL_VALLA * 4u, ++seq);
    if (b.erro || !enviar(buf, b.n) || !esperar(CTRL_VALLA, seq, us)) { est_falhas++; return false; }
    est_vallas++;
    return true;
}

bool gcn_gfx_cg(bool ligar, char *m, int nm)
{
    char t[64], t2[64];
    if (!ativo) { snformatar(m, (size_t)nm, "el anillo GFX no esta en marcha"); return false; }
    if (!cx.carrizo) { snformatar(m, (size_t)nm, "solo Carrizo"); return false; }
    uint32_t antes = gcn_cg_ler(&cp_io), us = 0;
    uint64_t t0 = cx.tsc();
    bool ok;
    m[0] = 0;
    if (ligar) {
        /* Los avisos de reposo del CP solo si el IH está apagado (como lo deja la BIOS): así no llega ninguna
         * interrupción a la CPU, que no tiene manejador. */
        bool sem_ih = !(rd(GCN_mmIH_RB_CNTL) & 1u) && !(rd(GCN_mmIH_CNTL) & 1u);
        ok = gcn_cg_ligar(&cp_io, &cg, sem_ih, m, (uint32_t)nm);
    } else ok = gcn_cg_desligar(&cp_io, &cg, m, (uint32_t)nm);
    uint32_t us_cg = cx.us_desde(t0);
    klog("[GPU3D] gcn: «clock gating» del GFX %s: %s%s%s en %u us; antes %s-> ahora %s; %u esperas del serdes (%u agotadas), modo "
         "seguro del RLC en %u us como mucho%s\n", ligar ? "ENCENDER" : "apagar", ok ? "bien" : "NO: ", ok ? "" : m, "", us_cg,
         cg_texto(antes, t, sizeof t), cg_texto(gcn_cg_ler(&cp_io), t2, sizeof t2), cg.esperas, cg.esgotadas, cg.seguro_voltas * 10u,
         ligar && ok ? (cg.com_int ? ", con los avisos de reposo del CP" : ", SIN los avisos de reposo (el IH esta encendido)") : "");
    gcn_gfx_energia_log(ligar ? "tras encender el «clock gating»" : "tras apagar el «clock gating»");
    /* El anillo tiene que seguir contestando; si no, fuera el «clock gating» y, si ni así, el anillo parado. */
    if (!valla_viva(&us)) {
        klog("[GPU3D] gcn: la valla NO llega tras cambiar los relojes (%u us): se deshace\n", us);
        if (cg.ligado) (void)gcn_cg_desligar(&cp_io, &cg, t, sizeof t);
        if (!valla_viva(&us)) {
            diagnostico("valla tras el «clock gating»");
            gcn_gfx_parar("el anillo no contesta tras cambiar los relojes");
            snformatar(m, (size_t)nm, "el anillo dejo de contestar; parado y todo como estaba");
            return false;
        }
        snformatar(m, (size_t)nm, "con el «clock gating» la valla no llegaba; apagado otra vez y el anillo sigue");
        return false;
    }
    klog("[GPU3D] gcn: el anillo sigue vivo con los relojes nuevos: valla en %u us\n", us);
    return ok;
}

/* La carga: durante «ms» (como mucho 1000 por llamada), entregas con todos los dibujos del triángulo que caben en el
 * búfer y una valla. En *desenhos, los dibujos hechos. false si una valla no llega (anillo parado) o si al final el
 * destino ya no tiene el triángulo. */
bool gcn_gfx_carga(uint32_t ms, uint32_t *desenhos, uint32_t *entregas)
{
    *desenhos = *entregas = 0;
    if (!ativo || !tri_pronto) return false;
    if (ms > 1000u) ms = 1000u;
    acel_prazo_t pz;
    acel_prazo(&pz, ms);
    gcn_pm4_t b;
    for (uint32_t v = 0; v < 2000000u && !acel_prazo_esgotado(&pz); v++) {
        uint32_t n = 0, us = 0;
        gcn_pm4_iniciar(&b, tri_buf, 1024);
        while (b.n + 24u < b.cap && gcn_tri_desenho_prim(&b, GCN_PRIM_TRIANGULOS, 3, 0)) n++;
        gcn_pm4_valla(&b, cx.mc + CTRL_VALLA * 4u, ++seq);
        if (b.erro || !enviar(b.p, b.n) || !esperar(CTRL_VALLA, seq, &us)) {
            est_falhas++;
            klog("[GPU3D] gcn: carga: la entrega %u (%u dibujos) NO TERMINA en %u us\n", *entregas, n, us);
            tri_grbm("carga");
            diagnostico("carga");
            gcn_gfx_parar("la carga de prueba no termina");
            return false;
        }
        est_vallas++;
        *desenhos += n;
        (*entregas)++;
    }
    gcn_tri_res_t r;
    cx.hdp_invalidar();
    for (uint32_t i = 0; i < GCN_TRI_PIXELS; i++) tri_px[i] = cx.cpu[GCN_TRI_OFF_ALVO / 4u + i];
    gcn_tri_avaliar(tri_px, &r);
    if (!r.bem) klog("[GPU3D] gcn: carga: tras %u dibujos el destino YA NO es el triangulo (%u del color, %u de fondo, %u otros)\n",
                     *desenhos, r.cor, r.fundo, r.outros);
    return r.bem;
}
bool gcn_gfx_carga_pronta(void) { return ativo && tri_pronto; }

/* ------------------------------------------------------------------------------------------------------------------
 * D638: el anillo para el 3D (gpu3d_gcn.c). Las entregas van con su valla y no se espera aquí: quien llama sondea
 * gcn_gfx_3d_valla() con su plazo (dentro de una llamada al sistema no se duerme: D637). */
bool gcn_gfx_3d_tomar(gcn_gfx_mem3d_t *m, char *mt, int nm)
{
    if (!ativo) { snformatar(mt, (size_t)nm, "el anillo GFX no esta en marcha (kconfig gfx_gcn=3d y reiniciar)"); return false; }
    *m = (gcn_gfx_mem3d_t){ 0 };
    if (!cx.m3d) { snformatar(mt, (size_t)nm, "sin memoria para el 3D detras de la zona del GFX"); return false; }
    if (!cx.m3d(m, mt, nm)) return false;
    uint32_t t8 = rd(GCN_mmGB_TILE_MODE8), fifo = rd(GCN_mmPA_SC_FIFO_SIZE);
    if (!tri_tocado) { o_tile8 = t8; o_fifo = fifo; tri_tocado = true; }
    wr(GCN_mmGB_TILE_MODE8, GCN_TILE_LINEAR_ALINHADO);
    if (fifo == 0) wr(GCN_mmPA_SC_FIFO_SIZE, GCN_FIFO_SIZE_LINUX);
    tri_pronto = false;   /* el estado del triángulo de la D634 ya no es el que hay */
    klog("[GPU3D] gcn: 3d: memoria de %u KB en el MC %x:%x (%u KB legibles por la RAM); GB_TILE_MODE8 %x -> %x, PA_SC_FIFO_SIZE %x -> %x\n",
         m->bytes >> 10, (uint32_t)(m->mc >> 32), (uint32_t)m->mc, m->lei_bytes >> 10, t8, rd(GCN_mmGB_TILE_MODE8), fifo,
         rd(GCN_mmPA_SC_FIFO_SIZE));
    return true;
}

uint32_t gcn_gfx_3d_entregar(gcn_pm4_t *b)
{
    if (!ativo || b->erro || b->n + GCN_GFX_3D_VALLA_DW > b->cap || b->n + GCN_GFX_3D_VALLA_DW > GCN_GFX_3D_LOTE_MAX) return 0;
    uint32_t n = b->n, s = seq + 1u;
    if (!s) s = 1;
    gcn_pm4_valla(b, cx.mc + CTRL_VALLA * 4u, s);
    if (b->erro || !enviar(b->p, b->n)) { b->n = n; b->erro = false; return 0; }
    seq = s;
    est_vallas++;
    return s;
}

bool gcn_gfx_3d_valla(uint32_t s) { return ativo && (int32_t)(ctrl(CTRL_VALLA) - s) >= 0; }

void gcn_gfx_3d_escrito(void)
{
    if (!cx.mmio) return;
#ifndef R600_ANFITRION
    __asm__ volatile("sfence" ::: "memory");
#endif
    cx.hdp_vaciar();
}

void gcn_gfx_3d_invalidar(void) { if (cx.mmio) cx.hdp_invalidar(); }

void gcn_gfx_3d_log(const char *que)
{
    if (!cx.mmio) return;
    klog("[GPU3D] gcn: 3d, %s: GB_TILE_MODE8 %x, GRBM_GFX_INDEX %x, VM_CONTEXT0_CNTL %x\n", que, rd(GCN_mmGB_TILE_MODE8), rd(GCN_mmGRBM_GFX_INDEX), rd(GCN_mmVM_CONTEXT0_CNTL));
    klog("[GPU3D] gcn: 3d, %s: GRBM_STATUS %x, GRBM_STATUS2 %x, CP_STAT %x, RPTR %x, WPTR %x, valla %x de %x, VM_CONTEXT0 fallo %x (direccion %x, "
         "cliente %x)\n", que, rd(GCN_mmGRBM_STATUS), rd(GCN_mmGRBM_STATUS2), rd(GCN_mmCP_STAT), rd(GCN_mmCP_RB0_RPTR), wptr, ativo ? ctrl(CTRL_VALLA) : 0u,
         seq, rd(GCN_mmVM_CTX0_FALHA_ESTADO), rd(GCN_mmVM_CTX0_FALHA_END), rd(GCN_mmVM_CTX0_FALHA_CLIENTE));
}

void gcn_gfx_3d_fallo(const char *que)
{
    if (!ativo) return;
    est_falhas++;
    gcn_gfx_3d_log(que);
    estado(que);
    diagnostico(que);
    gcn_gfx_parar(que);
}

bool gcn_gfx_3d_estat(gcn_pm4_t *b, bool depois)
{
    if (!depois && !gcn_pm4_evento(b, GCN_EV_PIPELINESTAT_START, 0)) return false;
    return gcn_pm4_evento_end(b, GCN_EV_SAMPLE_PIPELINESTAT, 2, cx.mc + CTRL_ESTAT * 4u + (depois ? GCN_TRI_ESTAT_BYTES : 0u));
}

void gcn_gfx_3d_estat_ler(uint32_t d[11])
{
    cx.hdp_invalidar();
    for (uint32_t i = 0; i < 11u; i++) d[i] = cx.cpu[CTRL_ESTAT + GCN_TRI_ESTAT_BYTES / 4u + 2u * i] - cx.cpu[CTRL_ESTAT + 2u * i];
}
