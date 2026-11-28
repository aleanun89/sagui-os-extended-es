// SPDX-License-Identifier: GPL-3.0-only
/* r600_sim.c - simulador en el PC de los programas R6xx/R7xx que emite sgl_r600.c (D491) y comparación contra el
 * intérprete de la RI (sgl_ri_cpu.c), sombreador a sombreador.
 *
 * QEMU no emula ninguna Radeon: esto es la validación sin hardware. El simulador NO usa nada del traductor: lee el
 * formato de r600_v4.h y decodifica cada palabra con los campos del ISA (r600_sq.h de Mesa, como el decodificador de
 * tests/r600_v3_unidad.c, cuyos programas ya funcionan en el dv7), comprueba otra vez las reglas de lectura de cada
 * grupo VLIW, ejecuta las cuatro vías de un cuadrado (o 4 vértices) con máscaras y la pila de control de flujo, y
 * guarda las exportaciones. Además cada programa pasa por r6v4_validar (lo que hará el kernel) y la lectura de los
 * atributos se cambia con r6v4_vtx_formato (lo que hará el driver en cada dibujo).
 *
 * Uso: lo llama sgl2_gpu.c al enlazar cada programa (solo en el PC, con SGL2_R600=fichero; símbolo débil) y escribe una
 * línea por programa y generación: «OK ...», «CPU motivo» (no se traduce: va por la CPU, no es un fallo) o «DIF ...». La
 * prueba tests/h491_r600_es2.py lo compila con es20conf, es20demo, es20ext y con los sombreadores de glmark2.
 *
 * Lo que no puede saber: si la tarjeta entiende esas palabras igual (eso lo dice la autoprueba v4 en el dv7), la
 * precisión de las transcendentes del hardware (aquí, libm) ni lo que hace la tarjeta con un índice fuera de rango
 * (esas pruebas se descartan). */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sgl2.h"
#include "sgl_r600.h"
#define R600_ANFITRION 1
#include "../../kernel/inc/r600_3d.h"

/* ---------------------------------------------------------------- estado del simulador */
typedef struct {
    int tipo, salvo, entao, brk, cont, iter;
} ent_t;
typedef struct {
    const r6v4_cab_t *cab;
    const uint32_t *p;
    int r7, ent8;
    uint32_t g[128][4][4];         /* [gpr][canal][vía], bits */
    float cfl[256][4];
    int ar[4];
    int ativo, morto;
    ent_t pil[64]; int np;
    int push, loop, pil_nec;
    /* vértices: atributos */
    const float *at[R6V4_MAX_ATRIB]; int at_passo[R6V4_MAX_ATRIB], at_comps[R6V4_MAX_ATRIB];
    /* salidas */
    float pos[4][4], par[R6V4_MAX_PARAM][4][4], cor[4][4];
    int npar_exp, pos_exp, cor_exp;
    ri_amostrar_fn amostrar; void *actx;
    int fx[3][2], fora;            /* ficheros de la RI en GPR (entradas, temporales, salidas) para los índices; «fora»: se
                                    * salió del fichero (la CPU lo sujeta al borde, la tarjeta no: la prueba se descarta) */
    char erro[200];
    long passos;
} sim_t;

static void serro(sim_t *s, const char *m, unsigned a, unsigned b)
{
    if (s->erro[0]) return;
    snprintf(s->erro, sizeof s->erro, "%s (%u, %u)", m, a, b);
}

