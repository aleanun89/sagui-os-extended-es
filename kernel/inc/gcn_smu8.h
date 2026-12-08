// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_smu8.h - subir el reloj de la GPU (SCLK) de las APU Carrizo y Stoney por mensajes al SMU
 * (D618, v8.5.9r3b). Lógica pura: los registros se leen y escriben por funciones que da quien llama
 * (el driver, o un SMU simulado en la prueba de unidad tests/gcn3d_unidad.c, h616).
 *
 * El protocolo (amdgpu de Linux 6.6, MIT/X11 de AMD: pm/powerplay/smumgr/smu8_smumgr.c
 * smu8_send_msg_to_smc_with_parameter, hwmgr/smu8_hwmgr.c, inc/cz_ppsmc.h, smu_8_0_d.h):
 *   1. esperar a que SMU_MP1_SRBM2P_RESP_0 no sea 0 (el SMU terminó el mensaje anterior); si no
 *      llega, NO se escribe nada (amdgpu: «SMU still servicing msg»);
 *   2. el argumento en SMU_MP1_SRBM2P_ARG_0, RESP_0 a 0 y el mensaje en SMU_MP1_SRBM2P_MSG_0;
 *   3. esperar a que RESP_0 no sea 0: 1 = bien (PPSMC_Result_OK), 0xFF fallo, 0xFE orden desconocida;
 *      la respuesta con datos (GetMaxSclkLevel) queda en ARG_0.
 * Los niveles de SCLK son índices de la tabla de la BIOS (vddc_dependency_on_sclk): GetMaxSclkLevel
 * da el índice del más alto. «Alto» es lo que hace smu8_phm_force_dpm_highest: SetSclkSoftMin y
 * SetSclkSoftMax a ese índice. «dpm» enciende antes el DPM de la SCLK como smu8_start_dpm
 * (EnableAllSmuFeatures con SCLK_DPM_MASK), por si la BIOS no lo dejó encendido y «alto» no cambia
 * nada. Al soltar: si la BIOS dejó el DPM encendido, todo el margen otra vez (SoftMin 0 y SoftMax el más alto, como
 * smu8_phm_unforce_dpm_levels); si no, el nivel que había al arrancar (SoftMax y luego SoftMin, como
 * force_dpm_lowest) y, si se encendió, el DPM apagado.
 * El nivel actual se lee de TARGET_AND_CURRENT_PROFILE_INDEX (CURR_SCLK_INDEX, 20:16) por el índice
 * indirecto del SMU (MP0PUB_IND_INDEX/DATA, cz_smc_rreg); el índice se deja como estaba.
 *
 * Riesgo (por qué va apagado de serie, kconfig smu_gcn): el SMU es el de toda la APU (límites de
 * potencia y temperatura compartidos con la CPU) y un mensaje fuera de secuencia puede dejarlo sin
 * responder hasta apagar. Por eso: nada se escribe sin la respuesta anterior, solo los mensajes conocidos de la lista
 * cerrada de smu8_mensagem (los de la SCLK, los de la actividad, que solo leen, y desde D629 los cuatro de la carga del
 * microcódigo del GFX, solo con gfx_gcn=anillo), todos con plazo, y si uno no contesta no se manda ninguno más. */
#ifndef SAGUI_GCN_SMU8_H
#define SAGUI_GCN_SMU8_H

#ifdef R600_ANFITRION
#include <stdbool.h>
#include <stdint.h>
#else
#include "tipos.h"
#endif

