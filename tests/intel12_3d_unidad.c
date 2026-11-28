// SPDX-License-Identifier: GPL-2.0-or-later
/* intel12_3d_unidad.c - prueba en el PC del 3D de Intel Gen12 (Tiger Lake, Xe-LP; D500): lo que cambia respecto de
 * Gen9 en kernel/dispositivos/intel9_3d_pacotes.c. Sin hardware: QEMU no emula ninguna GPU de Intel.
 *
 *   vectores      el ensamblador de Gen12 contra instrucciones emitidas por Mesa 23.1.9 (brw_eu_emit.c con
 *                 devinfo->ver = 12, plataforma TGL; los valores son hechos de la ISA, el código es propio);
 *   equivalencia  cada sombreador (v1, v2 con varias combinaciones, v3) generado para Gen9 y para Gen12 dice lo mismo
 *                 instrucción a instrucción (operación, registros, regiones, negaciones, inmediatos, mensajes): lo de
 *                 Gen9 ya lo ejecuta el simulador de tests/intel9_3d_unidad.c y el Dell UHD 620;
 *   SWSB          las reglas de dependencias de Gen12: toda instrucción en orden espera a la anterior (@1), todo SEND
 *                 que no termina el hilo y todo MATH pone un testigo, y ese testigo se recoge ($t.dst) antes de leer
 *                 lo que escribe; el SEND con EOT solo lleva @1 (Wa_14013745556);
 *   tanda         una tanda de Gen12 con v1, v2 y v3: se recorre entera con las longitudes de gen12.xml y se miran
 *                 las órdenes que cambian (PIPELINE_SELECT, STATE_BASE_ADDRESS, L3ALLOC, Z y esténcil, 3DSTATE_VS,
 *                 búferes con L3 Bypass Disable, 3DSTATE_CONSTANT_PS antes de la tabla, el cierre en dos PIPE_CONTROL);
 *   workarounds   la tabla de Tiger Lake (i915 v6.6) y que ninguno toca la pantalla, el reloj ni la energía.
 *
 * gcc -DINTEL9_ANFITRION -I kernel/inc tests/intel12_3d_unidad.c kernel/dispositivos/intel9_3d_pacotes.c */
#include <stdio.h>
#include <string.h>
#include "intel9_3d.h"

static int falhas;
#define VERIFICA(c, ...) do { if (!(c)) { falhas++; printf("FALLO: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static unsigned campo(const uint32_t *w, unsigned hi, unsigned lo)
{
    unsigned v = 0;
    for (unsigned b = lo; b <= hi; b++) v |= ((w[b >> 5] >> (b & 31u)) & 1u) << (b - lo);
    return v;
}

/* ------------------------------------------------------------------ vectores de Mesa */

static void igual(const char *nome, const uint32_t *g, uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    VERIFICA(g[0] == a && g[1] == b && g[2] == c && g[3] == d, "%s: %08x %08x %08x %08x, Mesa da %08x %08x %08x %08x", nome, g[0],
             g[1], g[2], g[3], a, b, c, d);
}

