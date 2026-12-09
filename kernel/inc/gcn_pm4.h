// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_pm4.h - paquetes PM4 del anillo GFX de GCN 1.2 (gfx8) y la carga directa del microcódigo del CP y del RLC
 * (D618, v8.5.9r3c). Lógica pura: se escribe en un búfer de palabras y los registros se tocan por funciones que da
 * quien llama (el driver, o un CP simulado en tests/gcn3d_unidad.c, h616).
 *
 * Los números son los de amdgpu (MIT/X11 de AMD): vid.h (PACKET3, códigos y campos), gfx_8_0_d.h y
 * gfx_8_0_sh_mask.h (registros, en palabras), gfx_8_0_enum.h (eventos y primitivas), Linux 4.13 gfx_v8_0.c
 * (gfx_v8_0_cp_gfx_load_microcode, gfx_v8_0_rlc_load_microcode, gfx_v8_0_cp_gfx_resume, gfx_v8_0_cp_gfx_start,
 * gfx_v8_0_ring_test_ring, gfx_v8_0_ring_emit_fence_gfx). Código propio. */
#ifndef SAGUI_GCN_PM4_H
#define SAGUI_GCN_PM4_H

#ifdef R600_ANFITRION
#include <stdbool.h>
#include <stdint.h>
#else
#include "tipos.h"
#endif
#include "gcn_sdma.h"   /* gcn_fw_t */

/* Cabeceras: tipo 3, código en 15:8, número de palabras del cuerpo menos 1 en 29:16. */
#define GCN_PM4_TIPO3          (3u << 30)
#define GCN_PM4(op, n)         (GCN_PM4_TIPO3 | (((uint32_t)(op) & 0xFFu) << 8) | (((uint32_t)(n) & 0x3FFFu) << 16))
#define GCN_PM4_NOP_1          0xFFFF1000u     /* PACKET3(NOP, 0x3FFF): una palabra de relleno (ring->funcs->nop) */

#define GCN_PM4_NOP              0x10u
#define GCN_PM4_SET_BASE         0x11u
#define GCN_PM4_CLEAR_STATE      0x12u
#define GCN_PM4_CONTEXT_CONTROL  0x28u
#define GCN_PM4_DRAW_INDEX_2     0x27u   /* D640: con índices en la memoria */
#define GCN_PM4_INDEX_TYPE       0x2Au
#define GCN_PM4_DRAW_INDEX_AUTO  0x2Du
#define GCN_PM4_NUM_INSTANCES    0x2Fu
#define GCN_PM4_WRITE_DATA       0x37u
#define GCN_PM4_EVENT_WRITE      0x46u
#define GCN_PM4_EVENT_WRITE_EOP  0x47u
#define GCN_PM4_PREAMBLE_CNTL    0x4Au
#define GCN_PM4_SET_CONTEXT_REG  0x69u
#define GCN_PM4_SET_SH_REG       0x76u
#define GCN_PM4_SET_UCONFIG_REG  0x79u
#define GCN_PM4_COPY_DATA        0x40u   /* D629, cuarta prueba */

/* Rangos de registros (en palabras) de cada SET_*_REG. */
#define GCN_REG_CONTEXTO_INI   0xA000u
#define GCN_REG_CONTEXTO_FIM   0xA400u
#define GCN_REG_SH_INI         0x2C00u
#define GCN_REG_SH_FIM         0x3000u
#define GCN_REG_UCONFIG_INI    0xC000u
#define GCN_REG_UCONFIG_FIM    0xC400u

/* Eventos (gfx_8_0_enum.h VGT_EVENT_TYPE) y primitivas. */
#define GCN_EV_VS_PARTIAL_FLUSH          0x0Fu
#define GCN_EV_PS_PARTIAL_FLUSH          0x10u
#define GCN_EV_CACHE_FLUSH_AND_INV_TS    0x14u
#define GCN_EV_PIPELINESTAT_START        0x19u   /* D634 */
#define GCN_EV_SAMPLE_PIPELINESTAT       0x1Eu   /* D634: con EVENT_INDEX 2 y una dirección */
#define GCN_PRIM_TRIANGULOS              0x04u   /* DI_PT_TRILIST */
#define GCN_PRIM_RETANGULOS              0x11u   /* DI_PT_RECTLIST */
#define GCN_PRIM_ABANICO                 0x05u   /* DI_PT_TRIFAN (D640) */
#define GCN_PRIM_TIRA                    0x06u   /* DI_PT_TRISTRIP */
#define GCN_DI_AUTO_INDEX                0x02u   /* DI_SRC_SEL_AUTO_INDEX */

