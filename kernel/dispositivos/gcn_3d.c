// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_3d.c - el 3D de base por el anillo GFX de Carrizo (D638): sombreadores, descriptores, estado y la escena de la
 * autoprueba. Lógica pura (ver gcn_3d.h); código propio con los números de Mesa radeonsi, de las pruebas de libdrm y de
 * las cabeceras de amdgpu (MIT). Sin coma flotante: los float van como bits. */
#include "gcn_3d.h"
#include "gcn_tri.h"

#define F_UM   0x3F800000u

/* ------------------------------------------------------------------------------------------------ float sin float */

uint32_t gcn3d_f_razao(uint32_t num, uint32_t den)
{
    if (!num || !den) return 0;
    uint64_t q = ((uint64_t)num << 32) / den;   /* coma fija con 32 bits de fracción */
    int msb = 63, e;
    if (!q) return 0;
    while (!(q >> msb)) msb--;
    e = msb - 32;
    uint64_t m;
    if (msb > 23) {
        int sh = msb - 23;
        m = (q + (1ull << (sh - 1))) >> sh;
        if (m >> 24) { m >>= 1; e++; }
    } else m = q << (23 - msb);
    return ((uint32_t)(127 + e) << 23) | ((uint32_t)m & 0x7FFFFFu);
}

/* ------------------------------------------------------------------------------------------------ sombreadores */

uint32_t gcn3d_vert_bytes(uint32_t vs_tipo) { return vs_tipo == GCN3D_VS_V2 ? 88u : 32u; }

/* El VS, instrucción a instrucción (v1; en v2 solo cambia la carga de las coordenadas de textura):
 *   buffer_load_format_xyzw v[1:4], v0, s[0:3], 0 idxen           x y z rhw (float4)
 *   buffer_load_format_xyzw v[5:8], v0, s[4:7], 0 idxen offset:16  color r g b a (de 0xAARRGGBB)
 *   buffer_load_format_xyzw v[9:12], v0, s[4:7], 0 idxen offset:20 especular (el alfa: factor de niebla)
 *   buffer_load_format_xyzw v[13:16], v0, s[8:11], 0 idxen offset:24   u v 0 1  (v2: s[0:3], s t r q)
 *   s_waitcnt vmcnt(0)
 *   v_rcp_f32 v17, v4            w = 1 / rhw
 *   v_mul_f32 v1, s12, v1        x * 2/W
 *   v_add_f32 v1, -1.0, v1
 *   v_mul_f32 v2, s13, v2        y * 2/H
 *   v_add_f32 v2, -1.0, v2
 *   v_mul_f32 v1, v1, v17        por w: la GPU divide después y interpola con perspectiva
 *   v_mul_f32 v2, v2, v17
 *   v_mul_f32 v3, v3, v17
 *   exp pos0 v1, v2, v3, v17 done
 *   exp param0 v5..v8 ; exp param1 v13..v16 ; exp param2 v9..v12
 *   s_endpgm */
uint32_t gcn3d_vs(uint32_t *p, uint32_t cap, uint32_t tipo)
{
    gcn_isa_t b;
    gcn_isa_iniciar(&b, p, cap);
    const uint8_t pos[4] = { 1, 2, 3, 17 }, cor[4] = { 5, 6, 7, 8 }, esp[4] = { 9, 10, 11, 12 }, tc[4] = { 13, 14, 15, 16 };
    if (tipo >= GCN3D_VS_V3) return 0;
    gcn_mubuf(&b, GCN_MUBUF_LOAD_FORMAT_XYZW, 1, 0, 0, GCN_CERO, 0, true, false);
    gcn_mubuf(&b, GCN_MUBUF_LOAD_FORMAT_XYZW, 5, 0, 4, GCN_CERO, 16, true, false);
    gcn_mubuf(&b, GCN_MUBUF_LOAD_FORMAT_XYZW, 9, 0, 4, GCN_CERO, 20, true, false);
    gcn_mubuf(&b, GCN_MUBUF_LOAD_FORMAT_XYZW, 13, 0, tipo == GCN3D_VS_V2 ? 0 : 8, GCN_CERO, 24, true, false);
    gcn_s_waitcnt(&b, GCN_ESPERA_VM0);
    gcn_vop1(&b, GCN_VOP1_RCP_F32, 17, GCN_V(4), 0);
    gcn_vop2(&b, GCN_VOP2_MUL_F32, 1, GCN_S(12), 1, 0);
    gcn_vop2(&b, GCN_VOP2_ADD_F32, 1, GCN_F_MENOS_UM, 1, 0);
    gcn_vop2(&b, GCN_VOP2_MUL_F32, 2, GCN_S(13), 2, 0);
    gcn_vop2(&b, GCN_VOP2_ADD_F32, 2, GCN_F_MENOS_UM, 2, 0);
    gcn_vop2(&b, GCN_VOP2_MUL_F32, 1, GCN_V(1), 17, 0);
    gcn_vop2(&b, GCN_VOP2_MUL_F32, 2, GCN_V(2), 17, 0);
    gcn_vop2(&b, GCN_VOP2_MUL_F32, 3, GCN_V(3), 17, 0);
    gcn_exp(&b, GCN_EXP_POS(0), 0xF, pos, true, false, false);
    gcn_exp(&b, GCN_EXP_PARAM(0), 0xF, cor, false, false, false);
    gcn_exp(&b, GCN_EXP_PARAM(1), 0xF, tc, false, false, false);
    gcn_exp(&b, GCN_EXP_PARAM(2), 0xF, esp, false, false, false);
    gcn_s_endpgm(&b);
    return b.erro ? 0 : b.n;
}

/* ---- D640: el VS de gpu3d v3 ----
 * Registros: v0 el índice; v1-v4 la posición; v5-v8 el color; v9-v12 las coordenadas; v13 el índice de la constante
 * que se carga; v14 de paso; v16-v31 la matriz en curso (cuatro columnas de cuatro); v32-v35 el recorte; v36-v39 neb_a
 * y neb_b; v40-v43 el color de la niebla; v44-v46 el ojo (v44 acaba siendo el factor); v48-v51 el especular; v52-v55
 * las coordenadas transformadas. */
#define K_MVP   0u
#define K_MV    4u
#define K_TEX   8u
#define K_NEB   12u
#define K_NEBC  13u
#define K_COR   14u
#define K_TC    15u

static void carga_const(gcn_isa_t *b, uint32_t vdst, uint32_t k)
{
    gcn_vop1(b, GCN_VOP1_MOV_B32, 13, GCN_INT(k), 0);
    gcn_mubuf(b, GCN_MUBUF_LOAD_FORMAT_XYZW, vdst, 13, 12, GCN_CERO, 0, true, false);
}

/* dst = fila «l» de la matriz de v16-v31 por el vector de x..x+3: m0*x + m4*y, + m8*z, + m12*w (el orden de «fila» en
 * gpu3d_v3.c, para que el redondeo sea el mismo). */
static void fila3(gcn_isa_t *b, uint32_t l, uint32_t x, uint32_t dst)
{
    gcn_vop2(b, GCN_VOP2_MUL_F32, dst, GCN_V(16 + l), x, 0);
    for (uint32_t c = 1; c < 4u; c++) {
        gcn_vop2(b, GCN_VOP2_MUL_F32, 14, GCN_V(16 + 4u * c + l), x + c, 0);
        gcn_vop2(b, GCN_VOP2_ADD_F32, dst, GCN_V(dst), 14, 0);
    }
}

