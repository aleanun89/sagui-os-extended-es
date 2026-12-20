// SPDX-License-Identifier: GPL-2.0-or-later
/* wifi_iwlwifi_logica.h - la parte pura del driver de las Intel iwlwifi (D516): registros CSR y PRPH,
 * decodificacion de CSR_HW_REV y CSR_HW_RF_ID, eleccion de la variante y su firmware, lectura del
 * firmware TLV de Intel, montaje de los «context info» (22000 y AX210), cabeceras de comandos y TFD,
 * lectura de los paquetes de la cola RX (ALIVE, respuestas, NVM_GET_INFO) y la MAC de los CSR.
 * Sin acceso al hardware: la prueba de unidad del anfitrion (tests/recursos/wifi_iwlwifi_anfitriao.c,
 * tests/h516_wifi_iwlwifi.py) compila este archivo tal cual.
 *
 * Valores y secuencias de iwx(4) de OpenBSD (if_iwx.c, if_iwxreg.h; ISC) contrastados con iwl-csr.h,
 * iwl-prph.h e iwl-context-info*.h de Linux (GPL-2.0 OR BSD-3-Clause). Codigo propio: no se copia nada.
 * Los desplazamientos de las estructuras se comprobaron compilando las de iwx (sizeof/offsetof).
 * EXPERIMENTAL: nada de esto se ha probado en hardware (ver docs/wifi-pcie.md). */
#ifndef SAGUI_WIFI_IWLWIFI_LOGICA_H
#define SAGUI_WIFI_IWLWIFI_LOGICA_H
#ifdef SAGUI_KERNEL
#include "tipos.h"
#include "texto.h"
#else
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#endif

/* ---------------------------------------------------------- registros CSR (desde la BAR0) */

#define IWL_CSR_HW_IF_CONFIG   0x000   /* CSR_HW_IF_CONFIG_REG (y CTXT_INFO_BOOT_CTRL en la AX210) */
#define IWL_CSR_INT_COALESCING 0x004
#define IWL_CSR_INT            0x008   /* causas de interrupcion (se leen y se confirman escribiendolas) */
#define IWL_CSR_INT_MASK       0x00c   /* 0 salvo con MSI (2026-12-04): entonces IWL_INT_USO entre interrupción y atención */
#define IWL_CSR_FH_INT_STATUS  0x010
#define IWL_CSR_RESET          0x020
#define IWL_CSR_GP_CNTRL       0x024
#define IWL_CSR_HW_REV         0x028   /* tipo (bits 15-4), paso (3-2), guion (1-0) */
#define IWL_CSR_GIO            0x03c
#define IWL_CSR_CTXT_INFO_BA   0x040   /* 22000: direccion del context info (dos escrituras de 32 bits) */
#define IWL_CSR_UCODE_GP1_CLR  0x05c
#define IWL_CSR_MBOX_SET       0x088
#define IWL_CSR_HW_RF_ID       0x09c   /* tipo (23-12), paso (11-8), guion (7-4), variante (3-0) */
#define IWL_CSR_DRAM_INT_TBL   0x0a0   /* ICT: no se usa (se deja a 0) */
#define IWL_CSR_SHADOW_CTRL    0x0a8
#define IWL_CSR_LTR_LONG_VAL   0x0d4
#define IWL_CSR_GIO_CHICKEN    0x100
#define IWL_CSR_CTXT_INFO_ADDR 0x118   /* AX210 */
#define IWL_CSR_IML_DATA_ADDR  0x120
#define IWL_CSR_IML_SIZE_ADDR  0x128
#define IWL_CSR_HPET_MEM       0x240
#define IWL_CSR_LINK_PWR_MGMT  0x250

#define IWL_HBUS_TARG_MEM_RADDR  0x40c
#define IWL_HBUS_TARG_MEM_RDAT   0x41c
#define IWL_HBUS_TARG_PRPH_WADDR 0x444
#define IWL_HBUS_TARG_PRPH_RADDR 0x448
#define IWL_HBUS_TARG_PRPH_WDAT  0x44c
#define IWL_HBUS_TARG_PRPH_RDAT  0x450
#define IWL_HBUS_TARG_WRPTR      0x460   /* cola de comandos: (qid << 16) | indice */
#define IWL_RFH_Q0_FRBDCB_WIDX   0x1c80  /* RX: indice de escritura de los buferes libres */

/* CSR_HW_IF_CONFIG */
#define IWL_HW_IF_PCI_OWN_SET  0x00400000u   /* = NIC_READY: el PCI pide la tarjeta y la tarjeta lo confirma */
#define IWL_HW_IF_NIC_READY    0x00400000u
#define IWL_HW_IF_HAP_WAKE_L1A 0x00080000u
#define IWL_HW_IF_PREPARE      0x08000000u
#define IWL_HW_IF_ENABLE_PME   0x10000000u
/* CSR_GP_CNTRL */
#define IWL_GP_MAC_CLOCK_READY 0x00000001u   /* el reloj de la MAC esta listo */
#define IWL_GP_INIT_DONE       0x00000004u
#define IWL_GP_MAC_ACCESS_REQ  0x00000008u   /* «despierta» la MAC: el acceso a los registros de la MAC */
#define IWL_GP_GOING_TO_SLEEP  0x00000010u
#define IWL_GP_RFKILL_WAKE_L1A 0x04000000u
#define IWL_GP_HW_RF_KILL_SW   0x08000000u   /* 0 = el interruptor de la radio esta en «apagado» */
/* CSR_RESET y CSR_LINK_PWR_MGMT */
#define IWL_RESET_SW_RESET     0x00000080u
#define IWL_RESET_MASTER_OFF   0x00000100u
#define IWL_RESET_STOP_MASTER  0x00000200u
#define IWL_LINK_PWR_OFF       0x80000000u
/* CSR_INT */
#define IWL_INT_ALIVE        0x00000001u
#define IWL_INT_SW_RX        0x00000008u
#define IWL_INT_RF_KILL      0x00000080u
#define IWL_INT_SW_ERR       0x02000000u
#define IWL_INT_FH_TX        0x08000000u
#define IWL_INT_RX_PERIODIC  0x10000000u
#define IWL_INT_HW_ERR       0x20000000u
#define IWL_INT_FH_RX        0x80000000u
/* Las que despiertan a la tarea con MSI: tramas, respuestas, ALIVE y errores (como CSR_INI_SET_MASK de Linux, sin las de TX). */
#define IWL_INT_USO (IWL_INT_FH_RX | IWL_INT_SW_RX | IWL_INT_ALIVE | IWL_INT_SW_ERR | IWL_INT_HW_ERR | IWL_INT_RF_KILL)
#define IWL_FH_INT_RX_MASK   0x40030000u
/* otros bits sueltos */
#define IWL_GIO_L0S_DISABLED       0x00000002u
#define IWL_GIO_CHICKEN_L1A_NO_L0S 0x00800000u
#define IWL_HPET_MEM_VAL           0xffff0000u
#define IWL_MBOX_OS_ALIVE          0x20u
#define IWL_GP1_SW_BIT_RFKILL      0x00000002u
#define IWL_GP1_CMD_BLOCKED        0x00000004u
#define IWL_HOST_INT_TIMEOUT_DEF   0x40u
#define IWL_AUTO_FUNC_BOOT_ENA     0x00000002u   /* en CSR_CTXT_INFO_BOOT_CTRL (offset 0) */

/* ---------------------------------------------------------- registros PRPH (por HBUS_TARG_PRPH_*) */

#define IWL_PRPH_HPM_DEBUG        0xa03440u
#define IWL_PRPH_PERSISTENCE_BIT  (1u << 12)
#define IWL_PRPH_WPROT_22000      0xa04d00u
#define IWL_PRPH_WFPM_ACCESS      (1u << 12)
#define IWL_PRPH_HIPM_GEN_CFG     0xa03458u
#define IWL_HIPM_PG_EN            (1u << 0)
#define IWL_HIPM_SLP_EN           (1u << 1)
#define IWL_HIPM_FORCE_ACTIVE     (1u << 10)
#define IWL_PRPH_UREG_CHICK       0xa05c00u
#define IWL_UREG_CHICK_MSI_ENABLE (1u << 24)
#define IWL_PRPH_CPU_INIT_RUN     0xa05c44u
#define IWL_PRPH_DOORBELL_ISR6    0xa05c04u
#define IWL_DOORBELL_ISR6_PNVM    (1u << 20)
#define IWL_PRPH_HPM_MAC_LTR      0xa0348cu
#define IWL_HPM_MAC_LTR_TODO      0xfu
#define IWL_PRPH_HPM_UMAC_LTR     0xa03480u
#define IWL_PRPH_RFH_DMA_CFG      0xa09820u   /* 22000 */
#define IWL_PRPH_RFH_STATUS       0xa09808u
#define IWL_PRPH_RFH_DMA_CFG_G3   0xa07880u   /* AX210 (con el desplazamiento de la UMAC) */
#define IWL_PRPH_RFH_STATUS_G3    0xa07824u
#define IWL_RXF_DMA_IDLE          (1u << 31)

/* LTR de unos 250 us al arrancar (iwx_set_ltr): «no snoop» y «snoop» en escala de us. */
#define IWL_LTR_ARRANQUE 0x82fa82fau

/* Direccion PRPH tal como se escribe en HBUS_TARG_PRPH_*ADDR: mascara de la familia y los bits 24-25. */
static inline uint32_t iwl_prph_endereco(uint32_t addr, bool ax210)
{
    return (addr & (ax210 ? 0x00ffffffu : 0x000fffffu)) | (3u << 24);
}

/* ---------------------------------------------------------- identificacion */

/* Tipos de CSR_HW_REV (bits 15-4, como IWL_CFG_MAC_TYPE_* de Linux). Corregido en la fase A: antes estaban
 * desplazados un digito (0x351...) y una tarjeta real no habria coincidido con ninguno. */
#define IWL_TIPO_QU   0x033   /* AX201 en Ice Lake/Comet Lake (paso B o C) */
#define IWL_TIPO_QUZ  0x035   /* AX201 en Tiger Lake (y Jasper Lake) */
#define IWL_TIPO_QNJ  0x036
#define IWL_TIPO_SO   0x037   /* familia So (Alder Lake) */
#define IWL_TIPO_TY   0x042   /* AX210 */
#define IWL_TIPO_SOF  0x043
#define IWL_TIPO_MA   0x044
#define IWL_TIPO_BZ   0x046

#define IWL_RF_JF2  0x105
#define IWL_RF_JF1  0x108
#define IWL_RF_HR2  0x10a
#define IWL_RF_HR1  0x10c
#define IWL_RF_GF   0x10d

typedef struct {
    uint16_t tipo;    /* 12 bits */
    uint8_t  paso;    /* bits 3-2 */
    uint8_t  guion;   /* bits 1-0: en la familia 22000 y siguientes, el paso de verdad (A=0, B=1, C=2) */
} iwl_rev_t;

static inline iwl_rev_t iwl_decodificar_rev(uint32_t r)
{
    iwl_rev_t o;
    o.tipo = (uint16_t)((r & 0x000fff0u) >> 4);
    o.paso = (uint8_t)((r >> 2) & 0x3);
    o.guion = (uint8_t)(r & 0x3);
    return o;
}

typedef struct {
    uint16_t tipo;      /* 12 bits (23-12) */
    uint8_t  paso;      /* 11-8 */
    uint8_t  guion;     /* 7-4 */
    uint8_t  variante;  /* 3-0 */
} iwl_rf_t;

static inline iwl_rf_t iwl_decodificar_rf(uint32_t r)
{
    iwl_rf_t o;
    o.tipo = (uint16_t)((r >> 12) & 0xfffu);
    o.paso = (uint8_t)((r >> 8) & 0xfu);
    o.guion = (uint8_t)((r >> 4) & 0xfu);
    o.variante = (uint8_t)(r & 0xfu);
    return o;
}

static inline const char *iwl_nome_mac(uint16_t tipo)
{
    switch (tipo) {
    case IWL_TIPO_QU: case IWL_TIPO_QUZ: return "Qu (AX201, familia 22000)";
    case IWL_TIPO_QNJ: return "QNJ";
    case IWL_TIPO_SO: case IWL_TIPO_SOF: return "So (Alder Lake)";
    case IWL_TIPO_TY: return "Ty (AX210)";
    case IWL_TIPO_MA: return "Ma";
    case IWL_TIPO_BZ: return "Bz";
    default: return "desconocida";
    }
}

static inline const char *iwl_nome_rf(uint16_t tipo)
{
    switch (tipo) {
    case IWL_RF_JF2: return "JF";
    case IWL_RF_JF1: return "JF1";
    case IWL_RF_HR2: return "HR";
    case IWL_RF_HR1: return "HR1";
    case 0x109: return "HRCDB";
    case IWL_RF_GF: return "GF";
    case 0x10e: return "GF4";
    case 0x112: return "FM";
    case 0x113: return "WP";
    case 0x114: return "PE";
    default: return "desconocida";
    }
}

/* ---------------------------------------------------------- variantes (una por familia de tarjeta) */

#define IWL_FAM_22000 1   /* AX201 (CNVi): context info de 1.a generacion */
#define IWL_FAM_AX210 2   /* AX210 (PCIe): context info gen3, IML y PNVM */
#define IWL_FAM_7000  3   /* 7265/7265D (PCIe, D612): transporte «gen1» (FH, SCD, anillos clásicos), imagen INIT aparte */

typedef struct {
    const char *nome;        /* para el registro */
    const char *fw;          /* fichero en /lib/firmware/iwlwifi/ */
    const char *pnvm;        /* AX210: «platform NVM» (puede faltar: el firmware sigue sin el) */
    uint8_t  familia;        /* IWL_FAM_* */
    bool     integrada;      /* CNVi: la MAC en el chipset (secuencia de arranque distinta) */
    uint32_t mac_csr;        /* desplazamiento de las MAC en los CSR (strap +8/+c, OTP +0/+4) */
    uint32_t umac_prph;      /* desplazamiento de los PRPH de la UMAC */
    uint32_t max_tfd;        /* el indice que ve el hardware en la cola de comandos da la vuelta aqui */
} iwl_variante_t;

#define IWL_FW_QUZ_HR  "iwlwifi-QuZ-a0-hr-b0-77.ucode"
#define IWL_FW_QUC_HR  "iwlwifi-Qu-c0-hr-b0-77.ucode"
#define IWL_FW_QUB_HR  "iwlwifi-Qu-b0-hr-b0-77.ucode"
#define IWL_FW_TY_GF   "iwlwifi-ty-a0-gf-a0-77.ucode"
#define IWL_PNVM_TY_GF "iwlwifi-ty-a0-gf-a0.pnvm"
#define IWL_FW_7265D   "iwlwifi-7265D-29.ucode"   /* D612: 7265 «D» (CSR_HW_REV tipo 0x021), como Linux y FreeBSD */
#define IWL_FW_7265    "iwlwifi-7265-17.ucode"    /* D612: 7265 sin «D» (el que usa iwm de OpenBSD para todas) */
#define IWL_TIPO_7265D 0x021

/* IDs PCI de la Dual Band Wireless-AC 7265 (iwm_devices de OpenBSD, pcie/drv.c de Linux). D612. */
static inline bool iwl_pid_7265(uint16_t pid) { return pid == 0x095a || pid == 0x095b; }

/* IDs PCI de las AX201 (CNVi, familia 22000) que lleva iwx. */
static inline bool iwl_pid_ax201(uint16_t pid)
{
    switch (pid) {
    case 0x02f0: case 0x06f0: case 0x34f0: case 0x3df0: case 0x43f0: case 0x4df0: case 0xa0f0: return true;
    default: return false;
    }
}

/* Elige la variante como iwx_attach: primero por el ID PCI, despues por CSR_HW_REV y CSR_HW_RF_ID.
 * 0 = soportada; -1 = no (y *motivo dice por que: la tarjeta no se toca). */
static inline int iwl_escolher_variante(uint16_t pid, uint32_t hw_rev, uint32_t rf_id, iwl_variante_t *v, const char **motivo)
{
    iwl_rev_t r = iwl_decodificar_rev(hw_rev);
    iwl_rf_t f = iwl_decodificar_rf(rf_id);
    memset(v, 0, sizeof *v);
    if (hw_rev == 0xffffffffu || hw_rev == 0) { *motivo = "CSR_HW_REV no responde (la tarjeta esta apagada o la BAR no es suya)"; return -1; }
    if (iwl_pid_ax201(pid)) {
        v->familia = IWL_FAM_22000;
        v->integrada = true;
        v->mac_csr = 0x380;
        v->max_tfd = 256;
        if (f.tipo == IWL_RF_JF1 || f.tipo == IWL_RF_JF2) { *motivo = "radio JF (9560): su firmware no va en esta version"; return -1; }
        if (r.tipo == IWL_TIPO_QUZ) { v->nome = "Intel Wi-Fi 6 AX201 (QuZ, CNVi)"; v->fw = IWL_FW_QUZ_HR; }
        else if (r.tipo == IWL_TIPO_QU && r.guion == 2) { v->nome = "Intel Wi-Fi 6 AX201 (Qu C0, CNVi)"; v->fw = IWL_FW_QUC_HR; }
        else if (r.tipo == IWL_TIPO_QU) { v->nome = "Intel Wi-Fi 6 AX201 (Qu B0, CNVi)"; v->fw = IWL_FW_QUB_HR; }
        else { *motivo = "CSR_HW_REV no es de la familia Qu (no es una AX201 conocida)"; return -1; }
        return 0;
    }
    if (pid == 0x2725) {
        if (r.tipo != IWL_TIPO_TY) { *motivo = "8086:2725 con una MAC que no es Ty (So/Ma): todavia no"; return -1; }
        if (f.tipo != IWL_RF_GF) { *motivo = "AX210 con una radio que no es GF: todavia no"; return -1; }
        v->nome = "Intel Wi-Fi 6E AX210 (Ty, PCIe)";
        v->fw = IWL_FW_TY_GF;
        v->pnvm = IWL_PNVM_TY_GF;
        v->familia = IWL_FAM_AX210;
        v->mac_csr = 0x380;
        v->umac_prph = 0x300000;
        v->max_tfd = 65536;
        return 0;
    }
    if (iwl_pid_7265(pid)) {   /* D612: familia 7000, transporte gen1; la radio va en el mismo chip (sin CSR_HW_RF_ID) */
        v->familia = IWL_FAM_7000;
        v->max_tfd = 256;
        if (r.tipo == IWL_TIPO_7265D) { v->nome = "Intel Dual Band Wireless-AC 7265 (7265D, PCIe)"; v->fw = IWL_FW_7265D; }
        else { v->nome = "Intel Dual Band Wireless-AC 7265 (PCIe)"; v->fw = IWL_FW_7265; }
        return 0;
    }
    if (pid == 0x2723) { *motivo = "AX200 (firmware cc-a0): todavia no"; return -1; }
    *motivo = "esta Intel no es AX201, AX210 ni 7265: todavia no";
    return -1;
}