/* Registros (en palabras; por MMIO se multiplican por 4). */
#define GCN_mmGRBM_STATUS          0x2004u
#define GCN_mmGRBM_STATUS2         0x2002u
#define GCN_mmCP_DEVICE_ID         0x304Bu
#define GCN_mmCP_ENDIAN_SWAP       0x3050u
#define GCN_mmCP_MAX_CONTEXT       0x30AEu
#define GCN_mmCP_ME_CNTL           0x21B6u
#define GCN_mmCP_RB0_RPTR          0x21C0u
#define GCN_mmCP_RB_WPTR_DELAY     0x21C1u
#define GCN_mmCP_STAT              0x21A0u
#define GCN_mmGB_ADDR_CONFIG       0x263Eu
#define GCN_mmCP_RB0_BASE          0x3040u
#define GCN_mmCP_RB0_CNTL          0x3041u
#define GCN_mmCP_RB0_RPTR_ADDR     0x3043u
#define GCN_mmCP_RB0_RPTR_ADDR_HI  0x3044u
#define GCN_mmCP_RB0_WPTR          0x3045u
#define GCN_mmCP_RB_VMID           0x3051u
#define GCN_mmCP_RB_DOORBELL_CTRL  0x3059u
#define GCN_mmCP_INT_CNTL_RING0    0x306Au
#define GCN_mmCP_RB0_BASE_HI       0x30B1u
#define GCN_mmSCRATCH_REG0         0xC040u
#define GCN_mmSCRATCH_REG1         0xC041u   /* D629, cuarta prueba: WRITE_DATA del ME */
#define GCN_mmSCRATCH_REG2         0xC042u   /* D629, cuarta prueba: WRITE_DATA del PFP */
#define GCN_mmRLC_SAFE_MODE        0xEC05u   /* D629: CMD bit 0, MESSAGE bits 4:1 (iceland_enter_rlc_safe_mode) */
#define GCN_mmRLC_RELOGIO_LSB      0xEC24u   /* RLC_GPU_CLOCK_COUNT_LSB */
#define GCN_mmRLC_RELOGIO_MSB      0xEC25u
#define GCN_mmRLC_CAPTURAR_RELOGIO 0xEC26u   /* RLC_CAPTURE_GPU_CLOCK_COUNT */
#define GCN_RLC_SEGURO_CMD         0x00000001u
#define GCN_mmRLC_CNTL             0xEC00u
#define GCN_mmRLC_STAT             0xEC04u
#define GCN_mmRLC_PG_CNTL          0xEC43u   /* revisión: el encendido del RLC como gfx_v8_0_rlc_resume */
#define GCN_mmRLC_CGCG_CGLS_CTRL   0xEC49u
#define GCN_mmGRBM_SOFT_RESET      0x2008u
#define GCN_RLC_CGCG_CGLS         0x00000003u   /* CGCG_EN | CGLS_EN */
#define GCN_GRBM_REINICIO_RLC     0x00000004u   /* GRBM_SOFT_RESET.SOFT_RESET_RLC */
#define GCN_mmCP_PFP_UCODE_ADDR    0xF814u
#define GCN_mmCP_PFP_UCODE_DATA    0xF815u
#define GCN_mmCP_ME_RAM_WADDR      0xF816u
#define GCN_mmCP_ME_RAM_DATA       0xF817u
#define GCN_mmCP_CE_UCODE_ADDR     0xF818u
#define GCN_mmCP_CE_UCODE_DATA     0xF819u
#define GCN_mmRLC_GPM_UCODE_ADDR   0xF83Cu
#define GCN_mmRLC_GPM_UCODE_DATA   0xF83Du
#define GCN_mmPA_SC_RASTER_CONFIG  0xA0D4u
/* D625 (lo que Linux hace antes de arrancar el CP de Carrizo y lo que se lee para el diagnóstico; gfx_8_0_d.h y
 * gmc_8_1_d.h de Linux 6.6). */
#define GCN_mmRLC_CGTT_MGCG_OVERRIDE  0xEC48u
#define GCN_mmCP_RB_WPTR_POLL_CNTL    0x21C2u
#define GCN_mmCP_RB_WPTR_POLL_ADDR_LO 0x3046u
#define GCN_mmCP_RB_WPTR_POLL_ADDR_HI 0x3047u
#define GCN_mmGMCON_DEBUG             0x0D5Fu
#define GCN_mmCP_STALLED_STAT3        0x219Cu
#define GCN_mmCP_STALLED_STAT1        0x219Du
#define GCN_mmCP_STALLED_STAT2        0x219Eu
#define GCN_mmCP_BUSY_STAT            0x219Fu
#define GCN_mmCP_ME_HEADER_DUMP       0x21A1u
#define GCN_mmCP_PFP_HEADER_DUMP      0x21A2u
#define GCN_mmCP_CE_HEADER_DUMP       0x21A4u
#define GCN_mmCP_CPF_STATUS           0x2087u
#define GCN_mmCP_CPF_BUSY_STAT        0x2088u
#define GCN_mmCP_CPF_STALLED_STAT1    0x2089u
/* D629 (lo que se lee y se escribe tras la segunda prueba en el 745 G3; gfx_8_0_d.h, gmc_8_1_d.h, oss_3_0_d.h y
 * dce_11_0_d.h de Linux 6.6). */