uint32_t gcn3d_vs3(uint32_t *p, uint32_t cap, uint32_t var)
{
    gcn_isa_t b;
    gcn_isa_iniciar(&b, p, cap);
    uint32_t neb = var >> 3;
    const uint8_t pos[4] = { 32, 33, 34, 35 }, cor[4] = { 5, 6, 7, 8 }, esp[4] = { 48, 49, 50, 51 };
    if (var >= GCN3D_V3_VARIANTES) return 0;
    uint32_t t0 = var & GCN3D_V3_TEX_MAT ? 52u : 9u;
    const uint8_t tc[4] = { (uint8_t)t0, (uint8_t)(t0 + 1u), (uint8_t)(t0 + 2u), (uint8_t)(t0 + 3u) };
    gcn_mubuf(&b, GCN_MUBUF_LOAD_FORMAT_XYZW, 1, 0, 0, GCN_CERO, 0, true, false);
    if (var & GCN3D_V3_COR_CONST) carga_const(&b, 5, K_COR);
    else gcn_mubuf(&b, GCN_MUBUF_LOAD_FORMAT_XYZW, 5, 0, 4, GCN_CERO, 0, true, false);
    if (var & GCN3D_V3_TC_CONST) carga_const(&b, 9, K_TC);
    else gcn_mubuf(&b, GCN_MUBUF_LOAD_FORMAT_XYZW, 9, 0, 8, GCN_CERO, 0, true, false);
    for (uint32_t c = 0; c < 4u; c++) carga_const(&b, 16 + 4u * c, K_MVP + c);
    gcn_s_waitcnt(&b, GCN_ESPERA_VM0);
    for (uint32_t l = 0; l < 4u; l++) fila3(&b, l, 1, 32 + l);
    gcn_exp(&b, GCN_EXP_POS(0), 0xF, pos, true, false, false);
    for (uint32_t k = 0; k < 4u; k++) {      /* el color, a 0..1 (puede venir en float) */
        gcn_vop2(&b, GCN_VOP2_MAX_F32, 5 + k, GCN_CERO, 5 + k, 0);
        gcn_vop2(&b, GCN_VOP2_MIN_F32, 5 + k, GCN_F_UM, 5 + k, 0);
    }
    for (uint32_t k = 0; k < 3u; k++) gcn_vop1(&b, GCN_VOP1_MOV_B32, 48 + k, GCN_CERO, 0);
    gcn_vop1(&b, GCN_VOP1_MOV_B32, 51, GCN_F_UM, 0);
    if (neb) {
        for (uint32_t c = 0; c < 4u; c++) carga_const(&b, 16 + 4u * c, K_MV + c);
        carga_const(&b, 36, K_NEB);
        if (neb == 2u) carga_const(&b, 40, K_NEBC);
        gcn_s_waitcnt(&b, GCN_ESPERA_VM0);
        for (uint32_t l = 0; l < 3u; l++) fila3(&b, l, 1, 44 + l);
        for (uint32_t l = 0; l < 3u; l++) gcn_vop2(&b, GCN_VOP2_MUL_F32, 44 + l, GCN_V(44 + l), 44 + l, 0);
        gcn_vop2(&b, GCN_VOP2_ADD_F32, 44, GCN_V(44), 45, 0);
        gcn_vop2(&b, GCN_VOP2_ADD_F32, 44, GCN_V(44), 46, 0);
        gcn_vop1(&b, GCN_VOP1_SQRT_F32, 44, GCN_V(44), 0);           /* la distancia al ojo */
        gcn_vop2(&b, GCN_VOP2_MUL_F32, 44, GCN_V(44), 37, 0);
        gcn_vop2(&b, GCN_VOP2_SUB_F32, 44, GCN_V(36), 44, 0);        /* neb_a - d * neb_b */
        gcn_vop2(&b, GCN_VOP2_MAX_F32, 44, GCN_CERO, 44, 0);
        gcn_vop2(&b, GCN_VOP2_MIN_F32, 44, GCN_F_UM, 44, 0);
        if (neb == 1u) gcn_vop1(&b, GCN_VOP1_MOV_B32, 51, GCN_V(44), 0);
        else {
            gcn_vop2(&b, GCN_VOP2_SUB_F32, 14, GCN_F_UM, 44, 0);     /* 1 - f */
            for (uint32_t k = 0; k < 3u; k++) {
                gcn_vop2(&b, GCN_VOP2_MUL_F32, 5 + k, GCN_V(5 + k), 44, 0);
                gcn_vop2(&b, GCN_VOP2_MUL_F32, 48 + k, GCN_V(40 + k), 14, 0);
            }
        }
    }
    if (var & GCN3D_V3_TEX_MAT) {
        for (uint32_t c = 0; c < 4u; c++) carga_const(&b, 16 + 4u * c, K_TEX + c);
        gcn_s_waitcnt(&b, GCN_ESPERA_VM0);
        for (uint32_t l = 0; l < 4u; l++) fila3(&b, l, 9, 52 + l);
    }
    gcn_exp(&b, GCN_EXP_PARAM(0), 0xF, cor, false, false, false);
    gcn_exp(&b, GCN_EXP_PARAM(1), 0xF, tc, false, false, false);
    gcn_exp(&b, GCN_EXP_PARAM(2), 0xF, esp, false, false, false);
    gcn_s_endpgm(&b);
    return b.erro ? 0 : b.n;
}

void gcn3d_v3_consts(uint32_t c[GCN3D_V3_CONST_DW], const gcn3d_v3_transf_t *t)
{
    static const uint8_t desl[4] = { 16, 8, 0, 24 };   /* r g b a en 0xAARRGGBB */
    for (uint32_t i = 0; i < 16u; i++) {
        c[K_MVP * 4u + i] = t->mvp[i];
        c[K_MV * 4u + i] = t->mv[i];
        c[K_TEX * 4u + i] = t->tex ? t->tex[i] : (i % 5u ? 0u : F_UM);
    }
    c[K_NEB * 4u] = t->neb_a; c[K_NEB * 4u + 1u] = t->neb_b; c[K_NEB * 4u + 2u] = c[K_NEB * 4u + 3u] = 0;
    for (uint32_t k = 0; k < 4u; k++) {
        c[K_NEBC * 4u + k] = k < 3u ? gcn3d_f_razao((t->neb_cor >> desl[k]) & 0xFFu, 255) : 0u;
        c[K_COR * 4u + k] = gcn3d_f_razao((t->cor >> desl[k]) & 0xFFu, 255);
        c[K_TC * 4u + k] = t->tc ? t->tc[k] : (k == 3u ? F_UM : 0u);
    }
}

static void interp(gcn_isa_t *b, uint32_t vdst, uint32_t attr, uint32_t canais)
{
    for (uint32_t c = 0; c < canais; c++) {
        gcn_vintrp(b, GCN_INTERP_P1, vdst + c, 0, attr, c);
        gcn_vintrp(b, GCN_INTERP_P2, vdst + c, 1, attr, c);
    }
}

