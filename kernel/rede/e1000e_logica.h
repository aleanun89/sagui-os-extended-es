// SPDX-License-Identifier: GPL-3.0-only
/* e1000e_logica.h - la parte pura del driver e1000e (D619): las Intel I219 de
 * los PCH de Tiger Lake y Alder Lake (la 8086:15fb del Fujitsu LIFEBOOK U7411)
 * y la 82574L (la «e1000e» que emula el QEMU), con registros, modelos, acceso
 * al PHY por MDIC (páginas y direcciones), descriptores, enlace y los valores
 * de las erratas. Sin acceso al hardware, para probarla en el anfitrión
 * (tests/recursos/e1000e_anfitriao.c, tests/h617_red_e1000e.py) con el mismo
 * código que compila el kernel.
 *
 * Código propio (D619). Las direcciones, los bits y las secuencias son los de
 * la documentación de Intel (manual de los 8254x/82574, «I217/I218/I219
 * specification update») contrastados con el código compartido de Intel que
 * usa em(4) de FreeBSD (sys/dev/e1000, BSD-3-Clause): se tomaron valores y
 * orden de los pasos, no código (docs/terceros.md, D619). Nada del e1000e de
 * Linux (GPL v2 sin «o posterior»). */
#ifndef SAGUI_E1000E_LOGICA_H
#define SAGUI_E1000E_LOGICA_H
#ifdef SAGUI_KERNEL
#include "tipos.h"
#else
#include <stdbool.h>
#include <stdint.h>
#endif

/* ---------------------------------------------------------- registros (BAR 0, 128 KB) */

