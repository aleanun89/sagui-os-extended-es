// SPDX-License-Identifier: GPL-3.0-only
/* gcn_sim.c - simulador en el PC de los programas de GCN 3 (gfx8, Carrizo) que emite sgl_gcn.c (D642) y comparación
 * contra el intérprete de la RI (sgl_ri_cpu.c), sombreador a sombreador.
 *
 * QEMU no emula ninguna Radeon: esto es la validación sin hardware. El simulador NO usa nada del traductor: lee el
 * formato de gcn_v4.h y decodifica cada palabra por los campos de la ISA (VOP1, VOP2, VOPC, VOP3, DPP, VINTRP, EXP,
 * SMEM, MUBUF, MIMG, SOP1, SOP2, SOPC, SOPP; códigos de gfx8); ejecuta una onda de 8 vías (dos cuadrados de 2x2 u 8
 * vértices) con EXEC, VCC y SCC, las máscaras de 64 bits en pares de SGPR, s_wqm, las instrucciones DPP (una vía
 * inactiva no se puede leer: el destino no se escribe), los saltos, las cargas (el V# de vértices, el de uniformes y
 * la tabla de texturas, por etiquetas que pone la prueba en los SGPR: leer con otra cosa es un error), el muestreador
 * (la textura de prueba de r600_sim), v_interp y las exportaciones (pos0 y PARAM; mrt0 comprimido en medios float con
 * EXEC como máscara de válidos); y compara con la CPU. Los registros empiezan con basura (NaN): leer algo sin
 * escribirlo sale como diferencia. Cada programa pasa también por g4v4_validar (lo que hará el kernel).
 *
 * Uso: lo llama sgl2_gpu.c al enlazar cada programa (solo en el PC, con SGL2_GCN=fichero; símbolo débil) y escribe una
 * línea por programa: «OK ...», «CPU motivo» (no se traduce: va por la CPU, no es un fallo), «DESC» (pocas pruebas
 * comparables) o «DIF ...». La prueba tests/h638_gcn_v4.py lo compila con es20conf, es20demo, es20ext y los sombreadores
 * de glmark2.
 *
 * D685: con la tabla de atributos (G4V4_F_ATAB) la prueba deja de usar etiquetas para los atributos: monta en una memoria
 * simulada los atributos de cada prueba con formatos y pasos al azar (floats de 1 a 4 componentes, bytes normalizados,
 * constantes con paso 0, intercalados con otros datos), sus V# con g4v4_vdesc_atrib (la función del driver) y la tabla;
 * el simulador carga la tabla por SMEM y decodifica cada V# (dirección, paso, NUM_RECORDS en bytes, DST_SEL, NUM_FORMAT y
 * DATA_FORMAT) sin usar nada del driver. Así se prueban juntos el traductor, el comprobador y los descriptores.
 *
 * Lo que no puede saber: si la GPU entiende esas palabras igual (eso lo dice la autoprueba v4 en la máquina), la
 * precisión de las transcendentes del hardware, ni el orden de las vías dentro de un cuadrado. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "sgl2.h"
#include "sgl_gcn.h"

#define VIAS 8
#define ET_VERT 0x56000000u
#define ET_UNI  0x55000000u
#define ET_TAB  0x54000000u
#define ET_T    0x74000000u      /* T# del sampler i (en sus 8 SGPR) */
#define ET_S    0x73000000u      /* S# del sampler i */
#define ET_PRIM 0x50524D31u
/* D685: la memoria simulada de los atributos con tabla (dirección de GPU de 40 bits, como la zona grande del 745 G3) */
#define MEM_BASE  0xF403A00000ull
#define MEM_BYTES (64u * 1024u)
#define G4V4_AT_FLOAT   0u
#define G4V4_AT_UNORM8  1u
bool g4v4_vdesc_atrib(uint32_t d[4], uint64_t mc, uint32_t bytes, uint32_t passo, uint32_t comps, uint32_t fmt);   /* gcn_v4.c (el driver) */

typedef struct { float ent[RI_MAX_ENT][4][8]; float uni[256][4]; } entradas_t;

typedef struct {
    const g4v4_cab_t *cab;
    const uint32_t *p; int n;
    int fs;
    uint32_t v[256][VIAS];
    uint32_t s[128];
    int scc;
    /* lo que hay detrás de los descriptores */
    const entradas_t *E;
    const ri_prog_t *ri;
    float p0[G4V4_MAX_VARY][4], p10[G4V4_MAX_VARY][4], p20[G4V4_MAX_VARY][4];   /* v_interp: por primitiva */
    /* salidas */
    float pos[4][VIAS]; int pos_feito;
    float par[G4V4_MAX_VARY][4][VIAS]; int par_feito[G4V4_MAX_VARY];
    float cor[4][VIAS]; int cor_vias, cor_feito;
    int fim;
    ri_amostrar_fn amostrar;
    char erro[160];
    long passos;
    const uint8_t *mem;           /* D685: la memoria simulada (NULL: sin ella) */
} sim_t;