/* iwx_nic_config (solo 22000): paso de la MAC y tipo/paso/guion de la radio (del PHY_SKU del firmware)
 * en CSR_HW_IF_CONFIG. Devuelve el valor nuevo a partir del viejo. */
static inline uint32_t iwl_nic_config(uint32_t antigo, uint32_t hw_rev, uint32_t phy_sku)
{
    uint32_t mascara = 0x3u | 0xcu | 0xc000u | 0x3000u | 0xc00u | 0x200u | 0x100u;
    uint32_t v = (hw_rev & 0x3u) << 2;                 /* el paso (bits 1-0 en esta familia) en MAC_STEP */
    v |= (phy_sku & 0x3u) << 10;                       /* tipo de radio */
    v |= ((phy_sku >> 2) & 0x3u) << 14;                /* paso */
    v |= ((phy_sku >> 4) & 0x3u) << 12;                /* guion */
    return (antigo & ~mascara) | v;
}

/* ---------------------------------------------------------- firmware TLV */

#define IWL_TLV_MAGIC          0x0a4c5749u
#define IWL_TLV_CAB            88u        /* zero, magic, texto[64], ver, build, 8 bytes ignorados */
#define IWL_TLV_FLAGS          18   /* familia 7000 (D612): banderas viejas (DW_BC_TABLE...) */
#define IWL_TLV_SEC_RT         19
#define IWL_TLV_SEC_INIT       20   /* familia 7000: la imagen INIT (calibración y NVM) */
#define IWL_TLV_DEF_CALIB      22   /* familia 7000: disparadores de calibración por imagen */
#define IWL_TLV_N_SCAN_CANAIS  31   /* familia 7000: tamaño de la lista de canales de la búsqueda LMAC */
#define IWL_TLV_PHY_SKU        23
#define IWL_TLV_NUM_OF_CPU     27
#define IWL_TLV_API_CHANGES    29
#define IWL_TLV_CAPAS          30
#define IWL_TLV_FW_VERSION     36
#define IWL_TLV_CMD_VERSIONS   48
#define IWL_TLV_IML            52
#define IWL_TLV_UMAC_DEBUG     54
#define IWL_TLV_LMAC_DEBUG     55
#define IWL_TLV_PNVM_DATA      74
#define IWL_SEP_CPU1_CPU2      0xffffccccu
#define IWL_SEP_PAGING         0xaaaabbbbu
#define IWL_MAX_SECOES         96
#define IWL_MAX_DRAM           64         /* entradas de cada lista del context info */
#define IWL_API_NVM_INFO_V4    48         /* bit de la API: NVM_GET_INFO responde con la version 4 */
#define IWL_CAPA_LAR           1

typedef struct { uint32_t devoff, ini, tam; } iwl_secao_t;   /* ini: desplazamiento de los datos en el fichero */

/* Una entrada del TLV CMD_VERSIONS (iwl_fw_cmd_version de Linux): orden, grupo, versión de la orden y de su
 * notificación. 99 = «desconocida» (el firmware no la dice). El firmware 77 de la AX201 trae unas 200. */
#define IWL_MAX_CMDVER        320
#define IWL_VER_DESCONHECIDA  99u
typedef struct { uint8_t cmd, grp, ver, notif; } iwl_cmdver_t;

typedef struct {
    char     texto[65];          /* «release/core74::...» */
    uint32_t versao[3];          /* FW_VERSION: mayor, menor, API (0 si no vino) */
    iwl_secao_t sec[IWL_MAX_SECOES];   /* las de SEC_RT, en orden */
    uint32_t nsec, n_lmac, n_umac, n_paging;
    uint32_t iml_ini, iml_tam;
    uint32_t pnvm_ini, pnvm_tam;
    uint32_t phy_sku;
    uint8_t  alive_ver;          /* version de la notificacion ALIVE (CMD_VERSIONS, grupo 0 orden 1); 0 = no dice */
    uint8_t  nvm_info_ver;       /* version de la notificacion de NVM_GET_INFO (grupo 0xc orden 2) */
    uint8_t  mcc_cmd_ver, mcc_notif_ver;   /* MCC_UPDATE (0xc8): versiones de la orden y de su respuesta */
    uint8_t  rlc_ver, phy_ver;   /* fase C: RLC_CONFIG (grupo 5) y PHY_CONTEXT */
    uint8_t  scdq_ver;           /* fase C: SCD_QUEUE_CONFIG (grupo 5, 0x17); 3+ = la orden nueva de colas (sin ella, SCD_QUEUE_CFG) */
    bool     api_nvm_v4, capa_lar;
    uint32_t api[4], capa[4];    /* fase B: los bits de API_CHANGES_SET y ENABLED_CAPABILITIES (128 de cada) */
    uint32_t umac_err, lmac_err; /* tablas de error en la SRAM (para el diagnostico) */
    uint32_t n_tlv, n_ignorados;
    iwl_cmdver_t cmdv[IWL_MAX_CMDVER];   /* la tabla CMD_VERSIONS entera, en el orden del fichero */
    uint32_t n_cmdv, n_cmdv_perdidas;    /* entradas guardadas y las que no cupieron */
    /* familia 7000 (D612): solo se rellenan con iwl_fw_analisar_fam(..., true) */
    bool     gen1;
    iwl_secao_t sec_init[IWL_MAX_SECOES];   /* las de SEC_INIT, en orden (hasta el separador) */
    uint32_t nsec_init, n_init;          /* entradas y secciones que se cargan (antes del separador) */
    uint32_t calib_flow[4], calib_evento[4];   /* DEF_CALIB: 0 = normal, 1 = INIT */
    uint32_t n_canais_busca;             /* N_SCAN_CHANNELS (40 en la 7265D) */
    uint32_t tlv_flags;                  /* TLV FLAGS: bit 4 = DW_BC_TABLE (tabla de bytes en palabras de 4) */
} iwl_fw_t;

static inline uint32_t iwl_le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline uint16_t iwl_le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static inline void iwl_p16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void iwl_p32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static inline void iwl_p64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }

/* Versión de una orden según CMD_VERSIONS, como iwl_fw_lookup_cmd_ver de Linux: el grupo 0 (las órdenes
 * antiguas) se busca como el grupo LONGO (1), que es como las anuncia el firmware; vale la primera entrada; si
 * no está o dice 99, «def». */
static inline uint8_t iwl_fw_cmd_ver(const iwl_fw_t *f, uint8_t grp, uint8_t cmd, uint8_t def)
{
    if (grp == 0) grp = 1;
    for (uint32_t i = 0; i < f->n_cmdv; i++)
        if (f->cmdv[i].grp == grp && f->cmdv[i].cmd == cmd) return f->cmdv[i].ver == IWL_VER_DESCONHECIDA ? def : f->cmdv[i].ver;
    return def;
}

/* Versión de una notificación (iwl_fw_lookup_notif_ver): el grupo tal cual. */
static inline uint8_t iwl_fw_notif_ver(const iwl_fw_t *f, uint8_t grp, uint8_t cmd, uint8_t def)
{
    for (uint32_t i = 0; i < f->n_cmdv; i++)
        if (f->cmdv[i].grp == grp && f->cmdv[i].cmd == cmd) return f->cmdv[i].notif == IWL_VER_DESCONHECIDA ? def : f->cmdv[i].notif;
    return def;
}

/* ¿Sale la orden en la tabla? (para el registro: «no anunciada» no es lo mismo que «versión 99»). */
static inline bool iwl_fw_cmd_anunciada(const iwl_fw_t *f, uint8_t grp, uint8_t cmd)
{
    if (grp == 0) grp = 1;
    for (uint32_t i = 0; i < f->n_cmdv; i++) if (f->cmdv[i].grp == grp && f->cmdv[i].cmd == cmd) return true;
    return false;
}

/* Cuenta secciones desde «ini» hasta un separador o el final (iwx_get_num_sections). */
static inline uint32_t iwl_contar_secoes(const iwl_fw_t *f, uint32_t ini)
{
    uint32_t n = 0;
    while (ini < f->nsec && f->sec[ini].devoff != IWL_SEP_CPU1_CPU2 && f->sec[ini].devoff != IWL_SEP_PAGING) { ini++; n++; }
    return n;
}

/* Lee el fichero .ucode. 0 = bien; -1 = mal (y *erro dice que). Los TLV desconocidos se saltan (como Linux):
 * solo se usan las secciones de tiempo de ejecucion (SEC_RT), el IML y las versiones de los comandos. */
static inline int iwl_fw_analisar_fam(const uint8_t *d, uint32_t n, iwl_fw_t *f, const char **erro, bool gen1)
{
    memset(f, 0, sizeof *f);
    f->gen1 = gen1;
    if (n < IWL_TLV_CAB) { *erro = "fichero demasiado corto"; return -1; }
    if (iwl_le32(d) != 0 || iwl_le32(d + 4) != IWL_TLV_MAGIC) { *erro = "no es un firmware TLV de Intel (cabecera)"; return -1; }
    for (int i = 0; i < 64; i++) f->texto[i] = (d[8 + i] >= 32 && d[8 + i] < 127) ? (char)d[8 + i] : 0;
    f->texto[64] = 0;
    uint32_t o = IWL_TLV_CAB;
    while (n - o >= 8) {
        uint32_t tipo = iwl_le32(d + o), tam = iwl_le32(d + o + 4);
        o += 8;
        if (tam > n - o) { *erro = "un TLV se sale del fichero"; return -1; }
        const uint8_t *v = d + o;
        f->n_tlv++;
        switch (tipo) {
        case IWL_TLV_SEC_RT:
            if (tam < 4) { *erro = "seccion SEC_RT sin direccion"; return -1; }
            if (f->nsec >= IWL_MAX_SECOES) { *erro = "demasiadas secciones SEC_RT"; return -1; }
            f->sec[f->nsec].devoff = iwl_le32(v);
            f->sec[f->nsec].ini = o + 4;
            f->sec[f->nsec].tam = tam - 4;
            f->nsec++;
            break;
        case IWL_TLV_SEC_INIT:
            if (!gen1) { f->n_ignorados++; break; }
            if (tam < 4) { *erro = "seccion SEC_INIT sin direccion"; return -1; }
            if (f->nsec_init >= IWL_MAX_SECOES) { *erro = "demasiadas secciones SEC_INIT"; return -1; }
            f->sec_init[f->nsec_init].devoff = iwl_le32(v);
            f->sec_init[f->nsec_init].ini = o + 4;
            f->sec_init[f->nsec_init].tam = tam - 4;
            f->nsec_init++;
            break;
        case IWL_TLV_DEF_CALIB:   /* ucode_type, flow_trigger, event_trigger (iwm_tlv_calib_data) */
            if (!gen1) { f->n_ignorados++; break; }
            if (tam != 12) { *erro = "DEF_CALIB de tamano raro"; return -1; }
            if (iwl_le32(v) < 4) { f->calib_flow[iwl_le32(v)] = iwl_le32(v + 4); f->calib_evento[iwl_le32(v)] = iwl_le32(v + 8); }
            break;
        case IWL_TLV_N_SCAN_CANAIS:
            if (!gen1) { f->n_ignorados++; break; }
            if (tam != 4) { *erro = "N_SCAN_CHANNELS de tamano raro"; return -1; }
            f->n_canais_busca = iwl_le32(v);
            break;
        case IWL_TLV_FLAGS:
            if (!gen1) { f->n_ignorados++; break; }
            if (tam >= 4) f->tlv_flags = iwl_le32(v);
            break;
        case IWL_TLV_IML: f->iml_ini = o; f->iml_tam = tam; break;
        case IWL_TLV_PNVM_DATA: if (!f->pnvm_tam) { f->pnvm_ini = o; f->pnvm_tam = tam; } break;
        case IWL_TLV_PHY_SKU: if (tam == 4) f->phy_sku = iwl_le32(v); break;
        case IWL_TLV_FW_VERSION:
            if (tam != 12) { *erro = "FW_VERSION de tamano raro"; return -1; }
            for (int i = 0; i < 3; i++) f->versao[i] = iwl_le32(v + 4 * i);
            break;
        case IWL_TLV_API_CHANGES:
            if (tam != 8) { *erro = "API_CHANGES_SET de tamano raro"; return -1; }
            if (iwl_le32(v) == IWL_API_NVM_INFO_V4 / 32 && ((iwl_le32(v + 4) >> (IWL_API_NVM_INFO_V4 % 32)) & 1)) f->api_nvm_v4 = true;
            if (iwl_le32(v) < 4) f->api[iwl_le32(v)] |= iwl_le32(v + 4);
            break;
        case IWL_TLV_CAPAS:
            if (tam != 8) { *erro = "ENABLED_CAPABILITIES de tamano raro"; return -1; }
            if (iwl_le32(v) == 0 && ((iwl_le32(v + 4) >> IWL_CAPA_LAR) & 1)) f->capa_lar = true;
            if (iwl_le32(v) < 4) f->capa[iwl_le32(v)] |= iwl_le32(v + 4);
            break;
        case IWL_TLV_CMD_VERSIONS:
            /* Se guarda entera (como Linux e iwx): cada orden mira aquí su versión al montarse. */
            for (uint32_t k = 0; k + 4 <= tam; k += 4) {
                if (f->n_cmdv >= IWL_MAX_CMDVER) { f->n_cmdv_perdidas++; continue; }
                iwl_cmdver_t *e = &f->cmdv[f->n_cmdv++];
                e->cmd = v[k]; e->grp = v[k + 1]; e->ver = v[k + 2]; e->notif = v[k + 3];
            }
            break;
        case IWL_TLV_UMAC_DEBUG: if (tam >= 4) f->umac_err = iwl_le32(v) & ~0xc0000000u; break;
        case IWL_TLV_LMAC_DEBUG: if (tam >= 4) f->lmac_err = iwl_le32(v) & ~0xc0000000u; break;
        case IWL_TLV_NUM_OF_CPU:
            if (tam != 4 || iwl_le32(v) < 1 || iwl_le32(v) > 2) { *erro = "NUM_OF_CPU invalido"; return -1; }
            break;
        default: f->n_ignorados++; break;
        }
        uint32_t pad = (tam + 3) & ~3u;
        if (pad > n - o) break;   /* falta el relleno del ultimo: se acepta, como iwx */
        o += pad;
    }
    /* Lo que ya se usaba suelto, sacado ahora de la tabla (mismas reglas que Linux). */
    f->alive_ver = iwl_fw_notif_ver(f, 0, 0x01, 0);
    f->nvm_info_ver = iwl_fw_notif_ver(f, 0xc, 0x02, 0);
    f->mcc_cmd_ver = iwl_fw_cmd_ver(f, 1, 0xc8, 0);
    f->mcc_notif_ver = iwl_fw_notif_ver(f, 1, 0xc8, 0);
    f->rlc_ver = iwl_fw_cmd_ver(f, 5, 0x08, 0);
    f->phy_ver = iwl_fw_cmd_ver(f, 1, 0x08, 0);
    f->scdq_ver = iwl_fw_cmd_ver(f, 5, 0x17, 0);
    if (!f->nsec) { *erro = "sin secciones SEC_RT"; return -1; }
    if (gen1) {   /* D612: una sola CPU; se cargan las secciones hasta el separador (iwl_pcie_load_cpu_sections) */
        f->n_lmac = iwl_contar_secoes(f, 0);
        while (f->n_init < f->nsec_init && f->sec_init[f->n_init].devoff != IWL_SEP_CPU1_CPU2 && f->sec_init[f->n_init].devoff != IWL_SEP_PAGING)
            f->n_init++;
        if (!f->n_lmac) { *erro = "sin secciones de la imagen normal (SEC_RT)"; return -1; }
        if (!f->n_init) { *erro = "sin la imagen INIT (SEC_INIT): la familia 7000 la necesita para calibrar y leer la NVM"; return -1; }
        if (f->n_canais_busca == 0 || f->n_canais_busca > 64) { *erro = "N_SCAN_CHANNELS ausente o fuera de rango"; return -1; }
        for (uint32_t i = 0; i < f->n_lmac; i++) if (!f->sec[i].tam) { *erro = "seccion vacia"; return -1; }
        for (uint32_t i = 0; i < f->n_init; i++) if (!f->sec_init[i].tam) { *erro = "seccion INIT vacia"; return -1; }
        return 0;
    }
    f->n_lmac = iwl_contar_secoes(f, 0);
    f->n_umac = iwl_contar_secoes(f, f->n_lmac + 1);
    f->n_paging = iwl_contar_secoes(f, f->n_lmac + f->n_umac + 2);
    if (!f->n_lmac || !f->n_umac) { *erro = "faltan las secciones LMAC o UMAC (o el separador)"; return -1; }
    if (f->n_lmac > IWL_MAX_DRAM || f->n_umac > IWL_MAX_DRAM || f->n_paging > IWL_MAX_DRAM) { *erro = "mas secciones de las que caben en el context info"; return -1; }
    for (uint32_t i = 0; i < f->nsec; i++)
        if (f->sec[i].devoff != IWL_SEP_CPU1_CPU2 && f->sec[i].devoff != IWL_SEP_PAGING && !f->sec[i].tam) { *erro = "seccion vacia"; return -1; }
    return 0;
}

static inline int iwl_fw_analisar(const uint8_t *d, uint32_t n, iwl_fw_t *f, const char **erro)
{
    return iwl_fw_analisar_fam(d, n, f, erro, false);
}