#define GCN_mmCP_CSF_STAT             0x21B4u   /* BUFFER_SLOTS_ALLOCATED 3:0, BUFFER_REQUEST_COUNT 16:8 */
#define GCN_mmCP_CNTX_STAT            0x21B8u
#define GCN_mmCP_ROQ_THRESHOLDS       0x21BCu
#define GCN_mmCP_MEQ_THRESHOLDS       0x21D9u
#define GCN_mmCP_ROQ_AVAIL            0x21DAu   /* ROQ_CNT_RING 10:0, ROQ_CNT_IB1 26:16 */
#define GCN_mmCP_STQ_AVAIL            0x21DBu
#define GCN_mmCP_MEQ_AVAIL            0x21DDu
#define GCN_mmCP_ROQ_RB_STAT          0x21E0u   /* RPTR 9:0, WPTR 25:16 */
#define GCN_mmCP_MEQ_STAT             0x21E5u
#define GCN_mmCP_CE_ROQ_RB_STAT       0x21E8u
#define GCN_mmCP_MEC_CNTL             0x208Du
#define GCN_mmCP_CPC_STATUS           0x2084u
#define GCN_mmCP_PWR_CNTL             0x3078u
#define GCN_mmCP_MEM_SLP_CNTL         0x3079u
#define GCN_mmRLC_GPM_STAT            0xEC40u   /* GFX_POWER_STATUS 1, GFX_CLOCK_STATUS 2 */
#define GCN_mmGRBM_CNTL               0x2000u
#define GCN_mmGRBM_GFX_INDEX          0xC200u
#define GCN_mmHDP_ADDR_CONFIG         0x0BD2u
#define GCN_mmDMIF_ADDR_CALC          0x0303u
#define GCN_mmCB_HW_CONTROL_3         0x2683u
#define GCN_mmDB_DEBUG2               0x260Du
#define GCN_mmGB_GPU_ID               0x2640u
#define GCN_mmPA_SC_ENHANCE           0x22FCu
#define GCN_mmPA_SC_LINE_STIPPLE_STATE 0xC281u
#define GCN_mmSQ_RANDOM_WAVE_PRI      0x2303u
#define GCN_mmTA_CNTL_AUX             0x2542u
#define GCN_mmTCC_CTRL                0x2B80u
#define GCN_mmTCC_EXE_DISABLE         0x2B84u
#define GCN_mmTCP_ADDR_CONFIG         0x2B05u
#define GCN_mmTCP_CHAN_STEER_LO       0x2B03u
#define GCN_mmTCP_CHAN_STEER_HI       0x2B04u
#define GCN_mmPA_SC_RASTER_CONFIG_1   0xA0D5u
#define GCN_mmSPI_RES_RESERVE_CU_0    0x31DCu
#define GCN_mmSPI_RES_RESERVE_CU_1    0x31DDu
#define GCN_mmSPI_RES_RESERVE_EN_CU_0 0x31E6u
#define GCN_mmSPI_RES_RESERVE_EN_CU_1 0x31E7u
#define GCN_mmCGTT_CP_CLK_CTRL        0xF0B0u
#define GCN_mmCGTT_CPF_CLK_CTRL       0xF0B1u
#define GCN_mmCGTT_TCI_CLK_CTRL       0xF09Fu
#define GCN_mmTCC_CGTT_SCLK_CTRL      0xF0ACu
#define GCN_mmMC_VM_MX_L1_TLB_CNTL    0x0819u
#define GCN_mmVM_CONTEXT0_CNTL        0x0504u
#define GCN_mmMC_VM_SYS_APERT_LOW     0x080Du
#define GCN_mmMC_VM_SYS_APERT_HIGH    0x080Eu
#define GCN_mmVM_CTX0_FALHA_ESTADO    0x0536u   /* VM_CONTEXT0_PROTECTION_FAULT_STATUS */
#define GCN_mmVM_CTX0_FALHA_CLIENTE   0x0538u   /* VM_CONTEXT0_PROTECTION_FAULT_MCCLIENT */
#define GCN_mmVM_CTX0_FALHA_END       0x053Eu   /* VM_CONTEXT0_PROTECTION_FAULT_ADDR */
#define GCN_mmATC_VM_APERT0_LOW       0x0CC0u
#define GCN_mmATC_VM_APERT0_HIGH      0x0CC2u
#define GCN_mmATC_VM_APERT0_CNTL      0x0CC4u
#define GCN_mmATC_L2_CNTL             0x0CD5u
#define GCN_MEC_PARADO                0x50000000u   /* CP_MEC_CNTL: MEC_ME1_HALT | MEC_ME2_HALT */
#define GCN_GB_ADDR_CONFIG_CZ         0x22010001u   /* CARRIZO_GB_ADDR_CONFIG_GOLDEN */
#define GCN_GB_ROW_SIZE               0x30000000u
#define GCN_MGCG_OVERRIDE_TODO        0xFFFFFFFFu   /* cz_mgcg_cgcg_init: todos los relojes de grano medio encendidos */
#define GCN_WPTR_POLL_CNTL_CZ         0x00900100u   /* cz_mgcg_cgcg_init: IDLE_POLL_COUNT 0x90, POLL_FREQUENCY 0x100 */
#define GCN_GMCON_GFX_PARAR           0x00000003u   /* GMCON_DEBUG.GFX_STALL | GFX_CLEAR */
/* GRBM_SOFT_RESET (gfx_8_0_sh_mask.h). */
#define GCN_GRBM_REINICIO_CP      0x00000001u
#define GCN_GRBM_REINICIO_GFX     0x00010000u
#define GCN_GRBM_REINICIO_CPF     0x00020000u
#define GCN_GRBM_REINICIO_CPC     0x00040000u
#define GCN_GRBM_REINICIO_CPG     0x00080000u
#define GCN_CP_ME_CNTL_PARADO      0x15000000u   /* CE_HALT | PFP_HALT | ME_HALT */
#define GCN_GRBM_CP_OCUPADO        0x20000000u
#define GCN_GRBM_GUI_ATIVO         0x80000000u
#define GCN_RLC_F32                0x00000001u
#define GCN_RB_RPTR_WR_ENA         0x80000000u

