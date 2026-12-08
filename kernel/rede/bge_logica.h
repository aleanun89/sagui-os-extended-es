// SPDX-License-Identifier: GPL-3.0-only
/* bge_logica.h - la parte pura del driver bge (Broadcom NetXtreme BCM5762,
 * PCI 14e4:1687, la Ethernet del HP EliteBook 745 G3), D611: registros,
 * identificación del chip, MAC, descriptores, anillos, estado del PHY y
 * valores de los registros de configuración. Sin acceso al hardware, para
 * probarla en el anfitrión (tests/recursos/bge_anfitriao.c, tests/h608_red_bge.py)
 * con el mismo código que compila el kernel.
 *
 * Código propio (D611). Las direcciones y los bits de los registros son los
 * de la familia NetXtreme/57xx (guía del programador de Broadcom); para
 * comprobarlos y para conocer las erratas del 5762 se consultaron, solo como
 * referencia y sin copiar código, el tg3 de Linux y el bge(4) de FreeBSD. */
#ifndef SAGUI_BGE_LOGICA_H
#define SAGUI_BGE_LOGICA_H
#ifdef SAGUI_KERNEL
#include "tipos.h"
#else
#include <stdbool.h>
#include <stdint.h>
#endif

/* ---------------------------------------------------------- espacio de configuración PCI */

#define BGE_FABRICANTE          0x14E4
#define BGE_PCI_MISC_HOST_CTRL  0x68   /* bits 31:16 = identificador del chip (o 0x0Fxxx: mirar el de producto) */
#define  BGE_MHC_CLEAR_INT       0x00000001
#define  BGE_MHC_MASK_PCI_INT    0x00000002
#define  BGE_MHC_WORD_SWAP       0x00000008
#define  BGE_MHC_PCISTATE_RW     0x00000010
#define  BGE_MHC_INDIR_ACCESS    0x00000080
#define BGE_PCI_DMA_RW_CTRL     0x6C
#define  BGE_DMA_RW_DIS_CACHE_ALIGN 0x00000001
#define BGE_PCI_PCISTATE        0x70
#define  BGE_PCISTATE_INT_NOT_ACTIVE 0x00000002
#define  BGE_PCISTATE_ROM_ENABLE     0x00000020
#define  BGE_PCISTATE_ROM_RETRY      0x00000040
#define  BGE_PCISTATE_APE_CTL_WR     0x00010000
#define  BGE_PCISTATE_APE_SHMEM_WR   0x00020000
#define  BGE_PCISTATE_APE_PSPACE_WR  0x00040000
#define BGE_PCI_MEMWIN_BASE     0x7C   /* ventana a la SRAM interna por el espacio de configuración */
#define BGE_PCI_MEMWIN_DATA     0x84
#define BGE_PCI_PRODID_GEN2     0xF4   /* identificador del chip de las 5717/5719/5720/5762 */

/* ---------------------------------------------------------- registros (BAR 0) */

/* Buzones de 64 bits: se escribe la mitad baja (+4). */
#define BGE_MBOX_IRQ0           0x0204   /* 1 = interrupción enmascarada (y reconocida) */
#define BGE_MBOX_RX_STD_PROD    0x026C   /* productor del anillo estándar de recepción */
#define BGE_MBOX_RX_RET_CONS    0x0284   /* consumidor del anillo de retorno 0 */
#define BGE_MBOX_TX_PROD        0x0304   /* productor del anillo de envío 0 (en la memoria del PC) */

#define BGE_MAC_MODE            0x0400
#define  BGE_MACMODE_HALF_DUPLEX 0x00000002
#define  BGE_MACMODE_PORT_MASK   0x0000000C
#define  BGE_MACMODE_PORT_MII    0x00000004
#define  BGE_MACMODE_PORT_GMII   0x00000008
#define  BGE_MACMODE_RXSTAT_EN   0x00000800
#define  BGE_MACMODE_RXSTAT_CLR  0x00001000
#define  BGE_MACMODE_TXSTAT_EN   0x00004000
#define  BGE_MACMODE_TXSTAT_CLR  0x00008000
#define  BGE_MACMODE_TDE         0x00200000
#define  BGE_MACMODE_RDE         0x00400000
#define  BGE_MACMODE_FHDE        0x00800000
#define  BGE_MACMODE_APE_RX      0x08000000
#define  BGE_MACMODE_APE_TX      0x10000000
#define BGE_MAC_STATUS          0x0404
#define BGE_MAC_EVENT           0x0408
#define  BGE_MACEVT_LINK_CHANGED 0x00001000
#define BGE_MAC_LED_CTRL        0x040C
#define BGE_MAC_ADDR0_HI        0x0410   /* los dos primeros bytes */
#define BGE_MAC_ADDR0_LO        0x0414   /* los cuatro últimos */
#define BGE_MAC_TX_BACKOFF      0x0438
#define BGE_MAC_RX_MTU          0x043C
#define BGE_MAC_MI_COM          0x044C
#define  BGE_MICOM_WRITE         0x04000000
#define  BGE_MICOM_READ          0x08000000
#define  BGE_MICOM_READ_FAILED   0x10000000
#define  BGE_MICOM_BUSY          0x20000000
#define BGE_MAC_MI_STAT         0x0450
#define  BGE_MISTAT_LNK_ATTN     0x00000001
#define BGE_MAC_MI_MODE         0x0454
#define  BGE_MIMODE_AUTOPOLL     0x00000010
#define  BGE_MIMODE_500KHZ       0x00008000
#define BGE_MAC_TX_MODE         0x045C
#define  BGE_TXMODE_ENABLE       0x00000002
#define  BGE_TXMODE_MBUF_FIX     0x00000100
#define  BGE_TXMODE_JMB_FRM_LEN  0x00400000
#define  BGE_TXMODE_CNT_DN_MODE  0x00800000
#define BGE_MAC_TX_LENGTHS      0x0464
#define  BGE_TXLEN_JMB_MASK      0x00FF0000
#define  BGE_TXLEN_CNT_DN_MASK   0xFF000000
#define BGE_MAC_RX_MODE         0x0468
#define  BGE_RXMODE_ENABLE       0x00000002
#define  BGE_RXMODE_IPV6_CSUM    0x01000000
#define  BGE_RXMODE_IPV4_FRAG_FIX 0x02000000
#define BGE_MAC_HASH0           0x0470   /* cuatro registros: 0x470..0x47C */
#define BGE_MAC_RCV_RULE(n)     (0x0480 + 8u * (n))
#define BGE_MAC_RCV_VALUE(n)    (0x0484 + 8u * (n))
#define  BGE_RCV_RULE_MASK       0x7FFFFFFFu
#define BGE_MAC_RCV_RULE_CFG    0x0500
#define BGE_MAC_LOW_WMARK       0x0504

