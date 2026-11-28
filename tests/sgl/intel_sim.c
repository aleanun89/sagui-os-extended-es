// SPDX-License-Identifier: GPL-3.0-only
/* intel_sim.c - simulador en el PC de los programas de las EU de Intel (Gen9 y Gen12) que emite sgl_intel.c (D518) y
 * comparación contra el intérprete de la RI (sgl_ri_cpu.c), sombreador a sombreador.
 *
 * QEMU no emula ninguna GPU de Intel: esto es la validación sin hardware. El simulador NO usa nada del traductor: lee el
 * formato de intel_v4.h y decodifica cada instrucción con los campos de brw_inst.h de Mesa (columnas «8+» y «12+»), los
 * opcodes de brw_eu.c y los tipos de brw_reg_type.c; ejecuta SIMD8 con la máscara de ejecución, regiones <vs;w,hs>,
 * banderas f0/f1, predicados y modificadores de condición, el control de flujo estructurado de la EU (comprueba además
 * que cada JIP/UIP apunta donde dicen brw_set_uip_jip y patch_IF_ELSE), MATH (con libm), el muestreador (la textura de
 * prueba de r600_sim), la escritura de la URB (la VUE) y el RT write; y compara con la CPU. Los registros empiezan con
 * basura (NaN): leer algo sin escribirlo sale como diferencia. Cada programa pasa también por i4v4_validar (lo que hará
 * el kernel).
 *
 * Uso: lo llama sgl2_gpu.c al enlazar cada programa (solo en el PC, con SGL2_INTEL=fichero; símbolo débil) y escribe una
 * línea por programa y generación: «OK ...», «CPU motivo» (no se traduce: va por la CPU, no es un fallo), «DESC» (pocas
 * pruebas comparables) o «DIF ...». La prueba tests/h518_sgl2_intel.py lo compila con es20conf, es20demo, es20ext y los
 * sombreadores de glmark2.
 *
 * Lo que no puede saber: si la GPU entiende esas palabras igual (eso lo dice la autoprueba v4 en la máquina), la precisión
 * de MATH en el hardware, ni lo que hace el hardware con el control de flujo en casos que Mesa no genera. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>
#include "sgl2.h"
#include "sgl_intel.h"
#define INTEL9_ANFITRION 1
#include "../../kernel/inc/intel9_3d.h"

/* ---------------------------------------------------------------- campos */
static uint32_t cb(const uint32_t *w, unsigned hi, unsigned lo)
{
    uint64_t v = 0;
    for (unsigned b = hi + 1; b-- > lo;) v = (v << 1) | ((w[b >> 5] >> (b & 31)) & 1u);
    return (uint32_t)v;
}

enum { K_F, K_D, K_UD, K_W, K_UW, K_V, K_RUIM };
enum { A_ARF, A_GRF, A_IMM };
typedef struct { int arq, tipo, nr, sub, vs, w, hs, neg, abs; uint32_t imm; } opd_t;
typedef struct {
    int op;                       /* opcode de la ISA (normalizado: el de Gen9) */
    int exec, grupo, pred, pinv, flag, fsub, cmod, sat, nomask, brc, swsb;
    int math, eot, sfid;
    uint32_t desc;
    int32_t jip, uip;
    opd_t d, a, b;
    int nfont;
} di_t;

/* Gen9: los códigos de los tipos (gfx8_hw_type) */
static int tipo9(uint32_t c, int imm)
{
    switch (c) { case 0: return K_UD; case 1: return K_D; case 2: return K_UW; case 3: return K_W; case 7: return K_F; case 6: return imm ? K_V : K_RUIM; }
    return K_RUIM;
}
static int tipo12(uint32_t c, int imm)
{
    switch (c) { case 0xA: return K_F; case 6: return K_D; case 2: return K_UD; case 5: return K_W; case 1: return K_UW; case 4: return imm ? K_V : K_RUIM; }
    return K_RUIM;
}
static int dvs(uint32_t c) { return c == 0 ? 0 : c == 1 ? 1 : c == 2 ? 2 : c == 3 ? 4 : c == 4 ? 8 : c == 5 ? 16 : 32; }
static int dw(uint32_t c) { return 1 << c; }
static int dhs(uint32_t c) { return c == 0 ? 0 : 1 << (c - 1); }
static int tam_tipo(int t) { return t == K_W || t == K_UW ? 2 : 4; }

/* el opcode de Gen12 al de Gen9 (opcode_descs) */
static int op12(int o)
{
    switch (o) { case 97: return 1; case 98: return 2; case 101: return 5; case 112: return 16; case 96: return 126; case 1: return 1000; }
    return o;
}
#define OP_SYNC 1000
static int n_fontes(int op)
{
    switch (op) { case 1: case 67: case 69: case 71: return 1; case 2: case 5: case 16: case 64: case 65: case 56: return 2; }
    return 0;
}
static int e_salto(int op) { return op == 34 || op == 36 || op == 37 || op == 39 || op == 40 || op == 41; }