/* Un búfer de palabras: cada función escribe un paquete entero o nada (y marca «erro»). */
typedef struct {
    uint32_t *p;
    uint32_t n, cap;
    bool erro;
} gcn_pm4_t;

void gcn_pm4_iniciar(gcn_pm4_t *b, uint32_t *p, uint32_t cap);
/* SET_CONTEXT_REG / SET_SH_REG / SET_UCONFIG_REG de «n» registros seguidos desde «reg» (en palabras, dentro de su
 * rango). */
bool gcn_pm4_regs(gcn_pm4_t *b, uint32_t reg, const uint32_t *v, uint32_t n);
bool gcn_pm4_reg(gcn_pm4_t *b, uint32_t reg, uint32_t v);
/* D634: lo mismo con el índice en los bits 31:28 de la palabra del desplazamiento (radeon_set_context_reg_idx y
 * radeon_set_uconfig_reg_idx de radeonsi). Desde CIK el microcódigo del CP lo exige en los registros que también tiene
 * el repartidor de trabajo: VGT_PRIMITIVE_TYPE e IA_MULTI_VGT_PARAM con índice 1, VGT_LS_HS_CONFIG y VGT_INDEX_TYPE
 * con 2; sin él, el valor no llega al IA y el dibujo no produce primitivas. */
bool gcn_pm4_reg_idx(gcn_pm4_t *b, uint32_t reg, uint32_t idx, uint32_t v);
/* D634: EVENT_WRITE con dirección (EVENT_INDEX 2: SAMPLE_PIPELINESTAT escribe 11 contadores de 64 bits en «end»). */
bool gcn_pm4_evento_end(gcn_pm4_t *b, uint32_t tipo, uint32_t indice, uint64_t end);
/* «n» palabras de relleno (un NOP con cuerpo, o GCN_PM4_NOP_1 si n == 1). */
bool gcn_pm4_nop(gcn_pm4_t *b, uint32_t n);
bool gcn_pm4_preambulo(gcn_pm4_t *b, bool inicio);    /* PREAMBLE_CNTL BEGIN/END_CLEAR_STATE */
bool gcn_pm4_controle_contexto(gcn_pm4_t *b);          /* CONTEXT_CONTROL 0x80000000 0x80000000 */
bool gcn_pm4_limpar_estado(gcn_pm4_t *b);              /* CLEAR_STATE */
bool gcn_pm4_base_ce(gcn_pm4_t *b);                    /* SET_BASE CE_PARTITION_BASE 0x8000 0x8000 */
bool gcn_pm4_evento(gcn_pm4_t *b, uint32_t tipo, uint32_t indice);
/* Valla: EVENT_WRITE_EOP con CACHE_FLUSH_AND_INV_TS (vacía y anula TC/L1/L2) que escribe «seq» (32 bits) en
 * «end» (alineada a 4) al terminar todo lo anterior. */
bool gcn_pm4_valla(gcn_pm4_t *b, uint64_t end, uint32_t seq);
/* WRITE_DATA a la memoria (DST_SEL 5, con confirmación) de «n» palabras. */
bool gcn_pm4_escrever(gcn_pm4_t *b, uint64_t end, const uint32_t *v, uint32_t n);
/* Dibujo sin índices: INDEX_TYPE 16 bits, NUM_INSTANCES 1, DRAW_INDEX_AUTO de «nvert». VGT_PRIMITIVE_TYPE (uconfig)
 * lo pone quien llama. */