#define BGE_SNDDATAI_MODE       0x0C00
#define BGE_SNDDATAI_STATSCTRL  0x0C08
#define BGE_SNDDATAI_STATSENAB  0x0C0C
#define BGE_SNDDATAC_MODE       0x1000
#define BGE_SNDBDS_MODE         0x1400
#define BGE_SNDBDI_MODE         0x1800
#define BGE_SNDBDC_MODE         0x1C00
#define BGE_RCVLPC_MODE         0x2000
#define BGE_RCVLPC_CONFIG       0x2010
#define BGE_RCVLPC_STATSCTRL    0x2014
#define BGE_RCVLPC_STATSENAB    0x2018
#define  BGE_RCVLPC_DACK_FIX     0x00040000
#define BGE_RCVDBDI_MODE        0x2400
#define  BGE_RCVDBDI_INV_RING_SZ 0x00000010
#define BGE_RCVDBDI_JUMBO_BD    0x2440   /* RCB en registros: dirección (8), maxlen_flags, dir. en la tarjeta */
#define BGE_RCVDBDI_STD_BD      0x2450
#define BGE_RCVDCC_MODE         0x2800
#define BGE_RCVBDI_MODE         0x2C00
#define BGE_RCVBDI_STD_THRESH   0x2C18
#define BGE_STD_REPLENISH_LWM   0x2D00
#define BGE_RCVCC_MODE          0x3000
#define BGE_CPMU_CLCK_ORIDE_EN  0x3628
#define  BGE_CPMU_MAC_ORIDE      0x00002000
#define BGE_CPMU_EEE_MODE       0x36B0   /* solo se lee (diagnóstico) */
#define BGE_HCC_MODE            0x3C00
#define  BGE_HCCMODE_ENABLE      0x00000002
#define  BGE_HCCMODE_ATTN        0x00000004
#define  BGE_HCCMODE_32BYTE      0x00000100
#define BGE_HCC_STATUS          0x3C04
#define BGE_HCC_RX_TICKS        0x3C08
#define BGE_HCC_TX_TICKS        0x3C0C
#define BGE_HCC_RX_MAX_BDS      0x3C10
#define BGE_HCC_TX_MAX_BDS      0x3C14
#define BGE_HCC_RX_MAX_BDS_INT  0x3C20
#define BGE_HCC_TX_MAX_BDS_INT  0x3C24
#define BGE_HCC_STATUS_ADDR_HI  0x3C38
#define BGE_HCC_STATUS_ADDR_LO  0x3C3C
#define BGE_HCC_FLOW_ATTN       0x3C48
#define BGE_HCC_STD_CONS        0x3C54   /* copias en registro de lo del bloque de estado (diagnóstico) */
#define BGE_HCC_RET_PROD0       0x3C80
#define BGE_HCC_SND_CONS0       0x3CC0
#define BGE_MEMARB_MODE         0x4000
#define BGE_BMAN_MODE           0x4400
#define  BGE_BMAN_ENABLE         0x00000002
#define  BGE_BMAN_ATTN           0x00000004
#define  BGE_BMAN_MBLOW_ATTN     0x00000010
#define BGE_BMAN_MB_RDMA_LOWAT  0x4410
#define BGE_BMAN_MB_MACRX_LOWAT 0x4414
#define BGE_BMAN_MB_HIWAT       0x4418
#define BGE_BMAN_DMA_LOWAT      0x4434
#define BGE_BMAN_DMA_HIWAT      0x4438
#define BGE_RDMAC_MODE          0x4800
#define BGE_RDMAC_STATUS        0x4804
#define  BGE_RDMAC_H2BNC_VLAN    0x20000000
#define BGE_RDMA_RSRVCTRL2      0x4890   /* el del 5762 (los demás lo tienen en 0x4900) */
#define  BGE_RSRV_FIFO_OFLW_FIX  0x00000004
#define  BGE_RSRV_LWM_MASK       0x00000FF0
#define  BGE_RSRV_LWM_1_5K       0x00000C00
#define  BGE_RSRV_HWM_MASK       0x000FF000
#define  BGE_RSRV_HWM_1_5K       0x000C0000
#define  BGE_RSRV_TXMRGN_MASK    0xFFE00000
#define  BGE_RSRV_TXMRGN_320B    0x28000000
#define BGE_LSO_CRPTEN_CTRL2    0x48A0   /* el del 5762 (los demás: 0x4910) */
#define  BGE_LSO_BLEN_BD_4K      0x00030000
#define  BGE_LSO_BLEN_LSO_4K     0x000C0000
#define BGE_WDMAC_MODE          0x4C00
#define BGE_WDMAC_STATUS        0x4C04
#define BGE_FTQ_RESET           0x5C00
#define BGE_GRC_MODE            0x6800
#define  BGE_GRCMODE_WSWAP_NONFRM 0x00000004
#define  BGE_GRCMODE_BSWAP_DATA   0x00000010
#define  BGE_GRCMODE_WSWAP_DATA   0x00000020
#define  BGE_GRCMODE_B2HRX_BSWAP  0x00000040
#define  BGE_GRCMODE_B2HRX_WSWAP  0x00000080
#define  BGE_GRCMODE_B2HRX_ENABLE 0x00008000
#define  BGE_GRCMODE_HOST_STACKUP 0x00010000
#define  BGE_GRCMODE_HOST_SENDBDS 0x00020000
#define  BGE_GRCMODE_HTX2B_ENABLE 0x00040000
#define  BGE_GRCMODE_NO_TX_PHDR   0x00100000
#define  BGE_GRCMODE_IRQ_MAC_ATTN 0x04000000
#define  BGE_GRCMODE_IRQ_FLOW_ATTN 0x10000000
#define BGE_GRC_MISC_CFG        0x6804
#define  BGE_MISCCFG_CORE_RESET  0x00000001
#define  BGE_MISCCFG_PRESCALER_MASK 0x000000FE
#define  BGE_MISCCFG_NO_PCIE_TRAIN 0x20000000   /* que el enlace PCIe no se reentrene en el reinicio */
#define BGE_GRC_LOCAL_CTRL      0x6808
#define  BGE_LCL_INT_ON_ATTN     0x00000008
#define  BGE_LCL_GPIO_MASK       0x0001F800u     /* OE0-2 y OUTPUT0-2: los deja la BIOS (equipo de placa) */
#define  BGE_LCL_AUTO_SEEPROM    0x01000000
#define BGE_GRC_FASTBOOT_PC     0x6894
#define BGE_NVRAM_SWARB         0x7020
#define  BGE_SWARB_REQ_SET1      0x00000002
#define  BGE_SWARB_GNT1          0x00000200

