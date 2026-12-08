// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_tri.c - el estado, los paquetes y la comprobación del primer triángulo por el anillo GFX de Carrizo (D634).
 * Lógica pura (ver gcn_tri.h); código propio con los números de Mesa radeonsi y de las pruebas de libdrm (MIT). */
#include "gcn_tri.h"

#define F_UM       0x3F800000u   /* 1.0 */
#define F_32       0x42000000u   /* 32.0: media anchura del destino */
#define TL_SEM_JANELA 0x80000000u   /* WINDOW_OFFSET_DISABLE en los TL de los recortes */
#define BR_ALVO    (GCN_TRI_LADO << 16 | GCN_TRI_LADO)   /* el destino entero y nada más */

/* (registro, valor, nombre). Tras CLEAR_STATE sin la tabla vi_cs_context_def (el arranque del GFX solo manda
 * PA_SC_RASTER_CONFIG) los registros de contexto valen lo que quedara: aquí va todo lo que decide si un píxel sale. */
static const gcn_tri_reg_t fixos[] = {
    /* Sin Z ni plantilla. */
    { 0xA000u, 0, "DB_RENDER_CONTROL" }, { 0xA001u, 0, "DB_COUNT_CONTROL" }, { 0xA002u, 0, "DB_DEPTH_VIEW" },
    { 0xA003u, 0, "DB_RENDER_OVERRIDE" }, { 0xA004u, 0, "DB_RENDER_OVERRIDE2" },
    { 0xA010u, 0, "DB_Z_INFO" }, { 0xA011u, 0, "DB_STENCIL_INFO" },
    { 0xA200u, 0, "DB_DEPTH_CONTROL" }, { 0xA201u, 0x00110000u, "DB_EQAA" },   /* HIGH_QUALITY_INTERSECTIONS | STATIC_ANCHOR */
    { 0xA203u, 0x00000010u, "DB_SHADER_CONTROL" },                              /* Z_ORDER EARLY_Z_THEN_LATE_Z */
    { 0xA2DCu, 0x0000AA00u, "DB_ALPHA_TO_MASK" },
    /* Recortes: TODOS al tamaño del destino. D634 (tercera prueba en el 745 G3: con el recorte de la ventana abierto el PS
     * corrió 2016 veces y en el destino no había nada: el triángulo se rasterizaba desplazado, fuera de los 64x64): así
     * ningún estado deja escribir fuera de la memoria del destino. */
    { 0xA00Cu, 0, "PA_SC_SCREEN_SCISSOR_TL" }, { 0xA00Du, BR_ALVO, "PA_SC_SCREEN_SCISSOR_BR" },
    { 0xA080u, 0, "PA_SC_WINDOW_OFFSET" }, { 0xA081u, TL_SEM_JANELA, "PA_SC_WINDOW_SCISSOR_TL" },
    { 0xA082u, BR_ALVO, "PA_SC_WINDOW_SCISSOR_BR" }, { 0xA083u, 0x0000FFFFu, "PA_SC_CLIPRECT_RULE" },
    { 0xA08Cu, 0xAAAAAAAAu, "PA_SC_EDGERULE" },
    { 0xA090u, TL_SEM_JANELA, "PA_SC_GENERIC_SCISSOR_TL" }, { 0xA091u, BR_ALVO, "PA_SC_GENERIC_SCISSOR_BR" },
    { 0xA094u, TL_SEM_JANELA, "PA_SC_VPORT_SCISSOR_0_TL" },
    { 0xA095u, BR_ALVO, "PA_SC_VPORT_SCISSOR_0_BR" },
    { 0xA0B4u, 0, "PA_SC_VPORT_ZMIN_0" }, { 0xA0B5u, F_UM, "PA_SC_VPORT_ZMAX_0" },
    /* La ventana: de [-1, 1] a [0, 64] en x y en y (y = -1 arriba), z tal cual. */
    { 0xA10Fu, F_32, "PA_CL_VPORT_XSCALE" }, { 0xA110u, F_32, "PA_CL_VPORT_XOFFSET" },
    { 0xA111u, F_32, "PA_CL_VPORT_YSCALE" }, { 0xA112u, F_32, "PA_CL_VPORT_YOFFSET" },
    { 0xA113u, F_UM, "PA_CL_VPORT_ZSCALE" }, { 0xA114u, 0, "PA_CL_VPORT_ZOFFSET" },
    /* Montaje y rasterizado. */
    { 0xA204u, 0x0C000000u, "PA_CL_CLIP_CNTL" },      /* ZCLIP_NEAR_DISABLE | ZCLIP_FAR_DISABLE */
    { 0xA205u, 0, "PA_SU_SC_MODE_CNTL" },             /* sin descartar caras, relleno */
    { 0xA08Du, 0, "PA_SU_HARDWARE_SCREEN_OFFSET" },   /* sin desplazamiento (con basura, el triángulo cae fuera del recorte) */
    { GCN_mmPA_SC_RASTER_CONFIG, 0x00000002u, "PA_SC_RASTER_CONFIG" }, { GCN_mmPA_SC_RASTER_CONFIG_1, 0, "PA_SC_RASTER_CONFIG_1" },
    { 0xA206u, 0x0000043Fu, "PA_CL_VTE_CNTL" },       /* escala y desplazamiento en x, y, z; VTX_W0_FMT */
    { 0xA207u, 0, "PA_CL_VS_OUT_CNTL" }, { 0xA208u, 0, "PA_CL_NANINF_CNTL" }, { 0xA20Bu, 0, "PA_SU_PRIM_FILTER_CNTL" },
    { 0xA280u, 0x00080008u, "PA_SU_POINT_SIZE" }, { 0xA282u, 0x00000008u, "PA_SU_LINE_CNTL" },
    { 0xA292u, 0x00000002u, "PA_SC_MODE_CNTL_0" },    /* VPORT_SCISSOR_ENABLE */
    /* D634 (segunda prueba en el 745 G3: el triángulo pasa el recorte y no cubre ningún píxel): como radeonsi con un
     * destino lineal: WALK_SIZE 1 y sin WALK_FENCE, y los que van siempre a 1 (antes, 0). */
    { 0xA293u, GCN_SC_MODE_CNTL_1_LINEAL, "PA_SC_MODE_CNTL_1" },
    { 0xA2F7u, 0, "PA_SC_LINE_CNTL" }, { 0xA2F8u, 0, "PA_SC_AA_CONFIG" },
    { 0xA2F9u, 0x0000002Du, "PA_SU_VTX_CNTL" },       /* PIX_CENTER, ROUND_TO_EVEN, 1/256 */
    { 0xA2FAu, F_UM, "PA_CL_GB_VERT_CLIP_ADJ" }, { 0xA2FBu, F_UM, "PA_CL_GB_VERT_DISC_ADJ" },
    { 0xA2FCu, F_UM, "PA_CL_GB_HORZ_CLIP_ADJ" }, { 0xA2FDu, F_UM, "PA_CL_GB_HORZ_DISC_ADJ" },
    { 0xA30Eu, 0xFFFFFFFFu, "PA_SC_AA_MASK_X0Y0_X1Y0" }, { 0xA30Fu, 0xFFFFFFFFu, "PA_SC_AA_MASK_X0Y1_X1Y1" },
    /* Vértices: solo VS (sin GS ni teselado), sin índices. */
    { 0xA100u, 0xFFFFFFFFu, "VGT_MAX_VTX_INDX" }, { 0xA101u, 0, "VGT_MIN_VTX_INDX" }, { 0xA102u, 0, "VGT_INDX_OFFSET" },
    { 0xA284u, 0, "VGT_OUTPUT_PATH_CNTL" }, { 0xA290u, 0, "VGT_GS_MODE" },
    { 0xA291u, 0x00002040u, "VGT_GS_ONCHIP_CNTL" },   /* 64 y 4: a 0 Bonaire se cuelga aunque no haya GS (si_init_config) */
    { 0xA2A1u, 0, "VGT_PRIMITIVEID_EN" }, { 0xA2A5u, 0, "VGT_MULTI_PRIM_IB_RESET_EN" },
    /* PRIMGROUP_SIZE 127, WD_SWITCH_ON_EOP (obligatorio con menos de 4 SE), MAX_PRIMGRP_IN_WAVE 2 (VI); con índice 1. */
    { GCN_mmIA_MULTI_VGT_PARAM, 0x2010007Fu, "IA_MULTI_VGT_PARAM" },
    { 0xA29Bu, 0x00000002u, "VGT_GS_OUT_PRIM_TYPE" },   /* tiras de triángulos (solo cuenta con GS) */
    { 0xA2ADu, 0, "VGT_REUSE_OFF" }, { 0xA2AEu, 0, "VGT_VTX_CNT_EN" },
    { 0xA2D5u, 0, "VGT_SHADER_STAGES_EN" }, { GCN_mmVGT_LS_HS_CONFIG, 0, "VGT_LS_HS_CONFIG" },   /* con índice 2 */ { 0xA2DBu, 0, "VGT_TF_PARAM" },
    { 0xA2E5u, 0, "VGT_STRMOUT_CONFIG" }, { 0xA2E6u, 0, "VGT_STRMOUT_BUFFER_CONFIG" },
    { 0xA316u, 14u, "VGT_VERTEX_REUSE_BLOCK_CNTL" }, { 0xA317u, 16u, "VGT_OUT_DEALLOC_CNTL" },
    /* Del VS al PS: un parámetro (de relleno), baricéntricas de perspectiva al centro, ninguna entrada interpolada. */
    { 0xA191u, 0, "SPI_PS_INPUT_CNTL_0" }, { 0xA1B1u, 0, "SPI_VS_OUT_CONFIG" },
    { 0xA1B3u, 0x00000002u, "SPI_PS_INPUT_ENA" }, { 0xA1B4u, 0x00000002u, "SPI_PS_INPUT_ADDR" },
    { 0xA1B5u, 0, "SPI_INTERP_CONTROL_0" }, { 0xA1B6u, 0, "SPI_PS_IN_CONTROL" }, { 0xA1B8u, 0, "SPI_BARYC_CNTL" },
    { 0xA1BAu, 0, "SPI_TMPRING_SIZE" },
    { 0xA1C3u, 0x00000004u, "SPI_SHADER_POS_FORMAT" },   /* 4 componentes */
    { 0xA1C4u, 0, "SPI_SHADER_Z_FORMAT" },
    { 0xA1C5u, 0x00000004u, "SPI_SHADER_COL_FORMAT" },   /* FP16_ABGR (el PS exporta comprimido) */
    /* Color: escribir los cuatro canales, sin mezcla; solo el destino 0. */
    { 0xA08Eu, 0x0000000Fu, "CB_TARGET_MASK" }, { 0xA08Fu, 0x0000000Fu, "CB_SHADER_MASK" },
    { 0xA1E0u, 0, "CB_BLEND0_CONTROL" },
    { 0xA202u, 0x00CC0010u, "CB_COLOR_CONTROL" },     /* MODE normal, ROP3 copiar (a 0 el CB no escribe) */
    { 0xA32Bu, 0, "CB_COLOR1_INFO" }, { 0xA33Au, 0, "CB_COLOR2_INFO" }, { 0xA349u, 0, "CB_COLOR3_INFO" },
    { 0xA358u, 0, "CB_COLOR4_INFO" }, { 0xA367u, 0, "CB_COLOR5_INFO" }, { 0xA376u, 0, "CB_COLOR6_INFO" },
    { 0xA385u, 0, "CB_COLOR7_INFO" },
    /* Sombreadores: todas las CU habilitadas (a 0 no corre ninguna onda), recursos y SGPR de usuario. */
    { 0x2C07u, 0x0000FFFFu, "SPI_SHADER_PGM_RSRC3_PS" },
    { 0x2C0Au, 0x002C0040u, "SPI_SHADER_PGM_RSRC1_PS" },   /* 4 VGPR, 16 SGPR, FLOAT_MODE 0xC0, DX10_CLAMP */
    { 0x2C0Bu, 0x00000008u, "SPI_SHADER_PGM_RSRC2_PS" },   /* USER_SGPR 4 */
    { 0x2C0Cu, GCN_TRI_R, "SPI_SHADER_USER_DATA_PS_0" }, { 0x2C0Du, GCN_TRI_G, "SPI_SHADER_USER_DATA_PS_1" },
    { 0x2C0Eu, GCN_TRI_B, "SPI_SHADER_USER_DATA_PS_2" }, { 0x2C0Fu, GCN_TRI_A, "SPI_SHADER_USER_DATA_PS_3" },
    { 0x2C46u, 0x0000FFFFu, "SPI_SHADER_PGM_RSRC3_VS" }, { 0x2C47u, 0, "SPI_SHADER_LATE_ALLOC_VS" },
    { 0x2C4Au, 0x002C0041u, "SPI_SHADER_PGM_RSRC1_VS" },   /* 8 VGPR, 16 SGPR, VGPR_COMP_CNT 0: solo el índice en v0 */
    { 0x2C4Bu, 0, "SPI_SHADER_PGM_RSRC2_VS" },
};
#define N_FIXOS ((uint32_t)(sizeof fixos / sizeof fixos[0]))

