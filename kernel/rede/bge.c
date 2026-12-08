// SPDX-License-Identifier: GPL-3.0-only
/* bge.c - driver de la Ethernet Broadcom NetXtreme BCM5762
 * (PCI 14e4:1687), la del HP EliteBook 745 G3 (APU AMD PRO A8-8600B), D611.
 *
 * Probado en el HP 745 G3 (ASIC 5762 B0, chip id 05762100) el 2026-12-03: 1000 Mb/s,
 * DHCP y tráfico sin errores; el mantenedor lo da por bueno. Esa revisión se enciende
 * sola al arrancar; otra revisión de la 5762 (sin probar) queda experimental: el
 * arranque solo la DETECTA (sin escribir nada) y se enciende con «ifconfig eth0
 * experimental», como el r8169 con sus revisiones no confirmadas (D091).
 *
 * Código propio (D611): los registros, las secuencias y las erratas son los de
 * la familia NetXtreme/57xx; se comprobaron, solo como referencia y sin copiar
 * código, con el tg3 de Linux y el bge(4) de FreeBSD (licencias incompatibles
 * con la GPLv3 del proyecto). La lógica pura está en bge_logica.h, probada en
 * el anfitrión (h608).
 *
 * Cómo funciona:
 *   - la tarjeta tiene su propio firmware de arranque (en la NVRAM): tras el
 *     reinicio del núcleo, el driver espera a que niegue la palabra mágica del
 *     buzón 0x0B50 de la SRAM. No hace falta firmware externo;
 *   - el APE (procesador de gestión: DASH/NC-SI de los equipos «PRO») puede
 *     estar en marcha: con él se usan sus cerrojos (GRC para el reinicio, PHY
 *     para el MDIO, MEM para los eventos), se le dice que el driver arranca y
 *     el MAC le deja su canal (bits APE de MAC_MODE y B2HRX/HTX2B de GRC_MODE);
 *   - envío: un anillo de 512 descriptores de 16 bytes en la memoria del PC;
 *     el driver avanza el productor en su buzón y la tarjeta publica su
 *     consumidor en el bloque de estado;
 *   - recepción: el anillo estándar (512 descriptores de 32 bytes) con 128
 *     búferes de 1536 bytes; cada trama vuelve por el anillo de retorno (1024)
 *     con el número del búfer en el campo opaco, y el productor del retorno
 *     llega en el bloque de estado (32 bytes) que escribe la tarjeta;
 *   - sin interrupciones en esta primera versión (el 745 G3 no tiene línea
 *     INTx asignada, IRQ 255): la tarea de la red consulta el anillo a cada tic;
 *   - el PHY (integrado, 10/100/1000) por MDIO (MI_COM); el enlace se mira
 *     cada segundo y, al cambiar, se reprograma el MAC (GMII/MII y dúplex).
 *
 * Cuidado con el hardware real: esperas medidas con el TSC (nunca vueltas
 * ciegas) y todas con un límite, DMA solo por debajo de 4 GB (D008), sin
 * «relaxed ordering» ni «no snoop», lectura PCIe máxima de 2048 bytes (errata
 * de placas AMD con la 5762), el reloj del MAC forzado (errata de la 5762 a
 * 100 Mb/s), y todo lo útil para diagnosticar en el klog ([BGE]) y en «ifconfig». */
#include "rede.h"
#include "console.h"
#include "cpu.h"
#include "info_hardware.h"
#include "memoria.h"
#include "paginacao.h"
#include "portas.h"
#include "relogio.h"
#include "texto.h"
#include "bge_logica.h"

#define N_RXBUF      128            /* búferes de recepción (en el anillo de 512) */
#define N_TXBUF      64             /* búferes de envío; como mucho N_TXBUF - 1 en vuelo */
#define PASO         2048           /* distancia entre búferes */
#define REGS_BYTES   0x8000         /* BAR 0: hasta 0x7FFF (NVRAM en 0x7020) */
#define APE_BYTES    0x9000         /* BAR 2: hasta los cerrojos en 0x8420 */
#define PHY_DIR      1              /* dirección MDIO del PHY de la 5762 */
#define MAX_REINICIOS 3
#define LOG_MAX      8

static volatile uint8_t *regs, *ape;
static uint32_t bar_fis, bar2_fis;
static pci_disp_t pci_bge;
static const bge_modelo_t *mod;
static uint8_t revisao;
static uint32_t chip_id;
static char rev_txt[4];
static bool ligada;

static bool ape_mapeado, ape_ativo;     /* BAR 2 mapeado; firmware del APE listo */
static uint32_t ape_versao, ape_recursos;
static bool asf;                        /* firmware ASF (gestión antigua) según la SRAM */
static uint32_t sram_cfg;

static uint8_t cap_pcie, cap_pm;
static uint16_t devctl_bios, lnkctl_bios;

static uint32_t fis_estado, fis_tx_anel, fis_std_anel, fis_ret_anel, fis_rxbuf, fis_txbuf;
static volatile uint32_t *estado, *tx_anel, *std_anel, *ret_anel;
static uint8_t *rx_buf, *tx_buf;
static uint32_t tx_prod, tx_cons, std_prod, ret_cons;

static bge_enlace_t enlace;
static uint32_t proximo_sondeo, ligada_em;
static bool avisou_sem_enlace;
static uint32_t tx_cons_visto, tx_parado_desde;
static bool pendente;                   /* algo roto: reiniciar en la próxima vuelta */
static uint32_t reinicios;
static bool sb_por_registro;            /* el bloque de estado no se actualiza: índices por registro */
static uint32_t sb_ultimo, sb_parado_desde;

static uint16_t phy_id1, phy_id2;
static uint32_t mdio_seguidas;          /* sondeos del enlace seguidos sin respuesta del MDIO */
static uint32_t grc_ape_bios;           /* bits del canal del APE en GRC_MODE antes del primer reinicio */
static const char *origem_mac = "-";
static uint8_t mac_atual[6];
static uint8_t mac_bios[6];
static uint32_t us_reinicio, us_firmware;
static bool firmware_ok;

static struct {
    uint32_t rx_bien, tx_bien, tx_cheia;
    uint32_t rx_erro, rx_tamano, rx_otro, rx_indice;
    uint32_t mdio_falhas, ape_falhas, registrados, erros_dma, tx_parado;
    uint32_t ultimo_erro_rx;
} diag;

static inline uint32_t le(uint32_t r) { return *(volatile uint32_t *)(regs + r); }
static inline void escreve(uint32_t r, uint32_t v) { *(volatile uint32_t *)(regs + r) = v; }
static inline uint32_t ape_le(uint32_t r) { return *(volatile uint32_t *)(ape + r); }
static inline void ape_escreve(uint32_t r, uint32_t v) { *(volatile uint32_t *)(ape + r) = v; }

/* ------------------------------------------------------------ tiempo */

static inline uint64_t tsc(void)
{
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (uint64_t)hi << 32 | lo;
}

static uint32_t tsc_mhz(void) { return (hw_tsc_khz() + 999) / 1000; }   /* redondeado hacia arriba: espera de más */

static void esperar_us(uint32_t us)
{
    uint32_t mhz = tsc_mhz();
    if (!mhz) { while (us--) porta_pausa(); return; }
    uint64_t fim = tsc() + (uint64_t)mhz * us;
    while (tsc() < fim) __asm__ volatile("pause");
}

static uint32_t us_desde(uint64_t t0)
{
    uint32_t mhz = tsc_mhz();
    return mhz ? (uint32_t)((tsc() - t0) / mhz) : 0;
}

/* Espera a que (registro & mascara) == valor, como mucho «us» microsegundos de
 * reloj. Devuelve si lo consiguió; en *ultimo, lo último leído. */
static bool esperar_reg(uint32_t r, uint32_t mascara, uint32_t valor, uint32_t us, uint32_t *ultimo)
{
    uint32_t mhz = tsc_mhz();
    uint64_t fim = mhz ? tsc() + (uint64_t)mhz * us : 0;
    uint32_t voltas = us / 10 + 1, v;
    for (;;) {
        v = le(r);
        if ((v & mascara) == valor) break;
        if (mhz ? tsc() >= fim : voltas-- == 0) { if (ultimo) *ultimo = v; return false; }
        esperar_us(10);
    }
    if (ultimo) *ultimo = v;
    return true;
}

/* ------------------------------------------------------------ SRAM interna */

/* Por la ventana del espacio de configuración (vale aunque el BAR no responda). */
static uint32_t sram_le(uint32_t desp)
{
    pci_escreve32(&pci_bge, BGE_PCI_MEMWIN_BASE, desp);
    uint32_t v = pci_le32(&pci_bge, BGE_PCI_MEMWIN_DATA);
    pci_escreve32(&pci_bge, BGE_PCI_MEMWIN_BASE, 0);
    return v;
}

