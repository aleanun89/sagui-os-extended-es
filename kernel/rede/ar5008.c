// SPDX-License-Identifier: GPL-2.0-or-later
/* ar5008.c - Wi-Fi integradas Atheros AR5008/AR9002 (ath9k anterior al AR9003), D511. EXPERIMENTAL.
 *
 * Escrito para el AR9285 (PCIe 168c:002b, 802.11b/g/n 1x1, 2,4 GHz) del HP Pavilion dv7 y SIN PROBAR
 * en hardware todavía. Driver propio, escrito leyendo el athn(4) de OpenBSD (ISC): athn.c, ar5008.c,
 * ar9280.c y ar9285.c (el orden del encendido, el reinicio, las tablas, la ROM, la calibración y los
 * descriptores). Los registros y las tablas de inicio son los de sus athnreg.h, ar5008reg.h,
 * ar9280reg.h y ar9285reg.h, en kernel/terceros/bsd/athn/ (docs/terceros.md). Nada del ath9k de Linux.
 * Mismo esquema que ar9485.c (el AR9003 del Toshiba L850), del que se toman la forma y la pila.
 *
 * Qué chips: el PCI reconoce toda la familia (AR5416/5418, AR9160, AR9280, AR9285, AR2427, AR9287,
 * AR9227), pero solo el AR9285 (y el AR2427, que es el mismo chip) tiene tablas y camino aquí; los
 * demás se rechazan con un motivo claro ANTES de escribir nada en la tarjeta (solo se lee el SREV).
 *
 * Seguridad en hardware real:
 *   - se comprueba el identificador PCI y luego la versión de MAC (SREV) antes de escribir un solo
 *     registro; el bus maestro (DMA) solo se activa cuando el chip es el esperado;
 *   - todas las esperas son bucles acotados con DELAY medido por el TSC; si una falla, se para y se
 *     deja el chip dormido (ar5008_parar), sin reintentos ciegos;
 *   - INTx desactivado, ASPM fuera: sin interrupciones, la tarea «wifi» sondea.
 *
 * Qué hace: encendido y reinicio del RTC, SerDes, ROM «4K» por palabras (magia y suma), MAC; cada
 * canal es un reinicio completo (tablas de inicio y de ganancia de TX del AR9285 1.2, sintetizador,
 * espurias, potencia con la tabla PDADC de la ROM, calibración de fuga de portadora y del offset del
 * PA, ruido de fondo); anillo de recepción enlazado de descriptores de 64 bytes y cola de transmisión
 * de descriptores de 128 bytes (AR5008); calibraciones periódicas (PA y ruido cada 4 min, IQ cada
 * 30 s). El CCMP lo hace wifi.c por software salvo que se pida el de la caché de claves.
 *
 * No hace (aún): 5 GHz, HT40, 802.11n (se asocia como b/g), ANI, diversidad de antena rápida más
 * allá de lo que pone la ROM, ahorro de energía, coexistencia con Bluetooth. */
#include "ar5008.h"
#include "console.h"
#include "info_hardware.h"
#include "memoria.h"
#include "paginacao.h"
#include "pci.h"
#include "portas.h"
#include "relogio.h"
#include "texto.h"
#include "wifi_n.h"
#include "ar9485_logica.h"

/* Lo que el código de OpenBSD da por supuesto. */
#define __packed __attribute__((packed))
#define nitems(a) (sizeof(a) / sizeof((a)[0]))
#define BYTE_ORDER    1234
#define BIG_ENDIAN    4321
#define AR_READ(sc, reg)       ar_le(reg)
#define AR_WRITE(sc, reg, val) ar_esc((reg), (val))
#define AR_WRITE_BARRIER(sc)   __asm__ volatile("" ::: "memory")

/* Estructuras de las tablas (athnvar.h). */
struct athn_ini {
    int nregs;
    const uint16_t *regs;
    const uint32_t *vals_5g20, *vals_5g40, *vals_2g40, *vals_2g20;
    int ncmregs;
    const uint16_t *cmregs;
    const uint32_t *cmvals;
    int nfastregs;
    const uint16_t *fastregs;
    const uint32_t *fastvals_5g20, *fastvals_5g40;
};
struct athn_gain { int nregs; const uint16_t *regs; const uint32_t *vals_5g, *vals_2g; };
struct athn_serdes { int nvals; const uint32_t *regs; const uint32_t *vals; };

#pragma GCC diagnostic ignored "-Wmissing-field-initializers"   /* las tablas de OpenBSD no rellenan los campos de reloj rápido */
#include "../terceros/bsd/athn/athnreg.h"
#include "../terceros/bsd/athn/ar5008reg.h"
#include "../terceros/bsd/athn/ar9280reg.h"
#include "../terceros/bsd/athn/ar9285reg.h"
#include "ar5008_logica.h"

/* Índices de potencia por tasa (athnvar.h). */
#define ATHN_POWER_OFDM6	0
#define ATHN_POWER_OFDM9	1
#define ATHN_POWER_OFDM12	2
#define ATHN_POWER_OFDM18	3
#define ATHN_POWER_OFDM24	4
#define ATHN_POWER_OFDM36	5
#define ATHN_POWER_OFDM48	6
#define ATHN_POWER_OFDM54	7
#define ATHN_POWER_CCK1_LP	8
#define ATHN_POWER_CCK2_LP	9
#define ATHN_POWER_CCK2_SP	10
#define ATHN_POWER_CCK55_LP	11
#define ATHN_POWER_CCK55_SP	12
#define ATHN_POWER_CCK11_LP	13
#define ATHN_POWER_CCK11_SP	14
#define ATHN_POWER_XR		15
#define ATHN_POWER_HT20(mcs)	(16 + (mcs))
#define ATHN_POWER_HT40(mcs)	(40 + (mcs))
#define ATHN_POWER_CCK_DUP	64
#define ATHN_POWER_OFDM_DUP	65
#define ATHN_POWER_CCK_EXT	66
#define ATHN_POWER_OFDM_EXT	67
#define ATHN_POWER_COUNT	68

/* Las macros AR_SREV_* miran «sc->mac_ver»: aquí hay un solo chip. */
static struct { uint32_t mac_ver, mac_rev; } ar_sc_;
#define sc (&ar_sc_)
#define A 0
#define DELAY(us) ar_esperar_us(us)

#define REGS_BYTES   0x10000            /* BAR0 de la familia AR5008: 64 KB */
#define N_TX         16
#define N_RX         48                 /* descriptores de 64 bytes: caben en una página */
#define BUF_RX       3872               /* ATHN_RXBUFSZ */
#define BUF_TX       4096
#define QID_BE       0                  /* ATHN_QID_AC_BE */
#define QID_N        10                 /* ATHN_QID_COUNT */
#define NGPIO_9285   12
#define CAL_IQ       1

_Static_assert(sizeof(struct ar_tx_desc) == 128, "descriptor de transmisión AR5008 de 128 bytes");
_Static_assert(sizeof(struct ar_rx_desc) == 64, "descriptor de recepción AR5008 de 64 bytes");
_Static_assert(sizeof(struct ar9285_eeprom) == 376, "ROM 4K del AR9285: 376 bytes");
_Static_assert(N_RX * sizeof(struct ar_rx_desc) <= 4096 && N_TX * sizeof(struct ar_tx_desc) <= 4096, "descriptores en una página");

/* Identificadores PCI de la familia (if_athn_pci.c). */
static const struct { uint16_t id; const char *nome; bool suportado; } ids[] = {
    { 0x0023, "AR5416", false }, { 0x0024, "AR5418", false }, { 0x0027, "AR9160", false },
    { 0x0029, "AR9280 (PCI)", false }, { 0x002a, "AR9280/AR9281", false },
    { 0x002b, "AR9285", true }, { 0x002c, "AR2427", true },
    { 0x002d, "AR9227", false }, { 0x002e, "AR9287", false },
};

static ar5008_t inf;

/* ------------------------------------------------------------ estado */

static pci_disp_t pdev;
static bool       achada;
static const char *nome_pci = "?";
static bool       id_suportado;
static volatile uint8_t *regs;
static uint32_t   bar_fis;

static struct ar9285_eeprom eep;
static int        eep_rev;
static uint8_t    txchainmask, rxchainmask;
static bool       rfsilent, rfsilent_invertido;
static uint8_t    rfsilent_pin;
static const struct athn_gain *tx_gain;
static bool       alta_potencia;     /* txGainType: sin calibración del PA */

static uint8_t    canal_atual;
static uint16_t   freq_atual;
static bool       modo_busca;
static bool       slot_curto, preambulo_curto;
static bool       cifra_hw, claves_hw;
static int        passo;             /* último paso del encendido que se completó (diagnóstico) */

/* DMA */
static uint32_t txd_fis;
static struct ar_tx_desc *txd;
static uint32_t txb_fis[N_TX];
static uint8_t  txfila[N_TX];        /* orden de los búferes en la cola del hardware */
static bool     txb_livre[N_TX];
static int      tx_ini, tx_qtd;
static uint16_t tx_seq;
static uint32_t rxd_fis;
static struct ar_rx_desc *rxd;
static uint32_t rxb_fis[N_RX];
static int      rx_cab, rx_cauda;    /* primer descriptor por mirar y último enlazado */
static bool     dma_pronto;

/* calibración */
static uint32_t cal_nf_em, cal_iq_em, cal_pa_em, periodico_em;
static bool     nf_pendente, iq_ativo;
static int      nf_hist_n, nf_hist_cur;
static int16_t  nf_hist[5][2];
static int16_t  nf_priv, nf_ext_priv;

/* ------------------------------------------------------------ acceso */

static inline uint32_t ar_le(uint32_t r) { return *(volatile uint32_t *)(regs + r); }
static inline void ar_esc(uint32_t r, uint32_t v) { *(volatile uint32_t *)(regs + r) = v; }

static inline uint64_t tsc(void)
{
    uint32_t lo, hi;
    __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
    return (uint64_t)hi << 32 | lo;
}

static void ar_esperar_us(uint32_t us)
{
    uint32_t mhz = (hw_tsc_khz() + 999) / 1000;
    if (!mhz) { while (us--) porta_pausa(); return; }
    uint64_t fim = tsc() + (uint64_t)mhz * us;
    while (tsc() < fim) __asm__ volatile("pause");
}

static uint32_t agora(void) { return relogio_tiques(); }

/* Espera acotada a que (reg & mascara) == valor: true si llegó. */
static bool esperar_reg(uint32_t reg, uint32_t mascara, uint32_t valor, int intentos, uint32_t us)
{
    for (int n = 0; n < intentos; n++) {
        if ((AR_READ(A, reg) & mascara) == valor) return true;
        DELAY(us);
    }
    return false;
}

/* ------------------------------------------------------------ PCI */

static uint8_t cap_procurar(const pci_disp_t *d, uint8_t id)
{
    if (!(pci_le32(d, 0x04) & (1u << 20))) return 0;
    uint8_t c = (uint8_t)(pci_le32(d, 0x34) & 0xFC);
    for (int i = 0; c && i < 48; i++) {
        uint32_t cab = pci_le32(d, c);
        if ((cab & 0xFF) == id) return c;
        c = (uint8_t)((cab >> 8) & 0xFC);
    }
    return 0;
}

bool ar5008_procurar(void)
{
    if (achada) return true;
    pci_disp_t v[64];
    int n = pci_listar(v, 64);
    for (int i = 0; i < n; i++) {
        if (v[i].fabricante != 0x168c) continue;
        for (unsigned k = 0; k < nitems(ids); k++)
            if (v[i].modelo == ids[k].id) {
                pdev = v[i];
                achada = true;
                nome_pci = ids[k].nome;
                id_suportado = ids[k].suportado;
                inf.presente = true;
                klog("[AR5008] tarjeta Atheros %s (168c:%04x rev %02x) en %02x:%02x.%x%s\n", nome_pci, pdev.modelo,
                     pci_le32(&pdev, 0x08) & 0xff, pdev.barramento, pdev.dispositivo, pdev.funcao,
                     id_suportado ? " (driver experimental D511)" : " (familia reconocida, sin driver aún)");
                return true;
            }
    }
    return false;
}

const char *ar5008_nome(void) { return nome_pci; }

/* Solo memoria (sin bus maestro): basta para leer el SREV. */
static int pci_mapear(const char **motivo)
{
    uint8_t pm = cap_procurar(&pdev, 0x01);
    if (pm) {
        uint32_t x = pci_le32(&pdev, (uint8_t)(pm + 4));
        if (x & 3) {
            pci_escreve32(&pdev, (uint8_t)(pm + 4), x & ~0x8003u);   /* a D0, sin tocar el PME_Status */
            ar_esperar_us(20000);
        }
    }
    uint32_t bar = pci_le32(&pdev, 0x10);
    if (bar & 1) { *motivo = "la BAR0 no es de memoria"; return -1; }
    if ((bar & 6) == 4 && pci_le32(&pdev, 0x14) != 0) { *motivo = "la BAR0 está por encima de 4 GB"; return -1; }
    bar_fis = bar & ~0xFu;
    if (!bar_fis) { *motivo = "la BIOS no asignó la BAR0 (¿radio apagada al arrancar?)"; return -1; }
    uint32_t cmd = pci_le32(&pdev, 0x04) & 0xFFFF;
    pci_escreve32(&pdev, 0x04, (cmd | 0x2) | (1u << 10));   /* memoria, INTx fuera */
    if (!regs) regs = (volatile uint8_t *)janela_mapear_tipo(bar_fis, REGS_BYTES, PG_PCD | PG_PWT);
    if (!regs) { *motivo = "no se pudo mapear la ventana de registros"; return -1; }
    return 0;
}