bool gcn_pm4_desenhar(gcn_pm4_t *b, uint32_t nvert);
/* D640: dibujo con índices de 16 bits leídos de «mc» (alineada a 2): INDEX_TYPE 16 bits, NUM_INSTANCES 1 y DRAW_INDEX_2
 * de «n» índices; «max» es cuántos índices hay desde «mc» (la GPU no lee más allá: n <= max). */
bool gcn_pm4_desenhar_idx(gcn_pm4_t *b, uint64_t mc, uint32_t max, uint32_t n);
bool gcn_pm4_desenhar_idx_t(gcn_pm4_t *b, uint64_t mc, uint32_t max, uint32_t n, bool de32);   /* D642: de 16 o de 32 bits */
/* El arranque del GFX (gfx_v8_0_cp_gfx_start sin la tabla del estado limpio): preámbulo, CONTEXT_CONTROL,
 * PA_SC_RASTER_CONFIG(_1), fin del preámbulo, CLEAR_STATE y SET_BASE del CE. */
bool gcn_pm4_inicio_gfx(gcn_pm4_t *b, uint32_t raster_config, uint32_t raster_config_1);
/* La prueba del anillo (gfx_v8_0_ring_test_ring): SET_UCONFIG_REG de SCRATCH_REG0 a «v». */
bool gcn_pm4_prova_scratch(gcn_pm4_t *b, uint32_t v);
/* D629, cuarta prueba: WRITE_DATA a un registro (DST_SEL 0, con confirmación) por el ME o por el PFP (ENGINE_SEL 1,
 * como gfx_v8_0_ring_emit_wreg en el anillo GFX). */
bool gcn_pm4_escrever_reg(gcn_pm4_t *b, uint32_t reg, uint32_t v, bool pfp);
/* D629, cuarta prueba: COPY_DATA de un registro a la memoria (SRC_SEL 0, DST_SEL 5, con confirmación; como
 * gfx_v8_0_ring_emit_rreg): lo que el CP lee en ese registro. */
bool gcn_pm4_copiar_reg(gcn_pm4_t *b, uint32_t reg, uint64_t end);

/* CP_RB0_CNTL de un anillo de «bytes» (potencia de 2, 4 KB-8 MB) como gfx_v8_0_cp_gfx_resume: RB_BUFSZ =
 * log2(bytes/8), RB_BLKSZ = RB_BUFSZ - 2, MTYPE 3, MIN_IB_AVAILSZ 1. 0 si el tamaño no vale. */
uint32_t gcn_cp_rb_cntl(uint32_t bytes);

/* La carga directa del microcódigo (fw_load_type 0, como el SDMA de la r2). Escribe por «wr» (registro en
 * palabras); «rd» solo para CP_ME_CNTL y RLC_CNTL. */
typedef struct {
    void *ctx;
    uint32_t (*rd)(void *ctx, uint32_t reg_dw);
    void     (*wr)(void *ctx, uint32_t reg_dw, uint32_t v);
    /* Revisión: una pausa en µs (puede ser NULL en las pruebas). gfx_v8_0_cp_gfx_enable(false) espera 50 µs tras
     * poner los HALT antes de tocar el microcódigo. */
    void     (*pausa_us)(void *ctx, uint32_t us);
} gcn_cp_io_t;
/* Para el CP (CP_ME_CNTL con los tres HALT) y carga PFP, CE y ME (en ese orden, como Linux 4.13), cada uno con
 * ADDR = 0, sus palabras por DATA y la versión en ADDR al final. Los tres deben venir de gcn_fw_analisar_gfx. Deja
 * el CP parado: lo arranca quien llama, con el anillo ya puesto. */
void gcn_cp_carregar(const gcn_cp_io_t *io, const gcn_fw_t *pfp, const uint8_t *bpfp, const gcn_fw_t *ce,
                     const uint8_t *bce, const gcn_fw_t *me, const uint8_t *bme);
/* El RLC (RLC_GPM_UCODE_ADDR/DATA) solo si su F32 está parado (RLC_CNTL.RLC_ENABLE_F32 a 0): si la BIOS lo dejó
 * corriendo no se recarga y devuelve false. */
bool gcn_cp_carregar_rlc(const gcn_cp_io_t *io, const gcn_fw_t *rlc, const uint8_t *brlc);

/* ---- D625: lo que faltaba antes de arrancar el CP de Carrizo (fallo 1 en el 745 G3, 2026-12-04) ----
 * La BIOS deja el RLC parado con el «clock gating» de grano grueso (RLC_CGCG_CGLS_CTRL.CGCG_EN) y el «power gating»
 * del GFX y del CP (RLC_PG_CNTL a000739d: GFX_POWER_GATING_ENABLE y CP_PG_DISABLE a 0) encendidos: sin el RLC nadie
 * los gobierna. Linux nunca arranca el CP así: gfx_v8_0_hw_init escribe primero cz_mgcg_cgcg_init y
 * cz_golden_settings_a11 (MGCG forzado a encendido, CGCG y CGLS fuera, CP_RB_WPTR_POLL_CNTL), después
 * gfx_v8_0_rlc_resume (RLC parado, PG 0, reinicio del RLC, microcódigo y RLC en marcha) y solo entonces el CP. */
