// SPDX-License-Identifier: GPL-2.0-or-later
/* acel_gcn_sdma.c - copiar y rellenar rectángulos con el SDMA de las Radeon GCN 1.1
 * (Sea Islands: Bonaire, Hawaii y las APU Kaveri, Kabini, Mullins) y GCN 1.2
 * (Volcanic Islands: Tonga, Fiji y las APU Carrizo, Stoney). D608 (v8.5.9r2); la
 * capa común es la de la D195 y el modelo, el de la D360 (GCN 1.0 por su DMA).
 *
 * SIN PROBAR EN HARDWARE: QEMU no emula ninguna Radeon. La primera máquina es un
 * HP EliteBook 745 G3 (AMD PRO A8-8600B, Carrizo, Radeon R6, 1002:9874). La capa
 * común solo lo activa si su autoprueba completa da los mismos píxeles que la CPU
 * y termina a tiempo (ninguna está en «confirmadas»). Se puede apagar con
 * «kconfig sdma_gcn=no» (o mkimagem.py --sin-sdma-gcn), con «2D por la GPU:
 * Desactivado» en Configuración, con --sin-acel2d o con Mayús al arrancar.
 *
 * Diferencias con GCN 1.0 (D360):
 *   - el motor es el SDMA, que corre un microcódigo: se carga desde el ramdisk
 *     (/lib/firmware/amdgpu/<familia>_sdma.bin, linux-firmware) por
 *     SDMA0_UCODE_ADDR/DATA, como cik_sdma_load_microcode (Linux 6.6) y
 *     sdma_v3_0_load_microcode (Linux 4.13, «fw_load_type=0»: en VI el Linux de
 *     hoy lo deja al SMU). El archivo se comprueba antes de tocar nada: cabecera,
 *     tamaños, IP del SDMA, y tamaño y CRC-32 de los de linux-firmware 20241110.
 *     Revisión (depurador, 2026-12-02): en Carrizo y Stoney Linux carga por defecto
 *     el SDMA por el SMU (cz_smumgr.c, AMDGPU_UCODE_ID_SDMA0/1), pero la carga
 *     directa es un camino que el propio amdgpu tuvo para esas APU: en 4.2-4.10,
 *     «amdgpu.smc_load_fw=0» (adev->firmware.smu_load = false) y en 4.11-4.13
 *     amdgpu_ucode_get_load_type devuelve AMDGPU_FW_LOAD_DIRECT con
 *     «fw_load_type=0» para CHIP_CARRIZO/CHIP_STONEY; sdma_v3_0_start llama
 *     entonces a sdma_v3_0_load_microcode, que es lo que se hace aquí. El SMU no se
 *     toca. La carga no se puede verificar leyendo (amdgpu no lee nunca
 *     SDMA0_UCODE_DATA): la verifica la prueba del anillo (prueba 1); si falla, el
 *     motor se vuelve a parar, sus registros quedan como estaban y copia la CPU;
 *   - el ramdisk se lee directamente (el SGFS ya está en memoria): no hace falta
 *     esperar al sistema de archivos (el arranque diferido que pedía la D360);
 *   - el MMIO está en el BAR 5 (rmmio de amdgpu desde Bonaire);
 *   - otros paquetes (gcn_sdma.h) y otros registros (oss_2_0_d.h / oss_3_0_d.h);
 *   - pantalla DCE 8 / 10 / 11: los mismos GRPH_* con otros desplazamientos por
 *     controlador en DCE 10/11 (gcn_sdma_crtc_desloc);
 *   - en las APU la «VRAM» es memoria robada: el MC la ve en MC_VM_FB_LOCATION y la
 *     CPU por el BAR 0 (HDP) como en una dedicada. En ellas NO se apaga el bus
 *     maestro (la pantalla y la memoria robada van por el bus del sistema: no se
 *     arriesga una pantalla negra); en las dedicadas sí, como en la D360.
 *     Revisión: en una APU el SDMA llega a la memoria robada por el MC (Garlic), sin
 *     pasar por el bus PCI, así que el bus maestro no debería hacer falta; si el
 *     firmware lo dejó apagado y la prueba del anillo falla, se enciende (como
 *     pci_set_master en amdgpu_device_init) y se repite una vez. La capa común deja
 *     el registro de órdenes como estaba al soltar la tarjeta;
 *   - por UEFI no hay bloque VBE: la capa común solo sabe lo que ocupa la pantalla
 *     (t->memoria = pitch x alto) y el anillo no cabría nunca. Entonces se usa
 *     CONFIG_MEMSIZE (lo que la tarjeta dice que tiene) menos 1 MB al final (ahí
 *     dejan la VBIOS y el SMU su zona reservada, amdgpu_atombios_allocate_fb_scratch),
 *     y como siempre no más de 64 MB desde el principio del BAR 0.
 *
 * GART/VM (D608): VMID 0 con la memoria virtual de la GPU apagada (VM_CONTEXT0_CNTL
 * sin el bit 0, solo se lee) y solo direcciones del MC dentro de la VRAM: la
 * pantalla, la zona de prueba, el anillo, la página de control (valla, prueba,
 * puntero de lectura que escribe el motor) y la zona de paso, todo detrás de la
 * pantalla en la memoria del VBE/GOP. No se programa ni la GART ni la TLB L1.
 *
 * Lo que no se toca: el SDMA 1, el CP, el RLC, el SMU, los relojes y la energía
 * (SDMA0_CLK_CTRL y SDMA0_POWER_CNTL solo se leen), el modo de pantalla, el
 * IH (sin interrupciones: se apagan las del SDMA 0 en SDMA0_CNTL), los
 * doorbells (apagados en el anillo; el puntero de escritura va por registro) y
 * SRBM_SOFT_RESET (solo se lee). Toda espera tiene plazo (TSC). Al apagar: anillo
 * e IB apagados, el motor parado (HALT, como sdma_v3_0_enable(false)) y sus
 * registros como estaban.
 *
 * Revisión de velocidad (D608, 2026-12-03; en el 745 G3 la r2 daba GPU 896 us frente a
 * CPU 339 us): el puntero de lectura ya no se relee en cada paquete (livre_anel), el
 * anillo va en WC (con SFENCE antes del vaciado del HDP; vuelta a UC si así no pasa las
 * pruebas), las copias van en una COPY_LINEAR_SUB_WINDOW por rectángulo (o por franja si
 * se solapan) cuando la prueba 5 da lo esperado, y el registro dice dónde se va el
 * tiempo (medida tras las pruebas y cuentas de envío y espera).
 *
 * Referencia de los números (licencia MIT/X11 de AMD): cik_sdma.c, sdma_v3_0.c,
 * cikd.h, vid.h, tonga_sdma_pkt_open.h, amdgpu_ucode.h, gmc_v7_0.c, gmc_v8_0.c,
 * dce_v8_0.c, dce_v11_0.c y los registros de asic_reg (oss 2.0/3.0, gmc 7.1/8.1,
 * bif 4.1/5.0, dce 8.0/11.0) de Linux 6.6; sdma_v3_0.c de Linux 4.13. El código
 * es propio (docs/terceros.md). */
#include "acel2d.h"
#include "bootinfo.h"
#include "console.h"
#include "cpu.h"
#include "gcn_gart.h"
#include "gcn_gfx.h"
#include "gcn_sdma.h"
#include "gcn_smu8.h"
#include "info_hardware.h"
#include "kconf.h"
#include "memoria.h"
#include "msr.h"
#include "paginacao.h"
#include "prazo.h"
#include "processo.h"
#include "r600_dma.h"
#include "radios.h"
#include "relogio.h"
#include "sensores_conv.h"
#include "sgfs.h"
#include "texto.h"
#include "wc.h"

#define MMIO_TAM               GCN_GFX_MMIO_TAM   /* D629: el BAR 5 entero (256 KB); con 128 KB el GFX escribía fuera */
#define BAR_MMIO               0x24        /* BAR 5 */
/* Pantalla (DCE 8/10/11, los de DCE 6): se suma gcn_sdma_crtc_desloc(dce, n). */
#define GRPH_ENABLE            0x6800
#define GRPH_CONTROL           0x6804
#define GRPH_SWAP_CONTROL      0x680C
#define GRPH_SUPERFICIE        0x6810
#define GRPH_PITCH             0x6818
#define GRPH_SUPERFICIE_HI     0x681C
#define GRPH_OFF_X             0x6824
#define GRPH_OFF_Y             0x6828
#define GRPH_X_END             0x6834
#define GRPH_Y_END             0x6838
#define CUR_CONTROL            0x6998
#define CUR_SUPERFICIE         0x699C
#define CUR_SUPERFICIE_HI      0x69A4
#define CRTC_CONTROL           0x6E70
/* SRBM, MC, HDP y BIF (oss_2_0/3_0, gmc_7_1/8_1, bif_4_1/5_0; en bytes). */
#define SRBM_GFX_CNTL          0x0E44      /* VMID en 7:4 (cik_srbm_select / vi_srbm_select) */
#define SRBM_STATUS2           0x0E4C
#define   SRBM2_SDMA_OCUPADO   0x20u
#define SRBM_STATUS            0x0E50
#define SRBM_SOFT_RESET        0x0E60      /* SOLO se lee */
#define GCN_RLC_CNTL_B         0x3B000     /* D629: RLC_CNTL (0xEC00 en palabras), solo se lee: RLC_ENABLE_F32 en el bit 0 */
#define   SOFT_RESET_SDMA      (1u << 20)
#define VM_CONTEXT0_CNTL       0x1410
#define MC_VM_FB_LOCATION      0x2024
#define MC_VM_SYS_APER_BAIXO   0x2034      /* solo para el log */
#define MC_VM_SYS_APER_ALTO    0x2038
#define MC_VM_SYS_APER_PADRAO  0x203C
#define MC_VM_MX_L1_TLB_CNTL   0x2064      /* solo para el log (plan B de la D608) */
#define MC_VM_FB_OFFSET        0x2068      /* APU: dónde empieza la memoria robada (>> 22), solo para el log */
#define HDP_NONSURFACE_BASE    0x2C04
#define HDP_DEBUG0             0x2F30
#define CONFIG_MEMSIZE         0x5428
#define HDP_MEM_COHERENCY_FLUSH 0x5480
/* SDMA 0 (el 1 está en +0x800 y no se toca). */
#define SDMA_UCODE_ADDR        0xD000
#define SDMA_UCODE_DATA        0xD004
#define SDMA_POWER_CNTL        0xD008      /* solo se lee */
#define SDMA_CLK_CTRL          0xD00C      /* solo se lee */
#define SDMA_CNTL              0xD010
#define   SDMA_CNTL_TRAP       0x00000001u
#define   SDMA_CNTL_SEM_INC_CIK 0x00000002u   /* en VI ese bit es ATC_L1_ENABLE: no se toca */
#define   SDMA_CNTL_SEM_WAIT   0x00000004u
#define   SDMA_CNTL_TROCAS     0x00000018u   /* DATA_SWAP y FENCE_SWAP (solo big endian) */
#define   SDMA_CNTL_CTXSW      0x00040000u   /* AUTO_CTXSW_ENABLE */
#define   SDMA_CNTL_INT_ALTAS  0x70000000u   /* CTXEMPTY, FROZEN e IB_PREEMPT (este solo en VI) */
#define SDMA_CHICKEN_BITS      0xD014
#define SDMA_TILING_CONFIG     0xD018      /* solo se lee (copias lineales) */
#define SDMA_SEM_INCOMPLETE    0xD020      /* solo CIK */
#define SDMA_SEM_WAIT_FAIL     0xD024
#define SDMA_STATUS_REG        0xD034
#define SDMA_STATUS1_REG       0xD038
#define SDMA_F32_CNTL          0xD048
#define   SDMA_F32_HALT        0x1u
#define SDMA_VERSION           0xD074      /* solo VI, solo para el log */
#define SDMA_RB_CNTL           0xD200
#define   RB_ENABLE            0x00000001u
#define   RB_TAM_MASCARA       0x0000003Eu
#define   RB_TAM(l2)           ((uint32_t)(l2) << 1)
#define   RB_TROCAS            0x00002200u   /* RB_SWAP_ENABLE y RPTR_WRITEBACK_SWAP_ENABLE */
#define   RB_RPTR_WB           0x00001000u   /* RPTR_WRITEBACK_ENABLE */
#define   RB_VMID_MASCARA      0x0F000000u
#define SDMA_RB_BASE           0xD204
#define SDMA_RB_BASE_HI        0xD208
#define SDMA_RB_RPTR           0xD20C
#define SDMA_RB_WPTR           0xD210
#define SDMA_RB_WPTR_POLL_CNTL 0xD214      /* solo VI: ENABLE (bit 0) a 0 */
#define SDMA_RB_RPTR_ADDR_HI   0xD220
#define SDMA_RB_RPTR_ADDR_LO   0xD224
#define SDMA_IB_CNTL           0xD228
#define   IB_ENABLE            0x1u
#define SDMA_IB_RPTR           0xD22C
#define SDMA_IB_OFFSET         0xD230
#define SDMA_CONTEXT_STATUS    0xD244
#define SDMA_DOORBELL          0xD248      /* solo VI: ENABLE (bit 28) a 0 */
#define   DOORBELL_ENABLE      0x10000000u
#define SDMA_VIRTUAL_ADDR      0xD29C      /* por VMID (SRBM_GFX_CNTL) */
#define SDMA_APE1_CNTL         0xD2A0

#define RING_BYTES             (64 * 1024)
#define RING_DW                (RING_BYTES / 4)
#define RING_L2                14          /* log2 de las palabras del anillo */
#define CTRL_BYTES             4096
#define CTRL_VALLA             0           /* palabras de la página de control */
#define CTRL_TESTE             1
#define CTRL_RPTR              2           /* el motor escribe aquí su puntero de lectura (bytes) */
#define CTRL_ENCHER            16          /* 16 palabras para probar CONSTANT_FILL */
#define CTRL_COPIA_ORG         32          /* 8 palabras de origen y 8 + 2 de destino para probar COPY */
#define CTRL_COPIA_DST         48
#define CTRL_JAN_ORG           64          /* prueba 5 (subventana): una rejilla de 8x4 de origen */
#define CTRL_JAN_DST           128         /* y la de destino; hasta CTRL_JAN_FIM todo a 0 salvo lo copiado */
#define CTRL_JAN_FIM           512
#define JAN_PITCH              8
#define MIN_FILAS_PASO         8
#define LIMITE_BAR0            (64u << 20)
#define FW_MAX_ARQ             (64u * 1024u)

static volatile uint8_t *mmio;
static uint32_t mmio_fis;
static volatile uint32_t *area;          /* página de control y fila del color, sin caché (UC) */
static uint32_t area_fis, area_tam;
/* El anillo, aparte: en WC si la PAT lo da (la CPU solo escribe en él), en UC si no o si con WC no pasa las pruebas. */
static volatile uint32_t *anel_wc_map, *anel_uc_map;
static uint32_t anel_wc_fis, anel_uc_fis;
static bool anel_wc;
static volatile uint32_t *ring, *ctrl, *linha_cor;
static uint32_t mc_ring, mc_ctrl, mc_linha_cor;   /* los 32 bits bajos; los altos son «alto» */
static uint8_t alto;
static r600_geo_t geo;
static const gcn_modelo_t *modelo;
static const gcn_sdma_familia_t *fam;
static gcn_fw_t fw;
static int larg, alt_util, crtc_tela;
static bool programado, pendente, usar_encher, usar_janela, rptr_registro, bus_apagado;
static uint32_t wptr, seq;
/* Revisión de velocidad (2026-12-03): palabras libres del anillo que ya se saben (cota por abajo: el motor solo
 * avanza). El puntero de lectura se relee solo cuando no bastan, no en cada paquete: cada lectura cuesta un vaciado
 * del HDP y una lectura sin caché por el BAR 0, del orden de 1-2 us en el 745 G3. */
static uint32_t livre_anel;
/* Cuentas para el registro (dónde se va el tiempo): envío (la CPU escribiendo paquetes), espera de la valla, bytes
 * por tipo de orden, paquetes y lecturas del puntero. Desde g_iniciar; salen en «--detalle» y al apagar. */
static uint64_t est_t_envio, est_t_espera, est_b_copia, est_b_encher;
static uint32_t est_copias, est_enchimentos, est_pacotes, est_leituras, est_esperas;
static uint32_t cor_atual, cor_largura;
/* Lo que había antes (se deja igual al apagar). */
static uint32_t o_rb_cntl, o_rb_base, o_rb_base_hi, o_rptr_hi, o_rptr_lo, o_ib_cntl, o_cntl, o_f32, o_chicken;
static uint32_t o_doorbell, o_poll, o_sem1, o_sem2, o_vaddr, o_ape1, o_srbm;

static inline uint32_t rd(uint32_t r)             { return *(volatile uint32_t *)(mmio + r); }
static inline void     wr(uint32_t r, uint32_t v) { *(volatile uint32_t *)(mmio + r) = v; }
static inline uint64_t mc64(uint32_t lo)          { return ((uint64_t)alto << 32) | lo; }
static inline bool     e_vi(void)                 { return fam && fam->gen == GCN_GEN_VI; }

static inline uint64_t tsc(void)
{
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return ((uint64_t)hi << 32) | lo;
}

static uint32_t us_desde(uint64_t t0)
{
    uint32_t khz = hw_tsc_khz();
    return khz ? (uint32_t)sconv_div64((tsc() - t0) * 1000u, khz) : 0;
}

/* Lo que la CPU escribió por el BAR 0 tiene que llegar a la memoria antes de que el SDMA lo lea (vi_flush_hdp). */
static void hdp_vaciar(void)
{
    /* Con el anillo en WC, primero que salgan los búferes de combinación de la CPU (SFENCE; el LOCK también los
     * vacía en AMD e Intel, y la escritura sin caché de después también). Solo corre con una GCN: siempre hay SSE. */
    if (anel_wc) __asm__ volatile("sfence" ::: "memory");
    __asm__ volatile("lock; orl $0, (%%esp)" ::: "memory");
    wr(HDP_MEM_COHERENCY_FLUSH, 1);
    (void)rd(HDP_MEM_COHERENCY_FLUSH);
}

/* Lo que escribió el SDMA, visto por la CPU por el BAR 0: sin datos viejos en la caché del HDP (vi_invalidate_hdp). */
static void hdp_invalidar(void)
{
    wr(HDP_DEBUG0, 1);
    (void)rd(HDP_DEBUG0);
}

static uint32_t ler_ctrl(int i)
{
    hdp_invalidar();
    return ctrl[i];
}

/* El puntero de lectura: el que escribe el motor en la página de control (como amdgpu); si esa escritura no llega
 * (se ve en la prueba del anillo), el del registro, como radeon sin «writeback». */
static uint32_t rptr_lido(void)
{
    uint32_t b = rptr_registro ? rd(SDMA_RB_RPTR) : ler_ctrl(CTRL_RPTR);
    return (b >> 2) & (RING_DW - 1);
}
static uint32_t livre(void) { return (rptr_lido() - wptr - 1) & (RING_DW - 1); }

static void emitir(uint32_t v)
{
    ring[wptr] = v;
    wptr = (wptr + 1) & (RING_DW - 1);
    if (livre_anel) livre_anel--;
}

/* Rellena con NOP hasta 16 palabras (align_mask 0xf) y avisa al motor por el registro (sin doorbell). */
static void submeter(void)
{
    while (wptr & (SDMA_ALINHA_DW - 1)) emitir(SDMA_NOP);
    hdp_vaciar();
    wr(SDMA_RB_WPTR, wptr << 2);
}