/* El resto del PCI, ya con el chip confirmado: bus maestro, «retry timeout», latencia, sin ASPM. */
static void pci_ligar_dma(void)
{
    uint32_t r40 = pci_le32(&pdev, 0x40);
    if (r40 & 0xff00) pci_escreve32(&pdev, 0x40, r40 & ~0xff00u);
    uint32_t bhlc = pci_le32(&pdev, 0x0C);
    if ((bhlc & 0xff) == 0) bhlc |= 8;
    bhlc = (bhlc & ~0xff00u) | (168u << 8);
    pci_escreve32(&pdev, 0x0C, bhlc);
    uint32_t cmd = pci_le32(&pdev, 0x04) & 0xFFFF;
    pci_escreve32(&pdev, 0x04, cmd | 0x6 | (1u << 10));
    uint8_t ex = cap_procurar(&pdev, 0x10);
    if (ex) {
        uint32_t l = pci_le32(&pdev, (uint8_t)(ex + 0x10));
        pci_escreve32(&pdev, (uint8_t)(ex + 0x10), l & 0x0000FFFCu);
    }
}

/* ------------------------------------------------------------ energía y reinicio (athn.c) */

static int athn_reset(int cold)
{
    AR_WRITE(A, AR_RTC_FORCE_WAKE, AR_RTC_FORCE_WAKE_EN | AR_RTC_FORCE_WAKE_ON_INT);
    if (AR_READ(A, AR_INTR_SYNC_CAUSE) & (AR_INTR_SYNC_LOCAL_TIMEOUT | AR_INTR_SYNC_RADM_CPL_TIMEOUT)) {
        AR_WRITE(A, AR_INTR_SYNC_ENABLE, 0);
        AR_WRITE(A, AR_RC, AR_RC_HOSTIF | AR_RC_AHB);
    } else AR_WRITE(A, AR_RC, AR_RC_AHB);
    AR_WRITE(A, AR_RTC_RC, AR_RTC_RC_MAC_WARM | (cold ? AR_RTC_RC_MAC_COLD : 0));
    AR_WRITE_BARRIER(A);
    DELAY(50);
    AR_WRITE(A, AR_RTC_RC, 0);
    if (!esperar_reg(AR_RTC_RC, AR_RTC_RC_MAC_WARM | AR_RTC_RC_MAC_COLD, 0, 1000, 10)) return -1;
    AR_WRITE(A, AR_RC, 0);
    AR_WRITE_BARRIER(A);
    return 0;
}

static int reset_power_on(void)
{
    AR_WRITE(A, AR_RTC_FORCE_WAKE, AR_RTC_FORCE_WAKE_EN | AR_RTC_FORCE_WAKE_ON_INT);
    AR_WRITE(A, AR_RC, AR_RC_AHB);         /* que no quede DMA activo */
    AR_WRITE(A, AR_RTC_RESET, 0);
    AR_WRITE_BARRIER(A);
    DELAY(2);
    AR_WRITE(A, AR_RC, 0);
    AR_WRITE(A, AR_RTC_RESET, 1);
    if (!esperar_reg(AR_RTC_STATUS, AR_RTC_STATUS_M, AR_RTC_STATUS_ON, 1000, 10)) return -1;
    return athn_reset(0);
}

static void init_pll(void)
{
    /* AR9280 en adelante, 2,4 GHz: referencia /5 y divisor 0x2c. */
    AR_WRITE(A, AR_RTC_PLL_CONTROL, SM(AR_RTC_9160_PLL_REFDIV, 0x05) | SM(AR_RTC_9160_PLL_DIV, 0x2c));
    AR_WRITE_BARRIER(A);
    DELAY(100);
    AR_WRITE(A, AR_RTC_SLEEP_CLK, AR_RTC_FORCE_DERIVED_CLK);
    AR_WRITE_BARRIER(A);
}

static int set_power_awake(void)
{
    if ((AR_READ(A, AR_RTC_STATUS) & AR_RTC_STATUS_M) == AR_RTC_STATUS_SHUTDOWN) {
        if (reset_power_on() != 0) return -1;
        init_pll();
    }
    AR_SETBITS(A, AR_RTC_FORCE_WAKE, AR_RTC_FORCE_WAKE_EN);
    AR_WRITE_BARRIER(A);
    DELAY(50);
    int n;
    for (n = 0; n < 4000; n++) {
        if ((AR_READ(A, AR_RTC_STATUS) & AR_RTC_STATUS_M) == AR_RTC_STATUS_ON) break;
        DELAY(50);
        AR_SETBITS(A, AR_RTC_FORCE_WAKE, AR_RTC_FORCE_WAKE_EN);
    }
    if (n == 4000) return -1;
    AR_CLRBITS(A, AR_STA_ID1, AR_STA_ID1_PWR_SAV);
    AR_WRITE_BARRIER(A);
    return 0;
}

static void set_power_sleep(void)
{
    AR_SETBITS(A, AR_STA_ID1, AR_STA_ID1_PWR_SAV);
    AR_CLRBITS(A, AR_RTC_FORCE_WAKE, AR_RTC_FORCE_WAKE_EN);
    AR_WRITE(A, AR_RC, AR_RC_AHB | AR_RC_HOSTIF);
    AR_CLRBITS(A, AR_RTC_RESET, AR_RTC_RESET_EN);
    AR_WRITE_BARRIER(A);
}

static void config_pcie(void)
{
    for (int i = 0; i < ar9280_2_0_serdes.nvals; i++) AR_WRITE(A, ar9280_2_0_serdes.regs[i], ar9280_2_0_serdes.vals[i]);
    AR_WRITE_BARRIER(A);
    DELAY(1000);
    AR_SETBITS(A, AR_PCIE_PM_CTRL, AR_PCIE_PM_CTRL_ENA);
    AR_WRITE(A, AR_WA, AR9285_WA_DEFAULT);
    AR_WRITE_BARRIER(A);
}

/* ------------------------------------------------------------ ROM 4K (ar5008_read_rom) */

static int eep_word(void *ctx, uint32_t addr, uint16_t *val)
{
    (void)ctx;
    (void)AR_READ(A, AR_EEPROM_OFFSET(addr));
    for (int n = 0; n < 1000; n++) {
        uint32_t reg = AR_READ(A, AR_EEPROM_STATUS_DATA);
        if (!(reg & (AR_EEPROM_STATUS_DATA_BUSY | AR_EEPROM_STATUS_DATA_PROT_ACCESS))) {
            *val = (uint16_t)MS(reg, AR_EEPROM_STATUS_DATA_VAL);
            return 0;
        }
        DELAY(10);
    }
    *val = 0xffff;
    return -1;
}

static const char *rom_ler(void)
{
    uint16_t soma = 0;
    int r = a58_rom_ler(eep_word, (void *)0, AR9285_EEP_START_LOC, (int)sizeof eep, &eep, &soma);
    switch (r) {
    case A58_ROM_OK: break;
    case A58_ROM_SEM_MAGIA: return "la EEPROM no tiene la firma 0xA55A (¿sin EEPROM o no se lee?)";
    case A58_ROM_ERRO_LER: return "la EEPROM no contesta (lectura por palabras agotó la espera)";
    case A58_ROM_TROCADA: return "la EEPROM está en el otro orden de bytes (no soportado)";
    default:
        klog("[AR5008] suma de la ROM %04x (debe ser ffff)\n", soma);
        return "la suma de control de la EEPROM no cuadra";
    }
    int ver = (eep.baseEepHeader.version >> 12) & 0xf;
    eep_rev = eep.baseEepHeader.version & 0xfff;
    if (ver != AR_EEP_VER || eep_rev == 0) {
        klog("[AR5008] versión de ROM %d.%d no soportada\n", ver, eep_rev);
        return "versión de la EEPROM no soportada";
    }
    return (const char *)0;
}

/* ------------------------------------------------------------ GPIO (interruptor de radio) */

static int gpio_ler(int pin) { return (AR_READ(A, AR_GPIO_IN_OUT) >> (NGPIO_9285 + pin)) & 1; }

static void rfsilent_init(void)
{
    AR_SETBITS(A, AR_GPIO_INPUT_EN_VAL, AR_GPIO_INPUT_EN_VAL_RFSILENT_BB);
    uint32_t reg = AR_READ(A, AR_GPIO_INPUT_MUX2);
    reg = RW(reg, AR_GPIO_INPUT_MUX2_RFSILENT, 0);
    AR_WRITE(A, AR_GPIO_INPUT_MUX2, reg);
    reg = AR_READ(A, AR_GPIO_OE_OUT);
    reg &= ~(AR_GPIO_OE_OUT_DRV_M << (rfsilent_pin * 2));
    reg |= AR_GPIO_OE_OUT_DRV_NO << (rfsilent_pin * 2);
    AR_WRITE(A, AR_GPIO_OE_OUT, reg);
    AR_SETBITS(A, AR_PHY_TEST, AR_PHY_TEST_RFSILENT_BB);
    if (!rfsilent_invertido) AR_SETBITS(A, AR_GPIO_INTR_POL, AR_GPIO_INTR_POL_PIN(rfsilent_pin));
    AR_WRITE_BARRIER(A);
}

/* ------------------------------------------------------------ PHY (ar5008.c, ar9280.c, ar9285.c) */

static uint32_t synth_delay(void) { return MS(AR_READ(A, AR_PHY_RX_DELAY), AR_PHY_RX_DELAY_DELAY) / 10; }

static void set_phy(void)
{
    uint32_t phy = AR_READ(A, AR_PHY_TURBO) & AR_PHY_FC_ENABLE_DAC_FIFO;
    phy |= AR_PHY_FC_HT_EN | AR_PHY_FC_SHORT_GI_40 | AR_PHY_FC_SINGLE_HT_LTF1 | AR_PHY_FC_WALSH;
    AR_WRITE(A, AR_PHY_TURBO, phy);
    AR_WRITE(A, AR_2040_MODE, 0);
    AR_WRITE(A, AR_GTXTO, SM(AR_GTXTO_TIMEOUT_LIMIT, 25));
    AR_WRITE(A, AR_CST, SM(AR_CST_TIMEOUT_LIMIT, 15));
    AR_WRITE_BARRIER(A);
}

static void set_delta_slope(void)
{
    uint32_t coeff = (100u << 24) / freq_atual, e, m, reg;
    ar9485_delta_slope(coeff, &e, &m);
    reg = AR_READ(A, AR_PHY_TIMING3);
    reg = RW(reg, AR_PHY_TIMING3_DSC_EXP, e);
    reg = RW(reg, AR_PHY_TIMING3_DSC_MAN, m);
    AR_WRITE(A, AR_PHY_TIMING3, reg);
    coeff = (9 * coeff) / 10;
    ar9485_delta_slope(coeff, &e, &m);
    reg = AR_READ(A, AR_PHY_HALFGI);
    reg = RW(reg, AR_PHY_HALFGI_DSC_EXP, e);
    reg = RW(reg, AR_PHY_HALFGI_DSC_MAN, m);
    AR_WRITE(A, AR_PHY_HALFGI, reg);
    AR_WRITE_BARRIER(A);
}

static void init_chains(void)
{
    if (rxchainmask == 0x5 || txchainmask == 0x5) AR_SETBITS(A, AR_PHY_ANALOG_SWAP, AR_PHY_SWAP_ALT_CHAIN);
    AR_WRITE(A, AR_PHY_RX_CHAINMASK, rxchainmask);
    AR_WRITE(A, AR_PHY_CAL_CHAINMASK, rxchainmask);
    AR_WRITE(A, AR_SELFGEN_MASK, txchainmask);
    AR_WRITE_BARRIER(A);
}

/* ar9280_set_synth, 2,4 GHz. */
static void set_synth(void)
{
    uint32_t phy = AR_READ(A, AR9280_PHY_SYNTH_CONTROL) & ~0x3fffffffu;
    phy |= ((uint32_t)freq_atual << 16) / 15;
    phy |= AR9280_BMODE | AR9280_FRACMODE;
    uint32_t reg = AR_READ(A, AR_PHY_CCK_TX_CTRL);
    if (freq_atual == 2484) reg |= AR_PHY_CCK_TX_CTRL_JAPAN;
    else reg &= ~AR_PHY_CCK_TX_CTRL_JAPAN;
    AR_WRITE(A, AR_PHY_CCK_TX_CTRL, reg);
    AR_WRITE_BARRIER(A);
    AR_WRITE(A, AR9280_PHY_SYNTH_CONTROL, phy);
    AR_WRITE_BARRIER(A);
}