/* ---------------------------------------------------------- SRAM interna (por la ventana) */

#define BGE_SRAM_SEND_RCB       0x0100   /* RCB de los anillos de envío (16 bytes cada uno) */
#define BGE_SRAM_RET_RCB        0x0200   /* RCB de los anillos de retorno */
#define BGE_SRAM_FW_MBOX        0x0B50   /* el driver escribe la palabra mágica y el arranque la niega */
#define  BGE_FW_MAGIC            0x4B657654u
#define BGE_SRAM_DATA_SIG       0x0B54
#define BGE_SRAM_DATA_CFG       0x0B58
#define  BGE_DATACFG_ASF         0x00000080
#define BGE_SRAM_DRV_STATE      0x0C04
#define  BGE_DRV_START           0x00000001
#define  BGE_DRV_START_DONE      0x80000001u
#define BGE_SRAM_MAC_HI         0x0C14   /* «HK» + dos bytes, lo deja el arranque */
#define BGE_SRAM_MAC_LO         0x0C18
#define BGE_SRAM_STD_RING       0x6000   /* caché del anillo estándar dentro de la tarjeta */

/* Campos de un RCB (bloque de control de anillo). */
#define BGE_RCB_HOST_HI         0x0
#define BGE_RCB_HOST_LO         0x4
#define BGE_RCB_MAXLEN_FLAGS    0x8
#define BGE_RCB_NIC_ADDR        0xC
#define  BGE_RCB_DISABLED        0x00000002

/* ---------------------------------------------------------- APE (BAR 2) */

