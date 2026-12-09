// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_v4_unidad.c - prueba en el PC de la lógica pura de gpu3d v4 en GCN (D642; kernel/dispositivos/gcn_v4.c):
 * el comprobador de los programas (acepta dos programas mínimos hechos a mano y rechaza cada mutación peligrosa:
 * escrituras en memoria, descriptores que no son del driver, registros sin declarar, saltos fuera, exportaciones
 * que no tocan...), las conversiones sin coma flotante contra las del compilador, la disposición de las texturas
 * con niveles, los descriptores y los paquetes de un dibujo v4 (registro a registro) y de la vuelta a v1-v3.
 * Lo usa tests/h638_gcn_v4.py. */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "gcn_v4d.h"
#include "gcn_tri.h"

static int feitas, falhas;
#define OK(c, ...) do { feitas++; if (!(c)) { falhas++; printf("FALLO (linea %d): ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static uint32_t fb(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

typedef struct { g4v4_cab_t c; uint32_t w[64]; } prog_t;

static const uint32_t VS[] = {
    0xE00C2000u, 0x80000100u,      /* buffer_load_format_xyzw v[1:4], v0, s[0:3], 0 idxen */
    0xBF8C0F70u,                   /* s_waitcnt vmcnt(0) */
    0xC40008CFu, 0x04030201u,      /* exp pos0 v1, v2, v3, v4 done */
    0xC400020Fu, 0x04030201u,      /* exp param0 v1, v2, v3, v4 */
    0xBF810000u,                   /* s_endpgm */
};
static const uint32_t PS[] = {
    0xBEFC0010u,                   /* s_mov_b32 m0, s16 */
    0xD4080000u, 0xD4090001u,      /* v_interp_p1_f32 v2, v0, attr0.x ; v_interp_p2_f32 v2, v1, attr0.x */
    0xD2960003u, 0x00020502u,      /* v_cvt_pkrtz_f16_f32 v3, v2, v2 */
    0xC4001C0Fu, 0x03030303u,      /* exp mrt0 v3, v3, v3, v3 done compr vm */
    0xBF810000u,
};

static void base(prog_t *p, int fs)
{
    memset(p, 0, sizeof *p);
    p->c.magia = G4V4_MAGIA; p->c.versao = G4V4_VERSAO; p->c.tipo = (unsigned)fs;
    p->c.ndw = 8; p->c.nvgpr = fs ? 4 : 5; p->c.nparam = 1;
    if (fs) p->c.ent_masc = 1; else p->c.natrib = 1;
    memcpy(p->w, fs ? PS : VS, 8 * 4);
}
static unsigned tam(const prog_t *p) { return (unsigned)sizeof p->c + 4u * p->c.ndw + 4u; }
static int vale(const prog_t *p, int fs, char *m) { return g4v4_validar(p, tam(p), fs, m, 96); }

/* Sustituye las palabras desde «pos» por «n» nuevas y deja el resto (el final) detrás. */
static void trocar(prog_t *p, unsigned pos, unsigned quita, const uint32_t *novo, unsigned n)
{
    uint32_t t[64];
    unsigned resto = p->c.ndw - pos - quita;
    memcpy(t, p->w + pos + quita, resto * 4);
    memcpy(p->w + pos, novo, n * 4);
    memcpy(p->w + pos + n, t, resto * 4);
    p->c.ndw = pos + n + resto;
    p->w[p->c.ndw] = 0;
}