static int decodificar(const uint32_t *w, int gen, di_t *x, char *m, int nm)
{
    memset(x, 0, sizeof *x);
    if (gen >= 12) {
        x->op = op12((int)cb(w, 6, 0));
        x->swsb = (int)cb(w, 15, 8);
        if (x->op == OP_SYNC) return 1;
        if (x->op == 126) return 1;
        if (cb(w, 29, 29)) { snprintf(m, (size_t)nm, "instruccion compactada"); return 0; }
        x->exec = 1 << cb(w, 18, 16);
        x->grupo = (int)(cb(w, 21, 20) * 8 + cb(w, 19, 19) * 4);
        x->fsub = (int)cb(w, 22, 22); x->flag = (int)cb(w, 23, 23);
        x->pred = (int)cb(w, 27, 24); x->pinv = (int)cb(w, 28, 28);
        x->nomask = (int)cb(w, 31, 31);
        if (x->op == 49 || x->op == 50) {
            x->eot = (int)cb(w, 34, 34);
            x->d.arq = cb(w, 50, 50) ? A_GRF : A_ARF; x->d.nr = (int)cb(w, 63, 56);
            x->a.arq = cb(w, 66, 66) ? A_GRF : A_ARF; x->a.nr = (int)cb(w, 79, 72);
            if (cb(w, 98, 98) || cb(w, 111, 104)) { snprintf(m, (size_t)nm, "SEND con segunda parte"); return 0; }
            x->sfid = (int)cb(w, 95, 92);
            x->desc = cb(w, 123, 122) << 30 | cb(w, 71, 67) << 25 | cb(w, 55, 51) << 20 | cb(w, 121, 113) << 11 | cb(w, 91, 81);
            return 1;
        }
        x->sat = (int)cb(w, 34, 34);
        x->brc = (int)cb(w, 33, 33);
        if (e_salto(x->op)) { x->jip = (int32_t)w[3]; x->uip = (int32_t)w[2]; x->d.arq = A_ARF; x->d.nr = (int)cb(w, 63, 56); return 1; }
        x->cmod = (int)cb(w, 95, 92); x->math = x->cmod;
        x->nfont = n_fontes(x->op);
        x->d.arq = cb(w, 50, 50) ? A_GRF : A_ARF; x->d.tipo = tipo12(cb(w, 39, 36), 0);
        x->d.hs = dhs(cb(w, 49, 48)); x->d.sub = (int)cb(w, 55, 51); x->d.nr = (int)cb(w, 63, 56);
        if (cb(w, 35, 35)) { snprintf(m, (size_t)nm, "destino indirecto"); return 0; }
        int i0 = (int)cb(w, 46, 46), i1 = (int)cb(w, 47, 47);
        x->a.tipo = tipo12(cb(w, 43, 40), i0);
        if (i0) { x->a.arq = A_IMM; x->a.imm = w[3]; }
        else {
            x->a.arq = cb(w, 66, 66) ? A_GRF : A_ARF; x->a.sub = (int)cb(w, 71, 67); x->a.nr = (int)cb(w, 79, 72);
            x->a.abs = (int)cb(w, 44, 44); x->a.neg = (int)cb(w, 45, 45);
            x->a.hs = dhs(cb(w, 65, 64)); x->a.w = dw(cb(w, 83, 81)); x->a.vs = dvs(cb(w, 87, 84));
            if (cb(w, 80, 80)) { snprintf(m, (size_t)nm, "src0 indirecto"); return 0; }
        }
        if (x->nfont > 1) {
            x->b.tipo = tipo12(cb(w, 91, 88), i1);
            if (i1) { x->b.arq = A_IMM; x->b.imm = w[3]; }
            else {
                x->b.arq = cb(w, 98, 98) ? A_GRF : A_ARF; x->b.sub = (int)cb(w, 103, 99); x->b.nr = (int)cb(w, 111, 104);
                x->b.abs = (int)cb(w, 120, 120); x->b.neg = (int)cb(w, 121, 121);
                x->b.hs = dhs(cb(w, 97, 96)); x->b.w = dw(cb(w, 115, 113)); x->b.vs = dvs(cb(w, 119, 116));
                if (cb(w, 112, 112)) { snprintf(m, (size_t)nm, "src1 indirecto"); return 0; }
            }
        }
        return 1;
    }
    x->op = (int)cb(w, 6, 0);
    if (x->op == 126) return 1;
    if (cb(w, 29, 29)) { snprintf(m, (size_t)nm, "instruccion compactada"); return 0; }
    if (cb(w, 8, 8)) { snprintf(m, (size_t)nm, "modo align16"); return 0; }
    x->grupo = (int)(cb(w, 13, 12) * 8 + cb(w, 11, 11) * 4);
    x->pred = (int)cb(w, 19, 16); x->pinv = (int)cb(w, 20, 20);
    x->exec = 1 << cb(w, 23, 21);
    x->cmod = (int)cb(w, 27, 24); x->math = x->cmod;
    x->brc = (int)cb(w, 28, 28);
    x->sat = (int)cb(w, 31, 31);
    x->fsub = (int)cb(w, 32, 32); x->flag = (int)cb(w, 33, 33);
    x->nomask = (int)cb(w, 34, 34);
    if (x->op == 49 || x->op == 50) {
        x->sfid = x->cmod;
        x->d.arq = cb(w, 36, 35) == 1 ? A_GRF : A_ARF; x->d.nr = (int)cb(w, 60, 53);
        x->a.arq = cb(w, 42, 41) == 1 ? A_GRF : A_ARF; x->a.nr = (int)cb(w, 76, 69);
        if (cb(w, 90, 89) != 3) { snprintf(m, (size_t)nm, "SEND sin descriptor inmediato"); return 0; }
        x->desc = w[3] & 0x7FFFFFFFu; x->eot = (int)(w[3] >> 31);
        return 1;
    }
    if (e_salto(x->op)) { x->jip = (int32_t)w[3]; x->uip = (int32_t)w[2]; x->d.arq = A_ARF; x->d.nr = (int)cb(w, 60, 53); return 1; }
    x->nfont = n_fontes(x->op);
    uint32_t df = cb(w, 36, 35);
    x->d.arq = df == 1 ? A_GRF : df == 0 ? A_ARF : -1; x->d.tipo = tipo9(cb(w, 40, 37), 0);
    x->d.sub = (int)cb(w, 52, 48); x->d.nr = (int)cb(w, 60, 53); x->d.hs = dhs(cb(w, 62, 61));
    if (cb(w, 63, 63)) { snprintf(m, (size_t)nm, "destino indirecto"); return 0; }
    uint32_t af = cb(w, 42, 41);
    x->a.tipo = tipo9(cb(w, 46, 43), af == 3);
    if (af == 3) { x->a.arq = A_IMM; x->a.imm = w[3]; }
    else {
        x->a.arq = af == 1 ? A_GRF : A_ARF; x->a.sub = (int)cb(w, 68, 64); x->a.nr = (int)cb(w, 76, 69);
        x->a.abs = (int)cb(w, 77, 77); x->a.neg = (int)cb(w, 78, 78);
        x->a.hs = dhs(cb(w, 81, 80)); x->a.w = dw(cb(w, 84, 82)); x->a.vs = dvs(cb(w, 88, 85));
        if (cb(w, 79, 79)) { snprintf(m, (size_t)nm, "src0 indirecto"); return 0; }
    }
    if (x->nfont > 1) {
        uint32_t bf = cb(w, 90, 89);
        x->b.tipo = tipo9(cb(w, 94, 91), bf == 3);
        if (bf == 3) {
            if (af == 3) { snprintf(m, (size_t)nm, "dos inmediatos"); return 0; }
            x->b.arq = A_IMM; x->b.imm = w[3];
        } else {
            x->b.arq = bf == 1 ? A_GRF : A_ARF; x->b.sub = (int)cb(w, 100, 96); x->b.nr = (int)cb(w, 108, 101);
            x->b.abs = (int)cb(w, 109, 109); x->b.neg = (int)cb(w, 110, 110);
            x->b.hs = dhs(cb(w, 113, 112)); x->b.w = dw(cb(w, 116, 114)); x->b.vs = dvs(cb(w, 120, 117));
            if (cb(w, 111, 111)) { snprintf(m, (size_t)nm, "src1 indirecto"); return 0; }
        }
    }
    return 1;
}