static inline bool iwl_fw_api(const iwl_fw_t *f, uint32_t b) { return b < 128 && ((f->api[b / 32] >> (b % 32)) & 1); }
static inline bool iwl_fw_capa(const iwl_fw_t *f, uint32_t b) { return b < 128 && ((f->capa[b / 32] >> (b % 32)) & 1); }

/* Indice en sec[] de la seccion «k» de cada lista (lmac: 0..; umac: tras un separador; paging: tras dos). */
static inline uint32_t iwl_secao_lmac(const iwl_fw_t *f, uint32_t k) { (void)f; return k; }
static inline uint32_t iwl_secao_umac(const iwl_fw_t *f, uint32_t k) { return f->n_lmac + 1 + k; }
static inline uint32_t iwl_secao_paging(const iwl_fw_t *f, uint32_t k) { return f->n_lmac + f->n_umac + 2 + k; }
static inline bool iwl_secao_eh_paging(const iwl_fw_t *f, uint32_t i) { return i >= f->n_lmac + f->n_umac + 2; }

/* ---------------------------------------------------------- context info */

#define IWL_RX_N          512u   /* buferes de la cola RX (IWX_RX_MQ_RING_COUNT) */
#define IWL_RX_CB         9u     /* log2(IWL_RX_N) */
#define IWL_RBUF          4096u
#define IWL_TX_N          256u   /* TFD de la cola de comandos */
#define IWL_TX_CB         5u     /* log2(IWL_TX_N) - 3 */
#define IWL_TFD_TAM       256u   /* 2 + 25 * 10 + 4 */
#define IWL_TB1           20u    /* el primer bloque del TFD lleva como mucho 20 bytes */
#define IWL_CMD_SLOT      320u   /* hueco de cada comando (cabecera ancha + 312 de datos) */
#define IWL_CMD_CAB       8u
#define IWL_CTXT_TAM      1792u  /* sizeof(struct iwx_context_info) */
#define IWL_CTXT3_TAM     104u   /* sizeof(struct iwx_context_info_gen3) */
#define IWL_SCRATCH_TAM   1660u  /* sizeof(struct iwx_prph_scratch) */

/* Desplazamientos dentro del context info de la 22000 (iwx_context_info). */
#define IWL_CI_VERSION    0
#define IWL_CI_CONTROL    8
#define IWL_CI_RBD        24     /* free, used, status (3 x 8) */
#define IWL_CI_HCMD       48     /* cola de comandos (8) + tamano (1) */
#define IWL_CI_DRAM       192    /* umac[64], lmac[64], virtual[64] de 8 bytes */
#define IWL_CI_CTRL_FLAGS ((1u << 8) | (IWL_RX_CB << 4) | (0x4u << 9))   /* TFD largo, tamano de la RX, RB de 4 KB */

/* Desplazamientos del context info gen3 (AX210) y del «prph scratch». */
#define IWL_C3_PRPH_INFO  8
#define IWL_C3_CR_HEAD    16
#define IWL_C3_TR_TAIL    24
#define IWL_C3_CR_TAIL    32
#define IWL_C3_MTR        52
#define IWL_C3_MCR        60
#define IWL_C3_MTR_SIZE   68
#define IWL_C3_MCR_SIZE   70
#define IWL_C3_SCRATCH    88
#define IWL_C3_SCR_SIZE   96
#define IWL_PS_VERSION    0
#define IWL_PS_CONTROL    8
#define IWL_PS_RBD        48     /* ctrl_cfg.rbd_cfg.free_rbd_addr */
#define IWL_PS_DRAM       124    /* ctrl_cfg (76) + reserved[12] (48) */
#define IWL_PS_CTRL_FLAGS ((1u << 16) | (1u << 17) | 0xc0000u)   /* RB 4 KB, MTR, formato de 256 bytes */

typedef struct {
    uint64_t rx_livres, rx_usados, rx_estado;   /* colas RX: buferes libres, usados y el indice de estado */
    uint64_t cmd_fila;                          /* TFD de la cola de comandos */
    uint64_t prph_info, prph_scratch;           /* AX210 */
    uint16_t hw_rev;                            /* CSR_HW_REV (los 16 bits bajos) */
} iwl_ctxt_dir_t;

/* Las listas de secciones del firmware en el context info (22000) o en el prph scratch (AX210):
 * «dram» apunta al principio de la lista umac[64]; las direcciones las da «fis» (una por seccion de sec[]). */
static inline void iwl_ctxt_dram(uint8_t *dram, const iwl_fw_t *f, const uint64_t *fis)
{
    for (uint32_t k = 0; k < f->n_umac; k++) iwl_p64(dram + 8 * k, fis[iwl_secao_umac(f, k)]);
    for (uint32_t k = 0; k < f->n_lmac; k++) iwl_p64(dram + 512 + 8 * k, fis[iwl_secao_lmac(f, k)]);
    for (uint32_t k = 0; k < f->n_paging; k++) iwl_p64(dram + 1024 + 8 * k, fis[iwl_secao_paging(f, k)]);
}

/* 22000 (iwx_ctxt_info_init): «ci» tiene IWL_CTXT_TAM bytes. */
static inline void iwl_ctxt_montar(uint8_t *ci, const iwl_ctxt_dir_t *a, const iwl_fw_t *f, const uint64_t *fis)
{
    memset(ci, 0, IWL_CTXT_TAM);
    iwl_p16(ci + IWL_CI_VERSION, a->hw_rev);             /* mac_id; version = 0 */
    iwl_p16(ci + IWL_CI_VERSION + 4, IWL_CTXT_TAM / 4);  /* tamano en palabras */
    iwl_p32(ci + IWL_CI_CONTROL, IWL_CI_CTRL_FLAGS);
    iwl_p64(ci + IWL_CI_RBD, a->rx_livres);
    iwl_p64(ci + IWL_CI_RBD + 8, a->rx_usados);
    iwl_p64(ci + IWL_CI_RBD + 16, a->rx_estado);
    iwl_p64(ci + IWL_CI_HCMD, a->cmd_fila);
    ci[IWL_CI_HCMD + 8] = IWL_TX_CB;
    iwl_ctxt_dram(ci + IWL_CI_DRAM, f, fis);
}

/* AX210 (iwx_ctxt_info_gen3_init): «c3» tiene IWL_CTXT3_TAM bytes y «ps» IWL_SCRATCH_TAM. Los punteros
 * de cola de TR/CR van a la segunda mitad de la pagina prph_info (el hardware escribe ahi). */
static inline void iwl_ctxt3_montar(uint8_t *c3, uint8_t *ps, const iwl_ctxt_dir_t *a, const iwl_fw_t *f, const uint64_t *fis)
{
    memset(ps, 0, IWL_SCRATCH_TAM);
    iwl_p16(ps + IWL_PS_VERSION, a->hw_rev);
    iwl_p16(ps + IWL_PS_VERSION + 4, IWL_SCRATCH_TAM / 4);
    iwl_p32(ps + IWL_PS_CONTROL, IWL_PS_CTRL_FLAGS);
    iwl_p64(ps + IWL_PS_RBD, a->rx_livres);
    iwl_ctxt_dram(ps + IWL_PS_DRAM, f, fis);
    memset(c3, 0, IWL_CTXT3_TAM);
    iwl_p64(c3 + IWL_C3_PRPH_INFO, a->prph_info);
    iwl_p64(c3 + IWL_C3_SCRATCH, a->prph_scratch);
    iwl_p32(c3 + IWL_C3_SCR_SIZE, IWL_SCRATCH_TAM);
    iwl_p64(c3 + IWL_C3_CR_HEAD, a->rx_estado);
    iwl_p64(c3 + IWL_C3_TR_TAIL, a->prph_info + 2048);
    iwl_p64(c3 + IWL_C3_CR_TAIL, a->prph_info + 3072);
    iwl_p64(c3 + IWL_C3_MTR, a->cmd_fila);
    iwl_p64(c3 + IWL_C3_MCR, a->rx_usados);
    iwl_p16(c3 + IWL_C3_MTR_SIZE, IWL_TX_CB);
    iwl_p16(c3 + IWL_C3_MCR_SIZE, IWL_RX_CB);
}

/* Descriptor de bufer libre de la RX: 22000 = 8 bytes (direccion | indice); AX210 = 16 (rbid, 0, direccion). */
static inline void iwl_rx_desc(uint8_t *desc, bool ax210, uint32_t i, uint64_t fis)
{
    if (ax210) { memset(desc + 16 * i, 0, 16); iwl_p16(desc + 16 * i, (uint16_t)i); iwl_p64(desc + 16 * i + 8, fis); }
    else iwl_p64(desc + 8 * i, fis | (i & 0xfff));
}

/* ---------------------------------------------------------- comandos */

#define IWL_GRUPO_LONGO   0x1
#define IWL_GRUPO_SISTEMA 0x2
#define IWL_GRUPO_NVM     0xc
#define IWL_ID(g, op)     (((uint32_t)(g) << 8) | (op))
#define IWL_ALIVE           IWL_ID(0, 0x01)
#define IWL_REPLY_ERROR     IWL_ID(0, 0x02)
#define IWL_INIT_COMPLETE   IWL_ID(0, 0x04)
#define IWL_INIT_EXT_CFG    IWL_ID(IWL_GRUPO_SISTEMA, 0x03)
#define IWL_NVM_ACCESS_DONE IWL_ID(IWL_GRUPO_NVM, 0x00)
#define IWL_NVM_GET_INFO    IWL_ID(IWL_GRUPO_NVM, 0x02)
#define IWL_PNVM_INIT_DONE  IWL_ID(IWL_GRUPO_NVM, 0xfe)
#define IWL_INIT_NVM        (1u << 1)
#define IWL_CMD_FALHOU      0x40

/* Cabecera ancha (8 bytes) + datos en «slot». Las ordenes del grupo 0 se mandan en el grupo LONGO (iwx:
 * el firmware de API >= 50 rechaza el grupo 0). Devuelve los bytes del comando. */
static inline uint32_t iwl_cmd_montar(uint8_t *slot, uint32_t id, uint8_t idx, const void *dados, uint16_t n)
{
    uint8_t g = (uint8_t)(id >> 8);
    if (g == 0) g = IWL_GRUPO_LONGO;
    slot[0] = (uint8_t)id; slot[1] = g; slot[2] = idx; slot[3] = 0;   /* qid 0: la cola de comandos */
    iwl_p16(slot + 4, n);
    slot[6] = 0; slot[7] = (uint8_t)(id >> 16);
    if (n) memcpy(slot + IWL_CMD_CAB, dados, n);
    return IWL_CMD_CAB + n;
}

/* TFD de un comando de «total» bytes en «fis»: el primer bloque con 20 bytes como mucho y el resto en otro. */
static inline void iwl_tfd_montar(uint8_t *tfd, uint64_t fis, uint32_t total)
{
    memset(tfd, 0, IWL_TFD_TAM);
    uint32_t b1 = total < IWL_TB1 ? total : IWL_TB1;
    iwl_p16(tfd + 2, (uint16_t)b1);
    iwl_p64(tfd + 4, fis);
    if (total > IWL_TB1) {
        iwl_p16(tfd + 12, (uint16_t)(total - IWL_TB1));
        iwl_p64(tfd + 14, fis + IWL_TB1);
        iwl_p16(tfd, 2);
    } else iwl_p16(tfd, 1);
}

/* ---------------------------------------------------------- paquetes de la RX */

#define IWL_RX_INVALIDO 0x55550000u
#define IWL_RX_ALINHA   0x40u

typedef struct {
    uint32_t tam;        /* bytes del paquete con len_n_flags */
    uint32_t id;         /* IWL_ID(grupo, codigo) */
    uint8_t  idx, qid;   /* qid con el bit 0x80 = notificacion (no respuesta a un comando) */
    uint8_t  grupo;      /* el byte «flags» de la cabecera: el grupo (y IWL_CMD_FALHOU en las respuestas) */
    const uint8_t *dados;
    uint32_t ndados;
} iwl_pacote_t;

/* Lee el paquete en «off» de un bufer de «n» bytes. Devuelve el desplazamiento del siguiente (alineado a 64)
 * o 0 si no hay mas (fin, relleno o un tamano imposible). */
static inline uint32_t iwl_pacote_ler(const uint8_t *b, uint32_t n, uint32_t off, iwl_pacote_t *p)
{
    if (off >= n || n - off < 8) return 0;
    uint32_t lf = iwl_le32(b + off);
    uint8_t code = b[off + 4], flags = b[off + 5], idx = b[off + 6], qid = b[off + 7];
    if (lf == IWL_RX_INVALIDO || ((qid & 0x7f) == 0 && idx == 0 && code == 0 && flags == 0)) return 0;
    uint32_t tam = 4 + (lf & 0x3fffu);
    if (tam < 8 || tam > n - off) return 0;
    p->tam = tam;
    p->grupo = flags;
    p->id = IWL_ID(flags & ~IWL_CMD_FALHOU, code);
    p->idx = idx;
    p->qid = qid;
    p->dados = b + off + 8;
    p->ndados = tam - 8;
    return off + ((tam + IWL_RX_ALINHA - 1) & ~(IWL_RX_ALINHA - 1));
}

/* El paquete de un búfer de la RX de la AX210: solo el primero (iwl_pcie_rx_handle_rb corta ahí desde la AX210). La
 * 22000 puede dejar varios: los lee rx_atender con iwl_pacote_ler. */
static inline bool iwl_rb_pacote(const uint8_t *b, iwl_pacote_t *p)
{
    return iwl_pacote_ler(b, IWL_RBUF, 0, p) != 0;
}

/* La respuesta de un comando del grupo 0 vuelve en el grupo LONGO (o en el 0): misma orden. */
static inline bool iwl_mesmo_cmd(uint32_t pedido, uint32_t chegou)
{
    if ((pedido >> 8) == 0 && (chegou >> 8) == IWL_GRUPO_LONGO) chegou &= 0xff;
    return (pedido & 0xffff) == (chegou & 0xffff);
}

/* ---------------------------------------------------------- ALIVE */

#define IWL_ALIVE_OK  0xcafe
#define IWL_ALIVE_V4  116u
#define IWL_ALIVE_V5  128u
#define IWL_ALIVE_V6  144u

typedef struct {
    uint16_t estado;            /* 0xCAFE = bien */
    uint32_t lmac_maior, lmac_menor, umac_maior, umac_menor;
    uint32_t lmac_err, umac_err;
    uint32_t sku[3];
    uint8_t  versao;            /* 4, 5 o 6 (la estructura reconocida) */
} iwl_alive_t;

/* «ver» es la version de la notificacion segun CMD_VERSIONS (0 = no se sabe: por el tamano). */
static inline bool iwl_alive_ler(const uint8_t *d, uint32_t n, uint8_t ver, iwl_alive_t *a)
{
    memset(a, 0, sizeof *a);
    if ((ver == 6 || ver == 7) && n == IWL_ALIVE_V6) a->versao = 6;
    else if (ver == 5 && n == IWL_ALIVE_V5) a->versao = 5;
    else if (ver < 5 && n == IWL_ALIVE_V4) a->versao = 4;
    else if (!ver && n == IWL_ALIVE_V5) a->versao = 5;
    else if (!ver && n == IWL_ALIVE_V6) a->versao = 6;
    else return false;
    a->estado = iwl_le16(d);
    a->lmac_maior = iwl_le32(d + 4);
    a->lmac_menor = iwl_le32(d + 8);
    a->lmac_err = iwl_le32(d + 20);           /* lmac_data[0].dbg_ptrs.error_event_table_ptr */
    a->umac_maior = iwl_le32(d + 100);        /* 4 + 2 * 48 */
    a->umac_menor = iwl_le32(d + 104);
    a->umac_err = iwl_le32(d + 108);
    if (a->versao >= 5) for (int i = 0; i < 3; i++) a->sku[i] = iwl_le32(d + 116 + 4 * i);
    return true;
}

/* ---------------------------------------------------------- NVM_GET_INFO */

#define IWL_NVM_V3_TAM  128u   /* general 8 + sku 4 + phy 8 + regulatorio v1 (4 + 51*2 + 2) */
#define IWL_NVM_V4_TAM  468u   /* regulatorio v2: 4 + 4 + 110*4 */
#define IWL_SKU_24      (1u << 0)
#define IWL_SKU_52      (1u << 1)
#define IWL_SKU_11N     (1u << 2)
#define IWL_SKU_11AC    (1u << 3)
#define IWL_SKU_11AX    (1u << 4)
#define IWL_SKU_NO_MIMO (1u << 5)

#define IWL_NVM_CANAIS  110
#define IWL_CANAL_VALIDO (1u << 0)
#define IWL_CANAL_ATIVO  (1u << 3)   /* se puede sondear (búsqueda activa) */

typedef struct {
    uint16_t versao;
    uint8_t  placa, n_mac;
    uint32_t sku, tx, rx, lar, canais;   /* canais: los activos (bit 0 del perfil) */
    bool     otp_vazia;
    uint8_t  nperfil;                    /* entradas del perfil de canales (51 o 110) */
    uint32_t perfil[IWL_NVM_CANAIS];     /* fase B: banderas de cada canal, en el orden de iwl_canal_nvm() */
} iwl_nvm_t;

static inline bool iwl_nvm_ler(const uint8_t *d, uint32_t n, bool v4, iwl_nvm_t *m)
{
    memset(m, 0, sizeof *m);
    if (n != (v4 ? IWL_NVM_V4_TAM : IWL_NVM_V3_TAM)) return false;
    m->otp_vazia = (iwl_le32(d) & 1) != 0;
    m->versao = iwl_le16(d + 4);
    m->placa = d[6];
    m->n_mac = d[7];
    m->sku = iwl_le32(d + 8);
    m->tx = iwl_le32(d + 12);
    m->rx = iwl_le32(d + 16);
    m->lar = iwl_le32(d + 20);
    m->nperfil = v4 ? 110 : 51;
    for (uint32_t i = 0; i < m->nperfil; i++) {
        m->perfil[i] = v4 ? iwl_le32(d + 28 + 4 * i) : iwl_le16(d + 24 + 2 * i);
        if (m->perfil[i] & IWL_CANAL_VALIDO) m->canais++;
    }
    return true;
}