static void spur_mitigate(void)
{
    AR_CLRBITS(A, AR_PHY_FORCE_CLKEN_CCK, AR_PHY_FORCE_CLKEN_CCK_MRC_MUX);
    a58_spur_t s = a58_spur(freq_atual, eep.modalHeader.spurChans, AR_EEPROM_MODAL_SPURS);
    if (!s.ativo) return;
    klog("[AR5008] espuria a %d MHz del canal %u: mitigación activada\n", s.spur, canal_atual);
    AR_SETBITS(A, AR_PHY_TIMING_CTRL4_0, AR_PHY_TIMING_CTRL4_ENABLE_SPUR_RSSI | AR_PHY_TIMING_CTRL4_ENABLE_SPUR_FILTER |
                                         AR_PHY_TIMING_CTRL4_ENABLE_CHAN_MASK | AR_PHY_TIMING_CTRL4_ENABLE_PILOT_MASK);
    AR_WRITE(A, AR_PHY_SPUR_REG, AR_PHY_SPUR_REG_MASK_RATE_CNTL | AR_PHY_SPUR_REG_ENABLE_MASK_PPM |
                                 AR_PHY_SPUR_REG_MASK_RATE_SELECT | AR_PHY_SPUR_REG_ENABLE_VIT_SPUR_RSSI |
                                 SM(AR_PHY_SPUR_REG_SPUR_RSSI_THRESH, AR_SPUR_RSSI_THRESH));
    AR_WRITE(A, AR_PHY_TIMING11, s.timing11);
    AR_WRITE(A, AR_PHY_SFCORR_EXT, s.sfcorr_ext);
    AR_WRITE_BARRIER(A);
    a58_viterbi_t v = a58_viterbi(s.bin);
    AR_WRITE(A, AR_PHY_TIMING7, v.piloto[0]);
    AR_WRITE(A, AR_PHY_TIMING9, v.piloto[0]);
    AR_WRITE(A, AR_PHY_TIMING8, v.piloto[1]);
    AR_WRITE(A, AR_PHY_TIMING10, v.piloto[1]);
    AR_WRITE(A, AR_PHY_PILOT_MASK_01_30, v.piloto[2]);
    AR_WRITE(A, AR_PHY_CHANNEL_MASK_01_30, v.piloto[2]);
    AR_WRITE(A, AR_PHY_PILOT_MASK_31_60, v.piloto[3]);
    AR_WRITE(A, AR_PHY_CHANNEL_MASK_31_60, v.piloto[3]);
    AR_WRITE(A, AR_PHY_BIN_MASK_1, v.vit[0]);
    AR_WRITE(A, AR_PHY_VIT_MASK2_M_46_61, v.vit[0]);
    AR_WRITE(A, AR_PHY_BIN_MASK_2, v.vit[1]);
    AR_WRITE(A, AR_PHY_VIT_MASK2_M_31_45, v.vit[1]);
    AR_WRITE(A, AR_PHY_BIN_MASK_3, v.vit[2]);
    AR_WRITE(A, AR_PHY_VIT_MASK2_M_16_30, v.vit[2]);
    AR_WRITE(A, AR_PHY_MASK_CTL, v.vit[3]);
    AR_WRITE(A, AR_PHY_VIT_MASK2_M_00_15, v.vit[3]);
    AR_WRITE(A, AR_PHY_BIN_MASK2_1, v.vit[4]);
    AR_WRITE(A, AR_PHY_VIT_MASK2_P_15_01, v.vit[4]);
    AR_WRITE(A, AR_PHY_BIN_MASK2_2, v.vit[5]);
    AR_WRITE(A, AR_PHY_VIT_MASK2_P_30_16, v.vit[5]);
    AR_WRITE(A, AR_PHY_BIN_MASK2_3, v.vit[6]);
    AR_WRITE(A, AR_PHY_VIT_MASK2_P_45_31, v.vit[6]);
    AR_WRITE(A, AR_PHY_BIN_MASK2_4, v.vit[7]);
    AR_WRITE(A, AR_PHY_VIT_MASK2_P_61_46, v.vit[7]);
    AR_WRITE_BARRIER(A);
}

/* ar9285_init_from_rom (HT20). */
static void init_from_rom(void)
{
    const struct ar9285_modal_eep_header *m = &eep.modalHeader;
    const uint32_t off = 0x1000;
    uint32_t reg;
    AR_WRITE(A, AR_PHY_SWITCH_COM, m->antCtrlCommon);
    AR_WRITE(A, AR_PHY_SWITCH_CHAIN_0, m->antCtrlChain);
    reg = AR_READ(A, AR_PHY_TIMING_CTRL4_0);
    reg = RW(reg, AR_PHY_TIMING_CTRL4_IQCORR_Q_I_COFF, m->iqCalI);
    reg = RW(reg, AR_PHY_TIMING_CTRL4_IQCORR_Q_Q_COFF, m->iqCalQ);
    AR_WRITE(A, AR_PHY_TIMING_CTRL4_0, reg);
    if (eep_rev >= AR_EEP_MINOR_VER_3) {
        for (uint32_t o = 0; o <= off; o += off) {   /* la cadena 1 lleva los mismos valores que la 0 */
            reg = AR_READ(A, AR_PHY_GAIN_2GHZ + o);
            reg = RW(reg, AR_PHY_GAIN_2GHZ_XATTEN1_MARGIN, m->bswMargin);
            reg = RW(reg, AR_PHY_GAIN_2GHZ_XATTEN1_DB, m->bswAtten);
            reg = RW(reg, AR_PHY_GAIN_2GHZ_XATTEN2_MARGIN, m->xatten2Margin);
            reg = RW(reg, AR_PHY_GAIN_2GHZ_XATTEN2_DB, m->xatten2Db);
            AR_WRITE(A, AR_PHY_GAIN_2GHZ + o, reg);
        }
    }
    uint8_t txrx = eep_rev >= AR_EEP_MINOR_VER_3 ? m->txRxAtten : 23;   /* ROM < 14.3 */
    for (uint32_t o = 0; o <= off; o += off) {
        reg = AR_READ(A, AR_PHY_RXGAIN + o);
        reg = RW(reg, AR9280_PHY_RXGAIN_TXRX_ATTEN, txrx);
        reg = RW(reg, AR9280_PHY_RXGAIN_TXRX_MARGIN, m->rxTxMargin);
        AR_WRITE(A, AR_PHY_RXGAIN + o, reg);
    }
    if (m->version >= 3) {   /* diversidad de antena según la ROM */
        reg = AR_READ(A, AR_PHY_MULTICHAIN_GAIN_CTL);
        reg = RW(reg, AR9285_PHY_ANT_DIV_CTL_ALL, 0);
        reg = RW(reg, AR9285_PHY_ANT_DIV_CTL, (m->ob_234 >> 12) & 0x1);
        reg = RW(reg, AR9285_PHY_ANT_DIV_ALT_LNACONF, (m->db1_234 >> 12) & 0x3);
        reg = RW(reg, AR9285_PHY_ANT_DIV_MAIN_LNACONF, (m->db1_234 >> 14) & 0x3);
        reg = RW(reg, AR9285_PHY_ANT_DIV_ALT_GAINTB, (m->ob_234 >> 13) & 0x1);
        reg = RW(reg, AR9285_PHY_ANT_DIV_MAIN_GAINTB, (m->ob_234 >> 14) & 0x1);
        AR_WRITE(A, AR_PHY_MULTICHAIN_GAIN_CTL, reg);
        (void)AR_READ(A, AR_PHY_MULTICHAIN_GAIN_CTL);
        reg = AR_READ(A, AR_PHY_CCK_DETECT);
        if (m->ob_234 & (1 << 15)) reg |= AR_PHY_CCK_DETECT_BB_ENABLE_ANT_FAST_DIV;
        else reg &= ~AR_PHY_CCK_DETECT_BB_ENABLE_ANT_FAST_DIV;
        AR_WRITE(A, AR_PHY_CCK_DETECT, reg);
        (void)AR_READ(A, AR_PHY_CCK_DETECT);
    }
    uint8_t ob[5], db1[5], db2[5];
    a58_rom4k_obdb(m, ob, db1, db2);
    reg = AR_READ(A, AR9285_AN_RF2G3);
    reg = RW(reg, AR9285_AN_RF2G3_OB_0, ob[0]);
    reg = RW(reg, AR9285_AN_RF2G3_OB_1, ob[1]);
    reg = RW(reg, AR9285_AN_RF2G3_OB_2, ob[2]);
    reg = RW(reg, AR9285_AN_RF2G3_OB_3, ob[3]);
    reg = RW(reg, AR9285_AN_RF2G3_OB_4, ob[4]);
    reg = RW(reg, AR9285_AN_RF2G3_DB1_0, db1[0]);
    reg = RW(reg, AR9285_AN_RF2G3_DB1_1, db1[1]);
    reg = RW(reg, AR9285_AN_RF2G3_DB1_2, db1[2]);
    AR_WRITE(A, AR9285_AN_RF2G3, reg);
    AR_WRITE_BARRIER(A);
    DELAY(100);
    reg = AR_READ(A, AR9285_AN_RF2G4);
    reg = RW(reg, AR9285_AN_RF2G4_DB1_3, db1[3]);
    reg = RW(reg, AR9285_AN_RF2G4_DB1_4, db1[4]);
    reg = RW(reg, AR9285_AN_RF2G4_DB2_0, db2[0]);
    reg = RW(reg, AR9285_AN_RF2G4_DB2_1, db2[1]);
    reg = RW(reg, AR9285_AN_RF2G4_DB2_2, db2[2]);
    reg = RW(reg, AR9285_AN_RF2G4_DB2_3, db2[3]);
    reg = RW(reg, AR9285_AN_RF2G4_DB2_4, db2[4]);
    AR_WRITE(A, AR9285_AN_RF2G4, reg);
    AR_WRITE_BARRIER(A);
    DELAY(100);
    reg = AR_READ(A, AR_PHY_SETTLING);
    reg = RW(reg, AR_PHY_SETTLING_SWITCH, m->switchSettling);
    AR_WRITE(A, AR_PHY_SETTLING, reg);
    reg = AR_READ(A, AR_PHY_DESIRED_SZ);
    reg = RW(reg, AR_PHY_DESIRED_SZ_ADC, m->adcDesiredSize);
    AR_WRITE(A, AR_PHY_DESIRED_SZ, reg);
    reg = SM(AR_PHY_RF_CTL4_TX_END_XPAA_OFF, m->txEndToXpaOff) | SM(AR_PHY_RF_CTL4_TX_END_XPAB_OFF, m->txEndToXpaOff) |
          SM(AR_PHY_RF_CTL4_FRAME_XPAA_ON, m->txFrameToXpaOn) | SM(AR_PHY_RF_CTL4_FRAME_XPAB_ON, m->txFrameToXpaOn);
    AR_WRITE(A, AR_PHY_RF_CTL4, reg);
    reg = AR_READ(A, AR_PHY_RF_CTL3);
    reg = RW(reg, AR_PHY_TX_END_TO_A2_RX_ON, m->txEndToRxOn);
    AR_WRITE(A, AR_PHY_RF_CTL3, reg);
    reg = AR_READ(A, AR_PHY_CCA(0));
    reg = RW(reg, AR9280_PHY_CCA_THRESH62, m->thresh62);
    AR_WRITE(A, AR_PHY_CCA(0), reg);
    reg = AR_READ(A, AR_PHY_EXT_CCA0);
    reg = RW(reg, AR_PHY_EXT_CCA0_THRESH62, m->thresh62);
    AR_WRITE(A, AR_PHY_EXT_CCA0, reg);
    if (eep_rev >= AR_EEP_MINOR_VER_2) {
        reg = AR_READ(A, AR_PHY_RF_CTL2);
        reg = RW(reg, AR_PHY_TX_END_PA_ON, m->txFrameToPaOn);
        reg = RW(reg, AR_PHY_TX_END_DATA_START, m->txFrameToDataStart);
        AR_WRITE(A, AR_PHY_RF_CTL2, reg);
    }
    AR_WRITE_BARRIER(A);
}