static void diagnostico(const char *que)
{
    klog("[ACEL2D] gcnsdma: %s: RPTR %x (en memoria %x) WPTR %x (escrito %x) F32_CNTL %x STATUS %x STATUS1 %x "
         "CONTEXT_STATUS %x RB_CNTL %x SRBM_STATUS %x STATUS2 %x valla %x (esperada %x)\n",
         que, rd(SDMA_RB_RPTR), ctrl ? ler_ctrl(CTRL_RPTR) : 0, rd(SDMA_RB_WPTR), wptr << 2, rd(SDMA_F32_CNTL),
         rd(SDMA_STATUS_REG), rd(SDMA_STATUS1_REG), rd(SDMA_CONTEXT_STATUS), rd(SDMA_RB_CNTL), rd(SRBM_STATUS),
         rd(SRBM_STATUS2), ctrl ? ler_ctrl(CTRL_VALLA) : 0, seq);
}

static void gov_trabalho(void);   /* D629: el gobernador de la SCLK del 2D (más abajo) */

static bool reservar(uint32_t n)
{
    uint32_t pede = n + SDMA_ALINHA_DW;
    if (livre_anel >= pede) return true;
    est_leituras++;
    if ((livre_anel = livre()) >= pede) return true;
    submeter();
    acel_prazo_t p;
    acel_prazo(&p, 250);
    for (;;) {
        est_leituras++;
        if ((livre_anel = livre()) >= pede) return true;
        if (acel_prazo_esgotado(&p)) { diagnostico("el anillo no avanza"); return false; }
    }
}

static bool pacote(const uint32_t *p, int n)
{
    if (n <= 0 || !reservar((uint32_t)n)) return false;
    for (int i = 0; i < n; i++) emitir(p[i]);
    pendente = true;
    est_pacotes++;
    gov_trabalho();   /* D629: con smu_gcn=libre, el suelo de la SCLK sube con trabajo del SDMA */
    return true;
}

static bool esperar_valla(uint32_t ms)
{
    uint32_t p[SDMA_PKT_VALLA_DW];
    seq++;
    if (!pacote(p, sdma_pkt_valla(p, mc64(mc_ctrl + CTRL_VALLA * 4), seq))) return false;
    submeter();
    acel_prazo_t pz;
    acel_prazo(&pz, ms);
    while (ler_ctrl(CTRL_VALLA) != seq)
        if (acel_prazo_esgotado(&pz)) { diagnostico("tiempo agotado esperando la valla"); return false; }
    pendente = false;
    return true;
}

static bool g_esperar(void)
{
    if (!programado) return false;
    if (!pendente) return true;
    uint64_t t0 = tsc();
    bool ok = esperar_valla(250);
    est_t_espera += tsc() - t0;
    est_esperas++;
    return ok;
}

static uint32_t us_de(uint64_t ticks)
{
    uint32_t khz = hw_tsc_khz();
    return khz ? (uint32_t)sconv_div64(ticks * 1000u, khz) : 0;
}

static uint32_t ns_desde(uint64_t t0)
{
    uint32_t khz = hw_tsc_khz();
    return khz ? (uint32_t)sconv_div64((tsc() - t0) * 1000000u, khz) : 0;
}

/* MB/s (10^6 bytes por segundo) de «bytes» en «ns». */
static uint32_t mbs(uint64_t bytes, uint32_t ns)
{
    return ns ? (uint32_t)sconv_div64(bytes * 1000u, ns) : 0;
}

/* Las cuentas al registro. */
static void contas(const char *fase)
{
    uint32_t us_c = us_de(est_t_envio), us_e = us_de(est_t_espera);
    klog("[ACEL2D] gcnsdma: cuentas (%s): %u copias (%u KB), %u rellenos (%u KB), %u paquetes, envio %u us, espera de "
         "la valla %u us en %u esperas, %u lecturas del puntero de lectura; copias por %s, anillo %s\n", fase, est_copias,
         (uint32_t)(est_b_copia >> 10), est_enchimentos, (uint32_t)(est_b_encher >> 10), est_pacotes, us_c, us_e, est_esperas,
         est_leituras, usar_janela ? "subventana" : "filas", anel_wc ? "WC" : "UC");
}

static bool saida_copia(void *ctx, uint32_t dst, uint32_t src, uint32_t ndw)
{
    (void)ctx;
    uint32_t bytes = ndw * 4u;
    while (bytes) {   /* r600_copiar_ret no pasa de R600_DMA_MAX_DW; por si acaso, en trozos del SDMA */
        uint32_t k = bytes > SDMA_MAX_BYTES ? SDMA_MAX_BYTES : bytes;
        uint32_t p[SDMA_PKT_COPIAR_DW];
        if (!pacote(p, sdma_pkt_copiar(p, mc64(dst), mc64(src), k))) return false;
        dst += k; src += k; bytes -= k;
    }
    return true;
}

static bool saida_barreira(void *ctx) { (void)ctx; return g_esperar(); }

static bool saida_encher(void *ctx, uint32_t dst, uint32_t bytes, uint32_t cor)
{
    (void)ctx;
    uint32_t p[SDMA_PKT_ENCHER_DW];
    return pacote(p, sdma_pkt_encher(p, mc64(dst), cor, bytes));
}

static bool saida_janela(void *ctx, uint32_t dst, int dx, int dy, uint32_t src, int ox, int oy, int l, int a)
{
    (void)ctx;
    uint32_t p[SDMA_PKT_JANELA_DW], pp = geo.pitch / 4u;
    return pacote(p, sdma_pkt_copiar_janela(p, !e_vi(), mc64(dst), dx, dy, pp, mc64(src), ox, oy, pp, l, a));
}

static const r600_saida_t saida = { NULL, saida_copia, saida_barreira };
static const gcn_saida_janela_t saida_j = { NULL, saida_janela, saida_barreira };
static const gcn_saida_encher_t saida_e = { NULL, saida_encher };

static bool dentro(int x, int y, int l, int a)
{
    return x >= 0 && y >= 0 && l > 0 && a > 0 && x + l <= larg && y + a <= alt_util;
}

static void r3_detalle(const char *fase);   /* D618: GART y SMU (más abajo) */

/* «acel2d probar --detalle»: los registros clave al log. */
static void g_detalle(const char *fase)
{
    if (!mmio || !fam) return;
    klog("[ACEL2D] gcnsdma detalle (%s): %s %s (%04x), microcodigo %s v%u (funciones %u, CRC-32 %x) "
         "MC_VM_FB_LOCATION %x FB_OFFSET %x HDP_NONSURFACE_BASE %x VM_CONTEXT0_CNTL %x L1_TLB_CNTL %x CONFIG_MEMSIZE %x\n",
         fase, fam->nome, fam->apu ? "(APU)" : "(dedicada)", modelo ? modelo->id : 0, fam->fw, fw.versao, fw.versao_funcoes,
         fw.crc32, rd(MC_VM_FB_LOCATION), rd(MC_VM_FB_OFFSET), rd(HDP_NONSURFACE_BASE), rd(VM_CONTEXT0_CNTL),
         rd(MC_VM_MX_L1_TLB_CNTL), rd(CONFIG_MEMSIZE));
    klog("[ACEL2D] gcnsdma detalle (%s): RB_CNTL %x BASE %x:%x (anillo en MC %x:%x) RPTR %x (en memoria %x, por %s) "
         "WPTR %x (escrito %x) IB_CNTL %x CNTL %x F32_CNTL %x STATUS %x STATUS1 %x SRBM_STATUS %x STATUS2 %x\n",
         fase, rd(SDMA_RB_CNTL), rd(SDMA_RB_BASE_HI), rd(SDMA_RB_BASE), alto, mc_ring, rd(SDMA_RB_RPTR),
         ctrl ? ler_ctrl(CTRL_RPTR) : 0, rptr_registro ? "registro" : "memoria", rd(SDMA_RB_WPTR), wptr << 2,
         rd(SDMA_IB_CNTL), rd(SDMA_CNTL), rd(SDMA_F32_CNTL), rd(SDMA_STATUS_REG), rd(SDMA_STATUS1_REG), rd(SRBM_STATUS),
         rd(SRBM_STATUS2));
    if (crtc_tela >= 0) {
        uint32_t o = gcn_sdma_crtc_desloc(fam->dce, crtc_tela);
        klog("[ACEL2D] gcnsdma detalle (%s): controlador %d (DCE %u): CRTC_CONTROL %x GRPH_ENABLE %x GRPH_CONTROL %x "
             "superficie %x (alta %x) pitch %u fin %ux%u cursor %x\n", fase, crtc_tela + 1, fam->dce, rd(CRTC_CONTROL + o),
             rd(GRPH_ENABLE + o), rd(GRPH_CONTROL + o), rd(GRPH_SUPERFICIE + o), rd(GRPH_SUPERFICIE_HI + o),
             rd(GRPH_PITCH + o), rd(GRPH_X_END + o), rd(GRPH_Y_END + o), rd(CUR_CONTROL + o));
    }
    klog("[ACEL2D] gcnsdma detalle (%s): valla %x (esperada %x), pendiente %d, pantalla en MC %x:%x, pitch %u, zona de "
         "paso %d filas, rellenos por %s, bus maestro %s\n", fase, ctrl ? ler_ctrl(CTRL_VALLA) : 0, seq, pendente, alto,
         geo.mc_tela, geo.pitch, geo.filas_rascunho, usar_encher ? "CONSTANT_FILL" : "copia de una fila pintada",
         bus_apagado ? "apagado" : "como estaba (APU)");
    contas(fase);
    r3_detalle(fase);
}

static bool g_copiar(int ox, int oy, int dx, int dy, int l, int a)
{
    if (!programado || !dentro(ox, oy, l, a) || !dentro(dx, dy, l, a)) return false;
    uint64_t t0 = tsc();
    bool ok = usar_janela ? gcn_copiar_ret_janela(&geo, &saida_j, ox, oy, dx, dy, l, a)
                          : r600_copiar_ret(&geo, &saida, ox, oy, dx, dy, l, a);
    if (ok) submeter();
    est_t_envio += tsc() - t0;
    est_copias++;
    est_b_copia += (uint64_t)l * (uint32_t)a * 4u;
    return ok;
}

static bool g_preencher(int x, int y, int l, int a, uint32_t cor)
{
    if (!programado || !dentro(x, y, l, a)) return false;
    uint64_t t0 = tsc();
    est_enchimentos++;
    est_b_encher += (uint64_t)l * (uint32_t)a * 4u;
    if (usar_encher) {
        bool ok = gcn_preencher_ret(&geo, &saida_e, x, y, l, a, cor);
        if (ok) submeter();
        est_t_envio += tsc() - t0;
        return ok;
    }
    if (cor != cor_atual || (uint32_t)l > cor_largura) {
        if (!g_esperar()) return false;
        uint32_t ini = cor == cor_atual ? cor_largura : 0;
        for (uint32_t i = ini; i < (uint32_t)l; i++) linha_cor[i] = cor;
        cor_atual = cor;
        cor_largura = (uint32_t)l;
    }
    bool ok = r600_preencher_ret(&geo, &saida, mc_linha_cor, x, y, l, a);
    if (ok) submeter();
    est_t_envio += tsc() - t0;
    return ok;
}

/* El VMID 0 de los registros por VMID del SDMA (SDMA0_GFX_VIRTUAL_ADDR/APE1_CNTL), con SRBM_GFX_CNTL. */
static void vmid0_escrever(uint32_t vaddr, uint32_t ape1)
{
    wr(SRBM_GFX_CNTL, o_srbm & ~0x7FFu);   /* PIPE 0, ME 0, VMID 0, QUEUE 0 */
    wr(SDMA_VIRTUAL_ADDR, vaddr);
    wr(SDMA_APE1_CNTL, ape1);
    wr(SRBM_GFX_CNTL, o_srbm);
}

static void gv_soltar(void);
static void smu_restaurar(void);

/* Parar el motor como sdma_v3_0_enable(false) / cik_sdma_enable(false): anillo e IB apagados y el F32 en HALT. */
static void parar_motor(void)
{
    wr(SDMA_RB_CNTL, rd(SDMA_RB_CNTL) & ~RB_ENABLE);
    wr(SDMA_IB_CNTL, rd(SDMA_IB_CNTL) & ~IB_ENABLE);
    wr(SDMA_F32_CNTL, rd(SDMA_F32_CNTL) | SDMA_F32_HALT);
}

static void g_desligar(void)
{
    if (!programado || !mmio) return;
    contas("al apagar");
    gcn_gfx_parar("al apagar el 2D");   /* D618 r3c: el CP parado antes que la GART y el SDMA */
    gv_soltar();   /* D618: la GART fuera y el MC como estaba, con el motor aún en marcha para esperar lo pendiente */
    programado = false;
    parar_motor();
    acel_prazo_t p;
    acel_prazo(&p, 50);
    while (rd(SRBM_STATUS2) & SRBM2_SDMA_OCUPADO)
        if (acel_prazo_esgotado(&p)) { diagnostico("el SDMA sigue ocupado al apagarlo"); break; }
    wr(SDMA_RB_RPTR_ADDR_HI, o_rptr_hi);
    wr(SDMA_RB_RPTR_ADDR_LO, o_rptr_lo);
    wr(SDMA_RB_BASE, o_rb_base);
    wr(SDMA_RB_BASE_HI, o_rb_base_hi);
    wr(SDMA_RB_RPTR, 0);
    wr(SDMA_RB_WPTR, 0);
    wr(SDMA_IB_CNTL, o_ib_cntl & ~IB_ENABLE);
    wr(SDMA_SEM_WAIT_FAIL, o_sem2);
    if (e_vi()) {
        wr(SDMA_DOORBELL, o_doorbell);
        wr(SDMA_RB_WPTR_POLL_CNTL, o_poll);
    } else wr(SDMA_SEM_INCOMPLETE, o_sem1);
    wr(SDMA_CHICKEN_BITS, o_chicken);
    vmid0_escrever(o_vaddr, o_ape1);
    wr(SDMA_CNTL, o_cntl);
    wr(SDMA_RB_CNTL, o_rb_cntl & ~RB_ENABLE);
    wr(SDMA_F32_CNTL, o_f32);   /* parado si lo estaba (lo normal al arrancar) */
    klog("[ACEL2D] gcnsdma: SDMA 0 parado y sus registros como estaban (F32_CNTL %x)\n", rd(SDMA_F32_CNTL));
    smu_restaurar();   /* D618: la SCLK al nivel del arranque si se subió */
}

/* Un BAR de memoria (de 32 o de 64 bits) por debajo de 4 GB: su base; 0 si no. */
static uint32_t bar_mem(const pci_disp_t *d, uint8_t reg, uint32_t *bruto)
{
    uint32_t v = pci_le32(d, reg);
    *bruto = v;
    if (v & 1) return 0;
    if (((v >> 1) & 3) == 2 && pci_le32(d, (uint8_t)(reg + 4)) != 0) return 0;
    return v & ~0xFu;
}

/* El microcódigo, directamente del ramdisk (SGFS en memoria; el VFS aún no existe al arrancar el 2D). */
static const uint8_t *firmware_ramdisk(const char *rel, uint32_t *n, char *m, int nm)
{
    char cam[64];
    snformatar(cam, sizeof cam, "/lib/firmware/%s", rel);
#ifdef SAGUI_SEM_FIRMWARE
    (void)n;
    snformatar(m, (size_t)nm, "esta compilacion no lleva firmware (SEM_FIRMWARE=1): falta %s", cam);
    return NULL;
#else
    if (!sgfs_quantidade() && !sgfs_iniciar((const void *)info_boot.ramdisk_inicio, info_boot.ramdisk_bytes)) {
        snformatar(m, (size_t)nm, "el ramdisk no es SGFS valido: no hay %s", cam);
        return NULL;
    }
    const sgfs_entrada_t *e = sgfs_procurar(cam);
    if (!e || e->tipo == SGFS_PASTA || !e->tamanho || e->tamanho > FW_MAX_ARQ) {
        snformatar(m, (size_t)nm, "falta el microcodigo %s en el ramdisk", cam);
        return NULL;
    }
    *n = e->tamanho;
    return sgfs_dados(e);
#endif
}

/* Una prueba del motor con su tiempo: escribe los paquetes, una valla y espera. */
static bool prova_pacote(const char *nome, const uint32_t *p, int n, uint32_t *us)
{
    uint64_t t0 = tsc();
    bool ok = pacote(p, n) && esperar_valla(250);
    *us = us_desde(t0);
    if (!ok) klog("[ACEL2D] gcnsdma: prueba %s: FALLO (sin valla en 250 ms)\n", nome);
    return ok;
}

/* La página de control a cero y el anillo lleno de NOP, para empezar (o repetir) las pruebas. */
static void limpar_area(void)
{
    cor_atual = 0; cor_largura = 0;
    seq = 0x5D3A0000u;
    wptr = 0;
    pendente = false;
    rptr_registro = false;
    usar_encher = false;
    usar_janela = false;
    livre_anel = 0;   /* la primera reserva lee el puntero */
    for (int i = 0; i < 64; i++) ctrl[i] = 0;
    ctrl[CTRL_VALLA] = seq;
    for (int i = 0; i < RING_DW; i++) ring[i] = SDMA_NOP;
    hdp_vaciar();
}

/* 12. El anillo (sdma_v3_0_gfx_resume / cik_sdma_gfx_resume), sin doorbell, sin sondeo del puntero de escritura,
 * sin interrupciones y con el puntero de lectura escrito por el motor en la página de control. El motor está parado
 * (HALT) al entrar; al salir corre el microcódigo cargado. */
static void ligar_anel(uint32_t ib)
{
    vmid0_escrever(0, 0);
    wr(SDMA_SEM_WAIT_FAIL, 0);
    if (!e_vi()) wr(SDMA_SEM_INCOMPLETE, 0);
    uint32_t cntl_rb = e_vi() ? (o_rb_cntl & ~(RB_ENABLE | RB_TAM_MASCARA | RB_TROCAS | RB_RPTR_WB | RB_VMID_MASCARA)) : 0;
    cntl_rb |= RB_TAM(RING_L2);
    wr(SDMA_RB_CNTL, cntl_rb);
    wr(SDMA_RB_RPTR, 0);
    wr(SDMA_RB_WPTR, 0);
    wr(SDMA_IB_RPTR, 0);
    wr(SDMA_IB_OFFSET, 0);
    wr(SDMA_RB_RPTR_ADDR_HI, alto);
    wr(SDMA_RB_RPTR_ADDR_LO, (mc_ctrl + CTRL_RPTR * 4) & 0xFFFFFFFCu);
    cntl_rb |= RB_RPTR_WB;
    wr(SDMA_RB_BASE, (uint32_t)(mc64(mc_ring) >> 8));
    wr(SDMA_RB_BASE_HI, (uint32_t)(mc64(mc_ring) >> 40));
    if (e_vi()) {
        wr(SDMA_DOORBELL, o_doorbell & ~DOORBELL_ENABLE);
        wr(SDMA_RB_WPTR_POLL_CNTL, o_poll & ~1u);
    }
    uint32_t sem_int = SDMA_CNTL_TRAP | SDMA_CNTL_SEM_WAIT | SDMA_CNTL_TROCAS | SDMA_CNTL_CTXSW | SDMA_CNTL_INT_ALTAS |
                       (e_vi() ? 0 : SDMA_CNTL_SEM_INC_CIK);
    wr(SDMA_CNTL, o_cntl & ~sem_int);
    hdp_vaciar();
    wr(SDMA_RB_CNTL, cntl_rb | RB_ENABLE);
    wr(SDMA_IB_CNTL, ib | IB_ENABLE);
    wr(SDMA_F32_CNTL, rd(SDMA_F32_CNTL) & ~SDMA_F32_HALT);   /* el F32 arranca con el microcódigo nuevo */
    klog("[ACEL2D] gcnsdma: anillo de %u KB encendido: RB_CNTL %x, IB_CNTL %x, CNTL %x, F32_CNTL %x, CHICKEN_BITS %x\n",
         RING_BYTES >> 10, rd(SDMA_RB_CNTL), rd(SDMA_IB_CNTL), rd(SDMA_CNTL), rd(SDMA_F32_CNTL), rd(SDMA_CHICKEN_BITS));
}

/* 13. Las pruebas del motor, una por una, con su tiempo (el resultado completo lo da la autoprueba común).
 * 0 = bien; 1 = falla la primera (el motor no escribe nada: microcódigo, MC o bus); 2 = falla otra. */