/* El número de canal de la entrada «i» del perfil de la NVM: 14 de 2,4 GHz y 37 de 5 GHz (las mismas en las dos
 * tablas de iwx); lo que sigue (6 GHz de la AX210) devuelve 0: no se busca ahí todavía. */
static inline uint8_t iwl_canal_nvm(uint32_t i)
{
    static const uint8_t c[51] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14,
        36, 40, 44, 48, 52, 56, 60, 64, 68, 72, 76, 80, 84, 88, 92, 96, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144,
        149, 153, 157, 161, 165, 169, 173, 177, 181 };
    return i < 51 ? c[i] : 0;
}

/* ---------------------------------------------------------- fase B: preparación y búsqueda (iwx_init_hw, iwx_umac_scan_v14) */

#define IWL_TX_ANT_CFG      IWL_ID(0, 0x98)
#define IWL_BT_CONFIG       IWL_ID(0, 0x9b)
#define IWL_POWER_TABLE     IWL_ID(0, 0x77)
#define IWL_MCC_UPDATE      IWL_ID(0, 0xc8)
#define IWL_BEACON_FILTER   IWL_ID(0, 0xd2)
#define IWL_SOC_CONFIG      IWL_ID(IWL_GRUPO_SISTEMA, 0x01)
#define IWL_DQA_ENABLE      IWL_ID(0x5, 0x00)
#define IWL_SCAN_CFG        IWL_ID(IWL_GRUPO_LONGO, 0x0c)
#define IWL_SCAN_REQ_UMAC   IWL_ID(IWL_GRUPO_LONGO, 0x0d)
#define IWL_SCAN_COMPLETE   IWL_ID(0, 0x0f)       /* notificación (grupo 0 o LONGO) */
#define IWL_SCAN_ITER_DONE  IWL_ID(0, 0xb5)
#define IWL_RX_MPDU         IWL_ID(0, 0xc1)
#define IWL_BT_COEX_WIFI    0x3
#define IWL_SOC_DISCRETA    (1u << 0)
#define IWL_SOC_LTR_200     1u                    /* AX201 en Tiger Lake: retraso de LTR 200 y latencia del cristal 500 */
#define IWL_SOC_LATENCIA_CNVI 500u
#define IWL_MCC_SOURCE_ATUAL 0x10
#define IWL_MCC_TAM         28u                   /* iwx_mcc_update_cmd: mcc, source_id, reservado, key, reservado2[5] */
#define IWL_API_SCAN_EXT_CHAN 58
#define IWL_CAPA_DQA        12
#define IWL_CAPA_MULTI_MCC  29
#define IWL_API_MCC_ORIGEM  9

/* Tamaño y desplazamientos de iwx_scan_req_umac_v14 (comprobados con offsetof sobre if_iwxreg.h). */
#define IWL_SCAN_TAM        1940u
#define IWL_SC_GEN_FLAGS    8
#define IWL_SC_ACT_DWELL    12
#define IWL_SC_ADW_2G       14
#define IWL_SC_ADW_5G       15
#define IWL_SC_ADW_SOCIAL   16
#define IWL_SC_ADW_BUDGET   18
#define IWL_SC_PRIORIDADE   36
#define IWL_SC_PAS_DWELL    40
#define IWL_SC_CH_FLAGS     44
#define IWL_SC_CH_COUNT     45
#define IWL_SC_CH_NAPS      46
#define IWL_SC_CH_CFG       48                    /* 67 entradas de 8 bytes */
#define IWL_SC_PERIODIC     584
#define IWL_SC_PREQ         596                   /* iwx_scan_probe_req: 5 segmentos (offset, len) y buf[512] */
#define IWL_SC_PREQ_BUF     616
#define IWL_SC_MAX_CANAIS   67
#define IWL_SCAN_PASSIVA    (1u << 11)            /* FORCE_PASSIVE: no se manda nada al aire */
#define IWL_SCAN_PASS_ALL   (1u << 1)
#define IWL_SCAN_NTFY_ITER  (1u << 2)
#define IWL_SCAN_ADAPTIVE   (1u << 7)

/* La orden de búsqueda pasiva de todos los «canais» (números de canal). ext_chan: formato v2 del canal (con banda).
 * «mac» es la nuestra (para la solicitud de sondeo, que en pasiva no sale). Devuelve los bytes (IWL_SCAN_TAM). */
static inline uint32_t iwl_scan_montar(uint8_t *c, const uint8_t *canais, uint32_t ncanais, bool ext_chan, const uint8_t mac[6])
{
    memset(c, 0, IWL_SCAN_TAM);
    iwl_p32(c + 4, 6);                                         /* ooc_priority: IWX_SCAN_PRIORITY_EXT_6 */
    iwl_p16(c + IWL_SC_GEN_FLAGS, (uint16_t)(IWL_SCAN_PASSIVA | IWL_SCAN_PASS_ALL | IWL_SCAN_NTFY_ITER | IWL_SCAN_ADAPTIVE));
    c[IWL_SC_ACT_DWELL] = c[IWL_SC_ACT_DWELL + 1] = 10;
    c[IWL_SC_PAS_DWELL] = c[IWL_SC_PAS_DWELL + 1] = 110;
    c[IWL_SC_ADW_2G] = 2; c[IWL_SC_ADW_5G] = 8; c[IWL_SC_ADW_SOCIAL] = 10;
    iwl_p16(c + IWL_SC_ADW_BUDGET, 300);
    iwl_p32(c + IWL_SC_PRIORIDADE, 6);
    c[IWL_SC_CH_FLAGS] = 1u << 5;                              /* ENABLE_CHAN_ORDER */
    c[IWL_SC_CH_NAPS] = 10; c[IWL_SC_CH_NAPS + 1] = 2;
    uint32_t n = 0;
    for (uint32_t i = 0; i < ncanais && n < IWL_SC_MAX_CANAIS; i++) {
        uint8_t *e = c + IWL_SC_CH_CFG + 8 * n;
        if (!canais[i]) continue;
        iwl_p32(e, 0);                                         /* sin SSID dirigido */
        if (ext_chan) { e[4] = canais[i]; e[5] = canais[i] <= 14 ? 1 : 0; e[6] = 1; e[7] = 0; }   /* banda 2,4 = 1, 5 = 0 */
        else { e[4] = canais[i]; e[5] = 1; iwl_p16(e + 6, 0); }
        n++;
    }
    c[IWL_SC_CH_COUNT] = (uint8_t)n;
    iwl_p16(c + IWL_SC_PERIODIC, 0);                           /* un solo pase */
    c[IWL_SC_PERIODIC + 2] = 1;
    /* solicitud de sondeo mínima (cabecera + SSID vacío); el firmware no la manda en pasiva */
    uint8_t *f = c + IWL_SC_PREQ_BUF;
    f[0] = 0x40;
    memset(f + 4, 0xff, 6);
    memcpy(f + 10, mac, 6);
    memset(f + 16, 0xff, 6);
    f[24] = 0; f[25] = 0;
    iwl_p16(c + IWL_SC_PREQ + 2, 26);                          /* mac_header: offset 0, len 26 */
    iwl_p16(c + IWL_SC_PREQ + 4, 26);                          /* band_data[0]: vacío en 26 */
    iwl_p16(c + IWL_SC_PREQ + 8, 26);
    iwl_p16(c + IWL_SC_PREQ + 12, 26);
    iwl_p16(c + IWL_SC_PREQ + 16, 26);                         /* common_data */
    return IWL_SCAN_TAM;
}

/* Lista de canales a buscar desde el perfil de la NVM: los válidos de 2,4 y 5 GHz (si la SKU tiene 5 GHz). */
static inline uint32_t iwl_canais_busca(const iwl_nvm_t *m, uint8_t *out, uint32_t max)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < m->nperfil && i < 51 && n < max; i++) {
        if (!(m->perfil[i] & IWL_CANAL_VALIDO)) continue;
        if (i >= 14 && !(m->sku & IWL_SKU_52)) continue;
        out[n++] = iwl_canal_nvm(i);
    }
    return n;
}

/* Una trama recibida (REPLY_RX_MPDU_CMD): descriptor de 48 bytes (22000) o 64 (AX210) y la trama 802.11 detrás.
 * Devuelve la longitud de la trama (y dónde empieza, el canal y la señal en dBm) o 0 si se descarta (CRC, corta). */
#define IWL_MPDU_DESC_V1  48u
#define IWL_MPDU_DESC_V3  64u
#define IWL_MPDU_CRC_OK   (1u << 0)
#define IWL_MPDU_OVR_OK   (1u << 1)
#define IWL_MPDU_PAD      0x20u

static inline uint32_t iwl_mpdu_ler(const uint8_t *d, uint32_t n, bool ax210, const uint8_t **quadro, uint8_t *canal, int *dbm, bool *pad)
{
    uint32_t td = ax210 ? IWL_MPDU_DESC_V3 : IWL_MPDU_DESC_V1;
    if (n < td) return 0;
    uint32_t st = iwl_le32(d + 12);
    if (!(st & IWL_MPDU_CRC_OK) || !(st & IWL_MPDU_OVR_OK)) return 0;
    uint32_t len = iwl_le16(d);
    if (len < 24 || len > n - td) return 0;
    uint32_t e = ax210 ? 40 : 32;                             /* energy_a, energy_b, channel */
    int a = d[e] ? -(int)d[e] : -256, b = d[e + 1] ? -(int)d[e + 1] : -256;
    *dbm = a > b ? a : b;
    *canal = d[e + 2];
    *quadro = d + td;
    /* Con relleno tras la cabecera (MFLG2_PAD) la trama no es contigua: en las de gestión (lo que interesa aquí)
     * van 2 bytes de relleno detrás de la cabecera de 24; el que llama las quita (iwx hace lo mismo). */
    *pad = (d[3] & IWL_MPDU_PAD) != 0;
    return len;
}

/* ---------------------------------------------------------- reparto de las tramas recibidas, sin reentrada */

/* Fallo del U7411 (2026-12-04, «fallo de página, ejecución NX» en la tarea wifi1 al conectar la AX201): la trama que se
 * entrega a wifi.c puede hacer que conteste en el acto (TX) o mande una orden, y las dos vuelven a atender la cola RX
 * (sondeo, sin interrupciones). Ese atender anidado entregaba más tramas (que mandaban más, sin límite en la pila de
 * 8 KB de la tarea) y pisaba el búfer de quitar el relleno que la entrega de fuera aún leía. El repartidor: solo el
 * nivel de fuera entrega; los anidados copian la trama (sin el relleno) a una cola que el de fuera reparte al salir.
 * Es lógica pura (la prueba h516 la ejercita con una entrega que vuelve a entrar). */
#define IWL_PEND_N 64u   /* 256 KB: una ráfaga de la cola RX mientras se contesta o se manda fuera de la recepción */
typedef void (*iwl_rep_cb_t)(const uint8_t *q, uint32_t n, int dbm, uint8_t canal);
typedef struct { uint32_t n; int dbm; uint8_t canal; uint8_t q[IWL_RBUF]; } iwl_pend_t;
typedef struct {
    iwl_pend_t e[IWL_PEND_N];
    uint8_t tmp[IWL_RBUF];               /* la trama sin relleno del nivel de fuera */
    uint32_t ini, fim, perdidas, prof, prof_max;
    bool drenando;
    /* D612 (745 G3, 2026-12-07): con la conexión hecha, la trama que llega sin nadie escuchando (la cola RX atendida desde
     * el envío, fuera de iwl_receber: el ACK del TCP que manda la tarea de la red) se guarda para el próximo iwl_receber
     * en vez de tirarse. Antes se perdía en silencio ~25 % de la bajada. sem_ouvinte: las tiradas sin conexión. */
    bool guardar;
    uint32_t sem_ouvinte;
} iwl_repartidor_t;

/* Una trama (con «pad»: 2 bytes de relleno tras la cabecera 802.11 de «h» bytes). cb = quien escucha (0: se tira). */
static inline void iwl_rep_quadro(iwl_repartidor_t *r, iwl_rep_cb_t cb, const uint8_t *q, uint32_t n, bool pad, uint32_t h,
                                  int dbm, uint8_t canal)
{
    if (n > IWL_RBUF || (pad && n < h + 2)) return;
    if (!cb && !r->guardar) { r->sem_ouvinte++; return; }
    /* Con algo guardado, lo nuevo va detrás (en orden: el CCMP tira como repetida la que llega después de una más nueva). */
    bool aplazar = !cb || r->prof > 1 || r->drenando || r->ini != r->fim;
    uint8_t *dst;
    if (aplazar) {
        uint32_t prox = (r->fim + 1) % IWL_PEND_N;
        if (prox == r->ini) { r->perdidas++; return; }
        dst = r->e[r->fim].q;
    } else dst = r->tmp;
    uint32_t nn = n;
    if (pad) {
        memcpy(dst, q, h);
        memcpy(dst + h, q + h + 2, n - h - 2);
        nn = n - 2;
    } else if (aplazar) memcpy(dst, q, n);
    if (!aplazar) { cb(pad ? r->tmp : q, nn, dbm, canal); return; }
    r->e[r->fim].n = nn;
    r->e[r->fim].dbm = dbm;
    r->e[r->fim].canal = canal;
    r->fim = (r->fim + 1) % IWL_PEND_N;
}

static inline void iwl_rep_entrar(iwl_repartidor_t *r)
{
    r->prof++;
    if (r->prof > r->prof_max) r->prof_max = r->prof;
}

/* Al salir del nivel de fuera se reparte lo aplazado a quien escuche entonces (cb_atual); si se vuelve a entrar
 * durante el reparto, lo nuevo se encola detrás. El hueco que se entrega no se reutiliza hasta después. */
static inline void iwl_rep_sair(iwl_repartidor_t *r, iwl_rep_cb_t (*cb_atual)(void))
{
    if (r->prof == 1 && !r->drenando) {
        r->drenando = true;
        while (r->ini != r->fim) {
            iwl_rep_cb_t cb = cb_atual();
            if (!cb && r->guardar) break;            /* nadie escucha ahora: se quedan para el próximo iwl_receber */
            iwl_pend_t *e = &r->e[r->ini];
            if (cb) cb(e->q, e->n, e->dbm, e->canal);
            else r->sem_ouvinte++;
            r->ini = (r->ini + 1) % IWL_PEND_N;
        }
        r->drenando = false;
    }
    if (r->prof) r->prof--;
}

/* ---------------------------------------------------------- fase C: conectar (iwx_auth, iwx_run, iwx_tx) */

#define IWL_PHY_CONTEXT     IWL_ID(0, 0x08)
#define IWL_ADD_STA         IWL_ID(0, 0x18)
#define IWL_REMOVE_STA      IWL_ID(0, 0x19)
#define IWL_TX_CMD          0x1c
#define IWL_SCD_QUEUE_CFG   IWL_ID(0, 0x1d)
#define IWL_MAC_CONTEXT     IWL_ID(0, 0x28)
#define IWL_BINDING         IWL_ID(0, 0x2b)
#define IWL_MCAST_FILTER    IWL_ID(0, 0xd0)
#define IWL_SF_CFG          IWL_ID(0, 0xd1)
#define IWL_SESSION_PROT    IWL_ID(0x3, 0x05)
#define IWL_RLC_CONFIG      (IWL_ID(0x5, 0x08) | (2u << 16))   /* versión 2 en la cabecera (como iwx) */
#define IWL_TLC_CONFIG      IWL_ID(0x5, 0x0f)
#define IWL_SCD_QUEUE_CONFIG IWL_ID(0x5, 0x17)   /* v3: TX_QUEUE_CFG_CMD_API_S_VER_3 (operación ADD/REMOVE) */
#define IWL_MAC_QOS_EDCA    (1u << 0)   /* MAC_QOS_FLG_UPDATE_EDCA */
#define IWL_MAC_QOS_TGN     (1u << 1)   /* MAC_QOS_FLG_TGN: 802.11n */
#define IWL_ACAO_ADD        1u
#define IWL_ACAO_MODIFY     2u
#define IWL_ACAO_REMOVE     3u
#define IWL_CAPA_UHB        48     /* canales de 6 GHz: fw_channel_info de 8 bytes en PHY_CONTEXT */
#define IWL_CAPA_CDB        40
#define IWL_API_SF_OFFLOAD  68
#define IWL_TXQ_DADOS       1u     /* la cola de gestión y datos (TID 15, iwx first_data_qid) */
#define IWL_MGMT_TID        15u
#define IWL_TX_RATE_CMD     (1u << 0)
#define IWL_TX_ENCRYPT_DIS  (1u << 1)
#define IWL_TX_HIGH_PRI     (1u << 2)
#define IWL_BC_TAM          640u   /* iwx_agn_scd_bc_tbl (22000): 320 entradas de 16 bits */
#define IWL_TXC_CAB         24u    /* cabecera estrecha (4) + iwx_tx_cmd_gen2 (20) */
#define IWL_TXC_CAB_GEN3    32u    /* cabecera estrecha (4) + iwx_tx_cmd_gen3 (28): AX210 */

#define IWL_MAC_PM_POWER    IWL_ID(0, 0xa9)
#define IWL_CAPA_BINDING_CDB 39    /* BINDING con lmac_id (28 bytes); sin ella, 24 (IWL_BINDING_CMD_SIZE_V1 de Linux) */

static inline uint8_t iwl_banda(uint8_t canal) { return canal <= 14 ? 1 : 0; }   /* PHY_BAND_24 = 1, PHY_BAND_5 = 0 */

/* ---------------------------------------------------------- versiones de cada orden (D516, fase C) */

/* Las órdenes de la conexión con las versiones que sabe montar el driver (bit N de «sabe» = versión N; el bit 0 =
 * «el firmware no la anuncia» y vale «def», la que supone Linux en ese caso). Así, con otro firmware, el registro
 * dice qué versión pide y si la sabemos hacer, en vez de mandar un formato equivocado que cuelgue la UMAC. */
typedef struct {
    const char *nome;
    uint8_t grp, cmd;
    uint32_t sabe;
    uint8_t def;
} iwl_ordem_t;