#define BGE_APE_EVENT           0x000C
#define BGE_APE_LOCK_REQ        0x8400   /* + 4 * cerrojo */
#define BGE_APE_LOCK_GRANT      0x8420
#define  BGE_APE_LOCK_DRIVER     0x00001000   /* el bit de la función 0 */
#define BGE_APE_SEG_SIG         0x4000
#define  BGE_APE_SEG_MAGIC       0x41504521u  /* «APE!» */
#define BGE_APE_FW_STATUS       0x400C
#define  BGE_APE_FW_READY        0x00000100
#define BGE_APE_FW_FEATURES     0x4010
#define  BGE_APE_FEAT_NCSI       0x00000002
#define  BGE_APE_FEAT_DASH       0x00000001
#define BGE_APE_FW_VERSION      0x4018
#define BGE_APE_HOST_SEG_SIG    0x4200
#define  BGE_APE_HOST_MAGIC      0x484F5354u  /* «HOST» */
#define BGE_APE_HOST_SEG_LEN    0x4204
#define BGE_APE_HOST_INIT_COUNT 0x4208
#define BGE_APE_HOST_DRIVER_ID  0x420C
#define BGE_APE_HOST_BEHAVIOR   0x4210
#define  BGE_APE_BEHAV_NO_PHYLOCK 0x00000001
#define BGE_APE_HOST_HEARTBEAT_MS 0x4214
#define BGE_APE_HOST_DRVR_STATE 0x421C
#define  BGE_APE_DRVR_START      0x00000001
#define BGE_APE_EVENT_STATUS    0x4300
#define  BGE_APE_EVT_DRIVER      0x00000010
#define  BGE_APE_EVT_STATE_CHNGE 0x00000500
#define  BGE_APE_EVT_START       0x00010000
#define  BGE_APE_EVT_PENDING     0x80000000u
#define BGE_APE_LOCK_PHY0       0
#define BGE_APE_LOCK_GRC        1
#define BGE_APE_LOCK_MEM        4
#define BGE_APE_LOCK_GPIO       7

/* Bit del cerrojo para una función PCI (las de PHY siempre usan el del driver). */
static inline uint32_t bge_ape_bit(uint8_t funcao, int cerrojo)
{
    if (cerrojo == BGE_APE_LOCK_PHY0 || cerrojo == 2 || cerrojo == 3 || cerrojo == 5 || funcao == 0)
        return BGE_APE_LOCK_DRIVER;
    return 1u << funcao;
}

/* Cerrojo del PHY de cada función: PHY0, PHY1, PHY2, PHY3 = 0, 2, 3, 5. */
static inline int bge_ape_cerrojo_phy(uint8_t funcao)
{
    static const int c[4] = { 0, 2, 3, 5 };
    return c[funcao & 3];
}

/* ---------------------------------------------------------- identificación */

#define BGE_ASIC_USAR_PRODID    0x0F
#define BGE_ASIC_5762           0x5762

typedef struct {
    uint16_t    modelo;
    const char *nome;
} bge_modelo_t;

/* Solo lo que se puede probar (D611): la BCM5762 del EliteBook 745 G3. La 5725
 * y la 5727 son del mismo silicio, pero nadie las tiene para probar. */
static const bge_modelo_t bge_modelos[] = {
    { 0x1687, "Broadcom BCM5762 NetXtreme Gigabit" },
};
#define BGE_N_MODELOS (sizeof bge_modelos / sizeof bge_modelos[0])

static inline const bge_modelo_t *bge_modelo(uint16_t fabricante, uint16_t modelo)
{
    if (fabricante != BGE_FABRICANTE) return 0;
    for (unsigned i = 0; i < BGE_N_MODELOS; i++)
        if (bge_modelos[i].modelo == modelo) return &bge_modelos[i];
    return 0;
}

/* Identificador del chip: el de MISC_HOST_CTRL (bits 31:16) o, si su ASIC es
 * 0x0F, el registro de producto (para la 5762, el de 0xF4). */
static inline uint32_t bge_chip_id(uint32_t misc_host_ctrl, uint32_t prodid)
{
    uint32_t id = misc_host_ctrl >> 16;
    if ((id >> 12) == BGE_ASIC_USAR_PRODID) id = prodid;
    return id;
}
static inline uint32_t bge_asic(uint32_t chip_id) { return chip_id >> 12; }

/* «A0», «B1»...: la letra es el paso del silicio y el número, la revisión del metal. */
static inline void bge_rev_texto(uint32_t chip_id, char s[4])
{
    s[0] = (char)('A' + ((chip_id >> 8) & 0xF));
    uint32_t metal = chip_id & 0xFF;
    s[1] = (char)('0' + (metal % 10));
    s[2] = 0;
    if (metal >= 10) { s[1] = (char)('0' + (metal / 10) % 10); s[2] = (char)('0' + metal % 10); }
    s[3] = 0;
}

/* ---------------------------------------------------------- MAC */

/* Buzón de la SRAM: HI = «HK» (0x484B) en los 16 bits altos + los dos primeros bytes. */
static inline bool bge_mac_de_sram(uint32_t hi, uint32_t lo, uint8_t mac[6])
{
    if ((hi >> 16) != 0x484B) return false;
    mac[0] = (uint8_t)(hi >> 8); mac[1] = (uint8_t)hi;
    mac[2] = (uint8_t)(lo >> 24); mac[3] = (uint8_t)(lo >> 16);
    mac[4] = (uint8_t)(lo >> 8); mac[5] = (uint8_t)lo;
    return true;
}