static void comprobador(void)
{
    prog_t p;
    char m[96];
    base(&p, 0); OK(vale(&p, 0, m), "el VS minimo vale: %s", m);
    base(&p, 1); OK(vale(&p, 1, m), "el PS minimo vale: %s", m);
    base(&p, 0); OK(!vale(&p, 1, m), "un VS no pasa por PS");
    base(&p, 0); p.c.magia++; OK(!vale(&p, 0, m), "otra magia");
    base(&p, 0); p.c.ndw = 7; OK(!vale(&p, 0, m), "tamano que no cuadra");
    base(&p, 0); p.w[8] = 1; OK(!vale(&p, 0, m), "sin el cero final");
    base(&p, 0); p.c.nvgpr = 4; OK(!vale(&p, 0, m), "VGPR sin declarar");
    base(&p, 0); p.c.nvgpr = 241; OK(!vale(&p, 0, m), "demasiados VGPR");
    base(&p, 0); p.w[7] = 0xBF8C0000u; OK(!vale(&p, 0, m), "no acaba en s_endpgm");
    /* escrituras en memoria y formatos que el traductor no emite */
    static const struct { const char *que; int fs; unsigned pos, quita; uint32_t w[3]; unsigned n; } MUT[] = {
        { "buffer_store_format_xyzw", 0, 0, 2, { 0xE01C2000u, 0x80000100u }, 2 },
        { "buffer_load_dword (sin formato)", 0, 0, 2, { 0xE0502000u, 0x80000100u }, 2 },
        { "buffer_load con otro descriptor (s[8:11])", 0, 0, 2, { 0xE00C2000u, 0x80020100u }, 2 },
        { "buffer_load sin indice", 0, 0, 2, { 0xE00C0000u, 0x80000100u }, 2 },
        { "buffer_load con soffset en un SGPR", 0, 0, 2, { 0xE00C2000u, 0x10000100u }, 2 },
        { "buffer_load de un atributo sin declarar", 0, 0, 2, { 0xE00C2010u, 0x80000100u }, 2 },
        { "tbuffer_load (MTBUF)", 0, 0, 2, { 0xE8000000u, 0x80000100u }, 2 },
        { "ds_write_b32 (DS)", 0, 0, 2, { 0xD81A0000u, 0x00000100u }, 2 },
        { "s_load_dword sin tabla", 0, 0, 2, { 0xC0020D00u, 0x00000000u }, 2 },
        { "s_store_dword", 0, 0, 2, { 0xC0420D00u, 0x00000000u }, 2 },
        { "image_sample sin texturas", 1, 1, 2, { 0xF0800F00u, 0x00400200u }, 2 },
        { "image_store", 1, 1, 2, { 0xF0200F00u, 0x00000200u }, 2 },
        { "exp mrtz", 1, 5, 2, { 0xC4001C8Fu, 0x03030303u }, 2 },
        { "exp mrt1", 1, 5, 2, { 0xC4001C1Fu, 0x03030303u }, 2 },
        { "exp mrt0 sin comprimir", 1, 5, 2, { 0xC400180Fu, 0x03030303u }, 2 },
        { "exp pos0 en fragmentos", 1, 5, 2, { 0xC40008CFu, 0x03030303u }, 2 },
        { "exp mrt0 en vertices", 0, 3, 2, { 0xC4001C0Fu, 0x04030201u }, 2 },
        { "exp pos1", 0, 3, 2, { 0xC40008DFu, 0x04030201u }, 2 },
        { "exp param1 sin declarar", 0, 5, 2, { 0xC400021Fu, 0x04030201u }, 2 },
        { "exp de un VGPR sin declarar", 0, 5, 2, { 0xC400020Fu, 0x09030201u }, 2 },
        { "s_mov_b32 a un SGPR de usuario", 1, 0, 1, { 0xBE8000FFu, 0x12345678u }, 2 },
        { "s_mov_b32 a m0 desde otro registro", 1, 0, 1, { 0xBEFC0011u }, 1 },
        { "s_mov_b64 a los SGPR de usuario", 1, 0, 1, { 0xBE80017Eu }, 1 },
        { "s_mov_b64 a un par impar", 1, 0, 1, { 0xBE95017Eu }, 1 },
        { "s_and_b64 (SOP2 que no se usa)", 1, 0, 1, { 0x86FE7E7Eu }, 1 },
        { "s_movk_i32 (SOPK)", 1, 0, 1, { 0xB0180001u }, 1 },
        { "s_branch", 1, 0, 1, { 0xBF820000u }, 1 },
        { "s_cbranch_execnz fuera del programa", 1, 0, 1, { 0xBF890040u }, 1 },
        { "s_cbranch_execnz hacia atras fuera", 1, 0, 1, { 0xBF89FFF0u }, 1 },
        { "s_cbranch_scc0 al medio de una instruccion", 1, 0, 1, { 0xBF840003u }, 1 },
        { "v_interp de un parametro sin declarar", 1, 1, 1, { 0xD4080400u }, 1 },
        { "v_interp_mov", 1, 1, 1, { 0xD40A0000u }, 1 },
        { "v_add_f32 con un SGPR de origen", 1, 1, 1, { 0x02040410u }, 1 },
        { "v_mul_u32_u24 (VOP2 que no se usa)", 1, 1, 1, { 0x10040500u }, 1 },
        { "v_readfirstlane (VOP1 que no se usa)", 1, 1, 1, { 0x7E040500u }, 1 },
        { "v_cmp_class_f32", 1, 1, 1, { 0x7C200500u }, 1 },
        { "v_mad_f32 (VOP3 que no se usa)", 1, 3, 2, { 0xD1C10003u, 0x040A0502u }, 2 },
        { "VOP3 con saturacion", 1, 3, 2, { 0xD2968003u, 0x00020502u }, 2 },
        { "v_cndmask_b32 con otra mascara", 1, 3, 2, { 0xD1000003u, 0x00020502u }, 2 },
        { "DPP en v_add_f32", 1, 1, 1, { 0x020404FAu, 0xFF000002u }, 2 },
        { "DPP con otro control (desplazamiento de fila)", 1, 1, 1, { 0x7E0402FAu, 0xFF010102u }, 2 },
        { "instruccion cortada al final", 1, 7, 1, { 0x7E0402FFu }, 1 },
    };
    for (unsigned i = 0; i < sizeof MUT / sizeof MUT[0]; i++) {
        base(&p, MUT[i].fs);
        trocar(&p, MUT[i].pos, MUT[i].quita, MUT[i].w, MUT[i].n);
        m[0] = 0;
        OK(!vale(&p, MUT[i].fs, m), "se rechaza: %s", MUT[i].que);
    }
    /* y lo que sí vale: control de flujo, DPP, la tabla de texturas */
    static const uint32_t FLUXO[] = {
        0x7C9A0480u,               /* v_cmp_neq_f32 vcc, 0, v2 */
        0xBE98206Au,               /* s_and_saveexec_b64 s[24:25], vcc */
        0x889A7E18u,               /* s_xor_b64 s[26:27], s[24:25], exec */
        0xBEFE011Au,               /* s_mov_b64 exec, s[26:27] */
        0xBEFE0118u,               /* s_mov_b64 exec, s[24:25] */
        0xBE9C017Eu, 0xBE9E0180u, 0xBEA00180u, 0xBEA200FFu, 16384u,   /* el bucle: s[28:29] = exec, dos mascaras a 0 y el contador */
        0x89FE1E1Cu,               /* s_andn2_b64 exec, s[28:29], s[30:31] */
        0x8122C122u,               /* s_add_i32 s34, s34, -1 */
        0xBF018022u,               /* s_cmp_lg_i32 s34, 0 */
        0xBF840001u,               /* s_cbranch_scc0 +1 */
        0xBF89FFFBu,               /* s_cbranch_execnz -5 (al s_andn2) */
        0x7E0402FAu, 0xFF000002u,  /* v_mov_b32 v2, v2 quad_perm:[0,0,0,0] */
        0x040404FAu, 0xFF005002u,  /* v_sub_f32 v2, v2, v2 quad_perm:[0,0,1,1] */
    };
    base(&p, 1);
    trocar(&p, 3, 0, FLUXO, sizeof FLUXO / 4);
    OK(vale(&p, 1, m), "control de flujo, bucle y DPP valen: %s", m);
    static const uint32_t TAB[] = {
        0xC00E0D00u, 0x00000000u,  /* s_load_dwordx8 s[52:59], s[0:1], 0 */
        0xC00A0F00u, 0x00000020u,  /* s_load_dwordx4 s[60:63], s[0:1], 32 */
        0xC00E1000u, 0x00000030u,  /* el segundo sampler: s[64:71] desde 48 */
        0xC00A1200u, 0x00000050u,
        0xBF8CC07Fu,               /* s_waitcnt lgkmcnt(0) */
        0xF0800F00u, 0x01ED0000u,  /* image_sample v[0:3], v0, s[52:59], s[60:63] */
        0xF0800F00u, 0x02500000u,  /* image_sample con s[64:71], s[72:75] */
    };
    base(&p, 1); p.c.flags = G4V4_F_TAB; p.c.namost = 2;
    trocar(&p, 3, 0, TAB, sizeof TAB / 4);
    OK(vale(&p, 1, m), "la tabla de texturas vale: %s", m);
    p.c.namost = 1; OK(!vale(&p, 1, m), "la tabla con mas texturas que las declaradas no vale");
    base(&p, 1); p.c.flags = G4V4_F_TAB; p.c.namost = 2;
    trocar(&p, 3, 0, TAB, sizeof TAB / 4); p.w[4] = 0x100; OK(!vale(&p, 1, m), "s_load fuera de la tabla");
    base(&p, 1); p.c.flags = G4V4_F_TAB; p.c.namost = 2;
    trocar(&p, 3, 0, TAB, sizeof TAB / 4); p.w[3] = 0xC00E0D04u; OK(!vale(&p, 1, m), "s_load con otra base");
    base(&p, 1); p.c.flags = G4V4_F_TAB; p.c.namost = 2;
    trocar(&p, 3, 0, TAB, sizeof TAB / 4); p.w[13] = 0x01CD0000u; OK(!vale(&p, 1, m), "muestreo con un S# que no es el suyo");
    base(&p, 1); p.c.flags = G4V4_F_TAB; p.c.namost = 2;
    { static const uint32_t s52[] = { 0xBEB4017Eu }; trocar(&p, 3, 0, s52, 1); }
    OK(!vale(&p, 1, m), "con tabla, las mascaras no llegan a los SGPR de los descriptores");
    /* revisión de la D642: sin cargar o sin esperar la tabla, los SGPR 52+ tendrían lo de otra onda */
    base(&p, 1); p.c.flags = G4V4_F_TAB; p.c.namost = 2;
    trocar(&p, 3, 0, TAB, sizeof TAB / 4); p.w[11] = 0xBF8C0F70u; OK(!vale(&p, 1, m), "muestreo sin s_waitcnt lgkmcnt(0)");
    base(&p, 1); p.c.flags = G4V4_F_TAB; p.c.namost = 2;
    trocar(&p, 3, 0, TAB, sizeof TAB / 4); p.w[9] = p.w[10] = 0x7E040302u;   /* el S# del segundo, cambiado por v_mov v2, v2 */
    OK(!vale(&p, 1, m), "muestreo con un sampler sin cargar");
    base(&p, 1); p.c.flags = G4V4_F_TAB; p.c.namost = 2;
    { static const uint32_t SALTO[] = { 0xBF840000u }; trocar(&p, 3, 0, TAB, sizeof TAB / 4); trocar(&p, 3, 0, SALTO, 1); }
    OK(!vale(&p, 1, m), "salto antes de cargar la tabla");
    base(&p, 1); p.c.flags = G4V4_F_TAB; p.c.namost = 2;
    { static const uint32_t TARDE[] = { 0xC00E0D00u, 0x00000000u }; trocar(&p, 3, 0, TAB, sizeof TAB / 4); trocar(&p, 12, 0, TARDE, 2); }
    OK(!vale(&p, 1, m), "s_load despues de la espera");
    static const uint32_t UMA[] = { 0xF0800F00u, 0x00400000u };   /* image_sample v[0:3], v0, s[0:7], s[8:11] */
    base(&p, 1); p.c.namost = 1; trocar(&p, 3, 0, UMA, 2); OK(vale(&p, 1, m), "una textura por los SGPR de usuario vale: %s", m);
    base(&p, 1); p.c.namost = 1; trocar(&p, 3, 0, UMA, 2); p.w[4] = 0x00410000u; OK(!vale(&p, 1, m), "una textura con otro T#");
}