enum {
    IWL_O_PHY, IWL_O_RLC, IWL_O_MAC, IWL_O_BINDING, IWL_O_ADD_STA, IWL_O_REMOVE_STA, IWL_O_SCDQ, IWL_O_SESSAO,
    IWL_O_TX, IWL_O_TLC, IWL_O_SF, IWL_O_MCAST, IWL_O_PM, IWL_O_SCAN, IWL_O_MCC, IWL_O_N
};

#define IWL_V(n) (1u << (n))
static const iwl_ordem_t iwl_ordens[IWL_O_N] = {
    /* PHY_CONTEXT: v1/v2 (iwl_phy_context_cmd_v1) y v3/v4 (iwl_phy_context_cmd); Linux supone 1 si no la dice */
    [IWL_O_PHY]        = { "PHY_CONTEXT",        1, 0x08, IWL_V(0) | IWL_V(1) | IWL_V(2) | IWL_V(3) | IWL_V(4), 1 },
    /* RLC_CONFIG: solo existe la v2; sin ella (o v1) las cadenas de RX van en PHY_CONTEXT */
    [IWL_O_RLC]        = { "RLC_CONFIG",         5, 0x08, IWL_V(0) | IWL_V(1) | IWL_V(2), 0 },
    /* MAC_CONTEXT: la estructura iwl_mac_ctx_cmd no cambia hasta la v5 (la API MLD la sustituye por MAC_CONFIG) */
    [IWL_O_MAC]        = { "MAC_CONTEXT",        1, 0x28, IWL_V(0) | IWL_V(1) | IWL_V(2) | IWL_V(3) | IWL_V(4) | IWL_V(5), 1 },
    [IWL_O_BINDING]    = { "BINDING_CONTEXT",    1, 0x2b, IWL_V(0) | IWL_V(1) | IWL_V(2), 1 },
    /* ADD_STA: iwl_mvm_add_sta_cmd de 48 bytes (con station_type; las 22000 y AX210 tienen la RX nueva) */
    [IWL_O_ADD_STA]    = { "ADD_STA",            1, 0x18, 0x1ffeu | IWL_V(0), 7 },
    [IWL_O_REMOVE_STA] = { "REMOVE_STA",         1, 0x19, IWL_V(0) | IWL_V(1) | IWL_V(2), 1 },
    /* SCD_QUEUE_CONFIG: 0/sin anunciar = la orden antigua SCD_QUEUE_CFG (0x1d); 3 = ADD/REMOVE con cola del firmware */
    [IWL_O_SCDQ]       = { "SCD_QUEUE_CONFIG",   5, 0x17, IWL_V(0) | IWL_V(3), 0 },
    /* SESSION_PROTECTION v1 (por MAC); la v2 va por enlace (API MLD) */
    [IWL_O_SESSAO]     = { "SESSION_PROTECTION", 3, 0x05, IWL_V(0) | IWL_V(1), 1 },
    /* TX_CMD: hasta la 8 la tasa en formato v1 (PLCP); desde la 9 el v2 (índice y tipo de modulación). La
     * estructura va por familia (Linux): v7/v9 = iwl_tx_cmd_v9 (22000, «gen2»); v10-12 = iwl_tx_cmd (AX210, «gen3») */
    [IWL_O_TX]         = { "TX_CMD",             1, 0x1c, 0x1ffeu | IWL_V(0), 0 },
    /* TLC_MNG_CONFIG: v2 (24 bytes), v3 (28) y v4 (28, ht_rates de 3 anchos) */
    [IWL_O_TLC]        = { "TLC_MNG_CONFIG",     5, 0x0f, IWL_V(2) | IWL_V(3) | IWL_V(4), 0 },
    [IWL_O_SF]         = { "SF_CFG",             1, 0xd1, IWL_V(0) | IWL_V(1) | IWL_V(2) | IWL_V(3), 1 },
    [IWL_O_MCAST]      = { "MCAST_FILTER",       1, 0xd0, IWL_V(0) | IWL_V(1), 1 },
    [IWL_O_PM]         = { "MAC_PM_POWER_TABLE", 1, 0xa9, IWL_V(0) | IWL_V(1), 1 },
    /* (fase B, solo para el registro) SCAN_REQ_UMAC: la estructura v14, que iwx usa para todo menos la 17 */
    [IWL_O_SCAN]       = { "SCAN_REQ_UMAC",      1, 0x0d, IWL_V(14) | IWL_V(15) | IWL_V(16), 14 },
    [IWL_O_MCC]        = { "MCC_UPDATE",         1, 0xc8, IWL_V(0) | IWL_V(1) | IWL_V(2), 1 },
};

/* Qué versión pide el firmware para la orden «o» y si el driver la sabe montar. fw = 0 si no la anuncia (o 99);
 * usada = la que se monta (fw, o «def» si no la anuncia). */
typedef struct { uint8_t fw, usada; bool anunciada, sabe; } iwl_ver_t;

static inline iwl_ver_t iwl_ordem_ver(const iwl_fw_t *f, uint32_t o)
{
    iwl_ver_t r;
    const iwl_ordem_t *d = &iwl_ordens[o];
    r.anunciada = iwl_fw_cmd_anunciada(f, d->grp, d->cmd);
    r.fw = iwl_fw_cmd_ver(f, d->grp, d->cmd, 0);
    r.usada = r.fw ? r.fw : d->def;
    r.sabe = r.fw ? (r.fw < 32 && (d->sabe & (1u << r.fw)) != 0) : ((d->sabe & 1u) != 0);
    return r;
}

/* Formato de la tasa en TX_CMD: 2 si TX_CMD >= 9 (Linux) o, sin anunciar la orden, si la notificación es >= 7 (iwx). */
static inline uint8_t iwl_taxa_formato(const iwl_fw_t *f)
{
    uint8_t c = iwl_fw_cmd_ver(f, 1, 0x1c, 0);
    if (c) return c >= 9 ? 2 : 1;
    return iwl_fw_notif_ver(f, 1, 0x1c, 0) >= 7 ? 2 : 1;
}

/* rxchain_info de la 22000 (PHY_CONTEXT v3/v4 y RLC_CONFIG): las antenas válidas (bit 1) y cuántas cadenas se usan en
 * reposo (bits 10-11) y activas (bits 12-13). Como Linux (iwl_mvm_phy_ctxt_set_rxchain): con una sola corriente
 * (asociaciones b/g, o HT de 1 corriente, que es lo nuestro) y dos antenas, las dos a la vez para tener diversidad.
 * Antes iban 1 y 1: el firmware escuchaba por una sola antena (U7411, 2026-12-20: 20-40 % de huecos en la bajada). */
static inline uint32_t iwl_rx_cadeias(uint8_t rx_ant)
{
    uint32_t n = (uint32_t)((rx_ant & 1) + ((rx_ant >> 1) & 1) + ((rx_ant >> 2) & 1));
    uint32_t c = n >= 2 ? 2u : 1u;
    return ((uint32_t)rx_ant << 1) | (c << 10) | (c << 12);
}

/* PHY_CONTEXT v3/v4 (iwx_phy_ctxt_cmd_v3_v4 y la variante UHB): canal a 20 MHz. Con RLC v2 las cadenas de RX van
 * aparte (RLC_CONFIG); si no, en rxchain_info. Devuelve los bytes (28, o 32 con uhb). */
static inline uint32_t iwl_phy_montar(uint8_t *b, uint32_t acao, uint8_t canal, bool uhb, bool rlc_v2, uint8_t rx_ant)
{
    memset(b, 0, 32);
    iwl_p32(b + 4, acao);
    uint32_t o = 8;
    if (uhb) { iwl_p32(b + 8, canal); b[12] = iwl_banda(canal); b[13] = 0; b[14] = 0; o = 16; }
    else { b[8] = iwl_banda(canal); b[9] = canal; b[10] = 0; b[11] = 0; o = 12; }
    iwl_p32(b + o, 0);   /* lmac_id: LMAC 2,4 (sin CDB) */
    if (!rlc_v2) iwl_p32(b + o + 4, iwl_rx_cadeias(rx_ant));
    return uhb ? 32u : 28u;
}

/* PHY_CONTEXT v1/v2 (iwl_phy_context_cmd_v1 de Linux, con iwl_phy_ctxt_cmd_data_v1): id_and_color, action, apply_time,
 * tx_param_color, canal (4 bytes, u 8 con uhb), txchain_info, rxchain_info, acquisition_data, dsp_cfg_flags. 36 bytes
 * (40 con uhb). Es el formato que usa Linux cuando el firmware anuncia la versión 1 o 2 en CMD_VERSIONS; iwx solo
 * sabe v3/v4. Las cadenas de RX van aquí siempre (RLC_CONFIG es de v3/v4). */
static inline uint32_t iwl_phy_montar_v1(uint8_t *b, uint32_t acao, uint8_t canal, bool uhb, uint8_t tx_ant, uint8_t rx_ant)
{
    memset(b, 0, 40);
    iwl_p32(b + 4, acao);
    /* apply_time (8) y tx_param_color (12): 0 = ahora, color 0 */
    uint32_t o = 16;
    if (uhb) { iwl_p32(b + 16, canal); b[20] = iwl_banda(canal); b[21] = 0; b[22] = 0; o = 24; }
    else { b[16] = iwl_banda(canal); b[17] = canal; b[18] = 0; b[19] = 0; o = 20; }
    iwl_p32(b + o, (uint32_t)tx_ant);   /* txchain_info: las válidas, sin desplazar (Linux e iwm; D612 corrige el «<< 1») */
    iwl_p32(b + o + 4, ((uint32_t)rx_ant << 1) | (1u << 10) | (1u << 12));             /* rxchain_info */
    /* acquisition_data (o + 8) y dsp_cfg_flags (o + 12): 0 */
    return uhb ? 40u : 36u;
}

/* Qué formato de PHY_CONTEXT probar primero según la versión de CMD_VERSIONS: 3 o 4 -> v3/v4; 1 o 2 -> v1;
 * 0 (el firmware no dice) -> v3/v4, como iwx. Si el firmware rechaza el primero, el que llama prueba el otro. */
static inline bool iwl_phy_usa_v3(uint8_t ver) { return ver == 0 || ver >= 3; }

static inline uint32_t iwl_rlc_montar(uint8_t *b, uint8_t rx_ant)
{
    memset(b, 0, 32);
    iwl_p32(b + 4, iwl_rx_cadeias(rx_ant));   /* phy 0; válidas y, con dos antenas, dos cadenas (diversidad) */
    return 32;
}

/* Lo que pide el firmware para dar la MAC por asociada (iwl_mvm_set_fw_dtim_tbtt de Linux, iwx_mac_ctxt_cmd_fill_sta):
 * de la última baliza del punto de acceso, su TSF (el campo de la trama), la hora del dispositivo al recibirla (GP2,
 * del descriptor de RX), el contador y el periodo de DTIM (elemento TIM). periodo = 0: no se sabe. */
typedef struct { uint64_t tsf; uint32_t gp2; uint8_t contador, periodo; } iwl_dtim_t;

/* MAC_CONTEXT (iwx_mac_ctxt_cmd): estación BSS, nuestra MAC y el BSSID; las colas EDCA por omisión de 802.11
 * (sin QoS: las tramas que manda wifi.c no lo son). Con «assoc» lleva el AID y el intervalo de balizas. 148 bytes.
 * Como Linux: solo se marca asociada si se sabe el periodo de DTIM (dt), y entonces con la hora del próximo DTIM;
 * si no, sin asociar y dejando pasar las balizas. */
static inline uint32_t iwl_mac_montar(uint8_t *b, uint32_t acao, const uint8_t mac[6], const uint8_t bssid[6], uint8_t canal,
                                      bool assoc, uint16_t aid, uint16_t intervalo, bool pre_curto, bool slot_curto,
                                      const iwl_dtim_t *dt)
{
    memset(b, 0, 148);
    iwl_p32(b + 4, acao);
    if (acao == IWL_ACAO_REMOVE) return 148;
    iwl_p32(b + 8, 5);                     /* FW_MAC_TYPE_BSS_STA */
    memcpy(b + 16, mac, 6);
    memcpy(b + 24, bssid, 6);
    iwl_p32(b + 32, canal <= 14 ? 0x0fu : 0u);   /* tasas de ACK: CCK 1-11 en 2,4 GHz */
    iwl_p32(b + 36, 0x15u);                /* OFDM 6, 12 y 24 */
    iwl_p32(b + 44, pre_curto ? (1u << 5) : 0);
    iwl_p32(b + 48, slot_curto ? (1u << 4) : 0);
    iwl_p32(b + 52, (1u << 2) | (1u << 6));   /* ACCEPT_GRP e IN_BEACON siempre (wifi.c vigila las balizas) */
    /* EDCA por omisión (BK, BE, VI, VO en los FIFO 1..4): aifsn, ECWmin, ECWmax, TXOP (unidades de 32 us) */
    static const uint8_t ac[4][4] = { { 7, 4, 10, 0 }, { 3, 4, 10, 0 }, { 2, 3, 4, 94 }, { 2, 2, 3, 47 } };
    for (int i = 0; i < 4; i++) {
        uint8_t *q = b + 60 + 8 * (i + 1);
        iwl_p16(q, (uint16_t)((1u << ac[i][1]) - 1));
        iwl_p16(q + 2, (uint16_t)((1u << ac[i][2]) - 1));
        q[4] = ac[i][0];
        q[5] = (uint8_t)(1u << (i + 1));
        iwl_p16(q + 6, (uint16_t)(ac[i][3] * 32));
    }
    bool marcar = assoc && dt && dt->periodo;
    uint32_t periodo = dt && dt->periodo ? dt->periodo : 1;
    iwl_p32(b + 100, marcar ? 1 : 0);      /* sta.is_assoc */
    if (marcar) {
        uint32_t desp = (uint32_t)dt->contador * intervalo * 1024u;   /* hasta el próximo DTIM, en us */
        iwl_p32(b + 104, dt->gp2 + desp);  /* sta.dtim_time (reloj GP2 del dispositivo) */
        iwl_p64(b + 108, dt->tsf + desp);  /* sta.dtim_tsf */
        iwl_p32(b + 140, dt->gp2);         /* sta.assoc_beacon_arrive_time */
    }
    iwl_p32(b + 116, intervalo);           /* sta.bi */
    iwl_p32(b + 124, intervalo * periodo); /* sta.dtim_interval */
    iwl_p32(b + 132, 10);                  /* listen_interval */
    iwl_p32(b + 136, assoc ? (uint32_t)(aid & 0x3fff) : 0);
    return 148;
}

/* BINDING_CONTEXT: 28 bytes con lmac_id si el firmware tiene BINDING_CDB_SUPPORT; si no, los 24 de la v1 (Linux). */
static inline uint32_t iwl_binding_montar(uint8_t *b, uint32_t acao, uint32_t lmac, bool com_lmac)
{
    memset(b, 0, 28);
    iwl_p32(b + 4, acao);
    iwl_p32(b + 8, 0);                     /* MAC 0 */
    iwl_p32(b + 12, 0xffffffffu);
    iwl_p32(b + 16, 0xffffffffu);
    iwl_p32(b + 20, 0);                    /* PHY 0 */
    if (!com_lmac) return 24;
    iwl_p32(b + 24, lmac);
    return 28;
}

/* ADD_STA (v12): la estación 0 es el punto de acceso. */
static inline uint32_t iwl_sta_montar(uint8_t *b, bool modificar, const uint8_t bssid[6])
{
    memset(b, 0, 48);
    b[0] = modificar ? 1 : 0;
    if (!modificar) memcpy(b + 8, bssid, 6);
    b[16] = 0;                             /* sta_id */
    iwl_p32(b + 24, (3u << 26) | (3u << 28));   /* FAT_EN_MSK | MIMO_EN_MSK: 20 MHz, SISO */
    b[35] = 0;                             /* STA_LINK */
    return 48;
}

static inline uint32_t iwl_fila_montar(uint8_t *b, bool ativar, uint64_t bc, uint64_t tfd)
{
    memset(b, 0, 24);
    b[0] = 0; b[1] = IWL_MGMT_TID;
    iwl_p16(b + 2, ativar ? 1 : 0);
    if (ativar) { iwl_p32(b + 4, IWL_TX_CB); iwl_p64(b + 8, bc); iwl_p64(b + 16, tfd); }
    return 24;
}

/* SCD_QUEUE_CONFIG v3 (iwx_scd_queue_cfg_cmd / iwl_scd_queue_cfg_cmd): operation (0 ADD, 1 REMOVE) y la unión:
 * ADD = sta_mask, tid (+3 de relleno), flags, cb_size, bc_dram_addr, tfdq_dram_addr; REMOVE = sta_mask, tid (u32).
 * Siempre 36 bytes (el tamaño de la estructura, como Linux). El firmware devuelve qué cola le da. */
static inline uint32_t iwl_fila_montar_v3(uint8_t *b, bool ativar, uint8_t sta_id, uint64_t bc, uint64_t tfd)
{
    memset(b, 0, 36);
    iwl_p32(b, ativar ? 0u : 1u);
    iwl_p32(b + 4, 1u << sta_id);
    if (ativar) {
        b[8] = IWL_MGMT_TID;
        iwl_p32(b + 12, 0);                /* flags: como Linux (iwl_mvm_tvqm_enable_txq pasa 0) */
        iwl_p32(b + 16, IWL_TX_CB);
        iwl_p64(b + 20, bc);
        iwl_p64(b + 28, tfd);
    } else iwl_p32(b + 8, IWL_MGMT_TID);
    return 36;
}

static inline uint32_t iwl_sessao_montar(uint8_t *b, uint32_t acao, uint32_t duracao_tu)
{
    memset(b, 0, 24);
    iwl_p32(b + 4, acao);
    iwl_p32(b + 8, 0);                     /* SESSION_PROTECT_CONF_ASSOC */
    iwl_p32(b + 12, duracao_tu);
    return 24;
}

static inline uint32_t iwl_sf_montar(uint8_t *b)
{
    static const uint32_t pleno[5][2] = { { 2016, 320 }, { 2016, 320 }, { 10016, 2016 }, { 2016, 320 }, { 2016, 320 } };
    memset(b, 0, 92);
    iwl_p32(b, 1);                         /* SF_FULL_ON */
    iwl_p32(b + 4, 4096); iwl_p32(b + 8, 4096);
    for (int i = 0; i < 10; i++) iwl_p32(b + 12 + 4 * i, 1000000);
    for (int i = 0; i < 5; i++) { iwl_p32(b + 52 + 8 * i, pleno[i][0]); iwl_p32(b + 56 + 8 * i, pleno[i][1]); }
    return 92;
}