static void sram_escreve(uint32_t desp, uint32_t v)
{
    pci_escreve32(&pci_bge, BGE_PCI_MEMWIN_BASE, desp);
    pci_escreve32(&pci_bge, BGE_PCI_MEMWIN_DATA, v);
    pci_escreve32(&pci_bge, BGE_PCI_MEMWIN_BASE, 0);
}

/* ------------------------------------------------------------ APE */

/* Cerrojo del APE (si su firmware está en marcha): como mucho 10 ms. Sin él no
 * se toca lo que comparte (el PHY): mejor perder una lectura que pisarse. */
static bool ape_travar(int cerrojo)
{
    if (!ape_ativo) return true;
    uint32_t bit = bge_ape_bit(pci_bge.funcao, cerrojo), desp = 4u * (uint32_t)cerrojo;
    ape_escreve(BGE_APE_LOCK_REQ + desp, bit);
    uint32_t mhz = tsc_mhz(), v = 0, voltas = 1000;
    uint64_t fim = mhz ? tsc() + (uint64_t)mhz * 10000 : 0;
    for (;;) {
        v = ape_le(BGE_APE_LOCK_GRANT + desp);
        if (v == bit) return true;
        if (mhz ? tsc() >= fim : voltas-- == 0) break;
        esperar_us(10);
    }
    ape_escreve(BGE_APE_LOCK_GRANT + desp, bit);   /* retira la petición */
    if (diag.ape_falhas++ < 4)
        klog("[BGE] APE: el cerrojo %d no llega en 10 ms (concedido %08x, pedido %08x)\n", cerrojo, v, bit);
    return false;
}

static void ape_soltar(int cerrojo)
{
    if (!ape_ativo) return;
    ape_escreve(BGE_APE_LOCK_GRANT + 4u * (uint32_t)cerrojo, bge_ape_bit(pci_bge.funcao, cerrojo));
}

/* Firmware del APE: firma «APE!» en su memoria compartida y el bit de listo. */
static void ape_ler_estado(void)
{
    ape_ativo = false;
    if (!ape_mapeado) return;
    uint32_t sig = ape_le(BGE_APE_SEG_SIG), st = ape_le(BGE_APE_FW_STATUS);
    ape_versao = ape_le(BGE_APE_FW_VERSION);
    ape_recursos = ape_le(BGE_APE_FW_FEATURES);
    ape_ativo = sig == BGE_APE_SEG_MAGIC && (st & BGE_APE_FW_READY);
    klog("[BGE] APE: firma %08x, estado %08x -> %s; firmware %s v%u.%u.%u.%u (recursos %08x)\n", sig, st,
         ape_ativo ? "en marcha (se usan sus cerrojos)" : sig == BGE_APE_SEG_MAGIC ? "con firma pero no listo" : "sin firmware",
         (ape_recursos & BGE_APE_FEAT_NCSI) ? "NC-SI" : (ape_recursos & BGE_APE_FEAT_DASH) ? "DASH" : "desconocido",
         ape_versao >> 24, (ape_versao >> 16) & 0xFF, (ape_versao >> 8) & 0xFF, ape_versao & 0xFF, ape_recursos);
}

/* Al empezar: que no quede ningún cerrojo nuestro de una vez anterior. */
static void ape_soltar_todos(void)
{
    if (!ape_mapeado) return;
    for (int c = BGE_APE_LOCK_PHY0; c <= BGE_APE_LOCK_GPIO; c++)
        ape_escreve(BGE_APE_LOCK_GRANT + 4u * (uint32_t)c, bge_ape_bit(pci_bge.funcao, c));
}

/* Evento para el APE: espera (20 ms) a que haya atendido el anterior. */
static void ape_evento(uint32_t evento)
{
    if (!ape_ativo) return;
    uint32_t mhz = tsc_mhz(), voltas = 200;
    uint64_t fim = mhz ? tsc() + (uint64_t)mhz * 20000 : 0;
    for (;;) {
        if (ape_travar(BGE_APE_LOCK_MEM)) {
            if (!(ape_le(BGE_APE_EVENT_STATUS) & BGE_APE_EVT_PENDING)) {
                ape_escreve(BGE_APE_EVENT_STATUS, evento | BGE_APE_EVT_PENDING);
                ape_soltar(BGE_APE_LOCK_MEM);
                ape_escreve(BGE_APE_EVENT, 1);
                return;
            }
            ape_soltar(BGE_APE_LOCK_MEM);
        }
        if (mhz ? tsc() >= fim : voltas-- == 0) break;
        esperar_us(100);
    }
    klog("[BGE] APE: el evento %08x no se pudo mandar (el anterior sigue pendiente)\n", evento);
}

/* Que el APE sepa que el driver del sistema arranca (sin latido: no se manda). */
static void ape_driver_arranca(void)
{
    if (!ape_ativo) return;
    uint32_t n = ape_le(BGE_APE_HOST_SEG_SIG) == BGE_APE_HOST_MAGIC ? ape_le(BGE_APE_HOST_INIT_COUNT) + 1 : 0;
    ape_escreve(BGE_APE_HOST_INIT_COUNT, n);
    ape_escreve(BGE_APE_HOST_SEG_SIG, BGE_APE_HOST_MAGIC);
    ape_escreve(BGE_APE_HOST_SEG_LEN, 0x20);
    ape_escreve(BGE_APE_HOST_DRIVER_ID, 0x53470100u);   /* «SG» 1.0: el SaguiOS */
    ape_escreve(BGE_APE_HOST_BEHAVIOR, BGE_APE_BEHAV_NO_PHYLOCK);
    ape_escreve(BGE_APE_HOST_HEARTBEAT_MS, 0);          /* sin latido */
    ape_escreve(BGE_APE_HOST_DRVR_STATE, BGE_APE_DRVR_START);
    ape_evento(BGE_APE_EVT_START | BGE_APE_EVT_DRIVER | BGE_APE_EVT_STATE_CHNGE);
    klog("[BGE] APE: avisado del arranque del driver (arranque %u)\n", n);
}

/* ------------------------------------------------------------ PHY por MDIO */

static bool mdio_le(uint32_t reg, uint16_t *valor)
{
    *valor = 0;
    if (!ape_travar(bge_ape_cerrojo_phy(pci_bge.funcao))) return false;
    escreve(BGE_MAC_MI_COM, (uint32_t)PHY_DIR << 21 | (reg & 0x1F) << 16 | BGE_MICOM_READ | BGE_MICOM_BUSY);
    uint32_t v;
    bool ok = esperar_reg(BGE_MAC_MI_COM, BGE_MICOM_BUSY, 0, 50000, &v);
    if (ok) { esperar_us(5); v = le(BGE_MAC_MI_COM); }
    ape_soltar(bge_ape_cerrojo_phy(pci_bge.funcao));
    if (!ok || (v & BGE_MICOM_READ_FAILED)) {
        if (diag.mdio_falhas++ < 4)
            klog("[BGE] MDIO: lectura del registro %u del PHY %s (MI_COM %08x)\n", reg, ok ? "fallida" : "sin respuesta en 50 ms", v);
        return false;
    }
    *valor = (uint16_t)v;
    return true;
}

static uint16_t mdio_lv(uint32_t reg) { uint16_t v; return mdio_le(reg, &v) ? v : 0xFFFF; }

static bool mdio_escreve(uint32_t reg, uint16_t valor)
{
    if (!ape_travar(bge_ape_cerrojo_phy(pci_bge.funcao))) return false;
    escreve(BGE_MAC_MI_COM, (uint32_t)PHY_DIR << 21 | (reg & 0x1F) << 16 | BGE_MICOM_WRITE | BGE_MICOM_BUSY | valor);
    uint32_t v;
    bool ok = esperar_reg(BGE_MAC_MI_COM, BGE_MICOM_BUSY, 0, 50000, &v);
    if (ok) { esperar_us(5); (void)le(BGE_MAC_MI_COM); }
    ape_soltar(bge_ape_cerrojo_phy(pci_bge.funcao));
    if (!ok && diag.mdio_falhas++ < 4)
        klog("[BGE] MDIO: escritura del registro %u del PHY sin respuesta en 50 ms (MI_COM %08x)\n", reg, v);
    return ok;
}

/* Anunciar 10/100/1000 y autonegociar. Sin reiniciar el PHY (BMCR_RESET): su
 * puesta a punto (DSP) la hace el firmware de la tarjeta tras el reinicio. */