#define E1E_CTRL        0x00000
#define  E1E_CTRL_FD          0x00000001u
#define  E1E_CTRL_GIO_MASTER_DISABLE 0x00000004u
#define  E1E_CTRL_ASDE        0x00000020u
#define  E1E_CTRL_SLU         0x00000040u
#define  E1E_CTRL_FRCSPD      0x00000800u
#define  E1E_CTRL_FRCDPX      0x00001000u
#define  E1E_CTRL_LANPHYPC_OVERRIDE 0x00010000u
#define  E1E_CTRL_LANPHYPC_VALUE    0x00020000u
#define  E1E_CTRL_MEHE        0x00080000u   /* «memory error handling» (ECC del búfer de paquetes) */
#define  E1E_CTRL_RST         0x04000000u
#define  E1E_CTRL_RFCE        0x08000000u
#define  E1E_CTRL_TFCE        0x10000000u
#define  E1E_CTRL_PHY_RST     0x80000000u
#define E1E_STATUS      0x00008
#define  E1E_STATUS_FD        0x00000001u
#define  E1E_STATUS_LU        0x00000002u
#define  E1E_STATUS_SPEED_MASK 0x000000C0u
#define  E1E_STATUS_LAN_INIT_DONE 0x00000200u
#define  E1E_STATUS_PHYRA     0x00000400u   /* «PHY reset asserted»: se borra a mano */
#define  E1E_STATUS_GIO_MASTER_ENABLE 0x00080000u
#define E1E_STRAP       0x0000C   /* solo lectura: se escribe en él para ordenar el reinicio (PCH) */
#define E1E_EECD        0x00010   /* 82574: EECD; en las PCH es FEXTNVM6 */
#define  E1E_EECD_AUTO_RD     0x00000200u
#define E1E_FEXTNVM6    0x00010
#define E1E_CTRL_EXT    0x00018
#define  E1E_CTRL_EXT_LPCD    0x00000004u   /* el LANPHYPC terminó */
#define  E1E_CTRL_EXT_FORCE_SMBUS 0x00000800u
#define  E1E_CTRL_EXT_RO_DIS  0x00020000u
#define  E1E_CTRL_EXT_PHYPDEN 0x00100000u
#define  E1E_CTRL_EXT_BIT22   0x00400000u
#define  E1E_CTRL_EXT_DRV_LOAD 0x10000000u   /* «el driver está cargado» (para el ME) */
#define E1E_MDIC        0x00020
#define  E1E_MDIC_OP_WRITE    0x04000000u
#define  E1E_MDIC_OP_READ     0x08000000u
#define  E1E_MDIC_READY       0x10000000u
#define  E1E_MDIC_ERROR       0x40000000u
#define E1E_FEXTNVM4    0x00024
#define  E1E_FEXTNVM4_BEACON_MASK  0x7u
#define  E1E_FEXTNVM4_BEACON_8USEC 0x7u
#define E1E_FEXTNVM     0x00028
#define  E1E_FEXTNVM_SW_CONFIG_ICH8M 0x08000000u   /* la configuración del PHY (LCD) la tendría que hacer el driver */
#define E1E_FEXTNVM3    0x0003C
#define  E1E_FEXTNVM3_PHY_CFG_COUNTER_MASK  0x0C000000u
#define  E1E_FEXTNVM3_PHY_CFG_COUNTER_50MSEC 0x08000000u
#define E1E_ICR         0x000C0   /* ¡leerlo borra las causas! */
#define E1E_IMC         0x000D8
#define E1E_RCTL        0x00100
#define  E1E_RCTL_EN          0x00000002u
#define  E1E_RCTL_BAM         0x00008000u
#define  E1E_RCTL_SECRC       0x04000000u
#define E1E_TCTL        0x00400
#define  E1E_TCTL_EN          0x00000002u
#define  E1E_TCTL_PSP         0x00000008u
#define  E1E_TCTL_RTLC        0x01000000u
#define  E1E_TCTL_MULR        0x10000000u
#define E1E_TIPG        0x00410
#define  E1E_TIPG_IPGT_MASK   0x000003FFu
#define E1E_FEXTNVM7    0x000E4
#define  E1E_FEXTNVM7_DISABLE_SMB_PERST 0x00000020u
#define E1E_EXTCNF_CTRL 0x00F00
#define  E1E_EXTCNF_SWFLAG    0x00000020u   /* el semáforo software/firmware (también MDIO en la 82574) */
#define  E1E_EXTCNF_GATE_PHY_CFG 0x00000080u
#define  E1E_EXTCNF_CTRL_PONTEIRO(v) (((v) >> 16) & 0x0FFFu)   /* la región extendida de la NVM, en palabras dobles */
#define E1E_EXTCNF_SIZE 0x00F08
#define  E1E_EXTCNF_SIZE_ENTRADAS(v) (((v) >> 16) & 0xFFu)  /* entradas de la región (dos palabras cada una) */
#define E1E_PHY_CTRL    0x00F10
#define E1E_LEDCTL      0x00E00
#define E1E_IOSFPC      0x00F28
#define E1E_MPC         0x04010   /* estadística: tramas perdidas por falta de sitio (se borra al leerla) */
#define E1E_RNBC        0x040A0   /* estadística: recepción sin descriptor libre (se borra al leerla) */
#define E1E_PBA         0x01000
#define  E1E_PBA_26K          0x001Au
#define  E1E_PBA_20K          0x0014u   /* 82574 */
#define E1E_PBECCSTS    0x0100C
#define  E1E_PBECCSTS_ECC_ENABLE 0x00010000u
#define E1E_RDBAL       0x02800
#define E1E_RDBAH       0x02804
#define E1E_RDLEN       0x02808
#define E1E_RDH         0x02810
#define E1E_RDT         0x02818
#define E1E_RDTR        0x02820
#define E1E_RXDCTL      0x02828
#define E1E_KABGTXD     0x03004
#define  E1E_KABGTXD_BGSQLBIAS 0x00050000u
#define E1E_TDBAL       0x03800
#define E1E_TDBAH       0x03804
#define E1E_TDLEN       0x03808
#define E1E_TDH         0x03810
#define E1E_TDT         0x03818
#define E1E_TXDCTL0     0x03828
#define E1E_TXDCTL1     0x03928
#define  E1E_TXDCTL_WTHRESH_MASK 0x003F0000u
#define  E1E_TXDCTL_PTHRESH_MASK 0x0000003Fu
#define  E1E_TXDCTL_FULL_TX_DESC_WB 0x01010000u
#define  E1E_TXDCTL_MAX_TX_DESC_PREFETCH 0x0100001Fu
#define  E1E_TXDCTL_BIT22     0x00400000u
#define E1E_TARC0       0x03840
#define E1E_TARC1       0x03940
#define E1E_RFCTL       0x05008
#define  E1E_RFCTL_NFSW_DIS   0x00000040u
#define  E1E_RFCTL_NFSR_DIS   0x00000080u
#define E1E_MTA         0x05200   /* 128 palabras */
#define E1E_RAL0        0x05400
#define E1E_RAH0        0x05404
#define  E1E_RAH_AV           0x80000000u   /* la dirección es válida */
#define E1E_GCR         0x05B00
#define  E1E_GCR_NO_SNOOP_ALL 0x0000003Fu
#define  E1E_GCR_BIT22        0x00400000u   /* 82574 */
#define E1E_H2ME        0x05B50
#define  E1E_H2ME_ULP         0x00000800u
#define  E1E_H2ME_ENFORCE_SETTINGS 0x00001000u
#define E1E_FWSM        0x05B54
#define  E1E_FWSM_RSPCIPHY    0x00000040u   /* el ME permite reiniciar el PHY */
#define  E1E_FWSM_ULP_CFG_DONE 0x00000400u
#define  E1E_FWSM_FW_VALID    0x00008000u   /* hay firmware del ME en marcha */
#define E1E_GCR2        0x05B64
#define E1E_FEXTNVM9    0x05BB4
#define E1E_FEXTNVM11   0x05BBC
#define  E1E_FEXTNVM11_DISABLE_MULR_FIX 0x00002000u
#define E1E_FFLT_DBG    0x05F04
#define  E1E_FFLT_DBG_DMA_CLK_UNGATE 0x00001000u   /* TGP y posteriores: evita perder tramas */