/* ar9285_set_power_calib: tabla PDADC del canal. */
static void set_power_calib(void)
{
    uint8_t boundaries[AR_PD_GAINS_IN_MASK], pdadcs[AR_NUM_PDADC_VALUES], xpd[AR9285_NUM_PD_GAINS] = { 0, 0 };
    uint8_t overlap = eep_rev < AR_EEP_MINOR_VER_2 ? (uint8_t)MS(AR_READ(A, AR_PHY_TPCRG5), AR_PHY_TPCRG5_PD_GAIN_OVERLAP)
                                                   : eep.modalHeader.pdGainOverlap;
    int nx = 0;
    for (int i = AR9285_PD_GAINS_IN_MASK - 1; i >= 0 && nx < AR9285_NUM_PD_GAINS; i--)
        if (eep.modalHeader.xpdGain & (1 << i)) xpd[nx++] = (uint8_t)i;
    if (nx == 0) { klog("[AR5008] la ROM no marca ninguna ganancia del detector (xpdGain=0): potencia sin tabla\n"); return; }
    uint32_t reg = AR_READ(A, AR_PHY_TPCRG1);
    reg = RW(reg, AR_PHY_TPCRG1_NUM_PD_GAIN, (uint32_t)(nx - 1));
    reg = RW(reg, AR_PHY_TPCRG1_PD_GAIN_1, xpd[0]);
    reg = RW(reg, AR_PHY_TPCRG1_PD_GAIN_2, xpd[1]);
    AR_WRITE(A, AR_PHY_TPCRG1, reg);
    /* Los dos «piers» de la ROM que rodean al canal (athn copia el bajo en los dos; aquí, cada uno el suyo). */
    uint8_t fbin = ar9485_chan2fbin(freq_atual);
    int lo, hi;
    ar9485_pier_ival(fbin, eep.calFreqPier2G, AR9285_NUM_2G_CAL_PIERS, &lo, &hi);
    a58_pier_t lp, hp;
    memset(&lp, 0, sizeof lp);
    memset(&hp, 0, sizeof hp);
    lp.fbin = eep.calFreqPier2G[lo];
    hp.fbin = eep.calFreqPier2G[hi];
    for (int i = 0; i < nx; i++)
        for (int j = 0; j < AR9285_PD_GAIN_ICEPTS; j++) {
            lp.pwr[i][j] = eep.calPierData2G[lo].pwrPdg[i][j];
            lp.vpd[i][j] = eep.calPierData2G[lo].vpdPdg[i][j];
            hp.pwr[i][j] = eep.calPierData2G[hi].pwrPdg[i][j];
            hp.vpd[i][j] = eep.calPierData2G[hi].vpdPdg[i][j];
        }
    a58_pdadcs(fbin, &lp, &hp, nx, AR9285_PD_GAIN_ICEPTS, overlap, AR9285_PD_GAIN_BOUNDARY_DEFAULT, boundaries, pdadcs);
    reg = SM(AR_PHY_TPCRG5_PD_GAIN_OVERLAP, overlap) | SM(AR_PHY_TPCRG5_PD_GAIN_BOUNDARY_1, boundaries[0]) |
          SM(AR_PHY_TPCRG5_PD_GAIN_BOUNDARY_2, boundaries[1]) | SM(AR_PHY_TPCRG5_PD_GAIN_BOUNDARY_3, boundaries[2]) |
          SM(AR_PHY_TPCRG5_PD_GAIN_BOUNDARY_4, boundaries[3]);
    AR_WRITE(A, AR_PHY_TPCRG5, reg);
    for (int i = 0; i < AR_NUM_PDADC_VALUES; i += 4)
        AR_WRITE(A, AR_PHY_PDADC_TBL_BASE + (uint32_t)i,
                 (uint32_t)pdadcs[i] | (uint32_t)pdadcs[i + 1] << 8 | (uint32_t)pdadcs[i + 2] << 16 | (uint32_t)pdadcs[i + 3] << 24);
    AR_WRITE_BARRIER(A);
}

static void write_txpower(const int16_t *p)
{
#define P6(i) ((uint32_t)(p[i] & 0x3f))
    AR_WRITE(A, AR_PHY_POWER_TX_RATE1, P6(ATHN_POWER_OFDM18) << 24 | P6(ATHN_POWER_OFDM12) << 16 | P6(ATHN_POWER_OFDM9) << 8 | P6(ATHN_POWER_OFDM6));
    AR_WRITE(A, AR_PHY_POWER_TX_RATE2, P6(ATHN_POWER_OFDM54) << 24 | P6(ATHN_POWER_OFDM48) << 16 | P6(ATHN_POWER_OFDM36) << 8 | P6(ATHN_POWER_OFDM24));
    AR_WRITE(A, AR_PHY_POWER_TX_RATE3, P6(ATHN_POWER_CCK2_SP) << 24 | P6(ATHN_POWER_CCK2_LP) << 16 | P6(ATHN_POWER_XR) << 8 | P6(ATHN_POWER_CCK1_LP));
    AR_WRITE(A, AR_PHY_POWER_TX_RATE4, P6(ATHN_POWER_CCK11_SP) << 24 | P6(ATHN_POWER_CCK11_LP) << 16 | P6(ATHN_POWER_CCK55_SP) << 8 | P6(ATHN_POWER_CCK55_LP));
    AR_WRITE(A, AR_PHY_POWER_TX_RATE5, P6(ATHN_POWER_HT20(3)) << 24 | P6(ATHN_POWER_HT20(2)) << 16 | P6(ATHN_POWER_HT20(1)) << 8 | P6(ATHN_POWER_HT20(0)));
    AR_WRITE(A, AR_PHY_POWER_TX_RATE6, P6(ATHN_POWER_HT20(7)) << 24 | P6(ATHN_POWER_HT20(6)) << 16 | P6(ATHN_POWER_HT20(5)) << 8 | P6(ATHN_POWER_HT20(4)));
    AR_WRITE(A, AR_PHY_POWER_TX_RATE7, P6(ATHN_POWER_HT40(3)) << 24 | P6(ATHN_POWER_HT40(2)) << 16 | P6(ATHN_POWER_HT40(1)) << 8 | P6(ATHN_POWER_HT40(0)));
    AR_WRITE(A, AR_PHY_POWER_TX_RATE8, P6(ATHN_POWER_HT40(7)) << 24 | P6(ATHN_POWER_HT40(6)) << 16 | P6(ATHN_POWER_HT40(5)) << 8 | P6(ATHN_POWER_HT40(4)));
    AR_WRITE(A, AR_PHY_POWER_TX_RATE9, P6(ATHN_POWER_OFDM_EXT) << 24 | P6(ATHN_POWER_CCK_EXT) << 16 | P6(ATHN_POWER_OFDM_DUP) << 8 | P6(ATHN_POWER_CCK_DUP));
    AR_WRITE_BARRIER(A);
#undef P6
}

/* ar9285_set_txpower (HT20). */
static void set_txpower(void)
{
    uint8_t cck[4], ofdm[4], ht20[8];
    int16_t power[ATHN_POWER_COUNT];
    set_power_calib();
    uint8_t fbin = ar9485_chan2fbin(freq_atual);
    a58_tpow(fbin, (const uint8_t *)eep.calTargetPowerCck, (int)sizeof(struct ar_cal_target_power_leg),
             AR9285_NUM_2G_CCK_TARGET_POWERS, 4, cck);
    a58_tpow(fbin, (const uint8_t *)eep.calTargetPower2G, (int)sizeof(struct ar_cal_target_power_leg),
             AR9285_NUM_2G_20_TARGET_POWERS, 4, ofdm);
    a58_tpow(fbin, (const uint8_t *)eep.calTargetPower2GHT20, (int)sizeof(struct ar_cal_target_power_ht),
             AR9285_NUM_2G_20_TARGET_POWERS, 8, ht20);
    memset(power, 0, sizeof power);
    power[ATHN_POWER_OFDM6] = power[ATHN_POWER_OFDM9] = power[ATHN_POWER_OFDM12] = power[ATHN_POWER_OFDM18] =
        power[ATHN_POWER_OFDM24] = ofdm[0];
    power[ATHN_POWER_OFDM36] = ofdm[1];
    power[ATHN_POWER_OFDM48] = ofdm[2];
    power[ATHN_POWER_OFDM54] = ofdm[3];
    power[ATHN_POWER_XR] = ofdm[0];
    power[ATHN_POWER_CCK1_LP] = cck[0];
    power[ATHN_POWER_CCK2_LP] = power[ATHN_POWER_CCK2_SP] = cck[1];
    power[ATHN_POWER_CCK55_LP] = power[ATHN_POWER_CCK55_SP] = cck[2];
    power[ATHN_POWER_CCK11_LP] = power[ATHN_POWER_CCK11_SP] = cck[3];
    for (int i = 0; i < 8; i++) power[ATHN_POWER_HT20(i)] = ht20[i];
    for (int i = 0; i < ATHN_POWER_COUNT; i++) {
        power[i] = (int16_t)(power[i] - AR_PWR_TABLE_OFFSET_DB * 2);   /* en medios dB */
        if (power[i] > AR_MAX_RATE_POWER) power[i] = AR_MAX_RATE_POWER;
    }
    write_txpower(power);
}

/* ar5008_hw_init para el AR9285 en 2,4 GHz HT20. */
static void hw_init(void)
{
    const struct athn_ini *ini = &ar9285_1_2_ini;
    AR_WRITE(A, AR_PHY(0), 0x00000007);
    AR_WRITE(A, AR_PHY_ADC_SERIAL_CTL, AR_PHY_SEL_EXTERNAL_RADIO);
    AR_WRITE(A, AR_PHY_ADC_SERIAL_CTL, AR_PHY_SEL_INTERNAL_ADDAC);
    for (int i = 0; i < ini->nregs; i++) {
        AR_WRITE(A, ini->regs[i], ini->vals_2g20[i]);
        if (AR_IS_ANALOG_REG(ini->regs[i])) { AR_WRITE_BARRIER(A); DELAY(100); }
        if ((i & 0x1f) == 0) DELAY(1);
    }
    AR_WRITE_BARRIER(A);
    for (int i = 0; i < tx_gain->nregs; i++) AR_WRITE(A, tx_gain->regs[i], tx_gain->vals_2g[i]);
    AR_WRITE_BARRIER(A);
    for (int i = 0; i < ini->ncmregs; i++) {
        AR_WRITE(A, ini->cmregs[i], ini->cmvals[i]);
        if (AR_IS_ANALOG_REG(ini->cmregs[i])) { AR_WRITE_BARRIER(A); DELAY(100); }
        if ((i & 0x1f) == 0) DELAY(1);
    }
    AR_WRITE_BARRIER(A);
    AR_SETBITS(A, AR_DIAG_SW, AR_DIAG_RX_DIS | AR_DIAG_RX_ABORT);
    uint32_t reg = AR_READ(A, AR_PCU_MISC_MODE2);
    reg &= ~AR_PCU_MISC_MODE2_HWWAR1;   /* arreglo de la corrupción ocasional de datos recibidos */
    AR_WRITE(A, AR_PCU_MISC_MODE2, reg);
    AR_WRITE_BARRIER(A);
    set_phy();
    init_chains();
    set_txpower();
}

/* ------------------------------------------------------------ calibración (ar9285.c, ar5008.c) */