static void serro(sim_t *s, const char *m, int a, int b)
{
    if (s->erro[0]) return;
    snprintf(s->erro, sizeof s->erro, "%s (%d, %d)", m, a, b);
}
static float bf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t fb(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

/* D685: lee «n» bytes de la memoria simulada en la dirección de GPU «end»; 0 si cae fuera */
static int mem_ler(sim_t *s, uint64_t end, void *o, uint32_t n)
{
    if (!s->mem || end < MEM_BASE || end - MEM_BASE > MEM_BYTES || n > MEM_BYTES - (uint32_t)(end - MEM_BASE)) { serro(s, "lectura fuera de la memoria simulada", (int)(end >> 32), (int)end); return 0; }
    memcpy(o, s->mem + (end - MEM_BASE), n);
    return 1;
}

/* D685: buffer_load_format_xyzw con un V# de verdad (lo que hay en s[rs .. rs + 3]): dirección, paso, NUM_RECORDS en bytes
 * (gfx8 sin swizzle: fuera de rango, el elemento entero vale 0), formato y DST_SEL. Escrito desde el manual, sin el driver. */
static int vdesc_ler(sim_t *s, uint32_t rs, uint32_t idx, uint32_t desl, float out[4])
{
    uint32_t d0 = s->s[rs], d1 = s->s[rs + 1u], d2 = s->s[rs + 2u], d3 = s->s[rs + 3u];
    uint64_t base = (uint64_t)d0 | (uint64_t)(d1 & 0xFFFFu) << 32;
    uint32_t passo = (d1 >> 16) & 0x3FFFu, nfmt = (d3 >> 12) & 7u, dfmt = (d3 >> 15) & 0xFu, nc, tam;
    if ((d1 >> 30) || (d3 >> 19)) { serro(s, "V# con swizzle o bits de mas", (int)d1, (int)d3); return 0; }
    switch (dfmt) {
    case 1: nc = 1; tam = 1; break; case 3: nc = 2; tam = 1; break; case 10: nc = 4; tam = 1; break;
    case 4: nc = 1; tam = 4; break; case 11: nc = 2; tam = 4; break; case 13: nc = 3; tam = 4; break; case 14: nc = 4; tam = 4; break;
    default: serro(s, "DATA_FORMAT sin simular", (int)dfmt, 0); return 0;
    }
    if ((tam == 1 && nfmt != 0u) || (tam == 4 && nfmt != 7u)) { serro(s, "NUM_FORMAT que no va con el DATA_FORMAT", (int)nfmt, (int)dfmt); return 0; }
    float ch[4] = { 0, 0, 0, 0 };
    uint64_t off = (uint64_t)idx * passo + desl;
    if (off + nc * tam <= d2) {
        uint8_t b[16];
        if (!mem_ler(s, base + off, b, nc * tam)) return 0;
        if (tam == 4 && ((base + off) & 3u)) { serro(s, "float sin alinear", (int)off, 0); return 0; }
        for (uint32_t c = 0; c < nc; c++) {
            if (tam == 1) ch[c] = (float)b[c] / 255.0f;
            else { uint32_t u; memcpy(&u, b + 4 * c, 4); ch[c] = bf(u); }
        }
    }
    for (uint32_t c = 0; c < 4u; c++) {
        uint32_t sel = (d3 >> (3u * c)) & 7u;
        if (sel == 0u) out[c] = 0.0f;
        else if (sel == 1u) out[c] = 1.0f;
        else if (sel >= 4u && sel - 4u < nc) out[c] = ch[sel - 4u];
        else { serro(s, "DST_SEL de un canal que no existe", (int)c, (int)sel); return 0; }
    }
    return 1;
}

static uint32_t exec(const sim_t *s) { return s->s[126] & 0xFFu; }

/* un origen de 9 bits, en la vía l */
static uint32_t ler9(sim_t *s, uint32_t c, int l, uint32_t lit)
{
    if (c >= 256u) { if (c - 256u >= s->cab->nvgpr) serro(s, "VGPR sin declarar", (int)c - 256, 0); return s->v[c - 256u][l]; }
    if (c <= 103u || c == 106u || c == 107u || c == 124u || c == 126u || c == 127u) return s->s[c];
    if (c >= 128u && c <= 192u) return c - 128u;
    if (c >= 193u && c <= 208u) return (uint32_t)-(int32_t)(c - 192u);
    switch (c) {
    case 240: return fb(0.5f); case 241: return fb(-0.5f); case 242: return fb(1.0f); case 243: return fb(-1.0f);
    case 244: return fb(2.0f); case 245: return fb(-2.0f); case 246: return fb(4.0f); case 247: return fb(-4.0f);
    case 255: return lit;
    }
    serro(s, "origen que no existe", (int)c, 0);
    return 0;
}
static uint64_t ler64(sim_t *s, uint32_t c)
{
    if (c >= 128u && c <= 192u) return c - 128u;
    if (c > 126u || (c & 1u)) { serro(s, "origen de 64 bits que no vale", (int)c, 0); return 0; }
    return (uint64_t)s->s[c] | (uint64_t)s->s[c + 1u] << 32;
}
static void por64(sim_t *s, uint32_t c, uint64_t v)
{
    if (c > 126u || (c & 1u) || (c < 18u)) { serro(s, "destino de 64 bits que no vale", (int)c, 0); return; }
    s->s[c] = (uint32_t)v; s->s[c + 1u] = (uint32_t)(v >> 32);
}
static void porv(sim_t *s, uint32_t r, int l, uint32_t v)
{
    if (r >= s->cab->nvgpr) { serro(s, "VGPR de destino sin declarar", (int)r, 0); return; }
    s->v[r][l] = v;
}

static float mods(float x, uint32_t abs, uint32_t neg, int k)
{
    if ((abs >> k) & 1u) x = fabsf(x);
    if ((neg >> k) & 1u) x = -x;
    return x;
}

/* medios float (v_cvt_pkrtz_f16_f32: hacia cero) */
static uint32_t f16_rtz(float f)
{
    uint32_t u = fb(f), sg = (u >> 16) & 0x8000u;
    if (f != f) return sg | 0x7E00u;
    float a = fabsf(f);
    if (a >= 65536.0f) return sg | (isinf(a) ? 0x7C00u : 0x7BFFu);
    if (a < 6.103515625e-5f) return sg | (uint32_t)(a * 16777216.0f);      /* denormales: a / 2^-24 */
    int e; float mn = frexpf(a, &e);                                        /* a = mn * 2^e, mn en [0.5, 1) */
    uint32_t mant = (uint32_t)(mn * 2048.0f) - 1024u;                       /* 10 bits */
    return sg | (uint32_t)(e + 14) << 10 | mant;
}
static float f16_a_f(uint32_t h)
{
    uint32_t e = (h >> 10) & 31u, m = h & 0x3FFu;
    float v = e == 0 ? (float)m * 5.9604644775390625e-8f : e == 31 ? (m ? NAN : INFINITY) : ldexpf((float)(m + 1024u), (int)e - 25);
    return (h & 0x8000u) ? -v : v;
}

static float vop2f(sim_t *s, uint32_t op, float a, float b)
{
    switch (op) {
    case 0x01: return a + b;
    case 0x02: return a - b;
    case 0x05: return a * b;
    case 0x0A: return fminf(a, b);
    case 0x0B: return fmaxf(a, b);
    }
    serro(s, "VOP2 sin simular", (int)op, 0);
    return 0;
}
static uint32_t vop1f(sim_t *s, uint32_t op, uint32_t u)
{
    float a = bf(u);
    switch (op) {
    case 0x01: return u;
    case 0x08: return a != a ? 0u : a >= 2147483648.0f ? 0x7FFFFFFFu : a <= -2147483648.0f ? 0x80000000u : (uint32_t)(int32_t)a;
    case 0x1B: { float f = a - floorf(a); return fb(f >= 1.0f ? 0.99999994f : f); }
    case 0x1C: return fb(truncf(a));
    case 0x1F: return fb(floorf(a));
    case 0x20: return fb(exp2f(a));
    case 0x21: return fb(log2f(a));
    case 0x22: return fb(1.0f / a);
    case 0x24: return fb(1.0f / sqrtf(a));
    case 0x29: return fb(fabsf(a) > 256.0f ? 0.0f : sinf(a * 6.2831853071795864f));
    case 0x2A: return fb(fabsf(a) > 256.0f ? 1.0f : cosf(a * 6.2831853071795864f));
    }
    serro(s, "VOP1 sin simular", (int)op, 0);
    return 0;
}
static int cmpf(sim_t *s, uint32_t c, float a, float b)
{
    switch (c) {
    case 1: return a < b; case 2: return a == b; case 3: return a <= b; case 4: return a > b; case 6: return a >= b; case 13: return !(a == b);
    }
    serro(s, "comparacion sin simular", (int)c, 0);
    return 0;
}

/* ---------------------------------------------------------------- la textura de prueba (la de r600_sim) */
static void amostrar_prova(void *ctx, int amost, int alvo, int op, float coord[4][4], int vivo, int quad, float out[4][4])
{
    (void)ctx; (void)vivo; (void)alvo;
    float st[4], tt[4];
    for (int v = 0; v < 4; v++) { st[v] = coord[0][v]; tt[v] = coord[1][v]; }
    for (int v = 0; v < 4; v++) {
        float lod = 0;
        if (op == RI_TXL) lod = coord[3][v];
        else if (quad) {
            float dx = fmaxf(fabsf(st[1] - st[0]), fabsf(tt[1] - tt[0])), dy = fmaxf(fabsf(st[2] - st[0]), fabsf(tt[2] - tt[0]));
            float m = fmaxf(dx, dy) * 64.0f;
            lod = m > 1e-6f ? log2f(m) : -20.0f;
            if (op == RI_TXB) lod += coord[3][v];
        }
        if (lod < 0) lod = 0;
        if (lod > 6) lod = 6;
        out[0][v] = 0.5f + 0.5f * sinf(st[v] * 3.1f + lod * 0.7f + (float)amost);
        out[1][v] = 0.5f + 0.5f * sinf(tt[v] * 2.3f);
        out[2][v] = 0.5f + 0.5f * cosf((st[v] + tt[v]) * 1.7f + lod * 0.3f);
        out[3][v] = 0.5f + 0.5f * sinf(st[v] * tt[v] + 0.4f);
    }
}

/* ---------------------------------------------------------------- una instrucción */
static int tam_ins(uint32_t a)
{
    if (!(a >> 31)) return (a & 0x1FFu) == 255u || (a & 0x1FFu) == 0xFAu ? 2 : 1;
    if ((a >> 23) == 0x17Du) return (a & 0xFFu) == 255u ? 2 : 1;
    if ((a >> 23) == 0x17Eu || (a >> 23) == 0x17Fu) return 1;
    if ((a >> 30) == 2u) return 1;
    return (a >> 26) == 0x35u ? 1 : 2;
}

static void amostrar(sim_t *s, uint32_t a, uint32_t b)
{
    uint32_t op = (a >> 18) & 0x7Fu, vaddr = b & 0xFFu, vdata = (b >> 8) & 0xFFu, rs = ((b >> 16) & 0x1Fu) << 2, ss = ((b >> 21) & 0x1Fu) << 2;
    uint32_t tq = s->s[rs], sq = s->s[ss];
    if ((tq & 0xFF000000u) != ET_T || (sq & 0xFF000000u) != ET_S || (tq & 0xFFu) != (sq & 0xFFu)) { serro(s, "muestreo sin el T# o el S# del driver", (int)rs, (int)ss); return; }
    for (uint32_t k = 1; k < 8u; k++) if (s->s[rs + k] != tq + k) { serro(s, "T# incompleto", (int)rs, (int)k); return; }
    for (uint32_t k = 1; k < 4u; k++) if (s->s[ss + k] != sq + k) { serro(s, "S# incompleto", (int)ss, (int)k); return; }
    int amost = (int)(tq & 0xFFu);
    if (amost >= (int)s->cab->namost) { serro(s, "sampler fuera de los declarados", amost, 0); return; }
    if ((a & 0x0203F0FFu) || ((a >> 8) & 0xFu) != 0xFu) { serro(s, "muestreo con banderas que no se esperan", (int)(a >> 8), 0); return; }
    int rop, n0 = 0, lodc = -1;
    switch (op) {
    case 0x20: rop = RI_TEX; break;
    case 0x25: rop = RI_TXB; n0 = 1; lodc = 0; break;
    case 0x24: rop = RI_TXL; lodc = 2; break;
    case 0x27: rop = RI_TXL; break;                      /* _lz: nivel 0 */
    default: serro(s, "MIMG sin simular", (int)op, 0); return;
    }
    if ((op == 0x20 || op == 0x25) && !s->fs) { serro(s, "muestreo con derivadas fuera de fragmentos", (int)op, 0); return; }
    for (int q = 0; q < VIAS / 4; q++) {
        float coord[4][4], out[4][4];
        for (int v = 0; v < 4; v++) {
            int l = 4 * q + v;
            coord[0][v] = bf(s->v[vaddr + (uint32_t)n0][l]); coord[1][v] = bf(s->v[vaddr + (uint32_t)n0 + 1u][l]); coord[2][v] = 0;
            coord[3][v] = lodc >= 0 ? bf(s->v[vaddr + (uint32_t)lodc][l]) : 0.0f;
        }
        s->amostrar(NULL, amost, RI_TEX_2D, rop, coord, 15, op == 0x20 || op == 0x25, out);
        for (int v = 0; v < 4; v++) if ((exec(s) >> (4 * q + v)) & 1u) for (uint32_t c = 0; c < 4u; c++) porv(s, vdata + c, 4 * q + v, fb(out[c][v]));
    }
}

static void carregar(sim_t *s, uint32_t a, uint32_t b)
{
    uint32_t op = (a >> 18) & 0x7Fu, desl = a & 0xFFFu, vaddr = b & 0xFFu, vdata = (b >> 8) & 0xFFu, rs = ((b >> 16) & 0x1Fu) << 2, so = b >> 24;
    if (op != 3u || !((a >> 13) & 1u) || ((a >> 12) & 1u) || so != 128u) { serro(s, "MUBUF sin simular", (int)op, (int)so); return; }
    uint32_t et = s->s[rs];
    if (s->mem && rs >= G4V4_S_ATR && rs < G4V4_S_ATR + 4u * G4V4_MAX_ATRIB) {
        /* D685: un atributo por su V# cargado de la tabla (memoria simulada) */
        if (!(s->cab->flags & G4V4_F_ATAB)) { serro(s, "V# de atributo sin tabla", (int)rs, 0); return; }
        for (int l = 0; l < VIAS; l++) {
            if (!((exec(s) >> l) & 1u)) continue;
            float o[4];
            if (s->v[vaddr][l] != (uint32_t)l) { serro(s, "carga de un atributo con otro indice", (int)s->v[vaddr][l], l); return; }
            if (!vdesc_ler(s, rs, s->v[vaddr][l], desl, o)) return;
            for (uint32_t c = 0; c < 4u; c++) porv(s, vdata + c, l, fb(o[c]));
        }
        return;
    }
    for (uint32_t k = 1; k < 4u; k++) if (s->s[rs + k] != et + k) { serro(s, "V# incompleto", (int)rs, (int)k); return; }
    for (int l = 0; l < VIAS; l++) {
        if (!((exec(s) >> l) & 1u)) continue;
        uint32_t idx = s->v[vaddr][l];
        for (uint32_t c = 0; c < 4u; c++) {
            float x = 0;
            if (et == ET_VERT) {
                if (idx != (uint32_t)l || (desl & 15u) || desl / 16u >= s->cab->natrib) { serro(s, "carga de un atributo que no existe", (int)idx, (int)desl); return; }
                x = s->E->ent[desl / 16u][c][l];
            } else if (et == ET_UNI) {
                if (desl) { serro(s, "carga de uniformes con desplazamiento", (int)desl, 0); return; }
                x = idx < s->cab->nuni ? s->E->uni[idx][c] : 0.0f;       /* fuera de NUM_RECORDS: ceros */
            } else { serro(s, "carga con un descriptor que no es del driver", (int)rs, 0); return; }
            porv(s, vdata + c, l, fb(x));
        }
    }
}

static void exportar(sim_t *s, uint32_t a, uint32_t b)
{
    uint32_t en = a & 0xFu, dest = (a >> 4) & 0x3Fu, compr = (a >> 10) & 1u, done = (a >> 11) & 1u, vm = (a >> 12) & 1u;
    uint32_t r[4] = { b & 0xFFu, (b >> 8) & 0xFFu, (b >> 16) & 0xFFu, b >> 24 };
    if (en != 0xFu) { serro(s, "exportacion parcial", (int)en, 0); return; }
    for (int k = 0; k < 4; k++) if (r[k] >= s->cab->nvgpr) { serro(s, "exportacion de un VGPR sin declarar", (int)r[k], 0); return; }
    if (s->fs) {
        if (dest != 0u || !compr || !done || !vm || s->cor_feito) { serro(s, "exportacion de fragmentos que no se espera", (int)dest, (int)compr); return; }
        for (int l = 0; l < VIAS; l++) {
            uint32_t rg = s->v[r[0]][l], ba = s->v[r[1]][l];
            s->cor[0][l] = f16_a_f(rg & 0xFFFFu); s->cor[1][l] = f16_a_f(rg >> 16);
            s->cor[2][l] = f16_a_f(ba & 0xFFFFu); s->cor[3][l] = f16_a_f(ba >> 16);
        }
        s->cor_vias = (int)exec(s); s->cor_feito = 1;
        return;
    }
    if (compr || vm) { serro(s, "exportacion de vertices comprimida", (int)dest, 0); return; }
    if (dest == 12u) {
        if (!done || s->pos_feito) { serro(s, "pos0 sin done o repetida", 0, 0); return; }
        for (int c = 0; c < 4; c++) for (int l = 0; l < VIAS; l++) s->pos[c][l] = bf(s->v[r[c]][l]);
        s->pos_feito = 1;
    } else if (dest >= 32u && dest < 32u + s->cab->nparam) {
        if (done || s->par_feito[dest - 32u]) { serro(s, "PARAM con done o repetido", (int)dest, 0); return; }
        for (int c = 0; c < 4; c++) for (int l = 0; l < VIAS; l++) s->par[dest - 32u][c][l] = bf(s->v[r[c]][l]);
        s->par_feito[dest - 32u] = 1;
    } else serro(s, "exportacion a un destino que no se espera", (int)dest, 0);
}

static void smem(sim_t *s, uint32_t a, uint32_t b)
{
    uint32_t op = (a >> 18) & 0xFFu, imm = (a >> 17) & 1u, sdata = (a >> 6) & 0x7Fu, sbase = (a & 0x3Fu) << 1;
    if (s->mem && !s->fs && sbase == G4V4_S_VERT && (s->cab->flags & G4V4_F_ATAB)) {
        /* D685: un V# de la tabla de atributos, de la memoria simulada */
        if (!imm || op != 2u) { serro(s, "SMEM de la tabla de atributos que no es s_load_dwordx4", (int)op, 0); return; }
        uint64_t end = ((uint64_t)s->s[0] | (uint64_t)(s->s[1] & 0xFFFFu) << 32) + b;
        uint32_t w[4];
        if (!mem_ler(s, end, w, 16)) return;
        for (uint32_t k = 0; k < 4u; k++) s->s[sdata + k] = w[k];
        return;
    }
    if (!imm || s->s[sbase] != ET_TAB || s->s[sbase + 1u] != ET_TAB + 1u) { serro(s, "SMEM sin la tabla del driver", (int)sbase, 0); return; }
    uint32_t i = b / G4V4_TAB_BYTES, r = b % G4V4_TAB_BYTES;
    if (i >= s->cab->namost) { serro(s, "SMEM fuera de la tabla", (int)b, 0); return; }
    if (op == 3u && r == 0u) for (uint32_t k = 0; k < 8u; k++) s->s[sdata + k] = (ET_T | i) + k;
    else if (op == 2u && r == 32u) for (uint32_t k = 0; k < 4u; k++) s->s[sdata + k] = (ET_S | i) + k;
    else serro(s, "SMEM sin simular", (int)op, (int)r);
}

static void dpp(sim_t *s, int vop1, uint32_t a, uint32_t w1)
{
    uint32_t vdst = (a >> 17) & 0xFFu, src = w1 & 0xFFu, ctrl = (w1 >> 8) & 0x1FFu, bound = (w1 >> 19) & 1u;
    if (ctrl > 0xFFu || ((w1 >> 20) & 0xFu) || (w1 >> 24) != 0xFFu) { serro(s, "DPP sin simular", (int)ctrl, 0); return; }
    uint32_t res[VIAS]; int escreve[VIAS];
    for (int l = 0; l < VIAS; l++) {
        int de = (l & ~3) + (int)((ctrl >> (2 * (l & 3))) & 3u);
        escreve[l] = (exec(s) >> l) & 1u;
        uint32_t x = s->v[src][de];
        if (!((exec(s) >> de) & 1u)) { if (bound) x = 0; else escreve[l] = 0; }   /* una vía inactiva no se lee */
        if (vop1) res[l] = x;
        else res[l] = fb(bf(x) - bf(s->v[(a >> 9) & 0xFFu][l]));
    }
    for (int l = 0; l < VIAS; l++) if (escreve[l]) porv(s, vdst, l, res[l]);
}

static int rodar(sim_t *s, uint32_t exec0)
{
    s->s[126] = exec0; s->s[127] = 0;
    int pc = 0;
    while (!s->erro[0] && !s->fim) {
        if (pc < 0 || pc >= s->n) { serro(s, "ejecucion fuera del programa", pc, 0); break; }
        if (++s->passos > 4000000) { serro(s, "demasiados pasos (bucle sin fin?)", pc, 0); break; }
        uint32_t a = s->p[pc], b = pc + 1 < s->n ? s->p[pc + 1] : 0u;
        int tam = tam_ins(a), prox = pc + tam;
        uint32_t ex = exec(s);
        if (!(a >> 31)) {
            uint32_t op = a >> 25, vdst = (a >> 17) & 0xFFu, s0 = a & 0x1FFu, v1 = (a >> 9) & 0xFFu;
            if (op == 0x3Fu) {
                uint32_t o1 = (a >> 9) & 0xFFu;
                if (s0 == 0xFAu) { if (o1 != 1u) serro(s, "DPP en otra VOP1", (int)o1, 0); else dpp(s, 1, a, b); }
                else for (int l = 0; l < VIAS; l++) if ((ex >> l) & 1u) porv(s, vdst, l, vop1f(s, o1, ler9(s, s0, l, b)));
            } else if (op == 0x3Eu) {
                uint32_t oc = (a >> 17) & 0xFFu, r = 0;
                for (int l = 0; l < VIAS; l++) {
                    if (!((ex >> l) & 1u)) continue;
                    uint32_t x = ler9(s, s0, l, b), y = s->v[v1][l];
                    int c = oc == 0xCDu ? x != y : oc >= 0x40u && oc < 0x50u ? cmpf(s, oc - 0x40u, bf(x), bf(y)) : (serro(s, "VOPC sin simular", (int)oc, 0), 0);
                    if (c) r |= 1u << l;
                }
                if (v1 >= s->cab->nvgpr) serro(s, "VGPR sin declarar", (int)v1, 0);
                s->s[106] = r; s->s[107] = 0;
            } else {
                if (v1 >= s->cab->nvgpr) serro(s, "VGPR sin declarar", (int)v1, 0);
                if (s0 == 0xFAu) { if (op != 2u) serro(s, "DPP en otra VOP2", (int)op, 0); else dpp(s, 0, a, b); }
                else for (int l = 0; l < VIAS; l++) if ((ex >> l) & 1u) porv(s, vdst, l, fb(vop2f(s, op, bf(ler9(s, s0, l, b)), bf(s->v[v1][l]))));
            }
        } else if ((a >> 23) == 0x17Du) {
            uint32_t sdst = (a >> 16) & 0x7Fu, op = (a >> 8) & 0xFFu, s0 = a & 0xFFu;
            if (op == 0x00u) {
                uint32_t x = ler9(s, s0, 0, b);
                if (sdst == 124u || (sdst >= G4V4_S_CF && sdst < 104u)) s->s[sdst] = x; else serro(s, "s_mov_b32 a un registro que no se espera", (int)sdst, 0);
            } else if (op == 0x01u) por64(s, sdst, ler64(s, s0));
            else if (op == 0x07u) {
                uint64_t x = ler64(s, s0), r = 0;
                for (int q = 0; q < 16; q++) if ((x >> (4 * q)) & 0xFu) r |= 0xFull << (4 * q);
                por64(s, sdst, r); s->scc = r != 0;
            } else if (op == 0x20u) {
                uint64_t e = ler64(s, 126), x = ler64(s, s0);
                por64(s, sdst, e); por64(s, 126, x & e); s->scc = (x & e) != 0;
            } else serro(s, "SOP1 sin simular", (int)op, 0);
        } else if ((a >> 23) == 0x17Eu) {
            uint32_t op = (a >> 16) & 0x7Fu;
            if (op == 0x01u) s->scc = (int32_t)ler9(s, a & 0xFFu, 0, 0) != (int32_t)ler9(s, (a >> 8) & 0xFFu, 0, 0);
            else serro(s, "SOPC sin simular", (int)op, 0);
        } else if ((a >> 23) == 0x17Fu) {
            uint32_t op = (a >> 16) & 0x7Fu;
            int alvo = pc + 1 + (int)(int16_t)(a & 0xFFFFu);
            if (op == 0x01u) s->fim = 1;
            else if (op == 0x0Cu || op == 0x00u) { }
            else if (op == 0x04u) { if (!s->scc) prox = alvo; }
            else if (op == 0x05u) { if (s->scc) prox = alvo; }
            else if (op == 0x08u) { if (!ler64(s, 126)) prox = alvo; }
            else if (op == 0x09u) { if (ler64(s, 126)) prox = alvo; }
            else serro(s, "SOPP sin simular", (int)op, 0);
        } else if ((a >> 30) == 2u) {
            uint32_t op = (a >> 23) & 0x7Fu, sdst = (a >> 16) & 0x7Fu, s1 = (a >> 8) & 0xFFu, s0 = a & 0xFFu;
            if (op == 0x02u) {
                int64_t r = (int64_t)(int32_t)ler9(s, s0, 0, 0) + (int64_t)(int32_t)ler9(s, s1, 0, 0);
                if (sdst < G4V4_S_CF || sdst >= 104u) serro(s, "s_add_i32 a un registro que no se espera", (int)sdst, 0);
                else s->s[sdst] = (uint32_t)r;
                s->scc = r != (int64_t)(int32_t)r;
            } else if (op == 0x0Fu || op == 0x11u || op == 0x13u) {
                uint64_t x = ler64(s, s0), y = ler64(s, s1), r = op == 0x0Fu ? (x | y) : op == 0x11u ? (x ^ y) : (x & ~y);
                por64(s, sdst, r); s->scc = r != 0;
            } else serro(s, "SOP2 sin simular", (int)op, 0);
        } else {
            uint32_t f = a >> 26;
            if (f == 0x34u) {
                uint32_t op = (a >> 16) & 0x3FFu, vdst = a & 0xFFu, abs = (a >> 8) & 7u, s0 = b & 0x1FFu, s1 = (b >> 9) & 0x1FFu, s2 = (b >> 18) & 0x1FFu, neg = b >> 29;
                if ((a & 0xF800u) || ((b >> 27) & 3u)) serro(s, "VOP3 con saturacion o escala", (int)op, 0);
                if (s0 == 255u || s1 == 255u || s2 == 255u) serro(s, "VOP3 con literal", (int)op, 0);
                if (op < 0x100u) {
                    uint32_t r = 0;
                    if (vdst != 106u || op < 0x40u || op >= 0x50u) serro(s, "comparacion VOP3 sin simular", (int)op, (int)vdst);
                    else for (int l = 0; l < VIAS; l++) if (((ex >> l) & 1u) && cmpf(s, op - 0x40u, mods(bf(ler9(s, s0, l, 0)), abs, neg, 0), mods(bf(ler9(s, s1, l, 0)), abs, neg, 1))) r |= 1u << l;
                    s->s[106] = r; s->s[107] = 0;
                } else if (op == 0x100u) {
                    if (abs || neg) serro(s, "v_cndmask con modificadores", 0, 0);
                    uint64_t mk = ler64(s, s2);
                    for (int l = 0; l < VIAS; l++) if ((ex >> l) & 1u) porv(s, vdst, l, (mk >> l) & 1u ? ler9(s, s1, l, 0) : ler9(s, s0, l, 0));
                } else if (op < 0x140u) {
                    for (int l = 0; l < VIAS; l++) if ((ex >> l) & 1u)
                        porv(s, vdst, l, fb(vop2f(s, op - 0x100u, mods(bf(ler9(s, s0, l, 0)), abs, neg, 0), mods(bf(ler9(s, s1, l, 0)), abs, neg, 1))));
                } else if (op < 0x180u) {
                    for (int l = 0; l < VIAS; l++) if ((ex >> l) & 1u) porv(s, vdst, l, vop1f(s, op - 0x140u, fb(mods(bf(ler9(s, s0, l, 0)), abs, neg, 0))));
                } else if (op == 0x296u) {
                    for (int l = 0; l < VIAS; l++) if ((ex >> l) & 1u)
                        porv(s, vdst, l, f16_rtz(mods(bf(ler9(s, s0, l, 0)), abs, neg, 0)) | f16_rtz(mods(bf(ler9(s, s1, l, 0)), abs, neg, 1)) << 16);
                } else serro(s, "VOP3 sin simular", (int)op, 0);
            } else if (f == 0x35u) {
                uint32_t vdst = (a >> 18) & 0xFFu, op = (a >> 16) & 3u, attr = (a >> 10) & 0x3Fu, ch = (a >> 8) & 3u, vs = a & 0xFFu;
                if (!s->fs || s->s[124] != ET_PRIM || attr >= G4V4_MAX_VARY || !((s->cab->ent_masc >> attr) & 1u)) serro(s, "v_interp sin M0 o de un parametro sin declarar", (int)attr, (int)op);
                else for (int l = 0; l < VIAS; l++) {
                    if (!((ex >> l) & 1u)) continue;
                    float ij = bf(s->v[vs][l]);
                    if (op == 0u) porv(s, vdst, l, fb(s->p10[attr][ch] * ij + s->p0[attr][ch]));
                    else if (op == 1u) porv(s, vdst, l, fb(s->p20[attr][ch] * ij + bf(s->v[vdst][l])));
                    else serro(s, "v_interp sin simular", (int)op, 0);
                }
            } else if (f == 0x31u) exportar(s, a, b);
            else if (f == 0x30u) smem(s, a, b);
            else if (f == 0x38u) carregar(s, a, b);
            else if (f == 0x3Cu) amostrar(s, a, b);
            else serro(s, "formato sin simular", (int)f, pc);
        }
        pc = prox;
    }
    return !s->erro[0];
}

/* ---------------------------------------------------------------- comparación con la CPU */
static uint32_t semente = 0x642u;
static float azar(float a, float b) { semente = semente * 1103515245u + 12345u; return a + (b - a) * (float)((semente >> 8) & 0xFFFF) / 65535.0f; }

static int perto(float a, float b)
{
    if (a != a) return 1;
    if (isinf(a) || isinf(b)) return a == b || (fabsf(a) > 1e6f && fabsf(b) > 1e6f && (a > 0) == (b > 0));
    float m = fmaxf(1.0f, fmaxf(fabsf(a), fabsf(b)));
    return fabsf(a - b) <= 2e-3f * m;
}
static float sat01(float x) { return x != x ? x : x < 0 ? 0 : x > 1 ? 1 : x; }

#define PROVAS 48

static void uniformes(entradas_t *e, const ri_prog_t *p, int prova)
{
    for (int u = 0; u < p->nuni; u++) for (int c = 0; c < 4; c++) e->uni[u][c] = (prova & 3) == 2 ? floorf(azar(0, 3.99f)) : (prova & 3) == 3 ? floorf(azar(1, 2.99f)) : azar(-2, 2);
}

extern int ri_exec_fora_array;
static int cpu_rodar(const ri_prog_t *p, const entradas_t *e, float sai[RI_MAX_SAI][4][8])
{
    int vivo = 0;
    ri_exec_fora_array = 0;
    for (int q = 0; q < 2; q++) {
        ri_exec_t *x = ri_exec_criar(p);
        if (!x) return -1;
        ri_exec_uniformes(x, (const float (*)[4])e->uni);
        float (*ent)[4][4] = ri_exec_ent(x);
        for (int r = 0; r < p->nent; r++) for (int c = 0; c < 4; c++) for (int v = 0; v < 4; v++) ent[r][c][v] = e->ent[r][c][4 * q + v];
        float (*s)[4][4] = ri_exec_sai(x);
        for (int r = 0; r < p->nsai; r++) memset(s[r], 0, sizeof s[r]);
        vivo |= ri_exec_rodar(x, 15, amostrar_prova, NULL) << (4 * q);
        for (int r = 0; r < p->nsai; r++) for (int c = 0; c < 4; c++) for (int v = 0; v < 4; v++) sai[r][c][4 * q + v] = s[r][c][v];
        ri_exec_liberar(x);
    }
    return vivo;
}

static void preparar(sim_t *S, const uint8_t *blob, const ri_prog_t *p, const entradas_t *E, int fs)
{
    const g4v4_cab_t *cab = (const g4v4_cab_t *)(const void *)blob;
    memset(S, 0, sizeof *S);
    for (int r = 0; r < 256; r++) for (int l = 0; l < VIAS; l++) S->v[r][l] = 0x7FC0DEADu;
    for (int r = 0; r < 128; r++) S->s[r] = 0xDEAD0000u + (uint32_t)r;
    S->cab = cab; S->p = (const uint32_t *)(const void *)(blob + sizeof *cab); S->n = (int)cab->ndw;
    S->fs = fs; S->E = E; S->ri = p; S->amostrar = amostrar_prova;
    uint32_t su = fs ? G4V4_S_UNI_PS : G4V4_S_UNI_VS;
    for (uint32_t k = 0; k < 4u; k++) S->s[su + k] = ET_UNI + k;
    if (!fs) {
        for (uint32_t k = 0; k < 4u; k++) S->s[G4V4_S_VERT + k] = ET_VERT + k;
        if (cab->flags & G4V4_F_TAB) { S->s[G4V4_S_TAB_VS] = ET_TAB; S->s[G4V4_S_TAB_VS + 1u] = ET_TAB + 1u; }
        for (int l = 0; l < VIAS; l++) S->v[0][l] = (uint32_t)l;
    } else {
        S->s[G4V4_S_USER] = ET_PRIM;
        if (cab->flags & G4V4_F_TAB) { S->s[G4V4_S_TEX_PS] = ET_TAB; S->s[G4V4_S_TEX_PS + 1u] = ET_TAB + 1u; }
        else if (cab->namost) {
            for (uint32_t k = 0; k < 8u; k++) S->s[G4V4_S_TEX_PS + k] = ET_T + k;
            for (uint32_t k = 0; k < 4u; k++) S->s[G4V4_S_AMO_PS + k] = ET_S + k;
        }
    }
}

/* D685: los atributos de una prueba en la memoria simulada, con formatos y pasos que cambian con la prueba y el atributo,
 * sus V# hechos por el driver (g4v4_vdesc_atrib) y la tabla al principio. Los valores de E se ajustan a lo que el formato
 * puede guardar (bytes / 255; la constante, igual en todas las vías). 0 si el driver no supo hacer un V#. */
static uint8_t memsim[MEM_BYTES];
static uint32_t n_modos[6];
static int montar_atributos(sim_t *S, const ri_prog_t *p, entradas_t *E, int prova, char *det, int nd)
{
    memset(memsim, 0xCD, sizeof memsim);
    uint32_t pos = 1024u;
    for (int r = 0; r < p->nent; r++) {
        int comps = 1 + (prova + r) % 4, modo = (prova + 3 * r) % 6;
        uint32_t fmt = (modo == 2 || modo == 4) ? G4V4_AT_UNORM8 : G4V4_AT_FLOAT, elem = fmt == G4V4_AT_UNORM8 ? (uint32_t)comps : 4u * (uint32_t)comps;
        uint32_t leido = fmt == G4V4_AT_UNORM8 && comps == 3 ? 4u : elem;   /* no hay 8_8_8: se leen 4 bytes */
        uint32_t passo = modo == 0 ? elem : modo == 1 ? elem + 4u * (uint32_t)(1 + prova % 3) : modo == 2 ? 4u + 4u * (uint32_t)(prova % 2) :
                         modo == 3 ? 0u : modo == 4 ? leido : elem + 8u;
        uint32_t ini = pos + (modo == 5 ? 4u : 0u);           /* modo 5: el atributo empieza dentro del registro */
        n_modos[modo]++;
        for (int l = 0; l < VIAS; l++) {
            uint8_t *d = memsim + ini + (uint32_t)l * passo;
            for (int c = 0; c < comps; c++) {
                float x = modo == 3 ? E->ent[r][c][0] : E->ent[r][c][l];
                if (fmt == G4V4_AT_UNORM8) {
                    float y = x < -1 ? 0 : (x + 2.0f) / 4.0f;      /* de [-2, 2] a [0, 1] */
                    uint8_t b = (uint8_t)(y * 255.0f + 0.5f);
                    d[c] = b;
                    x = (float)b / 255.0f;
                } else memcpy(d + 4 * c, &x, 4);
                E->ent[r][c][l] = x;
            }
            for (int c = comps; c < 4; c++) E->ent[r][c][l] = c == 3 ? 1.0f : 0.0f;
        }
        uint32_t bytes = passo ? 7u * passo + leido : leido, d[4];
        if (!g4v4_vdesc_atrib(d, MEM_BASE + ini, bytes, passo, (uint32_t)comps, fmt)) {
            snprintf(det, (size_t)nd, "el driver no hizo el V# del atributo %d (modo %d, %d comps, paso %u)", r, modo, comps, passo);
            return 0;
        }
        memcpy(memsim + G4V4_ATR_BYTES * (uint32_t)r, d, 16);
        pos = (ini + bytes + 63u + 16u) & ~63u;
        if (pos > MEM_BYTES - 1024u) { snprintf(det, (size_t)nd, "la memoria simulada no da"); return 0; }
    }
    S->mem = memsim;
    S->s[G4V4_S_VERT] = (uint32_t)MEM_BASE; S->s[G4V4_S_VERT + 1u] = (uint32_t)(MEM_BASE >> 32);
    return 1;
}

static int comparar_vs(const ri_prog_t *p, const int *gen, const uint8_t *blob, char *det, int nd)
{
    const g4v4_cab_t *cab = (const g4v4_cab_t *)(const void *)blob;
    int descartadas = 0;
    for (int prova = 0; prova < PROVAS; prova++) {
        static entradas_t E;
        static sim_t S;
        for (int r = 0; r < p->nent; r++) {
            int comps = 1 + (prova + r) % 4;
            for (int c = 0; c < 4; c++) for (int l = 0; l < 8; l++) E.ent[r][c][l] = c < comps ? azar(-2, 2) : c == 3 ? 1.0f : 0.0f;
        }
        uniformes(&E, p, prova);
        preparar(&S, blob, p, &E, 0);
        if ((cab->flags & G4V4_F_ATAB) && !montar_atributos(&S, p, &E, prova, det, nd)) return 1;
        float sai[RI_MAX_SAI][4][8];
        if (cpu_rodar(p, &E, sai) < 0) return -1;
        if (ri_exec_fora_array) { descartadas++; continue; }
        rodar(&S, 0xFF);
        if (S.erro[0]) { snprintf(det, (size_t)nd, "simulador: %s", S.erro); return 1; }
        if (!S.pos_feito) { snprintf(det, (size_t)nd, "sin exportar pos0"); return 1; }
        for (unsigned k = 0; k < cab->nparam; k++) if (!S.par_feito[k]) { snprintf(det, (size_t)nd, "PARAM %u sin exportar", k); return 1; }
        int mal = 0;
        for (int r = 0; r < p->nsai && !mal; r++) {
            const float (*g)[VIAS] = NULL;
            if (p->sai[r].sem == RI_SEM_POSICAO) g = S.pos;
            else if (p->sai[r].sem == RI_SEM_GENERICO && gen[r] >= 0) g = S.par[gen[r]];
            if (!g) continue;
            for (int c = 0; c < 4 && !mal; c++) for (int l = 0; l < 8; l++)
                if (!perto(sai[r][c][l], g[c][l])) {
                    snprintf(det, (size_t)nd, "prueba %d salida %d.%c via %d: CPU %g GPU %g", prova, r, "xyzw"[c], l, sai[r][c][l], g[c][l]);
                    mal = 1; break;
                }
        }
        if (mal) {
            /* ¿una discontinuidad en estas entradas? la CPU contra sí misma con las entradas movidas */
            static entradas_t F;
            F = E;
            for (int r = 0; r < p->nent; r++) for (int c = 0; c < 4; c++) for (int l = 0; l < 8; l++) F.ent[r][c][l] *= 1.0001f;
            for (int u = 0; u < p->nuni; u++) for (int c = 0; c < 4; c++) F.uni[u][c] *= 1.0001f;
            float s2[RI_MAX_SAI][4][8];
            cpu_rodar(p, &F, s2);
            int inst = 0;
            for (int r = 0; r < p->nsai; r++) for (int c = 0; c < 4; c++) for (int l = 0; l < 8; l++) if (!perto(sai[r][c][l], s2[r][c][l])) inst = 1;
            if (inst) { descartadas++; continue; }
            return 1;
        }
    }
    if (PROVAS - descartadas < 12) { snprintf(det, (size_t)nd, "%d pruebas descartadas de %d", descartadas, PROVAS); return 2; }
    return 0;
}

static int comparar_fs(const ri_prog_t *p, const int *gen, const uint8_t *blob, char *det, int nd)
{
    const g4v4_cab_t *cab = (const g4v4_cab_t *)(const void *)blob;
    int descartadas = 0, cor_r = -1;
    for (int r = 0; r < p->nsai; r++) if (p->sai[r].sem == RI_SEM_COR) cor_r = r;
    for (int prova = 0; prova < PROVAS; prova++) {
        static entradas_t E;
        static sim_t S;
        uniformes(&E, p, prova);
        preparar(&S, blob, p, &E, 1);
        int frente = prova & 1;
        int sx[2], sy[2];
        for (int q = 0; q < 2; q++) { sx[q] = 2 * (int)azar(0, 150); sy[q] = 2 * (int)azar(0, 100); }
        float b1[8], b2[8], z = azar(0, 1), wv = azar(0.5f, 2.0f);
        for (int l = 0; l < 8; l++) { b1[l] = azar(0, 1); b2[l] = azar(0, 1); S.v[0][l] = fb(b1[l]); S.v[1][l] = fb(b2[l]); }
        uint32_t reg = 2;
        if (cab->flags & G4V4_F_POS) {
            for (int l = 0; l < 8; l++) {
                S.v[reg][l] = fb((float)(sx[l / 4] + (l & 1)) + 0.5f); S.v[reg + 1u][l] = fb((float)(sy[l / 4] + ((l >> 1) & 1)) + 0.5f);
                S.v[reg + 2u][l] = fb(z); S.v[reg + 3u][l] = fb(wv);
            }
            reg += 4u;
        }
        if (cab->flags & G4V4_F_FACE) for (int l = 0; l < 8; l++) S.v[reg][l] = frente ? 0xFFFFFFFFu : 0u;
        int masc = 0xFF;
        if (prova % 5 == 4) masc = 0x7B;   /* píxeles sin cubrir (ayudantes): no se escriben ni cuentan */
        for (int r = 0; r < p->nent; r++) {
            int sem = p->ent[r].sem, k = sem == RI_SEM_GENERICO ? gen[r] : -1;
            for (int c = 0; c < 4; c++) {
                float d1 = azar(-2, 2), d2 = azar(-2, 2), v0 = azar(-2, 2);
                if (k >= 0) { S.p10[k][c] = d1; S.p20[k][c] = d2; S.p0[k][c] = v0; }
                for (int l = 0; l < 8; l++) {
                    float x;
                    if (sem == RI_SEM_POSICAO) x = c == 0 ? (float)(sx[l / 4] + (l & 1)) + 0.5f : c == 1 ? (float)(sy[l / 4] + ((l >> 1) & 1)) + 0.5f : c == 2 ? z : 1.0f / wv;
                    else if (sem == RI_SEM_FACE) x = c == 0 ? (frente ? 1.0f : 0.0f) : 0.0f;
                    else if (k >= 0) { float t1 = d1 * b1[l]; t1 = t1 + v0; float t2 = d2 * b2[l]; x = t2 + t1; }
                    else x = 0;
                    E.ent[r][c][l] = x;
                }
            }
        }
        float sai[RI_MAX_SAI][4][8];
        int vivo = cpu_rodar(p, &E, sai);
        if (vivo < 0) return -1;
        if (ri_exec_fora_array) { descartadas++; continue; }
        rodar(&S, (uint32_t)masc);
        if (S.erro[0]) { snprintf(det, (size_t)nd, "simulador: %s", S.erro); return 1; }
        if (!S.cor_feito) { snprintf(det, (size_t)nd, "sin exportar el color"); return 1; }
        int vivo_gpu = S.cor_vias, mal = 0;
        int esp = vivo & masc;
        if (vivo_gpu != esp) { snprintf(det, (size_t)nd, "prueba %d: vias validas CPU %x GPU %x", prova, esp, vivo_gpu); mal = 1; }
        if (!mal && cor_r >= 0)
            for (int c = 0; c < 4 && !mal; c++) for (int l = 0; l < 8; l++)
                if ((esp & (1 << l)) && !perto(sat01(sai[cor_r][c][l]), sat01(S.cor[c][l]))) {
                    snprintf(det, (size_t)nd, "prueba %d color.%c via %d: CPU %g GPU %g", prova, "rgba"[c], l, sai[cor_r][c][l], S.cor[c][l]);
                    mal = 1; break;
                }
        if (mal) {
            static entradas_t F;
            F = E;
            for (int r = 0; r < p->nent; r++) if (p->ent[r].sem == RI_SEM_GENERICO) for (int c = 0; c < 4; c++) for (int l = 0; l < 8; l++) F.ent[r][c][l] *= 1.0001f;
            for (int u = 0; u < p->nuni; u++) for (int c = 0; c < 4; c++) F.uni[u][c] *= 1.0001f;
            float s2[RI_MAX_SAI][4][8];
            int v2 = cpu_rodar(p, &F, s2), inst = v2 != vivo;
            if (cor_r >= 0) for (int c = 0; c < 4; c++) for (int l = 0; l < 8; l++) if ((esp & (1 << l)) && !perto(sat01(sai[cor_r][c][l]), sat01(s2[cor_r][c][l]))) inst = 1;
            if (inst) { descartadas++; continue; }
            return 1;
        }
    }
    if (PROVAS - descartadas < 12) { snprintf(det, (size_t)nd, "%d pruebas descartadas de %d", descartadas, PROVAS); return 2; }
    return 0;
}

static void volcar(FILE *f, const ri_prog_t *p)
{
    if (!getenv("SGL2_GCN_RI")) return;
    static char t[65536];
    ri_texto(p, t, sizeof t);
    fputs("# ", f);
    for (char *c = t; *c; c++) { fputc(*c, f); if (*c == '\n' && c[1]) fputs("# ", f); }
}

/* Lo que llama sgl2_gpu.c al enlazar (símbolo débil): traduce el programa y compara cada etapa con la CPU. Con
 * SGL2_GCN_SEM=N (hexadecimal), con esas piezas apagadas (G4V4_SEM_*). */
void sgl_gcn_sim_programa(s2_prog_t *p, const char *fn)
{
    FILE *f = fopen(fn, "a");
    if (!f) return;
    int gen_vs[RI_MAX_ENT], gen_fs[RI_MAX_ENT];
    for (int i = 0; i < RI_MAX_ENT; i++) gen_vs[i] = gen_fs[i] = -1;
    for (int k = 0; k < p->nvary; k++) { int r = p->vary_ent[k]; gen_fs[r] = k; if (p->mapa_vary[r] >= 0) gen_vs[p->mapa_vary[r]] = k; }
    static uint8_t bv[40000], bfr[40000];
    char erro[96] = "", det[200] = "", mot[96] = "";
    const char *sem = getenv("SGL2_GCN_SEM");
    unsigned caps = sem ? (unsigned)strtoul(sem, NULL, 16) : 0u;
    int nv = sgl_gcn_gerar(p->pv, gen_vs, caps, bv, 32768, erro, sizeof erro);
    sgl_gcn_est_t ev, ef;
    sgl_gcn_estatisticas(&ev);
    int nf = nv >= 0 ? sgl_gcn_gerar(p->pf, gen_fs, caps, bfr, 32768, erro, sizeof erro) : -1;
    sgl_gcn_estatisticas(&ef);
    if (nv < 0 || nf < 0) { fprintf(f, "CPU %s\n", erro); volcar(f, nv < 0 ? p->pv : p->pf); fclose(f); return; }
    if (!g4v4_validar(bv, (unsigned)nv, 0, mot, sizeof mot)) { fprintf(f, "DIF vs rechazado por el kernel: %s\n", mot); volcar(f, p->pv); fclose(f); return; }
    if (!g4v4_validar(bfr, (unsigned)nf, 1, mot, sizeof mot)) { fprintf(f, "DIF fs rechazado por el kernel: %s\n", mot); volcar(f, p->pf); fclose(f); return; }
    int rv = comparar_vs(p->pv, gen_vs, bv, det, sizeof det);
    if (rv) { fprintf(f, "%s vs %s\n", rv == 2 ? "DESC" : "DIF", det); volcar(f, p->pv); fclose(f); return; }
    int rf = comparar_fs(p->pf, gen_fs, bfr, det, sizeof det);
    if (rf) { fprintf(f, "%s fs %s\n", rf == 2 ? "DESC" : "DIF", det); volcar(f, p->pf); fclose(f); return; }
    fprintf(f, "OK vs %d palabras %d vgpr %d cargas%s; fs %d palabras %d vgpr %d cargas %d muestreos %d bucles %d cadenas\n", ev.palavras, ev.vgpr, ev.cargas,
            (((const g4v4_cab_t *)(const void *)bv)->flags & G4V4_F_ATAB) ? " por la tabla de atributos" : "",
            ef.palavras, ef.vgpr, ef.cargas, ef.amostras, ef.saltos, ef.cadeias);
    fclose(f);
}