uint32_t gcn_tri_idx(uint32_t reg)
{
    return reg == GCN_mmIA_MULTI_VGT_PARAM ? 1u : reg == GCN_mmVGT_LS_HS_CONFIG ? 2u : 0u;
}

uint32_t gcn_tri_tabela(const gcn_tri_end_t *e, gcn_tri_reg_t *t, uint32_t cap)
{
    if (!e || !t || ((e->vs_mc | e->ps_mc | e->alvo_mc) & 0xFFu) || ((e->vs_mc | e->ps_mc | e->alvo_mc) >> 48)) return 0;
    uint32_t base = (uint32_t)(e->alvo_mc >> 8);
    const gcn_tri_reg_t din[] = {
        /* El destino: 64x64 RGBA8 sin signo, lineal alineado (índice 8 de la tabla de mosaicos), sin CMASK/FMASK/DCC. */
        { GCN_mmCB_COLOR0_BASE, base, "CB_COLOR0_BASE" },
        { 0xA319u, GCN_TRI_LADO / 8u - 1u, "CB_COLOR0_PITCH" },
        { 0xA31Au, GCN_TRI_PIXELS / 64u - 1u, "CB_COLOR0_SLICE" },
        { 0xA31Bu, 0, "CB_COLOR0_VIEW" },
        { GCN_mmCB_COLOR0_INFO, 0x00028028u, "CB_COLOR0_INFO" },   /* FORMAT 8_8_8_8, UNORM, SWAP_STD, BLEND_CLAMP, SIMPLE_FLOAT */
        { 0xA31Du, 0x00000108u, "CB_COLOR0_ATTRIB" },              /* TILE_MODE_INDEX 8, FMASK_TILE_MODE_INDEX 8 */
        { 0xA31Eu, 0, "CB_COLOR0_DCC_CONTROL" },
        { 0xA31Fu, base, "CB_COLOR0_CMASK" }, { 0xA320u, 0, "CB_COLOR0_CMASK_SLICE" },
        { 0xA321u, base, "CB_COLOR0_FMASK" }, { 0xA322u, GCN_TRI_PIXELS / 64u - 1u, "CB_COLOR0_FMASK_SLICE" },
        { 0xA323u, 0, "CB_COLOR0_CLEAR_WORD0" }, { 0xA324u, 0, "CB_COLOR0_CLEAR_WORD1" },
        { GCN_mmSPI_SHADER_PGM_LO_PS, (uint32_t)(e->ps_mc >> 8), "SPI_SHADER_PGM_LO_PS" },
        { 0x2C09u, (uint32_t)(e->ps_mc >> 40), "SPI_SHADER_PGM_HI_PS" },
        { GCN_mmSPI_SHADER_PGM_LO_VS, (uint32_t)(e->vs_mc >> 8), "SPI_SHADER_PGM_LO_VS" },
        { 0x2C49u, (uint32_t)(e->vs_mc >> 40), "SPI_SHADER_PGM_HI_VS" },
    };
    uint32_t nd = (uint32_t)(sizeof din / sizeof din[0]);
    if (N_FIXOS + nd > cap) return 0;
    for (uint32_t i = 0; i < N_FIXOS; i++) t[i] = fixos[i];
    for (uint32_t i = 0; i < nd; i++) t[N_FIXOS + i] = din[i];
    return N_FIXOS + nd;
}