typedef struct { uint32_t mgcg, cgcg, pg, poll_cntl; } gcn_gfx_relogios_t;
/* Guarda los cuatro y escribe los de Linux: MGCG_OVERRIDE todo a 1, CGCG/CGLS a 0, PG 0, POLL_CNTL 0x00900100. */
void gcn_gfx_relogios_fixar(const gcn_cp_io_t *io, gcn_gfx_relogios_t *antes);
/* Los devuelve (PG, CGCG, MGCG y POLL_CNTL, en ese orden), con el RLC ya parado por quien llama. */
void gcn_gfx_relogios_devolver(const gcn_cp_io_t *io, const gcn_gfx_relogios_t *antes);
/* gfx_v8_0_rlc_resume sin «power gating»: solo si el RLC está parado (si no, false y nada escrito): reinicio
 * (GRBM_SOFT_RESET.SOFT_RESET_RLC, 50 us), microcódigo y RLC_ENABLE_F32 (50 us). D629: con rlc o brlc a NULL no se carga
 * (ya lo cargó el SMU, como gfx_v8_0_rlc_resume con AMDGPU_FW_LOAD_SMU). */
bool gcn_rlc_arrancar(const gcn_cp_io_t *io, const gcn_fw_t *rlc, const uint8_t *brlc);
/* gfx_v8_0_rlc_stop: RLC_ENABLE_F32 a 0 y 50 us. */
void gcn_rlc_parar(const gcn_cp_io_t *io);
/* gfx_v8_0_check_soft_reset (la parte del GFX): los bits de GRBM_SOFT_RESET que pide un CP colgado según
 * GRBM_STATUS y GRBM_STATUS2 (0 = nada ocupado, no hace falta). */
uint32_t gcn_cp_reinicio_bits(uint32_t grbm_status, uint32_t grbm_status2);
/* gfx_v8_0_soft_reset con esos bits: GMCON_DEBUG con GFX_STALL|GFX_CLEAR, GRBM_SOFT_RESET |= bits, 50 us, quitarlos,
 * GMCON_DEBUG como estaba y 50 us. Con el CP parado y el RLC parado (gfx_v8_0_pre_soft_reset). */
void gcn_cp_reiniciar(const gcn_cp_io_t *io, uint32_t bits);
/* Los bits ocupados de CP_STAT por su nombre (gfx_8_0_sh_mask.h), separados por espacios ("nada" si 0). */
void gcn_cp_stat_nomes(uint32_t cp_stat, char *m, uint32_t nm);
/* D629, cuarta prueba: los bits de CP_STALLED_STAT1 por su nombre ("nada" si 0). 0xC00 (745 G3) son
 * ME_HAS_ACTIVE_CE_BUFFER_FLAG y ME_HAS_ACTIVE_DE_BUFFER_FLAG: el ME tiene los indicadores de búfer del CE y del DE
 * activos (sin el preámbulo ni CONTEXT_CONTROL), no está esperando a nada. */
void gcn_cp_parado_nomes(uint32_t stalled_stat1, char *m, uint32_t nm);
/* El nombre del paquete de una cabecera PM4 de tipo 3 (CP_*_HEADER_DUMP), o "?" si no es de los conocidos. */
const char *gcn_pm4_nome(uint32_t cabecera);

/* ---- D629: lo que faltaba tras la segunda prueba en el 745 G3 (2026-12-04: con los relojes y el RLC como Linux, la
 * prueba 0 sigue sin pasar; CPF_STALLED_STAT1 = RING_FETCHING_DATA y las tres cabeceras deadbeef: el CPF pidió el
 * anillo y nadie ha decodificado ni un paquete) ----
 * Los registros «de oro» de Carrizo que gfx_v8_0_init_golden_registers y gfx_v8_0_gpu_init escriben antes del RLC y del
 * CP, y que la BIOS (que nunca usa el GFX) no tiene por qué haber puesto: sobre todo los del TCC/TCP (la caché L2 por la
 * que lee el CP: TCC_CTRL, TCC_EXE_DISABLE, TCP_ADDR_CONFIG, TCP_CHAN_STEER_LO) y GB_ADDR_CONFIG (reparto de las
 * direcciones entre canales). Formato de amdgpu_device_program_register_sequence en VI: si la máscara es todo unos se
 * escribe el valor; si no, (viejo & ~máscara) | valor. */