static void vectores(void)
{
    uint32_t p[4 * 24];
    i9eu_t e;
    i9eu_iniciar(&e, p, 24, 12);
    i9_op_t z = i9_nulo(I9_F);
    uint8_t s1 = I9_SWSB_REG(1);
    i9eu_alu(&e, I9_OP_MUL, false, i9_vec(30, I9_F), i9_vec(2, I9_F), i9_esc(8, 0, I9_F), s1);
    i9eu_alu(&e, I9_OP_ADD, false, i9_vec(30, I9_F), i9_vec(30, I9_F), i9_esc(8, 12, I9_F), s1);
    i9eu_alu(&e, I9_OP_ADD, false, i9_vec(10, I9_F), i9_neg(i9_vec(2, I9_F)), i9_imf(0x3F800000u), s1);
    i9eu_alu(&e, I9_OP_ADD, false, i9_vec(10, I9_F), i9_vec(2, I9_F), i9_neg(i9_vec(5, I9_F)), s1);
    i9eu_alu(&e, I9_OP_MOV, true, i9_vec(123, I9_F), i9_vec(13, I9_F), z, s1);
    i9eu_alu(&e, I9_OP_MOV, false, i9_vec(85, I9_F), i9_imf(0x3F000000u), z, s1);
    i9eu_math(&e, I9_MATH_SQRT, i9_vec(20, I9_F), i9_vec(21, I9_F));        /* dos: MATH y su espera */
    i9eu_math(&e, I9_MATH_INV, i9_vec(20, I9_F), i9_vec(21, I9_F));
    i9eu_esperar(&e, 2);
    i9eu_alu(&e, I9_OP_MOV, false, i9_vec(100, I9_UD), i9_vec(1, I9_UD), i9_nulo(I9_UD), s1);
    i9eu_nomask(&e);
    i9eu_send(&e, I9_OP_SEND, I9_SFID_SAMPLER, i9_vec(32, I9_UW), 30, i9_desc_sample_simd8(1, 0), false, I9_SWSB_REG_SET(1, 0));
    i9eu_send(&e, I9_OP_SENDC, I9_SFID_RENDER, i9_nulo(I9_UW), 120, i9_desc_rt_simd8(0), true, s1);
    i9eu_send(&e, I9_OP_SEND, I9_SFID_URB, i9_nulo(I9_UD), 112, i9_desc_urb_simd8(9, 4), true, s1);
    VERIFICA(e.n == 15 && !e.transbordou, "vectores: 15 instrucciones (%d)", e.n);
    /* Emitidas por Mesa 23.1.9 (brw_MUL, brw_ADD, brw_MOV, gfx6_math, brw_SYNC, brw_send_indirect_message; ver = 12). */
    igual("mul g30 = g2 x g8.0<0;1,0>", p + 0, 0x00030141u, 0x1e050aa0u, 0x0a460205u, 0x00000804u);
    igual("add g30 = g30 + g8.3<0;1,0>", p + 4, 0x00030140u, 0x1e050aa0u, 0x0a461e05u, 0x00000864u);
    igual("add g10 = -g2 + 1.0", p + 8, 0x00030140u, 0x0a05aaa0u, 0x0a460205u, 0x3f800000u);
    igual("add g10 = g2 + -g5", p + 12, 0x00030140u, 0x0a050aa0u, 0x0a460205u, 0x02460505u);
    igual("mov.sat g123 = g13", p + 16, 0x00030161u, 0x7b050aa4u, 0x00460d05u, 0x00000000u);
    igual("mov g85 = 0.5", p + 20, 0x00030161u, 0x55054aa0u, 0x00000000u, 0x3f000000u);
    igual("math sqrt g20 = g21 (@1 $15)", p + 24, 0x00039f38u, 0x14050aa0u, 0x4a461505u, 0x00460001u);
    igual("sync nop $15.dst", p + 28, 0x80002f01u, 0, 0, 0);
    igual("math inv g20 = g21 (@1 $15)", p + 32, 0x00039f38u, 0x14050aa0u, 0x1a461505u, 0x00460001u);
    igual("sync nop $15.dst (2)", p + 36, 0x80002f01u, 0, 0, 0);
    igual("sync nop $2.dst", p + 40, 0x80002201u, 0, 0, 0);
    igual("mov g100:ud = g1:ud NoMask", p + 44, 0x80030161u, 0x64050220u, 0x00460105u, 0x00000000u);
    igual("send muestreador (@1 $0)", p + 48, 0x00039031u, 0x20240000u, 0x20021e14u, 0x00800000u);
    igual("sendc RT write EOT (@1)", p + 52, 0x00030132u, 0x00000004u, 0x58007824u, 0x00c40000u);
    igual("send URB EOT (@1)", p + 56, 0x00030131u, 0x00000004u, 0x608e704cu, 0x02000000u);
    /* En Gen9-11 la espera no emite nada. */
    i9eu_iniciar(&e, p, 4, 9);
    i9eu_esperar(&e, 3);
    VERIFICA(e.n == 0, "en Gen9 i9eu_esperar no emite nada");
}

/* ------------------------------------------------------------------ equivalencia Gen9 / Gen12 */

typedef struct { uint8_t imm, grf, nr, sub, neg, vs, w, hs; } fonte_t;
typedef struct {
    int op;                      /* I9_OP_*; 0 desconocida; -1 sync */
    bool sat, nomask, eot;
    uint8_t d_grf, d_nr, d_sub;
    fonte_t s[2];
    uint32_t imm, func, sfid, desc;
    uint8_t swsb;
} log_t;

static int op_logica(unsigned hw, int gen)
{
    static const int ops[] = { I9_OP_MOV, I9_OP_ADD, I9_OP_MUL, I9_OP_SEND, I9_OP_SENDC, I9_OP_NOP, I9_OP_MATH };
    for (unsigned i = 0; i < sizeof ops / sizeof ops[0]; i++) if (i9eu_opcode(ops[i], gen) == hw) return ops[i];
    return gen >= 12 && hw == 1 ? -1 : 0;
}

static log_t dec9(const uint32_t *w)
{
    log_t r;
    memset(&r, 0, sizeof r);
    r.op = op_logica(campo(w, 6, 0), 9);
    if (r.op == I9_OP_SEND || r.op == I9_OP_SENDC) {
        r.sfid = campo(w, 27, 24); r.d_grf = campo(w, 36, 35) == I9_GRF; r.d_nr = (uint8_t)campo(w, 60, 53);
        r.s[0].grf = 1; r.s[0].nr = (uint8_t)campo(w, 76, 69);
        r.desc = w[3] & 0x7FFFFFFFu; r.eot = w[3] >> 31;
        return r;
    }
    r.sat = campo(w, 31, 31); r.nomask = campo(w, 34, 34);
    if (r.op == I9_OP_NOP) return r;
    if (r.op == I9_OP_MATH) r.func = campo(w, 27, 24);
    r.d_grf = campo(w, 36, 35) == I9_GRF; r.d_nr = (uint8_t)campo(w, 60, 53); r.d_sub = (uint8_t)campo(w, 52, 48);
    unsigned f0 = campo(w, 42, 41), f1 = campo(w, 90, 89);
    if (f0 == I9_IMM) { r.s[0].imm = 1; r.imm = w[3]; return r; }
    r.s[0].grf = f0 == I9_GRF; r.s[0].nr = (uint8_t)campo(w, 76, 69); r.s[0].sub = (uint8_t)campo(w, 68, 64); r.s[0].neg = (uint8_t)campo(w, 78, 78);
    r.s[0].hs = (uint8_t)campo(w, 81, 80); r.s[0].w = (uint8_t)campo(w, 84, 82); r.s[0].vs = (uint8_t)campo(w, 88, 85);
    if (r.op == I9_OP_MOV) return r;
    if (f1 == I9_IMM) { r.s[1].imm = 1; r.imm = w[3]; return r; }
    r.s[1].grf = f1 == I9_GRF; r.s[1].nr = (uint8_t)campo(w, 108, 101); r.s[1].sub = (uint8_t)campo(w, 100, 96); r.s[1].neg = (uint8_t)campo(w, 110, 110);
    r.s[1].hs = (uint8_t)campo(w, 113, 112); r.s[1].w = (uint8_t)campo(w, 116, 114); r.s[1].vs = (uint8_t)campo(w, 120, 117);
    return r;
}