static void phy_autonegociar(void)
{
    mdio_escreve(BGE_MII_ANAR, bge_anar());
    uint16_t gtcr;
    if (mdio_le(BGE_MII_GTCR, &gtcr)) mdio_escreve(BGE_MII_GTCR, bge_gtcr(gtcr));
    /* AUTOEN + RESTART y nada más: quita también el apagado y el aislamiento */
    mdio_escreve(BGE_MII_BMCR, BGE_BMCR_AUTOEN | BGE_BMCR_RESTART);
    enlace.enlace = false;
    enlace.velocidade = 0;
    proximo_sondeo = relogio_tiques() + TIQUES_POR_SEGUNDO / 2;
}

/* ------------------------------------------------------------ PCI y PCIe */

static uint8_t cap_procurar(const pci_disp_t *d, uint8_t id)
{
    if (!(pci_le32(d, 0x04) & (1u << 20))) return 0;   /* sin lista de capacidades */
    uint8_t c = (uint8_t)(pci_le32(d, 0x34) & 0xFC);
    for (int voltas = 0; c && voltas < 48; voltas++) {
        uint32_t cab = pci_le32(d, c);
        if ((cab & 0xFF) == id) return c;
        c = (uint8_t)((cab >> 8) & 0xFC);
    }
    return 0;
}

static uint16_t pcie_le16(uint8_t desp) { return (uint16_t)pci_le32(&pci_bge, (uint8_t)(cap_pcie + desp)); }

/* DevCtl sin «relaxed ordering» ni «no snoop», lectura máxima de 2048 bytes; los
 * bits de error de DevSta (16 altos, RW1C) se borran a la vez. */
static void pcie_ajustar(void)
{
    if (!cap_pcie) return;
    uint16_t v = bge_devctl(pcie_le16(0x08));
    pci_escreve32(&pci_bge, (uint8_t)(cap_pcie + 0x08), (uint32_t)v | 0x000Fu << 16);
}

/* D3 -> D0 si la BIOS dejó la tarjeta dormida (al despertar puede perder los BAR). */
static int despertar(const pci_disp_t *d)
{
    if (!cap_pm) return 0;
    uint32_t pmcsr = pci_le32(d, (uint8_t)(cap_pm + 4));
    int st = (int)(pmcsr & 3);
    if (st == 0) return 0;
    uint32_t bar0 = pci_le32(d, 0x10), bar1 = pci_le32(d, 0x14), bar2 = pci_le32(d, 0x18), bar3 = pci_le32(d, 0x1C);
    uint32_t cmd = pci_le32(d, 0x04);
    pci_escreve32(d, (uint8_t)(cap_pm + 4), pmcsr & ~(0x8003u));   /* D0, sin tocar el PME_Status (RW1C) */
    esperar_us(10 * 1000);                                            /* D3hot -> D0: 10 ms */
    if (pci_le32(d, 0x10) != bar0) {
        pci_escreve32(d, 0x10, bar0); pci_escreve32(d, 0x14, bar1);
        pci_escreve32(d, 0x18, bar2); pci_escreve32(d, 0x1C, bar3);
    }
    pci_escreve32(d, 0x04, cmd & 0xFFFF);
    return st;
}

/* ------------------------------------------------------------ reinicio del núcleo */

/* El reinicio del núcleo (GRC_MISC_CFG) con lo que piden la familia y la 5762:
 * cerrojo de la NVRAM y GRC del APE, el enlace PCIe sin reentrenar, el estado
 * PCI restaurado y la espera (como mucho 1 s) al firmware de arranque. */
static bool reiniciar_nucleo(void)
{
    uint64_t t0 = tsc();
    uint32_t v;
    escreve(BGE_NVRAM_SWARB, BGE_SWARB_REQ_SET1);
    if (!esperar_reg(BGE_NVRAM_SWARB, BGE_SWARB_GNT1, BGE_SWARB_GNT1, 160000, &v))
        klog("[BGE] reinicio: la NVRAM sigue ocupada tras 160 ms (SWARB %08x); se reinicia igual\n", v);
    bool grc = ape_travar(BGE_APE_LOCK_GRC);
    uint32_t cmd = pci_le32(&pci_bge, 0x04) & 0xFFFF;

    escreve(BGE_GRC_FASTBOOT_PC, 0);
    memset((void *)fis_estado, 0, 64);
    escreve(BGE_GRC_MISC_CFG, BGE_MISCCFG_NO_PCIE_TRAIN);
    escreve(BGE_GRC_MISC_CFG, BGE_MISCCFG_NO_PCIE_TRAIN | BGE_MISCCFG_CORE_RESET);
    /* Los registros no responden durante el reinicio: solo el espacio de configuración. */
    esperar_us(120);
    (void)pci_le32(&pci_bge, 0x04);
    esperar_us(100 * 1000);
    uint32_t id = pci_le32(&pci_bge, 0x00);
    if ((id & 0xFFFF) != BGE_FABRICANTE) {
        klog("[BGE] reinicio: la tarjeta no vuelve (id PCI %08x tras 100 ms)\n", id);
        if (grc) ape_soltar(BGE_APE_LOCK_GRC);
        return false;
    }
    pcie_ajustar();
    pci_escreve32(&pci_bge, BGE_PCI_MISC_HOST_CTRL, bge_misc_host_ctrl(true));
    pci_escreve32(&pci_bge, BGE_PCI_PCISTATE, bge_pcistate(ape_mapeado));
    pci_escreve32(&pci_bge, 0x04, cmd);
    escreve(BGE_MEMARB_MODE, 2);   /* árbitro de memoria encendido */

    /* El firmware de arranque niega la palabra mágica al terminar. */
    uint64_t t1 = tsc();
    uint32_t mhz = tsc_mhz(), voltas = 100000;
    uint64_t fim = mhz ? t1 + (uint64_t)mhz * 1000000 : 0;
    firmware_ok = false;
    for (;;) {
        v = sram_le(BGE_SRAM_FW_MBOX);
        if (v == ~BGE_FW_MAGIC) { firmware_ok = true; break; }
        if (mhz ? tsc() >= fim : voltas-- == 0) break;
        esperar_us(10);
    }
    us_firmware = us_desde(t1);

    escreve(BGE_GRC_MODE, bge_grc_mode(le(BGE_GRC_MODE) | grc_ape_bios, false));
    escreve(BGE_MAC_MODE, ape_mapeado ? BGE_MACMODE_APE_TX | BGE_MACMODE_APE_RX : 0);
    esperar_us(40);
    if (grc) ape_soltar(BGE_APE_LOCK_GRC);

    escreve(BGE_MAC_MI_MODE, BGE_MIMODE_500KHZ);   /* MDIO a mano, sin sondeo automático */
    esperar_us(80);
    /* Errata de la 5762: el reloj del MAC forzado (si no, el envío se cuelga a 100 Mb/s). */
    escreve(BGE_CPMU_CLCK_ORIDE_EN, le(BGE_CPMU_CLCK_ORIDE_EN) | BGE_CPMU_MAC_ORIDE);

    sram_cfg = sram_le(BGE_SRAM_DATA_SIG) == BGE_FW_MAGIC ? sram_le(BGE_SRAM_DATA_CFG) : 0;
    asf = (sram_cfg & BGE_DATACFG_ASF) != 0;
    us_reinicio = us_desde(t0);
    klog("[BGE] reinicio del nucleo en %u us; firmware de arranque %s en %u us (buzon %08x); GRC_MODE %08x, "
         "cerrojo GRC del APE %s, ASF %s (cfg %08x)\n", us_reinicio, firmware_ok ? "listo" : "SIN RESPUESTA", us_firmware,
         v, le(BGE_GRC_MODE), !ape_ativo ? "no hace falta" : grc ? "tomado" : "NO CONSEGUIDO", asf ? "si" : "no", sram_cfg);
    return true;
}

/* ------------------------------------------------------------ programación */

static void rcb_sram(uint32_t rcb, uint32_t fisico, uint32_t maxlen_flags)
{
    sram_escreve(rcb + BGE_RCB_HOST_HI, 0);
    sram_escreve(rcb + BGE_RCB_HOST_LO, fisico);
    sram_escreve(rcb + BGE_RCB_MAXLEN_FLAGS, maxlen_flags);
}

static void programar_mac(void)
{
    uint32_t hi, lo;
    bge_mac_para_regs(mac_atual, &hi, &lo);
    for (uint32_t i = 0; i < 4; i++) {
        escreve(BGE_MAC_ADDR0_HI + 8 * i, hi);
        escreve(BGE_MAC_ADDR0_LO + 8 * i, lo);
    }
    escreve(BGE_MAC_TX_BACKOFF, bge_semilla_backoff(mac_atual));
}