/* MAC_ADDR_0: HI con los dos primeros bytes, LO con los cuatro últimos. */
static inline void bge_mac_de_regs(uint32_t hi, uint32_t lo, uint8_t mac[6])
{
    mac[0] = (uint8_t)(hi >> 8); mac[1] = (uint8_t)hi;
    mac[2] = (uint8_t)(lo >> 24); mac[3] = (uint8_t)(lo >> 16);
    mac[4] = (uint8_t)(lo >> 8); mac[5] = (uint8_t)lo;
}

static inline void bge_mac_para_regs(const uint8_t mac[6], uint32_t *hi, uint32_t *lo)
{
    *hi = (uint32_t)mac[0] << 8 | mac[1];
    *lo = (uint32_t)mac[2] << 24 | (uint32_t)mac[3] << 16 | (uint32_t)mac[4] << 8 | mac[5];
}

/* Semilla del retroceso aleatorio de envío (half-duplex): la suma de los bytes. */
static inline uint32_t bge_semilla_backoff(const uint8_t mac[6])
{
    uint32_t s = 0;
    for (int i = 0; i < 6; i++) s += mac[i];
    return s & 0x3FF;
}

/* Una MAC de verdad: ni todo ceros, ni todo unos, ni de grupo (multicast). */
static inline bool bge_mac_valida(const uint8_t mac[6])
{
    uint8_t o = 0, a = 0xFF;
    for (int i = 0; i < 6; i++) { o |= mac[i]; a &= mac[i]; }
    return o != 0 && a != 0xFF && !(mac[0] & 1);
}

/* ---------------------------------------------------------- anillos y descriptores */

#define BGE_STD_ANEL     512    /* tamaño del anillo estándar de recepción (fijo para esta familia) */
#define BGE_RET_ANEL     1024   /* anillo de retorno (el que usan tg3 y bge(4) con la 5762) */
#define BGE_TX_ANEL      512    /* anillo de envío en la memoria del PC */
#define BGE_RX_DMA       1536   /* bytes de cada búfer de recepción */
#define BGE_CRC          4

/* maxlen_flags de los RCB: el tamaño del anillo arriba y, en el estándar, el
 * tamaño del búfer en los bits 15:2. */
static inline uint32_t bge_rcb_std(void) { return (uint32_t)BGE_STD_ANEL << 16 | (uint32_t)BGE_RX_DMA << 2; }
static inline uint32_t bge_rcb_tx(void) { return (uint32_t)BGE_TX_ANEL << 16; }
static inline uint32_t bge_rcb_ret(void) { return (uint32_t)BGE_RET_ANEL << 16; }

/* Descriptor de recepción (32 bytes, ocho palabras; el mismo formato en el anillo
 * estándar y en el de retorno):
 *   0 dirección alta, 1 dirección baja, 2 índice << 16 | longitud,
 *   3 tipo << 16 | indicadores, 4 sumas IP/TCP, 5 errores << 16 | VLAN, 6 -, 7 opaco. */
#define BGE_RXD_FLAG_END        0x0004
#define BGE_RXD_OPACO_STD       0x00010000u
#define BGE_RXD_OPACO_ANEL      0x00070000u
#define BGE_RXD_ERR_CRC         0x00010000u
#define BGE_RXD_ERR_COLISAO     0x00020000u
#define BGE_RXD_ERR_ENLACE      0x00040000u
#define BGE_RXD_ERR_PHY         0x00080000u
#define BGE_RXD_ERR_NIBBLE      0x00100000u   /* «odd nibble» en MII: no es un error de verdad */
#define BGE_RXD_ERR_MAC         0x00200000u
#define BGE_RXD_ERR_CORTA       0x00400000u
#define BGE_RXD_ERR_SEM_RECURSO 0x00800000u
#define BGE_RXD_ERR_ENORME      0x01000000u
#define BGE_RXD_ERR_MASCARA     (BGE_RXD_ERR_CRC | BGE_RXD_ERR_COLISAO | BGE_RXD_ERR_ENLACE | BGE_RXD_ERR_PHY | \
                                 BGE_RXD_ERR_MAC | BGE_RXD_ERR_CORTA | BGE_RXD_ERR_SEM_RECURSO | BGE_RXD_ERR_ENORME)

/* Un búfer libre para el anillo estándar (indice = el número del búfer, que la
 * tarjeta devuelve en el campo opaco y en el de índice). */
static inline void bge_rxd_montar(volatile uint32_t d[8], uint32_t fisico, uint32_t indice)
{
    d[0] = 0;                                  /* la memoria del SaguiOS está por debajo de 4 GB */
    d[1] = fisico;
    d[2] = (indice & 0xFFFF) << 16 | BGE_RX_DMA;
    d[3] = BGE_RXD_FLAG_END;
    d[4] = 0;
    d[5] = 0;
    d[6] = 0;
    d[7] = BGE_RXD_OPACO_STD | (indice & 0xFFFF);
}

typedef enum {
    BGE_RX_BIEN = 0,
    BGE_RX_ERROR,        /* la tarjeta marcó un error (CRC, colisión, corta...) */
    BGE_RX_TAMANO,       /* longitud imposible */
    BGE_RX_OTRO_ANEL,    /* no viene del anillo estándar (no se usan los otros) */
    BGE_RX_INDICE,       /* búfer fuera de rango */
} bge_rx_t;