static log_t dec12(const uint32_t *w)
{
    log_t r;
    memset(&r, 0, sizeof r);
    r.op = op_logica(campo(w, 6, 0), 12);
    r.swsb = (uint8_t)campo(w, 15, 8);
    if (r.op == -1) return r;
    if (r.op == I9_OP_SEND || r.op == I9_OP_SENDC) {
        r.sfid = campo(w, 95, 92); r.d_grf = (uint8_t)campo(w, 50, 50); r.d_nr = (uint8_t)campo(w, 63, 56);
        r.s[0].grf = (uint8_t)campo(w, 66, 66); r.s[0].nr = (uint8_t)campo(w, 79, 72);
        r.desc = campo(w, 123, 122) << 30 | campo(w, 71, 67) << 25 | campo(w, 55, 51) << 20 | campo(w, 121, 113) << 11 | campo(w, 91, 81);
        r.eot = campo(w, 34, 34);
        return r;
    }
    r.sat = campo(w, 34, 34); r.nomask = campo(w, 31, 31);
    if (r.op == I9_OP_NOP) return r;
    if (r.op == I9_OP_MATH) r.func = campo(w, 95, 92);
    r.d_grf = (uint8_t)campo(w, 50, 50); r.d_nr = (uint8_t)campo(w, 63, 56); r.d_sub = (uint8_t)campo(w, 55, 51);
    if (campo(w, 46, 46)) { r.s[0].imm = 1; r.imm = w[3]; return r; }
    r.s[0].grf = (uint8_t)campo(w, 66, 66); r.s[0].nr = (uint8_t)campo(w, 79, 72); r.s[0].sub = (uint8_t)campo(w, 71, 67); r.s[0].neg = (uint8_t)campo(w, 45, 45);
    r.s[0].hs = (uint8_t)campo(w, 65, 64); r.s[0].w = (uint8_t)campo(w, 83, 81); r.s[0].vs = (uint8_t)campo(w, 87, 84);
    if (r.op == I9_OP_MOV) return r;
    if (campo(w, 47, 47)) { r.s[1].imm = 1; r.imm = w[3]; return r; }
    r.s[1].grf = (uint8_t)campo(w, 98, 98); r.s[1].nr = (uint8_t)campo(w, 111, 104); r.s[1].sub = (uint8_t)campo(w, 103, 99); r.s[1].neg = (uint8_t)campo(w, 121, 121);
    r.s[1].hs = (uint8_t)campo(w, 97, 96); r.s[1].w = (uint8_t)campo(w, 115, 113); r.s[1].vs = (uint8_t)campo(w, 119, 116);
    return r;
}

/* Compara los dos sombreadores y comprueba las reglas de SWSB del de Gen12. Devuelve las esperas («sync») de Gen12. */
static int equivalentes(const char *nome, const uint32_t *p9, int n9, const uint32_t *p12, int n12)
{
    int i9 = 0, sincs = 0, em_ordem = 0;
    uint16_t pendentes = 0;                 /* testigos puestos y todavía no recogidos */
    uint8_t dono[16][2];                    /* registros que escribe cada testigo: primero y cuántos */
    memset(dono, 0, sizeof dono);
    VERIFICA(n9 > 0 && n12 >= n9, "%s: los dos se generan (Gen9 %d, Gen12 %d)", nome, n9, n12);
    if (n9 <= 0 || n12 < n9) return 0;
    for (int i = 0; i < n12; i++) {
        log_t b = dec12(p12 + 4 * i);
        VERIFICA(b.op != 0, "%s: Gen12, instrucción %d con opcode desconocido (%08x)", nome, i, p12[4 * i]);
        if (b.op == -1) {
            unsigned t = b.swsb & 15u;
            VERIFICA((b.swsb & 0xF0u) == 0x20u && (pendentes & (1u << t)), "%s: la espera %d recoge un testigo puesto (SWSB %02x)", nome, i, b.swsb);
            pendentes &= (uint16_t)~(1u << t);
            sincs++;
            continue;
        }
        if (i9 >= n9) { VERIFICA(0, "%s: Gen12 tiene instrucciones de más (%d)", nome, i); return sincs; }
        log_t a = dec9(p9 + 4 * i9);
        b.swsb = 0;
        uint8_t sw = (uint8_t)campo(p12 + 4 * i, 15, 8);
        VERIFICA(memcmp(&a, &b, sizeof a) == 0, "%s: la instrucción %d de Gen9 y la %d de Gen12 no dicen lo mismo (op %d/%d, dst g%u/g%u, "
                 "s0 g%u/g%u, s1 g%u/g%u, imm %x/%x, desc %x/%x)", nome, i9, i, a.op, b.op, a.d_nr, b.d_nr, a.s[0].nr, b.s[0].nr, a.s[1].nr,
                 b.s[1].nr, a.imm, b.imm, a.desc, b.desc);
        i9++;
        bool fora_de_ordem = b.op == I9_OP_SEND || b.op == I9_OP_SENDC || b.op == I9_OP_MATH;
        /* Lo que lee no puede ser de un testigo sin recoger (salvo que esta misma instrucción lo recoja). */
        for (int k = 0; k < 2; k++) {
            if (!b.s[k].grf) continue;
            for (unsigned t = 0; t < 16; t++)
                if ((pendentes & (1u << t)) && b.s[k].nr >= dono[t][0] && b.s[k].nr < dono[t][0] + dono[t][1]) {
                    bool recoge = !fora_de_ordem && (sw & 0x80u) && (sw & 15u) == t;
                    VERIFICA(recoge, "%s: la instrucción %d lee g%u, que escribe el testigo %u sin recoger", nome, i, b.s[k].nr, t);
                    if (recoge) pendentes &= (uint16_t)~(1u << t);
                }
        }
        if (fora_de_ordem) {
            if (b.eot) VERIFICA(sw == I9_SWSB_REG(1), "%s: el SEND con EOT lleva solo @1 (SWSB %02x)", nome, sw);
            else {
                unsigned t = sw & 15u;
                VERIFICA((sw & 0xF0u) == 0x90u || (em_ordem == 0 && (sw & 0xF0u) == 0x40u), "%s: SEND/MATH %d con @1 y testigo (SWSB %02x)", nome, i, sw);
                VERIFICA(!(pendentes & (1u << t)), "%s: el testigo %u se reutiliza sin recoger (instrucción %d)", nome, t, i);
                pendentes |= (uint16_t)(1u << t);
                dono[t][0] = b.d_nr;
                dono[t][1] = b.op == I9_OP_MATH ? 1 : b.d_grf ? (uint8_t)((b.desc >> 20) & 0x1Fu) : 0;
            }
        } else {
            if (em_ordem > 0) VERIFICA((sw & 0x80u) ? ((sw >> 4) & 7u) == 1u : sw == I9_SWSB_REG(1), "%s: la instrucción %d espera a la anterior (SWSB %02x)", nome, i, sw);
            em_ordem++;
        }
    }
    VERIFICA(i9 == n9, "%s: Gen12 lleva todas las instrucciones de Gen9 (%d de %d)", nome, i9, n9);
    return sincs;
}