/* El PS. Con textura es el «ps_tex» de las pruebas de libdrm (probado en hardware de AMD) con el color y el especular
 * detrás:
 *   s_mov_b32 m0, s16                    la máscara de primitivas (tras los 16 SGPR de usuario)
 *   s_mov_b64 s[18:19], exec ; s_wqm_b64 exec, exec       los cuatro píxeles de cada grupo, para las derivadas
 *   v_interp_p1/p2 v2, v3 <- attr1.xy    u v
 *   image_sample v[4:7], v2, s[0:7], s[8:11] dmask:0xf
 *   s_mov_b64 exec, s[18:19] ; s_waitcnt vmcnt(0)
 *   v_interp v8..v11 <- attr0 (color) ; v12..v15 <- attr2 (especular y factor de niebla)
 *   v_mul_f32 v8..v11 por v4..v7 (o v_mov con «sustituir», o nada en el alfa) ; v_add_f32 v8..v10 += v12..v14
 *   niebla: v_mov v16..v18 <- s13..s15 ; c = (c - niebla) * factor + niebla
 *   alfa:   v_cmpx_<op>_f32 s12, v11     apaga en EXEC los que no pasan (la exportación lleva «vm»)
 *   v_cvt_pkrtz_f16_f32 x2 ; exp mrt0 v0, v1 done compr vm ; s_endpgm */
static uint32_t n_args(uint32_t func) { return func == GCN3D_CB_SUBST ? 1u : func == GCN3D_CB_INTERP ? 3u : 2u; }

bool gcn3d_comb_normalizar(gcn3d_comb_t *c)
{
    bool usa_const = false;
    if (c->rgb_func > GCN3D_CB_SUBTRAIR || c->a_func > GCN3D_CB_SUBTRAIR) return false;
    if ((c->rgb_esc != 1 && c->rgb_esc != 2 && c->rgb_esc != 4) || (c->a_esc != 1 && c->a_esc != 2 && c->a_esc != 4)) return false;
    for (uint32_t i = 0; i < 3u; i++) {
        if (i >= n_args(c->rgb_func)) c->rgb_f[i] = c->rgb_o[i] = 0;
        if (i >= n_args(c->a_func)) { c->a_f[i] = 0; c->a_o[i] = GCN3D_OPD_ALFA; }
        if (c->rgb_f[i] > GCN3D_FT_ANT || c->rgb_o[i] > GCN3D_OPD_INV_ALFA || c->a_f[i] > GCN3D_FT_ANT ||
            (c->a_o[i] != GCN3D_OPD_ALFA && c->a_o[i] != GCN3D_OPD_INV_ALFA)) return false;
        if (c->rgb_f[i] == GCN3D_FT_ANT) c->rgb_f[i] = GCN3D_FT_PRIM;
        if (c->a_f[i] == GCN3D_FT_ANT) c->a_f[i] = GCN3D_FT_PRIM;
        if ((i < n_args(c->rgb_func) && c->rgb_f[i] == GCN3D_FT_CONST) || (i < n_args(c->a_func) && c->a_f[i] == GCN3D_FT_CONST)) usa_const = true;
    }
    if (!usa_const) c->constante = 0;
    return true;
}

/* Un argumento de la combinación al VGPR «dst»: canal 0..3 del texel (v4..v7), del color (v8..v11) o de la constante
 * (literal), o su alfa, y «1 - x» si el operando lo pide. */
static void comb_arg(gcn_isa_t *b, uint32_t dst, uint32_t fonte, uint32_t opd, uint32_t canal, uint32_t constante)
{
    static const uint8_t desl[4] = { 16, 8, 0, 24 };   /* r g b a en 0xAARRGGBB */
    uint32_t ch = opd >= GCN3D_OPD_ALFA ? 3u : canal;
    if (fonte == GCN3D_FT_CONST)
        gcn_vop1(b, GCN_VOP1_MOV_B32, dst, GCN_LITERAL, gcn3d_f_razao((constante >> desl[ch]) & 0xFFu, 255));
    else
        gcn_vop1(b, GCN_VOP1_MOV_B32, dst, GCN_V((fonte == GCN3D_FT_TEX ? 4u : 8u) + ch), 0);
    if (opd == GCN3D_OPD_INV_COR || opd == GCN3D_OPD_INV_ALFA) gcn_vop2(b, GCN_VOP2_SUB_F32, dst, GCN_F_UM, dst, 0);
}

/* Un canal de la combinación: args en v16..v18, resultado en «dst» (v28..v31), saturado a 0..1. */
static void comb_canal(gcn_isa_t *b, uint32_t dst, uint32_t func, uint32_t esc, const uint8_t *f, const uint8_t *o, uint32_t canal, uint32_t constante)
{
    for (uint32_t i = 0; i < n_args(func); i++) comb_arg(b, 16 + i, f[i], o[i], canal, constante);
    switch (func) {
    case GCN3D_CB_SUBST:    gcn_vop1(b, GCN_VOP1_MOV_B32, dst, GCN_V(16), 0); break;
    case GCN3D_CB_MODULAR:  gcn_vop2(b, GCN_VOP2_MUL_F32, dst, GCN_V(16), 17, 0); break;
    case GCN3D_CB_SOMAR:    gcn_vop2(b, GCN_VOP2_ADD_F32, dst, GCN_V(16), 17, 0); break;
    case GCN3D_CB_SOMAR_S:  gcn_vop2(b, GCN_VOP2_ADD_F32, dst, GCN_V(16), 17, 0);
                            gcn_vop2(b, GCN_VOP2_ADD_F32, dst, GCN_LITERAL, dst, 0xBF000000u); break;   /* - 0,5 */
    case GCN3D_CB_INTERP:   gcn_vop2(b, GCN_VOP2_SUB_F32, dst, GCN_V(16), 17, 0);                       /* (a0 - a1) x a2 + a1 */
                            gcn_vop2(b, GCN_VOP2_MUL_F32, dst, GCN_V(dst), 18, 0);
                            gcn_vop2(b, GCN_VOP2_ADD_F32, dst, GCN_V(dst), 17, 0); break;
    default:                gcn_vop2(b, GCN_VOP2_SUB_F32, dst, GCN_V(16), 17, 0); break;
    }
    for (uint32_t e = esc; e > 1u; e >>= 1) gcn_vop2(b, GCN_VOP2_ADD_F32, dst, GCN_V(dst), dst, 0);
    gcn_vop2(b, GCN_VOP2_MAX_F32, dst, GCN_CERO, dst, 0);
    gcn_vop2(b, GCN_VOP2_MIN_F32, dst, GCN_F_UM, dst, 0);
}

uint32_t gcn3d_ps(uint32_t *p, uint32_t cap, uint32_t bits, uint32_t func_alfa)
{
    return bits & GCN3D_PS_COMB ? 0u : gcn3d_ps_comb(p, cap, bits, func_alfa, (const gcn3d_comb_t *)0);
}