static void conversoes(void)
{
    static const double zs[] = { 0.0, 1.0, 0.5, 0.25, 0.123456789, 1e-30, 3.0e38, -1.5, 1e-50, 1e300 };
    for (unsigned i = 0; i < sizeof zs / sizeof zs[0]; i++) {
        uint32_t w[2]; memcpy(w, &zs[i], 8);
        uint32_t f = g4v4_f_de_double(w[0], w[1]);
        float esp = (float)zs[i], g; memcpy(&g, &f, 4);
        OK(zs[i] > 1e200 ? f == 0x7F7FFFFFu : zs[i] < 1e-40 && zs[i] > 0 ? f == 0 : fabsf(g - esp) <= fabsf(esp) * 1e-6f, "double %g -> %g (%g)", zs[i], g, esp);
    }
    for (int i = -3; i <= 300; i++) {
        float x = (float)i / 255.0f + (i % 7) * 0.0003f;
        int esp = x <= 0 ? 0 : x >= 1 ? 255 : (int)(x * 255.0f + 0.5f);
        int g = (int)g4v4_unorm8(fb(x));
        OK(g == esp || g == esp + 1 || g == esp - 1, "unorm8(%g) = %d (%d)", x, g, esp);
    }
    OK(g4v4_unorm8(fb(0.5f)) == 128 && g4v4_unorm8(fb(1.0f)) == 255 && g4v4_unorm8(fb(-0.0f)) == 0 && g4v4_unorm8(fb(1e-30f)) == 0, "unorm8 en los bordes");
    OK(g4v4_f_pot2(fb(1.5f), 4) == fb(24.0f) && g4v4_f_pot2(fb(-3.0f), 1) == fb(-6.0f) && g4v4_f_pot2(0, 4) == 0 && g4v4_f_pot2(fb(1e-30f), -100) == 0, "f_pot2");
    OK(g4v4_f_meio(7) == fb(3.5f) && g4v4_f_meio(-9) == fb(-4.5f) && g4v4_f_meio(0) == 0 && g4v4_f_meio(2048) == fb(1024.0f), "f_meio");
    uint32_t vp[6];
    g4v4_vista(10, -4, 640, 480, fb(0.5f), fb(0.5f), vp);
    OK(vp[0] == fb(320.0f) && vp[1] == fb(330.0f) && vp[2] == fb(240.0f) && vp[3] == fb(236.0f) && vp[4] == fb(0.5f) && vp[5] == fb(0.5f), "la vista");
}