typedef struct {
    bge_rx_t estado;
    uint32_t indice;     /* búfer (del campo opaco) */
    uint32_t n;          /* bytes sin el CRC */
    uint32_t erros;      /* los bits de error, para el diagnóstico */
} bge_rx_info_t;

static inline bge_rx_info_t bge_ret_decodificar(const volatile uint32_t d[8], uint32_t n_buf, uint32_t max_trama)
{
    bge_rx_info_t r = { BGE_RX_BIEN, 0, 0, 0 };
    uint32_t opaco = d[7], bytes = d[2] & 0xFFFF;
    r.indice = opaco & 0xFFFF;
    r.erros = d[5] & 0xFFFF0000u;
    if ((opaco & BGE_RXD_OPACO_ANEL) != BGE_RXD_OPACO_STD) { r.estado = BGE_RX_OTRO_ANEL; return r; }
    if (r.indice >= n_buf) { r.estado = BGE_RX_INDICE; return r; }
    /* D611 (revisión): el «odd nibble» solo no es error, pero no tapa los demás: una trama con
     * él y con CRC malo o corta se descarta (la máscara no lo incluye). */
    if (r.erros & BGE_RXD_ERR_MASCARA) { r.estado = BGE_RX_ERROR; return r; }
    if (bytes < BGE_CRC + 14 || bytes - BGE_CRC > max_trama) { r.estado = BGE_RX_TAMANO; return r; }
    r.n = bytes - BGE_CRC;
    return r;
}

/* Descriptor de envío (16 bytes): dirección alta, baja, longitud << 16 | indicadores, VLAN. */
#define BGE_TXD_FLAG_END        0x0004
static inline void bge_txd_montar(volatile uint32_t d[4], uint32_t fisico, uint32_t n)
{
    d[0] = 0;
    d[1] = fisico;
    d[2] = (n & 0xFFFF) << 16 | BGE_TXD_FLAG_END;
    d[3] = 0;
}

static inline uint32_t bge_avanzar(uint32_t i, uint32_t k, uint32_t n) { return (i + k) % n; }
static inline uint32_t bge_ocupados(uint32_t prod, uint32_t cons, uint32_t n) { return (prod + n - cons) % n; }

/* Bloque de estado (modo de 32 bytes), como palabras de 32 bits de la CPU:
 *   0 estado (bit 0 = actualizado, bit 1 = cambio de enlace), 1 etiqueta,
 *   2 consumidor del anillo estándar << 16 | del jumbo, 3 mini,
 *   4 consumidor de envío << 16 | productor del anillo de retorno 0. */
#define BGE_SB_ACTUALIZADO      0x00000001
#define BGE_SB_ENLACE           0x00000002
#define BGE_SB_ERRO             0x00000004
static inline uint32_t bge_sb_ret_prod(uint32_t palavra4) { return palavra4 & 0xFFFF; }
static inline uint32_t bge_sb_tx_cons(uint32_t palavra4) { return palavra4 >> 16; }
static inline uint32_t bge_sb_std_cons(uint32_t palavra2) { return palavra2 >> 16; }

/* ---------------------------------------------------------- valores de registros */

/* MISC_HOST_CTRL del driver: interrupción enmascarada, registros en orden de la
 * CPU (intercambio de palabras en el bus), acceso indirecto y PCISTATE escribible. */
static inline uint32_t bge_misc_host_ctrl(bool mascarar_irq)
{
    return (mascarar_irq ? BGE_MHC_MASK_PCI_INT : 0) | BGE_MHC_WORD_SWAP | BGE_MHC_INDIR_ACCESS | BGE_MHC_PCISTATE_RW;
}

/* PCISTATE tras el reinicio: ROM y reintentos; con el APE, que el driver pueda escribir en él. */
static inline uint32_t bge_pcistate(bool ape)
{
    uint32_t v = BGE_PCISTATE_ROM_ENABLE | BGE_PCISTATE_ROM_RETRY;
    if (ape) v |= BGE_PCISTATE_APE_CTL_WR | BGE_PCISTATE_APE_SHMEM_WR | BGE_PCISTATE_APE_PSPACE_WR;
    return v;
}

/* DMA_RW_CTRL de la familia 57765+: lo que dejó el arranque, órdenes PCI 7
 * (escritura) y 6 (lectura) y sin alineamiento a la línea de caché. */
static inline uint32_t bge_dma_rw_ctrl(uint32_t atual)
{
    return (atual & ~(uint32_t)BGE_DMA_RW_DIS_CACHE_ALIGN) | 0x7u << 28 | 0x6u << 24 | BGE_DMA_RW_DIS_CACHE_ALIGN;
}

/* GRC_MODE: datos y descriptores en el orden de la CPU (little-endian), los
 * bits del canal del APE (B2HRX/HTX2B) que dejó el firmware, descriptores de
 * envío en la memoria del PC, sin la pseudo-cabecera en las sumas de envío,
 * «pila del PC en marcha» e interrupciones por atención del MAC (y, en la
 * 5762, por la de flujo: arreglo de las estadísticas). */
