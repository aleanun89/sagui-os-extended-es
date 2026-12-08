// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_isa.c - codificador de la ISA de GCN 3 (gfx8) para los sombreadores de la r3c (D618). Ver gcn_isa.h.
 * Código propio; los formatos se comprueban con los bytes esperados de las pruebas de MC de LLVM 17. */
#include "gcn_isa.h"

#define SEM_W1 ((const uint32_t *)0)   /* instrucción de una sola palabra */

void gcn_isa_iniciar(gcn_isa_t *b, uint32_t *p, uint32_t cap)
{
    b->p = p; b->n = 0; b->cap = cap; b->erro = false;
}

static bool cabe(gcn_isa_t *b, uint32_t n)
{
    if (b->erro || n > b->cap - b->n) { b->erro = true; return false; }
    return true;
}

static bool falha(gcn_isa_t *b) { b->erro = true; return false; }

/* Una o dos palabras más el literal si «src» lo pide. */
static bool emitir(gcn_isa_t *b, uint32_t w0, const uint32_t *w1, bool literal, uint32_t lit)
{
    if (!cabe(b, 1u + (w1 ? 1u : 0u) + (literal ? 1u : 0u))) return false;
    b->p[b->n++] = w0;
    if (w1) b->p[b->n++] = *w1;
    if (literal) b->p[b->n++] = lit;
    return true;
}

static bool sopp(gcn_isa_t *b, uint32_t op, uint32_t simm16)
{
    if (simm16 > 0xFFFFu) return falha(b);
    return emitir(b, 0xBF800000u | op << 16 | simm16, SEM_W1, false, 0);
}

bool gcn_s_endpgm(gcn_isa_t *b) { return sopp(b, 0x01u, 0); }
bool gcn_s_waitcnt(gcn_isa_t *b, uint32_t simm16) { return sopp(b, 0x0Cu, simm16); }
bool gcn_s_nop(gcn_isa_t *b, uint32_t simm16) { return sopp(b, 0x00u, simm16); }

/* Un origen de 9 bits: SGPR, constante, literal o VGPR. */
static bool origem_ok(uint32_t s) { return s < 512u && s != 0xFAu && s != 0xFBu; }

bool gcn_sop1(gcn_isa_t *b, uint32_t op, uint32_t sdst, uint32_t ssrc0, uint32_t literal)
{
    if (op > 0xFFu || sdst > 127u || ssrc0 > 255u) return falha(b);
    return emitir(b, 0xBE800000u | sdst << 16 | op << 8 | ssrc0, SEM_W1, ssrc0 == GCN_LITERAL, literal);
}

bool gcn_vop1(gcn_isa_t *b, uint32_t op, uint32_t vdst, uint32_t src0, uint32_t literal)
{
    if (op > 0xFFu || vdst > 255u || !origem_ok(src0)) return falha(b);
    return emitir(b, 0x7E000000u | vdst << 17 | op << 9 | src0, SEM_W1, src0 == GCN_LITERAL, literal);
}

bool gcn_vop2(gcn_isa_t *b, uint32_t op, uint32_t vdst, uint32_t src0, uint32_t vsrc1, uint32_t literal)
{
    if (op > 0x3Eu || vdst > 255u || vsrc1 > 255u || !origem_ok(src0)) return falha(b);
    return emitir(b, op << 25 | vdst << 17 | vsrc1 << 9 | src0, SEM_W1, src0 == GCN_LITERAL, literal);
}

bool gcn_vopc(gcn_isa_t *b, uint32_t op, uint32_t src0, uint32_t vsrc1, uint32_t literal)
{
    if (op > 0xFFu || vsrc1 > 255u || !origem_ok(src0)) return falha(b);
    return emitir(b, 0x7C000000u | op << 17 | vsrc1 << 9 | src0, SEM_W1, src0 == GCN_LITERAL, literal);
}