/* Anillos en la memoria: todos los búferes de recepción en el anillo estándar. */
static void preparar_anillos(void)
{
    memset((void *)fis_tx_anel, 0, BGE_TX_ANEL * 16);
    memset((void *)fis_std_anel, 0, BGE_STD_ANEL * 32);
    memset((void *)fis_ret_anel, 0, BGE_RET_ANEL * 32);
    memset((void *)fis_estado, 0, 64);
    for (uint32_t i = 0; i < N_RXBUF; i++) bge_rxd_montar(std_anel + 8 * i, fis_rxbuf + i * PASO, i);
    std_prod = N_RXBUF;
    tx_prod = tx_cons = ret_cons = 0;
    tx_cons_visto = 0;
    tx_parado_desde = relogio_tiques();
    sb_ultimo = 0;
    sb_parado_desde = relogio_tiques();
    sb_por_registro = false;
    pendente = false;
    __asm__ volatile("" ::: "memory");
}

/* Ordena el encendido de un bloque y espera (20 ms) a que lo diga. */
static void ligar_bloco(uint32_t r, uint32_t valor, uint32_t bit, const char *nome)
{
    escreve(r, valor);
    uint32_t v;
    if (bit && !esperar_reg(r, bit, bit, 20000, &v)) klog("[BGE] %s no se enciende (%08x)\n", nome, v);
}

/* Para un bloque (bit de encendido a 0) y espera como mucho 20 ms. */
static bool parar_bloco(uint32_t r)
{
    escreve(r, le(r) & ~2u);
    uint32_t v;
    return esperar_reg(r, 2, 0, 20000, &v);
}

/* Antes del reinicio, los motores parados en el orden de la familia (lo que
 * hubiera dejado en marcha la BIOS, el PXE o una vez anterior del driver). El
 * canal del APE en MAC_MODE se conserva. */
static void parar_motores(void)
{
    static const uint32_t rx[] = { BGE_RCVBDI_MODE, BGE_RCVLPC_MODE, BGE_RCVDBDI_MODE, BGE_RCVDCC_MODE, BGE_RCVCC_MODE,
                                   BGE_SNDBDS_MODE, BGE_SNDBDI_MODE, BGE_SNDDATAI_MODE, BGE_RDMAC_MODE,
                                   BGE_SNDDATAC_MODE, BGE_SNDBDC_MODE };
    uint32_t falhas = 0, v;
    escreve(BGE_MAC_RX_MODE, le(BGE_MAC_RX_MODE) & ~(uint32_t)BGE_RXMODE_ENABLE);
    esperar_us(10);
    for (uint32_t i = 0; i < sizeof rx / sizeof rx[0]; i++) if (!parar_bloco(rx[i])) falhas |= 1u << i;
    escreve(BGE_MAC_MODE, le(BGE_MAC_MODE) & ~(uint32_t)BGE_MACMODE_TDE);
    esperar_us(40);
    escreve(BGE_MAC_TX_MODE, le(BGE_MAC_TX_MODE) & ~(uint32_t)BGE_TXMODE_ENABLE);
    if (!esperar_reg(BGE_MAC_TX_MODE, BGE_TXMODE_ENABLE, 0, 20000, &v)) falhas |= 1u << 12;
    if (!parar_bloco(BGE_HCC_MODE)) falhas |= 1u << 13;
    if (!parar_bloco(BGE_WDMAC_MODE)) falhas |= 1u << 14;
    escreve(BGE_FTQ_RESET, 0xFFFFFFFFu);
    escreve(BGE_FTQ_RESET, 0);
    if (falhas) klog("[BGE] parada antes del reinicio: bloques que no se paran %04x (se reinicia igual)\n", falhas);
}