/* Registros (smu_8_0_d.h, en bytes). */
#define SMU8_IND_INDEX        0x600u     /* mmMP0PUB_IND_INDEX (0x180) */
#define SMU8_IND_DATA         0x604u     /* mmMP0PUB_IND_DATA (0x181) */
#define SMU8_MSG              0x700u     /* mmSMU_MP1_SRBM2P_MSG_0 (0x1c0) */
#define SMU8_RESP             0x740u     /* mmSMU_MP1_SRBM2P_RESP_0 (0x1d0) */
#define SMU8_ARG              0x780u     /* mmSMU_MP1_SRBM2P_ARG_0 (0x1e0) */
#define SMU8_IX_PERFIL        0xD0200014u /* ixTARGET_AND_CURRENT_PROFILE_INDEX */
#define SMU8_IX_VOTACAO       0xD02001A8u /* ixCG_FREQ_TRAN_VOTING_0 */
/* D625: smu8_program_voting_clients (smu8_enable_dpm_tasks, antes de EnableAllSmuFeatures) escribe
 * SMU8_VOTINGRIGHTSCLIENTS_DFLT0 (smu8_hwmgr.h de Linux 6.6) y smu8_clear_voting_clients lo pone a 0 al parar. La BIOS
 * del 745 G3 deja 0x3FFFC000: le faltan HDP (bit 1) y SDMA (bit 8) (smu_8_0_sh_mask.h,
 * CG_FREQ_TRAN_VOTING_0__*_FREQ_THROTTLING_VOTE_EN). Aquí se pone en los modos dpm y libre y al soltar vuelve el de la
 * BIOS. (La nota de la r3b que decía «amdgpu pone c00033» estaba mal.) */
#define SMU8_VOTACAO_AMDGPU   0x3FFFC102u
#define SMU8_NIVEL_ATUAL(v)   (((v) >> 16) & 0x1Fu)   /* CURR_SCLK_INDEX */

/* Mensajes (cz_ppsmc.h) y respuestas. */
#define SMU8_MSG_ESTADO       0x002u     /* PPSMC_MSG_GetFeatureStatus (solo lee; cz_dpm_check_smu_features de Linux 4.13) */
#define SMU8_MSG_HABILITAR    0x003u     /* PPSMC_MSG_EnableAllSmuFeatures */
#define SMU8_MSG_DESABILITAR  0x004u     /* PPSMC_MSG_DisableAllSmuFeatures */
#define SMU8_MSG_SOFT_MIN     0x012u     /* PPSMC_MSG_SetSclkSoftMin */
#define SMU8_MSG_SOFT_MAX     0x013u     /* PPSMC_MSG_SetSclkSoftMax */
#define SMU8_MSG_MAX_NIVEL    0x03Bu     /* PPSMC_MSG_GetMaxSclkLevel */
/* D629: solo leen (smu8_read_sensor, AMDGPU_PP_SENSOR_GPU_LOAD): la actividad media que ve el SMU, en %. */
#define SMU8_MSG_ATIV_GFX     0x269u     /* PPSMC_MSG_GetAverageGraphicsActivity */
#define SMU8_MSG_ATIV_GIO     0x26Au     /* PPSMC_MSG_GetAverageGioActivity */
#define SMU8_SCLK_DPM         0x00080000u /* SCLK_DPM_MASK: el argumento de Enable/DisableAllSmuFeatures */
/* Revisión (D618): lo que contesta GetFeatureStatus es el «scoreboard» de funciones encendidas, con OTROS bits que el
 * argumento de EnableAllSmuFeatures: el DPM de la SCLK encendido es SMU_EnabledFeatureScoreboard_SclkDpmOn (bit 21,
 * smu8_smumgr.h; cz_tf_check_for_dpm_enabled de Linux 4.13), no SCLK_DPM_MASK (bit 19). */
#define SMU8_PLACAR_SCLK_DPM  0x00200000u /* SMU_EnabledFeatureScoreboard_SclkDpmOn */
#define SMU8_OK               0x01u
#define SMU8_NIVEIS           8          /* SMU8_MAX_HARDWARE_POWERLEVELS */

/* Los plazos (ms): amdgpu espera hasta usec_timeout (100 ms) por mensaje. */
#define SMU8_PRAZO_ANTES      50u
#define SMU8_PRAZO_RESPOSTA   100u

typedef struct {
    void *ctx;
    uint32_t (*rd)(void *ctx, uint32_t reg);
    void     (*wr)(void *ctx, uint32_t reg, uint32_t v);
    void     (*prazo)(void *ctx, uint32_t ms);     /* empieza un plazo */
    bool     (*esgotado)(void *ctx);               /* ¿se acabó? */
    uint32_t (*agora_us)(void *ctx);               /* un reloj en µs (para medir lo que tarda el cambio) */
    void     (*log)(void *ctx, const char *linha); /* una línea [GCN-SMU] (puede ser NULL) */
} smu8_io_t;

