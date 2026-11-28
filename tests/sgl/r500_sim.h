// SPDX-License-Identifier: GPL-3.0-only
/* r500_sim.h - simulador pequeño de los programas de la R500 que emite la libsgl (D490): el PVS (vértices, en fp32) y el
 * US (fragmentos, de 2x2 en 2x2, con fp24 aproximado si se pide). Solo para el PC (tests/sgl/es20_r500.c).
 *
 * Es un modelo de la máquina escrito a partir de la descripción de los campos (r300_reg.h de Mesa 25.2.5, MIT) y de las
 * reglas que usa Mesa, independiente del emisor (userland/libsgl/sgl_r500.c): si los dos no se entienden, la prueba lo ve.
 * Lo que modela además a propósito:
 *   - las lecturas de textura de un bloque leen todos sus orígenes antes de escribir (radeon_pair_schedule.c), así una
 *     lectura dependiente en el mismo bloque da un valor viejo;
 *   - KIL descarta también con -0 (radeon_dataflow_swizzles.c);
 *   - las reglas de los semáforos de textura y que la última instrucción sea la salida (si no, error);
 *   - en el PVS, que una instrucción lea dos entradas o dos constantes distintas es un error, y también una MAD de tres
 *     temporales sin la macro.
 * No modela el RS (las varyings llegan ya a los registros 2 ..), ni las derivadas reales del MDH/MDV (las da como la CPU:
 * derecha menos izquierda y arriba menos abajo dentro del cuadrado). */
#ifndef R500_SIM_H
#define R500_SIM_H
#include <math.h>
#include <stdint.h>
#include <string.h>

typedef void (*r5sim_tex_fn)(int unid, int cubo, int op, const float c[4], float out[4]);   /* op: 1 LD, 4 sesgo, 5 nivel */

static int r5sim_fp24;
/* si no es NULL, las lecturas de textura de las 4 vías de una vez (con las coordenadas de todas: el nivel de detalle) */
typedef void (*r5sim_tex4_fn)(int unid, int cubo, int op, float c[4][4], float out[4][4]);   /* [vía][comp] */
static r5sim_tex4_fn r5sim_tex4;
/* para probar la autoprueba de la libsgl con una «tarjeta» de otras convenciones (tests/sgl/r500_falso.c) */
static int r5sim_seno_rad, r5sim_ddy_neg;

static float r5s_f24(float x)
{
    if (!r5sim_fp24 || !(x == x) || isinf(x)) return x;
    union { float f; uint32_t u; } a = { x };
    uint32_t e = (a.u >> 23) & 255u;
    if (e == 0) { a.u &= 0x80000000u; return a.f; }       /* sin subnormales */
    a.u = (a.u + (1u << 6)) & ~((1u << 7) - 1u);         /* 16 bits de mantisa, redondeo al más próximo */
    return a.f;
}

/* ------------------------------------------------------------ PVS */
typedef struct { float t[32][4], e[32][4], k[256][4], s[16][4]; char erro[80]; } r5sim_vs_t;

static float r5s_comp(const float *r, unsigned sw) { return sw < 4 ? r[sw] : sw == 4 ? 0.0f : 1.0f; }

static int r5s_vs_src(r5sim_vs_t *m, uint32_t w, float o[4], unsigned *cls, unsigned *ind)
{
    *cls = w & 3u; *ind = (w >> 5) & 255u;
    if (w & (1u << 4)) { strcpy(m->erro, "PVS: direccionamiento relativo"); return 0; }
    const float *r = *cls == 0 ? (*ind < 32 ? m->t[*ind] : NULL) : *cls == 1 ? (*ind < 32 ? m->e[*ind] : NULL) : *cls == 2 ? m->k[*ind] : NULL;
    if (!r) { strcpy(m->erro, "PVS: origen fuera"); return 0; }
    for (int c = 0; c < 4; c++) {
        unsigned sw = (w >> (13 + 3 * c)) & 7u;
        if (sw > 5) { strcpy(m->erro, "PVS: swizzle raro"); return 0; }
        float v = r5s_comp(r, sw);
        if (w & (1u << 3)) v = fabsf(v);
        if (w & (1u << (25 + c))) v = -v;
        o[c] = v;
    }
    return 1;
}