static int provar_motor(char *m, int nm)
{
    uint32_t p[SDMA_PKT_COPIAR_DW], us;
    uint64_t t0;
    /* a) escribir una palabra (sdma_v3_0_ring_test_ring), sin valla: se espera a la palabra. */
    if (!pacote(p, sdma_pkt_escrever(p, mc64(mc_ctrl + CTRL_TESTE * 4), 0xDEADBEEFu))) {
        snformatar(m, (size_t)nm, "el anillo del SDMA no avanza");
        return 1;
    }
    submeter();
    t0 = tsc();
    acel_prazo_t pz;
    acel_prazo(&pz, 250);
    while (ler_ctrl(CTRL_TESTE) != 0xDEADBEEFu)
        if (acel_prazo_esgotado(&pz)) {
            diagnostico("prueba del anillo");
            uint32_t rp = rd(SDMA_RB_RPTR);
            snformatar(m, (size_t)nm, rp ? "el SDMA lee el anillo (RPTR %x) pero su escritura no se ve; L1_TLB %x"
                                         : "el SDMA no lee el anillo (RPTR %x; microcodigo no aceptado o MC); L1_TLB %x",
                       rp, rd(MC_VM_MX_L1_TLB_CNTL));
            return 1;
        }
    us = us_desde(t0);
    uint32_t wb = ler_ctrl(CTRL_RPTR), rreg = rd(SDMA_RB_RPTR);
    if (!wb && rreg) rptr_registro = true;
    klog("[ACEL2D] gcnsdma: prueba 1, escribir: bien en %u us; puntero de lectura en memoria %x, en el registro %x (%s)\n",
         us, wb, rreg, rptr_registro ? "se usa el registro" : "se usa el de memoria, como amdgpu");
    pendente = true;
    /* b) la valla */
    if (!esperar_valla(250)) { snformatar(m, (size_t)nm, "el SDMA no escribe la valla"); return 2; }
    klog("[ACEL2D] gcnsdma: prueba 2, valla: bien\n");
    /* c) CONSTANT_FILL de 14 palabras con una de margen a cada lado; si no da eso, los rellenos copian una fila pintada */
    if (!prova_pacote("CONSTANT_FILL", p, sdma_pkt_encher(p, mc64(mc_ctrl + (CTRL_ENCHER + 1) * 4), 0x5EED1234u, 14 * 4), &us)) {
        snformatar(m, (size_t)nm, "el SDMA no termina la prueba de CONSTANT_FILL");
        return 2;
    }
    bool bem = ler_ctrl(CTRL_ENCHER) == 0 && ctrl[CTRL_ENCHER + 15] == 0;
    for (int i = 1; i <= 14; i++)
        if (ctrl[CTRL_ENCHER + i] != 0x5EED1234u) bem = false;
    usar_encher = bem;
    klog("[ACEL2D] gcnsdma: prueba 3, CONSTANT_FILL de 32 bits: %s en %u us (%x %x .. %x %x)\n",
         bem ? "bien, los rellenos van por ella" : "NO da lo esperado, los rellenos copian una fila pintada", us,
         ctrl[CTRL_ENCHER], ctrl[CTRL_ENCHER + 1], ctrl[CTRL_ENCHER + 14], ctrl[CTRL_ENCHER + 15]);
    /* d) COPY lineal de 8 palabras, con una de margen detrás */
    for (int i = 0; i < 8; i++) ctrl[CTRL_COPIA_ORG + i] = 0xC0DE0000u + (uint32_t)i * 0x1111u;
    for (int i = 0; i < 10; i++) ctrl[CTRL_COPIA_DST + i] = 0;
    hdp_vaciar();
    if (!prova_pacote("COPY", p, sdma_pkt_copiar(p, mc64(mc_ctrl + CTRL_COPIA_DST * 4), mc64(mc_ctrl + CTRL_COPIA_ORG * 4), 32), &us)) {
        snformatar(m, (size_t)nm, "el SDMA no termina la prueba de COPY");
        return 2;
    }
    hdp_invalidar();
    bool copia = ctrl[CTRL_COPIA_DST + 8] == 0;
    for (int i = 0; i < 8; i++)
        if (ctrl[CTRL_COPIA_DST + i] != 0xC0DE0000u + (uint32_t)i * 0x1111u) copia = false;
    klog("[ACEL2D] gcnsdma: prueba 4, COPY lineal: %s en %u us (%x .. %x, margen %x)\n", copia ? "bien" : "FALLO", us,
         ctrl[CTRL_COPIA_DST], ctrl[CTRL_COPIA_DST + 7], ctrl[CTRL_COPIA_DST + 8]);
    if (!copia) { snformatar(m, (size_t)nm, "la copia lineal del SDMA no da lo esperado"); return 2; }
    /* e) COPY_LINEAR_SUB_WINDOW (revisión de velocidad): de una rejilla de 8x4 a otra, el rectángulo 3x2 de (1,1) a
     * (2,1). Todo lo demás, hasta la palabra CTRL_JAN_FIM, tiene que seguir a 0: un pitch o un tamaño mal entendidos
     * (otro desplazamiento, sin restar 1) escriben dentro de la página de control y se ven. Si no da, las copias
     * siguen fila a fila (no es motivo para soltar la GPU). */
    for (int i = CTRL_JAN_ORG; i < CTRL_JAN_FIM; i++) ctrl[i] = 0;
    for (int i = 0; i < 4 * JAN_PITCH; i++) ctrl[CTRL_JAN_ORG + i] = 0xA5000000u + (uint32_t)i;
    hdp_vaciar();
    uint32_t pj[SDMA_PKT_JANELA_DW];
    int nj = sdma_pkt_copiar_janela(pj, !e_vi(), mc64(mc_ctrl + CTRL_JAN_DST * 4), 2, 1, JAN_PITCH, mc64(mc_ctrl + CTRL_JAN_ORG * 4),
                                    1, 1, JAN_PITCH, 3, 2);
    if (!prova_pacote("subventana", pj, nj, &us)) {
        snformatar(m, (size_t)nm, "el SDMA no termina la prueba de la subventana");
        return 2;
    }
    hdp_invalidar();
    int erros = 0, primeiro = -1;
    for (int i = CTRL_JAN_ORG; i < CTRL_JAN_FIM; i++) {
        uint32_t esperado = 0;
        if (i < CTRL_JAN_ORG + 4 * JAN_PITCH) esperado = 0xA5000000u + (uint32_t)(i - CTRL_JAN_ORG);
        else if (i >= CTRL_JAN_DST && i < CTRL_JAN_DST + 4 * JAN_PITCH) {
            int k = i - CTRL_JAN_DST, x = k % JAN_PITCH, y = k / JAN_PITCH;
            if (x >= 2 && x < 5 && y >= 1 && y < 3) esperado = 0xA5000000u + (uint32_t)(y * JAN_PITCH + x - 1);
        }
        if (ctrl[i] != esperado) { if (primeiro < 0) primeiro = i; erros++; }
    }
    usar_janela = erros == 0;
    if (usar_janela) klog("[ACEL2D] gcnsdma: prueba 5, COPY_LINEAR_SUB_WINDOW: bien en %u us, las copias van por ella\n", us);
    else klog("[ACEL2D] gcnsdma: prueba 5, COPY_LINEAR_SUB_WINDOW: NO da lo esperado en %u us (%d palabras distintas, la "
              "primera la %d: %x; destino %x %x %x / %x %x %x), las copias van fila a fila\n", us, erros, primeiro,
              ctrl[primeiro], ctrl[CTRL_JAN_DST + 10], ctrl[CTRL_JAN_DST + 11], ctrl[CTRL_JAN_DST + 12],
              ctrl[CTRL_JAN_DST + 18], ctrl[CTRL_JAN_DST + 19], ctrl[CTRL_JAN_DST + 20]);
    return 0;
}

/* ------------------------------------------------------------------------------------------------------------------
 * r3a (D618): la GART. El contexto 0 de la memoria virtual de la GPU con una tabla plana en la memoria robada, como
 * gmc_v8_0_gart_enable, para que el SDMA lea (volcado del búfer de atrás, D387) y escriba (vuelta del cuadro, D391)
 * la RAM del sistema. Solo en las APU VI (Carrizo, Stoney): en las dedicadas el bus maestro va apagado mientras el SDMA
 * es nuestro (D608) y en CIK (gmc_v7) los registros no se han comprobado. Lo pone en marcha la capa común
 * (acel2d_volcado_iniciar, «acel2d volcado encender» mientras la tarjeta no esté en volcado_confirmadas) y lo apaga
 * igual: todo lo que se toca del MC se guarda y vuelve a como estaba (gcn_gart_seq_desligar), también al apagar el 2D.
 * Antes de apuntar nada con escritura, una copia de 64 bytes desde la GART comprueba que la tabla se lee bien. */
#define CTRL_GART             600          /* 16 palabras de la comprobación de la GART (+1 de margen) */
#define GART_PADRAO_PAL       0x6A47A000u  /* lo que lleva la página de relleno al principio (para la comprobación) */
#define GART_BYTES            (GCN_GART_TABELA_BYTES + 4096u)   /* la tabla y la página por defecto de la apertura */
static volatile uint32_t *gart_tab;        /* la tabla (por el BAR 0, sin caché) */
static uint32_t gart_tab_fis, gart_rel;    /* física por el BAR 0 y desplazamiento desde la pantalla */
static uint64_t gart_tab_mc, vram_ini_mc, vram_fim_mc;
static uint32_t gart_falha;                /* página de la RAM: lo no apuntado (solo lectura) y los fallos */
static bool gart_cabe, gart_ligada;
static gcn_gart_regs_t gart_antes, gart_novo;
static struct { uint32_t desl, passo, larg, alt, npag; } gart_r[GCN_GART_REGIOES];
static uint32_t gart_volcados, gart_retornos, gart_invalidacoes, gart_sem_resposta;
static pci_disp_t disp;

static void gart_ler(gcn_gart_regs_t *r)
{
    r->aper_baixo = rd(GCN_MC_APER_BAIXO); r->aper_alto = rd(GCN_MC_APER_ALTO); r->aper_padrao = rd(GCN_MC_APER_PADRAO);
    r->l1_tlb = rd(GCN_MC_L1_TLB_CNTL);
    r->l2_cntl = rd(GCN_VM_L2_CNTL); r->l2_cntl2 = rd(GCN_VM_L2_CNTL2); r->l2_cntl3 = rd(GCN_VM_L2_CNTL3);
    r->l2_cntl4 = rd(GCN_VM_L2_CNTL4);
    r->pt_inicio = rd(GCN_VM_CTX0_PT_INICIO); r->pt_fim = rd(GCN_VM_CTX0_PT_FIM); r->pt_base = rd(GCN_VM_CTX0_PT_BASE);
    r->falha_padrao = rd(GCN_VM_CTX0_FALHA_PAD);
    r->ctx0_cntl2 = rd(GCN_VM_CONTEXT0_CNTL2); r->ctx0_cntl = rd(GCN_VM_CONTEXT0_CNTL);
}

static void gart_log_regs(const char *que, const gcn_gart_regs_t *r)
{
    klog("[ACEL2D] gcnsdma: GART %s: apertura %x-%x (por defecto %x), L1_TLB_CNTL %x, VM_L2_CNTL %x %x %x %x, tabla %x-%x "
         "en %x, fallos a %x, VM_CONTEXT0_CNTL %x (CNTL2 %x)\n", que, r->aper_baixo, r->aper_alto, r->aper_padrao, r->l1_tlb,
         r->l2_cntl, r->l2_cntl2, r->l2_cntl3, r->l2_cntl4, r->pt_inicio, r->pt_fim, r->pt_base, r->falha_padrao, r->ctx0_cntl,
         r->ctx0_cntl2);
}

/* Las entradas, en la tabla de la memoria robada por el BAR 0 (dos palabras cada una). */
static void gart_pte(uint32_t i, uint64_t pte)
{
    gart_tab[2u * i] = (uint32_t)pte;
    gart_tab[2u * i + 1u] = (uint32_t)(pte >> 32);
}
static uint64_t gart_relleno(void) { return gcn_gart_pte(gart_falha, false); }

/* Tras cambiar la tabla (con el motor parado): que llegue a la memoria (HDP) y fuera lo que recuerden las TLB del
 * contexto 0 (gmc_v8_0_flush_gpu_tlb). amdgpu no espera la respuesta; aquí se mira con un plazo corto solo para el log. */
static void gart_invalidar(void)
{
    hdp_vaciar();
    wr(GCN_VM_INVALIDATE_REQ, 1u);
    gart_invalidacoes++;
    acel_prazo_t p;
    acel_prazo(&p, 2);
    while (!(rd(GCN_VM_INVALIDATE_RESP) & 1u))
        if (acel_prazo_esgotado(&p)) { gart_sem_resposta++; break; }
}

static void gart_aplicar(bool ligar)
{
    uint32_t seq[GCN_GART_SEQ_MAX][2];
    int n = ligar ? gcn_gart_seq_ligar(&gart_novo, seq) : gcn_gart_seq_desligar(&gart_antes, seq);
    for (int i = 0; i < n; i++) wr(seq[i][0], seq[i][1]);
    gart_invalidar();
}

static void gart_regiao_vaciar(int reg)
{
    uint32_t base = (uint32_t)reg * GCN_GART_REGIAO_PAG;
    for (uint32_t i = 0; i < gart_r[reg].npag; i++) gart_pte(base + i, gart_relleno());
    gart_r[reg].npag = 0;
}

static void gv_detalle(const char *fase)
{
    if (!mmio) return;
    gcn_gart_regs_t r;
    gart_ler(&r);
    gart_log_regs(fase, &r);
    klog("[ACEL2D] gcnsdma: GART (%s): %s, tabla en MC %x:%x, VM_L2_STATUS %x, fallo del contexto 0: estado %x direccion %x; "
         "AGP %x-%x base %x; regiones %u/%u/%u paginas; %u volcados, %u vueltas, %u invalidaciones (%u sin respuesta)\n", fase,
         gart_ligada ? "encendida" : "apagada", (uint32_t)(gart_tab_mc >> 32), (uint32_t)gart_tab_mc, rd(GCN_VM_L2_STATUS),
         rd(GCN_VM_CTX0_FALHA_EST), rd(GCN_VM_CTX0_FALHA_END), rd(GCN_MC_AGP_BAIXO), rd(GCN_MC_AGP_TOPO), rd(GCN_MC_AGP_BASE),
         gart_r[0].npag, gart_r[1].npag, gart_r[2].npag, gart_volcados, gart_retornos, gart_invalidacoes, gart_sem_resposta);
}

static void gv_soltar(void)
{
    if (!gart_ligada) return;
    /* Revisión: si el motor no termina, se para antes de quitar la GART (si no, lo que le quede pendiente iría, con el
     * modo de acceso 0 de la BIOS, a la física 0xFF_xxxx_xxxx). Sin el anillo, el 2D falla en la siguiente espera y la
     * capa común vuelve a la CPU. */
    if (programado && !g_esperar()) {
        diagnostico("la GART se suelta con el motor ocupado: se para");
        parar_motor();
        acel_prazo_t p;
        acel_prazo(&p, 50);
        while (rd(SRBM_STATUS2) & SRBM2_SDMA_OCUPADO)
            if (acel_prazo_esgotado(&p)) break;
    }
    gart_aplicar(false);
    gart_ligada = false;
    for (int r = 0; r < GCN_GART_REGIOES; r++) gart_r[r].npag = 0;
    gcn_gart_regs_t r;
    gart_ler(&r);
    gart_log_regs("soltada, el MC como estaba", &r);
    klog("[ACEL2D] gcnsdma: GART soltada (%u volcados, %u vueltas)\n", gart_volcados, gart_retornos);
}

static bool gv_preparar(char *m, int nm)
{
    if (gart_ligada) return true;
    if (!programado) { snformatar(m, (size_t)nm, "el SDMA no esta en marcha"); return false; }
    if (!e_vi() || !fam->apu) { snformatar(m, (size_t)nm, "la GART del SDMA solo esta hecha para las APU VI (Carrizo, Stoney; D618)"); return false; }
    if (!gart_cabe || !gart_tab) { snformatar(m, (size_t)nm, "no cabe la tabla de la GART detras de la zona del SDMA"); return false; }
    uint32_t cmd = pci_le32(&disp, 0x04);
    if (!(cmd & 0x04)) { snformatar(m, (size_t)nm, "el bus maestro esta apagado (%x): la GPU no llega a la RAM", cmd & 0xFFFFu); return false; }
    if (rd(GCN_VM_CONTEXT0_CNTL) & 1u) {
        snformatar(m, (size_t)nm, "el contexto 0 ya esta encendido (VM_CONTEXT0_CNTL %x): no se toca", rd(GCN_VM_CONTEXT0_CNTL));
        return false;
    }
    if (!gart_falha && !(gart_falha = memfisica_alocar())) { snformatar(m, (size_t)nm, "sin RAM para la pagina de relleno"); return false; }
    volatile uint32_t *f = (volatile uint32_t *)gart_falha;
    for (int i = 0; i < 1024; i++) f[i] = i < 16 ? GART_PADRAO_PAL + (uint32_t)i : 0u;
    gart_ler(&gart_antes);
    if (!gcn_gart_agp_livre(rd(GCN_MC_AGP_TOPO), rd(GCN_MC_AGP_BAIXO))) {
        snformatar(m, (size_t)nm, "la apertura AGP de la BIOS (%x-%x) pisa la GART: no se toca", rd(GCN_MC_AGP_BAIXO),
                   rd(GCN_MC_AGP_TOPO));
        return false;
    }
    if (!gcn_gart_planejar(&gart_antes, vram_ini_mc, vram_fim_mc, gart_tab_mc, gart_tab_mc + GCN_GART_TABELA_BYTES, gart_falha,
                           &gart_novo, m, nm))
        return false;
    if (!g_esperar()) { snformatar(m, (size_t)nm, "el SDMA no termina lo pendiente"); return false; }
    gart_log_regs("antes (BIOS)", &gart_antes);
    /* Toda la tabla a la página de relleno (solo lectura) y la página por defecto de la apertura a 0. */
    for (uint32_t i = 0; i < GCN_GART_PAGINAS; i++) gart_pte(i, gart_relleno());
    for (uint32_t i = 0; i < 1024; i++) gart_tab[GCN_GART_TABELA_BYTES / 4u + i] = 0;
    for (int r = 0; r < GCN_GART_REGIOES; r++) gart_r[r].npag = 0;
    gart_aplicar(true);
    gart_ligada = true;
    gcn_gart_regs_t r;
    gart_ler(&r);
    gart_log_regs("encendida", &r);
    /* Comprobación, solo leyendo la RAM: 64 bytes de la página de relleno (por la GART) a la página de control. */
    for (int i = 0; i < 17; i++) ctrl[CTRL_GART + i] = 0;
    hdp_vaciar();
    uint32_t p[SDMA_PKT_COPIAR_DW], us = 0;
    bool ok = prova_pacote("GART", p, sdma_pkt_copiar(p, mc64(mc_ctrl + CTRL_GART * 4), GCN_GART_MC, 64), &us);
    hdp_invalidar();
    int erros = 0;
    for (int i = 0; ok && i < 16; i++)
        if (ctrl[CTRL_GART + i] != GART_PADRAO_PAL + (uint32_t)i) erros++;
    if (ok && ctrl[CTRL_GART + 16]) erros++;
    klog("[ACEL2D] gcnsdma: GART: lectura de la RAM por la tabla: %s en %u us (%x %x .. %x, margen %x); fallo: estado %x direccion %x\n",
         ok && !erros ? "bien" : "FALLO", us, ctrl[CTRL_GART], ctrl[CTRL_GART + 1], ctrl[CTRL_GART + 15], ctrl[CTRL_GART + 16],
         rd(GCN_VM_CTX0_FALHA_EST), rd(GCN_VM_CTX0_FALHA_END));
    if (!ok || erros) {
        snformatar(m, (size_t)nm, "el SDMA no lee la RAM por la GART (%s)", ok ? "datos distintos" : "sin valla");
        gv_detalle("tras el fallo de la GART");
        gv_soltar();
        return false;
    }
    return true;
}