/* Lo que se hizo, para deshacerlo y para el registro. */
typedef struct {
    bool     tocado;          /* se mandó algún mensaje que cambia algo: al soltar hay que deshacer */
    bool     dpm_ligado;      /* se encendió el DPM de la SCLK (modo «dpm») */
    bool     dpm_antes;       /* el DPM de la SCLK ya estaba encendido (GetFeatureStatus) */
    uint32_t funcoes;         /* lo que dijo GetFeatureStatus (0xFFFFFFFF si no contestó bien) */
    bool     mudo;            /* un mensaje no contestó: no se manda nada más en este arranque */
    uint32_t nivel_max;       /* lo que dijo GetMaxSclkLevel */
    uint32_t nivel_antes;     /* CURR_SCLK_INDEX al empezar */
    uint32_t nivel_depois;    /* y al terminar de subir */
    uint32_t perfil_antes;    /* TARGET_AND_CURRENT_PROFILE_INDEX entero, al empezar */
    uint32_t msg_antes, resp_antes;   /* los registros del buzón al empezar (solo para el registro) */
    uint32_t us_subir;        /* lo que tardó el SMU en cambiar de nivel (0 si no cambió), con «us» de quien llama */
    uint32_t mensagens;       /* cuántos mensajes se mandaron */
    uint32_t votacao_antes;   /* D625: CG_FREQ_TRAN_VOTING_0 de la BIOS */
    bool     votacao_tocada;  /* D625: se escribió el de amdgpu (al soltar vuelve el de la BIOS) */
    /* D629 (con smu_gcn=libre el 745 G3 aceptó EnableAllSmuFeatures pero la SCLK no subió con el SDMA, y
     * CG_FREQ_TRAN_VOTING_0 leía c007cfff antes y después de escribir 3fffc102, y 3fffc000 tras encender el DPM): */
    uint32_t funcoes_depois;  /* GetFeatureStatus tras EnableAllSmuFeatures (0xFFFFFFFF si no se preguntó) */
    bool     dpm_confirmado;  /* y el bit SclkDpmOn del «scoreboard» está a 1 */
    bool     votacao_fica;    /* lo escrito en CG_FREQ_TRAN_VOTING_0 se lee igual justo después */
    bool     calado;          /* los mensajes que salen bien no van al registro (muestreo de la actividad) */
} smu8_estado_t;

#define SMU8_MODO_ALTO 2
#define SMU8_MODO_DPM  3
/* Revisión tras la prueba en el 745 G3 (2026-12-03): con la SCLK fija en el máximo el equipo pasa de ~55 a ~75 °C en
 * reposo. «libre» enciende el DPM de la SCLK y deja que el SMU elija (SoftMin 0, SoftMax el más alto, como
 * smu8_phm_unforce_dpm_levels); el suelo se sube solo mientras haya trabajo 3D (smu8_piso). */
#define SMU8_MODO_LIVRE 4

/* Un mensaje. Devuelve la respuesta (1 = bien) o: -1 el SMU no había terminado el anterior (no se escribió
 * nada), -2 no contestó a este (e->mudo; no se manda nada más). En «saida», ARG_0 tras la respuesta. */
int smu8_mensagem(const smu8_io_t *io, smu8_estado_t *e, uint32_t msg, uint32_t arg, uint32_t *saida);
/* Lee un registro del SMU por el índice indirecto, dejando el índice como estaba. */
uint32_t smu8_ler_ind(const smu8_io_t *io, uint32_t ix);
/* D625: y lo escribe (cz_smc_wreg), dejando el índice como estaba. Solo se usa para CG_FREQ_TRAN_VOTING_0. */
void smu8_escrever_ind(const smu8_io_t *io, uint32_t ix, uint32_t v);
/* Sube la SCLK al nivel más alto (modo SMU8_MODO_ALTO o SMU8_MODO_DPM) o la deja libre con el DPM (SMU8_MODO_LIVRE). true si el SMU aceptó todo; false y
 * el motivo si no (lo que se hubiera cambiado ya se ha deshecho, salvo si el SMU dejó de contestar). */