/* p: 4 palabras por instrucción */
static int r5sim_vs(r5sim_vs_t *m, const uint32_t *p, int n)
{
    for (int i = 0; i < n; i++) {
        const uint32_t *I = p + 4 * i;
        uint32_t d = I[0];
        unsigned op = d & 63u, math = (d >> 6) & 1u, macro = (d >> 7) & 1u, dt = (d >> 8) & 15u, di = (d >> 13) & 127u, we = (d >> 20) & 15u;
        int sat = math ? (d >> 25) & 1 : (d >> 24) & 1;
        if (d & ((1u << 12) | (3u << 26) | (3u << 29) | (1u << 31))) { strcpy(m->erro, "PVS: bits de destino raros"); return 0; }
        float a[4], b[4], c[4], r[4];
        unsigned ca, ia, cb, ib, cc, ic;
        if (!r5s_vs_src(m, I[1], a, &ca, &ia) || !r5s_vs_src(m, I[2], b, &cb, &ib) || !r5s_vs_src(m, I[3], c, &cc, &ic)) return 0;
        /* la máquina no lee dos entradas ni dos constantes distintas en una instrucción */
        unsigned cls[3] = { ca, cb, cc }, ind[3] = { ia, ib, ic };
        for (int x = 0; x < 3; x++) for (int y = x + 1; y < 3; y++)
            if (cls[x] == cls[y] && cls[x] != 0 && ind[x] != ind[y]) { strcpy(m->erro, "PVS: dos entradas o constantes distintas"); return 0; }
        if (!macro && !math && op == 4 && ca == 0 && cb == 0 && cc == 0 && ia != ib && ia != ic && ib != ic) { strcpy(m->erro, "PVS: MAD de tres temporales sin macro"); return 0; }
        if (!macro && !math && op == 25 && ca == 0 && cb == 0 && cc == 0 && ia != ib && ia != ic && ib != ic) { strcpy(m->erro, "PVS: CMP de tres temporales"); return 0; }
        if (macro) {
            if (op != 0) { strcpy(m->erro, "PVS: macro desconocida"); return 0; }
            for (int k = 0; k < 4; k++) r[k] = a[k] * b[k] + c[k];
        } else if (math) {
            float x = a[0], v;
            switch (op) {
            case 6: v = 1.0f / x; break;
            case 8: v = 1.0f / sqrtf(x); break;
            case 11: v = exp2f(x); break;
            case 12: v = log2f(x); break;
            case 16: v = sinf(x); if (x < -3.1416f || x > 3.1416f) { strcpy(m->erro, "PVS: SIN fuera de [-pi, pi]"); return 0; } break;
            case 17: v = cosf(x); if (x < -3.1416f || x > 3.1416f) { strcpy(m->erro, "PVS: COS fuera de [-pi, pi]"); return 0; } break;
            default: strcpy(m->erro, "PVS: operación matemática desconocida"); return 0;
            }
            for (int k = 0; k < 4; k++) r[k] = v;
        } else {
            switch (op) {
            case 1: { float s = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]; for (int k = 0; k < 4; k++) r[k] = s; break; }
            case 2: for (int k = 0; k < 4; k++) r[k] = a[k] * b[k]; break;
            case 3: for (int k = 0; k < 4; k++) r[k] = a[k] + b[k]; break;
            case 4: for (int k = 0; k < 4; k++) r[k] = a[k] * b[k] + c[k]; break;
            case 6: for (int k = 0; k < 4; k++) r[k] = a[k] - floorf(a[k]); break;
            case 7: for (int k = 0; k < 4; k++) r[k] = a[k] > b[k] ? a[k] : b[k]; break;
            case 8: for (int k = 0; k < 4; k++) r[k] = a[k] < b[k] ? a[k] : b[k]; break;
            case 9: for (int k = 0; k < 4; k++) r[k] = a[k] >= b[k] ? 1.0f : 0.0f; break;
            case 10: for (int k = 0; k < 4; k++) r[k] = a[k] < b[k] ? 1.0f : 0.0f; break;
            case 25: for (int k = 0; k < 4; k++) r[k] = a[k] >= 0.0f ? b[k] : c[k]; break;
            case 27: for (int k = 0; k < 4; k++) r[k] = a[k] == b[k] ? 1.0f : 0.0f; break;
            case 28: for (int k = 0; k < 4; k++) r[k] = a[k] != b[k] ? 1.0f : 0.0f; break;
            default: strcpy(m->erro, "PVS: operación desconocida"); return 0;
            }
        }
        float *dst = dt == 0 ? (di < 32 ? m->t[di] : NULL) : dt == 2 ? (di < 16 ? m->s[di] : NULL) : NULL;
        if (!dst) { strcpy(m->erro, "PVS: destino raro"); return 0; }
        for (int k = 0; k < 4; k++) if (we & (1u << k)) { float v = r[k]; if (sat) v = v > 0 ? (v < 1 ? v : 1) : 0; dst[k] = v; }
    }
    return 1;
}

