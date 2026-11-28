// SPDX-License-Identifier: GPL-2.0-or-later
/* r600_v4_unidad.c - prueba en el PC de la lógica pura de gpu3d v4 en las R6xx/R7xx (D491, r600_v4_pacotes.c):
 * la disposición de las texturas con niveles y caras contra una segunda cuenta escrita como r600_texture_size de Linux,
 * el comprobador de programas (acepta los del driver y rechaza lo que podría escribir en la memoria o salirse), el
 * formato de las lecturas de atributos, double -> float y los registros del estado de ES 2.0 (factores de mezcla,
 * operaciones del esténcil, vista, desplazamiento de polígonos, SPI).
 *
 *   gcc -O2 -Wall -DR600_ANFITRION -Ikernel/inc tests/r600_v4_unidad.c kernel/dispositivos/r600_v4_pacotes.c \
 *       kernel/dispositivos/r600_3d_pacotes.c -lm */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>
#include "r600_3d.h"

static int falhas, casos;
#define VER(c, ...) do { casos++; if (!(c)) { falhas++; if (falhas < 40) { printf("FALLO: "); printf(__VA_ARGS__); printf("\n"); } } } while (0)

static uint32_t fb(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

/* ---------------------------------------------------------------- texturas: la cuenta de Linux (r600_cs.c) */
static uint32_t minify(uint32_t s, uint32_t l)
{
    uint32_t v = s >> l;
    if (!v) v = 1;
    if (l) { uint32_t p = 1; while (p < v) p <<= 1; v = p; }
    return v;
}
static void linux_size(uint32_t nfaces, uint32_t llevel, uint32_t w0, uint32_t h0, uint32_t ba, uint32_t base_align, uint32_t *l0, uint32_t *mip)
{
    uint32_t offset = 0;
    for (uint32_t i = 0; i <= llevel; i++) {
        uint32_t nbx = (minify(w0, i) + ba - 1) / ba * ba, nby = minify(h0, i);
        uint32_t size = nbx * nby * 4 * (nfaces ? nfaces : 1);
        if (i == 0) *l0 = size;
        if (i == 0 || i == 1) offset = (offset + base_align - 1) / base_align * base_align;
        offset += size;
    }
    *mip = llevel ? offset - *l0 : *l0;
}

static void texturas(void)
{
    uint32_t sem = 1;
    for (int k = 0; k < 400; k++) {
        sem = sem * 1103515245u + 12345u;
        int w = 1 + (int)((sem >> 8) % 700), h = 1 + (int)((sem >> 18) % 500), alin = (k & 1) ? 128 : 64, faces = (k % 5 == 0) ? 6 : 1;
        if (faces == 6) h = w;
        int niv = 1, m = w > h ? w : h;
        while (m > 1) { m >>= 1; niv++; }
        if (k & 2) niv = 1 + (int)((sem >> 4) % (unsigned)niv);
        uint32_t grupo = alin == 128 ? 512 : 256;
        r6v4_tex_t t;
        r6v4_tex_disposicao(&t, w, h, niv, faces, alin, grupo);
        uint32_t l0, mip;
        linux_size(faces == 6 ? 6 : 0, (uint32_t)niv - 1, (uint32_t)w, (uint32_t)h, (uint32_t)alin, grupo, &l0, &mip);
        VER(t.off[0] == 0 && t.face_bytes[0] * (uint32_t)faces == l0, "nivel 0 %dx%d caras %d: %u contra %u", w, h, faces, t.face_bytes[0] * faces, l0);
        if (niv > 1) {
            VER(t.off[1] % grupo == 0 && t.off[1] >= l0, "nivel 1 sin alinear: %u", t.off[1]);
            VER(t.total - t.off[1] == mip, "niveles 1.. de %dx%d (%d): %u contra %u", w, h, niv, t.total - t.off[1], mip);
        }
        for (int i = 0; i < niv; i++) {
            VER(t.larg[i] == (uint32_t)(w >> i ? w >> i : 1) && t.alt[i] == (uint32_t)(h >> i ? h >> i : 1), "tamaño del nivel %d", i);
            VER(t.passo[i] % (uint32_t)alin == 0 && t.passo[i] >= minify((uint32_t)w, (uint32_t)i), "paso del nivel %d", i);
            if (i > 1) VER(t.off[i] == t.off[i - 1] + t.face_bytes[i - 1] * (uint32_t)faces, "niveles seguidos");
        }
    }
}

/* ---------------------------------------------------------------- comprobador de programas */
static uint8_t blob[4096];
static int montar(const r6v4_cab_t *c, const uint32_t *p, int n)
{
    memcpy(blob, c, sizeof *c);
    memcpy(blob + sizeof *c, p, (size_t)n * 4);
    memset(blob + sizeof *c + 4 * n, 0, 4);
    return (int)sizeof *c + 4 * n + 4;
}

static void comprobador(void)
{
    char m[80];
    for (int r7 = 0; r7 < 2; r7++) {
        uint32_t pv[16], pf[16];
        r6v4_cab_t cv, cf;
        int nv = r6v4_limpar_vs(pv, &cv, r7), nf = r6v4_limpar_fs(pf, &cf, r7);
        int b = montar(&cv, pv, nv);
        VER(r6v4_validar(blob, (uint32_t)b, 0, r7, m, sizeof m), "el de vértices de limpiar se rechaza: %s", m);
        VER(!r6v4_validar(blob, (uint32_t)b, 1, r7, m, sizeof m), "acepta un programa de otra etapa");
        VER(!r6v4_validar(blob, (uint32_t)b, 0, !r7, m, sizeof m), "acepta otra generación");
        VER(!r6v4_validar(blob, (uint32_t)b - 4, 0, r7, m, sizeof m), "acepta un tamaño equivocado");
        b = montar(&cf, pf, nf);
        VER(r6v4_validar(blob, (uint32_t)b, 1, r7, m, sizeof m), "el de fragmentos de limpiar se rechaza: %s", m);
        /* lo que no se puede: */
        struct { int fs, pal; uint32_t mask, val; const char *que; } mal[] = {
            { 1, 3, 0x7Fu << 23, 0x24u << 23, "exportación a memoria (MEM_SCRATCH)" },
            { 1, 3, 0x7Fu << 23, 0x22u << 23, "MEM_STREAM" },
            { 1, 2, 3u << 13, 2u << 13, "exportación de fragmentos que no es PIXEL" },
            { 1, 2, 0x1FFFu, 61u, "exportación al Z" },
            { 1, 1, 0xFu << 26, 0xAu << 26, "ALU_POP_AFTER sin PUSH" },
            { 1, 0, 0xFu << 22, 1u << 22, "kcache" },
            { 1, 1, 3u, 1u, "kcache (modo 1)" },
            { 1, 1, 0x7Fu << 18, 7u << 18, "cláusula ALU más larga que el programa" },
            { 1, 5, 0x7Fu << 21, 9u << 21, "escritura en un GPR que no es suyo" },
            { 1, 3, 1u << 21, 0, "sin fin de programa" },
            { 0, 8, 0xFFu << 8, 3u << 8, "lectura de vértices de un búfer que no es suyo" },
            { 0, 8, 0x1Fu, 2u, "lectura de memoria (MEM)" },
            { 0, 2, 0x1FFFu, 62u, "POS1" },
            { 0, 4, 0x1FFFu, 3u, "PARAM fuera de nparam" },
            { 0, 1, 0x7Fu << 23, 18u << 23, "CALL" },
            { 0, 0, 0xFFFFFFFFu, 100u, "lecturas fuera del programa" },
        };
        for (unsigned k = 0; k < sizeof mal / sizeof mal[0]; k++) {
            uint32_t q[16];
            r6v4_cab_t c = mal[k].fs ? cf : cv;
            memcpy(q, mal[k].fs ? pf : pv, sizeof q);
            q[mal[k].pal] = (q[mal[k].pal] & ~mal[k].mask) | mal[k].val;
            b = montar(&c, q, mal[k].fs ? nf : nv);
            VER(!r6v4_validar(blob, (uint32_t)b, (uint32_t)mal[k].fs, r7, m, sizeof m), "acepta: %s", mal[k].que);
        }
        /* cabeceras malas */
        r6v4_cab_t c = cv;
        c.ngpr = 57; b = montar(&c, pv, nv);
        VER(!r6v4_validar(blob, (uint32_t)b, 0, r7, m, sizeof m), "acepta 57 GPR en vértices");
        c = cv; c.magia ^= 1; b = montar(&c, pv, nv);
        VER(!r6v4_validar(blob, (uint32_t)b, 0, r7, m, sizeof m), "acepta otra magia");
        c = cv; c.vtx_pal[0] = 12; b = montar(&c, pv, nv);
        VER(!r6v4_validar(blob, (uint32_t)b, 0, r7, m, sizeof m), "acepta una lectura de atributo fuera de su sitio");
        c = cf; c.namost = 0; b = montar(&c, pf, nf);
        VER(r6v4_validar(blob, (uint32_t)b, 1, r7, m, sizeof m), "rechaza el de fragmentos sin texturas");
        b = montar(&cv, pv, nv);
        blob[b - 1] = 1;
        VER(!r6v4_validar(blob, (uint32_t)b, 0, r7, m, sizeof m), "acepta sin el 0 final");
    }
}

/* ---------------------------------------------------------------- formatos y double */
static void formatos(void)
{
    static const uint32_t fmt[5] = { 0, 0x0E, 0x1E, 0x30, 0x23 };
    for (int n = 1; n <= 4; n++) {
        uint32_t w[4] = { 0x11223344u, 0xFFFFFFFFu, 0x55u, 0 };
        r6v4_vtx_formato(w, n);
        uint32_t s[4] = { (w[1] >> 9) & 7, (w[1] >> 12) & 7, (w[1] >> 15) & 7, (w[1] >> 18) & 7 };
        VER(((w[1] >> 22) & 0x3F) == fmt[n], "formato de %d floats", n);
        for (int c = 0; c < 4; c++) VER(s[c] == (c < n ? (uint32_t)c : c == 3 ? 5u : 4u), "dst_sel %d de %d floats", c, n);
        VER((w[1] & 0x1FFu) == 0x1FFu && (w[1] >> 28) == 0xFu && w[0] == 0x11223344u, "toca lo que no es el formato");
    }
    uint32_t sem = 7;
    for (int k = 0; k < 20000; k++) {
        sem = sem * 1103515245u + 12345u;
        double d = k < 4 ? (double[]){ 0.0, 1.0, 0.5, 0.25 }[k] : (double)(sem >> 1) / 2147483648.0;
        uint32_t lo, hi;
        memcpy(&lo, &d, 4); memcpy(&hi, (uint8_t *)&d + 4, 4);
        VER(r6v4_f_de_double(lo, hi) == fb((float)d), "double %.17g", d);
    }
}

/* ---------------------------------------------------------------- registros del estado */
static uint32_t regs[0x1000];
static uint8_t  posto[0x1000];
static void decodificar(const r6_lote_t *l)
{
    memset(posto, 0, sizeof posto);
    for (int i = 0; i < l->n;) {
        uint32_t h = l->p[i], op = (h >> 8) & 0xFF, n = ((h >> 16) & 0x3FFF) + 1;
        if ((h >> 30) == 3 && (op == R63D_IT_SET_CONTEXT_REG || op == R63D_IT_SET_CONFIG_REG)) {
            uint32_t base = op == R63D_IT_SET_CONTEXT_REG ? 0x28000u : 0x8000u, r = base + l->p[i + 1] * 4;
            for (uint32_t k = 0; k + 1 < n; k++) {
                uint32_t a = (r + 4 * k) & 0xFFFFu;
                if (base == 0x28000u) { regs[(a >> 2) & 0xFFF] = l->p[i + 2 + k]; posto[(a >> 2) & 0xFFF] = 1; }
            }
        }
        i += (int)n + 1;
    }
}
#define REG(a) regs[((a) & 0xFFFFu) >> 2 & 0xFFF]

static void estado(void)
{
    static uint32_t b[1024];
    r6_lote_t l;
    /* factores: los de V_028804_BLEND_* de Mesa (r600d.h) */
    static const uint32_t hw[15] = { 0, 1, 2, 3, 8, 9, 4, 5, 6, 7, 13, 14, 19, 20, 10 };
    for (uint32_t f = 0; f < 15; f++) {
        gpu3d_v4_estado_t e;
        memset(&e, 0, sizeof e);
        e.mez_on = 1; e.src_rgb = f; e.dst_rgb = 14 - f; e.src_a = f; e.dst_a = 1; e.eq_rgb = f % 3; e.eq_a = 2;
        e.vp[2] = 320; e.vp[3] = 240; e.z_escala = fb(0.5f); e.z_trasl = fb(0.5f); e.masc_cor = 15;
        r63d_lote(&l, b, 1024);
        r6v4_estado(&l, &e, 320, 240, 24, true, false, false);
        decodificar(&l);
        uint32_t bc = REG(0x28804);
        static const uint32_t comb[3] = { 0, 1, 4 };
        VER((bc & 0x1F) == hw[f] && ((bc >> 8) & 0x1F) == hw[14 - f] && ((bc >> 5) & 7) == comb[f % 3] && ((bc >> 21) & 7) == 4 &&
            (bc >> 29 & 1), "CB_BLEND_CONTROL del factor %u: %x", f, bc);
        VER(REG(0x28780) == bc, "CB_BLEND0_CONTROL");
    }
    /* esténcil: KEEP ZERO REPLACE INCR DECR INCR_WRAP DECR_WRAP INVERT -> 0 1 2 3 4 6 7 5 */
    static const uint32_t ops[8] = { 0, 1, 2, 3, 4, 6, 7, 5 };
    for (uint32_t o = 0; o < 8; o++) {
        gpu3d_v4_estado_t e;
        memset(&e, 0, sizeof e);
        e.est_on = 1; e.z_on = 1; e.z_func = 3; e.z_escrita = 1;
        e.est[0] = (gpu3d_v4_est_t){ 5, 0x12, 0x34, 0x56, o, (o + 1) & 7, (o + 2) & 7 };
        e.est[1] = (gpu3d_v4_est_t){ 2, 0x78, 0x9A, 0xBC, (o + 3) & 7, (o + 4) & 7, (o + 5) & 7 };
        e.vp[2] = 64; e.vp[3] = 64;
        r63d_lote(&l, b, 1024);
        r6v4_estado(&l, &e, 64, 64, 24, true, false, false);
        decodificar(&l);
        uint32_t d = REG(0x28800);
        VER((d & 1) && (d >> 1 & 1) && (d >> 2 & 1) && ((d >> 4) & 7) == 3 && (d >> 7 & 1), "DB_DEPTH_CONTROL: %x", d);
        VER(((d >> 8) & 7) == 5 && ((d >> 11) & 7) == ops[o] && ((d >> 17) & 7) == ops[(o + 1) & 7] && ((d >> 14) & 7) == ops[(o + 2) & 7],
            "esténcil de frente (op %u): %x", o, d);
        VER(((d >> 20) & 7) == 2 && ((d >> 23) & 7) == ops[(o + 3) & 7] && ((d >> 29) & 7) == ops[(o + 4) & 7] && ((d >> 26) & 7) == ops[(o + 5) & 7],
            "esténcil de espaldas (op %u): %x", o, d);
        VER(REG(0x28430) == (0x12u | 0x34u << 8 | 0x56u << 16) && REG(0x28434) == (0x78u | 0x9Au << 8 | 0xBCu << 16), "DB_STENCILREFMASK");
        /* sin esténcil en el destino: nada de esténcil */
        r63d_lote(&l, b, 1024);
        r6v4_estado(&l, &e, 64, 64, 16, false, false, false);
        decodificar(&l);
        VER(!(REG(0x28800) & 1), "esténcil sin esténcil en el destino");
    }
    /* vista, tijera, caras, desplazamiento */
    uint32_t sem = 99;
    for (int k = 0; k < 500; k++) {
        sem = sem * 1103515245u + 12345u;
        gpu3d_v4_estado_t e;
        memset(&e, 0, sizeof e);
        e.vp[0] = (int)(sem % 300); e.vp[1] = (int)((sem >> 9) % 200); e.vp[2] = 1 + (int)((sem >> 3) % 1000); e.vp[3] = 1 + (int)((sem >> 13) % 900);
        e.tij_on = k & 1; e.tij[0] = (int)((sem >> 5) % 100) - 10; e.tij[1] = (int)((sem >> 7) % 100) - 10; e.tij[2] = 50; e.tij[3] = 3000;
        e.cull = (uint32_t)(k % 4); e.frente_ccw = (k >> 2) & 1;
        e.off_on = 1; e.off_fator = fb(1.5f + (float)(k % 7)); e.off_unid = fb(2.0f * (float)(k % 5) - 3.0f);
        int zb = k % 3 ? 24 : 16;
        r63d_lote(&l, b, 1024);
        r6v4_estado(&l, &e, 800, 600, zb, false, false, false);
        decodificar(&l);
        float vx = (float)e.vp[2] / 2.0f, ox = (float)e.vp[0] + vx, vy = (float)e.vp[3] / 2.0f, oy = (float)e.vp[1] + vy;
        VER(REG(0x2843C) == fb(vx) && REG(0x28440) == fb(ox) && REG(0x28444) == fb(vy) && REG(0x28448) == fb(oy), "vista %d %d %d %d",
            e.vp[0], e.vp[1], e.vp[2], e.vp[3]);
        uint32_t su = REG(0x28814);
        VER((su & 3) == e.cull && ((su >> 2) & 1) == !e.frente_ccw && (su >> 11 & 1) && (su >> 12 & 1), "PA_SU_SC_MODE_CNTL %x", su);
        float uni = 2.0f * (float)(k % 5) - 3.0f;
        VER(REG(0x28E00) == fb((1.5f + (float)(k % 7)) * 16.0f) && REG(0x28E04) == fb(uni * (zb == 16 ? 4.0f : 2.0f)), "desplazamiento de polígonos");
        VER((REG(0x28DF8) & 0xFF) == (uint32_t)(uint8_t)(zb == 16 ? -16 : -24), "POLY_OFFSET_DB_FMT_CNTL");
        uint32_t tl = REG(0x28240), br = REG(0x28244);
        int x0 = e.tij_on ? (e.tij[0] < 0 ? 0 : e.tij[0]) : 0, y0 = e.tij_on ? (e.tij[1] < 0 ? 0 : e.tij[1]) : 0;
        int x1 = e.tij_on ? e.tij[0] + 50 : 800, y1 = e.tij_on ? 600 : 600;
        if (x1 > 800) x1 = 800;
        VER((tl & 0x7FFF) == (uint32_t)x0 && ((tl >> 16) & 0x7FFF) == (uint32_t)y0 && (br & 0x7FFF) == (uint32_t)x1 && ((br >> 16) & 0x7FFF) == (uint32_t)y1,
            "tijera %x %x", tl, br);
        VER(REG(0x28818) == (0x3Fu | 1u << 10) && REG(0x28810) == 1u << 24, "recorte y VTE de v4");
    }
    /* SPI: un de vértices con 3 PARAM y uno de fragmentos con varying, gl_FragCoord y gl_FrontFacing */
    r6v4_cab_t vs, fs;
    memset(&vs, 0, sizeof vs); memset(&fs, 0, sizeof fs);
    vs.ngpr = 8; vs.pilha = 2; vs.nparam = 5; vs.sem[0] = 2; vs.sem[1] = 1; vs.sem[2] = 3; vs.sem[3] = 0xFE; vs.sem[4] = 4;
    fs.ngpr = 12; fs.pilha = 3; fs.nparam = 4; fs.sem[0] = 1; fs.sem[1] = 0; fs.sem[2] = 3; fs.sem[3] = 0; fs.pos_gpr = 1; fs.face_gpr = 3;
    fs.flags = R6V4_F_KILL;
    r63d_lote(&l, b, 1024);
    r6v4_programas(&l, &vs, 0x12300, &fs, 0x45600);
    decodificar(&l);
    VER(REG(0x28858) == 0x123 && REG(0x28840) == 0x456 && REG(0x28868) == (8u | 2u << 8) && (REG(0x28850) & 0xFFFF) == (12u | 3u << 8), "programas");
    VER(REG(0x28614) == (2u | 1u << 8 | 3u << 16 | 0xFEu << 24) && (REG(0x28618) & 0xFF) == 4 && REG(0x286C4) == (4u << 1), "SPI_VS_OUT");
    VER((REG(0x28644) & 0xFF) == 1 && (REG(0x28648) & (1u << 10)) && (REG(0x28648) & 0xFF) == 0 && (REG(0x28650) & (1u << 10)), "SPI_PS_INPUT_CNTL");
    uint32_t c0 = REG(0x286CC), c1 = REG(0x286D0);
    VER((c0 & 0x3F) == 4 && (c0 >> 8 & 1) && ((c0 >> 10) & 0x1F) == 1 && (c0 >> 28 & 1), "SPI_PS_IN_CONTROL_0 %x", c0);
    VER((c1 >> 8 & 1) && ((c1 >> 12) & 0x1F) == 3 && !((c1 >> 11) & 1), "SPI_PS_IN_CONTROL_1 %x", c1);
    VER(REG(0x286D8) == 1 && (REG(0x2880C) & (1u << 6)) && !((REG(0x2880C) >> 4) & 3), "SPI_INPUT_Z y DB_SHADER_CONTROL con discard");
    /* una textura de cubo con niveles */
    r6v4_tex_t t;
    r6v4_tex_disposicao(&t, 64, 64, 7, 6, 128, 512);
    gpu3d_v4_amostra_t a = { 5, 1, 2, 1, 0, 2 };
    r63d_lote(&l, b, 1024);
    r6v4_textura(&l, false, 2, 0x100000, &t, true, &a);
    /* recurso 2 (SET_RESOURCE desde 0x38000 + 2 * 28) */
    VER(l.p[0] >> 8 == (0xC0000000u | 7u << 16 | (uint32_t)R63D_IT_SET_RESOURCE << 8) >> 8 && l.p[1] == 14, "recurso del cubo");
    VER((l.p[2] & 7) == 3 && ((l.p[2] >> 8) & 0x7FF) == 128 / 8 - 1 && (l.p[2] >> 19) == 63, "palabra 0 del cubo %x", l.p[2]);
    VER(l.p[4] == 0x1000 && l.p[5] == (0x100000 + t.off[1]) >> 8 && (l.p[7] & 0xF) == 6 && ((l.p[7] >> 17) & 0x1FFF) == 5, "niveles y caras del cubo");
    uint32_t s0 = l.p[11];
    VER((s0 & 7) == 2 && ((s0 >> 3) & 7) == 2 && ((s0 >> 9) & 7) == 1 && ((s0 >> 12) & 7) == 1 && ((s0 >> 17) & 3) == 2, "muestreador %x", s0);
}

/* El lote que devuelve el motor a v1 al cerrar una sesión v4 (v4_fechar en gpu3d_r600_v4.inc): en el dv7, con 96 palabras
 * no cabía («un lote de ordenes no cupo en su bufer» al cerrar cada sesión). */
static void lote_sair(void)
{
    static uint32_t b[384];
    r6_lote_t l;
    int n = 0;
    for (int sbu = 0; sbu < 2; sbu++) {
        r63d_lote(&l, b, 384);
        r6v4_sair(&l);
        r63d_spi(&l, 3);
        r63d_estado_v1(&l);
        r63d_alvo(&l, 0x100000, 0x200000, 1280, 832, 1280, 800, 24, sbu != 0);
        VER(!l.cheio, "el lote de volver a v1 cabe en 384 palabras (%d)", l.n);
        if (l.n > n) n = l.n;
    }
    VER(n > 96, "el lote de volver a v1 pasa de 96 palabras (%d): la prueba ve el fallo del dv7", n);
}

int main(void)
{
    lote_sair();
    texturas();
    comprobador();
    formatos();
    estado();
    printf("r600 v4: %d comprobaciones, %d fallos\n", casos, falhas);
    return falhas ? 1 : 0;
}