/* Las páginas de «buf» en la región 0 o 1, solo de lectura. */
static bool gv_mapear(int reg, const void *buf, uint32_t passo, uint32_t larg, uint32_t alt, char *m, int nm)
{
    if (!gart_ligada || reg < 0 || reg > 1) { snformatar(m, (size_t)nm, "GART sin preparar"); return false; }
    /* Revisión: la región se vacía (a la página de relleno, solo lectura) aunque el motor no termine: así nada se
     * queda apuntando a un búfer que la capa puede liberar. Lo nuevo solo se apunta con el motor parado. */
    bool parado = g_esperar();
    gart_regiao_vaciar(reg);
    if (!buf || !parado) {
        gart_invalidar();
        if (!parado) snformatar(m, (size_t)nm, "el SDMA no termina lo pendiente");
        return parado;
    }
    uint32_t v = (uint32_t)buf, desl = v & 0xFFFu, np = (desl + passo * alt + 4095u) >> 12;
    if (!passo || (passo & 3u) || passo / 4u >= SDMA_JANELA_MAX || larg * 4u > passo || np > GCN_GART_REGIAO_PAG) {
        gart_invalidar();
        snformatar(m, (size_t)nm, "el bufer (%u paginas, paso %u) no cabe en la region %d", np, passo, reg);
        return false;
    }
    uint32_t base = (uint32_t)reg * GCN_GART_REGIAO_PAG;
    for (uint32_t i = 0; i < np; i++) {
        uint32_t fl;
        fis_t fp = espaco_traduzir(espaco_kernel(), (v & ~0xFFFu) + i * 4096u, &fl);
        uint64_t pte = fp ? gcn_gart_pte(fp & ~(fis_t)0xFFF, false) : 0;
        if (!pte) {
            gart_r[reg].npag = i;
            gart_regiao_vaciar(reg);
            gart_invalidar();
            snformatar(m, (size_t)nm, "la pagina %u del bufer no esta mapeada", i);
            return false;
        }
        gart_pte(base + i, pte);
    }
    gart_r[reg].desl = desl; gart_r[reg].passo = passo; gart_r[reg].larg = larg; gart_r[reg].alt = alt; gart_r[reg].npag = np;
    gart_invalidar();
    klog("[ACEL2D] gcnsdma: GART: region %d: %u paginas (%x... -> MC %x:%x), paso %u, %ux%u\n", reg, np, v,
         (uint32_t)(GCN_GART_REGIAO_MC(reg) >> 32), (uint32_t)GCN_GART_REGIAO_MC(reg) + desl, passo, larg, alt);
    return true;
}

/* Un rectángulo entre dos superficies (gcn_copiar_superficie: subventana con las bases bajadas a 256 bytes o fila a
 * fila), con los paquetes al anillo. */
static bool emitir_pacote(void *ctx, const uint32_t *p, int n) { (void)ctx; return pacote(p, n); }
static bool copiar_sup(uint64_t dst, uint32_t dp, int dx, int dy, uint64_t src, uint32_t sp, int ox, int oy, int l, int a)
{
    return gcn_copiar_superficie(usar_janela, !e_vi(), emitir_pacote, NULL, dst, dp, dx, dy, src, sp, ox, oy, l, a);
}

static bool gv_volcar(int reg, int x, int y, int l, int a, int dx, int dy)
{
    if (!gart_ligada || !programado || reg < 0 || reg > 1 || !gart_r[reg].npag) return false;
    if (x < 0 || y < 0 || l <= 0 || a <= 0 || (uint32_t)(x + l) > gart_r[reg].larg || (uint32_t)(y + a) > gart_r[reg].alt ||
        !dentro(dx, dy, l, a))
        return false;
    uint64_t t0 = tsc();
    bool ok = copiar_sup(mc64(geo.mc_tela), geo.pitch, dx, dy, GCN_GART_REGIAO_MC(reg) + gart_r[reg].desl, gart_r[reg].passo, x, y, l, a);
    if (ok) submeter();
    est_t_envio += tsc() - t0;
    gart_volcados++;
    return ok;
}

static bool gv_esperar(uint32_t ms) { (void)ms; return g_esperar(); }

/* La vuelta (D391): las páginas del destino, CON escritura, en la región 2 (con npag = 0, otra vez a la de relleno). */
static bool gv_mapear_escrita(const uint64_t *pag, uint32_t npag, char *m, int nm)
{
    if (!gart_ligada) { snformatar(m, (size_t)nm, "GART sin preparar"); return false; }
    /* Revisión: tras una vuelta con el tiempo agotado, la capa llama con npag = 0: la región 2 tiene que volver a la página
     * de relleno (sin escritura) aunque el motor siga ocupado, o la GPU podría seguir escribiendo en páginas del programa. */
    bool parado = g_esperar();
    gart_regiao_vaciar(2);
    if (!npag || !pag || !parado) {
        gart_invalidar();
        if (!parado) snformatar(m, (size_t)nm, "el SDMA no termina lo pendiente");
        return parado;
    }
    if (npag > GCN_GART_REGIAO_PAG) { gart_invalidar(); snformatar(m, (size_t)nm, "destino de %u paginas: no cabe", npag); return false; }
    uint32_t base = 2u * GCN_GART_REGIAO_PAG;
    for (uint32_t i = 0; i < npag; i++) {
        uint64_t pte = gcn_gart_pte(pag[i], true);
        if (!pte) {
            gart_r[2].npag = i;
            gart_regiao_vaciar(2);
            gart_invalidar();
            snformatar(m, (size_t)nm, "la pagina %u del destino no vale para la GART", i);
            return false;
        }
        gart_pte(base + i, pte);
    }
    gart_r[2].npag = npag;
    gart_invalidar();
    return true;
}

/* Copia l x a del origen (la VRAM del MC, o filas de la pantalla) a la región 2 (desl bytes desde su primera página,
 * «passo» bytes por fila), tal cual: el SDMA no quita el alfa (la autoprueba común lo ve y sigue sin máscara). */
static bool gv_retornar(const acel_origem_t *o, int l, int a, uint32_t desl, uint32_t passo, bool mascara)
{
    (void)mascara;
    if (!gart_ligada || !programado || !gart_r[2].npag || l <= 0 || a <= 0 || !passo || (passo & 3u) || passo / 4u >= SDMA_JANELA_MAX)
        return false;
    if ((uint64_t)desl + (uint64_t)(a - 1) * passo + (uint32_t)l * 4u > (uint64_t)gart_r[2].npag * 4096u) return false;
    uint64_t src;
    uint32_t sp;
    int oy = 0;
    if (o->gpu == ACEL_ORIGEM_TELA) {
        if (!dentro(0, o->y, l, a)) return false;
        src = mc64(geo.mc_tela); sp = geo.pitch; oy = o->y;
    } else {
        if ((o->gpu & 3u) || (o->passo & 3u) || !o->passo || o->passo / 4u >= SDMA_JANELA_MAX || o->gpu < vram_ini_mc ||
            o->gpu + (uint64_t)o->passo * (uint32_t)a > vram_fim_mc + 1u)
            return false;
        src = o->gpu; sp = o->passo;
    }
    uint64_t t0 = tsc();
    bool ok = copiar_sup(GCN_GART_REGIAO_MC(2) + desl, passo, 0, 0, src, sp, 0, oy, l, a);
    if (ok) submeter();
    est_t_envio += tsc() - t0;
    gart_retornos++;
    return ok;
}

static const acel_volcado_t gcn_volcado = { gv_preparar, gv_mapear, gv_volcar, gv_esperar, gv_soltar, gv_detalle,
                                            gv_mapear_escrita, gv_retornar, NULL, true };

/* ------------------------------------------------------------------------------------------------------------------
 * r3a (D618): ¿leer la memoria robada directamente? En una APU la «VRAM» es RAM del PC (MC_VM_FB_OFFSET): la CPU podría
 * leerla por su dirección física con caché (WB) en vez de por el BAR 0, invalidando antes con CLFLUSH (el SDMA y el 3D
 * escriben por Garlic, sin «snoop»). Aquí solo se mide (64 KB de la zona de paso: por el BAR 0 sin caché, directa
 * desde la RAM tras CLFLUSH y directa en caché) y se comprueba que las dos vistas dan los mismos datos; la decisión,
 * con estos números del 745 G3, queda en la D618. Solo se lee. */
static const char *mtrr_tipo(uint64_t fis)
{
    uint64_t cap, def, b, k;
    if (!msr_ler_seguro(0xFE, &cap) || !msr_ler_seguro(0x2FF, &def)) return "?";
    if (!(def & 0x800u)) return "UC (MTRR apagados)";
    int tipo = -1;
    for (uint32_t i = 0; i < (uint32_t)(cap & 0xFFu) && i < 16; i++) {
        if (!msr_ler_seguro(0x200u + 2u * i, &b) || !msr_ler_seguro(0x201u + 2u * i, &k) || !(k & 0x800u)) continue;
        uint64_t mk = k & ~0xFFFull;
        if ((fis & mk) != (b & mk)) continue;
        int t = (int)(b & 0xFFu);
        tipo = tipo < 0 ? t : (t == 0 || tipo == 0) ? 0 : (t == tipo ? t : 4);
    }
    if (tipo < 0) tipo = (int)(def & 0xFFu);
    return tipo == 0 ? "UC" : tipo == 1 ? "WC" : tipo == 4 ? "WT" : tipo == 5 ? "WP" : tipo == 6 ? "WB" : "?";
}

static uint32_t rob_fboff, rob_bar_rasc;   /* MC_VM_FB_OFFSET y la zona de paso por el BAR 0 (física) */

static void medir_robada(void)
{
    if (!fam->apu || !rob_fboff) return;
    /* La zona de paso no empieza en una página (745 G3: física a0492600): se mide desde la siguiente. */
    uint32_t al = (0x1000u - (geo.mc_rascunho & 0xFFFu)) & 0xFFFu;
    uint64_t mc = mc64(geo.mc_rascunho) + al, fis = ((uint64_t)rob_fboff << 22) + (mc - vram_ini_mc);
    uint32_t bar = rob_bar_rasc + al;
    const uint32_t n = 64u * 1024u;
    if (fis >> 32 || (fis & 0xFFFu) || (bar & 0xFFFu) || (uint32_t)geo.filas_rascunho * geo.pitch < n + al) {
        klog("[ACEL2D] gcnsdma: memoria robada: fisica %x:%x, no se mide\n", (uint32_t)(fis >> 32), (uint32_t)fis);
        return;
    }
    static volatile uint32_t *wb, *uc;
    static uint32_t wb_fis, uc_fis;
    if (!wb || wb_fis != (uint32_t)fis) { wb_fis = (uint32_t)fis; wb = (volatile uint32_t *)janela_mapear_tipo(fis, n, 0); }
    if (!uc || uc_fis != bar) { uc_fis = bar; uc = (volatile uint32_t *)janela_mapear_tipo(bar, n, PG_PCD | PG_PWT); }
    if (!wb || !uc) { klog("[ACEL2D] gcnsdma: memoria robada: sin ventanas, no se mide\n"); return; }
    for (uint32_t i = 0; i < n / 4u; i++) uc[i] = 0x9E3779B9u * (i + 1u);
    hdp_vaciar();
    uint32_t s = 0, dif = 0;
    uint64_t t0 = tsc();
    for (uint32_t i = 0; i < n / 4u; i++) s += uc[i];
    uint32_t ns_uc = ns_desde(t0);
    for (uint32_t a = 0; a < n; a += 64u) __asm__ volatile("clflush (%0)" :: "r"((uint32_t)wb + a) : "memory");
    __asm__ volatile("mfence" ::: "memory");
    t0 = tsc();
    for (uint32_t i = 0; i < n / 4u; i++) if (wb[i] != 0x9E3779B9u * (i + 1u)) dif++;
    uint32_t ns_ram = ns_desde(t0);
    t0 = tsc();
    for (uint32_t i = 0; i < n / 4u; i++) s += wb[i];
    uint32_t ns_cache = ns_desde(t0);
    for (uint32_t a = 0; a < n; a += 64u) __asm__ volatile("clflush (%0)" :: "r"((uint32_t)wb + a) : "memory");
    __asm__ volatile("mfence" ::: "memory");
    klog("[ACEL2D] gcnsdma: memoria robada: fisica %x (MTRR %s); leer 64 KB por el BAR 0 sin cache %u MB/s; directa en WB %u MB/s "
         "desde la RAM (tras CLFLUSH) y %u MB/s en cache; %s (suma %x)\n", (uint32_t)fis, mtrr_tipo(fis), mbs(n, ns_uc), mbs(n, ns_ram),
         mbs(n, ns_cache), dif ? "LAS DOS VISTAS NO COINCIDEN" : "las dos vistas dan lo mismo", s);
}

/* ------------------------------------------------------------------------------------------------------------------
 * r3b (D618): la SCLK por el SMU de Carrizo/Stoney (gcn_smu8.c). Apagado de serie: kconfig smu_gcn=alto|dpm (o la
 * imagen con mkimagem.py --smu-gcn); con «automático» (0) o «no» no se manda ningún mensaje. Se sube tras medir el
 * motor con los relojes de la BIOS, se vuelve a medir y la comparación de la capa común (que va después) ya ve la
 * SCLK alta. Al apagar el 2D se deja el nivel del arranque. */
static smu8_estado_t smu;
static uint16_t en_pci_modelo;   /* D637: para reconocer la BIOS de vídeo de la tabla VFCT */
static int smu_modo;
static acel_prazo_t smu_pz;
static uint64_t smu_t0;
static uint32_t smu_rd(void *c, uint32_t r) { (void)c; return rd(r); }
static void smu_wr(void *c, uint32_t r, uint32_t v) { (void)c; wr(r, v); }
static void smu_prazo(void *c, uint32_t ms) { (void)c; acel_prazo(&smu_pz, ms); }
static bool smu_esgotado(void *c) { (void)c; return acel_prazo_esgotado(&smu_pz); }
static uint32_t smu_us(void *c) { (void)c; return us_desde(smu_t0); }
static void smu_log(void *c, const char *l) { (void)c; klog("[GCN-SMU] %s\n", l); }
static const smu8_io_t smu_io = { NULL, smu_rd, smu_wr, smu_prazo, smu_esgotado, smu_us, smu_log };

static bool smu_da_familia(void) { return fam && (fam->fam == GCN_FAM_CARRIZO || fam->fam == GCN_FAM_STONEY); }

static bool smu_subir(void)
{
    uint32_t v = kconf_valor(KC_SMU_GCN);
    smu_modo = v == 2 ? SMU8_MODO_ALTO : v == 3 ? SMU8_MODO_DPM : v == 4 || v == 5 ? SMU8_MODO_LIVRE : 0;   /* D637: 5 = ahorro (libre y más) */
    if (!smu_da_familia()) return false;
    if (!smu_modo) {
        klog("[GCN-SMU] la SCLK se queda como la dejo la BIOS (kconfig smu_gcn=%s; para el DPM: smu_gcn=libre; fija en el maximo: alto o dpm)\n",
             v == 1 ? "no" : "automatico");
        /* Revisión: con «no» ni siquiera se lee (el índice MP0PUB_IND_INDEX se escribe para leer): es la salida del todo
         * si algún día esa lectura molestara. Con «automático», solo esa lectura, para el registro. */
        if (mmio && v != 1) klog("[GCN-SMU] nivel de SCLK de la BIOS: %u (TARGET_AND_CURRENT_PROFILE_INDEX %x)\n",
                       SMU8_NIVEL_ATUAL(smu8_ler_ind(&smu_io, SMU8_IX_PERFIL)), smu8_ler_ind(&smu_io, SMU8_IX_PERFIL));
        return false;
    }
    char m[128];
    smu_t0 = tsc();
    klog("[GCN-SMU] %s: %s (modo %s), con plazos de %u/%u ms por mensaje\n", fam->nome,
         smu_modo == SMU8_MODO_LIVRE ? "DPM de la SCLK encendido y libre" : "subir la SCLK al nivel mas alto",
         smu_modo == SMU8_MODO_LIVRE ? "libre" : smu_modo == SMU8_MODO_DPM ? "dpm" : "alto", SMU8_PRAZO_ANTES, SMU8_PRAZO_RESPOSTA);
    bool ok = smu8_subir(&smu_io, smu_modo, &smu, m, sizeof m);
    if (!ok) klog("[GCN-SMU] no se sube: %s%s\n", m, smu.mudo ? " (EL SMU NO CONTESTA: apagar el equipo del todo antes de volver a probar)" : "");
    else klog("[GCN-SMU] SCLK: nivel %u -> %u (maximo %u) en %u us, %u mensajes%s\n", smu.nivel_antes, smu.nivel_depois,
              smu.nivel_max, smu.us_subir, smu.mensagens, smu.dpm_ligado ? ", DPM de la SCLK encendido" : "");
    /* Libre: se mide otra vez para ver si el SMU sube solo con la carga del SDMA (D618). */
    return ok && (smu_modo == SMU8_MODO_LIVRE || smu.nivel_depois != smu.nivel_antes);
}

/* D618 (revisión tras la prueba en el 745 G3): en modo libre, el suelo de la SCLK sube al máximo solo mientras haya
 * trabajo 3D (lo llamará el backend del gpu3d al empezar y al terminar) y vuelve a 0 en reposo. */
/* ------------------------------------------------------------------------------------------------------------------
 * D629: el gobernador de la SCLK del 2D (smu_gcn=libre). La tercera prueba en el 745 G3 lo dejó claro:
 * GetAverageGraphicsActivity da 0 % con el SDMA a tope, con el RLC parado y en marcha: el DPM del SMU no ve el SDMA y la
 * SCLK se queda en el nivel 0 (3,1 GB/s frente a 4,9 con el suelo al máximo, que sube en menos de 1 ms y baja en 2). Como
 * intel_rps.c (D434): quien manda trabajo al SDMA sube el suelo (SetSclkSoftMin al nivel más alto) y la tarea «gcn-sclk»
 * lo baja a 0 tras GOV_REPOUSO_MS sin trabajo (ni 3D). Todo con las interrupciones cerradas (el buzón del SMU es uno). */
#define GOV_REPOUSO_MS 500u
static volatile bool gov_ligado, gov_alto, gov_3d;
static volatile uint64_t gov_ult;
static bool gov_tarefa;
static uint32_t gov_subidas, gov_descidas, gov_falhas;

/* Con las interrupciones cerradas. */
static void gov_piso(bool alto, const char *porque)
{
    char m[96];
    smu_t0 = tsc();
    if (!smu8_piso(&smu_io, &smu, alto ? smu.nivel_max : 0u, m, sizeof m)) {
        gov_falhas++;
        if (smu.mudo || gov_falhas >= 3) { gov_ligado = false; klog("[GCN-SMU] gobernador del 2D parado (%s): %s\n", porque, m); }
        return;
    }
    gov_alto = alto;
    uint32_t n = alto ? ++gov_subidas : ++gov_descidas;
    if (n <= 2) klog("[GCN-SMU] gobernador del 2D: suelo de la SCLK %u (%s; %u %s)\n", alto ? smu.nivel_max : 0u, porque, n,
                     alto ? "subidas" : "bajadas");
}

static void gov_trabalho(void)
{
    if (!gov_ligado) return;
    bool sim = int_salva_desliga();
    gov_ult = prazo_tsc();   /* antes de mirar gov_alto: la tarea no baja con trabajo recién mandado */
    if (!gov_alto && gov_ligado) gov_piso(true, "trabajo del SDMA");
    int_restaura(sim);
}