bool smu8_subir(const smu8_io_t *io, int modo, smu8_estado_t *e, char *motivo, int nm);
/* Deshace lo de smu8_subir (ver arriba). Sin efecto si no se tocó nada. */
bool smu8_restaurar(const smu8_io_t *io, smu8_estado_t *e, char *motivo, int nm);
/* Con el DPM de la SCLK encendido y la SCLK en nuestras manos (tras smu8_subir): el nivel mínimo que puede elegir el
 * SMU (SetSclkSoftMin). 0 = libre otra vez. No espera a que cambie. false si no se puede o el SMU no lo acepta. */
bool smu8_piso(const smu8_io_t *io, smu8_estado_t *e, uint32_t nivel, char *motivo, int nm);
/* D629: la actividad media de los gráficos que ve el SMU (GetAverageGraphicsActivity, solo lee; sin línea en el
 * registro si sale bien). false si el SMU no la da (respuesta distinta de 1) o no contesta. */
bool smu8_atividade(const smu8_io_t *io, smu8_estado_t *e, uint32_t *gfx_pct);
/* D629: los ocho registros de votación (CG_FREQ_TRAN_VOTING_0..7) a una línea del registro (solo lee). */
void smu8_votacao_log(const smu8_io_t *io, const char *que);

/* ---- D629, tercera prueba en el 745 G3 (2026-12-04): el microcódigo del CP leído de vuelta no era el cargado (PFP
 * 26/4192 palabras iguales) y RLC_GPM_STAT decía «GFX apagado, reloj apagado». En Carrizo, Linux no carga el CP por
 * registros: lo carga el SMU (smu8_start_smu -> smu8_request_smu_load_fw, Linux 6.6 smu8_smumgr.c; cz_smu_start en
 * 4.4 cz_smc.c): una tabla (TOC, smu_ucode_xfer_cz.h) en la memoria de la GPU con una tarea TASK_TYPE_UCODE_LOAD por
 * microcódigo (dirección del MC y tamaño de la imagen sin la cabecera), UcodeLoadStatus de la cabecera del firmware del
 * SMU a 0, DriverDramAddrHi/Lo con la dirección de la tabla, InitJobs, ExecuteJob con el índice de la primera tarea y
 * esperar a que UcodeLoadStatus tenga los bits de lo pedido (smu8_check_fw_load_finish, 100 ms). Aquí solo CE, PFP, ME y
 * RLC_G: ni el SDMA (ya va, cargado por registros, y lo está usando el 2D) ni el MEC (parado). La tabla deja todos los
 * trabajos de la lista (JobList: guardar y reponer el GFX al apagar y encender VDDGFX) en IGNORE_JOB. */
#define SMU8_MSG_DRAM_HI      0x033u     /* PPSMC_MSG_DriverDramAddrHi */
#define SMU8_MSG_DRAM_LO      0x034u     /* PPSMC_MSG_DriverDramAddrLo */
#define SMU8_MSG_INIT_JOBS    0x252u     /* PPSMC_MSG_InitJobs */
#define SMU8_MSG_EXEC_JOB     0x254u     /* PPSMC_MSG_ExecuteJob */
#define SMU8_VDDGFX           0x00800000u /* VDDGFX_MASK (cz_ppsmc.h): apagar VDDGFX cuando el GFX está quieto */
#define SMU8_GFX_CU_PG        0x00004000u /* GFX_CU_PG_MASK: apagar CU sueltas */
#define SMU8_IX_FW_VERSAO     0x1001FF80u /* SMN_MP1_SRAM_START_ADDR + SMU8_FIRMWARE_HEADER_LOCATION: Version */
#define SMU8_IX_UCODE_ESTADO  0x1001FF98u /* ... + offsetof(SMU8_Firmware_Header, UcodeLoadStatus) (6 palabras) */
#define SMU8_IX_VID_GFX       0xD8230048u /* ixSMUSVI_GFX_CURRENTVID: VID de VDDGFX en 31:24 (smu8_read_sensor) */
#define SMU8_MV_VID(raw)      ((6200u - ((raw) >> 24) * 25u) / 4u)   /* smu8_convert_8Bit_index_to_voltage / 4, en mV */
#define SMU8_UC_CE            2u         /* UCODE_ID_CP_CE */
#define SMU8_UC_PFP           3u
#define SMU8_UC_ME            4u
#define SMU8_UC_RLC_G         8u
#define SMU8_UC_BIT(id)       (1u << (id))   /* UCODE_ID_*_MASK */
#define SMU8_TOC_TAREFAS      8u
#define SMU8_TOC_PALAVRAS(n)  (8u + 4u * (n))   /* JobList[32] y 16 bytes por tarea */
#define SMU8_PRAZO_CARGA_MS   100u