uint32_t gcn3d_ps_comb(uint32_t *p, uint32_t cap, uint32_t bits, uint32_t func_alfa, const gcn3d_comb_t *k)
{
    /* pasa si alfa <func> ref; la instrucción compara ref (src0) con alfa (src1): se invierte el sentido. */
    static const uint8_t cmp[8] = { 0 /* f */, 4 /* gt */, 2 /* eq */, 6 /* ge */, 1 /* lt */, 5 /* lg */, 3 /* le */, 15 /* tru */ };
    gcn_isa_t b;
    gcn_isa_iniciar(&b, p, cap);
    const uint8_t sai[4] = { 0, 1, 0, 0 };   /* comprimida: v0 lleva r y g, v1 lleva b y a (como el ps_const de libdrm) */
    if (func_alfa > 7u || (bits & ~GCN3D_PS_TODOS)) return 0;
    if ((bits & GCN3D_PS_COMB) && (!k || !(bits & GCN3D_PS_TEX))) return 0;
    gcn_sop1(&b, GCN_SOP1_MOV_B32, GCN_M0, GCN_S(GCN3D_PS_USER_SGPR), 0);
    if (bits & GCN3D_PS_TEX) {
        gcn_sop1(&b, GCN_SOP1_MOV_B64, 18, GCN_EXEC_LO, 0);
        gcn_sop1(&b, GCN_SOP1_WQM_B64, GCN_EXEC_LO, GCN_EXEC_LO, 0);
        interp(&b, 2, 1, 2);
        gcn_mimg(&b, GCN_MIMG_SAMPLE, 4, 2, 0, 8, 0xF);
        gcn_sop1(&b, GCN_SOP1_MOV_B64, GCN_EXEC_LO, GCN_S(18), 0);
        gcn_s_waitcnt(&b, GCN_ESPERA_VM0);
    }
    interp(&b, 8, 0, 4);
    interp(&b, 12, 2, 4);
    if (bits & GCN3D_PS_COMB) {
        for (uint32_t c = 0; c < 3; c++) comb_canal(&b, 28 + c, k->rgb_func, k->rgb_esc, k->rgb_f, k->rgb_o, c, k->constante);
        comb_canal(&b, 31, k->a_func, k->a_esc, k->a_f, k->a_o, 3, k->constante);
        for (uint32_t c = 0; c < 4; c++) gcn_vop1(&b, GCN_VOP1_MOV_B32, 8 + c, GCN_V(28 + c), 0);
    } else if (bits & GCN3D_PS_TEX)
        for (uint32_t c = 0; c < 4; c++) {
            if (bits & (c < 3 ? GCN3D_PS_SUBST : GCN3D_PS_SUBST_A)) gcn_vop1(&b, GCN_VOP1_MOV_B32, 8 + c, GCN_V(4 + c), 0);
            else if (c < 3 || !(bits & GCN3D_PS_PREV_A)) gcn_vop2(&b, GCN_VOP2_MUL_F32, 8 + c, GCN_V(8 + c), 4 + c, 0);
        }
    for (uint32_t c = 0; c < 3; c++) gcn_vop2(&b, GCN_VOP2_ADD_F32, 8 + c, GCN_V(8 + c), 12 + c, 0);
    if (bits & GCN3D_PS_NEBLINA)
        for (uint32_t c = 0; c < 3; c++) {
            gcn_vop1(&b, GCN_VOP1_MOV_B32, 16 + c, GCN_S(13 + c), 0);
            gcn_vop2(&b, GCN_VOP2_SUB_F32, 8 + c, GCN_V(8 + c), 16 + c, 0);
            gcn_vop2(&b, GCN_VOP2_MUL_F32, 8 + c, GCN_V(8 + c), 15, 0);
            gcn_vop2(&b, GCN_VOP2_ADD_F32, 8 + c, GCN_V(8 + c), 16 + c, 0);
        }
    if (bits & GCN3D_PS_ALFA) gcn_vopc(&b, GCN_VOPC_CMPX_F32(cmp[func_alfa]), GCN_S(12), 11, 0);
    gcn_vop3(&b, GCN_VOP3_CVT_PKRTZ_F16_F32, 0, GCN_V(8), GCN_V(9), 0, 0);
    gcn_vop3(&b, GCN_VOP3_CVT_PKRTZ_F16_F32, 1, GCN_V(10), GCN_V(11), 0, 0);
    gcn_exp(&b, GCN_EXP_MRT(0), 0xF, sai, true, true, true);
    gcn_s_endpgm(&b);
    return b.erro ? 0 : b.n;
}

/* ------------------------------------------------------------------------------------------------ descriptores */

/* SQ_BUF_RSRC_WORD3: DST_SEL (0 cero, 1 uno, 4 x, 5 y, 6 z, 7 w) en 0, 3, 6 y 9; NUM_FORMAT en 12 (0 UNORM, 7 FLOAT);
 * DATA_FORMAT en 15 (10 8_8_8_8, 11 32_32, 14 32_32_32_32). */
#define SEL(x, y, z, w) ((uint32_t)(x) | (uint32_t)(y) << 3 | (uint32_t)(z) << 6 | (uint32_t)(w) << 9)

void gcn3d_vdesc(uint32_t d[4], uint64_t mc, uint32_t bytes, uint32_t passo, uint32_t fmt)
{
    d[0] = (uint32_t)mc;
    d[1] = ((uint32_t)(mc >> 32) & 0xFFFFu) | (passo & 0x3FFFu) << 16;
    d[2] = bytes;   /* en GFX8, con VMEM y sin SWIZZLE_ENABLE, NUM_RECORDS va en bytes (si_descriptors.c) */
    d[3] = fmt == GCN3D_FMT_BGRA8 ? SEL(6, 5, 4, 7) | 0u << 12 | 10u << 15 :
           fmt == GCN3D_FMT_RGBA8 ? SEL(4, 5, 6, 7) | 0u << 12 | 10u << 15 :
           fmt == GCN3D_FMT_FLOAT2 ? SEL(4, 5, 0, 1) | 7u << 12 | 11u << 15 :
           fmt == GCN3D_FMT_FLOAT3 ? SEL(4, 5, 6, 1) | 7u << 12 | 13u << 15 : SEL(4, 5, 6, 7) | 7u << 12 | 14u << 15;
}

uint32_t gcn3d_fmt_bytes(uint32_t fmt)
{
    return fmt == GCN3D_FMT_BGRA8 || fmt == GCN3D_FMT_RGBA8 ? 4u : fmt == GCN3D_FMT_FLOAT2 ? 8u : fmt == GCN3D_FMT_FLOAT3 ? 12u : 16u;
}

void gcn3d_tdesc(uint32_t d[8], uint64_t mc, uint32_t larg, uint32_t alt, uint32_t passo_px)
{
    d[0] = (uint32_t)(mc >> 8);
    d[1] = ((uint32_t)(mc >> 40) & 0xFFu) | 10u << 20;                    /* DATA_FORMAT 8_8_8_8, NUM_FORMAT UNORM */
    d[2] = ((larg - 1u) & 0x3FFFu) | ((alt - 1u) & 0x3FFFu) << 14 | 4u << 28;   /* PERF_MOD 4 (radeonsi) */
    d[3] = SEL(6, 5, 4, 7) | 8u << 20 | 9u << 28;                         /* B G R A en memoria; TILING_INDEX 8 (lineal); TYPE 2D */
    d[4] = ((passo_px - 1u) & 0x3FFFu) << 13;                             /* DEPTH 0, PITCH */
    d[5] = d[6] = d[7] = 0;
}

void gcn3d_sdesc(uint32_t d[4], uint32_t env_s, uint32_t env_t, bool lin_mag, bool lin_min)
{
    static const uint8_t env[3] = { 0 /* WRAP */, 2 /* CLAMP_LAST_TEXEL */, 1 /* MIRROR */ };
    d[0] = env[env_s > 2 ? 1 : env_s] | (uint32_t)env[env_t > 2 ? 1 : env_t] << 3 | 2u << 6 | 1u << 31;   /* COMPAT_MODE (GFX8) */
    d[1] = 0xF00u << 12;                                                  /* MIN_LOD 0, MAX_LOD 15 */
    d[2] = (lin_mag ? 1u : 0u) << 20 | (lin_min ? 1u : 0u) << 22 | 1u << 29 | 1u << 30 | 1u << 31;   /* sin mipmaps; DISABLE_LSB_CEIL, FILTER_PREC_FIX, ANISO_OVERRIDE */
    d[3] = 0;
}