static void texturas(void)
{
    g4v4_disp_t d;
    OK(g4v4_disposicao(100, 50, 1, &d) && d.passo_px[0] == 128 && d.filas[0] == 56 && d.bytes == 128 * 56 * 4 && d.off[0] == 0, "un nivel: como las texturas de v1");
    OK(g4v4_disposicao(256, 256, 9, &d) && d.niveis == 7, "256x256 con 9 niveles: se guardan 7 (hasta el de 4x4)");
    static const uint32_t pp[7] = { 256, 128, 64, 32, 16, 16, 16 }, ff[7] = { 256, 128, 64, 32, 16, 8, 4 };
    uint32_t off = 0;
    for (unsigned n = 0; n < 7; n++) {
        OK(d.passo_px[n] == pp[n] && d.filas[n] == ff[n] && d.off[n] == off && !(d.off[n] & 255u), "nivel %u: paso %u filas %u en %u", n, d.passo_px[n], d.filas[n], d.off[n]);
        off += pp[n] * ff[n] * 4;
    }
    OK(d.bytes == off, "el total");
    /* la textura de la autoprueba (32x32, medida en el 745 G3): 64x32, 32x16, 16x8 y 16x4 */
    OK(g4v4_disposicao(32, 32, 6, &d) && d.niveis == 4 && d.passo_px[0] == 64 && d.passo_px[1] == 32 && d.passo_px[2] == 16 && d.passo_px[3] == 16 &&
       d.off[1] == 8192 && d.off[2] == 8192 + 2048 && d.off[3] == 8192 + 2048 + 512 && d.bytes == 8192 + 2048 + 512 + 256, "la de 32x32, como se midio");
    OK(g4v4_disposicao_v(256, 256, 9, 1, &d) && d.passo_px[3] == 64 && g4v4_disposicao_v(256, 256, 9, 2 | G4V4_VAR_FILAS1, &d) && d.niveis == 9 && d.passo_px[5] == 8 && d.filas[7] == 2, "las variantes de la disposicion");
    OK(!g4v4_disposicao(0, 4, 1, &d) && !g4v4_disposicao(4, 4, 13, &d) && !g4v4_disposicao(9000, 4, 1, &d), "medidas que no valen");
    uint32_t t[8], s[4], t1[8];
    g4v4_tdesc(t, 0x12345600ull, 256, 128, 256, 1, false);
    gcn3d_tdesc(t1, 0x12345600ull, 256, 128, 256);
    OK(!memcmp(t, t1, sizeof t), "el T# de un nivel es el de v1 (el probado en el 745 G3)");
    g4v4_tdesc(t, 0x12345600ull, 256, 128, 256, 9, true);
    OK(((t[3] >> 16) & 0xF) == 8 && ((t[3] >> 25) & 1) == 1 && ((t[3] >> 12) & 0xF) == 0 && (t[3] >> 28) == 9, "T# con niveles: LAST_LEVEL y POW2_PAD");
    uint32_t s1[4];
    g4v4_sdesc(s, 0, 1, true, false, 0, 9);
    gcn3d_sdesc(s1, 0, 1, true, false);
    OK(s[0] == s1[0] && s[2] == s1[2] && s[3] == s1[3], "el S# sin niveles es el de v1 salvo MAX_LOD");
    OK(((s[1] >> 12) & 0xFFF) == 0, "sin niveles, MAX_LOD 0");
    g4v4_sdesc(s, 2, 2, true, true, 2, 9);
    OK(((s[2] >> 26) & 3) == 2 && ((s[1] >> 12) & 0xFFF) == 0x800 && (s[0] & 7) == 1 && ((s[0] >> 3) & 7) == 1, "S# trilineal con espejo");
}