static void gov_tarefa_f(void *arg)
{
    (void)arg;
    static const char canal = 0;
    for (;;) {
        int_desliga();
        if (gov_ligado && gov_alto && !gov_3d && hw_tsc_khz() && prazo_tsc() - gov_ult > (uint64_t)hw_tsc_khz() * GOV_REPOUSO_MS)
            gov_piso(false, "reposo");
        processo_atual()->acordar_em = relogio_tiques() + 100u * TIQUES_POR_SEGUNDO / 1000u;
        bloquear(&canal);
        ceder();
        int_liga();
    }
}

/* Tras las medidas y el GFX: solo en modo libre con el DPM encendido y el SMU contestando. */
static void gov_iniciar(void)
{
    if (smu_modo != SMU8_MODO_LIVRE || !smu.tocado || smu.mudo || !(smu.dpm_antes || smu.dpm_ligado) || !smu.nivel_max) return;
    if (!hw_tsc_khz()) { klog("[GCN-SMU] sin el TSC medido: sin gobernador del 2D\n"); return; }
    if (!gov_tarefa) gov_tarefa = tarefa_kernel("gcn-sclk", gov_tarefa_f, NULL) != NULL;
    if (!gov_tarefa) { klog("[GCN-SMU] sin la tarea gcn-sclk: sin gobernador del 2D\n"); return; }
    bool sim = int_salva_desliga();
    gov_alto = false;
    gov_falhas = 0;
    gov_ult = prazo_tsc();
    gov_ligado = true;
    int_restaura(sim);
    klog("[GCN-SMU] gobernador del 2D en marcha (D629): el SMU no ve el SDMA como carga; el suelo de la SCLK sube al maximo (%u) "
         "con trabajo del SDMA o del 3D y vuelve a 0 tras %u ms sin el\n", smu.nivel_max, GOV_REPOUSO_MS);
}

static void gov_parar(void)
{
    bool sim = int_salva_desliga();
    gov_ligado = false;
    int_restaura(sim);
}

/* D618 (revisión tras la prueba en el 745 G3): en modo libre, el suelo de la SCLK sube al máximo solo mientras haya
 * trabajo 3D (lo llamará el backend del gpu3d al empezar y al terminar) y vuelve a 0 en reposo. D629: con el gobernador
 * en marcha, el 3D cuenta como trabajo y la bajada la hace la tarea. */
void gcn_smu_carga_3d(bool carga)
{
    if (smu_modo != SMU8_MODO_LIVRE || !smu.tocado) return;
    bool sim = int_salva_desliga();
    gov_3d = carga;
    if (gov_ligado) {
        gov_ult = prazo_tsc();
        if (carga && !gov_alto) gov_piso(true, "trabajo 3D");
        int_restaura(sim);
        return;
    }
    char m[96];
    if (!smu8_piso(&smu_io, &smu, carga ? smu.nivel_max : 0u, m, sizeof m)) klog("[GCN-SMU] suelo de la SCLK: %s\n", m);
    else klog("[GCN-SMU] suelo de la SCLK: %u (%s)\n", carga ? smu.nivel_max : 0u, carga ? "trabajo 3D" : "reposo");
    int_restaura(sim);
}

/* «acel2d probar --detalle» (y al apagar): la GART y el SMU. */
/* ------------------------------------------------------------------------------------------------------------------
 * r3c (D618): el anillo GFX (acel_gcn_gfx.c), solo en Carrizo y con «kconfig gfx_gcn=anillo» (o mkimagem.py --gfx-gcn
 * anillo; D634: «triangulo» además dibuja el primer triángulo; D638: «3d», de serie desde la D640; «no» lo apaga). Su zona (GCN_GFX_BYTES) va detrás de la tabla de la GART, en la memoria robada. Si falla,
 * el CP queda parado y el 2D sigue igual. */
static bool gfx_cabe, gfx_tentado;
static uint32_t gfx_rel;
static volatile uint32_t *gfx_zona;
static uint64_t gfx_mc;
/* D638: la memoria del 3D, detrás de la zona del GFX: hasta M3D_MAX de lo que quede de la memoria robada dentro de lo que
 * se usa del BAR 0. Solo se mapea con «kconfig gfx_gcn=3d», el de serie (las ventanas del kernel no se devuelven). */
#define M3D_MIN      (8u << 20)
#define M3D_MAX      (48u << 20)   /* AoEN llenaba 32 MB en el 745 G3; si no hay ventana del kernel para tanto, M3D_MENOS */
#define M3D_MENOS    (32u << 20)
#define M3D_LEI      (8u << 20)    /* lo que además se ve por la RAM con caché (los destinos de color: para leer el cuadro) */
static uint32_t m3d_rel, m3d_bytes, m3d_bar;
static uint64_t m3d_mc;
static volatile uint8_t *m3d_esc, *m3d_lei;
/* D677: la zona grande del 3D, detrás de la de arriba hasta casi el final de la memoria robada (sin el límite de 64 MB del
 * BAR 0 ni ventana fija del kernel): solo en las APU, donde la CPU la ve por su dirección física de RAM (como amdgpu en
 * x86-64: aper_base = MC_VM_FB_OFFSET). El driver del 3D la mapea por trozos, bajo demanda. 0 bytes: no hay. */
#define M3DX_MIN     (16u << 20)
#define M3DX_MARGEM  (16u << 20)   /* lo último de la memoria robada no se toca (zona de la VBIOS/SMU) */
static uint64_t m3dx_mc, m3dx_fis, m3d_memsize;
static uint32_t m3dx_bytes;

static void gfx_hdp_vaciar(void) { hdp_vaciar(); }
static void gfx_hdp_invalidar(void) { hdp_invalidar(); }
static uint64_t gfx_tsc(void) { return tsc(); }

static void medir_dpm_carga(const char *que, bool com_piso);
void gpu3d_gcn_arranque(void);   /* gpu3d_gcn.c (D638) */

/* D629: con smu_gcn=libre, la carga sostenida otra vez con el RLC en marcha (lo enciende el arranque del GFX antes del
 * CP): dice si el SMU necesita el RLC para ver la actividad y subir solo. */
static void gfx_com_rlc(void)
{
    if (smu_modo != SMU8_MODO_LIVRE || !smu.tocado || smu.mudo) return;
    medir_dpm_carga("con el RLC en marcha", false);
}

/* D629 (tercera prueba): el SMU para el GFX: que no lo apague y que cargue el microcódigo del CP y del RLC, como Linux en
 * Carrizo. Solo con gfx_gcn=anillo y sin «smu_gcn=no»; con las interrupciones cerradas (el buzón es el mismo que usa el
 * gobernador). */
static smu8_gfx_t smu_gfx;
static bool smu_para_gfx(void) { return smu_da_familia() && mmio && kconf_valor(KC_SMU_GCN) != 1 && !smu.mudo; }
static bool gfx_smu_manter(char *m, int nm)
{
    bool sim = int_salva_desliga();
    smu_t0 = tsc();
    bool ok = smu8_gfx_manter(&smu_io, &smu, &smu_gfx, m, nm);
    int_restaura(sim);
    return ok;
}
static void gfx_smu_soltar(void)
{
    bool sim = int_salva_desliga();
    smu_t0 = tsc();
    smu8_gfx_soltar(&smu_io, &smu, &smu_gfx);
    int_restaura(sim);
}
static bool gfx_smu_carregar(uint64_t toc, uint32_t mascara, char *m, int nm)
{
    bool sim = int_salva_desliga();
    smu_t0 = tsc();
    bool ok = smu8_carregar_ucode(&smu_io, &smu, &smu_gfx, toc, mascara, m, nm);
    int_restaura(sim);
    return ok;
}
static uint32_t gfx_vid(void) { return smu8_ler_ind(&smu_io, SMU8_IX_VID_GFX); }

/* D638: la memoria del 3D para el anillo GFX; las ventanas se mapean la primera vez que se pide (el 3D solo se pide con
 * «kconfig gfx_gcn=3d» o con «acel2d gcn escena» a mano). */
static bool gfx_m3d(gcn_gfx_mem3d_t *r, char *m, int nm)
{
    static uint32_t map_bar;
    if (!m3d_bytes || !rob_fboff) { snformatar(m, (size_t)nm, "no cabe la memoria del 3D (%u KB como poco) detras de la zona del GFX", M3D_MIN >> 10); return false; }
    uint64_t ram = ((uint64_t)rob_fboff << 22) + (m3d_mc - vram_ini_mc);
    bool wc = wc_ativo() && wc_via()[0] == 'P';
    if (!m3d_esc || map_bar != m3d_bar) {
        map_bar = m3d_bar;
        m3d_esc = (volatile uint8_t *)janela_mapear_tipo(m3d_bar, m3d_bytes, wc ? PG_PWT : PG_PCD | PG_PWT);
        if (!m3d_esc && m3d_bytes > M3D_MENOS) {
            m3d_bytes = M3D_MENOS;
            m3d_esc = (volatile uint8_t *)janela_mapear_tipo(m3d_bar, m3d_bytes, wc ? PG_PWT : PG_PCD | PG_PWT);
        }
        m3d_lei = !(ram >> 32) ? (volatile uint8_t *)janela_mapear_tipo(ram, M3D_LEI, 0) : NULL;
        klog("[GPU3D] gcn: 3d: memoria en el BAR 0 %x (%u KB, %s) y por la RAM %x:%x (%u KB con cache): %s\n", m3d_bar, m3d_bytes >> 10,
             wc ? "WC" : "sin cache", (uint32_t)(ram >> 32), (uint32_t)ram, M3D_LEI >> 10, m3d_esc && m3d_lei ? "ventanas listas" : "SIN VENTANAS");
        klog("[GPU3D] gcn: 3d: zona grande (D677): %u MB en el MC %x:%x, fisica %x:%x (memoria robada %u MB, se dejan %u MB al final)%s\n",
             m3dx_bytes >> 20, (uint32_t)(m3dx_mc >> 32), (uint32_t)m3dx_mc, (uint32_t)(m3dx_fis >> 32), (uint32_t)m3dx_fis,
             (uint32_t)(m3d_memsize >> 20), M3DX_MARGEM >> 20, m3dx_bytes ? "" : ": NO HAY (solo la de arriba)");
    }
    if (!m3d_esc || !m3d_lei) { snformatar(m, (size_t)nm, "sin ventanas del kernel para la memoria del 3D"); return false; }
    *r = (gcn_gfx_mem3d_t){ m3d_mc, m3d_esc, m3d_lei, m3d_bytes, M3D_LEI, mc64(geo.mc_tela), geo.pitch / 4u, (uint32_t)larg,
                            alt_util > ACEL2D_ZONA_A ? (uint32_t)(alt_util - ACEL2D_ZONA_A) : 0u, 0, 0, 0 };
    /* D677: la zona grande, si la hay (sin ventana: el driver la mapea por trozos) */
    if (m3dx_bytes) { r->x_mc = m3dx_mc; r->x_fis = m3dx_fis; r->x_bytes = m3dx_bytes; }
    return true;
}

static void gfx_iniciar(void)
{
    uint32_t v = gcn_gfx_modo(kconf_valor(KC_GFX_GCN));   /* D640: automático = 3d (de serie) */
    if (!fam || fam->fam != GCN_FAM_CARRIZO) return;
    if (v != 2 && v != 3 && v != 4) {
        klog("[GPU3D] gcn: el anillo GFX no se toca (kconfig gfx_gcn=no; de serie: 3d)\n");
        return;
    }
    gfx_tentado = true;
    if (!gfx_cabe || !gfx_zona) { klog("[GPU3D] gcn: no cabe la zona del GFX (%u KB) detras de la GART\n", GCN_GFX_BYTES >> 10); return; }
    bool s = smu_para_gfx();
    gcn_gfx_ctx_t c = { mmio, gfx_zona, gfx_mc, true, gfx_hdp_vaciar, gfx_hdp_invalidar, firmware_ramdisk, gfx_tsc, us_desde,
                        gfx_com_rlc, s ? gfx_smu_manter : NULL, s ? gfx_smu_soltar : NULL, s ? gfx_smu_carregar : NULL,
                        s ? gfx_vid : NULL, gfx_m3d };
    char m[128];
    if (!gcn_gfx_iniciar(&c, m, sizeof m)) { klog("[GPU3D] gcn: el anillo GFX no se usa: %s (el 2D sigue igual)\n", m); return; }
    /* D638: con gfx_gcn=3d, la escena de la autoprueba (gpu3d_gcn.c) en vez del triángulo de la D634. */
    if (v == 4) { gpu3d_gcn_arranque(); return; }
    /* D634: con gfx_gcn=triangulo, el primer dibujo (su resultado, en las líneas «[GPU3D] gcn: triangulo»). */
    if (v == 3 && !gcn_gfx_triangulo(m, sizeof m)) klog("[GPU3D] gcn: el triangulo no sale: %s (el 2D sigue igual)\n", m);
}

/* ------------------------------------------------------------------------------------------------------------------
 * D637: la energía de la APU GCN (Carrizo). Tres piezas, todas detrás de «kconfig smu_gcn=ahorro» (5; automático no
 * toca nada) o de «acel2d gcn …» a mano (solo el administrador):
 *   - el DPM de la SCLK «libre» con su gobernador (D629), como smu_gcn=libre;
 *   - UVD y VCE (vídeo, que no usamos) apagados por el SMU (gcn_smu8.c, smu8_multimedia_*);
 *   - el «clock gating» del GFX (MGCG, MGLS, CGTS, CGCG y CGLS) con el anillo en marcha (gfx_gcn=anillo|triangulo): con
 *     el GFX quieto, el RLC le para los relojes; la SCLK baja al nivel 0 a los 500 ms sin trabajo (el gobernador).
 * Y las medidas: la tabla de niveles de la SCLK de la BIOS de vídeo (VFCT del ACPI), el nivel, VDDGFX, la temperatura
 * y la actividad que ve el SMU, en reposo y con el triángulo de la D634 en bucle («acel2d gcn medir»).
 * El apagado de VDDGFX y de la tubería del GFX («power gating» por el RLC, con sus listas de guardar y reponer) no está
 * hecho: queda para otra tanda. */
static smu8_mm_t en_mm;
static uint32_t en_sclk_khz[SMU8_NIVEIS], en_sclk_n;
static uint8_t en_sclk_vid[SMU8_NIVEIS];
static bool en_tabela_lida;

static bool en_smu_ok(void) { return smu_da_familia() && mmio && programado && kconf_valor(KC_SMU_GCN) != 1 && !smu.mudo; }

/* La BIOS de vídeo de la tabla VFCT (UEFI_ACPI_VFCT de atombios.h: cabecera ACPI de 36, UUID de 16, VBIOSImageOffset;
 * en ese desplazamiento VFCT_IMAGE_HEADER de 28 bytes con el fabricante, el modelo y la longitud, y la imagen). */
static void en_ler_tabela(void)
{
    if (en_tabela_lida) return;
    en_tabela_lida = true;
    uint32_t tam = 0;
    uint8_t *t = acpi_tabela_copia("VFCT", 512u * 1024u, &tam);
    if (!t) { klog("[GCN-SMU] sin la tabla VFCT del ACPI (o no vale): los niveles de la SCLK, sin MHz\n"); return; }
    uint32_t off = tam >= 56u ? ((uint32_t)t[52] | (uint32_t)t[53] << 8 | (uint32_t)t[54] << 16 | (uint32_t)t[55] << 24) : 0u;
    const char *porque = NULL;
    /* off viene de la tabla: «off > tam - 28» y no «off + 28 > tam», que con un off cerca de 4 GB da la vuelta. */
    if (off < 56u || off > tam - 28u) porque = "desplazamiento de la imagen fuera de la tabla";
    else {
        uint32_t ven = (uint32_t)t[off + 12] | (uint32_t)t[off + 13] << 8, dev = (uint32_t)t[off + 14] | (uint32_t)t[off + 15] << 8;
        uint32_t len = (uint32_t)t[off + 24] | (uint32_t)t[off + 25] << 8 | (uint32_t)t[off + 26] << 16 | (uint32_t)t[off + 27] << 24;
        if (ven != 0x1002u || dev != en_pci_modelo) porque = "la imagen es de otra tarjeta";
        else if (!len || len > tam - off - 28u) porque = "longitud de la imagen fuera de la tabla";
        else {
            en_sclk_n = smu8_tabela_sclk(t + off + 28u, len, en_sclk_khz, en_sclk_vid);
            if (!en_sclk_n) porque = "sin la tabla de la SCLK en PowerPlayInfo";
        }
    }
    kfree(t);
    if (porque) { klog("[GCN-SMU] tabla VFCT de %u bytes: %s: los niveles de la SCLK, sin MHz\n", tam, porque); return; }
    char l[256];
    uint32_t k = 0;
    for (uint32_t i = 0; i < en_sclk_n; i++) {
        snformatar(l + k, sizeof l - k, "%s%u: %u MHz (%u mV)", i ? ", " : "", i, en_sclk_khz[i] / 1000u, (6200u - en_sclk_vid[i] * 25u) / 4u);
        while (l[k]) k++;
    }
    klog("[GCN-SMU] niveles de la SCLK segun la BIOS de video (VFCT, PowerPlayInfo): %s\n", l);
}

static uint32_t en_khz(uint32_t nivel) { return nivel < en_sclk_n ? en_sclk_khz[nivel] : 0u; }

/* Una foto (con las interrupciones cerradas: el índice y el buzón del SMU son uno). */
typedef struct { uint32_t nivel, vid, ativ, perfil2; int temp_mc; bool ativ_ok; } en_foto_t;
static void en_foto(en_foto_t *f, bool com_ativ)
{
    bool sim = int_salva_desliga();
    f->nivel = SMU8_NIVEL_ATUAL(smu8_ler_ind(&smu_io, SMU8_IX_PERFIL));
    f->vid = smu8_ler_ind(&smu_io, SMU8_IX_VID_GFX);
    f->temp_mc = smu8_temperatura_mc(&smu_io);
    f->perfil2 = smu8_ler_ind(&smu_io, SMU8_IX_PERFIL2);
    f->ativ = 0;
    f->ativ_ok = false;
    if (com_ativ && !smu.mudo) {
        bool c = smu.calado;
        smu.calado = true;
        smu_t0 = tsc();
        f->ativ_ok = smu8_atividade(&smu_io, &smu, &f->ativ);
        smu.calado = c;
        if (f->ativ > 100u) f->ativ = 100u;
    }
    int_restaura(sim);
}

static void en_estado_log(const char *que)
{
    en_foto_t f;
    en_foto(&f, smu.tocado);
    bool sim = int_salva_desliga();
    uint32_t rv = smu8_ler_ind(&smu_io, SMU8_IX_REV), pu = smu8_ler_ind(&smu_io, SMU8_IX_PWR_UVD), pv = smu8_ler_ind(&smu_io, SMU8_IX_PWR_VCE);
    int_restaura(sim);
    klog("[GCN-SMU] energia (%s): SCLK nivel %u de %u (%u MHz), VDDGFX %u mV, temperatura %d,%d C, actividad grafica %u %%%s; "
         "UVD/VCE %s (PWR_UVD_RESP %x, PWR_VCE_RESP %x, PROFILE_INDEX_2 %x); revision del chip %u; modo %s, gobernador %s (suelo %s)\n",
         que, f.nivel, smu.nivel_max, en_khz(f.nivel) / 1000u, SMU8_MV_VID(f.vid), f.temp_mc / 1000, (f.temp_mc % 1000 + 1000) % 1000 / 100,
         f.ativ, f.ativ_ok ? "" : " (sin leer)", en_mm.uvd_off && en_mm.vce_off ? "APAGADOS por el SMU" : !f.perfil2 ? "apagados (PROFILE_INDEX_2 0)" :
         "ENCENDIDOS", pu, pv,
         f.perfil2, SMU8_REV(rv), smu_modo == SMU8_MODO_LIVRE ? "libre" : smu_modo ? "fijo" : "sin tocar", gov_ligado ? "en marcha" : "parado",
         gov_alto ? "al maximo" : "a 0");
    gcn_gfx_energia_log(que);
}