#define BGE_GRCMODE_APE_BITS (BGE_GRCMODE_B2HRX_BSWAP | BGE_GRCMODE_B2HRX_WSWAP | BGE_GRCMODE_B2HRX_ENABLE | \
                              BGE_GRCMODE_HTX2B_ENABLE)
static inline uint32_t bge_grc_mode(uint32_t atual, bool tambem_host)
{
    uint32_t v = BGE_GRCMODE_WSWAP_NONFRM | BGE_GRCMODE_BSWAP_DATA | BGE_GRCMODE_WSWAP_DATA | BGE_GRCMODE_IRQ_FLOW_ATTN;
    v |= atual & BGE_GRCMODE_APE_BITS;
    if (tambem_host)
        v |= BGE_GRCMODE_HOST_SENDBDS | BGE_GRCMODE_NO_TX_PHDR | BGE_GRCMODE_IRQ_MAC_ATTN | BGE_GRCMODE_HOST_STACKUP;
    return v;
}

/* Prescaler del reloj de 32 bits: 65 (66 MHz / 66 = 1 MHz). */
static inline uint32_t bge_misc_cfg_prescaler(uint32_t atual)
{
    return (atual & ~0xFFu) | (65u << 1);
}

/* RDMA_RSRVCTRL de la 5762 (errata): margen de envío de 320 bytes y marcas
 * de la FIFO a 1,5 KB, más el arreglo del desbordamiento de la FIFO. */
static inline uint32_t bge_rdma_rsrvctrl(uint32_t atual)
{
    uint32_t v = atual & ~(BGE_RSRV_TXMRGN_MASK | BGE_RSRV_LWM_MASK | BGE_RSRV_HWM_MASK);
    return v | BGE_RSRV_TXMRGN_320B | BGE_RSRV_LWM_1_5K | BGE_RSRV_HWM_1_5K | BGE_RSRV_FIFO_OFLW_FIX;
}

/* RDMAC_MODE: el motor con todas sus atenciones, ráfagas largas (PCIe), LSO
 * permitido como en las referencias (no se usa) y el bit del canal del APE. */
static inline uint32_t bge_rdmac_mode(uint32_t atual)
{
    return 0x000003FEu | 0x00030000u /* ráfagas largas */ | 0x08000000u | 0x10000000u /* LSO IPv4/IPv6 */ |
           (atual & BGE_RDMAC_H2BNC_VLAN);
}

/* WDMAC_MODE: el motor con sus atenciones y el arreglo de la etiqueta de estado. */
static inline uint32_t bge_wdmac_mode(void) { return 0x000003FEu | 0x20000000u; }

/* TX_LENGTHS: IPG 6, IPG_CRS 2 y tiempo de ranura 32 (0xFF en 1000 half-duplex);
 * en la 5762 se conservan los campos de tramas jumbo y de cuenta atrás. */
static inline uint32_t bge_tx_lengths(uint32_t atual, bool gigabit_half)
{
    uint32_t v = 2u << 12 | 6u << 8 | (gigabit_half ? 0xFFu : 32u);
    return v | (atual & (BGE_TXLEN_JMB_MASK | BGE_TXLEN_CNT_DN_MASK));
}

static inline uint32_t bge_tx_mode(uint32_t atual)
{
    return BGE_TXMODE_ENABLE | BGE_TXMODE_MBUF_FIX | (atual & (BGE_TXMODE_JMB_FRM_LEN | BGE_TXMODE_CNT_DN_MODE));
}

static inline uint32_t bge_rx_mode(void) { return BGE_RXMODE_ENABLE | BGE_RXMODE_IPV6_CSUM | BGE_RXMODE_IPV4_FRAG_FIX; }

/* Umbral de reposición del anillo estándar: min(caché de 128 / 2, búferes / 8). */
static inline uint32_t bge_umbral_std(uint32_t n_buf)
{
    uint32_t h = n_buf / 8;
    if (h < 1) h = 1;
    return h < 64 ? h : 64;
}

/* DevCtl de PCIe: sin «relaxed ordering» (bit 4) ni «no snoop» (bit 11) y la
 * lectura máxima (bits 14:12) como mucho de 2048 bytes (errata de algunas
 * placas AMD con la 5762). */
static inline uint16_t bge_devctl(uint16_t atual)
{
    uint16_t v = (uint16_t)(atual & ~((1u << 4) | (1u << 11)));
    if (((v >> 12) & 7) > 4) v = (uint16_t)((v & ~(7u << 12)) | 4u << 12);
    return v;
}

/* ---------------------------------------------------------- PHY */