bool gcn_tri_zerar(gcn_pm4_t *b)
{
    static const uint16_t tramos[7][2] = { { 0xA000u, 212 }, { 0xA0D6u, 274 }, { 0xA1F5u, 6 }, { 0xA200u, 157 }, { 0xA2A0u, 2 },
                                           { 0xA2A3u, 1 }, { 0xA2A5u, 233 } };
    if (b->erro || GCN_TRI_ZEROS_DW > b->cap - b->n) { b->erro = true; return false; }
    for (uint32_t t = 0; t < 7u; t++)
        for (uint32_t i = 0; i < tramos[t][1]; ) {
            uint32_t n = tramos[t][1] - i > 60u ? 60u : tramos[t][1] - i;
            b->p[b->n++] = GCN_PM4(GCN_PM4_SET_CONTEXT_REG, n);
            b->p[b->n++] = tramos[t][0] + i - GCN_REG_CONTEXTO_INI;
            for (uint32_t k = 0; k < n; k++) b->p[b->n++] = 0;
            i += n;
        }
    return true;
}

bool gcn_tri_estado(gcn_pm4_t *b, const gcn_tri_end_t *e)
{
    static gcn_tri_reg_t t[GCN_TRI_REGS_MAX];
    uint32_t n = gcn_tri_tabela(e, t, GCN_TRI_REGS_MAX);
    if (!n) { b->erro = true; return false; }
    if (!gcn_pm4_controle_contexto(b)) return false;
    for (uint32_t i = 0; i < n; i++)
        if (!gcn_pm4_reg_idx(b, t[i].reg, gcn_tri_idx(t[i].reg), t[i].valor)) return false;
    return true;
}