#define E1E_REGS_BYTES  0x20000

/* Flash SPI del PCH (D619, 2026-12-20: SOLO LECTURA, autorizado por el mantenedor). En SPT y posteriores los registros
 * de la región GbE están en el BAR 0 a partir de 0xE000 y solo admiten accesos de 32 bits: HSFSTS en la mitad baja y
 * HSFCTL en la alta del mismo registro. Valores del código compartido de Intel de em(4) (e1000_read_flash_data32_ich8lan,
 * e1000_flash_cycle_init_ich8lan, e1000_flash_cycle_ich8lan). Solo se usa el ciclo de LECTURA (0): ni escritura (2) ni
 * borrado (3) existen en este driver. */
#define E1E_FLASH_BASE   0x0E000
#define E1E_FLASH_HSFSTS (E1E_FLASH_BASE + 0x04)
#define E1E_FLASH_FADDR  (E1E_FLASH_BASE + 0x08)
#define E1E_FLASH_FDATA0 (E1E_FLASH_BASE + 0x10)
#define  E1E_HSFSTS_FLCDONE   0x0001u   /* ciclo terminado (se borra escribiendo 1) */
#define  E1E_HSFSTS_FLCERR    0x0002u   /* error del ciclo (se borra escribiendo 1) */
#define  E1E_HSFSTS_DAEL      0x0004u   /* acceso denegado (se borra escribiendo 1) */
#define  E1E_HSFSTS_FLCINPROG 0x0020u
#define  E1E_HSFSTS_FLDESVALID 0x4000u  /* descriptor de la flash válido */
#define  E1E_HSFCTL_FLCGO     0x0001u
#define  E1E_HSFCTL_4_BYTES   0x0300u   /* fldbcount = 3: cuatro bytes */
#define E1E_NVM_PALAVRA_ASSINATURA 0x13  /* bits 15:14 = 10b en el banco válido */

/* Espacio de configuración PCI: las SPT y posteriores avisan aquí de que hay
 * descriptores a medias en la caché de la tarjeta y que reiniciarla así la cuelga. */
#define E1E_PCICFG_DESC_RING_STATUS 0xE4
#define  E1E_FLUSH_DESC_REQUIRED 0x0100u

/* TARC0: en las SPT/KBL, como mucho dos peticiones de lectura en vuelo (errata). */
#define E1E_TARC0_CB_MULTIQ_MASK 0x30000000u
#define E1E_TARC0_CB_MULTIQ_2_REQ 0x20000000u

/* ---------------------------------------------------------- modelos */

enum {
    E1E_FAM_82574 = 1,   /* 82574L/82583 (PCIe sin PCH: la que emula el QEMU) */
    E1E_FAM_PCH_TGP,     /* I219 de Tiger Lake (PCH «tgp») */
    E1E_FAM_PCH_ADP,     /* I219 de Alder Lake / Raptor Lake (PCH «adp»): mismo camino que la TGP */
};

typedef struct {
    uint16_t    modelo;
    uint8_t     familia;
    const char *nome;
} e1000e_modelo_t;

static const e1000e_modelo_t e1000e_modelos[] = {
    { 0x10D3, E1E_FAM_82574,   "Intel 82574L Gigabit" },
    { 0x15FB, E1E_FAM_PCH_TGP, "Intel I219-LM (13, Tiger Lake)" },
    { 0x15FC, E1E_FAM_PCH_TGP, "Intel I219-V (13, Tiger Lake)" },
    { 0x15F9, E1E_FAM_PCH_TGP, "Intel I219-LM (14, Tiger Lake)" },
    { 0x15FA, E1E_FAM_PCH_TGP, "Intel I219-V (14, Tiger Lake)" },
    { 0x15F4, E1E_FAM_PCH_TGP, "Intel I219-LM (15, Tiger Lake)" },
    { 0x15F5, E1E_FAM_PCH_TGP, "Intel I219-V (15, Tiger Lake)" },
    { 0x1A1E, E1E_FAM_PCH_ADP, "Intel I219-LM (16, Alder Lake)" },
    { 0x1A1F, E1E_FAM_PCH_ADP, "Intel I219-V (16, Alder Lake)" },
    { 0x1A1C, E1E_FAM_PCH_ADP, "Intel I219-LM (17, Alder Lake)" },
    { 0x1A1D, E1E_FAM_PCH_ADP, "Intel I219-V (17, Alder Lake)" },
    { 0x550C, E1E_FAM_PCH_ADP, "Intel I219-LM (19, Alder Lake)" },
    { 0x550D, E1E_FAM_PCH_ADP, "Intel I219-V (19, Alder Lake)" },
    { 0x0DC7, E1E_FAM_PCH_ADP, "Intel I219-LM (22, Raptor Lake)" },
    { 0x0DC8, E1E_FAM_PCH_ADP, "Intel I219-V (22, Raptor Lake)" },
    { 0x0DC5, E1E_FAM_PCH_ADP, "Intel I219-LM (23, Raptor Lake)" },
    { 0x0DC6, E1E_FAM_PCH_ADP, "Intel I219-V (23, Raptor Lake)" },
};