#define BGE_MII_BMCR     0x00
#define BGE_MII_BMSR     0x01
#define BGE_MII_PHYID1   0x02
#define BGE_MII_PHYID2   0x03
#define BGE_MII_ANAR     0x04
#define BGE_MII_ANLPAR   0x05
#define BGE_MII_GTCR     0x09   /* control 1000BASE-T */
#define BGE_MII_GTSR     0x0A   /* estado 1000BASE-T */
#define BGE_MII_AUXSTAT  0x19   /* estado auxiliar de los PHY de Broadcom */
#define BGE_BMCR_RESET   0x8000
#define BGE_BMCR_AUTOEN  0x1000
#define BGE_BMCR_RESTART 0x0200
#define BGE_BMSR_LINK    0x0004
#define BGE_BMSR_ACOMP   0x0020
#define BGE_ANAR_10      0x0020
#define BGE_ANAR_10_FD   0x0040
#define BGE_ANAR_TX      0x0080
#define BGE_ANAR_TX_FD   0x0100
#define BGE_ANAR_CSMA    0x0001
#define BGE_GTCR_1000FD  0x0200
#define BGE_GTCR_1000HD  0x0100
#define BGE_GTSR_1000FD  0x0800   /* el otro lado anuncia 1000 full */
#define BGE_GTSR_1000HD  0x0400
#define BGE_AUX_SPD_MASK 0x0700

/* Lo que se anuncia: 10/100/1000 en los dos dúplex, sin pausa (la pila no la usa). */
static inline uint16_t bge_anar(void) { return BGE_ANAR_10 | BGE_ANAR_10_FD | BGE_ANAR_TX | BGE_ANAR_TX_FD | BGE_ANAR_CSMA; }
static inline uint16_t bge_gtcr(uint16_t atual)
{
    return (uint16_t)((atual & ~(BGE_GTCR_1000FD | BGE_GTCR_1000HD)) | BGE_GTCR_1000FD | BGE_GTCR_1000HD);
}

/* Identificador del PHY de la 5762 (registros 2 y 3, sin la revisión). */
static inline bool bge_phy_5762(uint16_t id1, uint16_t id2) { return id1 == 0x600D && (id2 & 0xFFF0) == 0x8780; }

typedef struct {
    bool     enlace;
    uint16_t velocidade;   /* 10, 100, 1000; 0 = sin resolver */
    bool     completo;     /* full-duplex */
    bool     de_aux;       /* resuelto por el registro auxiliar (si no, por lo anunciado) */
} bge_enlace_t;

/* Velocidad y dúplex: del registro auxiliar de los PHY de Broadcom y, si no
 * dice nada, de lo común entre lo anunciado y lo del otro lado (802.3). */
static inline bge_enlace_t bge_phy_resolver(uint16_t bmsr, uint16_t aux, uint16_t anar, uint16_t anlpar, uint16_t gtcr,
                                            uint16_t gtsr)
{
    bge_enlace_t e = { false, 0, false, false };
    if (!(bmsr & BGE_BMSR_LINK)) return e;
    e.enlace = true;
    if (aux != 0xFFFF) {
        switch (aux & BGE_AUX_SPD_MASK) {
        case 0x0100: e.velocidade = 10;   e.completo = false; e.de_aux = true; break;
        case 0x0200: e.velocidade = 10;   e.completo = true;  e.de_aux = true; break;
        case 0x0300: e.velocidade = 100;  e.completo = false; e.de_aux = true; break;
        case 0x0500: e.velocidade = 100;  e.completo = true;  e.de_aux = true; break;
        case 0x0600: e.velocidade = 1000; e.completo = false; e.de_aux = true; break;
        case 0x0700: e.velocidade = 1000; e.completo = true;  e.de_aux = true; break;
        default: break;   /* 0 = sin resolver; 0x400 = 100BASE-T4 (no lo hay) */
        }
    }
    if (!e.de_aux) {
        uint16_t comum = anar & anlpar;
        if ((gtcr & BGE_GTCR_1000FD) && (gtsr & BGE_GTSR_1000FD))      { e.velocidade = 1000; e.completo = true; }
        else if ((gtcr & BGE_GTCR_1000HD) && (gtsr & BGE_GTSR_1000HD)) { e.velocidade = 1000; }
        else if (comum & BGE_ANAR_TX_FD)  { e.velocidade = 100; e.completo = true; }
        else if (comum & BGE_ANAR_TX)     { e.velocidade = 100; }
        else if (comum & BGE_ANAR_10_FD)  { e.velocidade = 10; e.completo = true; }
        else if (comum & BGE_ANAR_10)     { e.velocidade = 10; }
    }
    if (e.velocidade == 0) e.enlace = false;   /* con enlace pero sin resolver: esperar a la próxima vuelta */
    return e;
}

/* MAC_MODE con el enlace: GMII a 1000, MII a 10/100, y el half-duplex. El
 * resto (motores, estadísticas, canal del APE) se conserva. */
static inline uint32_t bge_mac_mode_enlace(uint32_t atual, bge_enlace_t e)
{
    uint32_t v = atual & ~(uint32_t)(BGE_MACMODE_PORT_MASK | BGE_MACMODE_HALF_DUPLEX);
    v |= e.velocidade == 1000 ? BGE_MACMODE_PORT_GMII : BGE_MACMODE_PORT_MII;
    if (e.enlace && !e.completo) v |= BGE_MACMODE_HALF_DUPLEX;
    return v;
}

/* D611: revisiones probadas en hardware real (se encienden solas al arrancar); el resto, experimental. */
#define BGE_CHIPID_5762_B0 0x05762100u   /* HP EliteBook 745 G3, 2026-12-03 */
static inline bool bge_revisao_confirmada(uint32_t chip_id)
{
    return chip_id == BGE_CHIPID_5762_B0;
}

#endif