static uint32_t sem = 0x12D5u;
static uint32_t aleat(uint32_t n) { sem = sem * 1103515245u + 12345u; return (sem >> 8) % n; }

static void equivalencia(void)
{
    static uint32_t a[I9_PS2_MAX_INST * 4], b[I9_PS2_MAX_INST * 4];
    for (int t = 0; t < 2; t++) {
        int n9 = i9_ps_gerar(a, 9, t == 1), n12 = i9_ps_gerar(b, 12, t == 1);
        equivalentes(t ? "v1 textura" : "v1 color", a, n9, b, n12);
        VERIFICA(n12 == n9, "v1: Gen12 no añade esperas (el primer uso de la textura recoge el testigo)");
    }
    /* v2: combinaciones al azar de 0 a 4 unidades (como tests/intel9_3d_unidad.c) y la peor (cuatro INTERPOLAR con 1 - x). */
    int maior = 0, casos = 0;
    for (int it = 0; it < 400; it++) {
        i9_ps2_t c;
        memset(&c, 0, sizeof c);
        c.n = (uint8_t)(it == 0 ? 4 : aleat(5));
        c.neblina = it == 0 || aleat(3) == 0; c.cor_neblina = aleat(0x1000000u);
        for (int u = 0; u < c.n; u++) {
            i9_unid_t *un = &c.u[u];
            un->ativa = it == 0 || aleat(8) != 0;
            un->rgb_func = (uint8_t)(it == 0 ? 4 : aleat(8)); un->alfa_func = (uint8_t)(it == 0 ? 4 : aleat(6));
            un->rgb_escala = (uint8_t)(1u << aleat(3)); un->alfa_escala = (uint8_t)(1u << aleat(3));
            for (int k = 0; k < 3; k++) {
                un->rgb_fonte[k] = (uint8_t)aleat(4); un->rgb_opd[k] = (uint8_t)(it == 0 ? 1 : aleat(4));
                un->alfa_fonte[k] = (uint8_t)aleat(4); un->alfa_opd[k] = (uint8_t)(it == 0 ? 3 : 2 + aleat(2));
            }
            un->constante = aleat(0x10000u) << 16 | aleat(0x10000u);
        }
        int n9 = i9_ps2_gerar(a, I9_PS2_MAX_INST, 9, &c), n12 = i9_ps2_gerar(b, I9_PS2_MAX_INST, 12, &c);
        if (n9 == 0) { VERIFICA(n12 == 0, "v2 %d: si no cabe en Gen9 tampoco en Gen12", it); continue; }
        if (n12 == 0) { VERIFICA(n9 + 4 > I9_PS2_MAX_INST, "v2 %d: Gen12 solo deja de caber por las esperas (Gen9 %d)", it, n9); continue; }
        char nome[32];
        snprintf(nome, sizeof nome, "v2 %d", it);
        int s = equivalentes(nome, a, n9, b, n12);
        int ativas = 0;
        for (int u = 0; u < c.n; u++) ativas += c.u[u].ativa ? 1 : 0;
        VERIFICA(s == ativas && n12 == n9 + s, "v2 %d: una espera por unidad con textura (%d de %d)", it, s, ativas);
        if (n12 > maior) maior = n12;
        casos++;
    }
    VERIFICA(casos > 300, "v2: casi todas las combinaciones caben (%d de 400)", casos);
    /* v3: todas las formas del sombreador de vértices. */
    int v3 = 0, maior_v = 0;
    for (int it = 0; it < 300; it++) {
        i9_vs_t k;
        memset(&k, 0, sizeof k);
        k.n_unid = (uint8_t)aleat(5); k.cor = (uint8_t)aleat(3); k.neblina = (uint8_t)aleat(3); k.tex_mat = (uint8_t)aleat(16);
        for (int u = 0; u < 4; u++) k.tc[u] = (uint8_t)aleat(2);
        if (it == 0) { k.n_unid = 4; k.cor = 2; k.neblina = 2; k.tex_mat = 15; k.tc[0] = k.tc[1] = k.tc[2] = k.tc[3] = 1; }
        int n9 = i9_vs_gerar(a, I9_VS_MAX_INST, 9, &k), n12 = i9_vs_gerar(b, I9_VS_MAX_INST, 12, &k);
        if (n9 == 0) { VERIFICA(n12 == 0, "v3 %d: si no cabe en Gen9 tampoco en Gen12", it); continue; }
        char nome[32];
        snprintf(nome, sizeof nome, "v3 %d", it);
        VERIFICA(n12 > 0, "%s: cabe en Gen12 (Gen9 %d)", nome, n9);
        int s = equivalentes(nome, a, n9, b, n12);
        VERIFICA(s == (k.neblina ? 1 : 0), "%s: una espera solo si hay MATH (la raíz de la niebla): %d", nome, s);
        if (n12 > maior_v) maior_v = n12;
        v3++;
    }
    VERIFICA(v3 == 300, "v3: todas las formas caben (%d de 300)", v3);
    printf("    equivalencia Gen9/Gen12: v1 (2), v2 (%d combinaciones, la mayor %d instrucciones), v3 (%d formas, la mayor %d)\n", casos,
           maior, v3, maior_v);
    VERIFICA(i9_ps_gerar(a, 10, false) == 0 && i9_ps2_gerar(a, I9_PS2_MAX_INST, 8, &(i9_ps2_t){ 0 }) == 0, "generaciones que no son: 0");
}