bool gcn_vop3(gcn_isa_t *b, uint32_t op, uint32_t vdst, uint32_t src0, uint32_t src1, uint32_t src2, uint32_t neg)
{
    if (op > 0x3FFu || vdst > 255u || !origem_ok(src0) || !origem_ok(src1) || !origem_ok(src2) || neg > 7u ||
        src0 == GCN_LITERAL || src1 == GCN_LITERAL || src2 == GCN_LITERAL)
        return falha(b);
    uint32_t w1 = src0 | src1 << 9 | src2 << 18 | neg << 29;
    return emitir(b, 0xD0000000u | op << 16 | vdst, &w1, false, 0);
}

bool gcn_vintrp(gcn_isa_t *b, uint32_t op, uint32_t vdst, uint32_t vsrc, uint32_t attr, uint32_t canal)
{
    if (op > 3u || vdst > 255u || vsrc > 255u || attr > 63u || canal > 3u) return falha(b);
    return emitir(b, 0xD4000000u | vdst << 18 | op << 16 | attr << 10 | canal << 8 | vsrc, SEM_W1, false, 0);
}

bool gcn_exp(gcn_isa_t *b, uint32_t destino, uint32_t en, const uint8_t vsrc[4], bool done, bool compr, bool vm)
{
    if (destino > 63u || en > 0xFu) return falha(b);
    uint32_t w1 = (uint32_t)vsrc[0] | (uint32_t)vsrc[1] << 8 | (uint32_t)vsrc[2] << 16 | (uint32_t)vsrc[3] << 24;
    return emitir(b, 0xC4000000u | (vm ? 1u : 0u) << 12 | (done ? 1u : 0u) << 11 | (compr ? 1u : 0u) << 10 | destino << 4 | en,
                  &w1, false, 0);
}

bool gcn_smem(gcn_isa_t *b, uint32_t op, uint32_t sdata, uint32_t sbase, bool imm, uint32_t desl)
{
    if (op > 0xFFu || sdata > 127u || sbase > 127u || (sbase & 1u) || (imm ? desl > 0xFFFFFu : desl > 127u)) return falha(b);
    uint32_t w1 = desl;
    return emitir(b, 0xC0000000u | op << 18 | (imm ? 1u : 0u) << 17 | sdata << 6 | sbase >> 1, &w1, false, 0);
}

bool gcn_mubuf(gcn_isa_t *b, uint32_t op, uint32_t vdata, uint32_t vaddr, uint32_t srsrc, uint32_t soffset, uint32_t desl,
               bool idxen, bool offen)
{
    if (op > 0x7Fu || vdata > 255u || vaddr > 255u || srsrc > 127u || (srsrc & 3u) || soffset > 255u || desl > 0xFFFu)
        return falha(b);
    uint32_t w1 = vaddr | vdata << 8 | (srsrc >> 2) << 16 | soffset << 24;
    return emitir(b, 0xE0000000u | op << 18 | (idxen ? 1u : 0u) << 13 | (offen ? 1u : 0u) << 12 | desl, &w1, false, 0);
}

bool gcn_mimg(gcn_isa_t *b, uint32_t op, uint32_t vdata, uint32_t vaddr, uint32_t srsrc, uint32_t ssamp, uint32_t dmask)
{
    if (op > 0x7Fu || vdata > 255u || vaddr > 255u || srsrc > 127u || (srsrc & 3u) || ssamp > 127u || (ssamp & 3u) || dmask > 0xFu)
        return falha(b);
    uint32_t w1 = vaddr | vdata << 8 | (srsrc >> 2) << 16 | (ssamp >> 2) << 21;
    return emitir(b, 0xF0000000u | op << 18 | dmask << 8, &w1, false, 0);
}

