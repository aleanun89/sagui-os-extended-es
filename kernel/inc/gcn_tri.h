// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_tri.h - el primer triángulo por el anillo GFX de Carrizo (D634, «kconfig gfx_gcn=triangulo»). Lógica pura: la
 * tabla del estado (registros de contexto y de sombreadores), los paquetes y la comprobación de lo leído. El driver
 * (acel_gcn_gfx.c) pone la memoria, manda los paquetes con su valla y lee el destino; tests/gcn_gfx_unidad.c lo
 * prueba con una GPU de software que interpreta los sombreadores y rasteriza.
 *
 * El dibujo: un destino de 64x64 RGBA8 lineal (GB_TILE_MODE8, ARRAY_LINEAR_ALIGNED) en la zona del GFX, relleno por
 * la CPU con GCN_TRI_FUNDO; sin Z; un triángulo (0,0)-(64,0)-(0,64) en píxeles (la mitad de arriba a la izquierda,
 * x + y < 64) de color constante. Bien = dentro GCN_TRI_COR, fuera GCN_TRI_FUNDO y nada más.
 *
 * Los números son los de Mesa radeonsi (si_state.c: si_init_config y los estados; sid.h) y de las pruebas de libdrm
 * (tests/amdgpu/basic_tests.c: ps_const y sus registros), las dos MIT; código propio. */
#ifndef SAGUI_GCN_TRI_H
#define SAGUI_GCN_TRI_H

#include "gcn_pm4.h"

#define GCN_TRI_LADO        64u
#define GCN_TRI_PIXELS      (GCN_TRI_LADO * GCN_TRI_LADO)
#define GCN_TRI_FUNDO       0x11223344u     /* lo que pone la CPU antes de dibujar */
#define GCN_TRI_COR         0xFF4080FFu     /* r 1.0, g 0.5, b 0.25, a 1.0 en memoria R G B A (COMP_SWAP estándar) */
#define GCN_TRI_TOLERANCIA  2               /* por canal (0.5 y 0.25 no caen en un entero de 8 bits) */
/* El color en float (bits), para los cuatro SGPR de usuario del PS. */
#define GCN_TRI_R           0x3F800000u
#define GCN_TRI_G           0x3F000000u
#define GCN_TRI_B           0x3E800000u
#define GCN_TRI_A           0x3F800000u

/* Reparto dentro de la zona libre del GFX (GCN_GFX_LIVRE, 68 KB): sombreadores en trozos de 256 bytes (su dirección
 * se programa en unidades de 256) y el destino alineado a 4 KB. */
#define GCN_TRI_OFF_VS      (68u * 1024u)
#define GCN_TRI_OFF_PS      (68u * 1024u + 1024u)
#define GCN_TRI_OFF_ALVO    (96u * 1024u)
#define GCN_TRI_SOMBRA_BYTES 1024u          /* cada sombreador con su relleno a cero (el SQ lee por adelantado) */

/* Registros que el driver toca o lee por MMIO (config, fuera de los paquetes). */
#define GCN_mmPA_SC_FIFO_SIZE              0x22F3u
#define GCN_mmCC_RB_BACKEND_DISABLE        0x263Du
#define GCN_mmGB_TILE_MODE0                0x2644u
#define GCN_mmGB_TILE_MODE8                0x264Cu
#define GCN_mmGC_USER_RB_BACKEND_DISABLE   0x26DFu
#define GCN_mmGRBM_STATUS_SE0              0x2005u
#define GCN_TILE_LINEAR_ALINHADO           0x00000004u   /* ARRAY_MODE(ARRAY_LINEAR_ALIGNED), PIPE_CONFIG(P2): modearray[8] de Carrizo */
#define GCN_FIFO_SIZE_LINUX                0x98184020u   /* gfx_v8_0_constants_init: 0x20, 0x100, 0x30 y 0x130 */

#define GCN_mmVGT_PRIMITIVE_TYPE           0xC242u
#define GCN_mmCB_COLOR0_BASE               0xA318u
#define GCN_mmCB_COLOR0_INFO               0xA31Cu
#define GCN_mmSPI_SHADER_PGM_LO_PS         0x2C08u
#define GCN_mmSPI_SHADER_PGM_LO_VS         0x2C48u
#define GCN_PM4_SURFACE_SYNC               0x43u
#define GCN_EV_FLUSH_CB_PIXEL              0x31u   /* FLUSH_AND_INV_CB_PIXEL_DATA */

typedef struct { uint64_t vs_mc, ps_mc, alvo_mc; } gcn_tri_end_t;
typedef struct { uint32_t reg, valor; const char *nome; } gcn_tri_reg_t;
/* El índice con el que hay que mandar un registro (0 = sin él; ver gcn_pm4_reg_idx): IA_MULTI_VGT_PARAM 1,
 * VGT_LS_HS_CONFIG 2. */
uint32_t gcn_tri_idx(uint32_t reg);
#define GCN_mmVGT_LS_HS_CONFIG             0xA2D6u
#define GCN_TRI_REGS_MAX 128u

/* La tabla del estado completo (contexto y sombreadores), en el orden en que se manda. Devuelve cuántos (0 si no
 * caben o las direcciones no valen: alineadas a 256 y por debajo de 2^48). */