static float bf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t fb(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

static int pilha_nec(const sim_t *s, int vpm)
{
    int el = (s->loop) * s->ent8 + s->push;
    if (vpm || s->push > 0) el += 2;
    return (el + 3) / 4;
}

/* ---------------------------------------------------------------- ALU */
typedef struct { uint32_t sel, rel, chan, neg, abs; } src_t;
typedef struct {
    int op3, op, ns, wm, uem, upred, omod, idx, clamp, dst, drel, ch, ranura;
    src_t s[3];
} ins_t;

static int n_fontes(int op3, int op)
{
    if (op3) return 3;
    switch (op) {
    case 0x19: case 0x10: case 0x11: case 0x14: case 0x18: case 0x60: case 0x61: case 0x63: case 0x66: case 0x69:
    case 0x6B: case 0x6E: case 0x6F: return 1;
    case 0x1A: return 0;
    }
    return 2;
}
static int so_trans(int op3, int op) { return !op3 && (op == 0x61 || op == 0x63 || op == 0x66 || op == 0x69 || op == 0x6B || op == 0x6E || op == 0x6F); }

/* ¿El registro r (base + índice) está en el mismo fichero de la RI que la base? */
static int dentro(const sim_t *s, int base, int r)
{
    for (int f = 0; f < 3; f++)
        if (base >= s->fx[f][0] && base < s->fx[f][1]) return r >= s->fx[f][0] && r < s->fx[f][1];
    return 0;
}

static float ler(sim_t *s, const src_t *x, int v, const uint32_t *lit)
{
    uint32_t b;
    if (x->sel < 128) {
        int r = (int)x->sel + (x->rel ? s->ar[v] : 0);
        if (x->rel && !dentro(s, (int)x->sel, r)) { s->fora = 1; r = r < 0 ? 0 : r > 127 ? 127 : r; }
        b = s->g[r][x->chan][v];
    } else if (x->sel >= 256 && x->sel < 512) {
        int k = (int)x->sel - 256 + (x->rel ? s->ar[v] : 0);
        if (k < 0 || k >= (int)s->cab->nuni) { if (x->rel) s->fora = 1; else serro(s, "constante fuera de las del programa", (unsigned)k, s->cab->nuni); k = k < 0 ? 0 : k > 255 ? 255 : k; }
        b = fb(s->cfl[k][x->chan]);
    } else switch (x->sel) {
        case 248: b = 0; break;
        case 249: b = fb(1.0f); break;
        case 250: b = 1; break;
        case 251: b = 0xFFFFFFFFu; break;
        case 252: b = fb(0.5f); break;
        case 253: b = lit[x->chan]; break;
        default: serro(s, "origen no admitido", x->sel, 0); b = 0;
    }
    float f = bf(b);
    if (x->abs) f = fabsf(f);
    if (x->neg) f = -f;
    return f;
}
static uint32_t ler_bits(sim_t *s, const src_t *x, int v, const uint32_t *lit)
{
    if (x->sel < 128 && !x->abs && !x->neg) {
        int r = (int)x->sel + (x->rel ? s->ar[v] : 0);
        if (r < 0 || r > 127) r = 0;
        return s->g[r][x->chan][v];
    }
    return fb(ler(s, x, v, lit));
}

static float mul9(float a, float b) { return (a == 0.0f || b == 0.0f) ? 0.0f : a * b; }   /* MUL de DX9: 0 * x = 0 */

/* Las reglas de lectura otra vez, con código propio: VEC_012 / SCL_210, constantes y literales. */
static int portos(sim_t *s, ins_t *in, int n)
{
    int hw[3][4], nk = 0, ka[8], kc[8];
    for (int c = 0; c < 3; c++) for (int k = 0; k < 4; k++) hw[c][k] = -1;
    for (int i = 0; i < n; i++) {
        ins_t *x = &in[i];
        int k = 0;
        for (int j = 0; j < x->ns; j++) {
            uint32_t sel = x->s[j].sel;
            if (sel >= 256 && sel < 512) {
                int el = s->r7 ? (int)x->s[j].chan / 2 : (int)x->s[j].chan, q = 0;
                while (q < nk && !(ka[q] == (int)sel && kc[q] == el)) q++;
                if (q == nk) { if (nk == (s->r7 ? 2 : 4)) return 0; ka[nk] = (int)sel; kc[nk] = el; nk++; }
            }
            if (sel >= 248 && sel != 254 && sel != 255) k++;
        }
        if (x->ranura == 4 && k > 2) return 0;
        for (int j = 0; j < x->ns; j++) {
            uint32_t sel = x->s[j].sel;
            if (sel >= 128) continue;
            int ciclo = x->ranura == 4 ? 2 - j : j;
            if (x->ranura == 4 && ciclo < k) return 0;
            if (x->ranura < 4 && j == 1 && sel == x->s[0].sel && x->s[1].chan == x->s[0].chan) continue;
            int *h = &hw[ciclo][x->s[j].chan];
            if (*h == -1) *h = (int)sel;
            else if (*h != (int)sel) return 0;
        }
    }
    return 1;
}

static void cubo_face(float x, float y, float z, float *sc, float *tc, float *ma, int *face)
{
    float ax = fabsf(x), ay = fabsf(y), az = fabsf(z);
    if (ax >= ay && ax >= az) { *ma = x; *face = x >= 0 ? 0 : 1; *sc = x >= 0 ? -z : z; *tc = -y; }
    else if (ay >= az) { *ma = y; *face = y >= 0 ? 2 : 3; *sc = x; *tc = y >= 0 ? z : -z; }
    else { *ma = z; *face = z >= 0 ? 4 : 5; *sc = z >= 0 ? x : -x; *tc = -y; }
}

/* Ejecuta una cláusula ALU de «cnt» ranuras desde la palabra de 64 bits «addr». */
static void clausula_alu(sim_t *s, uint32_t addr, uint32_t cnt)
{
    uint32_t k = 0;
    int ar_carregado = 0;
    while (k < cnt && !s->erro[0]) {
        ins_t in[5];
        int n = 0, ocup[5] = { 0, 0, 0, 0, 0 };
        uint32_t maxlit = 0;
        for (;;) {
            if (k >= cnt || n == 5) { serro(s, "grupo sin LAST", k, cnt); return; }
            uint32_t w0 = s->p[2 * (addr + k)], w1 = s->p[2 * (addr + k) + 1];
            k++;
            ins_t *x = &in[n++];
            memset(x, 0, sizeof *x);
            x->s[0] = (src_t){ w0 & 0x1FFu, (w0 >> 9) & 1u, (w0 >> 10) & 3u, (w0 >> 12) & 1u, 0 };
            x->s[1] = (src_t){ (w0 >> 13) & 0x1FFu, (w0 >> 22) & 1u, (w0 >> 23) & 3u, (w0 >> 25) & 1u, 0 };
            x->idx = (int)((w0 >> 26) & 7u);
            if ((w0 >> 29) & 3u) serro(s, "PRED_SEL", w0, 0);
            uint32_t op3 = (w1 >> 13) & 0x1Fu;
            if (op3 >= 8) {
                x->op3 = 1; x->op = (int)op3; x->wm = 1;
                x->s[2] = (src_t){ w1 & 0x1FFu, (w1 >> 9) & 1u, (w1 >> 10) & 3u, (w1 >> 12) & 1u, 0 };
            } else {
                x->s[0].abs = w1 & 1u; x->s[1].abs = (w1 >> 1) & 1u;
                x->uem = (int)((w1 >> 2) & 1u); x->upred = (int)((w1 >> 3) & 1u); x->wm = (int)((w1 >> 4) & 1u);
                x->omod = (int)(s->r7 ? (w1 >> 5) & 3u : (w1 >> 6) & 3u);
                x->op = (int)(s->r7 ? (w1 >> 7) & 0x7FFu : (w1 >> 8) & 0x3FFu);
                if (x->omod) serro(s, "OMOD", (unsigned)x->op, 0);
            }
            x->ns = n_fontes(x->op3, x->op);
            x->dst = (int)((w1 >> 21) & 0x7Fu); x->drel = (int)((w1 >> 28) & 1u); x->ch = (int)((w1 >> 29) & 3u); x->clamp = (int)(w1 >> 31);
            if ((w1 >> 18) & 7u) serro(s, "BANK_SWIZZLE distinto de 0", w1, 0);
            if (so_trans(x->op3, x->op)) x->ranura = 4;
            else if (!ocup[x->ch]) x->ranura = x->ch;
            else { serro(s, "dos instrucciones del mismo canal sin transcendente", (unsigned)x->ch, 0); return; }
            if (ocup[x->ranura]) { serro(s, "dos instrucciones en la ranura t", 0, 0); return; }
            ocup[x->ranura] = 1;
            for (int j = 0; j < x->ns; j++) if (x->s[j].sel == 253 && x->s[j].chan + 1u > maxlit) maxlit = x->s[j].chan + 1u;
            if (x->s[0].rel || x->s[1].rel || x->s[2].rel || x->drel) {
                if (!ar_carregado) serro(s, "índice sin MOVA en la cláusula", 0, 0);
                if (x->idx != 0) serro(s, "INDEX_MODE distinto de AR_X", (unsigned)x->idx, 0);
            }
            if (w0 >> 31) break;
        }
        uint32_t lit[4] = { 0, 0, 0, 0 };
        for (uint32_t i = 0; i < maxlit; i++) lit[i] = s->p[2 * (addr + k) + i];
        k += (maxlit + 1) / 2;
        if (!portos(s, in, n)) { serro(s, "el grupo no cumple las reglas de lectura", addr + k, (unsigned)n); return; }
        /* las DOT4 y la CUBE ocupan las cuatro ranuras vectoriales */
        int dot = 0, cube = 0;
        for (int i = 0; i < n; i++) { if (!in[i].op3 && in[i].op == 0x50) dot++; if (!in[i].op3 && in[i].op == 0x52) cube++; }
        if ((dot && dot != 4) || (cube && cube != 4)) { serro(s, "DOT4 o CUBE sin sus cuatro ranuras", (unsigned)dot, (unsigned)cube); return; }
        int ativo = s->ativo & ~s->morto, novo_ativo = s->ativo, mata = 0;
        uint32_t res[5][4];
        int escreve[5];
        for (int i = 0; i < n; i++) escreve[i] = 0;
        int mova = 0, mova_v[4] = { 0, 0, 0, 0 };
        for (int v = 0; v < 4; v++) {
            if (!(ativo & (1 << v))) continue;
            float d4 = 0, cx = 0, cy = 0, cz = 0;
            if (dot) for (int i = 0; i < n; i++) if (!in[i].op3 && in[i].op == 0x50) d4 += mul9(ler(s, &in[i].s[0], v, lit), ler(s, &in[i].s[1], v, lit));
            if (dot) { /* orden x, y, z, w como la CPU */
                d4 = 0;
                for (int c = 0; c < 4; c++) for (int i = 0; i < n; i++)
                    if (!in[i].op3 && in[i].op == 0x50 && in[i].ranura == c) d4 = c ? d4 + mul9(ler(s, &in[i].s[0], v, lit), ler(s, &in[i].s[1], v, lit)) : mul9(ler(s, &in[i].s[0], v, lit), ler(s, &in[i].s[1], v, lit));
            }
            if (cube) {
                float a[4][2];
                for (int i = 0; i < n; i++) if (!in[i].op3 && in[i].op == 0x52) { a[in[i].ranura][0] = ler(s, &in[i].s[0], v, lit); a[in[i].ranura][1] = ler(s, &in[i].s[1], v, lit); }
                /* CUBE(R.zzxy, R.yxzz): x = ranura z fuente 0, y = ranura w fuente 0, z = ranura x fuente 0 */
                cx = a[2][0]; cy = a[3][0]; cz = a[0][0];
                if (a[1][1] != cx || a[0][1] != cy || a[1][0] != cz || a[2][1] != cz || a[3][1] != cz) serro(s, "CUBE con fuentes que no cuadran", 0, 0);
            }
            for (int i = 0; i < n; i++) {
                ins_t *x = &in[i];
                float a = x->ns > 0 ? ler(s, &x->s[0], v, lit) : 0, b = x->ns > 1 ? ler(s, &x->s[1], v, lit) : 0, c = x->ns > 2 ? ler(s, &x->s[2], v, lit) : 0;
                float r = 0;
                int eb = 0;
                uint32_t rb = 0;
                if (x->op3) {
                    switch (x->op) {
                    case 0x10: r = mul9(a, b) + c; break;
                    case 0x1A: r = a >= 0.0f ? b : c; break;
                    default: serro(s, "OP3 desconocida", (unsigned)x->op, 0);
                    }
                } else switch (x->op) {
                    case 0x00: r = a + b; break;
                    case 0x01: r = mul9(a, b); break;
                    case 0x03: r = a > b ? a : b; break;
                    case 0x04: r = a < b ? a : b; break;
                    case 0x08: r = a == b ? 1.0f : 0.0f; break;
                    case 0x09: r = a > b ? 1.0f : 0.0f; break;
                    case 0x0A: r = a >= b ? 1.0f : 0.0f; break;
                    case 0x0B: r = a != b ? 1.0f : 0.0f; break;
                    case 0x10: r = a - floorf(a); break;
                    case 0x11: r = truncf(a); break;
                    case 0x14: r = floorf(a); break;
                    case 0x18: case 0x60: mova = 1; mova_v[v] = (int)ler_bits(s, &x->s[0], v, lit); continue;
                    case 0x19: rb = ler_bits(s, &x->s[0], v, lit); eb = 1; break;
                    case 0x1A: continue;
                    case 0x23:                                   /* PRED_SETNE */
                        if (!x->uem) serro(s, "PRED_SETNE sin UPDATE_EXECUTE_MASK", 0, 0);
                        if (!(a != b)) novo_ativo &= ~(1 << v);
                        continue;
                    case 0x2D: if (a > b) mata |= 1 << v; continue;
                    case 0x50: r = d4; break;
                    case 0x52: {
                        float sc, tc, ma; int f;
                        cubo_face(cx, cy, cz, &sc, &tc, &ma, &f);
                        r = x->ranura == 0 ? tc : x->ranura == 1 ? sc : x->ranura == 2 ? 2.0f * ma : (float)f;
                        break;
                    }
                    case 0x61: r = exp2f(a); break;
                    case 0x63: r = log2f(a); break;
                    case 0x66: r = 1.0f / a; break;
                    case 0x69: r = 1.0f / sqrtf(a); break;
                    case 0x6B: { float t = truncf(a); int32_t iv = t > 2147483520.0f ? 2147483647 : t < -2147483648.0f ? (int32_t)0x80000000 : (int32_t)t; rb = (uint32_t)iv; eb = 1; break; }
                    case 0x6E: r = (float)(s->r7 ? sin(2.0 * M_PI * a) : sin(a)); if (!s->r7 && (a < -3.1416f || a > 3.1416f)) serro(s, "SIN fuera de -pi..pi", 0, 0); break;
                    case 0x6F: r = (float)(s->r7 ? cos(2.0 * M_PI * a) : cos(a)); break;
                    default: serro(s, "OP2 desconocida", (unsigned)x->op, 0);
                }
                if (!x->wm) continue;
                if (!eb) {
                    if (x->clamp) r = r > 0.0f ? (r < 1.0f ? r : 1.0f) : 0.0f;
                    rb = fb(r);
                }
                res[i][v] = rb;
                escreve[i] = 1;
            }
        }
        for (int i = 0; i < n; i++) {
            if (!escreve[i]) continue;
            for (int v = 0; v < 4; v++) {
                if (!(ativo & (1 << v))) continue;
                int d = in[i].dst + (in[i].drel ? s->ar[v] : 0);
                if (in[i].drel && !dentro(s, in[i].dst, d)) { s->fora = 1; continue; }
                if (d < 0 || d >= (int)s->cab->ngpr) { serro(s, "escritura fuera de los registros", (unsigned)d, s->cab->ngpr); continue; }
                s->g[d][in[i].ch][v] = res[i][v];
            }
        }
        if (mova) { for (int v = 0; v < 4; v++) if (ativo & (1 << v)) s->ar[v] = mova_v[v]; ar_carregado = 1; }
        if (mata) { s->morto |= mata; }
        s->ativo = novo_ativo & ~s->morto;
    }
}

/* ---------------------------------------------------------------- lecturas */
static void clausula_tex(sim_t *s, uint32_t addr, uint32_t cnt, int vtx)
{
    for (uint32_t k = 0; k < cnt; k++) {
        const uint32_t *w = &s->p[2 * addr + 4 * k];
        int ativo = s->ativo & ~s->morto;
        if (vtx) {
            uint32_t buf = (w[0] >> 8) & 0xFFu, src = (w[0] >> 16) & 0x7Fu, ssx = (w[0] >> 24) & 3u, dst = w[1] & 0x7Fu;
            uint32_t sel[4] = { (w[1] >> 9) & 7u, (w[1] >> 12) & 7u, (w[1] >> 15) & 7u, (w[1] >> 18) & 7u }, fmt = (w[1] >> 22) & 0x3Fu;
            int nc = fmt == 0x0E ? 1 : fmt == 0x1E ? 2 : fmt == 0x30 ? 3 : fmt == 0x23 ? 4 : 0;
            if (!nc || buf >= R6V4_MAX_ATRIB || !s->at[buf]) { serro(s, "lectura de vértices", buf, fmt); return; }
            if (nc != s->at_comps[buf]) serro(s, "formato de lectura distinto del del atributo", (unsigned)nc, (unsigned)s->at_comps[buf]);
            for (int v = 0; v < 4; v++) {
                if (!(ativo & (1 << v))) continue;
                int idx = (int)s->g[src][ssx][v];
                const float *e = s->at[buf] + idx * s->at_passo[buf];
                for (int c = 0; c < 4; c++) {
                    float x = sel[c] < 4 ? ((int)sel[c] < nc ? e[sel[c]] : 0.0f) : sel[c] == 4 ? 0.0f : sel[c] == 5 ? 1.0f : 0.0f;
                    if (sel[c] != 7) s->g[dst][c][v] = fb(x);
                }
            }
            continue;
        }
        uint32_t inst = w[0] & 0x1Fu, res = (w[0] >> 8) & 0xFFu, src = (w[0] >> 16) & 0x7Fu, dst = w[1] & 0x7Fu;
        uint32_t dsel[4] = { (w[1] >> 9) & 7u, (w[1] >> 12) & 7u, (w[1] >> 15) & 7u, (w[1] >> 18) & 7u };
        uint32_t samp = (w[2] >> 15) & 0x1Fu, ssel[4] = { (w[2] >> 20) & 7u, (w[2] >> 23) & 7u, (w[2] >> 26) & 7u, (w[2] >> 29) & 7u };
        if (((w[1] >> 28) & 0xFu) != 0xFu) serro(s, "coordenadas sin normalizar", inst, 0);
        float co[4][4], out[4][4];
        for (int c = 0; c < 4; c++)
            for (int v = 0; v < 4; v++)
                co[c][v] = ssel[c] < 4 ? bf(s->g[src][ssel[c]][v]) : ssel[c] == 4 ? 0.0f : ssel[c] == 5 ? 1.0f : 0.0f;
        if (inst == 7 || inst == 8) {
            if (!s->cab->tipo) serro(s, "derivadas en vértices", 0, 0);
            for (int c = 0; c < 4; c++) {
                float *a = co[c];
                if (inst == 7) { float d0 = a[1] - a[0], d1 = a[3] - a[2]; out[c][0] = out[c][1] = d0; out[c][2] = out[c][3] = d1; }
                else { float d0 = a[2] - a[0], d1 = a[3] - a[1]; out[c][0] = out[c][2] = d0; out[c][1] = out[c][3] = d1; }
            }
        } else {
            int r0 = s->cab->tipo ? 0 : R6V4_RES_TEX_VS;
            int am = (int)res - r0;
            if (am < 0 || am >= (int)s->cab->namost || samp != (uint32_t)am) { serro(s, "recurso o muestreador", res, samp); return; }
            int cubo = s->cab->amost_cubo[am], op;
            if (inst == 0x10) op = RI_TEX;
            else if (inst == 0x12) op = RI_TXB;
            else if (inst == 0x11) op = RI_TXL;
            else if (inst == 0x13) { op = RI_TXL; for (int v = 0; v < 4; v++) co[3][v] = 0; }
            else { serro(s, "lectura desconocida", inst, 0); return; }
            if (s->cab->tipo == 0 && inst == 0x10) serro(s, "SAMPLE con derivadas en vértices", 0, 0);
            if (cubo) {
                /* el hardware recibe (s + 1, t + 1, cara, lod): se rehace una dirección de la cara para la muestra */
                for (int v = 0; v < 4; v++) {
                    float sf = co[0][v] - 1.0f, tf = co[1][v] - 1.0f, sc = 2 * sf - 1, tc = 2 * tf - 1;
                    int f = (int)co[2][v];
                    float d[3];
                    switch (f) {
                    case 0: d[0] = 1; d[1] = -tc; d[2] = -sc; break;
                    case 1: d[0] = -1; d[1] = -tc; d[2] = sc; break;
                    case 2: d[0] = sc; d[1] = 1; d[2] = tc; break;
                    case 3: d[0] = sc; d[1] = -1; d[2] = -tc; break;
                    case 4: d[0] = sc; d[1] = -tc; d[2] = 1; break;
                    default: d[0] = -sc; d[1] = -tc; d[2] = -1; break;
                    }
                    co[0][v] = d[0]; co[1][v] = d[1]; co[2][v] = d[2];
                }
            }
            s->amostrar(s->actx, am, cubo ? RI_TEX_CUBO : RI_TEX_2D, op, co, ativo, s->cab->tipo == 1 && inst != 0x13, out);
        }
        for (int c = 0; c < 4; c++) {
            if (dsel[c] == 7) continue;
            for (int v = 0; v < 4; v++) {
                if (!(ativo & (1 << v))) continue;
                float x = dsel[c] < 4 ? out[dsel[c]][v] : dsel[c] == 4 ? 0.0f : 1.0f;
                s->g[dst][c][v] = fb(x);
            }
        }
    }
}

/* ---------------------------------------------------------------- flujo */
static int mascara_lacos(const sim_t *s, int ate)
{
    for (int i = ate - 1; i >= 0; i--) if (s->pil[i].tipo == 2) return s->pil[i].brk | s->pil[i].cont;
    return 0;
}
static void desempilhar(sim_t *s, int n)
{
    for (int i = 0; i < n; i++) {
        if (!s->np) { serro(s, "pila vacía", 0, 0); return; }
        ent_t *e = &s->pil[--s->np];
        if (e->tipo != 1) { serro(s, "POP de un bucle", 0, 0); return; }
        s->push--;
        s->ativo = e->salvo & ~s->morto & ~mascara_lacos(s, s->np);
    }
}
static int laco_atual(sim_t *s)
{
    for (int i = s->np - 1; i >= 0; i--) if (s->pil[i].tipo == 2) return i;
    return -1;
}

static void rodar(sim_t *s, int inicial)
{
    uint32_t n64 = s->cab->npal / 2, pc = 0;
    s->ativo = inicial; s->morto = 0; s->np = 0; s->push = s->loop = 0; s->pil_nec = 0; s->passos = 0;
    for (;;) {
        if (s->erro[0]) return;
        if (pc >= n64) { serro(s, "el flujo se sale", pc, n64); return; }
        if (++s->passos > 400000) { serro(s, "bucle sin fin", pc, 0); return; }
        uint32_t w0 = s->p[2 * pc], w1 = s->p[2 * pc + 1];
        if ((w1 >> 29) & 1u) {
            uint32_t inst = (w1 >> 26) & 0xFu;
            if (inst == 9) {
                if (s->np >= 64) { serro(s, "pila", 0, 0); return; }
                s->pil[s->np++] = (ent_t){ 1, s->ativo, 0, 0, 0, 0 };
                s->push++;
                int nec = pilha_nec(s, 1);
                if (nec > s->pil_nec) s->pil_nec = nec;
            } else if (inst != 8) { serro(s, "cláusula ALU de otro tipo", inst, 0); return; }
            clausula_alu(s, w0 & 0x3FFFFFu, ((w1 >> 18) & 0x7Fu) + 1u);
            if (inst == 9) s->pil[s->np - 1].entao = s->ativo;
            pc++;
            continue;
        }
        uint32_t inst = (w1 >> 23) & 0x7Fu, pop = w1 & 7u, eop = (w1 >> 21) & 1u;
        switch (inst) {
        case 0: pc++; break;
        case 1: case 2: {
            uint32_t cnt = (((w1 >> 10) & 7u) | (s->r7 ? ((w1 >> 19) & 1u) << 3 : 0u)) + 1u;
            if (w0 & 1u) serro(s, "cláusula de lecturas sin alinear", w0, 0);
            clausula_tex(s, w0, cnt, inst == 2);
            pc++;
            break;
        }
        case 10:                                                /* JUMP */
            if (!(s->ativo & ~s->morto)) { desempilhar(s, (int)pop); pc = w0; }
            else pc++;
            break;
        case 13: {                                              /* ELSE */
            if (!s->np || s->pil[s->np - 1].tipo != 1) { serro(s, "ELSE sin PUSH", 0, 0); return; }
            ent_t *e = &s->pil[s->np - 1];
            s->ativo = e->salvo & ~e->entao & ~s->morto & ~mascara_lacos(s, s->np - 1);
            if (!s->ativo) { desempilhar(s, (int)pop); pc = w0; }
            else pc++;
            break;
        }
        case 14: desempilhar(s, (int)pop); pc++; break;         /* POP */
        case 6: {                                               /* LOOP_START_DX10 */
            if (!(s->ativo & ~s->morto)) { pc = w0; break; }
            if (s->np >= 64) { serro(s, "pila", 0, 0); return; }
            s->pil[s->np++] = (ent_t){ 2, s->ativo, 0, 0, 0, s->ativo };
            s->loop++;
            int nec = pilha_nec(s, 0);
            if (nec > s->pil_nec) s->pil_nec = nec;
            pc++;
            break;
        }
        case 5: {                                               /* LOOP_END */
            int l = laco_atual(s);
            if (l < 0) { serro(s, "LOOP_END sin bucle", 0, 0); return; }
            while (s->np - 1 > l) { s->np--; s->push--; }       /* lo que quedó de los IF al salir con BREAK */
            ent_t *e = &s->pil[l];
            s->ativo = (s->ativo | e->cont) & ~e->brk & ~s->morto;
            e->cont = 0;
            if (s->ativo) { e->iter = s->ativo; pc = w0; }
            else { s->ativo = e->salvo & ~s->morto & ~mascara_lacos(s, l); s->np--; s->loop--; pc++; }
            break;
        }
        case 8: case 9: {                                       /* LOOP_CONTINUE, LOOP_BREAK */
            int l = laco_atual(s);
            if (l < 0) { serro(s, "BREAK sin bucle", 0, 0); return; }
            ent_t *e = &s->pil[l];
            if (inst == 9) e->brk |= s->ativo; else e->cont |= s->ativo;
            s->ativo = 0;
            if (!(e->iter & ~e->brk & ~e->cont & ~s->morto)) pc = w0;
            else pc++;
            break;
        }
        case 0x27: case 0x28: {
            uint32_t base = w0 & 0x1FFFu, tipo = (w0 >> 13) & 3u, gpr = (w0 >> 15) & 0x7Fu;
            uint32_t sw[4] = { w1 & 7u, (w1 >> 3) & 7u, (w1 >> 6) & 7u, (w1 >> 9) & 7u };
            float (*d)[4] = NULL;
            if (tipo == 0 && base == 0) { d = s->cor; s->cor_exp++; }
            else if (tipo == 1 && base == 60) { d = s->pos; s->pos_exp++; }
            else if (tipo == 2 && base < R6V4_MAX_PARAM) { d = s->par[base]; s->npar_exp++; }
            else { serro(s, "exportación", tipo, base); return; }
            if (s->np) serro(s, "exportación dentro del control de flujo", (unsigned)s->np, 0);
            for (int c = 0; c < 4; c++) for (int v = 0; v < 4; v++)
                d[c][v] = sw[c] < 4 ? bf(s->g[gpr][sw[c]][v]) : sw[c] == 4 ? 0.0f : 1.0f;
            if (eop) return;
            pc++;
            break;
        }
        default: serro(s, "instrucción de flujo desconocida", inst, pc); return;
        }
        if (eop && inst != 0x27 && inst != 0x28) return;
    }
}

/* ---------------------------------------------------------------- la textura de prueba (la misma para los dos) */
static void face_de(const float d[3], int *f, float *s, float *t)
{
    float sc, tc, ma;
    cubo_face(d[0], d[1], d[2], &sc, &tc, &ma, f);
    if (!(fabsf(ma) > 1e-30f)) { *f = 0; *s = *t = 0.5f; return; }   /* dirección nula: el centro de una cara, en los dos */
    *s = (sc / fabsf(ma) + 1) * 0.5f; *t = (tc / fabsf(ma) + 1) * 0.5f;
}
static void amostrar_prova(void *ctx, int amost, int alvo, int op, float coord[4][4], int vivo, int quad, float out[4][4])
{
    (void)ctx; (void)vivo;
    float s[4], t[4], fc[4];
    for (int v = 0; v < 4; v++) {
        if (alvo == RI_TEX_CUBO) { float d[3] = { coord[0][v], coord[1][v], coord[2][v] }; int f; face_de(d, &f, &s[v], &t[v]); fc[v] = (float)f; }
        else { s[v] = coord[0][v]; t[v] = coord[1][v]; fc[v] = 0; }
    }
    for (int v = 0; v < 4; v++) {
        float lod = 0;
        if (op == RI_TXL) lod = coord[3][v];
        else if (quad) {
            float dx = fmaxf(fabsf(s[1] - s[0]), fabsf(t[1] - t[0])), dy = fmaxf(fabsf(s[2] - s[0]), fabsf(t[2] - t[0]));
            float m = fmaxf(dx, dy) * 64.0f;
            lod = m > 1e-6f ? log2f(m) : -20.0f;
            if (op == RI_TXB) lod += coord[3][v];
        }
        if (lod < 0) lod = 0;
        if (lod > 6) lod = 6;
        out[0][v] = 0.5f + 0.5f * sinf(s[v] * 3.1f + lod * 0.7f + (float)amost);
        out[1][v] = 0.5f + 0.5f * sinf(t[v] * 2.3f + fc[v] * 0.9f);
        out[2][v] = 0.5f + 0.5f * cosf((s[v] + t[v]) * 1.7f + lod * 0.3f);
        out[3][v] = 0.5f + 0.5f * sinf(s[v] * t[v] + 0.4f);
    }
}

/* ---------------------------------------------------------------- comparación con la CPU */
static uint32_t semente = 0x491u;
static float azar(float a, float b) { semente = semente * 1103515245u + 12345u; return a + (b - a) * (float)((semente >> 8) & 0xFFFF) / 65535.0f; }

/* a: la CPU; b: el simulador. Un NaN de la CPU es una cuenta indefinida (0 * inf, log de un negativo...) en la que la
 * tarjeta da otra cosa por las reglas de DX9 (MUL: 0 * x = 0): no se compara. */
static int perto(float a, float b)
{
    if (a != a) return 1;
    if (isinf(a) || isinf(b)) return a == b || (fabsf(a) > 1e6f && fabsf(b) > 1e6f && (a > 0) == (b > 0));
    float m = fmaxf(1.0f, fmaxf(fabsf(a), fabsf(b)));
    return fabsf(a - b) <= 2e-3f * m;
}

#define PROVAS 48
typedef struct { float ent[RI_MAX_ENT][4][4]; float uni[256][4]; } entradas_t;

/* Dónde quedan en los GPR las entradas, los temporales y las salidas (lo que hace sgl_r600.c, para saber si un índice
 * se sale de su fichero). vs: 1 si vértices (R0 es el índice del vértice). */
static void ficheiros(sim_t *s, int vs, const ri_prog_t *p)
{
    int e0 = vs ? 1 : 0, ne = p->nent ? p->nent : (vs ? 0 : 1), t0 = e0 + ne;
    s->fx[0][0] = e0; s->fx[0][1] = e0 + p->nent;
    s->fx[1][0] = t0; s->fx[1][1] = t0 + p->ntemp;
    s->fx[2][0] = t0 + p->ntemp; s->fx[2][1] = t0 + p->ntemp + p->nsai;
}

/* Uniformes al azar; en la mitad de las pruebas, enteros pequeños (los int de GLSL suelen ser índices o contadores). */
static void uniformes(entradas_t *e, const ri_prog_t *p, int prova)
{
    for (int u = 0; u < p->nuni; u++) for (int c = 0; c < 4; c++) e->uni[u][c] = (prova & 3) == 2 ? floorf(azar(0, 3.99f)) : (prova & 3) == 3 ? floorf(azar(1, 2.99f)) : azar(-2, 2);
}


/* La CPU con unas entradas; «sai» = sus salidas y devuelve las vías vivas. */
static int cpu_rodar(const ri_prog_t *p, const entradas_t *e, float sai[RI_MAX_SAI][4][4])
{
    ri_exec_t *x = ri_exec_criar(p);
    if (!x) return -1;
    ri_exec_uniformes(x, (const float (*)[4])e->uni);
    float (*ent)[4][4] = ri_exec_ent(x);
    for (int r = 0; r < p->nent; r++) memcpy(ent[r], e->ent[r], sizeof e->ent[r]);
    float (*s)[4][4] = ri_exec_sai(x);
    for (int r = 0; r < p->nsai; r++) memset(s[r], 0, sizeof s[r]);
    int vivo = ri_exec_rodar(x, 15, amostrar_prova, NULL);
    for (int r = 0; r < p->nsai; r++) memcpy(sai[r], s[r], sizeof s[r]);
    ri_exec_liberar(x);
    return vivo;
}

static int comparar_vs(const ri_prog_t *p, const int *gen, const uint8_t *blob, int r7, int ent8, char *det, int nd)
{
    const r6v4_cab_t *cab = (const r6v4_cab_t *)(const void *)blob;
    static uint32_t cod[8192];
    memcpy(cod, blob + sizeof *cab, 4u * cab->npal + 4u);
    int ruins = 0, descartadas = 0;
    for (int prova = 0; prova < PROVAS; prova++) {
        static entradas_t E;
        int comps[RI_MAX_ENT];
        static float dados[R6V4_MAX_ATRIB][16];
        for (int r = 0; r < p->nent; r++) {
            comps[r] = 1 + (prova + r) % 4;
            for (int v = 0; v < 4; v++)
                for (int c = 0; c < 4; c++) {
                    float x = c < comps[r] ? azar(-2, 2) : c == 3 ? 1.0f : 0.0f;
                    E.ent[r][c][v] = x;
                    if (c < comps[r]) dados[r][v * comps[r] + c] = x;
                }
            if (cab->vtx_pal[r] != 0xFFFF) r6v4_vtx_formato(&cod[cab->vtx_pal[r]], comps[r]);
        }
        uniformes(&E, p, prova);
        float sai[RI_MAX_SAI][4][4];
        if (cpu_rodar(p, &E, sai) < 0) return -1;
        static sim_t S;
        memset(&S, 0, sizeof S);
        S.cab = cab; S.p = cod; S.r7 = r7; S.ent8 = ent8; S.amostrar = amostrar_prova;
        ficheiros(&S, 1, p);
        for (int u = 0; u < p->nuni; u++) for (int c = 0; c < 4; c++) S.cfl[u][c] = E.uni[u][c];
        for (int v = 0; v < 4; v++) S.g[0][0][v] = (uint32_t)v;
        for (int r = 0; r < p->nent; r++) { S.at[r] = dados[r]; S.at_passo[r] = comps[r]; S.at_comps[r] = comps[r]; }
        rodar(&S, 15);
        if (S.erro[0]) { snprintf(det, (size_t)nd, "simulador: %s", S.erro); return 1; }
        if ((int)cab->pilha < S.pil_nec) { snprintf(det, (size_t)nd, "pila corta: %u < %d", cab->pilha, S.pil_nec); return 1; }
        if (S.fora) { descartadas++; continue; }
        int mal = 0;
        for (int r = 0; r < p->nsai && !mal; r++) {
            float (*d)[4] = NULL;
            if (p->sai[r].sem == RI_SEM_POSICAO) d = S.pos;
            else if (p->sai[r].sem == RI_SEM_GENERICO && gen[r] >= 0) {
                for (uint32_t j = 0; j < cab->nparam; j++) if (cab->sem[j] == R6V4_SEM_VARY(gen[r])) d = S.par[j];
                if (!d) { snprintf(det, (size_t)nd, "varying %d sin exportar", gen[r]); return 1; }
            }
            if (!d) continue;
            for (int c = 0; c < 4 && !mal; c++) for (int v = 0; v < 4; v++)
                if (!perto(sai[r][c][v], d[c][v])) {
                    snprintf(det, (size_t)nd, "prueba %d salida %d.%c vía %d: CPU %g GPU %g", prova, r, "xyzw"[c], v, sai[r][c][v], d[c][v]);
                    mal = 1; break;
                }
        }
        if (mal) {
            /* ¿es una discontinuidad (floor, step...) en estas entradas? la CPU contra sí misma con las entradas movidas */
            static entradas_t F;
            F = E;
            for (int r = 0; r < p->nent; r++) for (int c = 0; c < 4; c++) for (int v = 0; v < 4; v++) F.ent[r][c][v] *= 1.0001f;
            for (int u = 0; u < p->nuni; u++) for (int c = 0; c < 4; c++) F.uni[u][c] *= 1.0001f;
            float s2[RI_MAX_SAI][4][4];
            cpu_rodar(p, &F, s2);
            int inst = 0;
            for (int r = 0; r < p->nsai; r++) for (int c = 0; c < 4; c++) for (int v = 0; v < 4; v++) if (!perto(sai[r][c][v], s2[r][c][v])) inst = 1;
            if (inst) { descartadas++; continue; }
            ruins++;
            return 1;
        }
    }
    if (PROVAS - descartadas < 12) { snprintf(det, (size_t)nd, "%d pruebas descartadas de %d", descartadas, PROVAS); return 2; }
    (void)ruins;
    return 0;
}

static int comparar_fs(const ri_prog_t *p, const int *gen, const uint8_t *blob, int r7, int ent8, char *det, int nd)
{
    (void)gen;
    const r6v4_cab_t *cab = (const r6v4_cab_t *)(const void *)blob;
    const uint32_t *cod = (const uint32_t *)(const void *)(blob + sizeof *cab);
    int descartadas = 0;
    int cor_r = -1;
    for (int r = 0; r < p->nsai; r++) if (p->sai[r].sem == RI_SEM_COR) cor_r = r;
    for (int prova = 0; prova < PROVAS; prova++) {
        static entradas_t E;
        static sim_t S;
        memset(&S, 0, sizeof S);
        float x0 = azar(0, 300), y0 = azar(0, 200), fz = azar(0, 1), fw = azar(0.5f, 2.0f);
        int frente = prova & 1;
        for (int r = 0; r < p->nent; r++) {
            int sem = p->ent[r].sem;
            for (int c = 0; c < 4; c++) {
                float b = azar(-2, 2), dx = azar(-0.05f, 0.05f), dy = azar(-0.05f, 0.05f);
                for (int v = 0; v < 4; v++) {
                    float x;
                    if (sem == RI_SEM_POSICAO) x = c == 0 ? x0 + 0.5f + (float)(v & 1) : c == 1 ? y0 + 0.5f + (float)(v >> 1) : c == 2 ? fz : fw;
                    else if (sem == RI_SEM_FACE) x = c == 0 ? (frente ? 1.0f : -1.0f) : 0.0f;
                    else x = b + dx * (float)(v & 1) + dy * (float)(v >> 1);
                    S.g[r][c][v] = fb(x);
                    E.ent[r][c][v] = sem == RI_SEM_POSICAO && c == 3 ? 1.0f / fw : sem == RI_SEM_FACE ? (frente ? 1.0f : 0.0f) : x;
                }
            }
        }
        uniformes(&E, p, prova);
        float sai[RI_MAX_SAI][4][4];
        int vivo = cpu_rodar(p, &E, sai);
        if (vivo < 0) return -1;
        S.cab = cab; S.p = cod; S.r7 = r7; S.ent8 = ent8; S.amostrar = amostrar_prova;
        ficheiros(&S, 0, p);
        for (int u = 0; u < p->nuni; u++) for (int c = 0; c < 4; c++) S.cfl[u][c] = E.uni[u][c];
        rodar(&S, 15);
        if (S.erro[0]) { snprintf(det, (size_t)nd, "simulador: %s", S.erro); return 1; }
        if ((int)cab->pilha < S.pil_nec) { snprintf(det, (size_t)nd, "pila corta: %u < %d", cab->pilha, S.pil_nec); return 1; }
        if (S.fora) { descartadas++; continue; }
        int vivo_gpu = 15 & ~S.morto, mal = 0;
        if (vivo_gpu != vivo) { snprintf(det, (size_t)nd, "prueba %d: vías vivas CPU %x GPU %x", prova, vivo, vivo_gpu); mal = 1; }
        if (!mal && cor_r >= 0)
            for (int c = 0; c < 4 && !mal; c++) for (int v = 0; v < 4; v++)
                if ((vivo & (1 << v)) && !perto(sai[cor_r][c][v], S.cor[c][v])) {
                    snprintf(det, (size_t)nd, "prueba %d color.%c vía %d: CPU %g GPU %g", prova, "rgba"[c], v, sai[cor_r][c][v], S.cor[c][v]);
                    mal = 1; break;
                }
        if (mal) {
            static entradas_t F;
            F = E;
            for (int r = 0; r < p->nent; r++) if (p->ent[r].sem == RI_SEM_GENERICO) for (int c = 0; c < 4; c++) for (int v = 0; v < 4; v++) F.ent[r][c][v] *= 1.0001f;
            for (int u = 0; u < p->nuni; u++) for (int c = 0; c < 4; c++) F.uni[u][c] *= 1.0001f;
            float s2[RI_MAX_SAI][4][4];
            int v2 = cpu_rodar(p, &F, s2), inst = v2 != vivo;
            if (cor_r >= 0) for (int c = 0; c < 4; c++) for (int v = 0; v < 4; v++) if ((vivo & (1 << v)) && !perto(sai[cor_r][c][v], s2[cor_r][c][v])) inst = 1;
            if (inst) { descartadas++; continue; }
            return 1;
        }
    }
    if (PROVAS - descartadas < 12) { snprintf(det, (size_t)nd, "%d pruebas descartadas de %d", descartadas, PROVAS); return 2; }
    return 0;
}

/* Con SGL2_R600_RI=1, la RI de la etapa que no cuadra (líneas «#»), para depurar. */
static void volcar(FILE *f, const ri_prog_t *p)
{
    if (!getenv("SGL2_R600_RI")) return;
    static char t[65536];
    ri_texto(p, t, sizeof t);
    fputs("# ", f);
    for (char *c = t; *c; c++) { fputc(*c, f); if (*c == '\n' && c[1]) fputs("# ", f); }
}

/* Lo que llama sgl2_gpu.c al enlazar (símbolo débil): traduce el programa para la RV710 (R7xx, onda 32) y la RV610
 * (R6xx, onda 16) y compara cada etapa con la CPU. */
void sgl_r600_sim_programa(s2_prog_t *p, const char *fn)
{
    FILE *f = fopen(fn, "a");
    if (!f) return;
    int gen_vs[RI_MAX_ENT], gen_fs[RI_MAX_ENT];
    for (int i = 0; i < RI_MAX_ENT; i++) gen_vs[i] = gen_fs[i] = -1;
    for (int k = 0; k < p->nvary; k++) { int r = p->vary_ent[k]; gen_fs[r] = k; if (p->mapa_vary[r] >= 0) gen_vs[p->mapa_vary[r]] = k; }
    static const struct { unsigned caps; int r7, ent8; const char *nome; } gens[2] = {
        { 3u | R6V4_CAPS_R7, 1, 8, "rv710" }, { 5u, 0, 8, "rv610" },
    };
    for (int g = 0; g < 2; g++) {
        static uint8_t bv[32768], bfr[32768];
        char erro[96] = "", det[200] = "", mot[96] = "";
        int nv = sgl_r600_gerar(p->pv, gen_vs, gens[g].caps, bv, sizeof bv, erro, sizeof erro);
        sgl_r600_est_t ev, ef;
        sgl_r600_estatisticas(&ev);
        int nf = nv >= 0 ? sgl_r600_gerar(p->pf, gen_fs, gens[g].caps, bfr, sizeof bfr, erro, sizeof erro) : -1;
        sgl_r600_estatisticas(&ef);
        if (nv < 0 || nf < 0) { fprintf(f, "CPU %s %s\n", gens[g].nome, erro); continue; }
        if (!r6v4_validar(bv, (uint32_t)nv, 0, gens[g].r7, mot, sizeof mot)) { fprintf(f, "DIF %s vs rechazado por el kernel: %s\n", gens[g].nome, mot); continue; }
        if (!r6v4_validar(bfr, (uint32_t)nf, 1, gens[g].r7, mot, sizeof mot)) { fprintf(f, "DIF %s fs rechazado por el kernel: %s\n", gens[g].nome, mot); continue; }
        int rv = comparar_vs(p->pv, gen_vs, bv, gens[g].r7, gens[g].ent8, det, sizeof det);
        if (rv) { fprintf(f, "%s %s vs %s\n", rv == 2 ? "DESC" : "DIF", gens[g].nome, det); volcar(f, p->pv); continue; }
        int rf = comparar_fs(p->pf, gen_fs, bfr, gens[g].r7, gens[g].ent8, det, sizeof det);
        if (rf) { fprintf(f, "%s %s fs %s\n", rf == 2 ? "DESC" : "DIF", gens[g].nome, det); volcar(f, p->pf); continue; }
        fprintf(f, "OK %s vs %d grupos %d ranuras %d palabras %d gpr pila %d; fs %d grupos %d ranuras %d palabras %d gpr pila %d tex %d\n",
                gens[g].nome, ev.grupos, ev.ranuras, ev.palavras, ev.gpr, ev.pilha, ef.grupos, ef.ranuras, ef.palavras, ef.gpr, ef.pilha, ef.clausulas_tex);
    }
    fclose(f);
}