/* ------------------------------------------------------------------ la tanda de Gen12 */

/* Longitudes de gen12.xml (Mesa 23.1.9) de las órdenes 3D que lleva una tanda: los 16 bits altos de la cabecera. */
static const struct { uint16_t cab; uint8_t len; } len12[] = {
    { 0x6101, 22 }, { 0x680b, 1 }, { 0x6904, 1 }, { 0x7804, 3 }, { 0x7805, 8 }, { 0x7806, 8 }, { 0x7807, 5 }, { 0x780a, 5 },
    { 0x780c, 2 }, { 0x780d, 2 }, { 0x780e, 2 }, { 0x780f, 2 }, { 0x7810, 9 }, { 0x7811, 10 }, { 0x7812, 4 }, { 0x7813, 4 },
    { 0x7814, 2 }, { 0x7815, 11 }, { 0x7816, 11 }, { 0x7817, 11 }, { 0x7818, 2 }, { 0x7819, 11 }, { 0x781a, 11 }, { 0x781b, 9 },
    { 0x781c, 4 }, { 0x781d, 11 }, { 0x781e, 5 }, { 0x781f, 6 }, { 0x7820, 12 }, { 0x7821, 2 }, { 0x7823, 2 }, { 0x7824, 2 },
    { 0x7826, 2 }, { 0x7827, 2 }, { 0x7828, 2 }, { 0x7829, 2 }, { 0x782a, 2 }, { 0x782f, 2 }, { 0x7830, 2 }, { 0x7831, 2 },
    { 0x7832, 2 }, { 0x7833, 2 }, { 0x7849, 3 }, { 0x784a, 2 }, { 0x784b, 2 }, { 0x784c, 2 }, { 0x784d, 2 }, { 0x784e, 4 },
    { 0x784f, 2 }, { 0x7850, 5 }, { 0x7851, 11 }, { 0x7852, 5 }, { 0x7900, 4 }, { 0x7906, 2 }, { 0x790a, 3 }, { 0x7912, 2 },
    { 0x7913, 2 }, { 0x7914, 2 }, { 0x7915, 2 }, { 0x7916, 2 }, { 0x791c, 9 }, { 0x7a00, 6 }, { 0x7b00, 7 },
};

#define MAX_POS 64
typedef struct { int n; int pos[MAX_POS]; } onde_t;
static onde_t onde[0x10000 >> 4];          /* por (cab - 0x6000) cuando cabe; ver busca() */
static int n_lri;
static uint32_t lri_reg[128], lri_val[128];

static onde_t *busca(uint16_t cab)
{
    static uint16_t chaves[96];
    static int n;
    for (int i = 0; i < n; i++) if (chaves[i] == cab) return &onde[i];
    if (n >= 96) return NULL;
    chaves[n] = cab;
    onde[n].n = 0;
    return &onde[n++];
}