static inline const e1000e_modelo_t *e1000e_modelo(uint16_t fabricante, uint16_t modelo)
{
    if (fabricante != 0x8086) return 0;
    for (uint32_t i = 0; i < sizeof e1000e_modelos / sizeof e1000e_modelos[0]; i++)
        if (e1000e_modelos[i].modelo == modelo) return &e1000e_modelos[i];
    return 0;
}

static inline bool e1000e_es_pch(uint8_t familia) { return familia == E1E_FAM_PCH_TGP || familia == E1E_FAM_PCH_ADP; }

/* Los modelos probados en hardware real se encienden solos; los demás arrancan
 * solo detectados («ifconfig eth0 experimental» los enciende). La I219-LM
 * 8086:15fb del Fujitsu U7411, a 1000 Mb/s sin pérdidas (D619, 2026-12-20). */
static inline bool e1000e_confirmado(uint16_t modelo) { return modelo == 0x15FB; }

/* ---------------------------------------------------------- PHY por MDIC */

/* Los registros del PHY se nombran como en la documentación de Intel:
 * página * 32 + registro. Las páginas desde la 768 están en la dirección 1 del
 * MDIO y las demás en la 2 (PHY de las PCH: 82577 y posteriores). La 82574
 * tiene un PHY sin páginas en la dirección 1. */
#define E1E_PHY_REG(pagina, reg) ((uint32_t)(pagina) << 5 | ((reg) & 0x1Fu))
#define E1E_PHY_PAGINA(r)    ((r) >> 5)
#define E1E_PHY_NUM(r)       ((r) & 0x1Fu)
#define E1E_PHY_PAGE_SELECT  0x1F

#define E1E_MII_BMCR    0
#define  E1E_BMCR_RESTART_AN 0x0200u
#define  E1E_BMCR_AUTOEN     0x1000u
#define E1E_MII_BMSR    1
#define E1E_MII_PHYID1  2
#define E1E_MII_PHYID2  3
#define E1E_MII_ANAR    4
#define E1E_MII_ANLPAR  5
#define E1E_MII_GTCR    9
#define E1E_MII_GTSR    10
#define E1E_EMI_ADDR    0x10   /* página 0: acceso a los registros EMI del PHY */
#define E1E_EMI_DATA    0x11
#define E1E_I217_RX_CONFIG 0xB20C   /* registro EMI */

#define E1E_CV_SMB_CTRL      E1E_PHY_REG(769, 23)
#define  E1E_CV_SMB_FORCE_SMBUS 0x0001u
#define E1E_BM_PORT_GEN_CFG  E1E_PHY_REG(769, 17)
#define  E1E_BM_WUC_HOST_WU_BIT 0x0010u
#define E1E_HV_PM_CTRL       E1E_PHY_REG(770, 17)
#define  E1E_HV_PM_CTRL_K1_CLK_REQ 0x0200u
#define  E1E_HV_PM_CTRL_K1_ENABLE  0x4000u
#define E1E_PLL_CLOCK_GATE   E1E_PHY_REG(772, 28)
#define  E1E_PLL_CLOCK_GATE_MASK 0x07FFu
#define E1E_PHY_REG_776_20   E1E_PHY_REG(776, 20)   /* SPT+: hueco del puntero del FIFO del PHY */
#define E1E_ULP_CONFIG1      E1E_PHY_REG(779, 16)
#define  E1E_ULP_CONFIG1_START             0x0001u
#define  E1E_ULP_CONFIG1_IND               0x0004u
#define  E1E_ULP_CONFIG1_STICKY_ULP        0x0010u
#define  E1E_ULP_CONFIG1_INBAND_EXIT       0x0020u
#define  E1E_ULP_CONFIG1_WOL_HOST          0x0040u
#define  E1E_ULP_CONFIG1_RESET_TO_SMBUS    0x0100u
#define  E1E_ULP_CONFIG1_EN_ULP_LANPHYPC   0x0400u
#define  E1E_ULP_CONFIG1_DIS_CLR_STICKY_ON_PERST 0x0800u
#define  E1E_ULP_CONFIG1_DISABLE_SMB_PERST 0x1000u

/* Dirección MDIO del registro r. */
static inline uint32_t e1000e_phy_dir(uint8_t familia, uint32_t r)
{
    if (!e1000e_es_pch(familia)) return 1;
    return E1E_PHY_PAGINA(r) >= 768 ? 1u : 2u;
}

/* ¿Hay que escribir la página antes? En las PCH, para todo registro por encima
 * del 15 (los 0-15 son los estándar del MII, iguales en todas las páginas). */