static bool en_multimedia(bool desligar)
{
    char m[128];
    m[0] = 0;
    if (!en_smu_ok()) { klog("[GCN-SMU] UVD/VCE: sin el SMU (kconfig smu_gcn=no, otra familia o no contesta)\n"); return false; }
    bool sim = int_salva_desliga();
    smu_t0 = tsc();
    bool ok = desligar ? smu8_multimedia_desligar(&smu_io, &smu, &en_mm, m, sizeof m) : smu8_multimedia_ligar(&smu_io, &smu, &en_mm, m, sizeof m);
    int_restaura(sim);
    if (!ok) klog("[GCN-SMU] UVD/VCE %s: NO: %s\n", desligar ? "apagar" : "encender", m);
    return ok;
}

static void en_soltar(void)
{
    if (!en_mm.uvd_off && !en_mm.vce_off && !en_mm.dpm_desligado) return;
    char m[128];
    smu_t0 = tsc();
    if (!smu8_multimedia_ligar(&smu_io, &smu, &en_mm, m, sizeof m)) klog("[GCN-SMU] al soltar UVD/VCE: %s\n", m);
}

static bool en_cg(bool ligar)
{
    char m[128];
    if (!gcn_gfx_ativo()) { klog("[GPU3D] gcn: «clock gating»: el anillo GFX no esta en marcha (kconfig gfx_gcn=anillo o triangulo)\n"); return false; }
    bool sim = int_salva_desliga();
    bool ok = gcn_gfx_cg(ligar, m, sizeof m);
    int_restaura(sim);
    if (!ok) klog("[GPU3D] gcn: «clock gating» %s: NO: %s\n", ligar ? "encender" : "apagar", m);
    return ok;
}

/* La medida, por piezas cortas. Las llamadas al sistema corren con las interrupciones cerradas (D165): aquí NO se
 * duerme (un «hlt» con las interrupciones cerradas no despierta nunca: así se colgó el 745 G3 en la primera prueba de
 * la D637, con relogio_dormir_ms dentro de la llamada). Quien espera entre muestras es el programa («acel2d gcn
 * medir»), fuera del kernel; cada pieza de carga dura como mucho EN_CARGA_MS con el tic parado.
 * Revisión: la pieza era de 250 ms pero en el 745 G3 duraba 31: acel_prazo recorta en sesión todo plazo a
 * PRAZO_SESION_MS (30 ms, D244), y 250 ms sin el tic es demasiado de todos modos. Ahora la pieza es de 25 ms (por debajo
 * del recorte, a propósito), el programa encadena muchas y aquí se juntan EN_CARGA_POR_LINEA en cada línea del
 * registro (una cada 100 ms, como estaba pensado). */
#define EN_CARGA_MS 25u
#define EN_CARGA_POR_LINEA 4u
static uint32_t ac_n, ac_des, ac_ent, ac_us;   /* las piezas de carga que aún no tienen su línea */
static bool ac_piso;
static bool en_muestra(const char *que, bool carga, bool com_piso)
{
    bool ok = true;
    char c[120];
    c[0] = 0;
    if (!carga || ac_piso != com_piso) ac_n = ac_des = ac_ent = ac_us = 0;   /* otra fase: lo de la anterior no se mezcla */
    if (carga) {
        if (!gcn_gfx_carga_pronta()) {
            klog("[GCN-SMU] medida: sin la carga del GFX (hace falta kconfig gfx_gcn=triangulo y que el triangulo salga BIEN)\n");
            return false;
        }
        uint32_t des = 0, ent = 0;
        ac_piso = com_piso;
        if (com_piso) gcn_smu_carga_3d(true);
        uint64_t t0 = tsc();
        ok = gcn_gfx_carga(EN_CARGA_MS, &des, &ent);
        ac_us += us_desde(t0);
        ac_des += des;
        ac_ent += ent;
        if (ok && ++ac_n < EN_CARGA_POR_LINEA) {
            if (com_piso) gcn_smu_carga_3d(false);
            return true;
        }
        snformatar(c, sizeof c, "; %u dibujos en %u entregas y %u ms (%u dibujos/s)%s", ac_des, ac_ent, ac_us / 1000u,
                   ac_us ? (uint32_t)((uint64_t)ac_des * 1000000u / ac_us) : 0u, ok ? "" : ": LA CARGA FALLO");
        ac_n = ac_des = ac_ent = ac_us = 0;
    }
    en_foto_t f;
    en_foto(&f, smu.tocado);
    if (carga && com_piso) gcn_smu_carga_3d(false);
    klog("[GCN-SMU] medida, %s: SCLK nivel %u (%u MHz), VDDGFX %u mV, actividad grafica %u %%%s, temperatura %d,%d C%s\n", que, f.nivel,
         en_khz(f.nivel) / 1000u, SMU8_MV_VID(f.vid), f.ativ, f.ativ_ok ? "" : " (sin leer)", f.temp_mc / 1000,
         (f.temp_mc % 1000 + 1000) % 1000 / 100, c);
    return ok;
}

/* «acel2d gcn …» (INFO_ACEL2D_CTL 60-69; solo el administrador). Con las interrupciones cerradas, como toda llamada. */
bool gcn_energia_op(int op)
{
    if (!smu_da_familia() || !mmio || !programado) { klog("[GCN-SMU] energia: solo en Carrizo/Stoney con el 2D gcnsdma en marcha\n"); return false; }
    /* Una orden cada vez (no se duerme aquí dentro, pero por si acaso). */
    static bool ocupado;
    if (ocupado) { klog("[GCN-SMU] energia: hay otra orden «acel2d gcn» en marcha\n"); return false; }
    ocupado = true;
    en_ler_tabela();
    bool r = false;
    switch (op) {
    case 0: en_estado_log("a mano"); r = true; break;
    case 1: r = en_muestra("reposo", false, false); break;
    case 8: r = en_muestra("triangulo en bucle, el SMU decide solo", true, false); break;
    case 9: r = en_muestra("triangulo en bucle, con el suelo de la SCLK al maximo", true, true); break;
    case 2: r = en_cg(true); break;
    case 3: r = en_cg(false); break;
    case 4: r = en_multimedia(true); break;
    case 5: r = en_multimedia(false); break;
    case 6: { bool a = en_multimedia(true), b = en_cg(true); en_estado_log("ahorro encendido a mano"); r = a && b; break; }
    case 7: { bool a = en_cg(false), b = en_multimedia(false); en_estado_log("ahorro apagado a mano"); r = a && b; break; }
    }
    ocupado = false;
    return r;
}

/* Al arrancar: la tabla (solo lee) si el SMU es nuestro y, con smu_gcn=ahorro, UVD/VCE fuera y el «clock gating». */
static void en_iniciar(void)
{
    if (!smu_da_familia() || !mmio || kconf_valor(KC_SMU_GCN) < 2) return;
    en_ler_tabela();
    if (kconf_valor(KC_SMU_GCN) != 5) return;
    klog("[GCN-SMU] ahorro (D637, kconfig smu_gcn=ahorro): DPM de la SCLK libre, UVD y VCE apagados y «clock gating» del GFX\n");
    (void)en_multimedia(true);
    if (gcn_gfx_ativo()) (void)en_cg(true);
    else klog("[GPU3D] gcn: sin el anillo GFX no hay «clock gating» nuestro (el RLC sigue parado, como lo deja la BIOS)\n");
    en_estado_log("al arrancar con ahorro");
}

/* Para gpu_energia.c (INFO_GPU_ENERGIA: el administrador de tareas, infopc): lo que se sabe sin driver ATOM. */
bool gcn_energia_resumo(uint32_t *nivel, uint32_t *niveis, uint32_t khz[8], uint32_t *mv, int *temp_mc, uint32_t *modo,
                        char *texto, int nt)
{
    if (!smu_da_familia() || !mmio || !programado || kconf_valor(KC_SMU_GCN) < 2 || smu.mudo) return false;
    en_foto_t f;
    en_foto(&f, false);
    *nivel = f.nivel;
    *niveis = en_sclk_n;
    for (uint32_t i = 0; i < SMU8_NIVEIS; i++) khz[i] = i < en_sclk_n ? en_sclk_khz[i] : 0u;
    *mv = SMU8_MV_VID(f.vid);
    *temp_mc = f.temp_mc;
    *modo = smu_modo == SMU8_MODO_LIVRE ? 4u : 3u;
    snformatar(texto, (size_t)nt, "%s por el SMU: SCLK nivel %u de %u%s%s%s", fam->nome, f.nivel, smu.nivel_max,
               smu_modo == SMU8_MODO_LIVRE ? ", DPM libre" : ", fija", gcn_gfx_cg_ligado() ? ", relojes del GFX con gating" : "",
               !f.perfil2 ? ", UVD/VCE apagados" : ", UVD/VCE ENCENDIDOS");
    return true;
}

static void r3_detalle(const char *fase)
{
    if (gart_ligada || gart_volcados || gart_retornos) gv_detalle(fase);
    if (gfx_tentado) gcn_gfx_detalle(fase);
    if (smu_da_familia() && mmio && kconf_valor(KC_SMU_GCN) != 1)
        klog("[GCN-SMU] detalle (%s): modo %s, nivel de SCLK ahora %u (al arrancar %u, maximo %u), %u mensajes%s%s\n", fase,
             smu_modo == SMU8_MODO_LIVRE ? "libre" : smu_modo == SMU8_MODO_DPM ? "dpm" : smu_modo == SMU8_MODO_ALTO ? "alto" : "sin tocar",
             SMU8_NIVEL_ATUAL(smu8_ler_ind(&smu_io, SMU8_IX_PERFIL)), smu.nivel_antes, smu.nivel_max, smu.mensagens,
             smu.tocado ? ", subida" : "", smu.mudo ? ", EL SMU NO CONTESTA" : "");
    if (gov_tarefa)
        klog("[GCN-SMU] gobernador del 2D (%s): %s, suelo %s, %u subidas, %u bajadas, %u fallos\n", fase, gov_ligado ? "en marcha" : "parado",
             gov_alto ? "al maximo" : "a 0", gov_subidas, gov_descidas, gov_falhas);
}

static void en_soltar(void);
static void smu_restaurar(void)
{
    gov_parar();   /* D629: primero el gobernador, que no mande nada mientras se deshace */
    en_soltar();   /* D637: UVD y VCE encendidos otra vez si se apagaron */
    if (!smu.tocado) return;
    char m[96];
    smu_t0 = tsc();
    if (!smu8_restaurar(&smu_io, &smu, m, sizeof m)) klog("[GCN-SMU] al soltar: %s\n", m);
}

/* Revisión de velocidad: dónde se va el tiempo, medido en la zona de paso (aún no la usa nadie): lo que cuesta
 * escribir el anillo, leer el puntero, una valla sola, el ancho de banda del motor con una COPY y un CONSTANT_FILL
 * grandes, y un rectángulo de 44 filas copiado fila a fila, en una subventana y en 22 franjas de 2 filas (la forma de
 * la medida de la capa común: bajado 2 filas y 4 columnas). El envío es lo que la CPU tarda en escribir los paquetes;
 * el total, hasta la valla. Lo que se copia no importa: la autoprueba común viene después.
 * Segunda prueba en el 745 G3: no salía ninguna línea porque la COPY de 2 MB pasaba del máximo de un paquete
 * (SDMA_MAX_BYTES = 2 MB - 32) y sdma_pkt_copiar devolvía 0 sin decir nada: ahora 1 MB y cada salida antes de tiempo
 * deja una línea. */
static bool medida_falha(const char *que)
{
    klog("[ACEL2D] gcnsdma: medida: se deja a medias en %s\n", que);
    return false;
}

/* Las 44 filas de la capa común (ancho de la pantalla menos 8) dentro de la zona de paso, en franjas de 2 filas. */
static bool medir_franjas(uint32_t base, uint32_t *ns_env, uint32_t *ns_tot, uint32_t *npac)
{
    r600_geo_t g = geo;
    g.mc_tela = base;
    g.filas_rascunho = 0;   /* nunca va por la zona de paso: dy != oy */
    uint32_t antes = est_pacotes;
    uint64_t t0 = tsc();
    if (!gcn_copiar_ret_janela(&g, &saida_j, 0, 100, 4, 102, larg - 8, 44)) return false;
    submeter();
    *ns_env = ns_desde(t0);
    if (!esperar_valla(250)) return false;
    *ns_tot = ns_desde(t0);
    *npac = est_pacotes - antes;
    return true;
}

static void medir_motor(const char *fase)
{
    uint32_t pitch = geo.pitch, filas = (uint32_t)geo.filas_rascunho;
    uint32_t n = (filas / 2u) * pitch;
    if (n > (1u << 20)) n = 1u << 20;   /* un solo paquete: SDMA_MAX_BYTES es 2 MB - 32 */
    n &= ~4095u;
    if (n < (64u << 10) || filas < 160) {
        klog("[ACEL2D] gcnsdma: medida: la zona de paso (%u filas) es pequena, no se mide\n", filas);
        return;
    }
    uint32_t base = geo.mc_rascunho, p[SDMA_PKT_JANELA_DW];
    uint64_t t0 = tsc();
    for (int i = 0; i < 16; i++) (void)ler_ctrl(CTRL_RPTR);
    uint32_t ns_rptr = ns_desde(t0) / 16u;
    t0 = tsc();
    for (int i = 0; i < 16; i++) (void)rd(SDMA_STATUS_REG);
    uint32_t ns_reg = ns_desde(t0) / 16u;
    if (!reservar(64)) { medida_falha("la reserva del anillo"); return; }
    t0 = tsc();
    for (int i = 0; i < 64; i++) emitir(SDMA_NOP);
    uint32_t ns_pal = ns_desde(t0) / 64u;
    if (!esperar_valla(250)) { medida_falha("la primera valla"); return; }
    /* Una valla con el motor parado: la ida y vuelta (puntero de escritura, el motor lee el anillo, escribe la valla
     * por el MC y la CPU la ve por el HDP), la media de 8. */
    t0 = tsc();
    for (int i = 0; i < 8; i++)
        if (!esperar_valla(250)) { medida_falha("la valla sola"); return; }
    uint32_t ns_valla = ns_desde(t0) / 8u;
    /* La misma valla, por partes (tercera prueba en el 745 G3: 10,6 us): cuánto tarda el motor en leer el anillo
     * (el registro del puntero de lectura llega al de escritura, 0,4 us por lectura) y cuándo la ve la CPU en la
     * página de control (vaciado del HDP y lectura sin caché, ~1,5 us por vuelta del sondeo). */
    uint32_t pv[SDMA_PKT_VALLA_DW], ns_lido = 0, ns_visto = 0, voltas_v = 0;
    seq++;
    if (!pacote(pv, sdma_pkt_valla(pv, mc64(mc_ctrl + CTRL_VALLA * 4), seq))) { medida_falha("la valla por partes"); return; }
    while (wptr & (SDMA_ALINHA_DW - 1)) emitir(SDMA_NOP);
    hdp_vaciar();
    t0 = tsc();
    wr(SDMA_RB_WPTR, wptr << 2);
    acel_prazo_t pz;
    acel_prazo(&pz, 5);   /* si el registro no llega (otra cuenta), 0 y se sigue con la valla */
    while (((rd(SDMA_RB_RPTR) >> 2) & (RING_DW - 1)) != wptr)
        if (acel_prazo_esgotado(&pz)) break;
    ns_lido = ((rd(SDMA_RB_RPTR) >> 2) & (RING_DW - 1)) == wptr ? ns_desde(t0) : 0;
    acel_prazo(&pz, 250);
    while (ler_ctrl(CTRL_VALLA) != seq) {
        voltas_v++;
        if (acel_prazo_esgotado(&pz)) { medida_falha("la valla por partes (valla)"); return; }
    }
    ns_visto = ns_desde(t0);
    pendente = false;
    t0 = tsc();
    if (!pacote(p, sdma_pkt_copiar(p, mc64(base + n), mc64(base), n)) || !esperar_valla(250)) { medida_falha("la COPY grande"); return; }
    uint32_t ns_copia = ns_desde(t0);
    uint32_t ns_encher = 0;
    if (usar_encher) {
        t0 = tsc();
        if (!pacote(p, sdma_pkt_encher(p, mc64(base + n), 0x00336699u, n)) || !esperar_valla(250)) {
            medida_falha("el CONSTANT_FILL grande");
            return;
        }
        ns_encher = ns_desde(t0);
    }
    klog("[ACEL2D] gcnsdma: medida (%s): anillo %s, %u ns por palabra escrita; leer el puntero en memoria %u ns, un registro %u "
         "ns; valla sola %u ns (por partes: el motor lee el anillo en %u ns, la CPU ve la valla en %u ns tras %u vueltas "
         "del sondeo); COPY de %u KB en %u us (%u MB/s); CONSTANT_FILL de %u KB en %u us (%u MB/s)\n",
         fase, anel_wc ? "WC" : "UC", ns_pal, ns_rptr, ns_reg, ns_valla, ns_lido, ns_visto, voltas_v, n >> 10, ns_copia / 1000u, mbs(n, ns_copia),
         usar_encher ? n >> 10 : 0, ns_encher / 1000u, mbs(n, ns_encher));
    /* 44 filas como las de la medida de la capa común (ancho de la pantalla menos 8), de las filas 0-43 a las 48-91. */
    uint32_t fila = (uint32_t)(larg - 8) * 4u, nf = 44, bytes = fila * nf;
    t0 = tsc();
    for (uint32_t j = 0; j < nf; j++)
        if (!pacote(p, sdma_pkt_copiar(p, mc64(base + (48 + j) * pitch), mc64(base + j * pitch), fila))) {
            medida_falha("las 44 filas");
            return;
        }
    submeter();
    uint32_t ns_env_f = ns_desde(t0);
    if (!esperar_valla(250)) { medida_falha("las 44 filas"); return; }
    uint32_t ns_fil = ns_desde(t0);
    uint32_t ns_env_j = 0, ns_jan = 0, ns_env_b = 0, ns_band = 0, npac = 0;
    if (usar_janela) {
        t0 = tsc();
        if (!pacote(p, sdma_pkt_copiar_janela(p, !e_vi(), mc64(base), 0, 48, pitch / 4u, mc64(base), 0, 0, pitch / 4u,
                                             larg - 8, (int)nf))) {
            medida_falha("la subventana");
            return;
        }
        submeter();
        ns_env_j = ns_desde(t0);
        if (!esperar_valla(250)) { medida_falha("la subventana"); return; }
        ns_jan = ns_desde(t0);
        if (!medir_franjas(base, &ns_env_b, &ns_band, &npac)) { medida_falha("las franjas"); return; }
    }
    klog("[ACEL2D] gcnsdma: medida (%s): %u filas de %u bytes, una COPY por fila: envio %u us, total %u us (%u MB/s); una "
         "subventana: %s envio %u us, total %u us (%u MB/s); bajadas 2 filas, %u franjas: envio %u us, total %u us (%u MB/s)\n",
         fase, nf, fila, ns_env_f / 1000u, ns_fil / 1000u, mbs(bytes, ns_fil), usar_janela ? "" : "(sin subventana)",
         ns_env_j / 1000u, ns_jan / 1000u, mbs(bytes, ns_jan), npac, ns_env_b / 1000u, ns_band / 1000u, mbs(bytes, ns_band));
}

/* D625 (fallo 2 en el 745 G3: con smu_gcn=libre la SCLK seguía en el nivel 0 «justo tras la medida»): esa medida dura
 * unos pocos ms y el SMU decide por periodos de actividad, así que no decía si sube con carga. Aquí, solo en modo libre:
 * 300 ms de COPY de 1 MB seguidas (cada una esperada) mirando el nivel tras cada una, y 300 ms en reposo mirándolo cada
 * ms; después lo mismo con el suelo de la SCLK al máximo (lo que hará el 3D, gcn_smu_carga_3d) y otra vez a 0. Una línea
 * [GCN-SMU] con lo visto; todo con plazo. */
static uint32_t smu_nivel(void) { return SMU8_NIVEL_ATUAL(smu8_ler_ind(&smu_io, SMU8_IX_PERFIL)); }

