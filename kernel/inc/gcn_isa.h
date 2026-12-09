// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_isa.h - codificador de la ISA de GCN 3 (gfx8, «VI»: Tonga, Fiji, Carrizo, Stoney, Polaris) para los
 * sombreadores del 3D de la r3c (D618). Solo lo que usan los sombreadores fijos y, más adelante, la RI común de
 * SaguiGL (D491/D518). Lógica pura; los formatos salen del manual «AMD GCN3 ISA» y de las pruebas de MC de LLVM 17
 * (llvm/test/MC/AMDGPU, los bytes esperados de «VI»), con las que se compara cada formato en tests/gcn3d_unidad.c. */
#ifndef SAGUI_GCN_ISA_H
#define SAGUI_GCN_ISA_H

#ifdef R600_ANFITRION
#include <stdbool.h>
#include <stdint.h>
#else
#include "tipos.h"
#endif

/* Operandos de origen de 9 bits (los de SOP*, VOP*: SSRC/SRC0). */
#define GCN_S(n)        ((uint32_t)(n))           /* SGPR 0-101 */
#define GCN_V(n)        (256u + (uint32_t)(n))    /* VGPR 0-255 (solo en los campos de 9 bits) */
#define GCN_VCC_LO      106u
#define GCN_M0          124u
#define GCN_EXEC_LO     126u
#define GCN_CERO        128u                      /* constantes en línea: 128 + n (0-64) */
#define GCN_INT(n)      (128u + (uint32_t)(n))
#define GCN_F_MEIO      240u                      /* 0.5 */
#define GCN_F_UM        242u                      /* 1.0 */
#define GCN_F_MENOS_UM  243u                      /* -1.0 */
#define GCN_F_DOIS      244u                      /* 2.0 */
#define GCN_LITERAL     255u                      /* la palabra siguiente */

/* Códigos (VI). */
#define GCN_SOP1_MOV_B32   0x00u
#define GCN_SOP1_MOV_B64   0x01u
#define GCN_SOP1_WQM_B64   0x07u
#define GCN_VOP1_MOV_B32   0x01u
#define GCN_VOP1_CVT_F32_U32 0x06u
#define GCN_VOP1_RCP_F32   0x22u
#define GCN_VOP1_SQRT_F32  0x27u                  /* D640 */
#define GCN_VOP2_ADD_F32   0x01u
#define GCN_VOP2_SUB_F32   0x02u
#define GCN_VOP2_MUL_F32   0x05u
#define GCN_VOP2_MIN_F32   0x0Au
#define GCN_VOP2_MAX_F32   0x0Bu
#define GCN_VOP2_MAC_F32   0x16u
#define GCN_VOP2_AND_B32   0x13u                  /* D634 */
#define GCN_VOP3_CVT_PKRTZ_F16_F32 0x296u         /* D634: en VI solo existe como VOP3 (v_cvt_pkrtz_f16_f32) */
#define GCN_VOP3_MAD_F32   0x1C1u
#define GCN_VOP3_DE_VOP2(op) (0x100u + (op))      /* la forma _e64 de una VOP2 */
#define GCN_VOPC_CMPX_F32(c) (0x50u + (c))        /* D638: v_cmpx_<c>_f32 (VI); c: 0 f, 1 lt, 2 eq, 3 le, 4 gt, 5 lg, 6 ge, 15 tru */
#define GCN_INTERP_P1      0u
#define GCN_INTERP_P2      1u
#define GCN_INTERP_MOV     2u
#define GCN_SMEM_LOAD_DWORD   0u
#define GCN_SMEM_LOAD_DWORDX4 2u
#define GCN_SMEM_LOAD_DWORDX8 3u
#define GCN_MUBUF_LOAD_FORMAT_XYZW 3u
#define GCN_MIMG_SAMPLE    0x20u

/* Destinos de EXP. */
#define GCN_EXP_MRT(n)     ((uint32_t)(n))        /* 0-7 */
#define GCN_EXP_MRTZ       8u
#define GCN_EXP_POS(n)     (12u + (uint32_t)(n))
#define GCN_EXP_PARAM(n)   (32u + (uint32_t)(n))

/* s_waitcnt (VI): vmcnt 3:0 y 15:14, expcnt 6:4, lgkmcnt 11:8. */
#define GCN_ESPERA(vm, exp, lgkm) ((((uint32_t)(vm)) & 0xFu) | ((((uint32_t)(vm)) >> 4) & 3u) << 14 | \
                                   (((uint32_t)(exp)) & 7u) << 4 | (((uint32_t)(lgkm)) & 0xFu) << 8)
#define GCN_ESPERA_VM0     GCN_ESPERA(0, 7, 15)
#define GCN_ESPERA_LGKM0   GCN_ESPERA(63, 7, 0)

typedef struct {
    uint32_t *p;
    uint32_t n, cap;
    bool erro;
} gcn_isa_t;