bool gcn_tri_desenho(gcn_pm4_t *b, uint64_t estat) { return gcn_tri_desenho_prim(b, GCN_PRIM_TRIANGULOS, 3, estat); }

bool gcn_tri_desenho_prim(gcn_pm4_t *b, uint32_t prim, uint32_t nvert, uint64_t estat)
{
    /* D634 (primera prueba en el 745 G3: el dibujo terminaba sin un solo píxel): VGT_PRIMITIVE_TYPE con índice 1, como
     * radeon_set_uconfig_reg_idx de radeonsi y las pruebas de libdrm (0x10000242); sin él el tipo no llega al IA. */
    if (!gcn_pm4_reg_idx(b, GCN_mmVGT_PRIMITIVE_TYPE, 1, prim)) return false;
    if (estat && !(gcn_pm4_evento(b, GCN_EV_PIPELINESTAT_START, 0) && gcn_pm4_evento_end(b, GCN_EV_SAMPLE_PIPELINESTAT, 2, estat)))
        return false;
    if (!gcn_pm4_desenhar(b, nvert)) return false;
    return !estat || gcn_pm4_evento_end(b, GCN_EV_SAMPLE_PIPELINESTAT, 2, estat + GCN_TRI_ESTAT_BYTES);
}

bool gcn_pm4_sincronizar_cb(gcn_pm4_t *b)
{
    if (b->erro || 7u > b->cap - b->n) { b->erro = true; return false; }
    if (!gcn_pm4_evento(b, GCN_EV_FLUSH_CB_PIXEL, 0)) return false;
    b->p[b->n++] = GCN_PM4(GCN_PM4_SURFACE_SYNC, 3);
    b->p[b->n++] = 1u << 25 | 1u << 6;   /* CP_COHER_CNTL: CB_ACTION_ENA | CB0_DEST_BASE_ENA */
    b->p[b->n++] = 0xFFFFFFFFu;          /* CP_COHER_SIZE: todo */
    b->p[b->n++] = 0;                    /* CP_COHER_BASE */
    b->p[b->n++] = 0x0000000Au;          /* intervalo de sondeo */
    return true;
}