static inline bool e1000e_phy_precisa_pagina(uint8_t familia, uint32_t r)
{
    return e1000e_es_pch(familia) && E1E_PHY_NUM(r) > 15;
}

/* El valor del registro de página: la página desplazada 5 bits; la 768 (la primera de la
 * dirección 1) se escribe como 0. Las páginas 1-767 (registros de depuración) van por otro
 * camino que este driver no usa. */
static inline uint16_t e1000e_phy_valor_pagina(uint32_t r)
{
    uint32_t pagina = E1E_PHY_PAGINA(r);
    return (uint16_t)((pagina == 768 ? 0 : pagina) << 5);
}

/* Dirección MDIO del registro de página: siempre la 1 (luego el registro se lee o se
 * escribe en la suya, e1000e_phy_dir), como hace el código de Intel de em(4). */
static inline uint32_t e1000e_phy_dir_pagina(uint8_t familia) { (void)familia; return 1; }

static inline uint32_t e1000e_mdic_ler(uint32_t dir, uint32_t reg)
{
    return (reg & 0x1Fu) << 16 | (dir & 0x1Fu) << 21 | E1E_MDIC_OP_READ;
}

static inline uint32_t e1000e_mdic_escrever(uint32_t dir, uint32_t reg, uint16_t valor)
{
    return valor | (reg & 0x1Fu) << 16 | (dir & 0x1Fu) << 21 | E1E_MDIC_OP_WRITE;
}

/* El MDIC devuelve el registro que contestó en los bits 20:16. */
static inline bool e1000e_mdic_ok(uint32_t mdic, uint32_t reg)
{
    return (mdic & E1E_MDIC_READY) && !(mdic & E1E_MDIC_ERROR) && ((mdic >> 16) & 0x1Fu) == (reg & 0x1Fu);
}

/* ULP_CONFIG1 al salir del modo de ultra bajo consumo: sin ninguno de sus bits de
 * configuración; luego se escribe otra vez con START para que el PHY lo aplique. */
static inline uint16_t e1000e_ulp_config1_limpo(uint16_t v)
{
    return (uint16_t)(v & ~(E1E_ULP_CONFIG1_IND | E1E_ULP_CONFIG1_STICKY_ULP | E1E_ULP_CONFIG1_RESET_TO_SMBUS |
                            E1E_ULP_CONFIG1_WOL_HOST | E1E_ULP_CONFIG1_INBAND_EXIT | E1E_ULP_CONFIG1_EN_ULP_LANPHYPC |
                            E1E_ULP_CONFIG1_DIS_CLR_STICKY_ON_PERST | E1E_ULP_CONFIG1_DISABLE_SMB_PERST));
}

/* El identificador del PHY se da por bueno si no es todo ceros ni todo unos. */
static inline bool e1000e_phy_id_valido(uint16_t id1, uint16_t id2)
{
    return !(id1 == 0xFFFF || (id1 == 0 && id2 == 0) || id2 == 0xFFFF);
}

/* El PHY integrado de las I217/I218/I219: OUI de Intel, 0154:00Ax. */
static inline bool e1000e_phy_i219(uint16_t id1, uint16_t id2) { return id1 == 0x0154 && (id2 & 0xFFF0) == 0x00A0; }

/* Bits OEM del PHY de las PCH (página 0, registro 25): «velocidad mínima al enlazar» (LPLU) y «sin gigabit». Si la NVM
 * pide la configuración del PHY por software (FEXTNVM bit 27), el hardware no los pone para el estado D0 y se quedan los
 * de reposo (PHY_CTRL «NOND0A»): el PHY anuncia lo mínimo y enlaza a 10 Mb/s. En el U7411 (2026-12-20) enlazaba a 10 Mb/s
 * con un conmutador de 1000. Valores del código compartido de Intel de em(4) (e1000_oem_bits_config_ich8lan, D0). */
/* OJO (2026-12-20, depurador-drivers): es la página 768 (dirección 1 del MDIO, página escrita como 0), HV_OEM_BITS =
 * PHY_REG(768, 25) en em(4). Hasta ahora se usaba la página 0, que está en la dirección 2: se leía y escribía otro
 * registro (el 0144 que se veía tras enlazar no eran los bits OEM) y el PHY se quedaba con LPLU y «sin gigabit». */
#define E1E_HV_OEM_BITS          E1E_PHY_REG(768, 25)
#define E1E_HV_OEM_LPLU          0x0004u
#define E1E_HV_OEM_GBE_DIS       0x0040u
#define E1E_HV_OEM_RESTART_AN    0x0400u
#define E1E_PHY_CTRL_D0A_LPLU    0x00000002u
#define E1E_PHY_CTRL_GBE_DISABLE 0x00000040u
#define E1E_PHY_CTRL_NOND0A_LPLU 0x00000004u   /* fuera de D0a: velocidad mínima */
#define E1E_PHY_CTRL_NOND0A_GBE  0x00000008u   /* fuera de D0a: sin gigabit */