/* El valor de un registro en una tanda de paquetes SET_*_REG (-1: no está). */
static int64_t reg_em(const uint32_t *p, uint32_t n, uint32_t reg)
{
    int64_t v = -1;
    for (uint32_t i = 0; i < n;) {
        uint32_t h = p[i], op = (h >> 8) & 0xFF, cnt = ((h >> 16) & 0x3FFF) + 1;
        uint32_t ini = op == GCN_PM4_SET_CONTEXT_REG ? GCN_REG_CONTEXTO_INI : op == GCN_PM4_SET_SH_REG ? GCN_REG_SH_INI : op == GCN_PM4_SET_UCONFIG_REG ? GCN_REG_UCONFIG_INI : 0;
        if (ini) { uint32_t r0 = ini + (p[i + 1] & 0xFFFF); if (reg >= r0 && reg < r0 + cnt - 1) v = p[i + 2 + (reg - r0)]; }
        i += 1 + cnt;
    }
    return v;
}
static int tem_op(const uint32_t *p, uint32_t n, uint32_t op)
{
    for (uint32_t i = 0; i < n; i += 2 + ((p[i] >> 16) & 0x3FFF)) if (((p[i] >> 8) & 0xFF) == op) return (int)i;
    return -1;
}

static void desenho(void)
{
    prog_t vs, ps;
    base(&vs, 0); base(&ps, 1);
    vs.c.nvgpr = 37; vs.c.nuni = 4; vs.c.nparam = 2;
    ps.c.nvgpr = 60; ps.c.nuni = 2; ps.c.namost = 1; ps.c.flags = G4V4_F_KILL | G4V4_F_POS | G4V4_F_FACE; ps.c.nparam = 3; ps.c.ent_masc = 5;
    g4v4_des_t q;
    memset(&q, 0, sizeof q);
    q.vs = &vs.c; q.ps = &ps.c;
    q.vs_mc = 0x4000100ull; q.ps_mc = 0x4000300ull;
    q.vert_mc = 0x5000040ull; q.vert_bytes = 3 * 16;
    q.uni_mc[0] = 0x5000080ull; q.uni_bytes[0] = 64; q.uni_mc[1] = 0x50000C0ull; q.uni_bytes[1] = 32;
    for (int k = 0; k < 8; k++) q.tex[k] = 0x1000u + (uint32_t)k;
    for (int k = 0; k < 4; k++) q.amo[k] = 0x2000u + (uint32_t)k;
    q.modo = 1; q.n = 4;
    q.z_on = q.z_escrita = true; q.z_func = 3;
    q.mez = true; q.src_rgb = 6; q.dst_rgb = 7; q.src_a = 1; q.dst_a = 12; q.eq_rgb = 0; q.eq_a = 2;
    q.cor_mez[0] = fb(0.25f); q.cor_mez[3] = fb(1.0f);
    q.mascara = 0xB; q.cull = 2; q.frente_ccw = true;
    q.off_on = true; q.off_fator = fb(1.0f); q.off_unid = fb(2.0f); q.zbits = 16;
    q.tx0 = 4; q.ty0 = 8; q.tx1 = 100; q.ty1 = 60;
    g4v4_vista(0, 0, 128, 64, fb(0.5f), fb(0.5f), q.vp);
    static uint32_t w[512];
    gcn_pm4_t b;
    gcn_pm4_iniciar(&b, w, 512);
    OK(g4v4_desenho(&b, &q, true) && !b.erro, "el dibujo v4 se monta");
    OK(b.n <= G4V4_DESENHO_DW, "y cabe en G4V4_DESENHO_DW (%u de %u)", b.n, G4V4_DESENHO_DW);
    OK(reg_em(w, b.n, 0xA200) == (2 | 4 | 3 << 4), "DB_DEPTH_CONTROL %llx", (long long)reg_em(w, b.n, 0xA200));
    OK(reg_em(w, b.n, 0xA203) == 0x50, "DB_SHADER_CONTROL con KILL_ENABLE");
    OK(reg_em(w, b.n, 0xA1E0) == (int64_t)(1u << 30 | 1u << 29 | 4u | 5u << 8 | 1u << 16 | 4u << 21 | 19u << 24), "CB_BLEND0_CONTROL %llx", (long long)reg_em(w, b.n, 0xA1E0));
    OK(reg_em(w, b.n, 0xA105) == fb(0.25f) && reg_em(w, b.n, 0xA108) == fb(1.0f), "el color constante de la mezcla");
    OK(reg_em(w, b.n, 0xA08E) == 0xB, "CB_TARGET_MASK");
    OK(reg_em(w, b.n, 0xA094) == (int64_t)(0x80000000u | 8u << 16 | 4u) && reg_em(w, b.n, 0xA095) == (60 << 16 | 100), "la tijera");
    OK(reg_em(w, b.n, 0xA204) == 1 << 24, "PA_CL_CLIP_CNTL: el volumen de GL");
    OK(reg_em(w, b.n, 0xA10F) == fb(64.0f) && reg_em(w, b.n, 0xA112) == fb(32.0f) && reg_em(w, b.n, 0xA113) == fb(0.5f), "la vista");
    OK(reg_em(w, b.n, 0xA205) == (1 << 2 | 2 | 1 << 11 | 1 << 12), "PA_SU_SC_MODE_CNTL %llx", (long long)reg_em(w, b.n, 0xA205));
    OK(reg_em(w, b.n, 0xA2DE) == 0xF0 && reg_em(w, b.n, 0xA2E0) == fb(16.0f) && reg_em(w, b.n, 0xA2E1) == fb(8.0f), "el desplazamiento de poligonos (Z de 16)");
    OK(reg_em(w, b.n, 0xA191) == 0 && reg_em(w, b.n, 0xA192) == 1 && reg_em(w, b.n, 0xA193) == 0x20, "SPI_PS_INPUT_CNTL: lo que el VS no exporta, el valor por defecto");
    OK(reg_em(w, b.n, 0xA1B1) == 1 << 1 && reg_em(w, b.n, 0xA1B6) == 3, "la cuenta de parametros");
    OK(reg_em(w, b.n, 0xA1B3) == 0x1F02 && reg_em(w, b.n, 0xA1B4) == 0x1F02 && reg_em(w, b.n, 0xA1B8) == 1 << 24, "las entradas del PS (posicion y cara)");
    OK(reg_em(w, b.n, 0x2C48) == 0x40001 && reg_em(w, b.n, 0x2C08) == 0x40003, "las direcciones de los sombreadores");
    OK((reg_em(w, b.n, 0x2C4A) & 0x3F) == 9 && ((reg_em(w, b.n, 0x2C4A) >> 6) & 0xF) == 12 && reg_em(w, b.n, 0x2C4B) == 32, "RSRC1/2 del VS: 40 VGPR, 104 SGPR, 16 de usuario");
    OK((reg_em(w, b.n, 0x2C0A) & 0x3F) == 14, "RSRC1 del PS: 60 VGPR");
    OK(reg_em(w, b.n, 0x2C4C) == 0x5000040 && reg_em(w, b.n, 0x2C4E) == 48 && ((reg_em(w, b.n, 0x2C4D) >> 16) & 0x3FFF) == 16, "el V# de los vertices");
    OK(reg_em(w, b.n, 0x2C50) == 0x5000080 && reg_em(w, b.n, 0x2C52) == 64, "el V# de los uniformes del VS");
    OK(reg_em(w, b.n, 0x2C0C) == 0x1000 && reg_em(w, b.n, 0x2C13) == 0x1007 && reg_em(w, b.n, 0x2C14) == 0x2000, "T# y S# del PS");
    OK(reg_em(w, b.n, 0x2C18) == 0x50000C0 && reg_em(w, b.n, 0x2C1A) == 32, "el V# de los uniformes del PS");
    OK(reg_em(w, b.n, GCN_mmVGT_PRIMITIVE_TYPE) == (int64_t)(GCN_PRIM_TIRA), "la tira");
    OK(tem_op(w, b.n, GCN_PM4_DRAW_INDEX_AUTO) >= 0 && tem_op(w, b.n, GCN_PM4_DRAW_INDEX_2) < 0, "DRAW_INDEX_AUTO");
    /* con índices de 32 bits y la tabla de texturas */
    q.idx_mc = 0x5000100ull; q.idx32 = true; ps.c.flags |= G4V4_F_TAB; ps.c.namost = 2; q.tab_mc[1] = 0x5000200ull;
    gcn_pm4_iniciar(&b, w, 512);
    OK(g4v4_desenho(&b, &q, false) && !b.erro, "con indices y tabla");
    int di = tem_op(w, b.n, GCN_PM4_DRAW_INDEX_2), it = tem_op(w, b.n, GCN_PM4_INDEX_TYPE);
    OK(di >= 0 && w[di + 2] == 0x5000100u && w[di + 4] == 4 && it >= 0 && w[it + 1] == 1, "DRAW_INDEX_2 con INDEX_TYPE de 32 bits");
    OK(reg_em(w, b.n, 0x2C0C) == 0x5000200 && reg_em(w, b.n, 0x2C0D) == 0 && reg_em(w, b.n, 0x2C14) == 0, "la direccion de la tabla en s[0:1] del PS");
    OK(reg_em(w, b.n, 0xA200) == 0 && !(reg_em(w, b.n, 0xA205) & (3 << 11)), "sin Z: ni prueba ni desplazamiento");
    /* lo que no vale */
    g4v4_des_t r = q;
    r.vs_mc = 0x4000101ull; gcn_pm4_iniciar(&b, w, 512); OK(!g4v4_desenho(&b, &r, true), "sombreador sin alinear a 256");
    r = q; r.src_rgb = 15; gcn_pm4_iniciar(&b, w, 512); OK(!g4v4_desenho(&b, &r, true), "factor de mezcla fuera de rango");
    r = q; r.tx1 = 2; gcn_pm4_iniciar(&b, w, 512); OK(!g4v4_desenho(&b, &r, true), "tijera al reves");
    r = q; r.n = 2; gcn_pm4_iniciar(&b, w, 512); OK(!g4v4_desenho(&b, &r, true), "menos de 3 vertices");
    r = q; r.tab_mc[1] = 0; gcn_pm4_iniciar(&b, w, 512); OK(!g4v4_desenho(&b, &r, true), "tabla sin direccion");
    gcn_pm4_iniciar(&b, w, 100); OK(!g4v4_desenho(&b, &q, true) && b.erro, "sin sitio en el lote: error, no desborda");
    /* la vuelta a v1-v3 */
    gcn3d_alvo_t a = { 0x4100000ull, 64, 64, 64, 64, 0x4200000ull, 24, false };
    gcn_pm4_iniciar(&b, w, 512);
    OK(g4v4_sair(&b, &a) && !b.erro && b.n <= G4V4_SAIR_DW, "g4v4_sair cabe en G4V4_SAIR_DW (%u)", b.n);
    OK(reg_em(w, b.n, 0xA204) == 0x0C000000 && reg_em(w, b.n, 0xA205) == 0 && reg_em(w, b.n, 0xA1B1) == 2 << 1 && reg_em(w, b.n, 0xA1B6) == 3 &&
       reg_em(w, b.n, 0xA1B3) == 2 && reg_em(w, b.n, 0xA1B8) == 0 && reg_em(w, b.n, 0xA193) == 2 && reg_em(w, b.n, 0xA105) == 0, "y repone el estado fijo de v1-v3");
}

int main(void)
{
    comprobador();
    conversoes();
    texturas();
    desenho();
    printf("gcn v4: %d comprobaciones, %d fallos\n", feitas, falhas);
    return falhas ? 1 : 0;
}