/* ------------------------------------------------------------ US */
typedef struct {
    float t[128][4][4];      /* [registro][comp][vía] */
    float k[256][4];
    float cor[4][4];         /* [comp][vía] */
    int   morto;             /* bits de vía */
    int   saiu;
    char  erro[80];
} r5sim_fs_t;

static float r5s_mod(float v, unsigned mod) { if (mod & 2) v = fabsf(v); if (mod & 1) v = -v; return v; }

static float r5s_ler(r5sim_fs_t *m, uint32_t addr, int comp, int via, int *ok)
{
    if (addr & (1u << 7) && !(addr & 0x100u)) { *ok = 0; return 0; }   /* sin usar */
    if (addr & (1u << 9)) { *ok = 0; return 0; }
    if (addr & 0x100u) return m->k[addr & 255u][comp];
    return m->t[addr & 127u][comp][via];
}

/* un argumento: sel (0-2 origen), swz (comps), mod */
static float r5s_arg(r5sim_fs_t *m, const uint32_t rgb[3], const uint32_t alfa[3], unsigned sel, unsigned swz, unsigned mod, int via, int *ok)
{
    if (sel > 2) { *ok = 0; return 0; }
    float v;
    if (swz < 3) v = r5s_ler(m, rgb[sel], (int)swz, via, ok);
    else if (swz == 3) v = r5s_ler(m, alfa[sel], 3, via, ok);
    else if (swz == 4) v = 0.0f;
    else if (swz == 5) v = 0.5f;
    else if (swz == 6) v = 1.0f;
    else { *ok = 0; return 0; }
    return r5s_mod(v, mod);
}

static float r5s_omod(float v, unsigned o)
{
    static const float f[8] = { 1, 2, 4, 8, 0.5f, 0.25f, 0.125f, 1 };
    return v * f[o & 7];
}

static float r5s_sat(float v) { return v > 0 ? (v < 1 ? v : 1) : 0; }