/* U7411 (2026-12-20): la UEFI deja el enlace a 1000 y, tras el reinicio del driver, sube a 10 Mb/s con el compañero
 * anunciando 100 y 1000: es lo que hace el PHY con LPLU y «sin gigabit», los bits de PHY_CTRL para fuera de D0a. ¿Se
 * reintenta sin ellos? Solo una vez, si el enlace es más lento que el de la UEFI y PHY_CTRL los lleva. */
static inline bool e1000e_reintentar_sem_nond0a(uint32_t vel, uint32_t vel_bios, uint32_t phy_ctrl)
{
    return vel && vel < 1000 && vel_bios > vel && (phy_ctrl & (E1E_PHY_CTRL_NOND0A_LPLU | E1E_PHY_CTRL_NOND0A_GBE)) != 0;
}

/* Los bits OEM para el estado D0 a partir de PHY_CTRL del MAC (solo sus bits de D0), y reiniciar la autonegociación para
 * que se apliquen si el PHY se puede reiniciar (FWSM.RSPCIPHY). */
static inline uint16_t e1000e_oem_d0(uint16_t oem, uint32_t phy_ctrl, bool reiniciar_an)
{
    oem = (uint16_t)(oem & ~(E1E_HV_OEM_GBE_DIS | E1E_HV_OEM_LPLU));
    if (phy_ctrl & E1E_PHY_CTRL_GBE_DISABLE) oem |= E1E_HV_OEM_GBE_DIS;
    if (phy_ctrl & E1E_PHY_CTRL_D0A_LPLU) oem |= E1E_HV_OEM_LPLU;
    if (reiniciar_an) oem |= E1E_HV_OEM_RESTART_AN;
    return oem;
}

/* ---------------------------------------------------------- configuración del PHY desde la NVM (LCD por software)
 *
 * Si FEXTNVM bit 27 lo pide, tras cada reinicio del PHY el driver copia al PHY la «región extendida de configuración» de la
 * NVM (e1000_sw_lcd_config_ich8lan de em(4)): EXTCNF_CTRL dice dónde empieza (en palabras dobles) y EXTCNF_SIZE cuántas
 * entradas tiene; cada entrada son dos palabras, el dato y la dirección. Una dirección 0x1F (selección de página) cambia la
 * página de las siguientes; las demás se escriben en página | (dirección & 0x1F). En las PCH posteriores a la 82577 el
 * driver pone antes la dirección SMBus del PHY (de STRAP) y la configuración de los LED (LEDCTL). */
#define E1E_HV_SMB_ADDR          E1E_PHY_REG(768, 26)
#define  E1E_HV_SMB_ADDR_MASK     0x007Fu
#define  E1E_HV_SMB_ADDR_PEC_EN   0x0200u
#define  E1E_HV_SMB_ADDR_VALID    0x0080u
#define  E1E_HV_SMB_ADDR_FREQ_MASK 0x1100u
#define E1E_HV_LED_CONFIG        E1E_PHY_REG(768, 30)
#define E1E_STRAP_SMBUS_ADDR(v)  (((v) >> 17) & 0x7Fu)
#define E1E_STRAP_SMT_FREQ(v)    (((v) >> 12) & 0x3u)

/* Tamaño de un banco de la NVM en palabras: STRAP bits 5:1 dan el tamaño de la región en trozos de 4 KB y hay dos bancos. */
static inline uint32_t e1000e_nvm_banco_palavras(uint32_t strap)
{
    return ((((strap >> 1) & 0x1Fu) + 1u) * 4096u) / 2u / 2u;
}

/* ¿La palabra 0x13 de un banco lleva la firma de banco válido (bits 15:14 = 10b)? */
static inline bool e1000e_nvm_assinatura_ok(uint16_t palavra13) { return ((palavra13 >> 8) & 0xC0u) == 0x80u; }

/* Palabra de la región extendida: EXTCNF_CTRL da el puntero en palabras dobles. */
static inline uint32_t e1000e_lcd_palavra_inicial(uint32_t extcnf_ctrl) { return E1E_EXTCNF_CTRL_PONTEIRO(extcnf_ctrl) << 1; }

/* Una entrada (dato, dirección) de la región: si es la selección de página, guarda la página (valor ya desplazado, página * 32)
 * y devuelve false; si no, devuelve true con el registro a escribir (E1E_PHY_REG: página * 32 + registro). */
static inline bool e1000e_lcd_entrada(uint16_t dado, uint16_t endereco, uint32_t *pagina, uint32_t *reg)
{
    if (endereco == 0x1Fu) { *pagina = dado; return false; }
    *reg = (uint32_t)(endereco & 0x1Fu) | (*pagina & ~0x1Fu);
    return true;
}

/* El registro de la dirección SMBus del PHY a partir de STRAP (e1000_write_smbus_addr de em(4), PHY de las I217 y
 * posteriores): dirección, PEC, válida y la frecuencia del SMBus si STRAP la da (0 = no soportada: se deja). */