/* ---------------------------------------------------------------- la máquina */
typedef struct { int tipo, e_outer, e_else, em_else; int ini, fim; int brk, cont; } ent_t;
typedef struct {
    int gen, fs;
    const i4v4_cab_t *cab;
    const uint32_t *p; int n;
    uint8_t g[128 * 32];
    uint16_t f[2][2];
    int E;                        /* máscara de ejecución (8 vías) */
    ent_t pil[64]; int np;
    int voltando;                 /* el WHILE acaba de saltar al principio de este bucle */
    /* salidas */
    float vue[16][4][8]; int vue_esc[16];
    float cor[4][8]; int cor_vias, cor_feito;
    int fim;
    /* muestreador */
    const ri_prog_t *ri;
    ri_amostrar_fn amostrar;
    char erro[200];
    long passos;
    int envios, maths;
} sim_t;

static void serro(sim_t *s, const char *m, int a, int b)
{
    if (s->erro[0]) return;
    snprintf(s->erro, sizeof s->erro, "%s (%d, %d)", m, a, b);
}
static float bf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
static uint32_t fb(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

static uint32_t ler_byte_off(sim_t *s, int off, int tam)
{
    if (off < 0 || off + tam > 128 * 32) { serro(s, "lectura fuera de los GRF", off, tam); return 0; }
    uint32_t v = 0;
    memcpy(&v, &s->g[off], (size_t)tam);
    return v;
}
static void esc_byte_off(sim_t *s, int off, int tam, uint32_t v)
{
    if (off < 0 || off + tam > 128 * 32) { serro(s, "escritura fuera de los GRF", off, tam); return; }
    memcpy(&s->g[off], &v, (size_t)tam);
}
static float gf(sim_t *s, int r, int l) { return bf(ler_byte_off(s, r * 32 + 4 * l, 4)); }
static void pf(sim_t *s, int r, int l, float v) { esc_byte_off(s, r * 32 + 4 * l, 4, fb(v)); }

/* El elemento i (canal grupo + i) de un operando, como float o como entero según el tipo de ejecución. */
typedef struct { int flt; float f; int64_t i; } val_t;
static val_t ler_op(sim_t *s, const opd_t *o, int i)
{
    val_t v = { 0, 0, 0 };
    uint32_t bits;
    int t = o->tipo;
    if (o->arq == A_IMM) {
        if (t == K_V) { int n = (int)((o->imm >> (4 * (i & 7))) & 0xF); if (n & 8) n -= 16; v.i = n; return v; }
        bits = o->imm;
        if (t == K_W || t == K_UW) bits &= 0xFFFFu;
    } else if (o->arq == A_GRF) {
        int row = o->w ? i / o->w : 0, col = o->w ? i % o->w : 0;
        int off = o->nr * 32 + o->sub + (row * o->vs + col * o->hs) * tam_tipo(t);
        bits = ler_byte_off(s, off, tam_tipo(t));
    } else if (o->nr == 0) { v.flt = t == K_F; return v; }   /* el nulo (src1 de MATH de una fuente) */
    else { serro(s, "lectura de un registro de arquitectura", o->nr, 0); return v; }
    switch (t) {
    case K_F: v.flt = 1; v.f = bf(bits); if (o->abs) v.f = fabsf(v.f); if (o->neg) v.f = -v.f; break;
    case K_D: v.i = (int32_t)bits; break;
    case K_UD: v.i = bits; break;
    case K_W: v.i = (int16_t)bits; break;
    case K_UW: v.i = (uint16_t)bits; break;
    default: serro(s, "tipo desconocido", t, 0);
    }
    if (t != K_F) { if (o->abs && v.i < 0) v.i = -v.i; if (o->neg) v.i = -v.i; }
    return v;
}
static void esc_op(sim_t *s, const opd_t *d, int i, val_t v, int sat)
{
    if (d->arq != A_GRF) return;
    int off = d->nr * 32 + d->sub + i * d->hs * tam_tipo(d->tipo);
    uint32_t bits;
    if (d->tipo == K_F) {
        float f = v.flt ? v.f : (float)v.i;
        if (sat) { if (!(f > 0)) f = 0; if (f > 1) f = 1; }
        bits = fb(f);
    } else {
        int64_t x = v.flt ? (int64_t)v.f : v.i;
        bits = (uint32_t)x;
    }
    esc_byte_off(s, off, tam_tipo(d->tipo), bits);
}
static float comof(val_t v) { return v.flt ? v.f : (float)v.i; }

/* Los canales en los que se ejecuta y el valor del predicado de cada canal. */
static int bandeira(const sim_t *s, int fl, int sub, int ch) { return (s->f[fl][sub] >> ch) & 1; }
static void por_bandeira(sim_t *s, int fl, int sub, int ch, int v)
{
    if (v) s->f[fl][sub] = (uint16_t)(s->f[fl][sub] | (1u << ch));
    else s->f[fl][sub] = (uint16_t)(s->f[fl][sub] & ~(1u << ch));
}

static int cumpre(int cm, double a, double b)
{
    switch (cm) {
    case 1: return a == b; case 2: return a != b; case 3: return a > b; case 4: return a >= b; case 5: return a < b; case 6: return a <= b;
    }
    return 0;
}

static void alu(sim_t *s, const di_t *x)
{
    for (int i = 0; i < x->exec && !s->erro[0]; i++) {
        int ch = x->grupo + i;
        int en = x->nomask ? 1 : (ch < 8 ? (s->E >> ch) & 1 : 0);
        if (!en) continue;
        int pr = 1;
        if (x->pred && x->op != 2) { pr = bandeira(s, x->flag, x->fsub, ch); if (x->pinv) pr = !pr; if (!pr) continue; }
        val_t a = ler_op(s, &x->a, i), b = x->nfont > 1 ? ler_op(s, &x->b, i) : (val_t){ 0, 0, 0 }, r = { 0, 0, 0 };
        int flt = a.flt || b.flt || x->d.tipo == K_F;
        if (x->op == 1) r = a;
        else if (x->op == 64 || x->op == 65) {
            if (flt) { r.flt = 1; r.f = x->op == 64 ? comof(a) + comof(b) : comof(a) * comof(b); }
            else r.i = x->op == 64 ? a.i + b.i : a.i * b.i;
        } else if (x->op == 5) { r.i = (int64_t)((uint32_t)a.i & (uint32_t)b.i); }
        else if (x->op == 67) { r.flt = 1; r.f = comof(a) - floorf(comof(a)); }
        else if (x->op == 69) { r.flt = 1; r.f = floorf(comof(a)); }
        else if (x->op == 71) { r.flt = 1; r.f = truncf(comof(a)); }
        else if (x->op == 2) {
            int sel;
            if (x->cmod) sel = flt ? cumpre(x->cmod, comof(a), comof(b)) : cumpre(x->cmod, (double)a.i, (double)b.i);
            else { sel = x->pred ? bandeira(s, x->flag, x->fsub, ch) : 1; if (x->pinv) sel = !sel; }
            r = sel ? a : b;
            if (flt) { r.flt = 1; r.f = comof(sel ? a : b); }
        } else if (x->op == 16) {
            int c = flt ? cumpre(x->cmod, comof(a), comof(b)) : cumpre(x->cmod, (double)a.i, (double)b.i);
            por_bandeira(s, x->flag, x->fsub, ch, c);
            if (x->d.arq == A_GRF) { r.i = c ? -1 : 0; esc_op(s, &x->d, i, r, 0); }
            continue;
        } else if (x->op == 56) {
            float u = comof(a), v = comof(b), o = 0;
            switch (x->math) {
            case 1: o = 1.0f / u; break; case 2: o = log2f(u); break; case 3: o = exp2f(u); break;
            case 5: o = 1.0f / sqrtf(u); break; case 6: o = sinf(u); break; case 7: o = cosf(u); break;
            case 10: o = powf(u, v); break;
            default: serro(s, "funcion de MATH desconocida", x->math, 0); return;
            }
            r.flt = 1; r.f = o;
        } else { serro(s, "operacion de ALU desconocida", x->op, 0); return; }
        if (x->cmod && x->op != 2 && x->op != 16 && x->op != 56) { serro(s, "modificador de condicion inesperado", x->op, x->cmod); return; }
        /* destino: GRF o la bandera (MOV de 16 bits a f<n>.<s>) */
        if (x->d.arq == A_ARF) {
            if (x->d.nr >= 0x30 && x->d.nr <= 0x31 && x->op == 1 && x->exec == 1) { s->f[x->d.nr - 0x30][x->d.sub / 2] = (uint16_t)r.i; continue; }
            if (x->d.nr == 0) continue;   /* nulo */
            serro(s, "destino de arquitectura no permitido", x->d.nr, x->op);
            return;
        }
        esc_op(s, &x->d, i, r, x->sat);
    }
}

/* ---- el muestreador, la URB y el destino */
static void enviar(sim_t *s, const di_t *x)
{
    s->envios++;
    uint32_t d = x->desc, mlen = (d >> 25) & 0xF, rlen = (d >> 20) & 0x1F, cab = (d >> 19) & 1;
    int base = x->a.nr;
    if (base + (int)mlen > 128) { serro(s, "mensaje fuera de los GRF", base, (int)mlen); return; }
    int vias = 0;
    for (int ch = 0; ch < 8; ch++) {
        int en = x->nomask ? 1 : (s->E >> ch) & 1;
        if (en && x->pred) { int p = bandeira(s, x->flag, x->fsub, ch); if (x->pinv) p = !p; en = p; }
        if (en) vias |= 1 << ch;
    }
    if (x->sfid == 2) {
        int bti = (int)(d & 0xFF), amost = (int)((d >> 8) & 0xF), tipo = (int)((d >> 12) & 0x1F), simd = (int)((d >> 17) & 3);
        if (simd != 1 || cab || rlen != 4) { serro(s, "mensaje del muestreador inesperado", simd, (int)rlen); return; }
        if (amost >= s->ri->namost || bti != (s->fs ? 1 + amost : amost)) { serro(s, "superficie o muestreador del programa", bti, amost); return; }
        if (tipo > 2 || (!s->fs && tipo != 2)) { serro(s, "tipo de mensaje del muestreador", tipo, s->fs); return; }
        int cubo = s->ri->amost_tipo[amost] == RI_TEX_CUBO, nc = cubo ? 3 : 2, k = 0;
        int esp = (tipo ? 1 : 0) + nc;
        if ((int)mlen != esp) { serro(s, "longitud del mensaje del muestreador", (int)mlen, esp); return; }
        float lod[8], c[3][8];
        for (int l = 0; l < 8; l++) lod[l] = 0;
        if (tipo) { for (int l = 0; l < 8; l++) lod[l] = gf(s, base, l); k = 1; }
        for (int q = 0; q < nc; q++) for (int l = 0; l < 8; l++) c[q][l] = gf(s, base + k + q, l);
        int op = tipo == 0 ? RI_TEX : tipo == 1 ? RI_TXB : RI_TXL;
        if (x->d.arq != A_GRF || x->d.nr + 4 > 128) { serro(s, "destino del muestreador", x->d.nr, 0); return; }
        for (int qd = 0; qd < 2; qd++) {
            float coord[4][4], out[4][4];
            for (int v = 0; v < 4; v++) {
                int l = 4 * qd + v;
                coord[0][v] = c[0][l]; coord[1][v] = c[1][l]; coord[2][v] = cubo ? c[2][l] : 0; coord[3][v] = lod[l];
            }
            int vv = (vias >> (4 * qd)) & 15;
            if (!vv) continue;
            s->amostrar(NULL, amost, cubo ? RI_TEX_CUBO : RI_TEX_2D, op, coord, vv, s->fs, out);
            for (int v = 0; v < 4; v++) if (vv & (1 << v)) for (int q = 0; q < 4; q++) pf(s, x->d.nr + q, 4 * qd + v, out[q][v]);
        }
        return;
    }
    if (x->sfid == 6) {
        if (s->fs || !cab || (d & 0xF) != 7 || rlen || mlen < 1 || (mlen - 1) % 4) { serro(s, "escritura de la URB inesperada", (int)(d & 0xF), (int)mlen); return; }
        int off = (int)((d >> 4) & 0x7FF), nr = ((int)mlen - 1) / 4;
        for (int r = 0; r < nr; r++) {
            int sl = off + r;
            if (sl >= 16) { serro(s, "ranura de la VUE fuera", sl, 0); return; }
            s->vue_esc[sl] = 1;
            for (int q = 0; q < 4; q++) for (int l = 0; l < 8; l++) if (vias & (1 << l)) s->vue[sl][q][l] = gf(s, base + 1 + 4 * r + q, l);
        }
        for (int l = 0; l < 8; l++) if ((vias & (1 << l)) && ler_byte_off(s, base * 32 + 4 * l, 4) != ler_byte_off(s, 32 + 4 * l, 4))
            { serro(s, "la cabecera de la URB no es la de g1", base, l); return; }
        return;
    }
    if (x->sfid == 5) {
        if (!s->fs || ((d >> 14) & 0xF) != 12 || ((d >> 8) & 7) != 4 || !((d >> 12) & 1) || (d & 0xFF) || cab || mlen != 4 || rlen)
            { serro(s, "RT write inesperado", (int)((d >> 14) & 0xF), (int)mlen); return; }
        for (int q = 0; q < 4; q++) for (int l = 0; l < 8; l++) if (vias & (1 << l)) s->cor[q][l] = gf(s, base + q, l);
        s->cor_vias = vias; s->cor_feito = 1;
        return;
    }
    serro(s, "SEND a una funcion no permitida", x->sfid, 0);
}

/* ---- control de flujo estructurado: la pila y la comprobación de los JIP/UIP */
static int laco_de_while(const sim_t *s, const di_t *dec, int i) { (void)s; return i + dec[i].jip / 16; }

/* el fin del bloque desde i, como brw_find_next_block_end */
static int fim_bloco(const sim_t *s, const di_t *dec, int i)
{
    int prof = 0;
    for (int k = i + 1; k < s->n; k++) {
        int o = dec[k].op;
        if (o == 34) prof++;
        else if (o == 37) { if (!prof) return k; prof--; }
        else if (o == 39) { if (laco_de_while(s, dec, k) > i) continue; if (!prof) return k; }
        else if (o == 36) { if (!prof) return k; }
    }
    return -1;
}
static int fim_laco(const sim_t *s, const di_t *dec, int i)
{
    for (int k = i + 1; k < s->n; k++) if (dec[k].op == 39 && laco_de_while(s, dec, k) <= i) return k;
    return -1;
}
/* para cada IF: su ELSE (o -1) y su ENDIF */
static int casar_if(const sim_t *s, const di_t *dec, int i, int *els)
{
    int prof = 0;
    *els = -1;
    for (int k = i + 1; k < s->n; k++) {
        int o = dec[k].op;
        if (o == 34) prof++;
        else if (o == 36 && !prof) *els = k;
        else if (o == 37) { if (!prof) return k; prof--; }
    }
    return -1;
}

static void tirar_vias(sim_t *s, int vias)
{
    /* BREAK/CONT: las vías dejan el bucle: fuera de las máscaras guardadas de los IF de dentro */
    for (int k = s->np - 1; k >= 0; k--) {
        if (s->pil[k].tipo == 1) break;
        s->pil[k].e_outer &= ~vias; s->pil[k].e_else &= ~vias;
    }
}

static int rodar(sim_t *s, int E0)
{
    static di_t dec[I4V4_MAX_INST];
    char m[96];
    for (int i = 0; i < s->n; i++) if (!decodificar(s->p + 4 * i, s->gen, &dec[i], m, sizeof m)) { serro(s, m, i, 0); return 0; }
    /* las comprobaciones de los saltos (lo que hacen brw_set_uip_jip y patch_IF_ELSE) */
    for (int i = 0; i < s->n; i++) {
        di_t *x = &dec[i];
        if (!e_salto(x->op)) continue;
        if (x->jip % 16 || x->uip % 16) { serro(s, "salto sin alinear", i, x->jip); return 0; }
        if (x->exec != 8) { serro(s, "salto que no es de 8 canales", i, x->exec); return 0; }
        if (x->op == 34) {
            int els, endif = casar_if(s, dec, i, &els);
            if (endif < 0) { serro(s, "IF sin ENDIF", i, 0); return 0; }
            int jip = els >= 0 ? els + 1 : endif;
            if (i + x->jip / 16 != jip || i + x->uip / 16 != endif || !x->pred) { serro(s, "JIP/UIP del IF", i, x->jip); return 0; }
            if (els >= 0) {
                di_t *e = &dec[els];
                int nop = s->gen < 12;
                if (nop && (dec[endif - 1].op != 126 || !e->brc)) { serro(s, "ELSE de Gen9 sin el NOP y branch_ctrl (Wa_220160235)", els, 0); return 0; }
                if (els + e->jip / 16 != endif - nop || els + e->uip / 16 != endif) { serro(s, "JIP/UIP del ELSE", els, e->jip); return 0; }
            }
        } else if (x->op == 37) {
            int b = fim_bloco(s, dec, i);
            if (x->jip != (b < 0 ? 16 : 16 * (b - i))) { serro(s, "JIP del ENDIF", i, x->jip); return 0; }
        } else if (x->op == 39) {
            if (x->jip >= 0) { serro(s, "WHILE que no salta hacia atras", i, x->jip); return 0; }
        } else if (x->op == 40 || x->op == 41) {
            int b = fim_bloco(s, dec, i), l = fim_laco(s, dec, i);
            if (b < 0 || l < 0 || x->jip != 16 * (b - i) || x->uip != 16 * (l - i)) { serro(s, "JIP/UIP del BREAK/CONT", i, x->jip); return 0; }
            if (x->op == 41 && x->d.nr != 0x40) { serro(s, "CONT sin ip de destino", i, 0); return 0; }
        }
    }
    s->E = E0;
    int ip = 0;
    while (ip >= 0 && ip < s->n && !s->erro[0] && !s->fim) {
        if (++s->passos > 4000000) { serro(s, "demasiados pasos (bucle sin fin?)", ip, 0); return 0; }
        di_t *x = &dec[ip];
        /* entrar en un bucle: la primera instrucción de algún WHILE de más abajo */
        for (int k = ip + 1; k < s->n; k++)
            if (dec[k].op == 39 && laco_de_while(s, dec, k) == ip) {
                if (s->voltando == ip) { s->voltando = -1; break; }
                if (s->np >= 64) { serro(s, "pila llena", ip, 0); return 0; }
                s->pil[s->np++] = (ent_t){ 1, s->E, 0, 0, ip, k, 0, 0 };
                break;
            }
        if (getenv("SGL2_INTEL_TRAZA") && s->fs) {
            fprintf(stderr, "%4d op %3d E %02x f0 %04x f1 %04x pred %d d %d.%d", ip, x->op, s->E, s->f[0][0], s->f[1][0], x->pred, x->d.nr, x->d.sub);
            if (x->d.arq == A_GRF && x->d.nr < 128) for (int l = 0; l < 8; l++) fprintf(stderr, " %g", gf(s, x->d.nr, l));
            fprintf(stderr, "\n");
        }
        int prox = ip + 1;
        int vp = 0;   /* vías del predicado (para IF/BREAK/CONT) */
        if (e_salto(x->op)) {
            for (int ch = 0; ch < 8; ch++) if ((s->E >> ch) & 1) {
                int p = x->pred ? bandeira(s, x->flag, x->fsub, ch) : 1;
                if (x->pinv) p = !p;
                if (p) vp |= 1 << ch;
            }
        }
        switch (x->op) {
        case 126: case OP_SYNC: break;
        case 34: {
            if (s->np >= 64) { serro(s, "pila llena", ip, 0); return 0; }
            int els, endif = casar_if(s, dec, ip, &els);
            s->pil[s->np++] = (ent_t){ 0, s->E, s->E & ~vp, 0, ip, endif, 0, 0 };
            s->E = vp;
            if (!s->E) {
                prox = ip + x->jip / 16;
                if (els >= 0) { s->E = s->pil[s->np - 1].e_else; s->pil[s->np - 1].em_else = 1; }
            }
            break;
        }
        case 36: {
            if (!s->np || s->pil[s->np - 1].tipo != 0) { serro(s, "ELSE sin IF", ip, 0); return 0; }
            ent_t *e = &s->pil[s->np - 1];
            e->em_else = 1;
            s->E = e->e_else;
            if (!s->E) prox = ip + x->jip / 16;
            break;
        }
        case 37: {
            if (!s->np || s->pil[s->np - 1].tipo != 0) { serro(s, "ENDIF sin IF", ip, 0); return 0; }
            s->E = s->pil[--s->np].e_outer;
            if (!s->E) { int b = ip + x->jip / 16; if (b != ip + 1) prox = b; }
            break;
        }
        case 40: case 41: {
            int k = s->np - 1;
            while (k >= 0 && s->pil[k].tipo != 1) k--;
            if (k < 0) { serro(s, "BREAK fuera de un bucle", ip, 0); return 0; }
            if (x->op == 40) s->pil[k].brk |= vp; else s->pil[k].cont |= vp;
            tirar_vias(s, vp);
            s->E &= ~vp;
            if (!s->E) prox = ip + x->jip / 16;
            break;
        }
        case 39: {
            if (!s->np || s->pil[s->np - 1].tipo != 1) { serro(s, "WHILE sin bucle", ip, 0); return 0; }
            ent_t *l = &s->pil[s->np - 1];
            int E = s->E | l->cont;
            l->cont = 0;
            if (E) { s->E = E; prox = ip + x->jip / 16; s->voltando = prox; }
            else { s->E = l->e_outer; s->np--; }
            break;
        }
        case 49: case 50:
            enviar(s, x);
            if (x->eot) s->fim = 1;
            break;
        default:
            if (x->op == 56) s->maths++;
            alu(s, x);
            break;
        }
        /* saltos hacia un bloque: al llegar con la máscara vacía a un ENDIF/ELSE/WHILE se ejecuta (prox apunta a él) */
        ip = prox;
    }
    if (!s->fim && !s->erro[0]) serro(s, "el programa acaba sin EOT", ip, 0);
    return !s->erro[0];
}

/* ---------------------------------------------------------------- la textura de prueba (la de r600_sim) */
static void cubo_face(float x, float y, float z, float *sc, float *tc, float *ma, int *face)
{
    float ax = fabsf(x), ay = fabsf(y), az = fabsf(z);
    if (ax >= ay && ax >= az) { *ma = x; *face = x >= 0 ? 0 : 1; *sc = x >= 0 ? -z : z; *tc = -y; }
    else if (ay >= az) { *ma = y; *face = y >= 0 ? 2 : 3; *sc = x; *tc = y >= 0 ? z : -z; }
    else { *ma = z; *face = z >= 0 ? 4 : 5; *sc = z >= 0 ? x : -x; *tc = -y; }
}
static void face_de(const float d[3], int *f, float *s, float *t)
{
    float sc, tc, ma;
    cubo_face(d[0], d[1], d[2], &sc, &tc, &ma, f);
    if (!(fabsf(ma) > 1e-30f)) { *f = 0; *s = *t = 0.5f; return; }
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
static uint32_t semente = 0x518u;
static float azar(float a, float b) { semente = semente * 1103515245u + 12345u; return a + (b - a) * (float)((semente >> 8) & 0xFFFF) / 65535.0f; }

static int perto(float a, float b)
{
    if (a != a) return 1;
    if (isinf(a) || isinf(b)) return a == b || (fabsf(a) > 1e6f && fabsf(b) > 1e6f && (a > 0) == (b > 0));
    float m = fmaxf(1.0f, fmaxf(fabsf(a), fabsf(b)));
    return fabsf(a - b) <= 2e-3f * m;
}

#define PROVAS 48
typedef struct { float ent[RI_MAX_ENT][4][8]; float uni[256][4]; } entradas_t;

static void uniformes(entradas_t *e, const ri_prog_t *p, int prova)
{
    for (int u = 0; u < p->nuni; u++) for (int c = 0; c < 4; c++) e->uni[u][c] = (prova & 3) == 2 ? floorf(azar(0, 3.99f)) : (prova & 3) == 3 ? floorf(azar(1, 2.99f)) : azar(-2, 2);
}

/* La CPU con unas entradas, en dos cuadrados (vías 0-3 y 4-7); «sai» = sus salidas y devuelve las vías vivas. */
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

static void lixo(sim_t *s)
{
    for (int i = 0; i < 128 * 8; i++) { uint32_t v = 0x7FC0DEADu; memcpy(&s->g[4 * i], &v, 4); }
    s->f[0][0] = 0x5A5A; s->f[0][1] = 0xA5A5; s->f[1][0] = 0x3C3C; s->f[1][1] = 0xC3C3;
}

static void por_uniformes(sim_t *s, const i4v4_cab_t *cab, const ri_prog_t *p, const entradas_t *E)
{
    for (int u = 0; u < p->nuni; u++) for (int c = 0; c < 4; c++) pf(s, (int)cab->grf_ent + u / 2, (u & 1) * 4 + c, E->uni[u][c]);
}

static int comparar_vs(const ri_prog_t *p, const int *gen, const uint8_t *blob, int g, char *det, int nd)
{
    const i4v4_cab_t *cab = (const i4v4_cab_t *)(const void *)blob;
    int descartadas = 0;
    for (int prova = 0; prova < PROVAS; prova++) {
        static entradas_t E;
        static sim_t S;
        memset(&S, 0, sizeof S);
        lixo(&S);
        S.gen = g; S.fs = 0; S.cab = cab; S.p = (const uint32_t *)(const void *)(blob + sizeof *cab); S.n = (int)cab->ninst;
        S.ri = p; S.amostrar = amostrar_prova; S.voltando = -1;
        for (int r = 0; r < p->nent; r++) {
            int comps = 1 + (prova + r) % 4;
            for (int c = 0; c < 4; c++) for (int l = 0; l < 8; l++) {
                float x = c < comps ? azar(-2, 2) : c == 3 ? 1.0f : 0.0f;
                E.ent[r][c][l] = x;
                pf(&S, 2 + (int)cab->npush + 4 * r + c, l, x);   /* lo que deja el VF (los que faltan, 0 0 0 1) */
            }
        }
        uniformes(&E, p, prova);
        por_uniformes(&S, cab, p, &E);
        for (int l = 0; l < 8; l++) esc_byte_off(&S, 32 + 4 * l, 4, 0x1000u + (uint32_t)l);   /* g1: los asideros de la URB */
        float sai[RI_MAX_SAI][4][8];
        if (cpu_rodar(p, &E, sai) < 0) return -1;
        if (ri_exec_fora_array) { descartadas++; continue; }   /* un índice fuera de su array: GLSL no lo define */
        rodar(&S, 0xFF);
        if (S.erro[0]) { snprintf(det, (size_t)nd, "simulador: %s", S.erro); return 1; }
        int mal = 0;
        for (int r = 0; r < p->nsai && !mal; r++) {
            int sl = -1;
            if (p->sai[r].sem == RI_SEM_POSICAO) sl = 1;
            else if (p->sai[r].sem == RI_SEM_GENERICO && gen[r] >= 0) sl = 2 + gen[r];
            if (sl < 0) continue;
            if (!S.vue_esc[sl]) { snprintf(det, (size_t)nd, "ranura %d de la VUE sin escribir", sl); return 1; }
            for (int c = 0; c < 4 && !mal; c++) for (int l = 0; l < 8; l++)
                if (!perto(sai[r][c][l], S.vue[sl][c][l])) {
                    snprintf(det, (size_t)nd, "prueba %d salida %d.%c via %d: CPU %g GPU %g", prova, r, "xyzw"[c], l, sai[r][c][l], S.vue[sl][c][l]);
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

static int comparar_fs(const ri_prog_t *p, const int *gen, const uint8_t *blob, int g, char *det, int nd)
{
    const i4v4_cab_t *cab = (const i4v4_cab_t *)(const void *)blob;
    int descartadas = 0, cor_r = -1;
    for (int r = 0; r < p->nsai; r++) if (p->sai[r].sem == RI_SEM_COR) cor_r = r;
    int setup = (int)cab->grf_ent + (int)cab->npush;
    for (int prova = 0; prova < PROVAS; prova++) {
        static entradas_t E;
        static sim_t S;
        memset(&S, 0, sizeof S);
        lixo(&S);
        S.gen = g; S.fs = 1; S.cab = cab; S.p = (const uint32_t *)(const void *)(blob + sizeof *cab); S.n = (int)cab->ninst;
        S.ri = p; S.amostrar = amostrar_prova; S.voltando = -1;
        int frente = prova & 1;
        /* la carga del sombreador de píxeles: g0 (cara en Gen9), g1 (subtramos, cara en Gen12, máscara de píxeles), g2-g3
         * baricéntricas, g4-g5 profundidad y w de origen */
        int sx[2], sy[2];
        for (int q = 0; q < 2; q++) { sx[q] = 2 * (int)azar(0, 150); sy[q] = 2 * (int)azar(0, 100); }
        float b1[8], b2[8], z = azar(0, 1), wv = azar(0.5f, 2.0f);
        for (int l = 0; l < 8; l++) { b1[l] = azar(0, 1); b2[l] = azar(0, 1); pf(&S, 2, l, b1[l]); pf(&S, 3, l, b2[l]); pf(&S, 4, l, z); pf(&S, 5, l, wv); }
        uint32_t g0 = ler_byte_off(&S, 0, 4) & ~0x8000u, g1_1 = ler_byte_off(&S, 36, 4) & ~0x8000u;
        if (g < 12) esc_byte_off(&S, 0, 4, g0 | (frente ? 0 : 0x8000u));
        else esc_byte_off(&S, 36, 4, g1_1 | (frente ? 0 : 0x8000u));   /* g1.1 (dword 1) como W */
        for (int q = 0; q < 2; q++) { esc_byte_off(&S, 32 + 8 + 4 * q, 2, (uint32_t)sx[q]); esc_byte_off(&S, 32 + 10 + 4 * q, 2, (uint32_t)sy[q]); }
        int masc = 0xFF;
        if (prova % 5 == 4) masc = 0x7B;   /* píxeles sin cubrir (ayudantes): no se escriben ni cuentan */
        esc_byte_off(&S, 32 + 28, 2, (uint32_t)masc);
        for (int r = 0; r < p->nent; r++) {
            int sem = p->ent[r].sem, k = sem == RI_SEM_GENERICO ? gen[r] : -1;
            for (int c = 0; c < 4; c++) {
                float d1 = azar(-2, 2), d2 = azar(-2, 2), v0 = azar(-2, 2);
                if (k >= 0) {
                    int rr = setup + 2 * k + c / 2, ss = (c & 1) * 4;
                    pf(&S, rr, ss + 0, d1); pf(&S, rr, ss + 1, d2); pf(&S, rr, ss + 3, v0);
                }
                for (int l = 0; l < 8; l++) {
                    float x;
                    if (sem == RI_SEM_POSICAO) x = c == 0 ? (float)(sx[l / 4] + (l & 1)) + 0.5f : c == 1 ? (float)(sy[l / 4] + ((l >> 1) & 1)) + 0.5f : c == 2 ? z : 1.0f / wv;
                    else if (sem == RI_SEM_FACE) x = c == 0 ? (frente ? 1.0f : 0.0f) : 0.0f;
                    else if (k >= 0) { float t1 = b1[l] * d1; t1 = t1 + v0; float t2 = b2[l] * d2; x = t1 + t2; }
                    else x = 0;
                    E.ent[r][c][l] = x;
                }
            }
        }
        uniformes(&E, p, prova);
        por_uniformes(&S, cab, p, &E);
        float sai[RI_MAX_SAI][4][8];
        int vivo = cpu_rodar(p, &E, sai);
        if (vivo < 0) return -1;
        if (ri_exec_fora_array) { descartadas++; continue; }   /* un índice fuera de su array: GLSL no lo define */
        rodar(&S, 0xFF);
        if (S.erro[0]) { snprintf(det, (size_t)nd, "simulador: %s", S.erro); return 1; }
        if (!S.cor_feito) { snprintf(det, (size_t)nd, "sin RT write"); return 1; }
        int vivo_gpu = S.cor_vias, mal = 0;
        int esp = vivo & (p->usa_kill ? masc : 0xFF);
        if (vivo_gpu != esp) { snprintf(det, (size_t)nd, "prueba %d: vias escritas CPU %x GPU %x", prova, esp, vivo_gpu); mal = 1; }
        if (!mal && cor_r >= 0)
            for (int c = 0; c < 4 && !mal; c++) for (int l = 0; l < 8; l++)
                if ((esp & (1 << l)) && !perto(sai[cor_r][c][l], S.cor[c][l])) {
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
            if (cor_r >= 0) for (int c = 0; c < 4; c++) for (int l = 0; l < 8; l++) if ((esp & (1 << l)) && !perto(sai[cor_r][c][l], s2[cor_r][c][l])) inst = 1;
            if (inst) { descartadas++; continue; }
            return 1;
        }
    }
    if (PROVAS - descartadas < 12) { snprintf(det, (size_t)nd, "%d pruebas descartadas de %d", descartadas, PROVAS); return 2; }
    return 0;
}

static void volcar(FILE *f, const ri_prog_t *p)
{
    if (!getenv("SGL2_INTEL_RI")) return;
    static char t[65536];
    ri_texto(p, t, sizeof t);
    fputs("# ", f);
    for (char *c = t; *c; c++) { fputc(*c, f); if (*c == '\n' && c[1]) fputs("# ", f); }
}

/* Lo que llama sgl2_gpu.c al enlazar (símbolo débil): traduce el programa para Gen9 y Gen12 y compara cada etapa con la
 * CPU. */
void sgl_intel_sim_programa(s2_prog_t *p, const char *fn)
{
    FILE *f = fopen(fn, "a");
    if (!f) return;
    int gen_vs[RI_MAX_ENT], gen_fs[RI_MAX_ENT];
    for (int i = 0; i < RI_MAX_ENT; i++) gen_vs[i] = gen_fs[i] = -1;
    for (int k = 0; k < p->nvary; k++) { int r = p->vary_ent[k]; gen_fs[r] = k; if (p->mapa_vary[r] >= 0) gen_vs[p->mapa_vary[r]] = k; }
    static const struct { int g; const char *nome; } gens[2] = { { 9, "gen9" }, { 12, "gen12" } };
    for (int k = 0; k < 2; k++) {
        static uint8_t bv[80000], bfr[80000];
        char erro[96] = "", det[200] = "", mot[96] = "";
        int nv = sgl_intel_gerar(p->pv, gen_vs, (unsigned)gens[k].g, bv, sizeof bv, erro, sizeof erro);
        sgl_intel_est_t ev, ef;
        sgl_intel_estatisticas(&ev);
        int nf = nv >= 0 ? sgl_intel_gerar(p->pf, gen_fs, (unsigned)gens[k].g, bfr, sizeof bfr, erro, sizeof erro) : -1;
        sgl_intel_estatisticas(&ef);
        if (nv < 0 || nf < 0) { fprintf(f, "CPU %s %s\n", gens[k].nome, erro); if (k == 0) volcar(f, nv < 0 ? p->pv : p->pf); continue; }
        if (!i4v4_validar(bv, (unsigned)nv, 0, gens[k].g, mot, sizeof mot)) { fprintf(f, "DIF %s vs rechazado por el kernel: %s\n", gens[k].nome, mot); volcar(f, p->pv); continue; }
        if (!i4v4_validar(bfr, (unsigned)nf, 1, gens[k].g, mot, sizeof mot)) { fprintf(f, "DIF %s fs rechazado por el kernel: %s\n", gens[k].nome, mot); volcar(f, p->pf); continue; }
        int rv = comparar_vs(p->pv, gen_vs, bv, gens[k].g, det, sizeof det);
        if (rv) { fprintf(f, "%s %s vs %s\n", rv == 2 ? "DESC" : "DIF", gens[k].nome, det); volcar(f, p->pv); continue; }
        int rf = comparar_fs(p->pf, gen_fs, bfr, gens[k].g, det, sizeof det);
        if (rf) { fprintf(f, "%s %s fs %s\n", rf == 2 ? "DESC" : "DIF", gens[k].nome, det); volcar(f, p->pf); continue; }
        fprintf(f, "OK %s vs %d inst %d grf %d envios; fs %d inst %d grf %d envios %d saltos %d cadenas\n", gens[k].nome, ev.inst, ev.temps_grf,
                ev.envios, ef.inst, ef.temps_grf, ef.envios, ef.saltos, ef.cadeias);
    }
    fclose(f);
}