/* Reinicio + toda la programación (el «reset_hw» de la familia, con lo de la 5762). */
static bool programar(void)
{
    escreve(BGE_MBOX_IRQ0, 1);   /* interrupciones de la tarjeta enmascaradas: se consulta a cada tic */
    pci_escreve32(&pci_bge, BGE_PCI_MISC_HOST_CTRL, bge_misc_host_ctrl(true));
    parar_motores();
    sram_escreve(BGE_SRAM_FW_MBOX, BGE_FW_MAGIC);
    if (asf) sram_escreve(BGE_SRAM_DRV_STATE, BGE_DRV_START);
    if (!reiniciar_nucleo()) return false;
    if (asf) sram_escreve(BGE_SRAM_DRV_STATE, BGE_DRV_START);
    if (ape_mapeado) pci_escreve32(&pci_bge, BGE_PCI_PCISTATE, pci_le32(&pci_bge, BGE_PCI_PCISTATE) | bge_pcistate(true));

    preparar_anillos();
    pci_escreve32(&pci_bge, BGE_PCI_DMA_RW_CTRL, bge_dma_rw_ctrl(pci_le32(&pci_bge, BGE_PCI_DMA_RW_CTRL)));
    escreve(BGE_GRC_MODE, bge_grc_mode(le(BGE_GRC_MODE) | grc_ape_bios, true));
    escreve(BGE_GRC_MISC_CFG, bge_misc_cfg_prescaler(le(BGE_GRC_MISC_CFG)));

    /* Gestor de búferes (marcas de la familia 57765) y colas internas. */
    escreve(BGE_BMAN_MB_RDMA_LOWAT, 0);
    escreve(BGE_BMAN_MB_MACRX_LOWAT, 0x2A);
    escreve(BGE_BMAN_MB_HIWAT, 0xA0);
    escreve(BGE_BMAN_DMA_LOWAT, 5);
    escreve(BGE_BMAN_DMA_HIWAT, 10);
    ligar_bloco(BGE_BMAN_MODE, BGE_BMAN_ENABLE | BGE_BMAN_ATTN | BGE_BMAN_MBLOW_ATTN, BGE_BMAN_ENABLE,
                "el gestor de buferes");
    escreve(BGE_FTQ_RESET, 0xFFFFFFFFu);
    escreve(BGE_FTQ_RESET, 0);
    uint32_t v;
    if (!esperar_reg(BGE_FTQ_RESET, 0xFFFFFFFFu, 0, 20000, &v)) klog("[BGE] las colas internas no salen del reinicio (%08x)\n", v);

    /* Anillo estándar de recepción (su RCB está en registros) y el jumbo apagado. */
    escreve(BGE_RCVBDI_STD_THRESH, bge_umbral_std(N_RXBUF));
    escreve(BGE_STD_REPLENISH_LWM, 128);
    escreve(BGE_RCVDBDI_STD_BD + BGE_RCB_HOST_HI, 0);
    escreve(BGE_RCVDBDI_STD_BD + BGE_RCB_HOST_LO, fis_std_anel);
    escreve(BGE_RCVDBDI_STD_BD + BGE_RCB_NIC_ADDR, BGE_SRAM_STD_RING);
    escreve(BGE_RCVDBDI_JUMBO_BD + BGE_RCB_MAXLEN_FLAGS, BGE_RCB_DISABLED);
    escreve(BGE_RCVDBDI_STD_BD + BGE_RCB_MAXLEN_FLAGS, bge_rcb_std());
    escreve(BGE_MBOX_RX_STD_PROD, std_prod);
    escreve(BGE_MBOX_RX_STD_PROD + 8, 0);   /* productor del jumbo (0x274) */

    /* Anillos de envío y de retorno: el 0 y los demás apagados (RCB en la SRAM). */
    sram_escreve(BGE_SRAM_SEND_RCB + 16 + BGE_RCB_MAXLEN_FLAGS, BGE_RCB_DISABLED);
    for (uint32_t i = 1; i < 4; i++) sram_escreve(BGE_SRAM_RET_RCB + 16 * i + BGE_RCB_MAXLEN_FLAGS, BGE_RCB_DISABLED);
    escreve(BGE_MBOX_IRQ0, 1);
    escreve(BGE_MBOX_TX_PROD, 0);
    escreve(BGE_MBOX_RX_RET_CONS, 0);
    escreve(BGE_HCC_STATUS_ADDR_HI, 0);
    escreve(BGE_HCC_STATUS_ADDR_LO, fis_estado);
    rcb_sram(BGE_SRAM_SEND_RCB, fis_tx_anel, bge_rcb_tx());
    rcb_sram(BGE_SRAM_RET_RCB, fis_ret_anel, bge_rcb_ret());

    programar_mac();
    escreve(BGE_MAC_RX_MTU, 1500 + 14 + 4 + 4);   /* MTU + cabecera + CRC + una etiqueta VLAN */
    escreve(BGE_MAC_TX_LENGTHS, bge_tx_lengths(le(BGE_MAC_TX_LENGTHS), false));
    escreve(BGE_MAC_RCV_RULE_CFG, 8);             /* sin regla que case: a la clase por defecto */
    escreve(BGE_RCVLPC_CONFIG, 0x181);

    /* Erratas de la 5762 en la lectura DMA (margen de envío, FIFO, ráfagas de 4 KB). */
    escreve(BGE_RDMA_RSRVCTRL2, bge_rdma_rsrvctrl(le(BGE_RDMA_RSRVCTRL2)));
    escreve(BGE_LSO_CRPTEN_CTRL2, le(BGE_LSO_CRPTEN_CTRL2) | BGE_LSO_BLEN_BD_4K | BGE_LSO_BLEN_LSO_4K);

    escreve(BGE_RCVLPC_STATSENAB, le(BGE_RCVLPC_STATSENAB) & ~(uint32_t)BGE_RCVLPC_DACK_FIX);
    escreve(BGE_RCVLPC_STATSCTRL, 1);
    escreve(BGE_SNDDATAI_STATSENAB, 0xFFFFFF);
    escreve(BGE_SNDDATAI_STATSCTRL, 3);

    /* Coalescencia (los valores por defecto de la familia) y el bloque de estado de 32 bytes. */
    escreve(BGE_HCC_MODE, 0);
    if (!esperar_reg(BGE_HCC_MODE, BGE_HCCMODE_ENABLE, 0, 20000, &v)) klog("[BGE] la coalescencia no se para (%08x)\n", v);
    escreve(BGE_HCC_RX_TICKS, 20);
    escreve(BGE_HCC_RX_MAX_BDS, 5);
    escreve(BGE_HCC_RX_MAX_BDS_INT, 5);
    escreve(BGE_HCC_TX_TICKS, 72);
    escreve(BGE_HCC_TX_MAX_BDS, 53);
    escreve(BGE_HCC_TX_MAX_BDS_INT, 5);
    escreve(BGE_HCC_MODE, BGE_HCCMODE_ENABLE | BGE_HCCMODE_32BYTE | BGE_HCCMODE_ATTN);
    escreve(BGE_RCVCC_MODE, 6);
    escreve(BGE_RCVLPC_MODE, 2);

    uint32_t mac_mode = BGE_MACMODE_TXSTAT_EN | BGE_MACMODE_RXSTAT_EN | BGE_MACMODE_TDE | BGE_MACMODE_RDE |
                        BGE_MACMODE_FHDE | BGE_MACMODE_PORT_GMII;
    if (ape_mapeado) mac_mode |= BGE_MACMODE_APE_TX | BGE_MACMODE_APE_RX;
    escreve(BGE_MAC_MODE, mac_mode | BGE_MACMODE_RXSTAT_CLR | BGE_MACMODE_TXSTAT_CLR);
    esperar_us(40);
    escreve(BGE_GRC_LOCAL_CTRL, (le(BGE_GRC_LOCAL_CTRL) & BGE_LCL_GPIO_MASK) | BGE_LCL_INT_ON_ATTN | BGE_LCL_AUTO_SEEPROM);
    esperar_us(100);

    escreve(BGE_WDMAC_MODE, bge_wdmac_mode());
    esperar_us(40);
    escreve(BGE_RDMAC_MODE, bge_rdmac_mode(le(BGE_RDMAC_MODE)));
    esperar_us(40);
    escreve(BGE_RCVDCC_MODE, 6);
    escreve(BGE_SNDDATAC_MODE, 2);
    escreve(BGE_SNDBDC_MODE, 6);
    escreve(BGE_RCVBDI_MODE, 6);
    escreve(BGE_RCVDBDI_MODE, 2 | BGE_RCVDBDI_INV_RING_SZ);
    escreve(BGE_SNDDATAI_MODE, 2 | 8);            /* con el LSO por hardware, como las referencias */
    escreve(BGE_SNDBDI_MODE, 6);
    escreve(BGE_SNDBDS_MODE, 6);

    escreve(BGE_MAC_TX_MODE, bge_tx_mode(le(BGE_MAC_TX_MODE)));
    esperar_us(100);
    escreve(BGE_MAC_RX_MODE, bge_rx_mode());
    esperar_us(10);
    escreve(BGE_MAC_MI_STAT, BGE_MISTAT_LNK_ATTN);
    escreve(BGE_MAC_RX_MODE, bge_rx_mode());
    esperar_us(10);
    escreve(BGE_MAC_LOW_WMARK, 2);

    for (uint32_t i = 0; i < 4; i++) escreve(BGE_MAC_HASH0 + 4 * i, 0);   /* sin multicast: la pila no lo usa */
    escreve(BGE_MAC_RCV_RULE(0), 0xC2000000u & BGE_RCV_RULE_MASK);
    escreve(BGE_MAC_RCV_VALUE(0), 0xFFFFFFFFu & BGE_RCV_RULE_MASK);
    escreve(BGE_MAC_RCV_RULE(1), 0x86000004u & BGE_RCV_RULE_MASK);
    escreve(BGE_MAC_RCV_VALUE(1), 0xFFFFFFFFu & BGE_RCV_RULE_MASK);
    if (!asf)   /* con ASF, las reglas 4 a 7 son del firmware */
        for (uint32_t i = 4; i < 8; i++) { escreve(BGE_MAC_RCV_RULE(i), 0); escreve(BGE_MAC_RCV_VALUE(i), 0); }

    if (asf) sram_escreve(BGE_SRAM_DRV_STATE, BGE_DRV_START_DONE);
    ape_driver_arranca();
    escreve(BGE_MBOX_IRQ0, 1);
    klog("[BGE] programada: MAC_MODE %08x RX_MODE %08x TX_MODE %08x GRC_MODE %08x DMA_RW %08x RDMAC %08x RSRV %08x "
         "BMAN %08x HCC %08x\n", le(BGE_MAC_MODE), le(BGE_MAC_RX_MODE), le(BGE_MAC_TX_MODE), le(BGE_GRC_MODE),
         pci_le32(&pci_bge, BGE_PCI_DMA_RW_CTRL), le(BGE_RDMAC_MODE), le(BGE_RDMA_RSRVCTRL2), le(BGE_BMAN_MODE),
         le(BGE_HCC_MODE));
    return true;
}

/* ------------------------------------------------------------ enlace */

static void sondar_enlace(void)
{
    /* D611 (revisión): esto corre en la tarea de la red, con las interrupciones apagadas, y cada
     * lectura sin respuesta cuesta hasta 50 ms (o 10 ms sin el cerrojo del APE): a la primera que
     * falle se deja para la próxima vuelta en vez de seguir con las demás. El bit de enlace es
     * «latched»: vale la segunda lectura de BMSR. */
    uint16_t bmsr, aux, anar, anlpar, gtcr, gtsr;
    if (!mdio_le(BGE_MII_BMSR, &bmsr) || !mdio_le(BGE_MII_BMSR, &bmsr) || !mdio_le(BGE_MII_AUXSTAT, &aux) ||
        !mdio_le(BGE_MII_ANAR, &anar) || !mdio_le(BGE_MII_ANLPAR, &anlpar) || !mdio_le(BGE_MII_GTCR, &gtcr) ||
        !mdio_le(BGE_MII_GTSR, &gtsr)) {
        if (++mdio_seguidas == 3) klog("[BGE] el MDIO no responde en 3 sondeos seguidos: el enlace se mira cada 10 s\n");
        return;
    }
    mdio_seguidas = 0;
    bge_enlace_t e = bge_phy_resolver(bmsr, aux, anar, anlpar, gtcr, gtsr);
    if (e.enlace == enlace.enlace && e.velocidade == enlace.velocidade && e.completo == enlace.completo) {
        if (!e.enlace && !avisou_sem_enlace && relogio_tiques() - ligada_em > 10 * TIQUES_POR_SEGUNDO) {
            avisou_sem_enlace = true;
            klog("[BGE] sin enlace tras 10 s: BMCR %04x BMSR %04x AUX %04x ANAR %04x ANLPAR %04x GTCR %04x GTSR %04x\n",
                 mdio_lv(BGE_MII_BMCR), bmsr, aux, anar, anlpar, gtcr, gtsr);
        }
        return;
    }
    enlace = e;
    if (e.enlace) {
        escreve(BGE_MAC_MODE, bge_mac_mode_enlace(le(BGE_MAC_MODE), e));
        esperar_us(40);
        escreve(BGE_MAC_TX_LENGTHS, bge_tx_lengths(le(BGE_MAC_TX_LENGTHS), e.velocidade == 1000 && !e.completo));
        escreve(BGE_MAC_EVENT, BGE_MACEVT_LINK_CHANGED);
        klog("[BGE] enlace: %u Mb/s %s (%s; BMSR %04x AUX %04x ANLPAR %04x GTSR %04x), MAC_MODE %08x\n", e.velocidade,
             e.completo ? "full-duplex" : "half-duplex", e.de_aux ? "registro auxiliar" : "por lo anunciado", bmsr, aux,
             anlpar, gtsr, le(BGE_MAC_MODE));
    } else {
        klog("[BGE] enlace perdido (BMSR %04x AUX %04x)\n", bmsr, aux);
    }
    avisou_sem_enlace = false;
}