/* p: 6 palabras por instrucción; tex: las texturas */
static int r5sim_fs(r5sim_fs_t *m, const uint32_t *p, int n, r5sim_tex_fn tex, uint32_t cubo)
{
    m->morto = 0; m->saiu = 0;
    for (int i = 0; i < n; i++) {
        const uint32_t *I = p + 6 * i;
        unsigned tipo = I[0] & 3u;
        int ultima = (I[0] >> 8) & 1;
        if (tipo == 2) { strcpy(m->erro, "US: control de flujo"); return 0; }
        if (tipo == 3) {
            /* un bloque de lecturas: todas leen antes de que escriba ninguna */
            int j = i;
            while (j < n && (p[6 * j] & 3u) == 3u) j++;
            for (int q = i; q < j; q++) {
                int sem = (p[6 * q] >> 2) & 1, acq = (p[6 * q + 1] >> 25) & 1, ult = q == j - 1;
                if (sem != ult || acq != ult) { strcpy(m->erro, "US: semáforos de textura mal puestos"); return 0; }
            }
            float val[64][4][4];
            int nq = j - i;
            if (nq > 64) { strcpy(m->erro, "US: bloque de texturas enorme"); return 0; }
            for (int q = i; q < j; q++) {
                const uint32_t *T = p + 6 * q;
                unsigned src = T[2] & 127u, unid = (T[1] >> 16) & 15u, inst = (T[1] >> 22) & 7u;
                if (T[2] & (1u << 7)) { strcpy(m->erro, "US: textura relativa"); return 0; }
                if (r5sim_tex4 && inst != 2) {
                    float c4[4][4], o4[4][4];
                    for (int v = 0; v < 4; v++) for (int k = 0; k < 4; k++) c4[v][k] = m->t[src][(T[2] >> (8 + 2 * k)) & 3u][v];
                    if (inst != 1 && inst != 4 && inst != 5) { strcpy(m->erro, "US: lectura de textura rara"); return 0; }
                    r5sim_tex4((int)unid, (cubo >> unid) & 1, (int)inst, c4, o4);
                    for (int v = 0; v < 4; v++) for (int k = 0; k < 4; k++) val[q - i][k][v] = r5s_f24(o4[v][k]);
                    continue;
                }
                for (int v = 0; v < 4; v++) {
                    float c[4];
                    for (int k = 0; k < 4; k++) c[k] = m->t[src][(T[2] >> (8 + 2 * k)) & 3u][v];
                    if (inst == 2) {   /* KIL: con -0 también (signbit) */
                        for (int k = 0; k < 4; k++) if (signbit(c[k])) m->morto |= 1 << v;
                        continue;
                    }
                    if (inst != 1 && inst != 4 && inst != 5) { strcpy(m->erro, "US: lectura de textura rara"); return 0; }
                    float o[4];
                    tex((int)unid, (cubo >> unid) & 1, (int)inst, c, o);
                    for (int k = 0; k < 4; k++) val[q - i][k][v] = r5s_f24(o[k]);
                }
            }
            for (int q = i; q < j; q++) {
                const uint32_t *T = p + 6 * q;
                if (((T[1] >> 22) & 7u) == 2) continue;
                unsigned dst = (T[2] >> 16) & 127u, wm = (T[0] >> 11) & 15u;
                for (int k = 0; k < 4; k++) {
                    if (!(wm & (1u << k))) continue;
                    unsigned sw = (T[2] >> (24 + 2 * k)) & 3u;
                    for (int v = 0; v < 4; v++) m->t[dst][k][v] = val[q - i][sw][v];
                }
            }
            if ((p[6 * (j - 1)] >> 8) & 1) { strcpy(m->erro, "US: la última instrucción es una textura"); return 0; }
            i = j - 1;
            continue;
        }
        /* ALU / OUT */
        if (!((I[0] >> 2) & 1)) { strcpy(m->erro, "US: ALU sin TEX_SEM_WAIT"); return 0; }
        uint32_t rgb[3], alfa[3];
        for (int s = 0; s < 3; s++) { rgb[s] = (I[1] >> (10 * s)) & 1023u; alfa[s] = (I[2] >> (10 * s)) & 1023u; }
        if ((I[1] >> 30) || (I[2] >> 30)) { /* presub: no lo usamos */ }
        unsigned rop = I[5] & 15u, aop = I[4] & 15u, rdest = (I[5] >> 4) & 127u, adest = (I[4] >> 4) & 127u;
        unsigned romod = (I[3] >> 26) & 7u, aomod = (I[4] >> 26) & 7u;
        unsigned rA = I[3] & 8191u, rB = (I[3] >> 13) & 8191u, rC = (I[5] >> 12) & 8191u;
        unsigned aA = (I[4] >> 12) & 127u, aB = (I[4] >> 19) & 127u, aC = (I[5] >> 25) & 127u;
        unsigned wmr = (I[0] >> 11) & 7u, wma = (I[0] >> 14) & 1u, omr = (I[0] >> 15) & 7u, oma = (I[0] >> 18) & 1u;
        int clr = (I[0] >> 19) & 1, cla = (I[0] >> 20) & 1;
        float R[3][4], A[4];
        int ok = 1;
        for (int v = 0; v < 4; v++) {
            float ar[3][3], aa[3];
            unsigned args[3] = { rA, rB, rC }, argsa[3] = { aA, aB, aC };
            for (int x = 0; x < 3; x++) {
                for (int c = 0; c < 3; c++) {
                    unsigned sw = (args[x] >> (2 + 3 * c)) & 7u;
                    /* solo se leen los registros que hacen falta (los argumentos no usados apuntan a constantes) */
                    ar[x][c] = r5s_arg(m, rgb, alfa, args[x] & 3u, sw, (args[x] >> 11) & 3u, v, &ok);
                }
                aa[x] = r5s_arg(m, rgb, alfa, argsa[x] & 3u, (argsa[x] >> 2) & 7u, (argsa[x] >> 5) & 3u, v, &ok);
            }
            if (!ok) break;
            float dp3 = ar[0][0] * ar[1][0] + ar[0][1] * ar[1][1] + ar[0][2] * ar[1][2], dp4 = dp3 + aa[0] * aa[1];
            /* alfa */
            float a;
            switch (aop) {
            case 0: a = aa[0] * aa[1] + aa[2]; break;
            case 1: a = rop == 2 ? dp4 : dp3; break;
            case 2: a = aa[0] < aa[1] ? aa[0] : aa[1]; break;
            case 3: a = aa[0] > aa[1] ? aa[0] : aa[1]; break;
            case 6: a = aa[2] >= 0.0f ? aa[0] : aa[1]; break;
            case 7: a = aa[0] - floorf(aa[0]); break;
            case 8: a = exp2f(aa[0]); break;
            case 9: a = log2f(aa[0]); break;
            case 10: a = 1.0f / aa[0]; break;
            case 11: a = 1.0f / sqrtf(aa[0]); break;
            case 12: a = r5sim_seno_rad ? sinf(aa[0]) : sinf(aa[0] * 6.28318530718f); if (!r5sim_seno_rad && (aa[0] < -1e-4f || aa[0] > 1.0001f)) { strcpy(m->erro, "US: SIN fuera de [0, 1)"); return 0; } break;
            case 13: a = r5sim_seno_rad ? cosf(aa[0]) : cosf(aa[0] * 6.28318530718f); if (!r5sim_seno_rad && (aa[0] < -1e-4f || aa[0] > 1.0001f)) { strcpy(m->erro, "US: COS fuera de [0, 1)"); return 0; } break;
            case 14: case 15: a = 0; break;   /* derivadas: abajo, por el cuadrado */
            default: strcpy(m->erro, "US: operación de alfa desconocida"); return 0;
            }
            A[v] = a;
            for (int c = 0; c < 3; c++) {
                float x;
                switch (rop) {
                case 0: x = ar[0][c] * ar[1][c] + ar[2][c]; break;
                case 1: x = dp3; break;
                case 2: x = dp4; break;
                case 4: x = ar[0][c] < ar[1][c] ? ar[0][c] : ar[1][c]; break;
                case 5: x = ar[0][c] > ar[1][c] ? ar[0][c] : ar[1][c]; break;
                case 8: x = ar[2][c] >= 0.0f ? ar[0][c] : ar[1][c]; break;
                case 9: x = ar[0][c] - floorf(ar[0][c]); break;
                case 10: x = a; break;
                case 11: case 12: x = 0; break;
                default: strcpy(m->erro, "US: operación de color desconocida"); return 0;
                }
                R[c][v] = x;
            }
        }
        if (!ok) { strcpy(m->erro, "US: argumento lee un origen sin usar o raro"); return 0; }
        /* MDH/MDV: la derivada del argumento A dentro del cuadrado (vías 0 1 / 2 3: 0 abajo a la izquierda) */
        if (rop == 11 || rop == 12 || aop == 14 || aop == 15) {
            float av[4][4];   /* [comp][vía] del argumento A */
            for (int v = 0; v < 4; v++) {
                for (int c = 0; c < 3; c++) av[c][v] = r5s_arg(m, rgb, alfa, rA & 3u, (rA >> (2 + 3 * c)) & 7u, (rA >> 11) & 3u, v, &ok);
                av[3][v] = r5s_arg(m, rgb, alfa, aA & 3u, (aA >> 2) & 7u, (aA >> 5) & 3u, v, &ok);
            }
            for (int c = 0; c < 4; c++) {
                int h = c < 3 ? rop == 11 : aop == 14;
                if (c < 3 && rop != 11 && rop != 12) continue;
                if (c == 3 && aop != 14 && aop != 15) continue;
                float d0, d1;
                if (h) { d0 = av[c][1] - av[c][0]; d1 = av[c][3] - av[c][2]; }
                else { d0 = av[c][2] - av[c][0]; d1 = av[c][3] - av[c][1]; if (r5sim_ddy_neg) { d0 = -d0; d1 = -d1; } }
                float o[4] = { d0, d0, d1, d1 };
                if (!h) { o[0] = d0; o[1] = d1; o[2] = d0; o[3] = d1; }
                for (int v = 0; v < 4; v++) { if (c < 3) R[c][v] = o[v]; else A[v] = o[v]; }
            }
        }
        for (int v = 0; v < 4; v++) {
            for (int c = 0; c < 3; c++) { float x = r5s_omod(R[c][v], romod); if (clr) x = r5s_sat(x); R[c][v] = r5s_f24(x); }
            float x = r5s_omod(A[v], aomod); if (cla) x = r5s_sat(x); A[v] = r5s_f24(x);
        }
        if (tipo == 1) {
            if (wmr || wma) { strcpy(m->erro, "US: salida que también escribe un temporal"); return 0; }
            for (int v = 0; v < 4; v++) {
                for (int c = 0; c < 3; c++) if (omr & (1u << c)) m->cor[c][v] = R[c][v];
                if (oma) m->cor[3][v] = A[v];
            }
            m->saiu = 1;
            if (!ultima || i != n - 1) { strcpy(m->erro, "US: la salida no es la última"); return 0; }
        } else {
            for (int v = 0; v < 4; v++) {
                for (int c = 0; c < 3; c++) if (wmr & (1u << c)) m->t[rdest][c][v] = R[c][v];
                if (wma) m->t[adest][3][v] = A[v];
            }
            if (ultima) { strcpy(m->erro, "US: LAST en una instrucción que no es la salida"); return 0; }
        }
    }
    if (!m->saiu) { strcpy(m->erro, "US: sin salida"); return 0; }
    return 1;
}

#endif