static void pa_calib(void)
{
    static const uint16_t salvar[] = { AR9285_AN_TOP3, AR9285_AN_RXTXBB1, AR9285_AN_RF2G1, AR9285_AN_RF2G2,
                                       AR9285_AN_TOP2, AR9285_AN_RF2G8, AR9285_AN_RF2G7 };
    uint32_t svg[7], reg, ccomp;
    if (alta_potencia) return;   /* las versiones de alta potencia no la necesitan */
    for (unsigned i = 0; i < nitems(salvar); i++) svg[i] = AR_READ(A, salvar[i]);
    AR_CLRBITS(A, AR9285_AN_RF2G6, 1);
    AR_SETBITS(A, AR_PHY(2), 1 << 27);
    AR_SETBITS(A, AR9285_AN_TOP3, AR9285_AN_TOP3_PWDDAC);
    AR_SETBITS(A, AR9285_AN_RXTXBB1, AR9285_AN_RXTXBB1_PDRXTXBB1);
    AR_SETBITS(A, AR9285_AN_RXTXBB1, AR9285_AN_RXTXBB1_PDV2I);
    AR_SETBITS(A, AR9285_AN_RXTXBB1, AR9285_AN_RXTXBB1_PDDACIF);
    AR_CLRBITS(A, AR9285_AN_RF2G2, AR9285_AN_RF2G2_OFFCAL);
    AR_CLRBITS(A, AR9285_AN_RF2G7, AR9285_AN_RF2G7_PWDDB);
    AR_CLRBITS(A, AR9285_AN_RF2G1, AR9285_AN_RF2G1_ENPACAL);
    AR_CLRBITS(A, AR9285_AN_RF2G1, AR9285_AN_RF2G1_PDPADRV1);
    AR_CLRBITS(A, AR9285_AN_RF2G1, AR9285_AN_RF2G1_PDPADRV2);
    AR_CLRBITS(A, AR9285_AN_RF2G1, AR9285_AN_RF2G1_PDPAOUT);
    reg = AR_READ(A, AR9285_AN_RF2G8);
    AR_WRITE(A, AR9285_AN_RF2G8, RW(reg, AR9285_AN_RF2G8_PADRVGN2TAB0, 7));
    reg = AR_READ(A, AR9285_AN_RF2G7);
    AR_WRITE(A, AR9285_AN_RF2G7, RW(reg, AR9285_AN_RF2G7_PADRVGN2TAB0, 0));
    reg = AR_READ(A, AR9285_AN_RF2G6);
    ccomp = MS(reg, AR9285_AN_RF2G6_CCOMP);
    AR_WRITE(A, AR9285_AN_RF2G6, RW(reg, AR9285_AN_RF2G6_CCOMP, 0xf));
    AR_WRITE(A, AR9285_AN_TOP2, AR9285_AN_TOP2_DEFAULT);
    AR_WRITE_BARRIER(A);
    DELAY(30);
    AR_CLRBITS(A, AR9285_AN_RF2G6, AR9285_AN_RF2G6_OFFS_6_1);
    AR_CLRBITS(A, AR9285_AN_RF2G3, AR9285_AN_RF2G3_PDVCCOMP);
    for (int i = 6; i >= 1; i--) {
        AR_SETBITS(A, AR9285_AN_RF2G6, AR9285_AN_RF2G6_OFFS(i));
        AR_WRITE_BARRIER(A);
        DELAY(1);
        if (AR_READ(A, AR9285_AN_RF2G9) & AR9285_AN_RXTXBB1_SPARE9) AR_SETBITS(A, AR9285_AN_RF2G6, AR9285_AN_RF2G6_OFFS(i));
        else AR_CLRBITS(A, AR9285_AN_RF2G6, AR9285_AN_RF2G6_OFFS(i));
    }
    AR_SETBITS(A, AR9285_AN_RF2G3, AR9285_AN_RF2G3_PDVCCOMP);
    AR_WRITE_BARRIER(A);
    DELAY(1);
    if (AR_READ(A, AR9285_AN_RF2G9) & AR9285_AN_RXTXBB1_SPARE9) AR_SETBITS(A, AR9285_AN_RF2G3, AR9285_AN_RF2G3_PDVCCOMP);
    else AR_CLRBITS(A, AR9285_AN_RF2G3, AR9285_AN_RF2G3_PDVCCOMP);
    AR_WRITE_BARRIER(A);
    AR_SETBITS(A, AR9285_AN_RF2G6, 1);
    AR_CLRBITS(A, AR_PHY(2), 1 << 27);
    for (unsigned i = 0; i < nitems(salvar); i++) AR_WRITE(A, salvar[i], svg[i]);
    reg = AR_READ(A, AR9285_AN_RF2G6);
    AR_WRITE(A, AR9285_AN_RF2G6, RW(reg, AR9285_AN_RF2G6_CCOMP, ccomp));
    AR_WRITE_BARRIER(A);
}

/* Calibración de fuga de portadora (ar9285_cl_cal, HT20). */
static int cl_cal(void)
{
    AR_SETBITS(A, AR_PHY_CL_CAL_CTL, AR_PHY_CL_CAL_ENABLE);
    AR_CLRBITS(A, AR_PHY_ADC_CTL, AR_PHY_ADC_CTL_OFF_PWDADC);
    AR_SETBITS(A, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_FLTR_CAL);
    AR_SETBITS(A, AR_PHY_TPCRG1, AR_PHY_TPCRG1_PD_CAL_ENABLE);
    AR_SETBITS(A, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_CAL);
    bool ok = esperar_reg(AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_CAL, 0, 10000, 10);   /* hasta 100 ms */
    AR_SETBITS(A, AR_PHY_ADC_CTL, AR_PHY_ADC_CTL_OFF_PWDADC);
    AR_CLRBITS(A, AR_PHY_CL_CAL_CTL, AR_PHY_CL_CAL_ENABLE);
    AR_CLRBITS(A, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_FLTR_CAL);
    AR_WRITE_BARRIER(A);
    return ok ? 0 : -1;
}

static int init_calib(void)
{
    if (cl_cal() != 0) { klog("[AR5008] la calibración de fuga de portadora no termina (AGC_CONTROL %08x)\n", AR_READ(A, AR_PHY_AGC_CONTROL)); return -1; }
    /* Arreglo de alta temperatura: si muchos coeficientes salen a cero, se repite con otra corriente. */
    uint32_t reg = AR_READ(A, AR_PHY_TX_PWRCTRL7), mask = 0;
    int maxgain = (int)MS(reg, AR_PHY_TX_PWRCTRL_TX_GAIN_TAB_MAX), nclcs = 0, thresh = 0;
    for (int i = 0; i <= maxgain && i < 32; i++) {
        uint32_t clc = MS(AR_READ(A, AR_PHY_TX_GAIN_TBL(i)), AR_PHY_TX_GAIN_CLC);
        if (!(mask & (1u << clc))) { mask |= 1u << clc; nclcs++; }
    }
    for (int i = 0; i < nclcs; i++) {
        reg = AR_READ(A, AR_PHY_CLC_TBL(i));
        if (MS(reg, AR_PHY_CLC_I0) == 0) thresh++;
        if (MS(reg, AR_PHY_CLC_Q0) == 0) thresh++;
    }
    if (thresh > AR9285_CL_CAL_REDO_THRESH) {
        uint32_t svg = reg = AR_READ(A, AR9285_AN_RF2G5);
        reg = RW(reg, AR9285_AN_RF2G5_IC50TX, (AR_READ(A, AR_AN_SYNTH9) & 0x7) == 0x1 ? 0x5 : 0x4);
        AR_WRITE(A, AR9285_AN_RF2G5, reg);
        AR_WRITE_BARRIER(A);
        int e = cl_cal();
        AR_WRITE(A, AR9285_AN_RF2G5, svg);
        AR_WRITE_BARRIER(A);
        if (e != 0) return -1;
    }
    if (AR_SREV_9285_11_OR_LATER(sc)) { pa_calib(); cal_pa_em = agora(); }
    AR_SETBITS(A, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NF);   /* primera calibración del ruido de fondo */
    AR_WRITE_BARRIER(A);
    return 0;
}

static int16_t sext9(uint32_t v) { return (int16_t)(((v) ^ 0x100) - 0x100); }

static void nf_escrever(int16_t nf, int16_t nfe)
{
    uint32_t reg = AR_READ(A, AR_PHY_CCA(0));
    AR_WRITE(A, AR_PHY_CCA(0), RW(reg, AR_PHY_MAXCCA_PWR, (uint32_t)nf));
    reg = AR_READ(A, AR_PHY_EXT_CCA(0));
    AR_WRITE(A, AR_PHY_EXT_CCA(0), RW(reg, AR_PHY_EXT_MAXCCA_PWR, (uint32_t)nfe));
    AR_WRITE_BARRIER(A);
}

static int nf_obter(void)
{
    if (AR_READ(A, AR_PHY_AGC_CONTROL) & AR_PHY_AGC_CONTROL_NF) return 0;
    nf_hist[nf_hist_cur][0] = sext9(MS(AR_READ(A, AR_PHY_CCA(0)), AR9280_PHY_MINCCA_PWR));
    nf_hist[nf_hist_cur][1] = sext9(MS(AR_READ(A, AR_PHY_EXT_CCA(0)), AR9280_PHY_EXT_MINCCA_PWR));
    if (++nf_hist_cur >= 5) nf_hist_cur = 0;
    return 1;
}

static int16_t nf_capar(int nf)
{
    if (nf == 0 || nf == -1) return AR_DEFAULT_NOISE_FLOOR;
    if (nf < AR9285_PHY_CCA_MIN_GOOD_VAL_2GHZ) return AR9285_PHY_CCA_MIN_GOOD_VAL_2GHZ;
    if (nf > AR9285_PHY_CCA_MAX_GOOD_VAL_2GHZ) return AR9285_PHY_CCA_MAX_GOOD_VAL_2GHZ;
    return (int16_t)nf;
}

static int nf_mediana(const int *v, int n)
{
    if (n <= 1) return v[0];
    int s[5];
    for (int i = 0; i < n; i++) s[i] = v[i];
    for (int i = 0; i < n; i++)
        for (int j = 1; j < n - i; j++)
            if (s[j] > s[j - 1]) { int t = s[j]; s[j] = s[j - 1]; s[j - 1] = t; }
    return s[n / 2];
}

static void nf_filtrar(void)
{
    int v[5], ve[5], cur = nf_hist_cur > 0 ? nf_hist_cur - 1 : 4;
    for (int n = 0; n < nf_hist_n; n++) {
        v[n] = nf_hist[cur][0];
        ve[n] = nf_hist[cur][1];
        if (++cur >= 5) cur = 0;
    }
    nf_priv = nf_capar(nf_mediana(v, nf_hist_n));
    nf_ext_priv = nf_capar(nf_mediana(ve, nf_hist_n));
}

/* ar5008_apply_noisefloor + ar5008_bb_load_noisefloor. */
static void nf_aplicar(void)
{
    uint32_t agc = AR_READ(A, AR_PHY_AGC_CONTROL) &
                   (AR_PHY_AGC_CONTROL_NF | AR_PHY_AGC_CONTROL_ENABLE_NF | AR_PHY_AGC_CONTROL_NO_UPDATE_NF);
    if (agc & AR_PHY_AGC_CONTROL_NF) { AR_CLRBITS(A, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NF); AR_WRITE_BARRIER(A); }
    nf_escrever((int16_t)(nf_priv * 2), (int16_t)(nf_ext_priv * 2));
    AR_CLRBITS(A, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_ENABLE_NF);
    AR_CLRBITS(A, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NO_UPDATE_NF);
    AR_SETBITS(A, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NF);
    if (esperar_reg(AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NF, 0, 1000, 50))
        nf_escrever(AR_DEFAULT_NOISE_FLOOR, AR_DEFAULT_NOISE_FLOOR);
    else klog("[AR5008] no se pudo cargar el ruido de fondo\n");
    if (agc & AR_PHY_AGC_CONTROL_NF) { AR_SETBITS(A, AR_PHY_AGC_CONTROL, agc); AR_WRITE_BARRIER(A); }
}

static void nf_comecar(bool zerar)
{
    if (zerar) nf_hist_n = 0;
    nf_pendente = true;
    cal_nf_em = agora();
    AR_SETBITS(A, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_ENABLE_NF);
    AR_SETBITS(A, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NO_UPDATE_NF);
    AR_SETBITS(A, AR_PHY_AGC_CONTROL, AR_PHY_AGC_CONTROL_NF);
    AR_WRITE_BARRIER(A);
}

static void iq_comecar(void)
{
    uint32_t reg = AR_READ(A, AR_PHY_TIMING_CTRL4_0);
    AR_WRITE(A, AR_PHY_TIMING_CTRL4_0, RW(reg, AR_PHY_TIMING_CTRL4_IQCAL_LOG_COUNT_MAX, 10));
    AR_WRITE(A, AR_PHY_CALMODE, AR_PHY_CALMODE_IQ);
    AR_SETBITS(A, AR_PHY_TIMING_CTRL4_0, AR_PHY_TIMING_CTRL4_DO_CAL);
    AR_WRITE_BARRIER(A);
    iq_ativo = true;
    cal_iq_em = agora();
}

static void iq_terminar(void)
{
    iq_ativo = false;
    cal_iq_em = agora();
    uint32_t pi = 0, pq = 0;
    int32_t corr = 0;
    for (int i = 0; i < AR_MAX_CHAINS; i++) {   /* se leen todas: se borran al leer */
        uint32_t a = AR_READ(A, AR_PHY_CAL_MEAS_0(i)), b = AR_READ(A, AR_PHY_CAL_MEAS_1(i));
        int32_t c = (int32_t)AR_READ(A, AR_PHY_CAL_MEAS_2(i));
        if (i == 0) { pi = a; pq = b; corr = c; }
    }
    uint32_t ic;
    int32_t qc;
    if (!a58_iq_coef(pi, pq, corr, &ic, &qc)) return;
    uint32_t reg = AR_READ(A, AR_PHY_TIMING_CTRL4(0));
    reg = RW(reg, AR_PHY_TIMING_CTRL4_IQCORR_Q_I_COFF, ic);
    reg = RW(reg, AR_PHY_TIMING_CTRL4_IQCORR_Q_Q_COFF, (uint32_t)qc);
    AR_WRITE(A, AR_PHY_TIMING_CTRL4(0), reg);
    AR_SETBITS(A, AR_PHY_TIMING_CTRL4_0, AR_PHY_TIMING_CTRL4_IQCORR_ENABLE);
    AR_WRITE_BARRIER(A);
}

/* ------------------------------------------------------------ colas y DMA */

static int dma_alocar(void)
{
    if (dma_pronto) return 0;
    txd_fis = memfisica_alocar();
    rxd_fis = memfisica_alocar();
    if (!txd_fis || !rxd_fis) return -1;
    memset((void *)txd_fis, 0, 4096);
    memset((void *)rxd_fis, 0, 4096);
    txd = (struct ar_tx_desc *)txd_fis;
    rxd = (struct ar_rx_desc *)rxd_fis;
    for (int i = 0; i < N_TX; i++)
        if (!(txb_fis[i] = memfisica_alocar())) return -1;
    for (int i = 0; i < N_RX; i++)
        if (!(rxb_fis[i] = memfisica_alocar())) return -1;
    dma_pronto = true;
    return 0;
}