/* Errores de los motores DMA y envío atascado, mirados cada segundo. */
static void vigiar(void)
{
    /* D611 (revisión): la tarjeta fuera del bus (o el enlace PCIe caído) lee todo a unos; sin
     * esto, cada lectura de MDIO esperaría su plazo entero con las interrupciones apagadas. */
    if (le(BGE_MAC_MODE) == 0xFFFFFFFFu && le(BGE_GRC_MODE) == 0xFFFFFFFFu) {
        klog("[BGE] la tarjeta no responde (registros a ffffffff, id PCI %08x): driver apagado\n", pci_le32(&pci_bge, 0x00));
        ligada = false;
        return;
    }
    uint32_t rd = le(BGE_RDMAC_STATUS), wr = le(BGE_WDMAC_STATUS), flow = le(BGE_HCC_FLOW_ATTN);
    if ((rd & 0x3FC) || (wr & 0x3FC)) {
        if (diag.erros_dma++ < LOG_MAX)
            klog("[BGE] error de DMA: RDMAC_STATUS %08x WDMAC_STATUS %08x FLOW_ATTN %08x HCC_STATUS %08x\n", rd, wr, flow,
                 le(BGE_HCC_STATUS));
    }
    uint32_t c = bge_sb_tx_cons(estado[4]);
    if (sb_por_registro) c = le(BGE_HCC_SND_CONS0) & 0xFFFF;
    if (c != tx_cons_visto || bge_ocupados(tx_prod, c < BGE_TX_ANEL ? c : tx_cons, BGE_TX_ANEL) == 0) {
        tx_cons_visto = c;
        tx_parado_desde = relogio_tiques();
    } else if (enlace.enlace && relogio_tiques() - tx_parado_desde > 5 * TIQUES_POR_SEGUNDO) {
        /* D611 (revisión): antes de reiniciar, ¿es el bloque de estado el que no se mueve? Si la
         * copia en registro del consumidor de envío sí avanzó, se pasa a los registros (lo mismo
         * que hace ret_produtor con la recepción) en vez de gastar uno de los 3 reinicios. */
        uint32_t r = le(BGE_HCC_SND_CONS0) & 0xFFFF;
        if (!sb_por_registro && r < BGE_TX_ANEL && r != c &&
            bge_ocupados(tx_prod, r, BGE_TX_ANEL) <= bge_ocupados(tx_prod, c < BGE_TX_ANEL ? c : tx_cons, BGE_TX_ANEL)) {
            sb_por_registro = true;
            tx_cons_visto = r;
            tx_parado_desde = relogio_tiques();
            klog("[BGE] el bloque de estado no se actualiza (consumidor de envio %u, registro %u, estado %08x): se usan "
                 "los registros\n", c, r, estado[0]);
            return;
        }
        diag.tx_parado++;
        klog("[BGE] envio atascado 5 s: productor %u, consumidor %u (registro %08x); TX_MODE %08x MAC_MODE %08x\n",
             tx_prod, c, le(BGE_HCC_SND_CONS0), le(BGE_MAC_TX_MODE), le(BGE_MAC_MODE));
        pendente = true;
    }
}

/* ------------------------------------------------------------ envío y recepción */

static bool enviar(const void *quadro, uint32_t n)
{
    if (!ligada || !enlace.enlace || n > ETH_MAX || pendente) return false;
    uint32_t c = sb_por_registro ? le(BGE_HCC_SND_CONS0) & 0xFFFF : bge_sb_tx_cons(estado[4]);
    if (c < BGE_TX_ANEL) tx_cons = c;
    if (bge_ocupados(tx_prod, tx_cons, BGE_TX_ANEL) >= N_TXBUF - 1) { diag.tx_cheia++; return false; }
    uint8_t *b = tx_buf + (tx_prod % N_TXBUF) * PASO;
    memcpy(b, quadro, n);
    if (n < ETH_MIN) { memset(b + n, 0, ETH_MIN - n); n = ETH_MIN; }   /* tramas cortas: rellenas aquí */
    bge_txd_montar(tx_anel + 4 * tx_prod, fis_txbuf + (tx_prod % N_TXBUF) * PASO, n);
    tx_prod = bge_avanzar(tx_prod, 1, BGE_TX_ANEL);
    __asm__ volatile("" ::: "memory");       /* datos y descriptor antes de avisar (x86 no reordena escrituras) */
    escreve(BGE_MBOX_TX_PROD, tx_prod);
    diag.tx_bien++;
    return true;
}

static void reiniciar_tudo(void);

/* Productor del anillo de retorno: el del bloque de estado o, si este no se
 * mueve (D611: por si la tarjeta no lo escribe con la interrupción enmascarada),
 * el de su copia en registro. */
static uint32_t ret_produtor(void)
{
    uint32_t p4 = estado[4];
    uint32_t p = bge_sb_ret_prod(p4);
    if (sb_por_registro) return le(BGE_HCC_RET_PROD0) & 0xFFFF;
    if (p4 != sb_ultimo) { sb_ultimo = p4; sb_parado_desde = relogio_tiques(); }
    else if (relogio_tiques() - sb_parado_desde > 2 * TIQUES_POR_SEGUNDO) {
        uint32_t r = le(BGE_HCC_RET_PROD0) & 0xFFFF;
        sb_parado_desde = relogio_tiques();
        if (r < BGE_RET_ANEL && r != p && r != ret_cons && bge_ocupados(r, ret_cons, BGE_RET_ANEL) <= N_RXBUF) {
            sb_por_registro = true;
            klog("[BGE] el bloque de estado no se actualiza (palabra %08x, estado %08x) y el registro dice %u: se usan "
                 "los registros\n", p4, estado[0], r);
            return r;
        }
    }
    return p;
}

static int receber(void *destino)
{
    if (!ligada) return 0;
    if (pendente) { reiniciar_tudo(); return 0; }
    if ((int32_t)(relogio_tiques() - proximo_sondeo) >= 0) {
        proximo_sondeo = relogio_tiques() + (mdio_seguidas >= 3 ? 10 : 1) * TIQUES_POR_SEGUNDO;
        vigiar();
        if (!ligada) return 0;
        sondar_enlace();
    }
    uint32_t prod = ret_produtor();
    if (prod >= BGE_RET_ANEL || prod == ret_cons) return 0;
    __asm__ volatile("" ::: "memory");
    volatile uint32_t *d = ret_anel + 8 * ret_cons;
    bge_rx_info_t info = bge_ret_decodificar(d, N_RXBUF, ETH_MAX);
    int r = -1;
    switch (info.estado) {
    case BGE_RX_BIEN:
        memcpy(destino, rx_buf + info.indice * PASO, info.n);
        r = (int)info.n;
        diag.rx_bien++;
        break;
    case BGE_RX_ERROR:   diag.rx_erro++; diag.ultimo_erro_rx = info.erros; break;
    case BGE_RX_TAMANO:  diag.rx_tamano++; break;
    case BGE_RX_OTRO_ANEL: diag.rx_otro++; break;
    default:             diag.rx_indice++; break;
    }
    if (r < 0 && diag.registrados < LOG_MAX) {
        diag.registrados++;
        klog("[BGE] trama descartada (%u): retorno %u, palabras %08x %08x %08x %08x\n", (uint32_t)info.estado, ret_cons, d[2],
             d[3], d[5], d[7]);
    }
    ret_cons = bge_avanzar(ret_cons, 1, BGE_RET_ANEL);
    if (info.estado == BGE_RX_OTRO_ANEL || info.estado == BGE_RX_INDICE) {
        /* No se sabe qué búfer era: el anillo está roto. Todo de nuevo. */
        pendente = true;
        escreve(BGE_MBOX_RX_RET_CONS, ret_cons);
        return -1;
    }
    /* El búfer vuelve a la tarjeta en el siguiente hueco del anillo estándar. */
    bge_rxd_montar(std_anel + 8 * (std_prod % BGE_STD_ANEL), fis_rxbuf + info.indice * PASO, info.indice);
    std_prod = bge_avanzar(std_prod, 1, BGE_STD_ANEL);
    __asm__ volatile("" ::: "memory");
    escreve(BGE_MBOX_RX_RET_CONS, ret_cons);
    escreve(BGE_MBOX_RX_STD_PROD, std_prod);
    return r;
}

static bool cabo(void) { return ligada && enlace.enlace; }

/* Error o envío atascado: todo de nuevo (con un límite). */
static void reiniciar_tudo(void)
{
    if (++reinicios > MAX_REINICIOS) {
        /* Sin tocar el MAC: el APE puede seguir usándolo para la gestión. */
        klog("[BGE] demasiados reinicios (%u): driver apagado\n", MAX_REINICIOS);
        ligada = false;
        return;
    }
    klog("[BGE] reinicio %u de %u de la tarjeta\n", reinicios, MAX_REINICIOS);
    if (!programar()) { klog("[BGE] la tarjeta no vuelve: driver apagado\n"); ligada = false; return; }
    phy_autonegociar();
}