static bool canal_perto(uint32_t a, uint32_t b)
{
    int d = (int)(a & 0xFFu) - (int)(b & 0xFFu);
    return d >= -GCN_TRI_TOLERANCIA && d <= GCN_TRI_TOLERANCIA;
}

/* 1 = color del triángulo, 0 = fondo, 2 = otra cosa. */
static int classe(uint32_t p)
{
    if (p == GCN_TRI_FUNDO) return 0;
    return canal_perto(p, GCN_TRI_COR) && canal_perto(p >> 8, GCN_TRI_COR >> 8) && canal_perto(p >> 16, GCN_TRI_COR >> 16) &&
           canal_perto(p >> 24, GCN_TRI_COR >> 24) ? 1 : 2;
}

void gcn_tri_avaliar(const uint32_t *px, gcn_tri_res_t *r)
{
    uint32_t err[4] = { 0, 0, 0, 0 }, L = GCN_TRI_LADO;
    *r = (gcn_tri_res_t){ 0 };
    for (uint32_t y = 0; y < L; y++)
        for (uint32_t x = 0; x < L; x++) {
            uint32_t p = px[y * L + x];
            int c = classe(p);
            if (c == 1) r->cor++;
            else if (c == 0) r->fundo++;
            else if (!r->outros++) { r->outro_valor = p; r->outro_x = x; r->outro_y = y; }
            for (uint32_t m = 0; m < 4; m++) {
                uint32_t s = ((m & 1u) ? L - 1u - x : x) + ((m & 2u) ? L - 1u - y : y);
                if (s == L - 1u ? c == 2 : (s < L - 1u) != (c == 1) || c == 2) err[m]++;
            }
        }
    r->erros = err[0];
    for (uint32_t m = 1; m < 4; m++)
        if (err[m] < err[r->espelho]) r->espelho = m;
    r->bem = r->erros == 0 && r->outros == 0;
}

void gcn_tri_linha(const uint32_t *px, uint32_t fila, char t[33])
{
    for (uint32_t i = 0; i < 32u; i++) {
        int c = classe(px[(fila & 15u) * 4u * GCN_TRI_LADO + i * 2u]);
        t[i] = c == 1 ? '#' : c == 0 ? '.' : '?';
    }
    t[32] = 0;
}