static uint32_t rxd_dir(int i) { return rxd_fis + (uint32_t)i * (uint32_t)sizeof(struct ar_rx_desc); }

/* ar5008_rx_enable: lista enlazada de todos los descriptores. */
static void rx_habilitar(void)
{
    for (int i = 0; i < N_RX; i++) {
        struct ar_rx_desc *ds = &rxd[i];
        memset(ds, 0, sizeof *ds);
        ds->ds_data = rxb_fis[i];
        ds->ds_ctl1 = SM(AR_RXC1_BUF_LEN, BUF_RX);
        if (i > 0) rxd[i - 1].ds_link = rxd_dir(i);
    }
    rx_cab = 0;
    rx_cauda = N_RX - 1;
    __asm__ volatile("" ::: "memory");
    AR_WRITE(A, AR_RXDP, rxd_dir(0));
    AR_WRITE(A, AR_CR, AR_CR_RXE);
    AR_WRITE_BARRIER(A);
}

static void set_rxfilter(uint32_t f)
{
    AR_WRITE(A, AR_RX_FILTER, f);
    AR_WRITE(A, AR_PHY_ERR, 0);
    AR_CLRBITS(A, AR_RXCFG, AR_RXCFG_ZLFDMA);
    AR_WRITE_BARRIER(A);
}

static uint32_t filtro_atual(void)
{
    return AR_RX_FILTER_UCAST | AR_RX_FILTER_BCAST | AR_RX_FILTER_MCAST | AR_RX_FILTER_COMPR_BAR | AR_RX_FILTER_BEACON;
}

static void set_opmode(void)
{
    uint32_t reg = AR_READ(A, AR_STA_ID1);
    reg &= ~(AR_STA_ID1_ADHOC | AR_STA_ID1_STA_AP);
    reg |= AR_STA_ID1_KSRCH_MODE;
    AR_WRITE(A, AR_STA_ID1, reg);
    AR_WRITE_BARRIER(A);
}

static void rx_comecar(void)
{
    rx_habilitar();
    set_rxfilter(filtro_atual());
    AR_WRITE(A, AR_BSSMSKL, 0xffffffff);
    AR_WRITE(A, AR_BSSMSKU, 0xffff);
    set_opmode();
    AR_WRITE(A, AR_MCAST_FIL0, 0xffffffff);
    AR_WRITE(A, AR_MCAST_FIL1, 0xffffffff);
    AR_WRITE(A, AR_FILT_OFDM, 0);
    AR_WRITE(A, AR_FILT_CCK, 0);
    AR_WRITE(A, AR_MIBC, 0);
    AR_WRITE(A, AR_PHY_ERR_MASK_1, AR_PHY_ERR_OFDM_TIMING);
    AR_WRITE(A, AR_PHY_ERR_MASK_2, AR_PHY_ERR_CCK_TIMING);
    AR_WRITE(A, AR_PHY_ERR_1, 0);
    AR_WRITE(A, AR_PHY_ERR_2, 0);
    if (cifra_hw && claves_hw) AR_CLRBITS(A, AR_DIAG_SW, AR_DIAG_ENCRYPT_DIS | AR_DIAG_DECRYPT_DIS);
    else AR_SETBITS(A, AR_DIAG_SW, AR_DIAG_ENCRYPT_DIS | AR_DIAG_DECRYPT_DIS);
    AR_CLRBITS(A, AR_DIAG_SW, AR_DIAG_RX_DIS | AR_DIAG_RX_ABORT);
    AR_WRITE_BARRIER(A);
}

static int tx_pendente(int qid)
{
    return MS(AR_READ(A, AR_QSTS(qid)), AR_Q_STS_PEND_FR_CNT) != 0 || (AR_READ(A, AR_Q_TXE) & (1u << qid)) != 0;
}

static void tx_parar(void)
{
    for (int qid = 0; qid < QID_N; qid++) {
        AR_WRITE(A, AR_Q_TXD, 1u << qid);
        for (int n = 0; n < 40; n++) {
            if (!tx_pendente(qid)) break;
            DELAY(100);
        }
        AR_WRITE(A, AR_Q_TXD, 0);
    }
    AR_WRITE_BARRIER(A);
    /* Todo lo que hubiera en la cola se da por perdido. */
    if (tx_qtd) inf.tx_perdidas = (uint16_t)(inf.tx_perdidas + tx_qtd);
    tx_ini = tx_qtd = 0;
    for (int i = 0; i < N_TX; i++) txb_livre[i] = true;
}

static int rx_parar(void)
{
    AR_WRITE(A, AR_CR, AR_CR_RXD);
    return esperar_reg(AR_CR, AR_CR_RXE, 0, 100, 100) ? 0 : -1;
}

/* ------------------------------------------------------------ reinicio completo (athn_hw_reset) */

static void clock_timers(void)
{
    int clk = AR_CLOCK_RATE_2GHZ_OFDM, sifs = 10, slot = slot_curto ? 9 : 20;
    AR_WRITE(A, AR_D_GBL_IFS_SIFS, (uint32_t)((sifs - 2) * clk));
    AR_WRITE(A, AR_D_GBL_IFS_SLOT, (uint32_t)(slot * clk));
    int ackto = sifs + slot + (64 - sifs - slot);   /* arreglo de los «ACK timeout» tempranos en 2,4 GHz */
    int ctsto = ackto + 48 - sifs - slot;
    uint32_t reg = AR_READ(A, AR_TIME_OUT);
    reg = RW(reg, AR_TIME_OUT_ACK, (uint32_t)(ackto * clk));
    reg = RW(reg, AR_TIME_OUT_CTS, (uint32_t)(ctsto * clk));
    AR_WRITE(A, AR_TIME_OUT, reg);
    reg = AR_READ(A, AR_USEC);
    AR_WRITE(A, AR_USEC, RW(reg, AR_USEC_USEC, (uint32_t)(clk - 1)));
    AR_WRITE_BARRIER(A);
}

static void init_tx_queues(void)
{
    for (int qid = 0; qid < QID_N; qid++) {
        AR_WRITE(A, AR_DRETRY_LIMIT(qid), SM(AR_D_RETRY_LIMIT_STA_SH, 32) | SM(AR_D_RETRY_LIMIT_STA_LG, 32) |
                                          SM(AR_D_RETRY_LIMIT_FR_SH, 10));
        AR_WRITE(A, AR_QMISC(qid), AR_Q_MISC_DCU_EARLY_TERM_REQ);
        AR_WRITE(A, AR_DMISC(qid), SM(AR_D_MISC_BKOFF_THRESH, 2) | AR_D_MISC_CW_BKOFF_EN | AR_D_MISC_FRAG_WAIT_EN);
    }
    /* Colas de baliza (8), CAB (9), PS-Poll (1) y UAPSD (4), como athn aunque no se usen. */
    AR_SETBITS(A, AR_QMISC(8), AR_Q_MISC_FSP_DBA_GATED | AR_Q_MISC_BEACON_USE | AR_Q_MISC_CBR_INCR_DIS1);
    AR_SETBITS(A, AR_DMISC(8), SM(AR_D_MISC_ARB_LOCKOUT_CNTRL, AR_D_MISC_ARB_LOCKOUT_CNTRL_GLOBAL) |
                               AR_D_MISC_BEACON_USE | AR_D_MISC_POST_FR_BKOFF_DIS);
    AR_WRITE(A, AR_DLCL_IFS(8), SM(AR_D_LCL_IFS_CWMIN, 0) | SM(AR_D_LCL_IFS_CWMAX, 0) | SM(AR_D_LCL_IFS_AIFS, 1));
    AR_SETBITS(A, AR_QMISC(9), AR_Q_MISC_FSP_DBA_GATED | AR_Q_MISC_CBR_INCR_DIS1 | AR_Q_MISC_CBR_INCR_DIS0);
    AR_SETBITS(A, AR_DMISC(9), SM(AR_D_MISC_ARB_LOCKOUT_CNTRL, AR_D_MISC_ARB_LOCKOUT_CNTRL_GLOBAL));
    AR_SETBITS(A, AR_QMISC(1), AR_Q_MISC_CBR_INCR_DIS1);
    AR_SETBITS(A, AR_DMISC(4), AR_D_MISC_POST_FR_BKOFF_DIS);
    AR_WRITE(A, AR_IMR_S0, 0x00ff0000);
    AR_WRITE(A, AR_IMR_S1, 0x00df0000);
    AR_WRITE_BARRIER(A);
}

static void init_qos(void)
{
    AR_WRITE(A, AR_MIC_QOS_CONTROL, 0x100aa);
    AR_WRITE(A, AR_MIC_QOS_SELECT, 0x3210);
    AR_WRITE(A, AR_QOS_NO_ACK, SM(AR_QOS_NO_ACK_TWO_BIT, 2) | SM(AR_QOS_NO_ACK_BIT_OFF, 5) | SM(AR_QOS_NO_ACK_BYTE_OFF, 0));
    AR_WRITE(A, AR_TXOP_X, AR_TXOP_X_VAL);
    AR_WRITE(A, AR_TXOP_0_3, 0xffffffff);
    AR_WRITE(A, AR_TXOP_4_7, 0xffffffff);
    AR_WRITE(A, AR_TXOP_8_11, 0xffffffff);
    AR_WRITE(A, AR_TXOP_12_15, 0xffffffff);
    AR_WRITE_BARRIER(A);
}

static void init_dma_regs(void)
{
    AR_SETBITS(A, AR_AHB_MODE, AR_AHB_PREFETCH_RD_EN);
    uint32_t reg = AR_READ(A, AR_TXCFG);
    reg = RW(reg, AR_TXCFG_DMASZ, AR_DMASZ_128B);
    reg = RW(reg, AR_TXCFG_FTRIG, AR_TXCFG_FTRIG_256B);
    AR_WRITE(A, AR_TXCFG, reg);
    reg = AR_READ(A, AR_RXCFG);
    AR_WRITE(A, AR_RXCFG, RW(reg, AR_RXCFG_DMASZ, AR_DMASZ_128B));
    AR_WRITE(A, AR_RXFIFO_CFG, 512);
    AR_WRITE(A, AR_PCU_TXBUF_CTRL, AR9285_PCU_TXBUF_CTRL_USABLE_SIZE);
    AR_WRITE_BARRIER(A);
}