/* ------------------------------------------------------------------------------------------------ el estado */

#define TL_SEM_JANELA 0x80000000u
#define RSRC1_VS  (0x002C0000u | 2u << 6 | 4u)    /* 20 VGPR, 24 SGPR, FLOAT_MODE 0xC0, DX10_CLAMP; VGPR_COMP_CNT 0 */
#define RSRC1_VS3 (0x002C0000u | 2u << 6 | 13u)   /* D640: 56 VGPR (el VS de v3 usa hasta v55) */
#define RSRC1_PS  (0x002C0000u | 2u << 6 | 7u)    /* 32 VGPR (la combinación general usa hasta v31) */

typedef struct { uint16_t reg; uint32_t valor; } par_t;
/* Como la tabla del triángulo de la D634 (gcn_tri.c, probada en el 745 G3) sin lo que depende del destino o del dibujo. */
static const par_t fixos[] = {
    { 0xA000u, 0 }, { 0xA001u, 0 }, { 0xA002u, 0 }, { 0xA003u, 0 }, { 0xA004u, 0 }, { 0xA005u, 0 },   /* DB_RENDER_CONTROL..DB_HTILE_DATA_BASE */
    { 0xA00Au, 0 }, { 0xA00Bu, F_UM },                       /* DB_STENCIL_CLEAR, DB_DEPTH_CLEAR */
    { 0xA10Bu, 0 }, { 0xA10Cu, 0 }, { 0xA10Du, 0 },          /* DB_STENCIL_CONTROL, DB_STENCILREFMASK(_BF) */
    { 0xA201u, 0x00110000u },                                /* DB_EQAA */
    { 0xA2AFu, 0 }, { 0xA2DCu, 0x0000AA00u },                /* DB_HTILE_SURFACE, DB_ALPHA_TO_MASK */
    { 0xA00Cu, 0 }, { 0xA080u, 0 }, { 0xA081u, TL_SEM_JANELA }, { 0xA083u, 0x0000FFFFu }, { 0xA08Cu, 0xAAAAAAAAu },
    { 0xA090u, TL_SEM_JANELA },
    { 0xA0B4u, 0 }, { 0xA0B5u, F_UM },                       /* PA_SC_VPORT_ZMIN/ZMAX_0 */
    { 0xA204u, 0x0C000000u }, { 0xA205u, 0 }, { 0xA08Du, 0 },   /* PA_CL_CLIP_CNTL, PA_SU_SC_MODE_CNTL, PA_SU_HARDWARE_SCREEN_OFFSET */
    { GCN_mmPA_SC_RASTER_CONFIG, 0x00000002u }, { GCN_mmPA_SC_RASTER_CONFIG_1, 0 },
    { 0xA206u, 0x0000043Fu }, { 0xA207u, 0 }, { 0xA208u, 0 }, { 0xA20Bu, 0 },
    { 0xA280u, 0x00080008u }, { 0xA282u, 0x00000008u }, { 0xA292u, 0x00000002u }, { 0xA293u, GCN_SC_MODE_CNTL_1_LINEAL },
    { 0xA2F7u, 0 }, { 0xA2F8u, 0 }, { 0xA2F9u, 0x0000002Du },
    { 0xA2FAu, F_UM }, { 0xA2FBu, F_UM }, { 0xA2FCu, F_UM }, { 0xA2FDu, F_UM },
    { 0xA30Eu, 0xFFFFFFFFu }, { 0xA30Fu, 0xFFFFFFFFu },
    { 0xA100u, 0xFFFFFFFFu }, { 0xA101u, 0 }, { 0xA102u, 0 }, { 0xA284u, 0 }, { 0xA290u, 0 }, { 0xA291u, 0x00002040u },
    { 0xA2A1u, 0 }, { 0xA2A5u, 0 }, { GCN_mmIA_MULTI_VGT_PARAM, 0x2010007Fu }, { 0xA29Bu, 0x00000002u },
    { 0xA2ADu, 0 }, { 0xA2AEu, 0 }, { 0xA2D5u, 0 }, { GCN_mmVGT_LS_HS_CONFIG, 0 }, { 0xA2DBu, 0 },
    { 0xA2E5u, 0 }, { 0xA2E6u, 0 }, { 0xA316u, 14u }, { 0xA317u, 16u },
    /* Del VS al PS: tres parámetros (color, coordenadas de textura y especular), interpolados con perspectiva al centro. */
    { 0xA191u, 0 }, { 0xA192u, 1 }, { 0xA193u, 2 },          /* SPI_PS_INPUT_CNTL_0..2: OFFSET = parámetro */
    { 0xA1B1u, 2u << 1 },                                    /* SPI_VS_OUT_CONFIG: VS_EXPORT_COUNT = 3 - 1 */
    { 0xA1B3u, 0x00000002u }, { 0xA1B4u, 0x00000002u }, { 0xA1B5u, 0 }, { 0xA1B6u, 3u }, { 0xA1B8u, 0 }, { 0xA1BAu, 0 },
    { 0xA1C3u, 0x00000004u }, { 0xA1C4u, 0 }, { 0xA1C5u, 0x00000004u },
    { 0xA08Fu, 0x0000000Fu }, { 0xA202u, 0x00CC0010u },      /* CB_SHADER_MASK, CB_COLOR_CONTROL */
    { 0xA105u, 0 }, { 0xA106u, 0 }, { 0xA107u, 0 }, { 0xA108u, 0 },   /* CB_BLEND_RED..ALPHA */
    { 0xA32Bu, 0 }, { 0xA33Au, 0 }, { 0xA349u, 0 }, { 0xA358u, 0 }, { 0xA367u, 0 }, { 0xA376u, 0 }, { 0xA385u, 0 },
    { 0x2C07u, 0x0000FFFFu }, { 0x2C46u, 0x0000FFFFu }, { 0x2C47u, 0 },   /* RSRC3 con todas las CU; LATE_ALLOC_VS */
};
#define N_FIXOS ((uint32_t)(sizeof fixos / sizeof fixos[0]))

bool gcn3d_base(gcn_pm4_t *b)
{
    if (!gcn_pm4_controle_contexto(b)) return false;
    for (uint32_t i = 0; i < N_FIXOS; i++)
        if (!gcn_pm4_reg_idx(b, fixos[i].reg, gcn_tri_idx(fixos[i].reg), fixos[i].valor)) return false;
    return true;
}

static bool alvo_ok(const gcn3d_alvo_t *a)
{
    return a && a->larg && a->alt && a->larg <= a->passo_px && a->alt <= a->alt_buf && a->passo_px <= 16384u && a->alt_buf <= 16384u &&
           !(a->passo_px & 63u) && !(a->alt_buf & 7u) && !(a->cor_mc & 0xFFu) && !(a->cor_mc >> 40) &&
           !(a->z_mc & 0xFFu) && !(a->z_mc >> 40) && (!a->z_mc || a->zbits == 16u || a->zbits == 24u);
}

/* La ventana de los vértices ya en la pantalla: de [-1, 1] a [0, W] y [0, H] (y = -1 arriba), z tal cual; y 2/W y 2/H
 * para el VS fijo. */