#define GCN_OURO_MAX 24
typedef struct {
    uint32_t n;
    uint32_t reg[GCN_OURO_MAX], antes[GCN_OURO_MAX], depois[GCN_OURO_MAX];
} gcn_gfx_ouro_t;
/* Escribe la tabla de Carrizo (cz_golden_common_all, cz_golden_settings_a11 sin RLC_CGCG_CGLS_CTRL, que ya va en
 * gcn_gfx_relogios_fixar, y GRBM_CNTL.READ_TIMEOUT 0xFF de gfx_v8_0_gpu_init) guardando el valor de antes de cada uno.
 * GB_ADDR_CONFIG solo si la BIOS lo dejó a 0 (entonces el de oro, 0x22010001); HDP_ADDR_CONFIG y DMIF_ADDR_CALC nunca.
 * Devuelve cuántos cambiaron. */
uint32_t gcn_gfx_ouro_aplicar(const gcn_cp_io_t *io, gcn_gfx_ouro_t *o);
/* El nombre de uno de esos registros (para el registro del kernel), "?" si no es de la tabla. */
const char *gcn_gfx_ouro_nome(uint32_t reg);
/* Los devuelve en orden inverso (GRBM_GFX_INDEX el último) y deja n a 0. */
void gcn_gfx_ouro_devolver(const gcn_cp_io_t *io, gcn_gfx_ouro_t *o);

/* Lectura de vuelta de un microcódigo ya cargado (UCODE_ADDR = 0 y lecturas de UCODE_DATA; para el ME,
 * CP_ME_RAM_RADDR, que es el mismo registro que WADDR); al final ADDR vuelve a la versión, como tras cargarlo. Solo
 * diagnóstico: si el CP no deja leer su memoria de microcódigo, salen todas distintas. */
typedef struct {
    uint32_t iguais, total, primeira, lido, esperado;
    /* Revisión (tercera prueba: «PFP 26/4192 iguales», y lo leído, 1a/3a/f0a96, son valores de la tabla de saltos del
     * final de la imagen): las cuatro primeras lecturas, ADDR tras leer (¿avanza al leer?) y, si esas cuatro están
     * seguidas en otro sitio de la imagen, dónde (0xFFFFFFFF si no): dice si la lectura de vuelta es fiable. */
    uint32_t amostra[4], addr_fim, desvio;
    /* Las cuatro son la última palabra de la imagen: UCODE_DATA no lee la memoria, devuelve lo último que se le escribió
     * (es lo que pasó en el 745 G3: 1a, 3a y f0a96 son la última palabra del PFP, del CE y del ME, y «26/4192 iguales»
     * son las veces que esa palabra sale en la imagen). Entonces la lectura de vuelta no dice nada. */
    bool eco;
} gcn_cp_lido_t;
void gcn_cp_ler_de_volta(const gcn_cp_io_t *io, uint32_t addr, uint32_t data, const gcn_fw_t *f, const uint8_t *b, gcn_cp_lido_t *r);


/* ---- D637: el «clock gating» del GFX de Carrizo con el anillo en marcha (gfx_v8_0_update_gfx_clock_gating de Linux 6.6,
 * MIT; solo números y orden, código propio). Con el RLC corriendo: MGCG + MGLS (memorias del RLC y del CP en sueño
 * ligero) + CGTS (el árbol de sombreado) y después CGCG + CGLS (el RLC para los relojes del GFX entero cuando está
 * quieto). Cada tramo entre la entrada y la salida del modo seguro del RLC (iceland_enter/exit_rlc_safe_mode), con las
 * órdenes al BPM por el «serdes» del RLC y la espera a que el serdes quede libre; todas las esperas con tope de vueltas.
 * Si el RLC no contesta al modo seguro NO se escribe nada. Al apagarlo se hace el camino de vuelta de Linux y después
 * vuelve cada registro a lo que había (MGCG forzado, CGCG y CGLS fuera: lo de gcn_gfx_relogios_fixar). */