/* ------------------------------------------------------------ diagnóstico (ifconfig) */

static void diagnostico(char *s, uint32_t max)
{
    uint32_t k = 0;
#define POE(...) do { if (k < max) { int _r = snformatar(s + k, max - k, __VA_ARGS__); k += _r > 0 ? (uint32_t)_r : 0; } } while (0)
    if (!ligada) { POE("Broadcom bge: apagado (ver dmesg, líneas [BGE])\n"); return; }
    /* D611 (revisión): las lecturas del PHY usan MI_COM, igual que el sondeo de la tarea de la
     * red: con las interrupciones apagadas para no mezclarse. */
    bool int_antes = int_salva_desliga();
    POE("Chip: %s, chip id %08x (ASIC %x %s), PCI rev %02x, PHY %04x:%04x%s, MAC de %s\n", mod->nome, chip_id,
        bge_asic(chip_id), rev_txt, revisao, phy_id1, phy_id2, bge_phy_5762(phy_id1, phy_id2) ? " (5762)" : "", origem_mac);
    POE("Firmware: arranque %s (%u us), reinicio %u us; APE %s v%u.%u.%u.%u (recursos %08x); ASF %s\n",
        firmware_ok ? "listo" : "SIN RESPUESTA", us_firmware, us_reinicio, ape_ativo ? "en marcha" : "no", ape_versao >> 24,
        (ape_versao >> 16) & 0xFF, (ape_versao >> 8) & 0xFF, ape_versao & 0xFF, ape_recursos, asf ? "sí" : "no");
    POE("Enlace: %s", enlace.enlace ? "" : "no");
    if (enlace.enlace) POE("%u Mb/s %s", enlace.velocidade, enlace.completo ? "full-duplex" : "half-duplex");
    POE("; BMCR %04x BMSR %04x AUX %04x ANLPAR %04x GTSR %04x\n", mdio_lv(BGE_MII_BMCR), mdio_lv(BGE_MII_BMSR),
        mdio_lv(BGE_MII_AUXSTAT), mdio_lv(BGE_MII_ANLPAR), mdio_lv(BGE_MII_GTSR));
    POE("MAC_MODE %08x RX %08x TX %08x STATUS %08x GRC %08x MHC %08x PCISTATE %08x\n", le(BGE_MAC_MODE),
        le(BGE_MAC_RX_MODE), le(BGE_MAC_TX_MODE), le(BGE_MAC_STATUS), le(BGE_GRC_MODE),
        pci_le32(&pci_bge, BGE_PCI_MISC_HOST_CTRL), pci_le32(&pci_bge, BGE_PCI_PCISTATE));
    POE("DMA: RDMAC %08x/%08x WDMAC %08x/%08x BMAN %08x HCC %08x/%08x FLOW %08x\n", le(BGE_RDMAC_MODE),
        le(BGE_RDMAC_STATUS), le(BGE_WDMAC_MODE), le(BGE_WDMAC_STATUS), le(BGE_BMAN_MODE), le(BGE_HCC_MODE),
        le(BGE_HCC_STATUS), le(BGE_HCC_FLOW_ATTN));
    POE("Anillos: TX prod %u cons %u (reg %u), STD prod %u cons %u (reg %u), retorno %u/%u (reg %u); estado %08x%s\n",
        tx_prod, bge_sb_tx_cons(estado[4]), le(BGE_HCC_SND_CONS0) & 0xFFFF, std_prod, bge_sb_std_cons(estado[2]),
        le(BGE_HCC_STD_CONS) & 0xFFFF, ret_cons, bge_sb_ret_prod(estado[4]), le(BGE_HCC_RET_PROD0) & 0xFFFF, estado[0],
        sb_por_registro ? " (por registro)" : "");
    POE("PCIe: DevCtl BIOS %04x ahora %04x, LnkCtl %04x\n", devctl_bios, cap_pcie ? pcie_le16(0x08) : 0, lnkctl_bios);
    POE("Driver: RX %u, TX %u (llena %u); descartes error %u (último %08x), tamaño %u, otro anillo %u, índice %u; "
        "DMA %u, envío atascado %u, reinicios %u, MDIO %u, APE %u\n", diag.rx_bien, diag.tx_bien, diag.tx_cheia,
        diag.rx_erro, diag.ultimo_erro_rx, diag.rx_tamano, diag.rx_otro, diag.rx_indice, diag.erros_dma, diag.tx_parado,
        reinicios, diag.mdio_falhas, diag.ape_falhas);
    POE("EEE: CPMU_EEE_MODE %08x (el driver no lo toca)\n", le(BGE_CPMU_EEE_MODE));
    int_restaura(int_antes);
#undef POE
}

/* ------------------------------------------------------------ detección y arranque */

static bool alocar_memoria(void)
{
    if (fis_estado) return true;
    fis_estado = memfisica_alocar();
    fis_tx_anel = memfisica_alocar_seguidas(BGE_TX_ANEL * 16 / PAGINA);
    fis_std_anel = memfisica_alocar_seguidas(BGE_STD_ANEL * 32 / PAGINA);
    fis_ret_anel = memfisica_alocar_seguidas(BGE_RET_ANEL * 32 / PAGINA);
    fis_rxbuf = memfisica_alocar_seguidas(N_RXBUF * PASO / PAGINA);
    fis_txbuf = memfisica_alocar_seguidas(N_TXBUF * PASO / PAGINA);
    if (!fis_estado || !fis_tx_anel || !fis_std_anel || !fis_ret_anel || !fis_rxbuf || !fis_txbuf) {
        klog("[BGE] sin memoria para los anillos\n");
        fis_estado = 0;
        return false;
    }
    estado = (volatile uint32_t *)fis_estado;
    tx_anel = (volatile uint32_t *)fis_tx_anel;
    std_anel = (volatile uint32_t *)fis_std_anel;
    ret_anel = (volatile uint32_t *)fis_ret_anel;
    rx_buf = (uint8_t *)fis_rxbuf;
    tx_buf = (uint8_t *)fis_txbuf;
    memset(rx_buf, 0, N_RXBUF * PASO);
    return true;
}

static void ler_mac_bios(void) { bge_mac_de_regs(le(BGE_MAC_ADDR0_HI), le(BGE_MAC_ADDR0_LO), mac_bios); }

