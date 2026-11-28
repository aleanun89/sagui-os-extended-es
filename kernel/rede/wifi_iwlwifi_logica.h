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
#define IWL_CSR_INT_MASK       0x00c   /* SIEMPRE 0 aqui: se sondea, no se piden interrupciones */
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
    if (pid == 0x2723) { *motivo = "AX200 (firmware cc-a0): todavia no"; return -1; }
    *motivo = "esta Intel no es AX201 ni AX210: todavia no";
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
#define IWL_TLV_SEC_RT         19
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
    bool     api_nvm_v4, capa_lar;
    uint32_t api[4], capa[4];    /* fase B: los bits de API_CHANGES_SET y ENABLED_CAPABILITIES (128 de cada) */
    uint32_t umac_err, lmac_err; /* tablas de error en la SRAM (para el diagnostico) */
    uint32_t n_tlv, n_ignorados;
} iwl_fw_t;

static inline uint32_t iwl_le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static inline uint16_t iwl_le16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static inline void iwl_p16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static inline void iwl_p32(uint8_t *p, uint32_t v) { for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i)); }
static inline void iwl_p64(uint8_t *p, uint64_t v) { for (int i = 0; i < 8; i++) p[i] = (uint8_t)(v >> (8 * i)); }

/* Cuenta secciones desde «ini» hasta un separador o el final (iwx_get_num_sections). */
static inline uint32_t iwl_contar_secoes(const iwl_fw_t *f, uint32_t ini)
{
    uint32_t n = 0;
    while (ini < f->nsec && f->sec[ini].devoff != IWL_SEP_CPU1_CPU2 && f->sec[ini].devoff != IWL_SEP_PAGING) { ini++; n++; }
    return n;
}

/* Lee el fichero .ucode. 0 = bien; -1 = mal (y *erro dice que). Los TLV desconocidos se saltan (como Linux):
 * solo se usan las secciones de tiempo de ejecucion (SEC_RT), el IML y las versiones de los comandos. */
static inline int iwl_fw_analisar(const uint8_t *d, uint32_t n, iwl_fw_t *f, const char **erro)
{
    memset(f, 0, sizeof *f);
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
            for (uint32_t k = 0; k + 4 <= tam; k += 4) {
                uint8_t cmd = v[k], grp = v[k + 1], nv = v[k + 3];
                if (grp == 0 && cmd == 1) f->alive_ver = nv;
                if (grp == 0xc && cmd == 2) f->nvm_info_ver = nv;
                if ((grp == 0 || grp == 1) && cmd == 0xc8) { f->mcc_cmd_ver = v[k + 2]; f->mcc_notif_ver = nv; }
                if (grp == 5 && cmd == 0x08) f->rlc_ver = v[k + 2];
                if ((grp == 0 || grp == 1) && cmd == 0x08) f->phy_ver = v[k + 2];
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
    if (!f->nsec) { *erro = "sin secciones SEC_RT"; return -1; }
    f->n_lmac = iwl_contar_secoes(f, 0);
    f->n_umac = iwl_contar_secoes(f, f->n_lmac + 1);
    f->n_paging = iwl_contar_secoes(f, f->n_lmac + f->n_umac + 2);
    if (!f->n_lmac || !f->n_umac) { *erro = "faltan las secciones LMAC o UMAC (o el separador)"; return -1; }
    if (f->n_lmac > IWL_MAX_DRAM || f->n_umac > IWL_MAX_DRAM || f->n_paging > IWL_MAX_DRAM) { *erro = "mas secciones de las que caben en el context info"; return -1; }
    for (uint32_t i = 0; i < f->nsec; i++)
        if (f->sec[i].devoff != IWL_SEP_CPU1_CPU2 && f->sec[i].devoff != IWL_SEP_PAGING && !f->sec[i].tam) { *erro = "seccion vacia"; return -1; }
    return 0;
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

static inline uint8_t iwl_banda(uint8_t canal) { return canal <= 14 ? 1 : 0; }   /* PHY_BAND_24 = 1, PHY_BAND_5 = 0 */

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
    if (!rlc_v2) iwl_p32(b + o + 4, ((uint32_t)rx_ant << 1) | (1u << 10) | (1u << 12));
    return uhb ? 32u : 28u;
}

static inline uint32_t iwl_rlc_montar(uint8_t *b, uint8_t rx_ant)
{
    memset(b, 0, 32);
    iwl_p32(b + 4, ((uint32_t)rx_ant << 1) | (1u << 10) | (1u << 12));   /* phy 0; válidas, 1 estática, 1 dinámica */
    return 32;
}

/* MAC_CONTEXT (iwx_mac_ctxt_cmd): estación BSS, nuestra MAC y el BSSID; las colas EDCA por omisión de 802.11
 * (sin QoS: las tramas que manda wifi.c no lo son). Con «assoc» lleva el AID y el intervalo de balizas. 148 bytes. */
static inline uint32_t iwl_mac_montar(uint8_t *b, uint32_t acao, const uint8_t mac[6], const uint8_t bssid[6], uint8_t canal,
                                      bool assoc, uint16_t aid, uint16_t intervalo, bool pre_curto, bool slot_curto)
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
    iwl_p32(b + 100, assoc ? 1 : 0);       /* sta.is_assoc */
    iwl_p32(b + 116, intervalo);           /* sta.bi */
    iwl_p32(b + 124, intervalo);           /* sta.dtim_interval (DTIM 1 si no se sabe) */
    iwl_p32(b + 132, 10);                  /* listen_interval */
    iwl_p32(b + 136, assoc ? (uint32_t)(aid & 0x3fff) : 0);
    return 148;
}