uint32_t gcn_isa_vs_cor(uint32_t *p, uint32_t cap)
{
    gcn_isa_t b;
    gcn_isa_iniciar(&b, p, cap);
    const uint8_t cor[4] = { 5, 6, 7, 8 }, pos[4] = { 1, 2, 3, 4 };
    /* v[1:4] = posición, v[5:8] = color (índice en v0; recurso en s[0:3]; soffset = 0 en línea). */
    gcn_mubuf(&b, GCN_MUBUF_LOAD_FORMAT_XYZW, 1, 0, 0, GCN_CERO, 0, true, false);
    gcn_mubuf(&b, GCN_MUBUF_LOAD_FORMAT_XYZW, 5, 0, 0, GCN_CERO, 16, true, false);
    gcn_s_waitcnt(&b, GCN_ESPERA_VM0);
    gcn_exp(&b, GCN_EXP_PARAM(0), 0xF, cor, false, false, false);
    gcn_exp(&b, GCN_EXP_POS(0), 0xF, pos, true, false, false);
    gcn_s_endpgm(&b);
    return b.erro ? 0 : b.n;
}

uint32_t gcn_isa_ps_cor(uint32_t *p, uint32_t cap)
{
    gcn_isa_t b;
    gcn_isa_iniciar(&b, p, cap);
    const uint8_t cor[4] = { 2, 3, 4, 5 };
    gcn_sop1(&b, GCN_SOP1_MOV_B32, GCN_M0, GCN_S(0), 0);   /* M0 = máscara de primitivas (la base de los parámetros) */
    for (uint32_t c = 0; c < 4; c++) {
        gcn_vintrp(&b, GCN_INTERP_P1, 2 + c, 0, 0, c);
        gcn_vintrp(&b, GCN_INTERP_P2, 2 + c, 1, 0, c);
    }
    gcn_exp(&b, GCN_EXP_MRT(0), 0xF, cor, true, false, true);
    gcn_s_endpgm(&b);
    return b.erro ? 0 : b.n;
}

/* D634: el vértice sale del índice (v0), sin leer memoria. Instrucción a instrucción (VI):
 *   26020081  v_and_b32      v1, 1, v0        bit 0 del índice -> 0 o 1
 *   26040082  v_and_b32      v2, 2, v0        bit 1 del índice -> 0 o 2
 *   7E020D01  v_cvt_f32_u32  v1, v1           a float: 0.0 o 1.0
 *   7E040D02  v_cvt_f32_u32  v2, v2           a float: 0.0 o 2.0
 *   02020301  v_add_f32      v1, v1, v1       0.0 o 2.0
 *   020202F3  v_add_f32      v1, -1.0, v1     x = -1.0 o 1.0
 *   020404F3  v_add_f32      v2, -1.0, v2     y = -1.0 o 1.0
 *   7E060280  v_mov_b32      v3, 0            z = 0.0
 *   7E0802F2  v_mov_b32      v4, 1.0          w = 1.0
 *   C40008CF 04030201  exp pos0 v1, v2, v3, v4 done
 *   C400020F 04030303  exp param0 v3, v3, v3, v4   (relleno: SPI_VS_OUT_CONFIG cuenta al menos un parámetro)
 *   BF810000  s_endpgm */
uint32_t gcn_isa_vs_id(uint32_t *p, uint32_t cap)
{
    gcn_isa_t b;
    gcn_isa_iniciar(&b, p, cap);
    const uint8_t pos[4] = { 1, 2, 3, 4 }, par[4] = { 3, 3, 3, 4 };
    gcn_vop2(&b, GCN_VOP2_AND_B32, 1, GCN_INT(1), 0, 0);
    gcn_vop2(&b, GCN_VOP2_AND_B32, 2, GCN_INT(2), 0, 0);
    gcn_vop1(&b, GCN_VOP1_CVT_F32_U32, 1, GCN_V(1), 0);
    gcn_vop1(&b, GCN_VOP1_CVT_F32_U32, 2, GCN_V(2), 0);
    gcn_vop2(&b, GCN_VOP2_ADD_F32, 1, GCN_V(1), 1, 0);
    gcn_vop2(&b, GCN_VOP2_ADD_F32, 1, GCN_F_MENOS_UM, 1, 0);
    gcn_vop2(&b, GCN_VOP2_ADD_F32, 2, GCN_F_MENOS_UM, 2, 0);
    gcn_vop1(&b, GCN_VOP1_MOV_B32, 3, GCN_CERO, 0);
    gcn_vop1(&b, GCN_VOP1_MOV_B32, 4, GCN_F_UM, 0);
    gcn_exp(&b, GCN_EXP_POS(0), 0xF, pos, true, false, false);
    gcn_exp(&b, GCN_EXP_PARAM(0), 0xF, par, false, false, false);
    gcn_s_endpgm(&b);
    return b.erro ? 0 : b.n;
}