static void smu_ver_reposo(uint32_t ms, uint32_t *nivel_fim, uint32_t *ms_baixar)
{
    uint64_t t0 = tsc();
    uint32_t n0 = smu_nivel();
    *ms_baixar = 0;
    acel_prazo_t pz;
    acel_prazo(&pz, ms);
    while (!acel_prazo_esgotado(&pz)) {
        uint32_t n = smu_nivel();
        if (n < n0 && !*ms_baixar) *ms_baixar = us_desde(t0) / 1000u + 1u;
        n0 = n;
        uint64_t t1 = tsc();
        while (us_desde(t1) < 1000u && !acel_prazo_esgotado(&pz)) __asm__ volatile("pause");
    }
    *nivel_fim = smu_nivel();
}

/* D629: la actividad de los gráficos que ve el SMU durante la carga (GetAverageGraphicsActivity cada ~50 ms, sin línea
 * en el registro): si con el SDMA a tope sigue en 0, el SMU no cuenta el SDMA y nunca subirá solo con el 2D. */
static uint32_t ativ_max, ativ_soma, ativ_n, ativ_falhas;
static void ativ_zerar(void) { ativ_max = ativ_soma = ativ_n = ativ_falhas = 0; }
static void ativ_amostra(void)
{
    uint32_t a = 0;
    if (smu.mudo) return;
    if (!smu8_atividade(&smu_io, &smu, &a)) { ativ_falhas++; return; }
    if (a > 100u) a = 100u;   /* smu8_read_sensor lo recorta igual */
    ativ_soma += a; ativ_n++;
    if (a > ativ_max) ativ_max = a;
}

static bool smu_carga(uint32_t ms, uint32_t *copias, uint32_t *nmax, uint32_t *ms_subir, uint32_t *mbs_out)
{
    uint32_t pitch = geo.pitch, filas = (uint32_t)geo.filas_rascunho, p[SDMA_PKT_JANELA_DW];
    uint32_t n = (filas / 2u) * pitch;
    if (n > (1u << 20)) n = 1u << 20;
    n &= ~4095u;
    if (n < (64u << 10)) return false;
    uint32_t base = geo.mc_rascunho, n0 = smu_nivel();
    uint64_t t0 = tsc(), t_ativ = t0;
    *copias = 0; *nmax = n0; *ms_subir = 0;
    ativ_zerar();
    acel_prazo_t pz;
    acel_prazo(&pz, ms);
    while (!acel_prazo_esgotado(&pz)) {
        if (!pacote(p, sdma_pkt_copiar(p, mc64(base + n), mc64(base), n)) || !esperar_valla(250)) return false;
        (*copias)++;
        uint32_t v = smu_nivel();
        if (v > *nmax) { *nmax = v; if (!*ms_subir) *ms_subir = us_desde(t0) / 1000u + 1u; }
        if (us_desde(t_ativ) >= 50000u) { ativ_amostra(); t_ativ = tsc(); }
    }
    uint32_t us = us_desde(t0);
    *mbs_out = us ? (uint32_t)(((uint64_t)*copias * n) / us) : 0;
    return true;
}

static void medir_dpm_carga(const char *que, bool com_piso)
{
    uint32_t c = 0, nmax = 0, ms_s = 0, mbs_c = 0, nfim = 0, ms_b = 0, n0 = smu_nivel();
    /* D629: la actividad en reposo antes de la carga, para comparar. */
    ativ_zerar();
    ativ_amostra();
    uint32_t a_rep = ativ_n ? ativ_soma : 0xFFFFFFFFu;
    if (!smu_carga(300, &c, &nmax, &ms_s, &mbs_c)) { klog("[GCN-SMU] carga sostenida: no se pudo (zona de paso pequena o valla perdida)\n"); return; }
    uint32_t a_max = ativ_max, a_med = ativ_n ? ativ_soma / ativ_n : 0, a_n = ativ_n, a_f = ativ_falhas;
    smu_ver_reposo(300, &nfim, &ms_b);
    klog("[GCN-SMU] carga sostenida (DPM libre, %s): %u COPY de 1 MB en 300 ms (%u MB/s), nivel de SCLK %u -> maximo %u (%s %u ms); "
         "en reposo 300 ms: nivel %u (%s %u ms); CG_FREQ_TRAN_VOTING_0 %x\n", que, c, mbs_c, n0, nmax,
         nmax > n0 ? "sube a los" : "NO SUBE en", nmax > n0 ? ms_s : 300u, nfim,
         ms_b ? "baja a los" : "sin bajar en", ms_b ? ms_b : 300u, smu8_ler_ind(&smu_io, SMU8_IX_VOTACAO));
    klog("[GCN-SMU] actividad grafica que ve el SMU (GetAverageGraphicsActivity, %s): en reposo %u %%, con el SDMA a tope media %u %% y "
         "maximo %u %% (%u muestras, %u sin respuesta valida)%s\n", que, a_rep == 0xFFFFFFFFu ? 0u : a_rep, a_med, a_max, a_n, a_f,
         !a_n ? ": el SMU no da la actividad" : a_max < 5u ? ": EL SMU NO VE EL SDMA COMO CARGA (no subira solo con el 2D)" : "");
    if (!com_piso) return;
    /* El suelo que pondrá el 3D (smu8_piso): si el SMU no sube solo, así sube y baja igual. */
    char m[96];
    if (!smu8_piso(&smu_io, &smu, smu.nivel_max, m, sizeof m)) { klog("[GCN-SMU] suelo al maximo: %s\n", m); return; }
    bool ok = smu_carga(100, &c, &nmax, &ms_s, &mbs_c);
    if (!smu8_piso(&smu_io, &smu, 0, m, sizeof m)) klog("[GCN-SMU] suelo otra vez a 0: %s\n", m);
    smu_ver_reposo(300, &nfim, &ms_b);
    klog("[GCN-SMU] con el suelo al maximo (lo del 3D): %s%u COPY en 100 ms (%u MB/s), nivel maximo %u; suelo a 0 y 300 ms en "
         "reposo: nivel %u (%s %u ms)\n", ok ? "" : "(a medias) ", c, mbs_c, nmax, nfim, ms_b ? "baja a los" : "sin bajar en",
         ms_b ? ms_b : 300u);
}

/* La ventana del anillo, en WC (entrada 1 de la PAT, la de wc.c) o en UC; cada una se mapea una sola vez. */
static bool mapear_anel(uint32_t fis, bool wc)
{
    if (wc) {
        if (!anel_wc_map || anel_wc_fis != fis) {
            anel_wc_fis = fis;
            anel_wc_map = (volatile uint32_t *)janela_mapear_tipo(fis, RING_BYTES, PG_PWT);
        }
        ring = anel_wc_map;
    } else {
        if (!anel_uc_map || anel_uc_fis != fis) {
            anel_uc_fis = fis;
            anel_uc_map = (volatile uint32_t *)janela_mapear_tipo(fis, RING_BYTES, PG_PCD | PG_PWT);
        }
        ring = anel_uc_map;
    }
    anel_wc = wc && ring;
    return ring != NULL;
}