static inline uint32_t iwl_binding_montar(uint8_t *b, uint32_t acao, uint32_t lmac)
{
    memset(b, 0, 28);
    iwl_p32(b + 4, acao);
    iwl_p32(b + 8, 0);                     /* MAC 0 */
    iwl_p32(b + 12, 0xffffffffu);
    iwl_p32(b + 16, 0xffffffffu);
    iwl_p32(b + 20, 0);                    /* PHY 0 */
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

/* TLC (v4): la tasa la elige el firmware. ht: MCS de «mcs» (máscara de 0-7) a 20 MHz; si no, las legadas de la
 * banda (índices de la serie 11g: 1, 2, 5,5, 11, 6 ... 54). */
static inline uint32_t iwl_tlc_montar(uint8_t *b, bool ht, uint8_t mcs, uint8_t canal)
{
    memset(b, 0, 28);
    b[0] = 0;                              /* sta_id */
    b[4] = 0;                              /* 20 MHz */
    b[5] = ht ? 1 : 0;                     /* NON_HT / HT */
    b[6] = 1;                              /* cadena A */
    iwl_p16(b + 10, canal <= 14 ? 0x0fffu : 0x0ff0u);
    if (ht) iwl_p16(b + 12, mcs ? mcs : 0xff);
    iwl_p16(b + 24, ht ? 3839 : 2346);
    return 28;
}

/* Longitud de la cabecera 802.11 (gestión 24; datos 24 + 2 con QoS + 6 con cuatro direcciones). */
static inline uint32_t iwl_cab80211(const uint8_t *q)
{
    uint32_t h = 24;
    if ((q[0] & 0x0c) == 0x08) { if (q[0] & 0x80) h += 2; if ((q[1] & 3) == 3) h += 6; }
    return h;
}

/* La orden TX (cabecera estrecha + iwx_tx_cmd_gen2 + cabecera 802.11 + relleno) en «b»; devuelve sus bytes. Las de
 * gestión a la tasa más baja de la banda (CCK 1 Mb/s o OFDM 6 Mb/s, antena A, formato v2 de rate_n_flags);
 * los datos, a la tasa del firmware. Nada se cifra en la tarjeta (CCMP por software en wifi.c). */
static inline uint32_t iwl_tx_montar(uint8_t *b, uint8_t idx, const uint8_t *q, uint32_t n, bool gestao, bool eapol, uint8_t canal,
                                     uint32_t *hdrlen)
{
    uint32_t h = iwl_cab80211(q);
    uint32_t pad = (h & 3) ? 4 - (h & 3) : 0;
    memset(b, 0, IWL_TXC_CAB + h + pad);
    b[0] = IWL_TX_CMD; b[1] = 0; b[2] = idx; b[3] = (uint8_t)IWL_TXQ_DADOS;
    iwl_p16(b + 4, (uint16_t)n);
    iwl_p16(b + 6, (uint16_t)(((h / 2) & 0x1f) << 8 | (pad ? (1u << 13) : 0)));
    uint32_t f = IWL_TX_ENCRYPT_DIS | (gestao ? IWL_TX_RATE_CMD : 0) | (eapol ? IWL_TX_HIGH_PRI : 0);
    iwl_p32(b + 8, f);
    if (gestao) iwl_p32(b + 20, (1u << 14) | (canal <= 14 ? 0u : (1u << 8)));   /* ANT_A; CCK idx 0 o OFDM idx 0 */
    memcpy(b + IWL_TXC_CAB, q, h);
    *hdrlen = h;
    return IWL_TXC_CAB + h + pad;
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

/* Entrada de la tabla de bytes (22000): palabras de 4 bytes y los trozos de 64 del TFD a leer (0 = uno). */
static inline uint16_t iwl_bc_ent(uint32_t n, uint32_t ntbs)
{
    uint32_t lleno = 2 + 10 * ntbs;
    uint32_t trozos = (lleno + 63) / 64 - 1;
    return (uint16_t)(((n + 3) / 4) | (trozos << 12));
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

#endif