static inline uint16_t e1000e_smb_addr(uint16_t antes, uint32_t strap)
{
    uint16_t v = (uint16_t)((antes & ~E1E_HV_SMB_ADDR_MASK) | E1E_STRAP_SMBUS_ADDR(strap) | E1E_HV_SMB_ADDR_PEC_EN | E1E_HV_SMB_ADDR_VALID);
    uint32_t f = E1E_STRAP_SMT_FREQ(strap);
    if (f--) {
        v = (uint16_t)(v & ~E1E_HV_SMB_ADDR_FREQ_MASK);
        v = (uint16_t)(v | (f & 1u) << 8 | (f & 2u) << 11);
    }
    return v;
}

/* Las páginas que este driver sabe escribir: la 0 y de la 768 en adelante salvo la 800 (registros de despertar, con su
 * propio camino). Las 1-767 (depuración) van por los registros 16/17 de la dirección 2. */
static inline bool e1000e_phy_pagina_depuracao(uint32_t r) { uint32_t p = E1E_PHY_PAGINA(r); return p >= 1 && p < 768; }
static inline bool e1000e_phy_pagina_despertar(uint32_t r) { return E1E_PHY_PAGINA(r) == 800; }

/* Lo que se anuncia: 10/100 en los dos dúplex, sin pausa (sin control de flujo). */
static inline uint16_t e1000e_anar(void) { return 0x01E1; }
/* 1000BASE-T full y half (el resto de bits del registro se conserva). */
static inline uint16_t e1000e_gtcr(uint16_t antes) { return (uint16_t)((antes & ~0x0300u) | 0x0300u); }

/* ---------------------------------------------------------- enlace */

typedef struct {
    bool     enlace;
    bool     completo;
    uint16_t velocidade;   /* 10, 100, 1000; 0 = sin enlace */
} e1000e_enlace_t;

static inline e1000e_enlace_t e1000e_enlace_de_status(uint32_t status)
{
    e1000e_enlace_t e = { false, false, 0 };
    if (!(status & E1E_STATUS_LU)) return e;
    e.enlace = true;
    e.completo = (status & E1E_STATUS_FD) != 0;
    uint32_t s = (status & E1E_STATUS_SPEED_MASK) >> 6;
    e.velocidade = s == 0 ? 10 : s == 1 ? 100 : 1000;
    return e;
}

/* TIPG: el intervalo entre tramas recomendado para cobre (IPGT 8, IPGR1 8, IPGR2 6). */
static inline uint32_t e1000e_tipg_base(void) { return 8u | 8u << 10 | 6u << 20; }

/* Errata de las PCH (82579 y posteriores) con el enlace subido: el IPGT según la
 * velocidad (10 half: 0xFF; SPT+ a 10/100 full: 0xC; si no: 8) y si el registro EMI
 * RX_CONFIG va a 1 (todo salvo 10 half). */
static inline uint32_t e1000e_tipg_enlace(uint32_t tipg, e1000e_enlace_t e, bool *emi_rx_config)
{
    tipg &= ~E1E_TIPG_IPGT_MASK;
    if (e.velocidade == 10 && !e.completo) { *emi_rx_config = false; return tipg | 0xFF; }
    *emi_rx_config = true;
    if (e.completo && e.velocidade != 1000) return tipg | 0x0C;
    return tipg | 0x08;
}

/* Errata de las LPT+: la puerta del reloj del PLL del PHY según la velocidad. */
static inline uint16_t e1000e_pll_clock_gate(uint16_t antes, uint16_t velocidade)
{
    antes &= (uint16_t)~E1E_PLL_CLOCK_GATE_MASK;
    return (uint16_t)(antes | (velocidade == 1000 ? 0xFA : 0x3E8));
}

/* Errata de las SPT+: PHY_REG(776,20). A 1000, el hueco del puntero (bits 11:2) al
 * menos 0x18; a 10/100 el registro entero a 0xC023. Devuelve si hay que escribir. */
static inline bool e1000e_reg776_20(uint16_t antes, uint16_t velocidade, uint16_t *novo)
{
    if (velocidade != 1000) { *novo = 0xC023; return true; }
    uint16_t hueco = (uint16_t)((antes & (0x3FFu << 2)) >> 2);
    if (hueco >= 0x18) { *novo = antes; return false; }
    *novo = (uint16_t)((antes & ~(0x3FFu << 2)) | (0x18u << 2));
    return true;
}

static inline uint32_t e1000e_fextnvm4_beacon(uint32_t v)
{
    return (v & ~E1E_FEXTNVM4_BEACON_MASK) | E1E_FEXTNVM4_BEACON_8USEC;
}

/* ---------------------------------------------------------- valores de los registros */