/* Devuelve 0 o un código negativo que dice en qué paso falló (sale en el registro). */
static int hw_reset(void)
{
    uint32_t def_ant, sta_id1, cfg_led, reg;
    if (set_power_awake() != 0) return -1;
    if ((def_ant = AR_READ(A, AR_DEF_ANTENNA)) == 0) def_ant = 1;
    sta_id1 = AR_READ(A, AR_STA_ID1) & AR_STA_ID1_BASE_RATE_11B;
    cfg_led = AR_READ(A, AR_CFG_LED) & (AR_CFG_LED_ASSOC_CTL_M | AR_CFG_LED_MODE_SEL_M | AR_CFG_LED_BLINK_THRESH_SEL_M |
                                        AR_CFG_LED_BLINK_SLOW);
    AR_WRITE(A, AR_PHY_ACTIVE, AR_PHY_ACTIVE_DIS);
    AR_WRITE_BARRIER(A);
    if (athn_reset(0) != 0) return -2;
    if (set_power_awake() != 0) return -1;
    init_pll();
    AR_WRITE(A, AR_PHY_MODE, AR_PHY_MODE_DYNAMIC);   /* set_rf_mode, 2,4 GHz */
    AR_WRITE_BARRIER(A);
    if (rfsilent) {
        reg = (uint32_t)gpio_ler(rfsilent_pin);
        if (rfsilent_invertido) reg = !reg;
        if (!reg) return -3;
    }
    AR_SETBITS(A, AR_GPIO_INPUT_EN_VAL, AR_GPIO_JTAG_DISABLE);
    hw_init();
    reg = AR_READ(A, AR_AES_MUTE_MASK1);
    reg = RW(reg, AR_AES_MUTE_MASK1_FC0_MGMT, 0xff);
    reg = RW(reg, AR_AES_MUTE_MASK1_FC1_MGMT, ~(0x08u | 0x10u | 0x20u));
    AR_WRITE(A, AR_AES_MUTE_MASK1, reg);
    set_delta_slope();
    spur_mitigate();
    init_from_rom();
    AR_WRITE(A, AR_STA_ID0, (uint32_t)inf.mac[0] | (uint32_t)inf.mac[1] << 8 | (uint32_t)inf.mac[2] << 16 |
                            (uint32_t)inf.mac[3] << 24);
    AR_WRITE(A, AR_STA_ID1, ((uint32_t)inf.mac[4] | (uint32_t)inf.mac[5] << 8) | sta_id1 | AR_STA_ID1_RTS_USE_DEF |
                            AR_STA_ID1_CRPT_MIC_ENABLE);
    set_opmode();
    AR_WRITE(A, AR_BSSMSKL, 0xffffffff);
    AR_WRITE(A, AR_BSSMSKU, 0xffff);
    AR_WRITE(A, AR_DEF_ANTENNA, def_ant);
    AR_WRITE(A, AR_BSS_ID0, 0);
    AR_WRITE(A, AR_BSS_ID1, 0);
    AR_WRITE(A, AR_ISR, 0xffffffff);
    AR_WRITE(A, AR_RSSI_THR, SM(AR_RSSI_THR_BM_THR, 7));
    set_synth();
    for (int i = 0; i < AR_NUM_DCU; i++) AR_WRITE(A, AR_DQCUMASK(i), 1u << i);
    init_tx_queues();
    /* La máscara se programa como en athn, pero sin interrupciones: IER (el interruptor general) queda a 0. */
    AR_WRITE(A, AR_IMR, AR_IMR_TXDESC | AR_IMR_TXEOL | AR_IMR_RXERR | AR_IMR_RXEOL | AR_IMR_RXORN | AR_IMR_RXMINTR |
                        AR_IMR_RXINTM | AR_IMR_GENTMR | AR_IMR_BCNMISC);
    AR_SETBITS(A, AR_IMR_S2, AR_IMR_S2_GTT);
    AR_WRITE(A, AR_INTR_SYNC_CAUSE, 0xffffffff);
    AR_WRITE(A, AR_INTR_SYNC_ENABLE, 0);
    AR_WRITE(A, AR_INTR_SYNC_MASK, 0);
    AR_WRITE(A, AR_IER, 0);
    AR_WRITE(A, AR_INTR_ASYNC_ENABLE, 0);
    init_qos();
    AR_SETBITS(A, AR_PCU_MISC, AR_PCU_MIC_NEW_LOC_ENA);
    clock_timers();
    AR_SETBITS(A, AR_STA_ID1, AR_STA_ID1_PRESERVE_SEQNUM);
    init_dma_regs();
    AR_WRITE(A, AR_OBS, 8);
    AR_WRITE(A, AR_RIMT, SM(AR_RIMT_FIRST, 2000) | SM(AR_RIMT_LAST, 500));
    AR_WRITE(A, AR_TIMT, SM(AR_TIMT_FIRST, 2000) | SM(AR_TIMT_LAST, 500));
    AR_WRITE(A, AR_MIRT, SM(AR_MIRT_RATE_THRES, 2000));
    uint32_t sd = synth_delay();
    AR_WRITE(A, AR_PHY_ACTIVE, AR_PHY_ACTIVE_EN);
    AR_WRITE_BARRIER(A);
    DELAY(AR_BASE_PHY_ACTIVE_DELAY + sd);
    if (init_calib() != 0) return -5;
    AR_WRITE(A, AR_CFG_LED, cfg_led | AR_CFG_SCLK_32KHZ);
    AR_WRITE_BARRIER(A);
    return 0;
}

static void chaves_reiniciar_tudo(void);

static int canal_aplicar(uint8_t canal)
{
    uint16_t f = ar9485_canal_freq(canal);
    if (!f) return -1;
    AR_WRITE(A, AR_IER, 0);
    tx_parar();
    AR_SETBITS(A, AR_DIAG_SW, AR_DIAG_RX_DIS | AR_DIAG_RX_ABORT);
    AR_WRITE(A, AR_MIBC, AR_MIBC_FMC);
    AR_WRITE(A, AR_MIBC, AR_MIBC_CMC);
    AR_WRITE(A, AR_FILT_OFDM, 0);
    AR_WRITE(A, AR_FILT_CCK, 0);
    set_rxfilter(0);
    if (rx_parar() != 0) klog("[AR5008] la recepción DMA no se para (CR %08x)\n", AR_READ(A, AR_CR));
    canal_atual = canal;
    freq_atual = f;
    int e = hw_reset();
    if (e != 0) { klog("[AR5008] reinicio del canal %u falló (%d)\n", canal, e); return e; }
    rx_comecar();
    inf.canal = canal;
    nf_comecar(true);
    return 0;
}

/* ------------------------------------------------------------ caché de claves */

static void chave_zerar(int e)
{
    AR_WRITE(A, AR_KEYTABLE_KEY0(e), 0);
    AR_WRITE(A, AR_KEYTABLE_KEY1(e), 0);
    AR_WRITE(A, AR_KEYTABLE_KEY2(e), 0);
    AR_WRITE(A, AR_KEYTABLE_KEY3(e), 0);
    AR_WRITE(A, AR_KEYTABLE_KEY4(e), 0);
    AR_WRITE(A, AR_KEYTABLE_TYPE(e), AR_KEYTABLE_TYPE_CLR);
    AR_WRITE(A, AR_KEYTABLE_MAC0(e), 0);
    AR_WRITE(A, AR_KEYTABLE_MAC1(e), 0);
    AR_WRITE_BARRIER(A);
}

static void chaves_reiniciar_tudo(void)
{
    for (int i = 0; i < AR_KEYTABLE_SIZE; i++) chave_zerar(i);
    claves_hw = false;
}

void ar5008_limpar_chaves(void)
{
    if (!inf.pronto) return;
    chaves_reiniciar_tudo();
    AR_SETBITS(A, AR_DIAG_SW, AR_DIAG_ENCRYPT_DIS | AR_DIAG_DECRYPT_DIS);
}

void ar5008_chave(int e, const uint8_t k[16], const uint8_t *mac)
{
    if (!inf.pronto || !cifra_hw || e < 0 || e >= AR_KEYTABLE_SIZE) return;
#define L4(p) ((uint32_t)(p)[0] | (uint32_t)(p)[1] << 8 | (uint32_t)(p)[2] << 16 | (uint32_t)(p)[3] << 24)
#define L2(p) ((uint32_t)(p)[0] | (uint32_t)(p)[1] << 8)
    AR_WRITE(A, AR_KEYTABLE_KEY0(e), L4(&k[0]));
    AR_WRITE(A, AR_KEYTABLE_KEY1(e), L2(&k[4]));
    AR_WRITE(A, AR_KEYTABLE_KEY2(e), L4(&k[6]));
    AR_WRITE(A, AR_KEYTABLE_KEY3(e), L2(&k[10]));
    AR_WRITE(A, AR_KEYTABLE_KEY4(e), L4(&k[12]));
    AR_WRITE(A, AR_KEYTABLE_TYPE(e), AR_KEYTABLE_TYPE_CCM);
    uint32_t lo = 0, hi = 0, uni = AR_KEYTABLE_VALID;
    if (mac) ar9485_chave_mac(mac, &lo, &hi);
    else uni = 0;
    AR_WRITE(A, AR_KEYTABLE_MAC0(e), lo);
    AR_WRITE(A, AR_KEYTABLE_MAC1(e), hi | uni);
    AR_WRITE_BARRIER(A);
    AR_CLRBITS(A, AR_DIAG_SW, AR_DIAG_ENCRYPT_DIS | AR_DIAG_DECRYPT_DIS);
    claves_hw = true;
#undef L4
#undef L2
}

void ar5008_cifra_hw(bool sim) { cifra_hw = sim; inf.cifra_hw = sim; }

/* ------------------------------------------------------------ transmisión (ar5008_tx) */

static void tx_confirmar(void)
{
    while (tx_qtd > 0) {
        int b = txfila[tx_ini];
        struct ar_tx_desc *ds = &txd[b];
        if (!(ds->ds_status9 & AR_TXS9_DONE)) return;
        uint8_t fail = a58_tx_falhas(ds->ds_status1, ds->ds_status9);
        if (!(ds->ds_status1 & AR_TXS1_FRM_XMIT_OK) && (ds->ds_status1 & AR_TXS1_EXCESSIVE_RETRIES)) inf.tx_falhas++;
        else if (fail) inf.tx_reintentos++;
        else inf.tx_ok++;
        if (ds->ds_status1 & (AR_TXS1_FIFO_UNDERRUN | AR_TXS1_TX_DATA_UNDERRUN | AR_TXS1_TX_DELIM_UNDERRUN)) {
            inf.tx_underrun++;
            uint32_t r = AR_READ(A, AR_TXCFG), ft = MS(r, AR_TXCFG_FTRIG);
            if (ft < 0x1f) AR_WRITE(A, AR_TXCFG, RW(r, AR_TXCFG_FTRIG, ft + 1));   /* el FIFO del AR9285 es de 2 KB */
        }
        txb_livre[b] = true;
        tx_ini = (tx_ini + 1) % N_TX;
        tx_qtd--;
    }
}

static void taxa_ajustar(void)
{
    uint32_t total = (uint32_t)inf.tx_ok + inf.tx_reintentos + inf.tx_falhas;
    if (total < 32) return;
    if (inf.tx_falhas * 3 > total || inf.tx_reintentos * 3 > total) inf.taxa = wn_taxa_descer(inf.taxa, false);
    else if (inf.tx_reintentos * 10 <= total) inf.taxa = wn_taxa_subir(inf.taxa, false, 0);
    inf.tx_ok = inf.tx_reintentos = inf.tx_falhas = 0;
}

int ar5008_enviar(const uint8_t *q, uint32_t n, int tipo, bool cifrar)
{
    if (!inf.pronto) return -1;
    tx_confirmar();
    if (n < 24 || n > BUF_TX - 16) return -1;
    if (tx_qtd >= N_TX - 1) { inf.tx_cheia++; return -2; }
    int b = -1;
    for (int i = 0; i < N_TX; i++)
        if (txb_livre[i]) { b = i; break; }
    if (b < 0) { inf.tx_cheia++; return -2; }
    taxa_ajustar();
    bool mcast = (q[4] & 1) != 0, dados = (q[0] & 0x0C) == 0x08;
    a58_tx_t t;
    memset(&t, 0, sizeof t);
    t.dados = txb_fis[b];
    t.len = (uint16_t)n;
    t.tipo_hw = (q[0] & 0xFC) == 0x50 ? AR_FRAME_TYPE_PROBE_RESP : AR_FRAME_TYPE_NORMAL;
    t.sem_ack = mcast;
    t.cifra_hw = cifrar && cifra_hw && claves_hw;
    t.chave = 4;                          /* la clave de par */
    t.cadeias = txchainmask;
    uint8_t ridx[4];
    if (!dados || mcast || tipo != AR9485_TX_DADOS) ridx[0] = ridx[1] = ridx[2] = ridx[3] = 0;
    else {
        ridx[0] = inf.taxa;
        ridx[1] = wn_taxa_descer(ridx[0], false);
        ridx[2] = wn_taxa_descer(ridx[1], false);
        ridx[3] = 0;
    }
    int totlen = (int)n + 4 + (t.cifra_hw ? 8 : 0);
    for (int i = 0; i < 4; i++) {
        t.hw[i] = ar9485_taxa_hw(ridx[i]);
        if (!ar9485_taxa_ofdm(ridx[i]) && ridx[i] != 0 && preambulo_curto) t.hw[i] |= 0x04;
        int d = ar9485_txtime(totlen, ridx[i], preambulo_curto);
        if (!mcast) d += ar9485_txtime(14, ar9485_taxa_resposta(ridx[i]), preambulo_curto);
        t.dur[i] = (uint16_t)d;
    }
    memcpy((void *)txb_fis[b], q, n);
    tx_seq = (uint16_t)((tx_seq + 1) & 0x0fff);
    ar9485_seq_poner((uint8_t *)txb_fis[b], tx_seq);
    struct ar_tx_desc *ds = &txd[b];
    a58_tx_desc(ds, &t);
    uint32_t dir = txd_fis + (uint32_t)b * (uint32_t)sizeof(struct ar_tx_desc);
    __asm__ volatile("" ::: "memory");
    if (tx_qtd > 0) txd[txfila[(tx_ini + tx_qtd - 1) % N_TX]].ds_link = dir;   /* se enlaza al último de la cola */
    else AR_WRITE(A, AR_QTXDP(QID_BE), dir);
    txfila[(tx_ini + tx_qtd) % N_TX] = (uint8_t)b;
    txb_livre[b] = false;
    tx_qtd++;
    __asm__ volatile("" ::: "memory");
    AR_WRITE(A, AR_Q_TXE, 1u << QID_BE);
    AR_WRITE_BARRIER(A);
    inf.tx_quadros++;
    return 0;
}

/* ------------------------------------------------------------ recepción (ar5008_rx_process) */

static int rssi_dbm(uint32_t rssi)
{
    if (rssi & 0x80) rssi = 0;                 /* -128 (sin medida) */
    int v = -95 + (int)rssi;
    return v > -20 ? -20 : v < -100 ? -100 : v;
}

/* Devuelve el descriptor «i» al final de la lista. */
static void rx_reciclar(int i)
{
    struct ar_rx_desc *ds = &rxd[i];
    memset(&ds->ds_status0, 0, 36);
    ds->ds_status8 = 0;
    ds->ds_link = 0;
    ds->ds_data = rxb_fis[i];
    ds->ds_ctl1 = SM(AR_RXC1_BUF_LEN, BUF_RX);
    __asm__ volatile("" ::: "memory");
    rxd[rx_cauda].ds_link = rxd_dir(i);
    rx_cauda = i;
    rx_cab = (i + 1) % N_RX;
    AR_WRITE(A, AR_CR, AR_CR_RXE);
    AR_WRITE_BARRIER(A);
}