static bool ligar(placa_t *p, const pci_disp_t *d)
{
    /* 1. PCI: despierta, memoria + maestro de bus, INTx desactivado (se consulta a cada tic). */
    int st = despertar(d);
    uint32_t cmd = pci_le32(d, 0x04);
    pci_escreve32(d, 0x04, (cmd | 0x6 | (1u << 10)) & 0xFFFF);
    if (!regs) regs = (volatile uint8_t *)janela_mapear_tipo(bar_fis, REGS_BYTES, PG_PCD | PG_PWT);
    if (!regs) { klog("[BGE] sin ventana para los registros\n"); return false; }
    uint32_t mhc = pci_le32(d, BGE_PCI_MISC_HOST_CTRL);
    if (mhc == 0xFFFFFFFFu || le(BGE_GRC_MODE) == 0xFFFFFFFFu) {
        klog("[BGE] la tarjeta no responde (MISC_HOST_CTRL %08x, GRC_MODE %08x, comando %04x, D%d)\n", mhc,
             le(BGE_GRC_MODE), pci_le32(d, 0x04) & 0xFFFF, st);
        return false;
    }
    chip_id = bge_chip_id(mhc, pci_le32(d, BGE_PCI_PRODID_GEN2));
    bge_rev_texto(chip_id, rev_txt);
    if (bge_asic(chip_id) != BGE_ASIC_5762) {
        klog("[BGE] chip id %08x (ASIC %x): no es una 5762; el driver no se enciende\n", chip_id, bge_asic(chip_id));
        return false;
    }
    if (cap_pcie) {
        devctl_bios = pcie_le16(0x08);
        lnkctl_bios = pcie_le16(0x10);
        pcie_ajustar();
    }
    klog("[BGE] PCI: D%d -> D0, comando %04x -> %04x, chip id %08x (5762 %s), DevCtl %04x -> %04x (carga %u, lectura %u "
         "bytes), LnkCtl %04x\n", st, cmd & 0xFFFF, pci_le32(d, 0x04) & 0xFFFF, chip_id, rev_txt, devctl_bios,
         cap_pcie ? pcie_le16(0x08) : 0, 128u << ((devctl_bios >> 5) & 7), 128u << ((pcie_le16(0x08) >> 12) & 7), lnkctl_bios);
    pci_escreve32(d, BGE_PCI_MISC_HOST_CTRL, bge_misc_host_ctrl(true));
    if (!bge_mac_valida(mac_bios)) ler_mac_bios();   /* antes de cualquier reinicio */
    /* D611 (revisión): el canal del APE (B2HRX/HTX2B) que dejó el firmware, leído antes del
     * primer reinicio: si el reinicio lo borrara, se repone igual (las referencias lo guardan). */
    grc_ape_bios |= le(BGE_GRC_MODE) & BGE_GRCMODE_APE_BITS;

    /* 2. APE (BAR 2): que el driver pueda escribir en él, sin cerrojos viejos, y si su firmware corre. */
    if (bar2_fis && !ape) ape = (volatile uint8_t *)janela_mapear_tipo(bar2_fis, APE_BYTES, PG_PCD | PG_PWT);
    ape_mapeado = ape != 0;
    if (ape_mapeado) {
        pci_escreve32(d, BGE_PCI_PCISTATE, pci_le32(d, BGE_PCI_PCISTATE) | bge_pcistate(true));
        ape_soltar_todos();
        ape_ler_estado();
    } else {
        klog("[BGE] APE: sin BAR 2 (%08x): sin cerrojos ni canal de gestion\n", bar2_fis);
    }

    /* 3. Memoria de DMA (una vez), todo debajo de MEMFIS_LIMITE (< 4 GB). */
    if (!alocar_memoria()) return false;
    sram_cfg = sram_le(BGE_SRAM_DATA_SIG) == BGE_FW_MAGIC ? sram_le(BGE_SRAM_DATA_CFG) : 0;
    asf = (sram_cfg & BGE_DATACFG_ASF) != 0;

    /* 4. MAC: la del buzón de la SRAM que deja el firmware; si no, la que dejó la BIOS
     *    en los registros; si no, una local inventada. */
    uint8_t m[6];
    if (bge_mac_de_sram(sram_le(BGE_SRAM_MAC_HI), sram_le(BGE_SRAM_MAC_LO), m) && bge_mac_valida(m)) {
        memcpy(mac_atual, m, 6);
        origem_mac = "la SRAM (firmware)";
    } else if (bge_mac_valida(mac_bios)) {
        memcpy(mac_atual, mac_bios, 6);
        origem_mac = "los registros (BIOS)";
    } else {
        uint32_t t = (uint32_t)tsc();
        uint8_t local[6] = { 0x02, 0x53, 0x47, (uint8_t)(t >> 16), (uint8_t)(t >> 8), (uint8_t)t };
        memcpy(mac_atual, local, 6);
        origem_mac = "ninguna parte (inventada)";
    }
    memcpy(p->mac, mac_atual, 6);
    klog("[BGE] MAC %02x:%02x:%02x:%02x:%02x:%02x (de %s)\n", mac_atual[0], mac_atual[1], mac_atual[2], mac_atual[3],
         mac_atual[4], mac_atual[5], origem_mac);

    /* 5. Reinicio y programación; 6. PHY. */
    if (!programar()) return false;
    phy_id1 = mdio_lv(BGE_MII_PHYID1);
    phy_id2 = mdio_lv(BGE_MII_PHYID2);
    klog("[BGE] PHY id %04x:%04x%s\n", phy_id1, phy_id2,
         (phy_id1 == 0 || phy_id1 == 0xFFFF) ? ": el PHY NO responde por MDIO"
         : bge_phy_5762(phy_id1, phy_id2) ? " (el integrado de la 5762)" : " (no es el esperado 600d:878x)");
    ligada = true;
    reinicios = 0;
    ligada_em = relogio_tiques();
    phy_autonegociar();
    klog("[BGE] anillos: estado %08x, envio %08x, estandar %08x, retorno %08x, buferes RX %08x TX %08x; esperando el "
         "enlace (autonegociacion)\n", fis_estado, fis_tx_anel, fis_std_anel, fis_ret_anel, fis_rxbuf, fis_txbuf);

    p->enviar = enviar;
    p->receber = receber;
    p->cabo = cabo;
    p->atender = 0;          /* sin interrupciones en esta versión */
    p->diagnostico = diagnostico;
    return true;
}

bool bge_procurar(placa_t *p, bool ativar)
{
    pci_disp_t achados[4];
    int n = pci_procurar(0x02, 0x00, 0x00, achados, 4);
    pci_disp_t *d = 0;
    for (int i = 0; i < n && !d; i++)
        if ((mod = bge_modelo(achados[i].fabricante, achados[i].modelo)) != 0) d = &achados[i];
    if (!d) return false;
    pci_bge = *d;
    revisao = (uint8_t)pci_le32(d, 0x08);
    cap_pcie = cap_procurar(d, 0x10);
    cap_pm = cap_procurar(d, 0x01);
    p->nome = "bge";
    p->descricao = mod->nome;
    p->pci = *d;
    p->experimental = true;  /* hasta saber la revisión, abajo */
    p->irq = -1;             /* se consulta a cada tic (el 745 G3 no tiene línea INTx: IRQ 255) */
    uint32_t bar = pci_le32(d, 0x10), bar2 = pci_le32(d, 0x18);
    if (bar & 1) { klog("[BGE] BAR0 %08x no es de memoria\n", bar); return false; }
    if ((bar & 6) == 4 && pci_le32(d, 0x14) != 0) {
        klog("[BGE] BAR0 por encima de 4 GB (%08x:%08x): no se puede usar\n", pci_le32(d, 0x14), bar);
        return false;
    }
    bar_fis = bar & ~0xFu;
    if (!bar_fis) { klog("[BGE] BAR0 sin asignar\n"); return false; }
    bar2_fis = 0;
    if (!(bar2 & 1) && !((bar2 & 6) == 4 && pci_le32(d, 0x1C) != 0)) bar2_fis = bar2 & ~0xFu;
    uint32_t mhc = pci_le32(d, BGE_PCI_MISC_HOST_CTRL);
    chip_id = bge_chip_id(mhc, pci_le32(d, BGE_PCI_PRODID_GEN2));
    bge_rev_texto(chip_id, rev_txt);
    /* D611: la 5762 B0 (chip id 05762100) está probada en hardware real (HP 745 G3, 2026-12-03). */
    p->experimental = !bge_revisao_confirmada(chip_id);
    if (!ativar) {
        /* Solo leer (nada de escribir): la MAC que dejó la BIOS y el estado del APE. */
        bool despierta = !cap_pm || (pci_le32(d, (uint8_t)(cap_pm + 4)) & 3) == 0;
        bool memoria = (pci_le32(d, 0x04) & 2) != 0;
        uint32_t grc = 0, macm = 0, apesig = 0, apest = 0;
        if (despierta && memoria) {
            if (!regs) regs = (volatile uint8_t *)janela_mapear_tipo(bar_fis, REGS_BYTES, PG_PCD | PG_PWT);
            if (bar2_fis && !ape) ape = (volatile uint8_t *)janela_mapear_tipo(bar2_fis, APE_BYTES, PG_PCD | PG_PWT);
            if (regs) {
                ler_mac_bios();
                memcpy(p->mac, mac_bios, 6);
                grc = le(BGE_GRC_MODE);
                macm = le(BGE_MAC_MODE);
            }
            if (ape) { apesig = ape_le(BGE_APE_SEG_SIG); apest = ape_le(BGE_APE_FW_STATUS); }
        }
        klog("[BGE] %02x:%02x.%x (%04x:%04x rev %02x) %s, chip id %08x (ASIC %x %s), BAR0 %08x BAR2 %08x, PCIe %s, "
             "MAC %02x:%02x:%02x:%02x:%02x:%02x (%s)\n", d->barramento, d->dispositivo, d->funcao,
             d->fabricante, d->modelo, revisao, mod->nome, chip_id, bge_asic(chip_id), rev_txt, bar_fis, bar2_fis,
             cap_pcie ? "si" : "NO", p->mac[0], p->mac[1], p->mac[2], p->mac[3], p->mac[4], p->mac[5],
             p->experimental ? "experimental, sin activar" : "revision probada: se enciende sola");
        klog("[BGE] estado de la BIOS: %s, MISC_HOST_CTRL %08x, GRC_MODE %08x, MAC_MODE %08x, APE firma %08x estado %08x "
             "(%s)\n", despierta && memoria ? "D0 con memoria" : "dormida o sin memoria (no se lee nada)", mhc, grc, macm,
             apesig, apest, apesig == BGE_APE_SEG_MAGIC && (apest & BGE_APE_FW_READY) ? "firmware de gestion en marcha" : "sin firmware de gestion");
        if (bge_asic(chip_id) != BGE_ASIC_5762)
            klog("[BGE] aviso: el ASIC no es el 5762 que espera el driver; «ifconfig eth0 experimental» no lo encendera\n");
        return true;
    }
    return ligar(p, d);
}