/* Recorre la tanda entera: cada orden con su longitud. -1 si algo no cuadra. */
static int recorre(const uint32_t *c, int n)
{
    int i = 0;
    n_lri = 0;
    while (i < n) {
        uint32_t h = c[i];
        int len;
        if (h == I9_MI_NOOP) { i++; continue; }
        if ((h >> 23) == 0x22u) {                                   /* MI_LOAD_REGISTER_IMM */
            len = (int)(h & 0xFFu) + 2;
            VERIFICA(len == 3 && !(h & (1u << 19)), "tanda: LRI de un registro, con dirección absoluta (%08x)", h);
            if (n_lri < 128) { lri_reg[n_lri] = c[i + 1]; lri_val[n_lri++] = c[i + 2]; }
            i += len;
            continue;
        }
        if ((h >> 29) != 3u) { VERIFICA(0, "tanda: palabra %d (%08x) no es una orden conocida", i, h); return -1; }
        uint16_t cab = (uint16_t)(h >> 16);
        if (cab == 0x7808 || cab == 0x7809) len = (int)(h & 0xFFu) + 2;       /* búferes y elementos: longitud variable */
        else {
            len = 0;
            for (unsigned k = 0; k < sizeof len12 / sizeof len12[0]; k++) if (len12[k].cab == cab) len = len12[k].len;
            if (!len) { VERIFICA(0, "tanda: la orden %04x (palabra %d) no está en la lista de gen12.xml", cab, i); return -1; }
            if (len > 1 && cab != 0x6904 && cab != 0x680b)
                VERIFICA((int)(h & 0xFFu) + 2 == len, "tanda: la orden %04x dice %d palabras y gen12.xml %d", cab, (int)(h & 0xFFu) + 2, len);
        }
        onde_t *o = busca(cab);
        if (o && o->n < MAX_POS) o->pos[o->n++] = i;
        i += len;
    }
    VERIFICA(i == n, "tanda: las órdenes acaban justo en el final (%d de %d)", i, n);
    return i == n ? 0 : -1;
}

static bool lri_tem(uint32_t reg, uint32_t val)
{
    for (int i = 0; i < n_lri; i++) if (lri_reg[i] == reg && lri_val[i] == val) return true;
    return false;
}