static bool g_iniciar(const pci_disp_t *d, int geracao, const acel_tela_t *t, char *m, int nm)
{
    programado = false;
    usar_encher = false;
    usar_janela = false;
    rptr_registro = false;
    bus_apagado = false;
    anel_wc = false;
    crtc_tela = -1;
    est_t_envio = est_t_espera = est_b_copia = est_b_encher = 0;
    est_copias = est_enchimentos = est_pacotes = est_leituras = est_esperas = 0;
    disp = *d;
    gart_cabe = false;
    en_pci_modelo = d->modelo;
    modelo = d->fabricante == 0x1002 ? gcn_modelo(d->modelo) : NULL;
    fam = modelo ? gcn_sdma_do_modelo(d->modelo) : NULL;
    if (!modelo || modelo->gen != geracao || !fam) {
        snformatar(m, (size_t)nm, "el modelo %04x no esta en la lista exacta del SDMA de GCN 1.1-1.2: no se toca", d->modelo);
        return false;
    }
    klog("[ACEL2D] gcnsdma: %s (%04x), %s, %s, DCE %u, SDMA v%u; pantalla %x, pitch %u, %ux%u, %u KB del VBE/GOP\n",
         fam->nome, d->modelo, gcn_nome_geracao(modelo->gen), fam->apu ? "APU (memoria robada)" : "dedicada", fam->dce,
         fam->ip_sdma, t->fb_fisico, t->pitch, t->larg, t->alt, t->memoria >> 10);
    /* D608: interruptor propio (kconfig sdma_gcn=no, mkimagem.py --sin-sdma-gcn). Nada se ha tocado aún. */
    if (kconf_cab(CAB_ACEL_OPC) & CAB_ACEL_SIN_SDMA_GCN) {
        snformatar(m, (size_t)nm, "SDMA de GCN 1.1-1.2 apagado en las opciones (kconfig sdma_gcn=no)");
        return false;
    }

    /* 1. El microcódigo, antes de tocar nada de la tarjeta. */
    uint32_t nfw = 0;
    const uint8_t *bfw = firmware_ramdisk(fam->fw, &nfw, m, nm);
    if (!bfw) return false;
    char mf[96];
    if (!gcn_fw_analisar(bfw, nfw, fam->ip_sdma, &fw, mf, sizeof mf)) {
        snformatar(m, (size_t)nm, "%s no vale: %s", fam->fw, mf);
        return false;
    }
    bool conhecido = gcn_fw_conhecido(fam->fw, nfw, fw.crc32);
    klog("[ACEL2D] gcnsdma: microcodigo /lib/firmware/%s: %u bytes, cabecera %u.%u, IP %u.%u, version %u (funciones %u), "
         "%u bytes de codigo desde %u, CRC-32 %x (%s)\n", fam->fw, nfw, fw.cab_maior, fw.cab_menor, fw.ip_maior, fw.ip_menor,
         fw.versao, fw.versao_funcoes, fw.ucode_bytes, fw.ucode_desloc, fw.crc32,
         conhecido ? "el de linux-firmware 20241110" : "DISTINTO del de linux-firmware 20241110");
    if (!conhecido) {
        snformatar(m, (size_t)nm, "%s no es el de linux-firmware 20241110 (CRC-32 %x): no se carga", fam->fw, fw.crc32);
        return false;
    }

    /* 2. Los BAR: la pantalla en el BAR 0 y el MMIO en el BAR 5, los dos por debajo de 4 GB. */
    uint32_t b0, b5;
    uint32_t bar0 = bar_mem(d, 0x10, &b0), bar5 = bar_mem(d, BAR_MMIO, &b5);
    klog("[ACEL2D] gcnsdma: BAR0 %x (alto %x), BAR2 %x (alto %x), BAR5 %x\n", b0, pci_le32(d, 0x14), pci_le32(d, 0x18),
         pci_le32(d, 0x1C), b5);
    if (!bar0) { snformatar(m, (size_t)nm, "el BAR 0 no es memoria por debajo de 4 GB (%x)", b0); return false; }
    if (!bar5) { snformatar(m, (size_t)nm, "el BAR 5 no es MMIO por debajo de 4 GB (%x)", b5); return false; }
    if (t->fb_fisico < bar0) { snformatar(m, (size_t)nm, "la pantalla (%x) no esta en el BAR 0 (%x)", t->fb_fisico, bar0); return false; }
    uint32_t desloc = t->fb_fisico - bar0;
    if (t->pitch & 3 || t->pitch < (uint32_t)t->larg * 4) { snformatar(m, (size_t)nm, "pitch %u no vale para %u pixeles", t->pitch, t->larg); return false; }
    if (!mmio || mmio_fis != bar5) {
        mmio_fis = bar5;
        mmio = (volatile uint8_t *)janela_mapear_tipo(mmio_fis, MMIO_TAM, PG_PCD | PG_PWT);
    }
    if (!mmio) { snformatar(m, (size_t)nm, "sin ventana para el MMIO"); return false; }
    uint32_t memreg = rd(CONFIG_MEMSIZE);
    if (memreg == 0xFFFFFFFFu) { snformatar(m, (size_t)nm, "el MMIO no responde (CONFIG_MEMSIZE %x)", memreg); return false; }

    /* 3. Memoria: la apertura de la CPU en el MC, la VRAM y, en las APU, dónde está la memoria robada (solo log). */
    uint32_t hdp = rd(HDP_NONSURFACE_BASE), fbloc = rd(MC_VM_FB_LOCATION), vm0 = rd(VM_CONTEXT0_CNTL);
    uint32_t tlb = rd(MC_VM_MX_L1_TLB_CNTL), srst = rd(SRBM_SOFT_RESET), fboff = rd(MC_VM_FB_OFFSET);
    uint64_t mc_tela = ((uint64_t)hdp << 8) + desloc;
    uint64_t vram_ini = (uint64_t)(fbloc & 0xFFFFu) << 24, vram_fim = ((uint64_t)(fbloc >> 16) << 24) | 0xFFFFFFu;
    uint64_t memsize = gcn_memsize_bytes(memreg);
    acel2d_vram_real(memsize, fam->apu ? "CONFIG_MEMSIZE (robada)" : "CONFIG_MEMSIZE");
    klog("[ACEL2D] gcnsdma: CONFIG_MEMSIZE %u MB, HDP_NONSURFACE_BASE %x, MC_VM_FB_LOCATION %x (VRAM %x:%x-%x:%x), "
         "MC_VM_FB_OFFSET %x (%s %x:%x), VM_CONTEXT0_CNTL %x, L1_TLB_CNTL %x, SRBM_SOFT_RESET %x\n", memreg, hdp, fbloc,
         (uint32_t)(vram_ini >> 32), (uint32_t)vram_ini, (uint32_t)(vram_fim >> 32), (uint32_t)vram_fim, fboff,
         fam->apu ? "memoria robada en la RAM" : "sin uso en una dedicada:", (uint32_t)(((uint64_t)fboff << 22) >> 32),
         (uint32_t)((uint64_t)fboff << 22), vm0, tlb, srst);
    klog("[ACEL2D] gcnsdma: apertura del sistema del MC %x-%x (por defecto %x), en paginas de 4 KB\n",
         rd(MC_VM_SYS_APER_BAIXO), rd(MC_VM_SYS_APER_ALTO), rd(MC_VM_SYS_APER_PADRAO));
    if (mc_tela >> 40) { snformatar(m, (size_t)nm, "la pantalla en el MC pasa de 40 bits (HDP %x)", hdp); return false; }
    vram_ini_mc = vram_ini; vram_fim_mc = vram_fim; rob_fboff = fam->apu ? fboff : 0;

    /* 4. El controlador de pantalla que muestra el framebuffer del VBE/GOP. */
    int ctrl_ok = -1;
    for (int c = 0; c < modelo->crtcs && c < GCN_SDMA_MAX_CRTC; c++) {
        uint32_t o = gcn_sdma_crtc_desloc(fam->dce, c);
        if (o == 0xFFFFFFFFu) break;
        gcn_crtc_t e = { rd(CRTC_CONTROL + o), rd(GRPH_ENABLE + o), rd(GRPH_CONTROL + o), rd(GRPH_SUPERFICIE + o),
                         rd(GRPH_SUPERFICIE_HI + o), rd(GRPH_PITCH + o), rd(GRPH_OFF_X + o), rd(GRPH_OFF_Y + o) };
        if (!(e.crtc_control & 1) && !(e.grph_enable & 1) && c >= 2) continue;
        klog("[ACEL2D] gcnsdma: controlador %d %s, GRPH %s, control %x, superficie %x (alta %x), pitch %u, desplazamiento "
             "%u,%u, fin %ux%u, orden de colores %x\n", c + 1, e.crtc_control & 1 ? "encendido" : "apagado",
             e.grph_enable & 1 ? "activo" : "apagado", e.grph_control, e.superficie, e.superficie_alta, e.pitch, e.off_x,
             e.off_y, rd(GRPH_X_END + o), rd(GRPH_Y_END + o), rd(GRPH_SWAP_CONTROL + o));
        if (ctrl_ok < 0 && gcn_sdma_crtc_mostra(&e, mc_tela, t->pitch / 4)) ctrl_ok = c;
    }
    if (ctrl_ok < 0) {
        snformatar(m, (size_t)nm, "ningun controlador muestra la pantalla del VBE/GOP (32 bits, lineal, pitch %u, MC %x:%x)",
                   t->pitch / 4, (uint32_t)(mc_tela >> 32), (uint32_t)mc_tela);
        return false;
    }
    crtc_tela = ctrl_ok;

    /* 5. Lo que va a tocar el SDMA, detrás de la pantalla y de la zona de prueba (como la D360). */
    uint32_t zona_fim = t->pitch * (uint32_t)(t->alt + ACEL2D_ZONA_A);
    uint32_t area_off = (zona_fim + 0xFFFFu) & ~0xFFFFu;
    uint32_t fixo = area_off + RING_BYTES + CTRL_BYTES + t->pitch;
    uint32_t mem = t->memoria;
    if (memsize >= (16u << 20) && memsize < mem) mem = (uint32_t)memsize;
    /* Revisión: por UEFI (sin bloque VBE) t->memoria es solo la pantalla; la memoria de la tarjeta la da CONFIG_MEMSIZE,
     * con 1 MB de margen al final (la zona reservada de la VBIOS/SMU). Por BIOS se sigue fiando solo del VBE (D360). */
    if (t->memoria <= t->pitch * (uint32_t)t->alt && memsize >= (16u << 20)) {
        uint64_t m64 = memsize - (1u << 20);
        mem = m64 > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)m64;
        klog("[ACEL2D] gcnsdma: sin memoria del VBE (UEFI): se usa CONFIG_MEMSIZE menos 1 MB (%u KB) y como mucho 64 MB "
             "del BAR 0\n", mem >> 10);
    }
    uint32_t lim = desloc < LIMITE_BAR0 ? LIMITE_BAR0 - desloc : 0;
    if (mem > lim) mem = lim;
    int filas = mem > fixo ? (int)((mem - fixo) / t->pitch) : 0;
    if (filas > t->alt) filas = t->alt;
    if (filas < MIN_FILAS_PASO) {
        snformatar(m, (size_t)nm, "no cabe el anillo y la zona de paso en la memoria del VBE/GOP (%u KB)", mem >> 10);
        return false;
    }
    uint32_t total = fixo + (uint32_t)filas * t->pitch;
    /* D618: la tabla de la GART (128 KB) y la página por defecto de la apertura, detrás de la zona de paso, alineadas a
     * 64 KB; si no caben, el 2D sigue igual y el volcado dice por qué. Solo en las APU VI (las que la usan). */
    gart_rel = (total + 0xFFFFu) & ~0xFFFFu;
    gart_cabe = e_vi() && fam->apu && gart_rel + GART_BYTES <= mem && mc_tela + gart_rel + GART_BYTES - 1 <= vram_fim &&
                (mc_tela >> 32) == ((mc_tela + gart_rel + GART_BYTES - 1) >> 32);
    uint32_t fim_zona = gart_cabe ? gart_rel + GART_BYTES : total;
    /* D618 r3c: la zona del GFX detrás (solo Carrizo, que es el microcódigo que se lleva). */
    gfx_rel = (fim_zona + 0xFFFFu) & ~0xFFFFu;
    gfx_cabe = gart_cabe && fam->fam == GCN_FAM_CARRIZO && gfx_rel + GCN_GFX_BYTES <= mem &&
               mc_tela + gfx_rel + GCN_GFX_BYTES - 1 <= vram_fim && (mc_tela >> 32) == ((mc_tela + gfx_rel + GCN_GFX_BYTES - 1) >> 32);
    if (gfx_cabe) fim_zona = gfx_rel + GCN_GFX_BYTES;
    if (mc_tela < vram_ini || mc_tela + total - 1 > vram_fim) {
        snformatar(m, (size_t)nm, "la zona del SDMA (MC %x:%x, %u KB) no cae en la VRAM (MC_VM_FB_LOCATION %x)",
                   (uint32_t)(mc_tela >> 32), (uint32_t)mc_tela, total >> 10, fbloc);
        return false;
    }
    if ((mc_tela >> 32) != ((mc_tela + total - 1) >> 32)) {
        snformatar(m, (size_t)nm, "la zona del SDMA cruza un limite de 4 GB del MC (%x:%x)", (uint32_t)(mc_tela >> 32),
                   (uint32_t)mc_tela);
        return false;
    }
    /* D638: lo que queda detrás, para el 3D (si cabe; si no, m3d_bytes 0 y el 3D dice que no). */
    m3d_bytes = 0;
    if (gfx_cabe) {
        uint64_t fim = mem, lim_v = vram_fim - mc_tela + 1u;
        if (fim > lim_v) fim = lim_v;
        m3d_rel = (gfx_rel + GCN_GFX_BYTES + 0xFFFFFu) & ~0xFFFFFu;
        if (fim > (uint64_t)m3d_rel + M3D_MIN) {
            uint32_t b = (uint32_t)(fim - m3d_rel) & ~0xFFFFFu;
            if (b > M3D_MAX) b = M3D_MAX;
            if ((mc_tela >> 32) == ((mc_tela + m3d_rel + b - 1u) >> 32)) m3d_bytes = b;
        }
        m3d_mc = mc_tela + m3d_rel;
        m3d_bar = t->fb_fisico + m3d_rel;
    }
    /* D677: la zona grande, detrás de la del 3D y hasta CONFIG_MEMSIZE menos M3DX_MARGEM, solo en las APU (la CPU la ve por
     * la RAM) y solo si su dirección física no toca RAM libre del E820 (si las cuentas no cuadraran, se escribiría en la RAM
     * del sistema: entonces no hay zona grande). */
    m3dx_bytes = 0; m3dx_mc = m3dx_fis = 0; m3d_memsize = memsize;
    if (m3d_bytes && rob_fboff && memsize > (uint64_t)M3DX_MARGEM) {
        uint64_t rel = ((uint64_t)m3d_rel + m3d_bytes + 0xFFFFFu) & ~(uint64_t)0xFFFFFu;
        /* revisión: CONFIG_MEMSIZE cuenta desde el principio de la VRAM (vram_ini), no desde la pantalla (mc_tela): si el GOP
         * pone la pantalla más adelante, el final se contaría tantos bytes de más y se comería el margen */
        uint64_t fim_mc = vram_ini + memsize - M3DX_MARGEM;
        uint64_t fim = fim_mc > mc_tela ? fim_mc - mc_tela : 0, lim_v = vram_fim - mc_tela + 1u;
        if (fim > lim_v) fim = lim_v;
        if (fim > rel + M3DX_MIN) {
            uint64_t b = (fim - rel) & ~(uint64_t)0xFFFFFu;
            if (b > 0x7FF00000u) b = 0x7FF00000u;
            uint64_t mc = mc_tela + rel, fis = ((uint64_t)rob_fboff << 22) + (mc - vram_ini);
            if ((mc >> 32) != ((mc + b - 1u) >> 32))
                klog("[GPU3D] gcn: 3d: la zona grande cruzaria un limite de 4 GB del MC: no se usa\n");
            else if (memfisica_sobre_ram(fis, fis + b))
                klog("[GPU3D] gcn: 3d: la zona grande (fisica %x:%x, %u MB) toca RAM libre del E820: no se usa\n", (uint32_t)(fis >> 32), (uint32_t)fis,
                     (uint32_t)(b >> 20));
            else { m3dx_mc = mc; m3dx_fis = fis; m3dx_bytes = (uint32_t)b; }
        }
    }
    alto = (uint8_t)(mc_tela >> 32);
    uint32_t mc_lo = (uint32_t)mc_tela;
    for (int c = 0; c < modelo->crtcs && c < GCN_SDMA_MAX_CRTC; c++) {
        uint32_t o = gcn_sdma_crtc_desloc(fam->dce, c);
        if (o == 0xFFFFFFFFu) break;
        uint32_t cc = rd(CUR_CONTROL + o);
        uint64_t cs = ((uint64_t)(rd(CUR_SUPERFICIE_HI + o) & 0xFFu) << 32) | (rd(CUR_SUPERFICIE + o) & 0xFFFFF000u);
        if ((cc & 1) && cs + 0x4000u > mc_tela + t->pitch * (uint32_t)t->alt && cs < mc_tela + fim_zona) {
            snformatar(m, (size_t)nm, "el cursor por hardware del controlador %d esta donde iria el anillo", c + 1);
            return false;
        }
        if ((cc & 1) && m3d_bytes && cs + 0x4000u > mc_tela + m3d_rel && cs < mc_tela + m3d_rel + m3d_bytes) {
            klog("[GPU3D] gcn: 3d: el cursor por hardware del controlador %d esta en la memoria del 3D: no se usa\n", c + 1);
            m3d_bytes = 0;
            m3dx_bytes = 0;
        }
        if ((cc & 1) && m3dx_bytes && cs + 0x4000u > m3dx_mc && cs < m3dx_mc + m3dx_bytes) {
            klog("[GPU3D] gcn: 3d: el cursor por hardware del controlador %d esta en la zona grande del 3D: no se usa\n", c + 1);
            m3dx_bytes = 0;
        }
        /* revisión (D677): la superficie que muestra otro controlador encendido (otra pantalla que dejó el firmware) tampoco
         * puede caer en la zona grande; se cuenta pitch x (Y_END + 1) a 4 bytes por píxel, por lo alto */
        if (m3dx_bytes && (rd(CRTC_CONTROL + o) & 1) && (rd(GRPH_ENABLE + o) & 1)) {
            uint64_t gs = ((uint64_t)(rd(GRPH_SUPERFICIE_HI + o) & 0xFFu) << 32) | (rd(GRPH_SUPERFICIE + o) & 0xFFFFFF00u);
            uint64_t gt = (uint64_t)(rd(GRPH_PITCH + o) & 0x7FFFu) * 4u * ((rd(GRPH_Y_END + o) & 0x7FFFu) + 1u);
            if (gs + gt > m3dx_mc && gs < m3dx_mc + m3dx_bytes) {
                klog("[GPU3D] gcn: 3d: la superficie del controlador %d (MC %x:%x) esta en la zona grande del 3D: no se usa\n", c + 1,
                     (uint32_t)(gs >> 32), (uint32_t)gs);
                m3dx_bytes = 0;
            }
        }
    }

    /* 6. El estado del SDMA 0 (solo leyendo). */
    uint32_t rb = rd(SDMA_RB_CNTL), f32 = rd(SDMA_F32_CNTL), st2 = rd(SRBM_STATUS2);
    klog("[ACEL2D] gcnsdma: SDMA 0 antes: F32_CNTL %x (%s), RB_CNTL %x, IB_CNTL %x, CNTL %x, STATUS %x, CHICKEN_BITS %x, "
         "CLK_CTRL %x, POWER_CNTL %x, TILING_CONFIG %x, SRBM_STATUS %x, SRBM_STATUS2 %x%s%x\n", f32,
         f32 & SDMA_F32_HALT ? "parado" : "en marcha", rb, rd(SDMA_IB_CNTL), rd(SDMA_CNTL), rd(SDMA_STATUS_REG),
         rd(SDMA_CHICKEN_BITS), rd(SDMA_CLK_CTRL), rd(SDMA_POWER_CNTL), rd(SDMA_TILING_CONFIG), rd(SRBM_STATUS), st2,
         e_vi() ? ", VERSION " : ", ", e_vi() ? rd(SDMA_VERSION) : 0u);
    if (f32 == 0xFFFFFFFFu || rb == 0xFFFFFFFFu) {
        snformatar(m, (size_t)nm, "el SDMA no responde (F32_CNTL %x, RB_CNTL %x): apagado por energia?", f32, rb);
        return false;
    }
    if (vm0 & 1) {
        snformatar(m, (size_t)nm, "la memoria virtual de la GPU esta encendida (VM_CONTEXT0_CNTL %x): no se arriesga", vm0);
        return false;
    }
    if (srst & SOFT_RESET_SDMA) {
        snformatar(m, (size_t)nm, "el SDMA esta retenido en reinicio (SRBM_SOFT_RESET %x): no se toca", srst);
        return false;
    }
    if (rb & RB_ENABLE) { snformatar(m, (size_t)nm, "el anillo del SDMA ya esta encendido (RB_CNTL %x): no se toca", rb); return false; }
    if (st2 & SRBM2_SDMA_OCUPADO) { snformatar(m, (size_t)nm, "el SDMA esta ocupado (SRBM_STATUS2 %x)", st2); return false; }

    /* 7. El bus maestro: apagado en las dedicadas (todo es VRAM, como la D360); en las APU se deja como estaba (si
     * estaba apagado y la prueba del anillo falla, se enciende y se repite: después del paso 13). */
    uint32_t cmd = pci_le32(d, 0x04);
    if (!fam->apu && (!(cmd & 0x02) || (cmd & 0x04))) {
        pci_escreve32(d, 0x04, ((cmd & 0xFFFFu) | 0x02) & ~0x04u);
        bus_apagado = true;
        klog("[ACEL2D] gcnsdma: registro de ordenes del PCI %x -> %x (memoria encendida, bus maestro apagado)\n",
             cmd & 0xFFFFu, pci_le32(d, 0x04) & 0xFFFFu);
    } else if (fam->apu) {
        klog("[ACEL2D] gcnsdma: APU: registro de ordenes del PCI %x sin cambiar (el bus maestro se deja como estaba)\n",
             cmd & 0xFFFFu);
    }

    /* 8. Las ventanas de la CPU: el anillo (en WC si la PAT lo da: la CPU solo escribe en él) y, sin caché, la página
     * de control y la fila del color (la CPU lee lo que escribe el motor). */
    uint32_t fis = t->fb_fisico + area_off, tam = CTRL_BYTES + t->pitch;
    if (!area || area_fis != fis + RING_BYTES || area_tam != tam) {
        area_fis = fis + RING_BYTES; area_tam = tam;
        area = (volatile uint32_t *)janela_mapear_tipo(area_fis, tam, PG_PCD | PG_PWT);
    }
    if (!area || !mapear_anel(fis, wc_ativo() && wc_via()[0] == 'P')) {
        snformatar(m, (size_t)nm, "sin ventana para el anillo");
        return false;
    }
    ctrl = area;
    linha_cor = ctrl + CTRL_BYTES / 4;
    mc_ring = mc_lo + area_off;
    mc_ctrl = mc_ring + RING_BYTES;
    mc_linha_cor = mc_ctrl + CTRL_BYTES;
    geo.mc_tela = mc_lo;
    geo.pitch = t->pitch;
    geo.mc_rascunho = mc_linha_cor + t->pitch;
    geo.filas_rascunho = filas;
    larg = t->larg;
    alt_util = t->alt + ACEL2D_ZONA_A;
    limpar_area();
    rob_bar_rasc = t->fb_fisico + (geo.mc_rascunho - mc_lo);
    if (gart_cabe) {
        gart_tab_fis = t->fb_fisico + gart_rel;
        gart_tab_mc = mc_tela + gart_rel;
        static uint32_t gart_map_fis;
        if (!gart_tab || gart_map_fis != gart_tab_fis) {
            gart_map_fis = gart_tab_fis;
            gart_tab = (volatile uint32_t *)janela_mapear_tipo(gart_tab_fis, GART_BYTES, PG_PCD | PG_PWT);
        }
        if (!gart_tab) gart_cabe = false;
    }
    if (gfx_cabe) {
        gfx_mc = mc_tela + gfx_rel;
        static uint32_t gfx_map_fis;
        if (!gfx_zona || gfx_map_fis != t->fb_fisico + gfx_rel) {
            gfx_map_fis = t->fb_fisico + gfx_rel;
            gfx_zona = (volatile uint32_t *)janela_mapear_tipo(gfx_map_fis, GCN_GFX_BYTES, PG_PCD | PG_PWT);
        }
        if (!gfx_zona) gfx_cabe = false;
    }
    klog("[ACEL2D] gcnsdma: controlador %d, pantalla en el MC %x:%x, anillo en %x, zona de paso de %d filas en %x (%u KB)%s%x\n",
         ctrl_ok + 1, alto, mc_lo, mc_ring, filas, geo.mc_rascunho, total >> 10,
         gart_cabe ? "; tabla de la GART (D618) en " : "; sin sitio para la tabla de la GART", gart_cabe ? (uint32_t)gart_tab_mc : 0u);

    /* 9. Guardar lo que se va a cambiar y parar el motor (sdma_v3_0_enable(false) / cik_sdma_enable(false)). */
    o_rb_cntl = rb; o_f32 = f32; o_rb_base = rd(SDMA_RB_BASE); o_rb_base_hi = rd(SDMA_RB_BASE_HI);
    o_rptr_hi = rd(SDMA_RB_RPTR_ADDR_HI); o_rptr_lo = rd(SDMA_RB_RPTR_ADDR_LO); o_ib_cntl = rd(SDMA_IB_CNTL);
    o_cntl = rd(SDMA_CNTL); o_chicken = rd(SDMA_CHICKEN_BITS); o_sem2 = rd(SDMA_SEM_WAIT_FAIL);
    o_sem1 = e_vi() ? 0 : rd(SDMA_SEM_INCOMPLETE);
    o_doorbell = e_vi() ? rd(SDMA_DOORBELL) : 0; o_poll = e_vi() ? rd(SDMA_RB_WPTR_POLL_CNTL) : 0;
    o_srbm = rd(SRBM_GFX_CNTL);
    wr(SRBM_GFX_CNTL, o_srbm & ~0x7FFu);
    o_vaddr = rd(SDMA_VIRTUAL_ADDR); o_ape1 = rd(SDMA_APE1_CNTL);
    wr(SRBM_GFX_CNTL, o_srbm);
    programado = true;
    pendente = false;
    wptr = 0;
    wr(SDMA_CNTL, o_cntl & ~SDMA_CNTL_CTXSW);
    parar_motor();

    /* 10. Cargar el microcódigo (cik_sdma_load_microcode, sdma_v3_0_load_microcode de Linux 4.13). */
    uint64_t t0 = tsc();
    const uint8_t *u = bfw + fw.ucode_desloc;
    uint32_t palavras = fw.ucode_bytes / 4;
    wr(SDMA_UCODE_ADDR, 0);
    for (uint32_t i = 0; i < palavras; i++)
        wr(SDMA_UCODE_DATA, u[i * 4] | (uint32_t)u[i * 4 + 1] << 8 | (uint32_t)u[i * 4 + 2] << 16 | (uint32_t)u[i * 4 + 3] << 24);
    wr(SDMA_UCODE_ADDR, fw.versao);
    klog("[ACEL2D] gcnsdma: microcodigo cargado en el SDMA 0: %u palabras en %u us, UCODE_ADDR = %u (version)\n", palavras,
         us_desde(t0), fw.versao);

    /* 11. Valores «golden» del SDMA (sdma_v3_0_init_golden_registers): CHICKEN_BITS en Tonga, Fiji y Carrizo; el bit 8
     * de IB_CNTL en todas las VI. CLK_CTRL y POWER_CNTL no se tocan (relojes y energía como los dejó la BIOS). */
    uint32_t ib = e_vi() ? (rd(SDMA_IB_CNTL) & ~(fam->dourado_cz || fam->fam == GCN_FAM_STONEY ? 0x100u : 0x800F0111u)) | 0x100u : 0;
    if (e_vi() && fam->fam != GCN_FAM_STONEY) wr(SDMA_CHICKEN_BITS, (o_chicken & ~0xFC910007u) | 0x00810007u);

    ligar_anel(ib);
    int r = provar_motor(m, nm);
    /* Revisión: en una APU con el bus maestro apagado por el firmware, si el motor no llega ni a la primera escritura,
     * se enciende (pci_set_master, como amdgpu_device_init) y se repite una vez. Al soltar, la capa común lo deja como
     * estaba. */
    if (r == 1 && fam->apu && !(cmd & 0x04)) {
        klog("[ACEL2D] gcnsdma: APU con el bus maestro apagado y la prueba del anillo fallida: se enciende (pci_set_master) "
             "y se repite\n");
        parar_motor();
        acel_prazo_t pp;
        acel_prazo(&pp, 50);
        while (rd(SRBM_STATUS2) & SRBM2_SDMA_OCUPADO)
            if (acel_prazo_esgotado(&pp)) { diagnostico("el SDMA sigue ocupado antes de repetir"); break; }
        pci_escreve32(d, 0x04, (cmd & 0xFFFFu) | 0x06u);
        klog("[ACEL2D] gcnsdma: registro de ordenes del PCI %x -> %x\n", cmd & 0xFFFFu, pci_le32(d, 0x04) & 0xFFFFu);
        limpar_area();
        ligar_anel(ib);
        r = provar_motor(m, nm);
    }
    /* Revisión de velocidad: con el anillo en WC y las pruebas fallidas, una vez más con el anillo sin caché, como
     * antes de la revisión. */
    if (r && anel_wc) {
        klog("[ACEL2D] gcnsdma: el anillo en WC no pasa las pruebas (%s): se repite con el anillo sin cache (UC)\n", m);
        parar_motor();
        acel_prazo_t pp;
        acel_prazo(&pp, 50);
        while (rd(SRBM_STATUS2) & SRBM2_SDMA_OCUPADO)
            if (acel_prazo_esgotado(&pp)) { diagnostico("el SDMA sigue ocupado antes de repetir"); break; }
        if (!mapear_anel(fis, false)) { snformatar(m, (size_t)nm, "sin ventana para el anillo"); return false; }
        limpar_area();
        ligar_anel(ib);
        r = provar_motor(m, nm);
    }
    if (r) {
        klog("[ACEL2D] gcnsdma: el SDMA no pasa sus pruebas (%s): se para y copia la CPU\n", m);
        return false;
    }
    medir_motor("relojes de la BIOS");
    medir_robada();
    if (smu_subir()) {
        medir_motor(smu_modo == SMU8_MODO_LIVRE ? "DPM de la SCLK libre" : "SCLK alta por el SMU");
        if (smu_modo == SMU8_MODO_LIVRE) {
            klog("[GCN-SMU] nivel de SCLK justo tras la medida: %u (la medida dura pocos ms: lo que vale es la carga sostenida); "
                 "CG_FREQ_TRAN_VOTING_0 %x (amdgpu: %x)\n", SMU8_NIVEL_ATUAL(smu8_ler_ind(&smu_io, SMU8_IX_PERFIL)),
                 smu8_ler_ind(&smu_io, SMU8_IX_VOTACAO), SMU8_VOTACAO_AMDGPU);
            medir_dpm_carga(rd(GCN_RLC_CNTL_B) & 1u ? "RLC en marcha (BIOS)" : "RLC parado, como lo deja la BIOS", true);
        }
    }
    gfx_iniciar();
    gov_iniciar();   /* D629: tras las medidas, que mueven el suelo a mano */
    en_iniciar();    /* D637: la tabla de la SCLK y, con smu_gcn=ahorro, UVD/VCE fuera y el «clock gating» del GFX */
    est_t_envio = est_t_espera = est_b_copia = est_b_encher = 0;
    est_copias = est_enchimentos = est_pacotes = est_leituras = est_esperas = 0;
    klog("[ACEL2D] gcnsdma: SDMA 0 en marcha (escribir, valla, relleno, copia%s; anillo %s); la autoprueba comun decide\n",
         usar_janela ? " y subventana" : "", anel_wc ? "WC" : "UC");
    return true;
}

const acel_driver_t acel_gcn_sdma = {
    "gcnsdma", ACEL2D_RADEON, g_iniciar, g_copiar, g_preencher, g_esperar, NULL, g_desligar,
    true,    /* la zona de prueba va debajo de la pantalla visible */
    4096,    /* menos de 64x64 píxeles lo hace la CPU (como en GCN 1.0; sin medida en hardware) */
    true,    /* el SDMA sigue copiando tras copiar() */
    g_detalle,
    false,   /* solo 32 bits */
    &gcn_volcado,   /* D618: volcado y vuelta por la GART (solo APU VI; la capa lo prueba antes de usarlo) */
    false,   /* sin pantalla por encima de 4 GB (driver de 32 bits) */
};