uint32_t gcn_tri_tabela(const gcn_tri_end_t *e, gcn_tri_reg_t *t, uint32_t cap);
/* D634 (tras la segunda prueba en el 745 G3): todos los registros de contexto a 0, en los mismos siete tramos que la
 * tabla del estado limpio de Linux para VI (clearstate_vi.h, vi_SECT_CONTEXT_def_1..7: 0xA000+212, 0xA0D6+274, 0xA1F5+6,
 * 0xA200+157, 0xA2A0+2, 0xA2A3+1, 0xA2A5+233; PA_SC_RASTER_CONFIG queda fuera, como allí). El arranque del GFX manda
 * CLEAR_STATE sin esa tabla y lo que no se escribe se queda con lo que hubiera (por MMIO se ve basura): p. ej.
 * PA_SU_HARDWARE_SCREEN_OFFSET desplazaría el triángulo fuera del recorte. Después va gcn_tri_estado. En paquetes de 60
 * registros como mucho. Devuelve false si no cabe (GCN_TRI_ZEROS_DW palabras). */
bool gcn_tri_zerar(gcn_pm4_t *b);
#define GCN_TRI_ZEROS_DW    (885u + 2u * 19u)
/* CONTEXT_CONTROL y la tabla, un SET_*_REG por registro. */
bool gcn_tri_estado(gcn_pm4_t *b, const gcn_tri_end_t *e);
/* VGT_PRIMITIVE_TYPE (lista de triángulos, con índice 1) y el dibujo de 3 vértices sin índices. Con «estat» distinto
 * de 0 (alineada a 8), además PIPELINESTAT_START y dos muestras de los contadores de la tubería, antes del dibujo en
 * «estat» y después en «estat» + GCN_TRI_ESTAT_BYTES. */
bool gcn_tri_desenho(gcn_pm4_t *b, uint64_t estat);
/* Lo mismo con otra primitiva y otro número de vértices (los experimentos: lista de puntos, lista de rectángulos). */
bool gcn_tri_desenho_prim(gcn_pm4_t *b, uint32_t prim, uint32_t nvert, uint64_t estat);
#define GCN_PRIM_PONTOS                    0x01u   /* DI_PT_POINTLIST */
#define GCN_TRI_OFF_VS2     (GCN_TRI_OFF_VS + 512u)   /* el VS de posición fija */
#define GCN_TRI_OFF_PS2     (GCN_TRI_OFF_PS + 512u)   /* el PS de 32 bits por canal */
/* radeonsi (si_emit_msaa_config, Mesa 20.0) para un destino lineal con 2 canales de memoria: WALK_SIZE, WALK_FENCE_SIZE 2,
 * WALK_ALIGN8_PRIM_FITS_ST, SUPERTILE/TILE_WALK_ORDER, MULTI_SHADER_ENGINE_PRIM_DISCARD, FORCE_EOV_CNTDWN/REZ y
 * OUT_OF_ORDER_WATER_MARK 7. D634 (revisión): el probado en el 745 G3 era 0x76060185, con MULTI_GPU_SUPERTILE_ENABLE
 * (bit 18), que radeonsi no pone, y sin WALK_FENCE_SIZE (no cuenta sin WALK_FENCE_ENABLE). */
#define GCN_SC_MODE_CNTL_1_LINEAL          0x760201A5u
/* Los contadores de SAMPLE_PIPELINESTAT (11 de 64 bits, en este orden en memoria; radeonsi si_query.c). */
#define GCN_TRI_ESTAT_BYTES   88u
#define GCN_ESTAT_PS          0u    /* invocaciones del PS (píxeles) */
#define GCN_ESTAT_C_PRIM      1u    /* primitivas que salen del recorte */
#define GCN_ESTAT_C_INV       2u    /* primitivas que entran al recorte */
#define GCN_ESTAT_VS          3u    /* invocaciones del VS */
#define GCN_ESTAT_IA_PRIM     6u    /* primitivas del montador de entrada */
#define GCN_ESTAT_IA_VERT     7u    /* vértices del montador de entrada */
#define GCN_mmIA_MULTI_VGT_PARAM           0xA2AAu
/* Para leer el destino desde la CPU: EVENT_WRITE FLUSH_AND_INV_CB_PIXEL_DATA y SURFACE_SYNC del CB 0 (como radeonsi
 * en SI-VI: CB_ACTION_ENA | CB0_DEST_BASE_ENA, todo el rango). La valla EOP va después. */
bool gcn_pm4_sincronizar_cb(gcn_pm4_t *b);

/* Lo leído: «cor» píxeles del color del triángulo (con tolerancia), «fundo» intactos y «outros»; «erros» = los que no
 * están donde deben (la diagonal x + y = 63 vale de las dos formas). espelho: 0 = como se espera; 1, 2, 3 = el
 * triángulo sale reflejado en x, en y o en los dos (solo diagnóstico: no es «bien»). */
typedef struct {
    uint32_t cor, fundo, outros, erros;
    uint32_t outro_valor, outro_x, outro_y;   /* el primer píxel que no es ni color ni fondo */
    uint32_t espelho;
    bool bem;
} gcn_tri_res_t;
void gcn_tri_avaliar(const uint32_t *px, gcn_tri_res_t *r);
/* Una fila del mapa de 32x16 caracteres (un píxel de cada 2 en x y de cada 4 en y): '#' color, '.' fondo, '?' otro. */
void gcn_tri_linha(const uint32_t *px, uint32_t fila, char t[33]);

#endif