void gcn_isa_iniciar(gcn_isa_t *b, uint32_t *p, uint32_t cap);
/* Cada una escribe la instrucción entera (y el literal, si un origen es GCN_LITERAL) o nada y marca «erro». */
bool gcn_s_endpgm(gcn_isa_t *b);
bool gcn_s_waitcnt(gcn_isa_t *b, uint32_t simm16);
bool gcn_s_nop(gcn_isa_t *b, uint32_t simm16);
bool gcn_sop1(gcn_isa_t *b, uint32_t op, uint32_t sdst, uint32_t ssrc0, uint32_t literal);
bool gcn_vop1(gcn_isa_t *b, uint32_t op, uint32_t vdst, uint32_t src0, uint32_t literal);
/* vsrc1: un VGPR (su número, 0-255). */
bool gcn_vop2(gcn_isa_t *b, uint32_t op, uint32_t vdst, uint32_t src0, uint32_t vsrc1, uint32_t literal);
/* neg: bit 0 niega src0, bit 1 src1, bit 2 src2 (sin literal: VOP3 no lo admite en VI). */
bool gcn_vop3(gcn_isa_t *b, uint32_t op, uint32_t vdst, uint32_t src0, uint32_t src1, uint32_t src2, uint32_t neg);
bool gcn_vintrp(gcn_isa_t *b, uint32_t op, uint32_t vdst, uint32_t vsrc, uint32_t attr, uint32_t canal);
/* D638: VOPC (comparación src0 <op> vsrc1; las cmpx escriben VCC y EXEC). */
bool gcn_vopc(gcn_isa_t *b, uint32_t op, uint32_t src0, uint32_t vsrc1, uint32_t literal);
/* en: máscara de las cuatro componentes; vsrc: cuatro VGPR (números). */
bool gcn_exp(gcn_isa_t *b, uint32_t destino, uint32_t en, const uint8_t vsrc[4], bool done, bool compr, bool vm);
/* sbase y sdata: SGPR (sbase par). Con imm, «desl» es un desplazamiento en bytes (20 bits); sin él, un SGPR. */
bool gcn_smem(gcn_isa_t *b, uint32_t op, uint32_t sdata, uint32_t sbase, bool imm, uint32_t desl);
/* srsrc: primer SGPR del recurso (múltiplo de 4); soffset: SGPR o constante en línea; desl: 12 bits. */
bool gcn_mubuf(gcn_isa_t *b, uint32_t op, uint32_t vdata, uint32_t vaddr, uint32_t srsrc, uint32_t soffset, uint32_t desl,
               bool idxen, bool offen);
bool gcn_mimg(gcn_isa_t *b, uint32_t op, uint32_t vdata, uint32_t vaddr, uint32_t srsrc, uint32_t ssamp, uint32_t dmask);

/* Los sombreadores del triángulo de prueba (r3c, paso 5 de la D618).
 * VS: el descriptor del búfer de vértices en s[0:3] (4 SGPR de usuario), el índice del vértice en v0; cada vértice
 *     son 8 float (x y z w r g b a, 32 bytes): carga las dos mitades, exporta el color a param0 y la posición a pos0.
 * PS: con PERSP_CENTER (i, j en v0, v1) y la máscara de primitivas en s0 (sin SGPR de usuario): interpola param0 y
 *     lo exporta a mrt0 en 32 bits por canal (SPI_SHADER_COL_FORMAT 32_ABGR).
 * Devuelven el número de palabras (0 si no caben). */
uint32_t gcn_isa_vs_cor(uint32_t *p, uint32_t cap);
uint32_t gcn_isa_ps_cor(uint32_t *p, uint32_t cap);

/* D634: los sombreadores del PRIMER triángulo (autoprueba «kconfig gfx_gcn=triangulo»), sin búferes ni interpolación.
 * VS: solo el índice del vértice en v0 (VGPR_COMP_CNT 0, sin SGPR de usuario): x = 2*(id & 1) - 1, y = (id & 2) - 1,
 *     z = 0, w = 1; los vértices 0, 1 y 2 salen en (-1,-1), (1,-1) y (-1,1). Exporta pos0 y un param0 de relleno.
 * PS: el color en cuatro SGPR de usuario (s0-s3 = r g b a en float, SPI_SHADER_USER_DATA_PS_0..3); lo empaqueta en
 *     medios float y lo exporta comprimido a mrt0 (SPI_SHADER_COL_FORMAT FP16_ABGR), como el «ps_const» de las pruebas
 *     de libdrm (tests/amdgpu, MIT), palabra por palabra.
 * Devuelven el número de palabras (0 si no caben). */
uint32_t gcn_isa_vs_id(uint32_t *p, uint32_t cap);
uint32_t gcn_isa_ps_plano(uint32_t *p, uint32_t cap);
/* D634 (segunda prueba en el 745 G3), para los experimentos del triángulo: un VS que no mira el índice (posición fija
 * 0, 0, 0, 1: con una lista de puntos gordos dice si el fallo está en la geometría) y el PS de color constante que
 * exporta sin comprimir, 32 bits por canal (SPI_SHADER_COL_FORMAT 32_ABGR). */
uint32_t gcn_isa_vs_fixo(uint32_t *p, uint32_t cap);
uint32_t gcn_isa_ps_plano32(uint32_t *p, uint32_t cap);

#endif