/* D634: color constante de cuatro SGPR de usuario. Igual que ps_const_shader_gfx9 de libdrm (la ISA es la misma en VI):
 *   7E000200  v_mov_b32  v0, s0        r
 *   7E020201  v_mov_b32  v1, s1        g
 *   7E040202  v_mov_b32  v2, s2        b
 *   7E060203  v_mov_b32  v3, s3        a
 *   D2960000 00020300  v_cvt_pkrtz_f16_f32  v0, v0, v1    r y g en medios float
 *   D2960001 00020702  v_cvt_pkrtz_f16_f32  v1, v2, v3    b y a
 *   C4001C0F 00000100  exp mrt0 v0, v0, v1, v1 done compr vm
 *   BF810000  s_endpgm */
uint32_t gcn_isa_ps_plano(uint32_t *p, uint32_t cap)
{
    gcn_isa_t b;
    gcn_isa_iniciar(&b, p, cap);
    const uint8_t cor[4] = { 0, 1, 0, 0 };
    for (uint32_t c = 0; c < 4; c++) gcn_vop1(&b, GCN_VOP1_MOV_B32, c, GCN_S(c), 0);
    gcn_vop3(&b, GCN_VOP3_CVT_PKRTZ_F16_F32, 0, GCN_V(0), GCN_V(1), 0, 0);
    gcn_vop3(&b, GCN_VOP3_CVT_PKRTZ_F16_F32, 1, GCN_V(2), GCN_V(3), 0, 0);
    gcn_exp(&b, GCN_EXP_MRT(0), 0xF, cor, true, true, true);
    gcn_s_endpgm(&b);
    return b.erro ? 0 : b.n;
}

/* D634: 7E020280 v_mov_b32 v1, 0; 7E0802F2 v_mov_b32 v4, 1.0; exp pos0 v1, v1, v1, v4 done; exp param0 igual; s_endpgm. */
uint32_t gcn_isa_vs_fixo(uint32_t *p, uint32_t cap)
{
    gcn_isa_t b;
    gcn_isa_iniciar(&b, p, cap);
    const uint8_t pos[4] = { 1, 1, 1, 4 };
    gcn_vop1(&b, GCN_VOP1_MOV_B32, 1, GCN_CERO, 0);
    gcn_vop1(&b, GCN_VOP1_MOV_B32, 4, GCN_F_UM, 0);
    gcn_exp(&b, GCN_EXP_POS(0), 0xF, pos, true, false, false);
    gcn_exp(&b, GCN_EXP_PARAM(0), 0xF, pos, false, false, false);
    gcn_s_endpgm(&b);
    return b.erro ? 0 : b.n;
}

/* D634: v_mov_b32 v0..v3, s0..s3; exp mrt0 v0, v1, v2, v3 done vm (sin comprimir); s_endpgm. */
uint32_t gcn_isa_ps_plano32(uint32_t *p, uint32_t cap)
{
    gcn_isa_t b;
    gcn_isa_iniciar(&b, p, cap);
    const uint8_t cor[4] = { 0, 1, 2, 3 };
    for (uint32_t c = 0; c < 4; c++) gcn_vop1(&b, GCN_VOP1_MOV_B32, c, GCN_S(c), 0);
    gcn_exp(&b, GCN_EXP_MRT(0), 0xF, cor, true, false, true);
    gcn_s_endpgm(&b);
    return b.erro ? 0 : b.n;
}