static bool vista_fixa(gcn_pm4_t *b, const gcn3d_alvo_t *a)
{
    const uint32_t vp[6] = { gcn3d_f_razao(a->larg, 2), gcn3d_f_razao(a->larg, 2), gcn3d_f_razao(a->alt, 2), gcn3d_f_razao(a->alt, 2), F_UM, 0 };
    const uint32_t k[2] = { gcn3d_f_razao(2, a->larg), gcn3d_f_razao(2, a->alt) };
    return gcn_pm4_regs(b, 0xA10Fu, vp, 6) && gcn_pm4_regs(b, 0x2C4Cu + 12u, k, 2);
}

bool gcn3d_alvo(gcn_pm4_t *b, const gcn3d_alvo_t *a)
{
    if (!alvo_ok(a)) { b->erro = true; return false; }
    uint32_t base = (uint32_t)(a->cor_mc >> 8), fatia = a->passo_px * a->alt_buf / 64u - 1u, br = a->alt << 16 | a->larg;
    /* CB 0: 8_8_8_8 UNORM lineal alineado (índice 8), BLEND_CLAMP y SIMPLE_FLOAT; COMP_SWAP ALT = B G R A en memoria. */
    const uint32_t cb[13] = { base, a->passo_px / 8u - 1u, fatia, 0, a->rgba ? 0x00028028u : 0x00028828u, 0x00000108u, 0,
                              base, 0, base, fatia, 0, 0 };
    if (!gcn_pm4_regs(b, GCN_mmCB_COLOR0_BASE, cb, 13)) return false;
    if (a->z_mc) {
        uint32_t zb = (uint32_t)(a->z_mc >> 8);
        /* DB_DEPTH_INFO: ADDR5_SWIZZLE_MASK 1, ARRAY_MODE 2 (1D en mosaico fino), PIPE_CONFIG P2; DB_Z_INFO: formato,
         * TILE_SPLIT 5 (2 KB: el modo 5 de la tabla de Carrizo) y ZRANGE_PRECISION; sin HiZ ni plantilla. */
        const uint32_t db[9] = { 0x00000021u, (a->zbits == 16u ? 1u : 2u) | 5u << 13 | 1u << 31, 0, zb, zb, zb, zb,
                                 (a->passo_px / 8u - 1u) | (a->alt_buf / 8u - 1u) << 11, fatia };
        if (!gcn_pm4_regs(b, 0xA00Fu, db, 9)) return false;
    } else {
        const uint32_t db[2] = { 0, 0 };
        if (!gcn_pm4_regs(b, 0xA010u, db, 2)) return false;
    }
    if (!vista_fixa(b, a)) return false;
    /* Los cuatro recortes al tamaño visible: ningún estado puede escribir fuera de la memoria del destino (D634). */
    const uint32_t vs[2] = { TL_SEM_JANELA, br };
    return gcn_pm4_reg(b, 0xA00Du, br) && gcn_pm4_reg(b, 0xA082u, br) && gcn_pm4_reg(b, 0xA091u, br) && gcn_pm4_regs(b, 0xA094u, vs, 2);
}

/* ---- D640: gpu3d v3 ---- */

bool gcn3d_v3_raster(gcn_pm4_t *b, const uint32_t escala[3], const uint32_t desloc[3], uint32_t descarte, bool inv)
{
    /* PA_CL_CLIP_CNTL: recorte en x, y y z con el volumen de GL (sin DX_CLIP_SPACE_DEF) y los atributos recortados
     * linealmente (DX_LINEAR_ATTR_CLIP_ENA, como radeonsi). PA_SU_SC_MODE_CNTL: FACE = 1 (la cara de delante es la de
     * las agujas del reloj) y CULL_FRONT (bit 0) o CULL_BACK (bit 1): con la y hacia abajo, el área > 0 de abi.h es la
     * de delante (el mismo convenio que confirmó la HD 4500 en la D457; la autoprueba v3 lo comprueba en cada encendido). */
    const uint32_t vp[6] = { escala[0], desloc[0], escala[1], desloc[1], escala[2], desloc[2] };
    uint32_t pos = inv ? 2u : 1u, neg = inv ? 1u : 2u;
    if (descarte > 2u) { b->erro = true; return false; }
    return gcn_pm4_reg(b, 0xA204u, 1u << 24) && gcn_pm4_regs(b, 0xA10Fu, vp, 6) &&
           gcn_pm4_reg(b, 0xA205u, 1u << 2 | (descarte == 1u ? pos : descarte == 2u ? neg : 0u));
}

bool gcn3d_v3_sair(gcn_pm4_t *b, const gcn3d_alvo_t *a)
{
    if (!alvo_ok(a)) { b->erro = true; return false; }
    return gcn_pm4_reg(b, 0xA204u, 0x0C000000u) && gcn_pm4_reg(b, 0xA205u, 0) && vista_fixa(b, a);
}

bool gcn3d_desenho3(gcn_pm4_t *b, const gcn3d_v3_atrib_t at[3], uint64_t const_mc, uint32_t modo, uint32_t n, uint64_t idx_mc, uint32_t idx_max)
{
    static const uint8_t prim[3] = { GCN_PRIM_TRIANGULOS, GCN_PRIM_TIRA, GCN_PRIM_ABANICO };
    uint32_t d[16];
    if (n < 3u || n > 65535u || modo > 2u || (modo == 0u && n % 3u) || (const_mc & 3u) || (const_mc >> 40) || !const_mc || !at[0].bytes) { b->erro = true; return false; }
    for (uint32_t i = 0; i < 3u; i++) {
        if (!at[i].bytes) { d[4u * i] = d[4u * i + 1u] = d[4u * i + 2u] = d[4u * i + 3u] = 0; continue; }
        if ((at[i].mc & 3u) || (at[i].mc >> 40) || (at[i].passo & 3u) || at[i].passo > 252u || at[i].fmt > GCN3D_FMT_RGBA8 ||
            at[i].bytes < gcn3d_fmt_bytes(at[i].fmt)) { b->erro = true; return false; }
        gcn3d_vdesc(d + 4u * i, at[i].mc, at[i].bytes, at[i].passo, at[i].fmt);
    }
    gcn3d_vdesc(d + 12, const_mc, GCN3D_V3_CONST_BYTES, 16, GCN3D_FMT_FLOAT4);
    return gcn_pm4_regs(b, 0x2C4Cu, d, 16) && gcn_pm4_reg_idx(b, GCN_mmVGT_PRIMITIVE_TYPE, 1, prim[modo]) &&
           (idx_mc ? gcn_pm4_desenhar_idx(b, idx_mc, idx_max, n) : gcn_pm4_desenhar(b, n));
}