typedef struct { uint32_t id; uint64_t mc; uint32_t bytes; } smu8_tarefa_t;
/* La tabla en «toc» (palabras de 32 bits, en el orden de la memoria): JobList todo IGNORE_JOB (0xFF) y las tareas
 * TASK_TYPE_UCODE_LOAD de «t» en ese orden, cada una apuntando a la siguiente y la última con END_OF_TASK_LIST. La
 * primera es la 0 (el argumento de ExecuteJob). Devuelve las palabras escritas, 0 si no cabe o n no vale. */
uint32_t smu8_toc_montar(uint32_t *toc, uint32_t max_palavras, const smu8_tarefa_t *t, uint32_t n);

typedef struct {
    /* La carga */
    uint32_t versao;          /* la versión del firmware del SMU (SMU8_Firmware_Header.Version) */
    uint32_t estado_antes, estado_depois, mascara, us;   /* UcodeLoadStatus y lo que tardó (0 si no llegó) */
    bool     carregado;
    /* El GFX encendido (VDDGFX y CU sin apagarse mientras se usa) */
    uint32_t funcoes_antes, funcoes_depois;   /* GetFeatureStatus antes y después */
    uint32_t desligadas;      /* las funciones (VDDGFX, GFX_CU_PG) cuyo apagado cambió el «scoreboard»: vuelven al soltar */
    uint32_t vid_antes, vid_depois;   /* ixSMUSVI_GFX_CURRENTVID crudo */
    bool     gfx_mantido;
} smu8_gfx_t;
/* D629: que el SMU no apague el GFX mientras se usa: DisableAllSmuFeatures(VDDGFX) y DisableAllSmuFeatures(GFX_CU_PG),
 * cada uno con GetFeatureStatus antes y después (lo que cambió vuelve al soltar; si no cambió nada, al soltar no se
 * manda nada). Siempre en la dirección segura (más energía, nunca menos). Lee VDDGFX antes y después. */
bool smu8_gfx_manter(const smu8_io_t *io, smu8_estado_t *e, smu8_gfx_t *g, char *motivo, int nm);
void smu8_gfx_soltar(const smu8_io_t *io, smu8_estado_t *e, smu8_gfx_t *g);
/* D629: la carga por el SMU (ver arriba) con la tabla ya escrita en la memoria de la GPU en «toc_mc» (el MC) y su primera
 * tarea en el índice 0; espera a que UcodeLoadStatus tenga todos los bits de «mascara». true si llegan. */
bool smu8_carregar_ucode(const smu8_io_t *io, smu8_estado_t *e, smu8_gfx_t *g, uint64_t toc_mc, uint32_t mascara,
                         char *motivo, int nm);

/* ---- D637: energía de Carrizo: UVD y VCE apagados por el SMU, sensores y la tabla de la SCLK ----
 * No usamos ni el decodificador (UVD) ni el codificador (VCE) de vídeo. Linux los apaga cuando están quietos
 * (smu8_dpm_powergate_uvd / _vce de smu8_hwmgr.c, MIT): DisableAllSmuFeatures(UVD_DPM_MASK) y PPSMC_MSG_UVDPowerOFF;
 * DisableAllSmuFeatures(VCE_DPM_MASK) y PPSMC_MSG_VCEPowerOFF. Para volver: UVDPowerON(0), VCEPowerON y, si el
 * marcador de funciones cambió al apagar su DPM, EnableAllSmuFeatures con esa máscara. Solo con la revisión del chip
 * distinta de 0 (vi_common_early_init: «rev0 hardware requires workarounds to support PG»). */