static inline uint32_t iwl_mcast_montar(uint8_t *b, const uint8_t bssid[6])
{
    memset(b, 0, 12);
    b[0] = 1; b[3] = 1;                    /* filter_own, pass_all */
    memcpy(b + 4, bssid, 6);
    return 12;
}

/* TLC_MNG_CONFIG: la tasa la elige el firmware. ht: MCS de «mcs» (máscara de 0-7) a 20 MHz; si no, las legadas de
 * la banda (índices de la serie 11g: 1, 2, 5,5, 11, 6 ... 54). Por versión (iwx_rs_init_v3/v4, rs-fw.c de Linux):
 * v4 = ht_rates[2][3] y max_mpdu_len en 24 (28 bytes); v3 = ht_rates[2][2], max_mpdu_len en 20 y max_tx_op (28);
 * v2 = la v3 sin max_tx_op (24). Devuelve los bytes, o 0 si la versión no se sabe montar. */
static inline uint32_t iwl_tlc_montar(uint8_t *b, uint8_t ver, bool ht, uint8_t mcs, uint8_t canal, uint8_t tx_ant)
{
    memset(b, 0, 28);
    if (ver < 2 || ver > 4) return 0;
    b[0] = 0;                              /* sta_id */
    b[4] = 0;                              /* 20 MHz */
    b[5] = ht ? 1 : 0;                     /* NON_HT / HT */
    /* cadenas de TX: las válidas (Linux: iwl_mvm_get_valid_tx_ant; iwx: A y B); el firmware elige la mejor. Antes solo
     * la A: en el U7411 (2026-12-20) muchos envíos fallaban tras 14 reintentos (estado 0x83). */
    b[6] = (uint8_t)((tx_ant & 3u) ? (tx_ant & 3u) : 1u);
    iwl_p16(b + 10, canal <= 14 ? 0x0fffu : 0x0ff0u);
    if (ht) iwl_p16(b + 12, mcs ? mcs : 0xff);   /* [NSS 1][hasta 80 MHz]: el primer u16 en las dos */
    iwl_p16(b + (ver == 4 ? 24 : 20), ht ? 3839 : 2346);
    return ver == 2 ? 24u : 28u;
}

/* MAC_PM_POWER_TABLE (iwx_mac_power_cmd, 40 bytes) sin ahorro de energía (CAM): flags 0 y el «keep alive» de
 * iwx_set_pslevel (el mayor de 3 DTIM y 25 s, en segundos). */
static inline uint32_t iwl_pm_montar(uint8_t *b, uint16_t intervalo, uint8_t periodo_dtim)
{
    memset(b, 0, 40);
    uint32_t ms = (uint32_t)(periodo_dtim ? periodo_dtim : 1) * intervalo * 3u;
    uint32_t ka = ms > 25000u ? ms : 25000u;
    iwl_p16(b + 6, (uint16_t)((ka + 999u) / 1000u));
    return 40;
}

/* El elemento TIM de una baliza (gestión, subtipo 8): contador y periodo de DTIM. false si no es baliza o no lo
 * lleva. Las IE empiezan tras la cabecera (24) y los campos fijos (marca de tiempo 8, intervalo 2, capacidad 2). */
static inline bool iwl_baliza_tim(const uint8_t *q, uint32_t n, uint64_t *tsf, uint8_t *contador, uint8_t *periodo)
{
    if (n < 36 || q[0] != 0x80) return false;
    uint64_t t = 0;
    for (int i = 7; i >= 0; i--) t = t << 8 | q[24 + i];
    *tsf = t;
    for (uint32_t o = 36; o + 2 <= n;) {
        uint32_t l = q[o + 1];
        if (o + 2 + l > n) return false;
        if (q[o] == 5 && l >= 4) { *contador = q[o + 2]; *periodo = q[o + 3]; return *periodo != 0; }
        o += 2 + l;
    }
    return false;
}

/* ¿Tiene el punto de acceso tramas guardadas para nuestro AID? (bit del AID en el mapa virtual parcial del elemento TIM
 * de la baliza, 802.11-2020 9.4.2.5). Si lo marca con la conexión hecha y la tarjeta despierta, el AP nos cree dormidos
 * (ahorro de energía) y retiene la bajada. -1 = la baliza no trae TIM. */
static inline int iwl_tim_aid(const uint8_t *q, uint32_t n, uint16_t aid)
{
    if (n < 36 || q[0] != 0x80) return -1;
    for (uint32_t o = 36; o + 2 <= n;) {
        uint32_t l = q[o + 1];
        if (o + 2 + l > n) return -1;
        if (q[o] == 5 && l >= 4) {
            uint32_t n1 = q[o + 4] & 0xFEu, byte = (aid & 0x3fffu) / 8u;   /* N1: primer octeto del mapa (par) */
            if (byte < n1 || byte >= n1 + (l - 3)) return 0;
            return (q[o + 5 + (byte - n1)] >> (aid % 8u)) & 1;
        }
        o += 2 + l;
    }
    return -1;
}

/* La hora del dispositivo (GP2) a la que llegó una trama, del descriptor de RX (gp2_on_air_rise: 36 en la 22000,
 * 44 en la AX210). */
static inline uint32_t iwl_mpdu_gp2(const uint8_t *d, uint32_t n, bool ax210)
{
    uint32_t o = ax210 ? 44 : 36;
    return n >= o + 4 ? iwl_le32(d + o) : 0;
}

/* Longitud de la cabecera 802.11 (gestión 24; datos 24 + 2 con QoS + 6 con cuatro direcciones). */
static inline uint32_t iwl_cab80211(const uint8_t *q)
{
    uint32_t h = 24;
    if ((q[0] & 0x0c) == 0x08) { if (q[0] & 0x80) h += 2; if ((q[1] & 3) == 3) h += 6; }
    return h;
}

/* rate_n_flags de las tramas de gestión: la tasa más baja de la banda (CCK 1 Mb/s o OFDM 6 Mb/s), antena A.
 * Formato 2 (TX_CMD >= 9): índice de la tasa y el tipo de modulación en los bits 8-10 (CCK 0, OFDM 1). Formato 1:
 * el PLCP (1 Mb/s = 10, 6 Mb/s = 13) y el bit 9 para CCK (iwx_tx_fill_cmd). */
static inline uint32_t iwl_taxa_gestao(uint8_t formato, uint8_t canal)
{
    if (formato >= 2) return (1u << 14) | (canal <= 14 ? 0u : (1u << 8));
    return (1u << 14) | (canal <= 14 ? ((1u << 9) | 10u) : 13u);
}

/* La orden TX (cabecera estrecha + iwx_tx_cmd_gen2, o gen3 en la AX210, + cabecera 802.11 + relleno) en «b»;
 * devuelve sus bytes. Las de gestión a tasa fija (iwl_taxa_gestao); los datos, a la tasa del firmware. Nada se
 * cifra en la tarjeta (CCMP por software en wifi.c). gen2: len, offload_assist (16), flags (32), rate en 16;
 * gen3: len, flags (16), offload_assist (32), rate en 16, y la cabecera 802.11 en 28. */
static inline uint32_t iwl_tx_montar(uint8_t *b, uint8_t idx, const uint8_t *q, uint32_t n, bool gestao, bool eapol, uint8_t canal,
                                     uint32_t *hdrlen, uint8_t qid, bool gen3, uint8_t formato)
{
    uint32_t h = iwl_cab80211(q);
    uint32_t pad = (h & 3) ? 4 - (h & 3) : 0;
    uint32_t cab = gen3 ? IWL_TXC_CAB_GEN3 : IWL_TXC_CAB;
    memset(b, 0, cab + h + pad);
    b[0] = IWL_TX_CMD; b[1] = 0; b[2] = idx; b[3] = qid;   /* la cola que dio el firmware */
    iwl_p16(b + 4, (uint16_t)n);
    uint32_t off = ((h / 2) & 0x1f) << 8 | (pad ? (1u << 13) : 0);
    uint32_t f = IWL_TX_ENCRYPT_DIS | (gestao ? IWL_TX_RATE_CMD : 0) | (eapol ? IWL_TX_HIGH_PRI : 0);
    if (gen3) { iwl_p16(b + 6, (uint16_t)f); iwl_p32(b + 8, off); }
    else { iwl_p16(b + 6, (uint16_t)off); iwl_p32(b + 8, f); }
    if (gestao) iwl_p32(b + 20, iwl_taxa_gestao(formato, canal));
    memcpy(b + cab, q, h);
    *hdrlen = h;
    return cab + h + pad;
}

/* TFD de una trama: TB0 20 bytes de la orden, TB1 el resto de la orden, TB2 el cuerpo. */
static inline uint32_t iwl_tfd_tx(uint8_t *tfd, uint64_t fis_cmd, uint32_t ncmd, uint64_t fis_corpo, uint32_t ncorpo)
{
    memset(tfd, 0, IWL_TFD_TAM);
    iwl_p16(tfd + 2, IWL_TB1); iwl_p64(tfd + 4, fis_cmd);
    iwl_p16(tfd + 12, (uint16_t)(ncmd - IWL_TB1)); iwl_p64(tfd + 14, fis_cmd + IWL_TB1);
    uint32_t nt = 2;
    if (ncorpo) { iwl_p16(tfd + 22, (uint16_t)ncorpo); iwl_p64(tfd + 24, fis_corpo); nt = 3; }
    iwl_p16(tfd, (uint16_t)nt);
    return nt;
}

/* Entrada de la tabla de bytes (22000): palabras de 4 bytes y los trozos de 64 del TFD a leer (0 = uno).
 * En la AX210 (gen3) van bytes y los trozos en los bits 14-15 (iwl_pcie_gen2_update_byte_tbl de Linux). */
static inline uint16_t iwl_bc_ent(uint32_t n, uint32_t ntbs)
{
    uint32_t lleno = 2 + 10 * ntbs;
    uint32_t trozos = (lleno + 63) / 64 - 1;
    return (uint16_t)(((n + 3) / 4) | (trozos << 12));
}

static inline uint16_t iwl_bc_ent_gen3(uint32_t n, uint32_t ntbs)
{
    uint32_t lleno = 2 + 10 * ntbs;
    uint32_t trozos = (lleno + 63) / 64 - 1;
    return (uint16_t)((n & 0x3fffu) | (trozos << 14));
}

/* ---------------------------------------------------------- MAC de los CSR (iwx_set_mac_addr_from_csr) */

static inline void iwl_mac_de_csr(uint32_t a0, uint32_t a1, uint8_t mac[6])
{
    mac[0] = (uint8_t)(a0 >> 24); mac[1] = (uint8_t)(a0 >> 16); mac[2] = (uint8_t)(a0 >> 8); mac[3] = (uint8_t)a0;
    mac[4] = (uint8_t)(a1 >> 8); mac[5] = (uint8_t)a1;
}

static inline bool iwl_mac_valida(const uint8_t m[6])
{
    static const uint8_t reservada[6] = { 0x02, 0xcc, 0xaa, 0xff, 0xee, 0x00 };
    bool zero = true, uns = true;
    for (int i = 0; i < 6; i++) { if (m[i]) zero = false; if (m[i] != 0xff) uns = false; }
    return !zero && !uns && !(m[0] & 1) && memcmp(m, reservada, 6) != 0;
}

/* ================================================================ familia 7000 (7265/7265D): transporte «gen1» (D612)
 * Valores, desplazamientos y secuencias de iwm(4) de OpenBSD (if_iwm.c, if_iwmreg.h; ISC) contrastados con
 * iwl-fh.h, iwl-prph.h, pcie/tx.c y mvm/ de Linux (GPL-2.0 OR BSD-3-Clause). Código propio; los tamaños de cada
 * estructura se comprobaron compilando las de if_iwmreg.h (sizeof/offsetof). Sin context info: el driver carga el
 * firmware por el canal de servicio del FH, programa el planificador (SCD) y los anillos clásicos de RX y TX. */

/* FH (desde la BAR0) */
#define IWL_G1_FH_KW_MEM_ADDR       0x197c
#define IWL_G1_FH_CBBC(q)           ((q) < 16 ? 0x19d0u + 4u * (q) : (q) < 20 ? 0x1bf0u + 4u * ((q) - 16) : 0x1b20u + 4u * ((q) - 20))
#define IWL_G1_FH_RSCSR_STTS_WPTR   0x1bc0   /* dirección del rb_status >> 4 */
#define IWL_G1_FH_RSCSR_RBDCB_BASE  0x1bc4   /* anillo de descriptores RX >> 8 */
#define IWL_G1_FH_RSCSR_WPTR        0x1bc8   /* índice de escritura de los búferes libres (múltiplo de 8) */
#define IWL_G1_FH_RSCSR_RDPTR       0x1bcc
#define IWL_G1_FH_RCSR_CONFIG       0x1c00
#define IWL_G1_FH_RCSR_RBDCB_WPTR   0x1c08
#define IWL_G1_FH_RCSR_FLUSH_RB     0x1c10
#define IWL_G1_FH_RSSR_STATUS       0x1c44
#define IWL_G1_FH_RSSR_IDLE         0x01000000u
#define IWL_G1_FH_TFDIB_CTRL0(c)    (0x1900u + 8u * (c))
#define IWL_G1_FH_TFDIB_CTRL1(c)    (0x1904u + 8u * (c))
#define IWL_G1_FH_TCSR_CONFIG(c)    (0x1d00u + 0x20u * (c))
#define IWL_G1_FH_TCSR_BUF_STS(c)   (0x1d08u + 0x20u * (c))
#define IWL_G1_FH_SRVC_SRAM_ADDR    0x19c8   /* canal 9 */
#define IWL_G1_FH_TSSR_STATUS       0x1eb0
#define IWL_G1_FH_TX_CHICKEN        0x1e98
#define IWL_G1_FH_CANAL_SRVC        9u
#define IWL_G1_FH_N_CANAIS          8u
#define IWL_G1_TCSR_ENABLE          0x80000000u
#define IWL_G1_TCSR_CREDIT_ENABLE   0x00000008u
#define IWL_G1_TCSR_ENDTFD_IRQ      0x00100000u
#define IWL_G1_BUF_STS_VALIDO       ((1u << 20) | (1u << 12) | 0x3u)   /* un TB, índice 1, TFDB válido */
#define IWL_G1_CHUNK_MAX            0x20000u   /* IWM_FH_MEM_TB_MAX_LENGTH: trozos de 128 KB */
#define IWL_G1_SRAM_EXT_INI         0x40000u   /* IWM_FW_MEM_EXTENDED_START/END: hace falta LMPM_CHICK */
#define IWL_G1_SRAM_EXT_FIM         0x57fffu
#define IWL_G1_INT_FH_TX            (1u << 27)
#define IWL_G1_FH_INT_TX_MASK       0x3u
/* RX legada: anillo de 256, búferes de 4 KB, aviso al host, umbral RB_TIMEOUT */
#define IWL_G1_RX_N                 256u
#define IWL_G1_RX_CONFIG            (0x80000000u | 0x4u | 0x1000u | (0x11u << 4) | (8u << 20))
/* HBUS: escribir en la SRAM (el contexto del planificador) */
#define IWL_HBUS_TARG_MEM_WADDR     0x410
#define IWL_HBUS_TARG_MEM_WDAT      0x418
/* PRPH: APMG, SCD, LMPM */
#define IWL_G1_APMG_CLK_EN          0x3004u
#define IWL_G1_APMG_CLK_DIS         0x3008u
#define IWL_G1_APMG_PS_CTRL         0x300cu
#define IWL_G1_APMG_PCIDEV_STT      0x3010u
#define IWL_G1_APMG_RTC_INT_STT     0x301cu
#define IWL_G1_APMG_DMA_CLK         0x00000200u
#define IWL_G1_APMG_L1_ACT_DIS      0x00000800u
#define IWL_G1_APMG_RTC_RFKILL      0x10000000u
#define IWL_G1_APMG_EARLY_PWR_OFF   0x00400000u
#define IWL_G1_APMG_PWR_SRC_MSK     0x03000000u
#define IWL_G1_LMPM_CHICK           0xa01ff8u
#define IWL_G1_LMPM_EXT_ADDR        0x01u
#define IWL_G1_SCD_SRAM_BASE        0xa02c00u
#define IWL_G1_SCD_DRAM_BASE        0xa02c08u
#define IWL_G1_SCD_TXFACT           0xa02c10u
#define IWL_G1_SCD_RDPTR(q)         (0xa02c68u + 4u * (q))
#define IWL_G1_SCD_STATUS(q)        (0xa02d0cu + 4u * (q))
#define IWL_G1_SCD_GP_CTRL          0xa02da8u
#define IWL_G1_SCD_CHAINEXT_EN      0xa02e44u
#define IWL_G1_SCD_AGGR_SEL         0xa02e48u
#define IWL_G1_SCD_EN_CTRL          0xa02e54u
#define IWL_G1_SCD_CTX_INI          0x600u     /* SCD_CONTEXT_MEM_LOWER_BOUND (en la SRAM, desde sched_base) */
#define IWL_G1_SCD_TRANS_FIM        0x808u     /* SCD_TRANS_TBL_MEM_UPPER_BOUND */
#define IWL_G1_SCD_GP_AUTO_31       ((1u << 18) | (1u << 0))
#define IWL_G1_GIO_CHICKEN_DIS_L0S_TIMER 0x20000000u
/* colas (DQA): órdenes 0, búsqueda (estación auxiliar) 1, gestión y datos 5 (AC BE) */
#define IWL_G1_FILA_CMD             0u
#define IWL_G1_FILA_AUX             1u
#define IWL_G1_FILA_DADOS           5u
#define IWL_G1_N_FILAS              20u
#define IWL_G1_N_FILAS_SCD          31u        /* tablas de bytes que puede leer el SCD (31 colas, IWM_MAX_QUEUES) */
#define IWL_G1_FIFO_BE              1u
#define IWL_G1_FIFO_MCAST           5u
#define IWL_G1_FIFO_CMD             7u
#define IWL_G1_FRAME_LIMIT          64u
#define IWL_G1_STA_AP               0u
#define IWL_G1_STA_AUX              1u
#define IWL_G1_MAC_AUX              4u
#define IWL_G1_TFD_TAM              128u
#define IWL_G1_BC_TAM               640u       /* iwm_agn_scd_bc_tbl: 320 entradas de 16 bits por cola */
#define IWL_G1_FLAG_DW_BC           (1u << 4)  /* TLV FLAGS: la tabla de bytes en palabras de 4 */