bool gcn3d_estado(gcn_pm4_t *b, const gcn3d_alvo_t *a, const gcn3d_estado_t *e, const gcn3d_progs_t *pr, uint32_t vs_tipo)
{
    /* G3D_F_* -> CB_BLEND0_CONTROL: 0 ZERO, 1 ONE, 2 SRC_COLOR, 3 1-SRC_COLOR, 4 SRC_ALPHA, 5 1-SRC_ALPHA, 6 DST_ALPHA,
     * 7 1-DST_ALPHA, 8 DST_COLOR, 9 1-DST_COLOR, 10 SRC_ALPHA_SATURATE. */
    static const uint8_t fat[11] = { 0, 1, 4, 5, 2, 3, 8, 9, 6, 7, 10 }, eq[3] = { 0, 1, 4 };
    if (!alvo_ok(a) || !e || !pr || vs_tipo >= GCN3D_N_VS || e->z_func > 7u || e->orig_rgb > 10u || e->dest_rgb > 10u || e->orig_a > 10u ||
        e->dest_a > 10u || e->eq_rgb > 2u || e->eq_a > 2u || ((pr->vs_mc | pr->ps_mc) & 0xFFu) || ((pr->vs_mc | pr->ps_mc) >> 40)) {
        b->erro = true;
        return false;
    }
    bool z = a->z_mc && e->z_teste;
    uint32_t mez = !e->mezcla ? 0u : 1u << 30 | 1u << 29 | fat[e->orig_rgb] | (uint32_t)eq[e->eq_rgb] << 5 | (uint32_t)fat[e->dest_rgb] << 8 |
                   (uint32_t)fat[e->orig_a] << 16 | (uint32_t)eq[e->eq_a] << 21 | (uint32_t)fat[e->dest_a] << 24;
    /* La tijera, dentro del destino (si queda vacía, un recorte vacío: no se dibuja nada). */
    uint32_t x0 = 0, y0 = 0, x1 = a->larg, y1 = a->alt;
    if (e->tijera) {
        x0 = e->tx < a->larg ? e->tx : a->larg; y0 = e->ty < a->alt ? e->ty : a->alt;
        x1 = (uint32_t)e->tx + e->tl < a->larg ? (uint32_t)e->tx + e->tl : a->larg;
        y1 = (uint32_t)e->ty + e->ta < a->alt ? (uint32_t)e->ty + e->ta : a->alt;
        if (x1 < x0) x1 = x0;
        if (y1 < y0) y1 = y0;
    }
    const uint32_t tj[2] = { TL_SEM_JANELA | y0 << 16 | x0, y1 << 16 | x1 };
    const uint32_t vsp[2] = { (uint32_t)(pr->vs_mc >> 8), (uint32_t)(pr->vs_mc >> 40) }, psp[2] = { (uint32_t)(pr->ps_mc >> 8), (uint32_t)(pr->ps_mc >> 40) };
    const uint32_t vsr[2] = { vs_tipo >= GCN3D_VS_V3 ? RSRC1_VS3 : RSRC1_VS, (vs_tipo >= GCN3D_VS_V3 ? GCN3D_VS3_USER_SGPR : GCN3D_VS_USER_SGPR) << 1 }, psr[2] = { RSRC1_PS, GCN3D_PS_USER_SGPR << 1 };
    const uint32_t ud[4] = { e->ref_alfa_f, e->neblina_f[0], e->neblina_f[1], e->neblina_f[2] };
    return gcn_pm4_reg(b, 0xA200u, z ? 2u | (e->z_escrita ? 4u : 0u) | (uint32_t)e->z_func << 4 : 0u) &&          /* DB_DEPTH_CONTROL */
           gcn_pm4_reg(b, 0xA203u, 0x10u | (e->ps & GCN3D_PS_ALFA ? 0x40u : 0u)) &&                             /* DB_SHADER_CONTROL: KILL_ENABLE */
           gcn_pm4_reg(b, 0xA1E0u, mez) && gcn_pm4_reg(b, 0xA08Eu, e->mascara_cor & 0xFu) && gcn_pm4_regs(b, 0xA094u, tj, 2) &&
           gcn_pm4_regs(b, GCN_mmSPI_SHADER_PGM_LO_VS, vsp, 2) && gcn_pm4_regs(b, 0x2C4Au, vsr, 2) &&
           gcn_pm4_regs(b, GCN_mmSPI_SHADER_PGM_LO_PS, psp, 2) && gcn_pm4_regs(b, 0x2C0Au, psr, 2) && gcn_pm4_regs(b, 0x2C0Cu + 12u, ud, 4);
}

bool gcn3d_invalidar_sombras(gcn_pm4_t *b)
{
    if (b->erro || GCN3D_INV_DW > b->cap - b->n) { b->erro = true; return false; }
    b->p[b->n++] = GCN_PM4(GCN_PM4_SURFACE_SYNC, 3);
    b->p[b->n++] = 1u << 29 | 1u << 27;   /* CP_COHER_CNTL: SH_ICACHE_ACTION_ENA | SH_KCACHE_ACTION_ENA */
    b->p[b->n++] = 0xFFFFFFFFu;           /* CP_COHER_SIZE: todo */
    b->p[b->n++] = 0;                     /* CP_COHER_BASE */
    b->p[b->n++] = 0x0000000Au;           /* intervalo de sondeo */
    return true;
}

bool gcn3d_textura(gcn_pm4_t *b, const uint32_t t[8], const uint32_t s[4])
{
    return gcn_pm4_regs(b, 0x2C0Cu, t, 8) && gcn_pm4_regs(b, 0x2C0Cu + 8u, s, 4);
}

bool gcn3d_desenho(gcn_pm4_t *b, uint64_t mc, uint32_t nvert, uint32_t vs_tipo)
{
    if (!nvert || nvert % 3u || vs_tipo >= GCN3D_VS_V3 || (mc & 3u) || (mc >> 40)) { b->erro = true; return false; }
    uint32_t passo = gcn3d_vert_bytes(vs_tipo), bytes = nvert * passo, d[12];
    gcn3d_vdesc(d, mc, bytes, passo, GCN3D_FMT_FLOAT4);
    gcn3d_vdesc(d + 4, mc, bytes, passo, GCN3D_FMT_BGRA8);
    gcn3d_vdesc(d + 8, mc, bytes, passo, GCN3D_FMT_FLOAT2);
    return gcn_pm4_regs(b, 0x2C4Cu, d, 12) && gcn_pm4_reg_idx(b, GCN_mmVGT_PRIMITIVE_TYPE, 1, GCN_PRIM_TRIANGULOS) && gcn_pm4_desenhar(b, nvert);
}

/* ------------------------------------------------------------------------------------------------ la escena */

#define COR_LISO   0xFFC00000u   /* el segundo triángulo: rojo */
#define COR_QUAD   0xFF00C000u   /* el cuadrado con Z: verde */
#define COR_MEZ    0x800000FFu   /* el cuadrado mezclado: azul, alfa 128 */
#define COR_ALFA_NAO 0x40FF00FFu  /* alfa 64: la prueba de alfa (> 0,5) lo descarta */
#define COR_ALFA_SIM 0xC0FFFF00u  /* alfa 192: pasa; amarillo */
#define Z_MEIO     0x3F000000u   /* 0,5 */
#define Z_625      0x3F200000u
#define Z_75       0x3F400000u
#define Z_25       0x3E800000u

void gcn3d_cena_textura(uint32_t *t)
{
    for (uint32_t j = 0; j < GCN3D_CENA_TEX; j++)
        for (uint32_t i = 0; i < GCN3D_CENA_TEX; i++)
            t[j * GCN3D_CENA_TEX + i] = 0xFF000000u | (i * 36u) << 16 | (j * 36u) << 8 | (((i ^ j) & 1u) ? 255u : 0u);
}

static void vt(uint32_t *v, uint32_t x, uint32_t y, uint32_t z, uint32_t cor)
{
    v[0] = gcn3d_f_razao(x, 1); v[1] = gcn3d_f_razao(y, 1); v[2] = z; v[3] = F_UM; v[4] = cor; v[5] = 0;
    v[6] = gcn3d_f_razao(x, GCN3D_CENA_LADO); v[7] = gcn3d_f_razao(y, GCN3D_CENA_LADO);
}