/* RCTL: recibir, difusión, quitar el CRC; búferes de 2048 bytes (BSIZE 0). */
static inline uint32_t e1000e_rctl(void) { return E1E_RCTL_EN | E1E_RCTL_BAM | E1E_RCTL_SECRC; }

/* TCTL: enviar, rellenar las cortas, reintento tras colisión tardía, umbral de
 * colisiones 15 y distancia 63 (full-duplex). */
static inline uint32_t e1000e_tctl(void)
{
    return E1E_TCTL_EN | E1E_TCTL_PSP | E1E_TCTL_RTLC | 0x0Fu << 4 | 0x3Fu << 12;
}

/* TXDCTL: escritura de vuelta de descriptores completa y prebúsqueda máxima, más el bit 22. */
static inline uint32_t e1000e_txdctl(uint32_t antes)
{
    uint32_t v = (antes & ~E1E_TXDCTL_WTHRESH_MASK) | E1E_TXDCTL_FULL_TX_DESC_WB;
    v = (v & ~E1E_TXDCTL_PTHRESH_MASK) | E1E_TXDCTL_MAX_TX_DESC_PREFETCH;
    return v | E1E_TXDCTL_BIT22;
}

/* TARC0/TARC1 de las PCH (bits que pide la documentación). */
static inline uint32_t e1000e_tarc0_pch(uint32_t antes) { return antes | 1u << 23 | 1u << 24 | 1u << 26 | 1u << 27; }
static inline uint32_t e1000e_tarc1_pch(uint32_t antes, uint32_t tctl)
{
    uint32_t v = antes | 1u << 24 | 1u << 26 | 1u << 30;
    return (tctl & E1E_TCTL_MULR) ? v & ~(1u << 28) : v | 1u << 28;
}
/* 82574: la errata del bit 26 en TARC0. */
static inline uint32_t e1000e_tarc0_82574(uint32_t antes) { return antes | 1u << 26; }

/* ¿Hay que vaciar los anillos antes del reinicio? (SPT y posteriores) */
static inline bool e1000e_precisa_vaciar(uint32_t estado_anel, uint32_t tdlen)
{
    return (estado_anel & E1E_FLUSH_DESC_REQUIRED) && tdlen != 0;
}

/* ---------------------------------------------------------- descriptores (formato clásico, 16 bytes) */

#define E1E_TXD_CMD_EOP  0x01
#define E1E_TXD_CMD_IFCS 0x02
#define E1E_TXD_CMD_RS   0x08
#define E1E_TXD_STA_DD   0x01
#define E1E_RXD_STA_DD   0x01
#define E1E_RXD_STA_EOP  0x02

/* Descriptor de envío: dirección, longitud, órdenes; el estado a 0 (la tarjeta pone DD). */
static inline void e1000e_txd(uint8_t *d, uint32_t fisico, uint16_t n, uint8_t cmd)
{
    for (int i = 0; i < 16; i++) d[i] = 0;
    d[0] = (uint8_t)fisico; d[1] = (uint8_t)(fisico >> 8); d[2] = (uint8_t)(fisico >> 16); d[3] = (uint8_t)(fisico >> 24);
    d[8] = (uint8_t)n; d[9] = (uint8_t)(n >> 8);
    d[11] = cmd;
}

/* Descriptor de recepción ya escrito por la tarjeta: bytes de la trama, o -1 si
 * viene con error, partida o fuera de tamaño; 0 si aún no está. */
static inline int e1000e_rxd(const uint8_t *d, uint32_t max)
{
    uint8_t st = d[12];
    if (!(st & E1E_RXD_STA_DD)) return 0;
    uint32_t n = (uint32_t)d[8] | (uint32_t)d[9] << 8;
    if (d[13] || !(st & E1E_RXD_STA_EOP) || n > max || n < 14) return -1;
    return (int)n;
}

/* ---------------------------------------------------------- MAC */

static inline void e1000e_mac_de_regs(uint32_t ral, uint32_t rah, uint8_t m[6])
{
    m[0] = (uint8_t)ral; m[1] = (uint8_t)(ral >> 8); m[2] = (uint8_t)(ral >> 16); m[3] = (uint8_t)(ral >> 24);
    m[4] = (uint8_t)rah; m[5] = (uint8_t)(rah >> 8);
}

static inline void e1000e_mac_para_regs(const uint8_t m[6], uint32_t *ral, uint32_t *rah)
{
    *ral = (uint32_t)m[0] | (uint32_t)m[1] << 8 | (uint32_t)m[2] << 16 | (uint32_t)m[3] << 24;
    *rah = (uint32_t)m[4] | (uint32_t)m[5] << 8 | E1E_RAH_AV;
}

/* Unicast, ni ceros ni unos. */
static inline bool e1000e_mac_valida(const uint8_t m[6])
{
    bool zero = true, um = true;
    for (int i = 0; i < 6; i++) { if (m[i]) zero = false; if (m[i] != 0xFF) um = false; }
    return !zero && !um && !(m[0] & 1);
}

#endif