/* órdenes de la familia 7000 (grupo 0 salvo DQA) */
#define IWL_G1_PHY_CFG        IWL_ID(0, 0x6a)
#define IWL_G1_CALIB_PHY_DB   0x6b    /* notificación */
#define IWL_G1_PHY_DB         IWL_ID(0, 0x6c)
#define IWL_G1_NVM_ACCESS     IWL_ID(0, 0x88)
#define IWL_G1_TIME_EVENT     IWL_ID(0, 0x29)
#define IWL_G1_TIME_QUOTA     IWL_ID(0, 0x2c)
#define IWL_G1_SCAN_LMAC      IWL_ID(0, 0x51)
#define IWL_G1_SCAN_FIM       0x6d    /* SCAN_OFFLOAD_COMPLETE */
#define IWL_G1_SCAN_ITER      0xe7    /* SCAN_ITERATION_COMPLETE */
#define IWL_G1_TT_BACKOFF     IWL_ID(0, 0x7e)
#define IWL_G1_RX_PHY         0xc0
#define IWL_G1_CAPA_LAR_V3    73
#define IWL_G1_API_STA_TYPE   30

/* Versión de una orden en la tabla CMD_VERSIONS de la 7265D: ahí las órdenes viejas van en el grupo 0, que Linux no
 * mira («prior to LONG_GROUP, we never used this CMD version API»). Se busca en el 1 y luego en el 0. */
static inline uint8_t iwl_g1_cmd_ver(const iwl_fw_t *f, uint8_t cmd)
{
    for (uint32_t i = 0; i < f->n_cmdv; i++) if (f->cmdv[i].grp == 1 && f->cmdv[i].cmd == cmd) return f->cmdv[i].ver;
    for (uint32_t i = 0; i < f->n_cmdv; i++) if (f->cmdv[i].grp == 0 && f->cmdv[i].cmd == cmd) return f->cmdv[i].ver;
    return 0;
}

/* Cabecera de la orden: corta (código, flags, índice, cola; 4 bytes) en el grupo 0 y ancha (8) en los demás, como
 * iwm_send_cmd. Devuelve los bytes del comando. */
static inline uint32_t iwl_g1_cmd_montar(uint8_t *slot, uint32_t id, uint8_t idx, uint8_t qid, const void *dados, uint16_t n)
{
    uint8_t g = (uint8_t)(id >> 8);
    uint32_t cab = g ? 8u : 4u;
    slot[0] = (uint8_t)id; slot[1] = g; slot[2] = idx; slot[3] = qid;
    if (g) { iwl_p16(slot + 4, n); slot[6] = 0; slot[7] = (uint8_t)(id >> 16); }
    if (n) memcpy(slot + cab, dados, n);
    return cab + n;
}

/* Un bloque del TFD de 128 bytes (iwm_tfd: 3 reservados, num_tbs, 20 x {lo32, hi4 | len << 4}). */
static inline void iwl_g1_tb(uint8_t *tfd, uint32_t i, uint64_t fis, uint32_t len)
{
    iwl_p32(tfd + 4 + 6 * i, (uint32_t)fis);
    iwl_p16(tfd + 8 + 6 * i, (uint16_t)(((fis >> 32) & 0xf) | (len << 4)));
}

static inline void iwl_g1_tfd_cmd(uint8_t *tfd, uint64_t fis, uint32_t total)
{
    memset(tfd, 0, IWL_G1_TFD_TAM);
    iwl_g1_tb(tfd, 0, fis, total);
    tfd[3] = 1;
}

/* TFD de una trama (iwm_tx): TB0 16 bytes de la orden, TB1 el resto (cabecera + iwm_tx_cmd + cabecera 802.11 +
 * relleno), TB2 el cuerpo. Devuelve los TB. */
static inline uint32_t iwl_g1_tfd_tx(uint8_t *tfd, uint64_t fis_cmd, uint32_t ncmd, uint64_t fis_corpo, uint32_t ncorpo)
{
    memset(tfd, 0, IWL_G1_TFD_TAM);
    iwl_g1_tb(tfd, 0, fis_cmd, 16);
    iwl_g1_tb(tfd, 1, fis_cmd + 16, ncmd - 16);
    uint32_t nt = 2;
    if (ncorpo) { iwl_g1_tb(tfd, 2, fis_corpo, ncorpo); nt = 3; }
    tfd[3] = (uint8_t)nt;
    return nt;
}

/* Entrada de la tabla de bytes del planificador (iwm_update_sched): estación en los bits 12-15 y la longitud con
 * CRC y delimitador (8), en palabras de 4 si el firmware lo dice. Las 64 primeras se duplican tras las 256. */
static inline void iwl_g1_bc_por(uint8_t *tabela_fila, uint32_t idx, uint8_t sta, uint32_t len, bool dw)
{
    len += 8;
    if (dw) len = (len + 3) / 4;
    uint16_t v = (uint16_t)(((uint32_t)sta << 12) | (len & 0xfff));
    iwl_p16(tabela_fila + 2 * idx, v);
    if (idx < 64) iwl_p16(tabela_fila + 2 * (256 + idx), v);
}

/* HW_IF_CONFIG de la familia 7000 (iwm_nic_config): paso y guion de la MAC, tipo/paso/guion de la radio (del
 * PHY_SKU del firmware). */
static inline uint32_t iwl_g1_nic_config(uint32_t antigo, uint32_t hw_rev, uint32_t phy_sku)
{
    uint32_t mascara = 0x3u | 0xcu | 0xc000u | 0x3000u | 0xc00u | 0x200u | 0x100u;
    uint32_t v = (hw_rev & 0x3u) | (((hw_rev >> 2) & 0x3u) << 2);
    v |= (phy_sku & 0x3u) << 10;
    v |= ((phy_sku >> 2) & 0x3u) << 14;
    v |= ((phy_sku >> 4) & 0x3u) << 12;
    return (antigo & ~mascara) | v;
}

/* ALIVE de la familia 7000 (iwm_alive_resp_v3, 68 bytes; también v1 de 44 y v2 de 64, como iwm): estado, versiones,
 * tablas de error y la base del planificador en la SRAM (en las tres en el byte 40). */
#define IWL_G1_ALIVE_V3 68u
#define IWL_G1_ALIVE_V2 64u
#define IWL_G1_ALIVE_V1 44u
static inline bool iwl_g1_alive_ler(const uint8_t *d, uint32_t n, iwl_alive_t *a, uint32_t *scd_base)
{
    memset(a, 0, sizeof *a);
    if (n == IWL_G1_ALIVE_V1 || n == IWL_G1_ALIVE_V2) {   /* v1/v2 (iwm_alive_resp_v1/v2): versiones de 8 bits */
        a->versao = n == IWL_G1_ALIVE_V1 ? 1 : 2;
        a->estado = iwl_le16(d);
        a->lmac_menor = d[4];
        a->lmac_maior = d[5];
        a->lmac_err = iwl_le32(d + 20);
        *scd_base = iwl_le32(d + 40);
        if (n == IWL_G1_ALIVE_V2) { a->umac_menor = d[52]; a->umac_maior = d[53]; a->umac_err = iwl_le32(d + 56); }
        return true;
    }
    if (n != IWL_G1_ALIVE_V3) return false;
    a->versao = 3;
    a->estado = iwl_le16(d);
    a->lmac_menor = iwl_le32(d + 4);
    a->lmac_maior = iwl_le32(d + 8);
    a->lmac_err = iwl_le32(d + 20);
    *scd_base = iwl_le32(d + 40);
    a->umac_menor = iwl_le32(d + 52);
    a->umac_maior = iwl_le32(d + 56);
    a->umac_err = iwl_le32(d + 60);
    return true;
}

/* NVM_ACCESS (v2): leer «len» bytes de la sección «secao» desde «off». Respuesta: offset, length, type, status, datos. */
#define IWL_G1_NVM_TROZO 2048u
#define IWL_G1_NVM_SEC_HW 0
#define IWL_G1_NVM_SEC_SW 1
#define IWL_G1_NVM_SEC_MAX 16384u
static inline uint32_t iwl_g1_nvm_pedido(uint8_t *b, uint16_t secao, uint16_t off, uint16_t len)
{
    b[0] = 0; b[1] = 0;   /* op_code READ, target */
    iwl_p16(b + 2, secao); iwl_p16(b + 4, off); iwl_p16(b + 6, len);
    return 8;
}

/* 0 = bien (datos en *dados, *len bytes); -1 = respuesta corta, con error o que no cuadra con lo pedido. */
static inline int iwl_g1_nvm_resposta(const uint8_t *d, uint32_t n, uint16_t off, uint16_t pedido, const uint8_t **dados, uint16_t *len)
{
    if (n < 8) return -1;
    uint16_t ro = iwl_le16(d), rl = iwl_le16(d + 2), st = iwl_le16(d + 6);
    if (st || ro != off || rl > pedido || 8u + rl > n) return -1;
    *dados = d + 8; *len = rl;
    return 0;
}

/* Canales del perfil de la NVM de la 7000 (iwm_nvm_channels): 14 de 2,4 GHz y 25 de 5 GHz. */
#define IWL_G1_NVM_CANAIS 39
static inline uint8_t iwl_canal_nvm_g1(uint32_t i)
{
    static const uint8_t c[IWL_G1_NVM_CANAIS] = { 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14,
        36, 40, 44, 48, 52, 56, 60, 64, 100, 104, 108, 112, 116, 120, 124, 128, 132, 136, 140, 144, 149, 153, 157, 161, 165 };
    return i < IWL_G1_NVM_CANAIS ? c[i] : 0;
}

/* La NVM de la 7000 (iwm_parse_nvm_data): sección SW en palabras (versión 0, radio 1, SKU 2, MAC 3, canales desde
 * 0x20) y la HW con la MAC en la palabra 0x15, en bytes cambiados de dos en dos. false si falta algo. */
static inline bool iwl_g1_nvm_analisar(const uint8_t *hw, uint32_t nhw, const uint8_t *sw, uint32_t nsw, iwl_nvm_t *m, uint8_t mac[6])
{
    memset(m, 0, sizeof *m);
    if (nsw < 2u * (0x20u + IWL_G1_NVM_CANAIS) || nhw < 2u * 0x15u + 6u) return false;
    m->versao = iwl_le16(sw);
    uint16_t radio = iwl_le16(sw + 2);
    uint16_t sku = iwl_le16(sw + 4);
    m->n_mac = (uint8_t)iwl_le16(sw + 6);
    m->sku = sku & (IWL_SKU_24 | IWL_SKU_52 | IWL_SKU_11N | IWL_SKU_11AC | IWL_SKU_NO_MIMO);
    m->tx = (radio >> 8) & 0xfu;
    m->rx = (radio >> 12) & 0xfu;
    m->nperfil = IWL_G1_NVM_CANAIS;
    for (uint32_t i = 0; i < IWL_G1_NVM_CANAIS; i++) {
        m->perfil[i] = iwl_le16(sw + 2 * (0x20 + i));
        if (m->perfil[i] & IWL_CANAL_VALIDO) m->canais++;
    }
    const uint8_t *a = hw + 2 * 0x15;
    mac[0] = a[1]; mac[1] = a[0]; mac[2] = a[3]; mac[3] = a[2]; mac[4] = a[5]; mac[5] = a[4];
    return true;
}

static inline uint32_t iwl_g1_canais_busca(const iwl_nvm_t *m, uint8_t *out, uint32_t max)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < m->nperfil && i < IWL_G1_NVM_CANAIS && n < max; i++) {
        if (!(m->perfil[i] & IWL_CANAL_VALIDO)) continue;
        if (i >= 14 && !(m->sku & IWL_SKU_52)) continue;
        out[n++] = iwl_canal_nvm_g1(i);
    }
    return n;
}

/* La «base de datos» de la PHY: la imagen INIT la manda en CALIB_RES_NOTIF_PHY_DB (tipo, longitud, datos) y la
 * normal la quiere de vuelta en PHY_DB_CMD antes de PHY_CONFIGURATION (iwm_send_phy_db_data): CFG, CALIB_NCH, los
 * grupos PAPD y los TXP. Se guardan por tipo y grupo (el primer u16 de los datos en PAPD y TXP). */
#define IWL_G1_PHYDB_BYTES 24576u
#define IWL_G1_PHYDB_N     24u
#define IWL_G1_PHYDB_CFG   1
#define IWL_G1_PHYDB_NCH   2
#define IWL_G1_PHYDB_PAPD  4
#define IWL_G1_PHYDB_TXP   5
typedef struct { uint16_t tipo, grupo; uint32_t ini, tam; } iwl_phydb_ent_t;
typedef struct {
    uint8_t buf[IWL_G1_PHYDB_BYTES];
    iwl_phydb_ent_t e[IWL_G1_PHYDB_N];
    uint32_t n, usado, perdidas, invalidas;
} iwl_phydb_t;

static inline void iwl_phydb_limpar(iwl_phydb_t *p) { p->n = p->usado = p->perdidas = p->invalidas = 0; }

/* Guarda una notificación (d = cuerpo de CALIB_RES_NOTIF_PHY_DB). Una repetida del mismo tipo y grupo sustituye a
 * la anterior (el espacio viejo no se recupera: son pocas). false si no cabe o no se entiende. */
static inline bool iwl_phydb_guardar(iwl_phydb_t *p, const uint8_t *d, uint32_t n)
{
    if (n < 4) { p->invalidas++; return false; }
    uint16_t tipo = iwl_le16(d), tam = iwl_le16(d + 2);
    if ((uint32_t)tam + 4 > n || tipo == 0 || tipo == 3 || tipo > 5) { p->invalidas++; return false; }
    uint16_t grupo = 0;
    if (tipo == IWL_G1_PHYDB_PAPD || tipo == IWL_G1_PHYDB_TXP) {
        if (tam < 2) { p->invalidas++; return false; }
        grupo = iwl_le16(d + 4);
    }
    if (p->usado + tam > IWL_G1_PHYDB_BYTES) { p->perdidas++; return false; }
    uint32_t k = 0;
    while (k < p->n && !(p->e[k].tipo == tipo && p->e[k].grupo == grupo)) k++;
    if (k == p->n) {
        if (p->n >= IWL_G1_PHYDB_N) { p->perdidas++; return false; }
        p->n++;
    }
    memcpy(p->buf + p->usado, d + 4, tam);
    p->e[k].tipo = tipo; p->e[k].grupo = grupo; p->e[k].ini = p->usado; p->e[k].tam = tam;
    p->usado += tam;
    return true;
}

/* La entrada «k» en el orden de envío (CFG, NCH, PAPD por grupo, TXP por grupo); -1 si no hay más. */
static inline int iwl_phydb_ordem(const iwl_phydb_t *p, uint32_t k)
{
    static const uint16_t tipos[4] = { IWL_G1_PHYDB_CFG, IWL_G1_PHYDB_NCH, IWL_G1_PHYDB_PAPD, IWL_G1_PHYDB_TXP };
    uint32_t vistos = 0;
    for (int t = 0; t < 4; t++)
        for (uint16_t g = 0; g < 16; g++)
            for (uint32_t i = 0; i < p->n; i++)
                if (p->e[i].tipo == tipos[t] && p->e[i].grupo == g && p->e[i].tam) { if (vistos++ == k) return (int)i; }
    return -1;
}

static inline bool iwl_phydb_tem(const iwl_phydb_t *p, uint16_t tipo)
{
    for (uint32_t i = 0; i < p->n; i++) if (p->e[i].tipo == tipo) return true;
    return false;
}

/* PHY_CONFIGURATION (iwm_phy_cfg_cmd): la configuración de la PHY del firmware y los disparadores de calibración de
 * la imagen (flow, event; de DEF_CALIB). */
static inline uint32_t iwl_g1_phy_cfg_montar(uint8_t *b, const iwl_fw_t *f, uint32_t imagem)
{
    iwl_p32(b, f->phy_sku);
    iwl_p32(b + 4, f->calib_flow[imagem & 3]);
    iwl_p32(b + 8, f->calib_evento[imagem & 3]);
    return 12;
}

/* SF_CFG «INIT_OFF» (iwm_sf_config sin nodo): marcas 4096 y 8192 (MIMO2), retardos largos de 1 s y los tiempos por
 * omisión (envejecimiento 400, inactivo 160). */
static inline uint32_t iwl_g1_sf_init_off(uint8_t *b)
{
    memset(b, 0, 92);
    iwl_p32(b, 3);
    iwl_p32(b + 4, 4096); iwl_p32(b + 8, 8192);
    for (int i = 0; i < 10; i++) iwl_p32(b + 12 + 4 * i, 1000000);
    for (int i = 0; i < 5; i++) { iwl_p32(b + 52 + 8 * i, 400); iwl_p32(b + 56 + 8 * i, 160); }
    return 92;
}

/* ADD_STA (iwm_add_sta_cmd_v7, 44 bytes; 48 con station_type si el firmware tiene API_STA_TYPE). addr = 0: sin
 * dirección (la auxiliar). */
static inline uint32_t iwl_g1_sta_montar(uint8_t *b, bool modificar, uint8_t sta_id, uint8_t mac_id, const uint8_t *addr,
                                         uint32_t filas, uint16_t tid_desativado, bool tipo_sta, uint8_t tipo)
{
    memset(b, 0, 48);
    b[0] = modificar ? 1 : 0;
    iwl_p16(b + 2, tid_desativado);
    iwl_p32(b + 4, mac_id);                      /* mac_id_n_color: color 0 */
    if (addr && !modificar) memcpy(b + 8, addr, 6);
    b[16] = sta_id;
    if (modificar) b[17] = (1u << 7) | (1u << 1);   /* STA_MODIFY_QUEUES (bit 7) | TID_DISABLE_TX (bit 1); 3 y 4 son ADD/REMOVE_BA_TID */
    iwl_p32(b + 24, (3u << 26) | (3u << 28));    /* FAT_EN_MSK | MIMO_EN_MSK: 20 MHz, SISO */
    iwl_p32(b + 40, filas);
    if (tipo_sta) { b[35] = tipo; return 48; }   /* station_type en 35 (sleep_state_flags pasa a u8) */
    return 44;
}