static int rx_um(ar9485_rx_t chegou)
{
    int i = rx_cab;
    struct ar_rx_desc *ds = &rxd[i];
    bool seg = (rxd[(i + 1) % N_RX].ds_status8 & AR_RXS8_DONE) != 0;
    uint32_t len = 0;
    int e = a58_rx_estado(ds->ds_status1, ds->ds_status8, seg, BUF_RX, &len);
    if (e == A58_RX_NADA) return 0;
    if (e == A58_RX_CORROMPIDA) {
        /* El estado se estropeó y el chip ya va por el siguiente: athn mueve RXDP a mano. */
        AR_WRITE(A, AR_RXDP, rxd_dir((i + 1) % N_RX));
        inf.rx_erros++;
        rx_reciclar(i);
        return -1;
    }
    if (e == A58_RX_ERRO) {
        if (ds->ds_status8 & AR_RXS8_CRC_ERR) inf.rx_crc++;
        else if (ds->ds_status8 & AR_RXS8_PHY_ERR) inf.rx_phy++;
        inf.rx_erros++;
        rx_reciclar(i);
        return -1;
    }
    uint8_t *q = (uint8_t *)rxb_fis[i];
    if ((q[0] & 0x0C) != 0x04) {   /* relleno de 2 bytes tras una cabecera que no es múltiplo de 4 */
        uint32_t hl = 24;
        if ((q[1] & 3) == 3) hl += 6;
        if (q[0] & 0x80) hl += 2;
        if ((hl & 3) && len > hl + 2) { memmove(q + 2, q, hl); q += 2; len -= 2; }
    }
    len -= 4;   /* FCS */
    int rssi = rssi_dbm(MS(ds->ds_status4, AR_RXS4_RSSI_COMBINED));
    inf.rx_quadros++;
    chegou(q, len, rssi, cifra_hw && claves_hw);
    rx_reciclar(i);
    return 1;
}

int ar5008_receber(ar9485_rx_t chegou)
{
    if (!inf.pronto) return 0;
    tx_confirmar();
    int n = 0;
    for (int k = 0; k < N_RX; k++) {
        int r = rx_um(chegou);
        if (r == 0) break;
        if (r > 0) n++;
    }
    return n;
}

/* ------------------------------------------------------------ órdenes de wifi.c */

void ar5008_canal(uint8_t canal)
{
    if (!inf.pronto || canal == canal_atual) return;
    if (canal_aplicar(canal) != 0) inf.pronto = false;
}

void ar5008_modo_busca(bool busca)
{
    if (busca == modo_busca) return;
    modo_busca = busca;
    if (inf.pronto) set_rxfilter(filtro_atual());
}

void ar5008_associado(const uint8_t b[6], uint16_t aid, bool curto, bool pre_curto)
{
    if (!inf.pronto) return;
    AR_WRITE(A, AR_BSS_ID0, (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24);
    AR_WRITE(A, AR_BSS_ID1, ((uint32_t)b[4] | (uint32_t)b[5] << 8) | SM(AR_BSS_ID1_AID, aid & 0x3fff));
    slot_curto = curto;
    preambulo_curto = pre_curto;
    clock_timers();
    inf.taxa = wn_taxa_inicial(false, 0);
    inf.tx_ok = inf.tx_reintentos = inf.tx_falhas = 0;
    AR_WRITE_BARRIER(A);
}

void ar5008_desassociado(void)
{
    if (!inf.pronto) return;
    AR_WRITE(A, AR_BSS_ID0, 0);
    AR_WRITE(A, AR_BSS_ID1, 0);
    ar5008_limpar_chaves();
    slot_curto = preambulo_curto = false;
    clock_timers();
    AR_WRITE_BARRIER(A);
}

void ar5008_periodico(void)
{
    if (!inf.pronto || (int32_t)(agora() - periodico_em) < 0) return;
    periodico_em = agora() + TIQUES_POR_SEGUNDO / 2;
    tx_confirmar();
    if (AR_SREV_9285_11_OR_LATER(sc) && (int32_t)(agora() - (cal_pa_em + 240 * TIQUES_POR_SEGUNDO)) >= 0) {
        cal_pa_em = agora();
        pa_calib();
    }
    if (nf_pendente && nf_obter()) {
        if (nf_hist_n < 5) nf_hist_n++;
        nf_filtrar();
        nf_aplicar();
        nf_pendente = false;
    }
    if ((int32_t)(agora() - (cal_nf_em + 240 * TIQUES_POR_SEGUNDO)) >= 0) nf_comecar(false);
    if (iq_ativo) {
        if (!(AR_READ(A, AR_PHY_TIMING_CTRL4_0) & AR_PHY_TIMING_CTRL4_DO_CAL)) iq_terminar();
    } else if ((int32_t)(agora() - (cal_iq_em + 30 * TIQUES_POR_SEGUNDO)) >= 0) iq_comecar();
}

void ar5008_diagnostico(void)
{
    if (!regs) { klog("[AR5008] %s: sin ventana de registros (paso %d)\n", nome_pci, passo); return; }
    klog("[AR5008] SREV %08x (ver %x rev %u), paso %d, canal %u, RTC %x, RX_FILTER %08x, DIAG_SW %08x, CR %08x, "
         "RXDP %08x, TXDP0 %08x, ruido %d; rx %u (err %u: crc %u phy %u), tx %u (llena %u, perdidas %u, underrun %u), tasa %u\n",
         AR_READ(A, AR_SREV), ar_sc_.mac_ver, ar_sc_.mac_rev, passo, canal_atual, AR_READ(A, AR_RTC_STATUS) & AR_RTC_STATUS_M,
         AR_READ(A, AR_RX_FILTER), AR_READ(A, AR_DIAG_SW), AR_READ(A, AR_CR), AR_READ(A, AR_RXDP), AR_READ(A, AR_QTXDP(0)),
         nf_priv, inf.rx_quadros, inf.rx_erros, inf.rx_crc, inf.rx_phy, inf.tx_quadros, inf.tx_cheia, inf.tx_perdidas,
         inf.tx_underrun, inf.taxa);
}

const ar5008_t *ar5008_info(void) { return &inf; }

/* ------------------------------------------------------------ encendido */

static uint8_t bits(uint8_t v) { uint8_t n = 0; for (; v; v >>= 1) n = (uint8_t)(n + (v & 1)); return n; }

static int falhar(const char **motivo, const char *m)
{
    *motivo = m;
    klog("[AR5008] no arranca en el paso %d: %s\n", passo, m);
    if (regs && passo >= 3) set_power_sleep();   /* el chip ya estaba despierto: a dormir */
    return -1;
}

int ar5008_iniciar(const char **motivo)
{
    const char *m = "";
    inf.pronto = false;
    passo = 0;
    if (!achada && !ar5008_procurar()) { *motivo = "no hay tarjeta Atheros AR5008/AR9002"; return -1; }
    if (!id_suportado) {
        klog("[AR5008] %s (168c:%04x): de la familia, pero el driver solo lleva el AR9285 por ahora (D511); no se toca\n",
             nome_pci, pdev.modelo);
        *motivo = "tarjeta Atheros reconocida pero sin driver todavía (solo AR9285/AR2427, D511)";
        return -1;
    }
    if (pci_mapear(&m) != 0) return falhar(motivo, m);
    passo = 1;
    uint32_t reg = AR_READ(A, AR_SREV);
    if (reg == 0xffffffffu) return falhar(motivo, "el chip no contesta (lecturas 0xFFFFFFFF)");
    if (MS(reg, AR_SREV_ID) == 0xff) {
        ar_sc_.mac_ver = MS(reg, AR_SREV_VERSION2);
        ar_sc_.mac_rev = MS(reg, AR_SREV_REVISION2);
    } else {
        ar_sc_.mac_ver = MS(reg, AR_SREV_VERSION);
        ar_sc_.mac_rev = MS(reg, AR_SREV_REVISION);
    }
    inf.mac_ver = ar_sc_.mac_ver;
    inf.mac_rev = ar_sc_.mac_rev;
    klog("[AR5008] SREV %08x: versión de MAC %x, revisión %u\n", reg, ar_sc_.mac_ver, ar_sc_.mac_rev);
    if (ar_sc_.mac_ver != AR_SREV_VERSION_9285)
        return falhar(motivo, "el SREV no es de un AR9285 (versión de MAC distinta): no se escribe nada");
    passo = 2;
    pci_ligar_dma();
    if (reset_power_on() != 0) return falhar(motivo, "no se pudo reiniciar el chip (el RTC no despierta)");
    passo = 3;
    if (set_power_awake() != 0) return falhar(motivo, "no se pudo despertar el chip");
    config_pcie();
    passo = 4;
    const char *er = rom_ler();
    if (er) return falhar(motivo, er);
    passo = 5;
    memcpy(inf.mac, eep.baseEepHeader.macAddr, 6);
    if (!ar9485_mac_valida(inf.mac)) klog("[AR5008] la MAC de la ROM no es válida\n");
    txchainmask = eep.baseEepHeader.txMask ? eep.baseEepHeader.txMask : 1;
    rxchainmask = eep.baseEepHeader.rxMask ? eep.baseEepHeader.rxMask : 1;
    inf.txcadeias = bits(txchainmask);
    inf.rxcadeias = bits(rxchainmask);
    rfsilent = (eep.baseEepHeader.rfSilent & AR_EEP_RFSILENT_ENABLED) != 0;
    rfsilent_pin = (uint8_t)MS(eep.baseEepHeader.rfSilent, AR_EEP_RFSILENT_GPIO_SEL);
    rfsilent_invertido = (eep.baseEepHeader.rfSilent & AR_EEP_RFSILENT_POLARITY) != 0;
    if (rfsilent_pin >= NGPIO_9285) rfsilent = false;
    alta_potencia = eep.baseEepHeader.txGainType == AR_EEP_TXGAIN_HIGH_POWER;
    bool xe = (AR_READ(A, AR_AN_SYNTH9) & 0x7) == 0x1;
    tx_gain = xe ? (alta_potencia ? &ar9285_2_0_tx_gain_high_power : &ar9285_2_0_tx_gain)
                 : (alta_potencia ? &ar9285_1_2_tx_gain_high_power : &ar9285_1_2_tx_gain);
    klog("[AR5008] ROM 14.%d, MAC %02x:%02x:%02x:%02x:%02x:%02x, máscaras tx %x rx %x, ganancia %s%s, 11g %s, 11n %s%s\n",
         eep_rev, inf.mac[0], inf.mac[1], inf.mac[2], inf.mac[3], inf.mac[4], inf.mac[5], txchainmask, rxchainmask,
         xe ? "XE " : "", alta_potencia ? "alta potencia" : "normal",
         (eep.baseEepHeader.opCapFlags & AR_OPFLAGS_11G) ? "sí" : "no",
         (eep.baseEepHeader.opCapFlags & AR_OPFLAGS_11N_2G20) ? "no" : "sí", rfsilent ? ", interruptor de radio" : "");
    if (dma_alocar() != 0) return falhar(motivo, "sin memoria para los anillos DMA");
    passo = 6;
    AR_SETBITS(A, AR_PHY_CCK_DETECT, AR_PHY_CCK_DETECT_BB_ENABLE_ANT_FAST_DIV);   /* enable_antenna_diversity */
    if (rfsilent) rfsilent_init();
    chaves_reiniciar_tudo();
    inf.taxa = wn_taxa_inicial(false, 0);
    periodico_em = cal_iq_em = agora();
    canal_atual = 0;
    int r = canal_aplicar(1);
    if (r == -3) return falhar(motivo, "el interruptor de radio está apagado (botón o Fn + tecla de Wi-Fi)");
    if (r == -5) return falhar(motivo, "la calibración inicial no terminó (ver el registro [AR5008])");
    if (r != 0) return falhar(motivo, "el reinicio del chip falló (ver el registro [AR5008])");
    passo = 7;
    AR_SETBITS(A, AR_DIAG_SW, AR_DIAG_ENCRYPT_DIS | AR_DIAG_DECRYPT_DIS);
    inf.pronto = true;
    klog("[AR5008] chip listo, canal %u (%u MHz) - EXPERIMENTAL, sin probar aún en hardware\n", canal_atual, freq_atual);
    ar5008_diagnostico();
    return 0;
}

void ar5008_parar(void)
{
    if (!inf.pronto) return;
    inf.pronto = false;
    AR_WRITE(A, AR_IER, 0);
    tx_parar();
    AR_SETBITS(A, AR_DIAG_SW, AR_DIAG_RX_DIS | AR_DIAG_RX_ABORT);
    (void)rx_parar();
    set_power_sleep();
}