static void tanda(void)
{
    static uint32_t c[8192], est[0x8000 / 4];
    const i9_wa_t *wa;
    int nwa = i9_workarounds(12, I9_PLAT_TGL, &wa);
    const uint32_t est_off = 0x8000;
    for (int zb = 24; zb >= 16; zb -= 8) {
        i9_lote_cfg_t cf;
        memset(&cf, 0, sizeof cf);
        cf.gen = 12; cf.base = 0x00A20000u; cf.marca_ggtt = 0x00A30200u; cf.marca = 0x79; cf.scratch = 0x00A31000u;
        cf.k_cor = 0x42000; cf.k_tex = 0x42800;
        cf.cor = 0x38000000u; cf.cor_passo = i9_passo_cor(128); cf.larg = 128; cf.alt = 96; cf.cor_mocs = 1;
        cf.z = 0x00AC0000u; cf.z_passo = i9_passo_z(128, zb); cf.zbits = zb;
        if (zb == 24) { cf.est = 0x00AE0000u; cf.est_passo = i9_passo_est12(128); }
        cf.vb = 0x00A72000u; cf.vb_bytes = 0x18000; cf.tlb = true;
        cf.wa = wa; cf.n_wa = nwa;
        i9_lote_t l;
        VERIFICA(i9_lote_abrir(&l, &cf, c, 8192, est, est_off, 0x8000) == 0, "Gen12: el lote se abre (Z de %d bits)", zb);
        int prologo = l.n;
        i9_desenho_t d1, d3;
        memset(&d1, 0, sizeof d1);
        d1.formato = I9_FMT_V1; d1.k_ps = cf.k_tex; d1.n_tex = 1; d1.mascara = 15; d1.f_orig = 1; d1.f_dest = 0x11;
        d1.t[0].tex = 0x00B00000u; d1.t[0].passo = 64; d1.t[0].larg = 4; d1.t[0].alt = 4;
        if (zb == 24) { d1.est = true; d1.est_func = 7; d1.est_ref = 5; d1.est_mascara = 0xFF; d1.est_escrita = 0xFF; }
        d3 = d1; d3.formato = I9_FMT_V2; d3.k_ps = 0x43000;
        static uint32_t cst[16 * 8];
        for (int i = 0; i < 16 * 8; i++) cst[i] = 0x3F000000u + (uint32_t)i;
        i9_geo3_t g;
        memset(&g, 0, sizeof g);
        g.k_vs = 0xE8000; g.nc = 8; g.n_atr = 3; g.cst = cst; g.topologia = 5; g.cull = 2; g.mocs = 1;
        g.vb[0] = (i9_vb3_t){ 0x3C000040u, 0x1000, 12, I9_VF_RGB32F, 3 };
        g.vb[1] = (i9_vb3_t){ 0x3C00004Cu, 0x1000 - 12, 24, I9_VF_RGBA8, 4 };
        g.vb[2] = (i9_vb3_t){ 0x3C002000u, 0x800, 8, I9_VF_RG32F, 2 };
        g.ib = 0x3C004000u; g.ib_bytes = 64;
        for (int i = 0; i < 6; i++) g.vp[i] = 0x40000000u + (uint32_t)i;
        g.primeiro = 6; g.n = 12;
        VERIFICA(i9_lote_desenho(&l, &d1, 0, 6) == 0, "Gen12: un dibujo de v1");
        int a0 = l.n;
        VERIFICA(i9_lote_desenho3(&l, &d3, &g) == 0, "Gen12: un dibujo de v3");
        int a1 = l.n;
        int n = i9_lote_fechar(&l);
        VERIFICA(n > 0 && n % 2 == 0 && n - a1 <= I9_FIM_PAL, "Gen12: el lote se cierra (%d palabras, cierre %d)", n, n - a1);
        VERIFICA(prologo + I9_FIM_PAL <= I9_PROLOGO_PAL && a0 - prologo <= I9_DESENHO_PAL && a1 - a0 <= I9_DESENHO_PAL,
                 "Gen12: los máximos declarados alcanzan (prólogo %d, dibujo v1 %d, v3 %d)", prologo, a0 - prologo, a1 - a0);
        if (n <= 0) return;
        memset(onde, 0, sizeof onde);
        if (recorre(c, n) < 0) return;
        if (zb == 24) printf("    tanda de Gen12: %d palabras (prólogo %d, dibujo v1 %d, v3 %d), %d LRI\n", n, prologo, a0 - prologo, a1 - a0, n_lri);
        onde_t *o;
        o = busca(0x6904);
        VERIFICA(o->n == 1 && c[o->pos[0]] == 0x69041310u, "PIPELINE_SELECT de Gen12: 3D, máscara 0x13 y DOP del muestreador (%08x)", c[o->pos[0]]);
        int ps = o->pos[0];
        VERIFICA(c[ps - 12] == (I9_PIPE_CONTROL | 1u << 9) && (c[ps - 11] & (I9_PC_CS_STALL | I9_PC_DEPTH_STALL)) == (I9_PC_CS_STALL | I9_PC_DEPTH_STALL),
                 "antes, un PIPE_CONTROL con HDC Pipeline Flush y CS stall (y la parada del Z con su vaciado)");
        o = busca(0x6101);
        VERIFICA(o->n == 1 && c[o->pos[0]] == I9_STATE_BASE_ADDRESS_11 && c[o->pos[0] + 4] == (cf.base | 1u) && c[o->pos[0] + 19] == 1u,
                 "STATE_BASE_ADDRESS de 22 palabras, sin muestreadores «bindless»");
        VERIFICA(lri_tem(0xB134u, 1u << 9), "L3ALLOC: L3 Full Way Allocation");
        VERIFICA(!lri_tem(0x7034u, 48u << 1 | 48u << 25) && n_lri > 0, "sin el L3CNTLREG de Gen9");
        VERIFICA(lri_tem(0x7010u, zb == 16 ? (1u << 14 | 1u << 9) << 16 | 1u << 14 | 1u << 9 : (1u << 14 | 1u << 9) << 16 | 1u << 14),
                 "COMMON_SLICE_CHICKEN1: sin RHWO; con Z de 16 bits, sin los planos del HiZ (Wa_14010455700)");
        VERIFICA(lri_tem(0x6604u, 0xE004E000u) && lri_tem(0x7304u, 1u << 25 | 1u << 9) && lri_tem(0x7018u, 1u << 29 | 1u << 13) &&
                 lri_tem(0x7300u, 1u << 22 | 1u << 6) && lri_tem(0x2580u, 6u << 16 | 2u),
                 "los workarounds de contexto de Tiger Lake van por LRI (FF_MODE2 entero, los demás con máscara)");
        o = busca(0x7805);
        VERIFICA(o->n == 1 && c[o->pos[0] + 1] == (1u << 29 | 1u << 28 | (zb == 16 ? 5u : 3u) << 24 | (cf.z_passo - 1)) && c[o->pos[0] + 2] == cf.z &&
                 c[o->pos[0] + 4] == (95u << 17 | 127u << 1), "3DSTATE_DEPTH_BUFFER de Gen12: formato en 26:24, ancho en 14:1, alto en 30:17; sin HiZ ni CCS");
        int db = o->pos[0];
        o = busca(0x7806);
        VERIFICA(o->n == 1 && c[o->pos[0]] == I9_3DSTATE_STENCIL_BUFFER_12, "3DSTATE_STENCIL_BUFFER de 8 palabras");
        if (zb == 24)
            VERIFICA(c[o->pos[0] + 1] == (1u << 29 | 1u << 28 | 127u) && c[o->pos[0] + 2] == cf.est && c[o->pos[0] + 4] == (95u << 17 | 127u << 1),
                     "esténcil de Gen12: 2D, escritura, paso del mosaico Y, dirección y tamaño");
        else VERIFICA(c[o->pos[0] + 1] == 7u << 29, "sin esténcil: SURFTYPE_NULL");
        o = busca(0x7804);
        VERIFICA(o->n == 1 && c[o->pos[0] + 3] == I9_PIPE_CONTROL && c[o->pos[0] + 4] == I9_PC_WRITE_IMM && o->pos[0] > db,
                 "tras el estado del Z, un PIPE_CONTROL con escritura (Wa_1408224581)");
        o = busca(0x7810);
        VERIFICA(o->n >= 2 && c[o->pos[o->n - 1] + 7] == (63u << 22 | 1u << 2 | 1u), "3DSTATE_VS de Gen12: el máximo de hilos en 31:22");
        o = busca(0x7808);
        VERIFICA(o->n == 2 && (c[o->pos[0] + 1] & (1u << 25)) && (c[o->pos[1] + 1] & (1u << 25)) && (c[o->pos[1] + 5] & (1u << 25)),
                 "los búferes de vértices con L3 Bypass Disable");
        o = busca(0x780a);
        VERIFICA(o->n == 1 && (c[o->pos[0] + 1] & (1u << 11)), "el de índices también");
        o = busca(0x782a);
        VERIFICA(o->n == 2 && (c[o->pos[0] - 11] >> 16) == 0x7817 && (c[o->pos[1] - 11] >> 16) == 0x7817,
                 "3DSTATE_CONSTANT_PS justo antes de cada tabla de enlaces de píxeles (Wa_1604061319)");
        o = busca(0x7820);
        VERIFICA(o->n == 2 && c[o->pos[0] + 6] == (63u << 23 | 1u) && c[o->pos[0] + 3] == (1u << 30 | 2u << 18 | 1u << 27), "3DSTATE_PS igual que en Gen9");
        o = busca(0x7b00);
        VERIFICA(o->n == 2 && c[o->pos[1] + 1] == (1u << 8 | 5u), "dos 3DPRIMITIVE (el de v3 con índices, tira)");
        o = busca(0x7a00);
        int u = o->pos[o->n - 1], pu = o->pos[o->n - 2];
        VERIFICA(u > busca(0x7b00)->pos[1] && c[u + 1] == (I9_PC_CS_STALL | I9_PC_FLUSH_EN | I9_PC_WRITE_IMM | I9_PC_GGTT) && c[u + 2] == cf.marca_ggtt &&
                 c[u + 4] == cf.marca, "la marca al final, en su PIPE_CONTROL (GGTT, CS stall)");
        VERIFICA(pu == u - 6 && c[pu] == (I9_PIPE_CONTROL | 1u << 9) &&
                 c[pu + 1] == (I9_PC_RT_FLUSH | I9_PC_DEPTH_FLUSH | I9_PC_DEPTH_STALL | I9_PC_DC_FLUSH | I9_PC_CS_STALL | I9_PC_TILE12 | I9_PC_L3_12 | I9_PC_FLUSH_EN),
                 "y antes el vaciado de Gen12: color, Z con su parada, datos, caché de mosaicos, L3 y HDC (%08x %08x)", c[pu], c[pu + 1]);
        for (int i = 0; i < o->n; i++) {
            uint32_t fl = c[o->pos[i] + 1];
            VERIFICA(!(fl & I9_PC_DEPTH_FLUSH) || (fl & I9_PC_DEPTH_STALL), "Wa_1409600907: vaciado del Z con parada (PIPE_CONTROL %d)", i);
            VERIFICA(!(fl & I9_PC_HDC12), "el bit interno de HDC no llega a la palabra 1");
        }
    }
    /* Y en Gen9 nada de esto aparece. */
    i9_lote_cfg_t cf;
    memset(&cf, 0, sizeof cf);
    cf.gen = 9; cf.base = 0x00A20000u; cf.marca_ggtt = 0x00A30200u; cf.marca = 1; cf.scratch = 0x00A31000u;
    cf.cor = 0x38000000u; cf.cor_passo = i9_passo_cor(64); cf.larg = 64; cf.alt = 64; cf.z = 0x00AC0000u; cf.z_passo = i9_passo_z(64, 24);
    cf.zbits = 24; cf.vb = 0x00A72000u; cf.vb_bytes = 0x18000;
    i9_lote_t l;
    VERIFICA(i9_lote_abrir(&l, &cf, c, 8192, est, est_off, 0x8000) == 0, "Gen9: el lote se abre");
    int n = i9_lote_fechar(&l);
    bool limpio = n > 0;
    for (int i = 0; i + 1 < n; i++)
        if ((c[i] & 0xFFFF00FFu) == I9_PIPE_CONTROL && ((c[i] & (1u << 9)) || (c[i + 1] & (I9_PC_TILE12 | I9_PC_L3_12 | I9_PC_HDC12 | I9_PC_FLUSH_EN)))) limpio = false;
    VERIFICA(limpio, "Gen9: los PIPE_CONTROL no llevan ningún bit de Gen12");
}