#define SMU8_MSG_UVD_OFF      0x007u     /* PPSMC_MSG_UVDPowerOFF */
#define SMU8_MSG_UVD_ON       0x008u     /* PPSMC_MSG_UVDPowerON (argumento 0: sin «dynamic power gating») */
#define SMU8_MSG_VCE_OFF      0x009u     /* PPSMC_MSG_VCEPowerOFF */
#define SMU8_MSG_VCE_ON       0x00Au     /* PPSMC_MSG_VCEPowerON */
#define SMU8_UVD_DPM          0x00010000u /* UVD_DPM_MASK */
#define SMU8_VCE_DPM          0x00400000u /* VCE_DPM_MASK */
#define SMU8_IX_REV           0xC0014044u /* ATI_REV_ID_FUSE_MACRO (vi_get_rev_id): la revisión en los bits 12:9 */
#define SMU8_REV(v)           (((v) >> 9) & 0xFu)
#define SMU8_IX_TEMP          0xD8200CA4u /* ixTHM_TCON_CUR_TMP: CUR_TEMP 31:21 en 1/8 °C; CUR_TEMP_RANGE_SEL bit 19 (-49 °C) */
#define SMU8_IX_PERFIL2       0xD02000F4u /* ixTARGET_AND_CURRENT_PROFILE_INDEX_2 (niveles de UVD y VCE; solo se enseña) */
#define SMU8_IX_PWR_VCE       0xD0200304u /* ixPWR_VCE_RESP (solo se enseña) */
#define SMU8_IX_PWR_UVD       0xD0200308u /* ixPWR_UVD_RESP */
typedef struct {
    bool     uvd_off, vce_off;            /* apagados por nosotros (vuelven con smu8_multimedia_ligar) */
    uint32_t dpm_desligado;               /* SMU8_UVD_DPM | SMU8_VCE_DPM cuyo apagado cambió el marcador */
    bool     ja_desligados;               /* ya lo estaban (PROFILE_INDEX_2 a 0): no se mandó nada ni se encenderán al soltar */
    uint32_t perfil2;                     /* PROFILE_INDEX_2 al empezar */
    uint32_t rev;                         /* SMU8_REV leído */
    uint32_t funcoes_antes, funcoes_depois;
} smu8_mm_t;
/* En el 745 G3 (2026-12-08) la BIOS ya los deja apagados (PROFILE_INDEX_2 a 0, SCLK en el nivel 0 en reposo) y
 * encenderlos (UVDPowerON/VCEPowerON: PROFILE_INDEX_2 pasa a 7777) deja la SCLK clavada en el nivel 5 y la APU 18 °C más
 * caliente en reposo. Por eso: si PROFILE_INDEX_2 es 0 no se manda nada (ja_desligados) y al soltar no se encienden. */
/* Apaga UVD y VCE (ver arriba). false y el motivo si la revisión es 0, el SMU rechaza algo o no contesta; lo que se
 * hubiera apagado queda anotado en «mm» para smu8_multimedia_ligar. */
bool smu8_multimedia_desligar(const smu8_io_t *io, smu8_estado_t *e, smu8_mm_t *mm, char *motivo, int nm);
/* Los enciende otra vez si los apagó smu8_multimedia_desligar. */
bool smu8_multimedia_ligar(const smu8_io_t *io, smu8_estado_t *e, smu8_mm_t *mm, char *motivo, int nm);
/* La temperatura del sensor de la APU en miligrados (smu8_thermal_get_temperature; solo lee). */
int smu8_temperatura_mc(const smu8_io_t *io);
/* La tabla de niveles de la SCLK de la BIOS de vídeo (ATOM PowerPlayInfo -> usVddcDependencyOnSCLKOffset, lo que usa
 * smu8_hwmgr como vddc_dependency_on_sclk): «rom» es la imagen ATOM (55 AA...), p. ej. la de la tabla VFCT del ACPI.
 * Lectura acotada. Devuelve cuántos niveles (0 si la imagen no vale), con el reloj en kHz y el VID de cada uno. */
uint32_t smu8_tabela_sclk(const uint8_t *rom, uint32_t tam, uint32_t khz[SMU8_NIVEIS], uint8_t vid[SMU8_NIVEIS]);

#endif