/* SCD_QUEUE_CFG (iwm_scd_txq_cfg_cmd, 12 bytes): token, sta_id, tid, cola, enable, aggregate, fifo, ventana, ssn. */
static inline uint32_t iwl_g1_fila_montar(uint8_t *b, uint8_t sta, uint8_t tid, uint8_t fila, bool ativar, uint8_t fifo)
{
    memset(b, 0, 12);
    b[1] = sta; b[2] = tid; b[3] = fila; b[4] = ativar ? 1 : 0;
    if (ativar) { b[6] = fifo; b[7] = IWL_G1_FRAME_LIMIT; }
    return 12;
}

/* TIME_EVENT (iwm_time_event_cmd v2, 36 bytes) para «proteger» la asociación (iwm_protect_session): que el firmware
 * no se vaya del canal. */
static inline uint32_t iwl_g1_te_montar(uint8_t *b, uint32_t acao, uint32_t duracao_tu, uint32_t atraso_tu, uint32_t uid)
{
    memset(b, 0, 36);
    iwl_p32(b + 4, acao);
    iwl_p32(b + 8, acao == IWL_ACAO_REMOVE ? uid : 0);   /* ADD: id = TE_BSS_STA_AGGRESSIVE_ASSOC (0); REMOVE: el uid */
    iwl_p32(b + 16, atraso_tu);
    iwl_p32(b + 24, 1);
    iwl_p32(b + 28, duracao_tu);
    b[32] = 1;                                   /* repeat */
    iwl_p16(b + 34, (1u << 0) | (1u << 1) | (1u << 11));   /* avisos de inicio y fin, empezar ya */
    return 36;
}

/* TIME_QUOTA v1 (48 bytes): todo el tiempo (128) para el binding 0 (iwm_update_quotas con una sola interfaz); sin
 * «ativa», los cuatro inválidos (como iwm al desasociarse). */
static inline uint32_t iwl_g1_quota_montar(uint8_t *b, bool ativa)
{
    memset(b, 0, 48);
    for (int i = 0; i < 4; i++) iwl_p32(b + 12 * i, 0xffffffffu);
    if (ativa) { iwl_p32(b, 0); iwl_p32(b + 4, 128u); }
    return 48;
}

/* rate_n_flags (formato 1) con la antena A: CCK 1 Mb/s (PLCP 10, bit 9) u OFDM 6 Mb/s (13). */
static inline uint32_t iwl_g1_taxa(bool cck, uint8_t plcp) { return (1u << 14) | (cck ? (1u << 9) : 0u) | plcp; }

/* Búsqueda LMAC (iwm_lmac_scan, SCAN_OFFLOAD_REQUEST): cabecera de 764 bytes, la lista de canales con el tamaño que
 * dice el firmware (N_SCAN_CHANNELS) y la solicitud de sondeo v1 (528). Pasiva: no sale nada al aire. */
#define IWL_G1_SCAN_CAB 764u
#define IWL_G1_PREQ_V1  528u
static inline uint32_t iwl_g1_busca_tam(uint32_t n_fw) { return IWL_G1_SCAN_CAB + 12u * n_fw + IWL_G1_PREQ_V1; }
static inline uint32_t iwl_g1_busca_montar(uint8_t *c, const uint8_t *canais, uint32_t nc, uint32_t n_fw, bool banda5,
                                           const uint8_t mac[6], uint8_t rx_ant)
{
    uint32_t tam = iwl_g1_busca_tam(n_fw);
    memset(c, 0, tam);
    c[5] = 10; c[6] = 110; c[7] = 44; c[8] = 90;     /* dwell activo, pasivo, fragmentado, extendido */
    iwl_p16(c + 10, (uint16_t)(((uint32_t)rx_ant << 1) | ((uint32_t)rx_ant << 7) | ((uint32_t)rx_ant << 4) | 1u));
    iwl_p32(c + 12, (1u << 0) | (1u << 1) | (1u << 3) | (1u << 7));   /* PASS_ALL, PASSIVE, ITER_COMPLETE, EXTENDED_DWELL */
    iwl_p32(c + 24, 1u | (banda5 ? 0u : 0u));     /* PHY_BAND_24 (1); PHY_BAND_5 vale 0 */
    iwl_p32(c + 28, (1u << 2) | (1u << 6));       /* ACCEPT_GRP | IN_BEACON */
    for (int k = 0; k < 2; k++) {                  /* tx_cmd[2]: 2,4 GHz (CCK 1 Mb/s) y 5 GHz (6 Mb/s), estación auxiliar */
        uint8_t *t = c + 32 + 12 * k;
        iwl_p32(t, (1u << 13) | (1u << 12));
        iwl_p32(t + 4, k == 0 ? iwl_g1_taxa(true, 10) : iwl_g1_taxa(false, 13));
        t[8] = IWL_G1_STA_AUX;
    }
    iwl_p32(c + 736, 2);                           /* SCAN_PRIORITY_HIGH */
    iwl_p32(c + 740, 1);                           /* iter_num */
    c[748 + 2] = 1; c[748 + 3] = 1;                /* schedule[0]: 1 iteración */
    iwl_p16(c + 756 + 2, 1); iwl_p16(c + 760 + 2, 1);   /* channel_opt: sin EBS */
    uint32_t n = 0;
    for (uint32_t i = 0; i < nc && n < n_fw; i++) {
        if (!canais[i]) continue;
        uint8_t *e = c + IWL_G1_SCAN_CAB + 12 * n;
        iwl_p32(e, 1u << 28);                      /* UNIFIED_SCAN_CHANNEL_PARTIAL */
        iwl_p16(e + 4, canais[i]);
        iwl_p16(e + 6, 1);
        n++;
    }
    c[4] = (uint8_t)n;
    uint8_t *p = c + IWL_G1_SCAN_CAB + 12 * n_fw;  /* iwm_scan_probe_req_v1: segmentos (offset, len) y buf[512] */
    uint8_t *f = p + 16;
    f[0] = 0x40; memset(f + 4, 0xff, 6); memcpy(f + 10, mac, 6); memset(f + 16, 0xff, 6);
    iwl_p16(p + 2, 26);
    for (int k = 0; k < 3; k++) iwl_p16(p + 4 + 4 * k, 26);
    return tam;
}

/* TX_CMD de la familia 7000 (iwm_tx_cmd, 56 bytes tras la cabecera corta de 4) con la cabecera 802.11 y el relleno a
 * 4. Tasa fija siempre (sin LQ_CMD): gestión, EAPOL y multidifusión a 1 Mb/s CCK en 2,4 GHz y 6 Mb/s en 5; datos a
 * 12 Mb/s OFDM. Nada se
 * cifra en la tarjeta (CCMP por software en wifi.c). «scratch» = dirección física del área de trabajo (dentro de
 * la propia orden, como iwm). Devuelve los bytes de la orden. */
#define IWL_G1_TXC 60u
/* D612 (745 G3, 2026-12-07): LQ_CMD de la 7000 (iwl_lq_cmd de fw-api-rs.h, 88 bytes). En esta familia la escala de
 * tasas la lleva el driver (rs.c de iwlmvm); aquí una tabla fija de reintentos, de la más rápida a la más lenta, que el
 * firmware recorre en cada trama de datos (TX_CMD_FLG_STA_RATE): HT SISO por la antena A, MCS 7 a 0 (dos intentos cada
 * una), o, sin HT, las OFDM de 54 a 12 Mb/s. Sin agregación (no hay Block Ack). */
/* D612 (2026-12-08): rate_n_flags (formato 1 de la familia 7000) al índice de tasa de wifi_n.h (0-11: 1, 2, 5,5, 11,
 * 6, 9, 12, 18, 24, 36, 48, 54 Mb/s; 12-19: MCS 0-7 = WN_TAXA_MCS0..7). 0xFF si no se sabe (MIMO, 40 MHz o nada). Los
 * PLCP son los de iwl-rs.h (IWL_RATE_*M_PLCP). Para «wifi estado» y el registro: antes salía «1 Mb/s» y «MCS -12». */
static inline uint8_t iwl_g1_taxa_indice(uint32_t r)
{
    static const uint8_t ofdm[8] = { 13, 15, 5, 7, 9, 11, 1, 3 };   /* 6, 9, 12, 18, 24, 36, 48, 54 Mb/s */
    uint8_t p = (uint8_t)r;
    if (!r) return 0xFF;
    if (r & (1u << 8)) return ((r & 0x3fu) <= 7u && !(r & (3u << 11))) ? (uint8_t)(12u + (r & 7u)) : 0xFF;
    if (r & (1u << 9)) return p == 10 ? 0 : p == 20 ? 1 : p == 55 ? 2 : p == 110 ? 3 : 0xFF;
    for (uint8_t i = 0; i < 8; i++) if (p == ofdm[i]) return (uint8_t)(4u + i);
    return 0xFF;
}

/* La tasa con la que salió una trama de datos: con la tabla (LQ), la entrada en la que se quedó tras «falhas» intentos
 * fallidos (si empezó en la primera; el firmware avanza una entrada por intento); sin tabla, la inicial. */
static inline uint32_t iwl_g1_taxa_final(uint32_t inicial, uint8_t falhas, const uint32_t *lq, bool com_lq)
{
    if (!com_lq || inicial != lq[0]) return inicial;
    return lq[falhas < 16 ? falhas : 15];
}

#define IWL_G1_LQ_CMD      IWL_ID(0, 0x4e)
#define IWL_G1_LQ_TAM      88u
#define IWL_G1_TX_STA_RATE (1u << 4)
static inline uint32_t iwl_g1_lq_montar(uint8_t *b, uint8_t sta, bool ht)
{
    static const uint8_t ofdm[8] = { 3, 1, 11, 9, 7, 5, 5, 5 };   /* 54, 48, 36, 24, 18, 12 Mb/s (PLCP) */
    memset(b, 0, IWL_G1_LQ_TAM);
    b[0] = sta;
    b[6] = 1;                                      /* single_stream_ant_msk: ANT_A */
    b[7] = 3;                                      /* dual_stream_ant_msk: ANT_AB */
    iwl_p16(b + 12, 4000);                         /* agg_time_limit (LINK_QUAL_AGG_TIME_LIMIT_DEF) */
    b[14] = 3;                                     /* agg_disable_start_th */
    b[15] = 63;                                    /* agg_frame_cnt_limit */
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t r = ht ? ((1u << 14) | (1u << 8) | (7u - i / 2u)) : iwl_g1_taxa(false, ofdm[i / 2u]);
        iwl_p32(b + 20 + 4 * i, r);
    }
    return IWL_G1_LQ_TAM;
}

static inline uint32_t iwl_g1_tx_montar_lq(uint8_t *b, uint8_t idx, uint8_t qid, const uint8_t *q, uint32_t n, bool gestao,
                                           bool eapol, uint8_t canal, uint32_t *hdrlen, uint32_t scratch, bool lq)
{
    uint32_t h = iwl_cab80211(q);
    uint32_t pad = (h & 3) ? 4 - (h & 3) : 0;
    memset(b, 0, IWL_G1_TXC + h + pad);
    b[0] = IWL_TX_CMD; b[1] = 0; b[2] = idx; b[3] = qid;
    uint8_t *t = b + 4;
    bool multi = (q[4] & 1) != 0;
    bool dados = (q[0] & 0x0c) == 0x08;
    uint32_t fl = (1u << 12) | (1u << 13);        /* BT_DIS, SEQ_CTL (sin QoS) */
    if (!multi) fl |= 1u << 3;                     /* ACK */
    if (pad) { fl |= 1u << 20; iwl_p16(t + 2, 1u << 13); }   /* MH_PAD y OFFLD_PAD */
    iwl_p16(t, (uint16_t)n);
    iwl_p32(t + 4, fl);
    uint32_t rate;
    bool pela_lq = lq && !(gestao || eapol || !dados || multi);
    if (gestao || eapol || !dados || multi) rate = canal <= 14 ? iwl_g1_taxa(true, 10) : iwl_g1_taxa(false, 13);
    else rate = iwl_g1_taxa(false, 5);
    if (pela_lq) { fl |= IWL_G1_TX_STA_RATE; iwl_p32(t + 4, fl); rate = 0; }   /* la tabla de la estación (LQ_CMD), desde la 0 */
    iwl_p32(t + 12, rate);
    t[16] = IWL_G1_STA_AP;
    iwl_p32(t + 40, 0xffffffffu);                  /* life_time infinito */
    iwl_p32(t + 44, scratch);
    t[49] = 3;                                     /* rts_retry_limit */
    t[50] = (gestao || !dados) ? 3 : pela_lq ? 15 : 7;   /* data_retry_limit (con la tabla, toda: IWL_DEFAULT_TX_RETRY) */
    t[51] = dados ? 0 : 8;                         /* TID: no QoS (0) o gestión (8) */
    if (!dados) iwl_p16(t + 52, (q[0] & 0xf0) == 0x00 || (q[0] & 0xf0) == 0x20 ? 3 : 2);   /* pm_frame_timeout */
    memcpy(b + IWL_G1_TXC, q, h);
    *hdrlen = h;
    return IWL_G1_TXC + h + pad;
}

static inline uint32_t iwl_g1_tx_montar(uint8_t *b, uint8_t idx, uint8_t qid, const uint8_t *q, uint32_t n, bool gestao,
                                        bool eapol, uint8_t canal, uint32_t *hdrlen, uint32_t scratch)
{
    return iwl_g1_tx_montar_lq(b, idx, qid, q, n, gestao, eapol, canal, hdrlen, scratch, false);
}

/* REPLY_RX_PHY (iwm_rx_phy_info, 68 bytes): canal, hora del dispositivo y la energía de las antenas A, B y C. */
typedef struct { uint8_t canal; int dbm; uint32_t gp2, taxa; bool valida; } iwl_g1_phy_t;   /* taxa: rate_n_flags de la trama */
static inline bool iwl_g1_phy_ler(const uint8_t *d, uint32_t n, iwl_g1_phy_t *ph)
{
    if (n < 68 || d[1] > 20) { ph->valida = false; return false; }
    ph->gp2 = iwl_le32(d + 4);
    ph->canal = (uint8_t)iwl_le16(d + 22);
    uint32_t e = iwl_le32(d + 24 + 4);
    int a = (e & 0xff) ? -(int)(e & 0xff) : -256, bb = ((e >> 8) & 0xff) ? -(int)((e >> 8) & 0xff) : -256,
        cc = ((e >> 16) & 0xff) ? -(int)((e >> 16) & 0xff) : -256;
    ph->dbm = a > bb ? a : bb;
    if (cc > ph->dbm) ph->dbm = cc;
    ph->taxa = iwl_le32(d + 56);   /* iwl_rx_phy_info.rate_n_flags (D612: la tasa con la que llegó, para «wifi estado») */
    ph->valida = true;
    return true;
}

/* REPLY_RX_MPDU de la 7000 (iwm_rx_mpdu): byte_count, reservado, la trama y el estado de RX (u32) detrás. Devuelve la
 * longitud de la trama (que empieza en d + 4) o 0 si se descarta (corta, CRC o desbordamiento). */
static inline uint32_t iwl_g1_mpdu_ler(const uint8_t *d, uint32_t n)
{
    if (n < 4) return 0;
    uint32_t len = iwl_le16(d);
    if (len < 24 || len + 8 > n) return 0;
    uint32_t st = iwl_le32(d + 4 + len);
    if (!(st & IWL_MPDU_CRC_OK) || !(st & IWL_MPDU_OVR_OK)) return 0;
    return len;
}

/* Estado de una respuesta de TX (iwm_tx_resp, 40 bytes; el estado en 36). 0xffff si es corta. */
static inline uint16_t iwl_g1_tx_estado(const uint8_t *d, uint32_t n) { return n >= 40 ? iwl_le16(d + 36) : 0xffffu; }

/* MAC_CONTEXT de la 7000: la misma estructura (148 bytes) con el EDCA en los FIFO de la familia (BK 0, BE 1, VI 2,
 * VO 3: iwm_ac_to_tx_fifo) y los recíprocos del intervalo de balizas y de DTIM (iwm_mac_ctxt_cmd_fill_sta). */
static inline uint32_t iwl_g1_reciproco(uint32_t v) { return v ? 0xffffffffu / v : 0; }
static inline uint32_t iwl_g1_mac_montar(uint8_t *b, uint32_t acao, const uint8_t mac[6], const uint8_t bssid[6], uint8_t canal,
                                         bool assoc, uint16_t aid, uint16_t intervalo, bool pre_curto, bool slot_curto,
                                         const iwl_dtim_t *dt)
{
    uint32_t n = iwl_mac_montar(b, acao, mac, bssid, canal, assoc, aid, intervalo, pre_curto, slot_curto, dt);
    if (acao == IWL_ACAO_REMOVE) return n;
    static const uint8_t ac[4][4] = { { 7, 4, 10, 0 }, { 3, 4, 10, 0 }, { 2, 3, 4, 94 }, { 2, 2, 3, 47 } };   /* BK, BE, VI, VO */
    memset(b + 60, 0, 40);
    for (int i = 0; i < 4; i++) {
        uint8_t *q = b + 60 + 8 * i;
        iwl_p16(q, (uint16_t)((1u << ac[i][1]) - 1));
        iwl_p16(q + 2, (uint16_t)((1u << ac[i][2]) - 1));
        q[4] = ac[i][0];
        q[5] = (uint8_t)(1u << i);
        iwl_p16(q + 6, (uint16_t)(ac[i][3] * 32));
    }
    if (iwl_le32(b + 100)) {   /* asociada: los recíprocos */
        iwl_p32(b + 120, iwl_g1_reciproco(iwl_le32(b + 116)));
        iwl_p32(b + 128, iwl_g1_reciproco(iwl_le32(b + 124)));
    }
    return n;
}

#endif