/* ------------------------------------------------------------------ workarounds */

static void workarounds(void)
{
    const i9_wa_t *t;
    int n = i9_workarounds(12, I9_PLAT_TGL, &t), ctx = 0, motor = 0;
    VERIFICA(n == 10, "Gen12: 10 workarounds (%d)", n);
    for (int i = 0; i < n; i++) {
        VERIFICA(t[i].reg >= 0x2000u && t[i].reg < 0x10000u && (t[i].reg & 3u) == 0 && t[i].nome && t[i].nome[0],
                 "workaround %d: registro del RCS o del GT (%x), con nombre", i, t[i].reg);
        VERIFICA(t[i].reg != 0x9424u && t[i].reg != 0x9550u && (t[i].reg < 0xA000u || t[i].reg >= 0xB000u),
                 "workaround %d: ni reloj ni energía (%x)", i, t[i].reg);
        VERIFICA(t[i].tipo == I9_WA_CTX || t[i].mascarado == 1, "workaround %d: los del motor son con máscara (no hace falta leer)", i);
        if (t[i].tipo == I9_WA_CTX) ctx++; else if (t[i].tipo == I9_WA_MOTOR) motor++;
    }
    VERIFICA(ctx == 5 && motor == 5, "Gen12: 5 de contexto (por LRI) y 5 del motor (por MMIO)");
    VERIFICA(i9_workarounds(11, 0, &t) == 0, "Gen11: ninguno (no arranca)");
    VERIFICA(i9_passo_est12(100) == 128 && i9_alt_est12(33) == 64 && i9_passo_est12(1920) == 1920, "paso y alto del esténcil en mosaico Y");
}

int main(void)
{
    vectores();
    equivalencia();
    tanda();
    workarounds();
    if (falhas) { printf("%d fallos\n", falhas); return 1; }
    printf("intel12_3d_unidad: todo bien\n");
    return 0;
}