static void quad(uint32_t *v, uint32_t x0, uint32_t y0, uint32_t x1, uint32_t y1, uint32_t z, uint32_t cor)
{
    vt(v, x0, y0, z, cor); vt(v + 8, x1, y0, z, cor); vt(v + 16, x0, y1, z, cor);
    vt(v + 24, x0, y1, z, cor); vt(v + 32, x1, y0, z, cor); vt(v + 40, x1, y1, z, cor);
}

void gcn3d_cena_vertices(uint32_t *v, gcn3d_cena_des_t d[GCN3D_CENA_DESENHOS])
{
    const uint32_t L = GCN3D_CENA_LADO;
    vt(v, 0, 0, Z_MEIO, 0xFFFFFFFFu); vt(v + 8, L, 0, Z_MEIO, 0xFFFFFFFFu); vt(v + 16, 0, L, Z_MEIO, 0xFFFFFFFFu);
    vt(v + 24, L, L, Z_75, COR_LISO); vt(v + 32, 0, L, Z_75, COR_LISO); vt(v + 40, L, 0, Z_75, COR_LISO);
    quad(v + 48, 16, 16, 48, 48, Z_625, COR_QUAD);
    quad(v + 96, 8, 40, 24, 56, Z_25, COR_MEZ);
    quad(v + 144, 40, 4, 56, 12, Z_25, COR_ALFA_NAO);
    quad(v + 192, 40, 12, 56, 20, Z_25, COR_ALFA_SIM);
    quad(v + 240, 4, 4, 12, 12, Z_25, 0xFFFFFFFFu);
    for (uint32_t i = 30; i < 36; i++) v[i * 8u + 5u] = 0x80000000u;   /* el factor de niebla: 128/255 */
    d[0] = (gcn3d_cena_des_t){ 0, 3, true, true, false, false, false };
    d[1] = (gcn3d_cena_des_t){ 3, 3, false, true, false, false, false };
    d[2] = (gcn3d_cena_des_t){ 6, 6, false, true, false, false, false };
    d[3] = (gcn3d_cena_des_t){ 12, 6, false, false, true, false, false };
    d[4] = (gcn3d_cena_des_t){ 18, 6, false, false, false, true, false };
    d[5] = (gcn3d_cena_des_t){ 24, 6, false, false, false, true, false };
    d[6] = (gcn3d_cena_des_t){ 30, 6, false, false, false, false, true };
}

static uint32_t misturar(uint32_t orig, uint32_t dest, uint32_t alfa)
{
    uint32_t r = 0;
    for (uint32_t s = 0; s < 24u; s += 8u) {
        uint32_t o = (orig >> s) & 0xFFu, d = (dest >> s) & 0xFFu;
        r |= ((o * alfa + d * (255u - alfa) + 127u) / 255u) << s;
    }
    return r;
}

/* zona: 0 textura, 1 liso, 2 cuadrado con Z, 3 mezcla, 4 alfa descartado, 5 alfa que pasa, 6 niebla. lado: 0 = la diagonal es del primer triángulo, 1 = del segundo. */
static uint32_t pixel_ref(uint32_t x, uint32_t y, uint32_t lado, uint32_t *zona)
{
    uint32_t s = x + y + 1u, c;
    bool a = s < GCN3D_CENA_LADO || (s == GCN3D_CENA_LADO && !lado);
    if (a) { c = 0x00FFFFFFu & (0xFF000000u | ((x >> 3) * 36u) << 16 | ((y >> 3) * 36u) << 8 | ((((x >> 3) ^ (y >> 3)) & 1u) ? 255u : 0u)); *zona = 0; }
    else { c = COR_LISO & 0x00FFFFFFu; *zona = 1; }
    if (!a && x >= 16u && x < 48u && y >= 16u && y < 48u) { c = COR_QUAD & 0x00FFFFFFu; *zona = 2; }
    if (x >= 8u && x < 24u && y >= 40u && y < 56u) { c = misturar(COR_MEZ & 0x00FFFFFFu, c, COR_MEZ >> 24); *zona = 3; }
    if (x >= 40u && x < 56u && y >= 4u && y < 12u) *zona = 4;
    if (x >= 40u && x < 56u && y >= 12u && y < 20u) { c = COR_ALFA_SIM & 0x00FFFFFFu; *zona = 5; }
    if (x >= 4u && x < 12u && y >= 4u && y < 12u) { c = misturar(0x00FFFFFFu, GCN3D_CENA_NEBLINA, 128u); *zona = 6; }
    return c;
}

void gcn3d_cena_referencia(uint32_t *a, uint32_t *b)
{
    uint32_t z;
    for (uint32_t y = 0; y < GCN3D_CENA_LADO; y++)
        for (uint32_t x = 0; x < GCN3D_CENA_LADO; x++) {
            a[y * GCN3D_CENA_LADO + x] = pixel_ref(x, y, 0, &z);
            b[y * GCN3D_CENA_LADO + x] = pixel_ref(x, y, 1, &z);
        }
}

static bool perto(uint32_t p, uint32_t q)
{
    for (uint32_t s = 0; s < 24u; s += 8u) {
        int d = (int)((p >> s) & 0xFFu) - (int)((q >> s) & 0xFFu);
        if (d < -GCN3D_CENA_TOL || d > GCN3D_CENA_TOL) return false;
    }
    return true;
}

static bool pixel_ok(const uint32_t *px, uint32_t x, uint32_t y, uint32_t *esp, uint32_t *zona)
{
    uint32_t z2, p = px[y * GCN3D_CENA_LADO + x] & 0x00FFFFFFu, a = pixel_ref(x, y, 0, zona), c = pixel_ref(x, y, 1, &z2);
    *esp = a;
    return perto(p, a) || perto(p, c);
}

void gcn3d_cena_comparar(const uint32_t *px, gcn3d_cena_res_t *r)
{
    *r = (gcn3d_cena_res_t){ 0 };
    for (uint32_t y = 0; y < GCN3D_CENA_LADO; y++)
        for (uint32_t x = 0; x < GCN3D_CENA_LADO; x++) {
            uint32_t esp, zona;
            if (pixel_ok(px, x, y, &esp, &zona)) { r->iguais++; continue; }
            if (!r->diferentes++) { r->x = x; r->y = y; r->lido = px[y * GCN3D_CENA_LADO + x] & 0x00FFFFFFu; r->esperado = esp; }
            if ((px[y * GCN3D_CENA_LADO + x] & 0x00FFFFFFu) == GCN3D_CENA_FUNDO) r->fundo++;
            r->por_zona[zona < 7u ? zona : 6u]++;
        }
    r->bem = r->diferentes == 0;
}

void gcn3d_cena_linha(const uint32_t *px, uint32_t fila, char t[33])
{
    for (uint32_t i = 0; i < 32u; i++) {
        uint32_t esp, zona, mal = 0;
        for (uint32_t dy = 0; dy < 4u; dy++)
            for (uint32_t dx = 0; dx < 2u; dx++)
                if (!pixel_ok(px, i * 2u + dx, (fila & 15u) * 4u + dy, &esp, &zona)) mal++;
        t[i] = mal ? 'X' : '.';
    }
    t[32] = 0;
}