#define GCN_mmRLC_MEM_SLP_CNTL        0xEC06u
#define GCN_mmRLC_SERDES_WR_CU_MASK   0xEC5Du   /* RLC_SERDES_WR_CU_MASTER_MASK */
#define GCN_mmRLC_SERDES_WR_NONCU_MASK 0xEC5Eu
#define GCN_mmRLC_SERDES_WR_CTRL      0xEC5Fu
#define GCN_mmRLC_SERDES_CU_BUSY      0xEC61u   /* RLC_SERDES_CU_MASTER_BUSY */
#define GCN_mmRLC_SERDES_NONCU_BUSY   0xEC62u
#define GCN_mmCGTS_SM_CTRL_REG        0xF000u
#define GCN_mmCB_CGTT_SCLK_CTRL       0xF0A8u
#define GCN_mmIH_RB_CNTL              0x0E30u   /* oss_3_0_d.h: RB_ENABLE bit 0 */
#define GCN_mmIH_CNTL                 0x0E36u   /* ENABLE_INTR bit 0 */
#define GCN_SERDES_NONCU_OCUPADO      0x000DFFFFu   /* SE, GC, TC0 y TC1 (gfx_v8_0_wait_for_rlc_serdes) */
#define GCN_MGCG_OV_CPF               0x00000001u   /* RLC_CGTT_MGCG_OVERRIDE (gfx_v8_0.c) */
#define GCN_MGCG_OV_RLC               0x00000002u
#define GCN_MGCG_OV_MGCG              0x00000004u
#define GCN_MGCG_OV_CGCG              0x00000008u
#define GCN_MGCG_OV_CGLS              0x00000010u
#define GCN_MGCG_OV_GRBM              0x00000020u
#define GCN_CGTS_OURO_CZ              0x96E00200u   /* cz_mgcg_cgcg_init: CGTS_SM_CTRL_REG */
#define GCN_CGTS_LIGADO_CZ            0x96940200u   /* y con MGCG/MGLS del árbol encendidos (paso 6 de Linux) */
#define GCN_CGCG_OURO_CZ              0x0020003Cu   /* cz_mgcg_cgcg_init sin CGCG_EN ni CGLS_EN: umbral de reposo y retardos */
#define GCN_CP_INT_REPOSO             0x003C0000u   /* CMP_BUSY, CNTX_BUSY, CNTX_EMPTY y GFX_IDLE (gui_idle_interrupt) */
#define GCN_GPM_GFX_ENERGIA           0x00000002u   /* RLC_GPM_STAT.GFX_POWER_STATUS */
#define GCN_GPM_GFX_RELOGIO           0x00000004u   /* RLC_GPM_STAT.GFX_CLOCK_STATUS */
#define GCN_CG_VOLTAS                 1000u         /* por espera, con pausas de 10 us: 10 ms */
/* Lo que está encendido (gcn_cg_ler, como gfx_v8_0_get_clockgating_state). */
#define GCN_CG_MGCG   0x01u
#define GCN_CG_CGCG   0x02u
#define GCN_CG_CGLS   0x04u
#define GCN_CG_CGTS   0x08u
#define GCN_CG_CGTS_LS 0x10u
#define GCN_CG_RLC_LS 0x20u
#define GCN_CG_CP_LS  0x40u
typedef struct {
    bool ligado;                 /* lo encendió gcn_cg_ligar: gcn_cg_desligar lo deshace */
    bool com_int;                /* se encendieron los avisos de reposo del CP (CP_INT_CNTL_RING0) */
    uint32_t o_mgcg, o_cgcg, o_cgts, o_rlc_slp, o_cp_slp, o_int, o_indice;   /* lo que había antes de encender */
    uint32_t esperas, esgotadas; /* esperas del serdes y cuántas agotaron su tope */
    uint32_t seguro_voltas;      /* vueltas (de 10 us) de la entrada más lenta al modo seguro */
    uint32_t estado;             /* GCN_CG_* leído al terminar */
} gcn_cg_t;
/* Enciende todo. com_int: también los avisos de reposo del CP que el RLC usa para saber si el GFX está quieto (solo si
 * quien llama ha comprobado que el IH está apagado: sin él no llega ninguna interrupción a la CPU). false y el motivo si
 * el RLC no contesta al modo seguro (nada escrito) o si al terminar no se lee encendido (entonces ya se ha deshecho). */
bool gcn_cg_ligar(const gcn_cp_io_t *io, gcn_cg_t *e, bool com_int, char *m, uint32_t nm);
/* Lo apaga (camino de Linux) y deja los registros como antes de gcn_cg_ligar. Sin efecto si no estaba encendido. */
bool gcn_cg_desligar(const gcn_cp_io_t *io, gcn_cg_t *e, char *m, uint32_t nm);
/* Solo lee: GCN_CG_*. */
uint32_t gcn_cg_ler(const gcn_cp_io_t *io);

/* Foto del CP cuando no avanza y qué quiere decir (lógica pura, probada en tests/gcn_gfx_unidad.c). */
typedef struct {
    uint32_t cp_stat, csf_stat, roq_avail, roq_rb, ce_roq_rb, meq_avail, cpf_stalled, h_pfp, h_me, h_ce, rptr, wptr;
} gcn_cp_foto_t;
#define GCN_DIAG_VAZIO      0   /* parado y sin nada pendiente */
#define GCN_DIAG_SEM_DADOS  1   /* pidió el anillo y no le llega nada: el camino de lectura del CP (TC/MC) */
#define GCN_DIAG_PFP_PARADO 2   /* el anillo está en la cola del PFP y no lo toma: el PFP (microcódigo) no arranca */
#define GCN_DIAG_PACOTE     3   /* el PFP o el ME se quedaron en un paquete (el de la cabecera) */
#define GCN_DIAG_INCERTO    4
int gcn_cp_diagnosticar(const gcn_cp_foto_t *f, char *m, uint32_t nm);

#endif
