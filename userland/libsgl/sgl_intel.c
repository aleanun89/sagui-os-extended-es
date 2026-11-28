// SPDX-License-Identifier: GPL-3.0-only
/* sgl_intel.c - la RI de SaguiGL 2.0 (D475) a la ISA de las EU de Intel Gen9 y Gen12: fase 4, D518.
 *
 * Lo que sale es el formato de kernel/inc/intel_v4.h (cabecera + instrucciones de 128 bits sin compactar); el driver
 * (gpu3d_intel9_v4.inc) lo comprueba entero (i4v4_validar) y lo copia a la memoria de instrucciones. Diseño, a propósito
 * sencillo (primero que funcione en la máquina; SIMD16 y el reparto fino, después):
 *
 *  - SIMD8 y escalarizado por componente: cada componente de un registro de la RI es un GRF de 8 floats (8 píxeles, dos
 *    cuadrados de 2x2, u 8 vértices). El swizzle elige el GRF y la máscara qué componentes se escriben.
 *  - Bajadas: MAD = MUL + ADD y DPn = MUL/ADD en el orden de la CPU (los mismos bits), SLT/SGE/SEQ/SNE = CMP + MOV 0 +
 *    MOV 1 predicado, CMP de la RI = CMP + SEL predicado, MIN/MAX = SEL.l / SEL.ge, FLR/FRC/TRUNC = RNDD/FRC/RNDZ, las
 *    escalares por MATH, las derivadas con regiones dentro del cuadrado (DDX <2;2,0>; DDY dos ADD de 4 canales <0;2,1>,
 *    como Mesa en Gen11+). Si el destino es también una fuente que se lee después, se calcula en registros de paso.
 *  - Registros: un GRF por componente de temporal, con intervalos de vida (lo que se toca dentro de un bucle vive el bucle
 *    entero) y reparto voraz; los arrays con índice dinámico y los contadores de los bucles, fijos. Las salidas, en sus
 *    registros de mensaje (VUE en mensajes URB de dos ranuras; color en g120-g123).
 *  - Uniformes por constantes empujadas (escalares <0;1,0>); índices por a0 (un float) como cadenas de CMP + MOV
 *    predicado sobre el fichero entero (con la misma sujeción a los bordes que la CPU).
 *  - Control de flujo de la EU (IF/ELSE/ENDIF/WHILE/BREAK/CONT) con JIP/UIP como brw_set_uip_jip de Mesa; cada bucle con
 *    un contador que lo corta a las 16384 vueltas; discard con la máscara de vivos en f1.0 (como Mesa).
 *  - Gen12: @1 en cada instrucción en orden; cada SEND con su testigo y un sync.nop $t.dst detrás; MATH con el testigo 15.
 * Valores, campos y reglas: Mesa 23.1.9 (MIT): brw_inst.h, brw_eu_emit.c, brw_eu.c, brw_eu_defines.h, brw_reg_type.c,
 * brw_fs_visitor.cpp, brw_fs.cpp, brw_fs_nir.cpp, brw_lower_logical_sends.cpp, brw_fs_scoreboard.cpp; solo valores y
 * reglas, el código es propio (docs/terceros.md, D518). */
#include "sgl_intel.h"
#include "sgl_ri_plano.h"   /* ri_lin_nfontes, ri_lin_le */
#include "sgl2_base.h"

/* ---------------------------------------------------------------- instrucciones lógicas */
enum { R_NULO = 0, R_GRF, R_IMM, R_FLAG, R_IP };
enum { T_F = 0, T_D, T_UD, T_W, T_UW, T_V };
enum {
    O_MOV = 1, O_SEL, O_AND, O_CMP, O_ADD, O_MUL, O_FRC, O_RNDD, O_RNDZ, O_MATH,
    O_IF, O_ELSE, O_ENDIF, O_WHILE, O_BREAK, O_CONT, O_NOP, O_SEND, O_SENDC, O_SYNC
};
#define C_Z  1
#define C_NZ 2
#define C_G  3
#define C_GE 4
#define C_L  5
#define C_LE 6
#define M_INV 1
#define M_LOG 2
#define M_EXP 3
#define M_RSQ 5
#define M_SIN 6
#define M_COS 7
#define M_POW 10
#define SFID_SAMPLER 2
#define SFID_RENDER  5
#define SFID_URB     6

typedef struct { uint8_t arq, tipo, nr, sub, vs, w, hs, neg, abs; uint32_t imm; } eop_t;
typedef struct {
    uint8_t op, exec, grupo, pred, pinv, flag, fsub, cmod, sat, nomask, math, eot, sfid, swsb;
    eop_t d, a, b;
    uint32_t desc;
    int jip, uip;                 /* control de flujo: en bytes (los pone resolver_saltos) */
    int alvo;                     /* WHILE: índice de la primera instrucción del bucle */
} lins_t;

#define MAX_LINS  I4V4_MAX_INST
#define N_SC      12             /* registros de paso */
#define MAX_LACO  8
#define LIM_VOLTAS 0x46800000u   /* 16384.0f: vueltas de un bucle en una entrada */

typedef struct {
    const ri_prog_t *p;
    const int *gen;
    int g;                        /* 9 o 12 */
    int fs;
    lins_t L[MAX_LINS]; int n;
    int erro; char motivo[96];
    /* registros */
    int npush, grf_ent, base_atr, base_set, nvary;
    int16_t *treg;                /* [ntemp * 4]: GRF del componente (-1: nunca se usa) */
    int16_t ereg[RI_MAX_ENT][4];  /* GRF de cada componente de entrada (-1: 0.0) */
    int16_t sreg[RI_MAX_SAI][4];  /* GRF de cada componente de salida */
    int sc0;                      /* primer registro de paso */
    int a0;                       /* GRF de a0 (float) */
    int cnt[MAX_LACO]; int nlaco, prof_laco;
    int lixo;
    int nslots, nmsg, msg0;       /* vértices: ranuras de la VUE, mensajes y su primer GRF */
    int grf_max;
    int testigo;
    int pilha_if[64], tem_else[64], nif;
    int laco_ini[MAX_LACO];
    int usa_zw, usa_face, usa_coord;
    sgl_intel_est_t est;
} tr_t;

static sgl_intel_est_t ult_est;
void sgl_intel_estatisticas(sgl_intel_est_t *e) { *e = ult_est; }

static void falha(tr_t *t, const char *m)
{
    if (t->erro) return;
    t->erro = 1;
    copia_texto(t->motivo, m, sizeof t->motivo);
}

static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static float bitsf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }

static eop_t o_vec(int nr) { eop_t o = { R_GRF, T_F, (uint8_t)nr, 0, 8, 8, 1, 0, 0, 0 }; return o; }
static eop_t o_esc(int nr, int sub, int tipo) { eop_t o = { R_GRF, (uint8_t)tipo, (uint8_t)nr, (uint8_t)sub, 0, 1, 0, 0, 0, 0 }; return o; }
static eop_t o_imm(uint32_t bits) { eop_t o = { R_IMM, T_F, 0, 0, 0, 1, 0, 0, 0, bits }; return o; }
static eop_t o_immt(uint32_t bits, int tipo) { eop_t o = o_imm(bits); o.tipo = (uint8_t)tipo; return o; }
static eop_t o_nulo(int tipo) { eop_t o = { R_NULO, (uint8_t)tipo, 0, 0, 8, 8, 1, 0, 0, 0 }; return o; }
static eop_t o_reg(int nr, int tipo, int sub, int vs, int w, int hs)
{
    eop_t o = { R_GRF, (uint8_t)tipo, (uint8_t)nr, (uint8_t)sub, (uint8_t)vs, (uint8_t)w, (uint8_t)hs, 0, 0, 0 };
    return o;
}
static eop_t o_tipo(eop_t o, int tipo) { o.tipo = (uint8_t)tipo; return o; }
static int e_imm(const eop_t *o) { return o->arq == R_IMM; }
static int mesmo_reg(const eop_t *a, const eop_t *b) { return a->arq == R_GRF && b->arq == R_GRF && a->nr == b->nr; }

static lins_t *nova(tr_t *t, int op)
{
    if (t->n >= (int)MAX_LINS) { falha(t, "programa demasiado largo para la GPU"); static lins_t lx; memset(&lx, 0, sizeof lx); return &lx; }
    lins_t *x = &t->L[t->n++];
    memset(x, 0, sizeof *x);
    x->op = (uint8_t)op; x->exec = 8;
    x->d = o_nulo(T_F); x->a = o_nulo(T_F); x->b = o_nulo(T_F);
    return x;
}

static void alu(tr_t *t, int op, int sat, eop_t d, eop_t a, eop_t b)
{
    lins_t *x = nova(t, op);
    x->sat = (uint8_t)sat; x->d = d; x->a = a; x->b = b;
}
static void mov(tr_t *t, int sat, eop_t d, eop_t a) { alu(t, O_MOV, sat, d, a, o_nulo(T_F)); }
/* (+f0.0) / (-f0.0) en la última */
static void predicar(tr_t *t, int inv) { lins_t *x = &t->L[t->n - 1]; x->pred = 1; x->pinv = (uint8_t)inv; }
static void cmp(tr_t *t, int cmod, eop_t a, eop_t b)
{
    lins_t *x = nova(t, O_CMP);
    x->cmod = (uint8_t)cmod; x->d = o_nulo(T_F); x->a = a; x->b = b;
}
static void math(tr_t *t, int f, eop_t d, eop_t a, eop_t b)
{
    lins_t *x = nova(t, O_MATH);
    x->math = (uint8_t)f; x->d = d; x->a = a; x->b = b;
    t->est.maths++;
}

/* ---------------------------------------------------------------- codificación */
static void bits(uint32_t *w, unsigned hi, unsigned lo, uint32_t v)
{
    for (unsigned b = lo; b <= hi; b++) {
        uint32_t m = 1u << (b & 31u);
        if ((v >> (b - lo)) & 1u) w[b >> 5] |= m;
        else w[b >> 5] &= ~m;
    }
}

/* opcode_descs de brw_eu.c */
static uint32_t opcode(int op, int g)
{
    int g12 = g >= 12;
    switch (op) {
    case O_MOV: return g12 ? 97u : 1u;
    case O_SEL: return g12 ? 98u : 2u;
    case O_AND: return g12 ? 101u : 5u;
    case O_CMP: return g12 ? 112u : 16u;
    case O_ADD: return 64u;
    case O_MUL: return 65u;
    case O_FRC: return 67u;
    case O_RNDD: return 69u;
    case O_RNDZ: return 71u;
    case O_MATH: return 56u;
    case O_IF: return 34u;
    case O_ELSE: return 36u;
    case O_ENDIF: return 37u;
    case O_WHILE: return 39u;
    case O_BREAK: return 40u;
    case O_CONT: return 41u;
    case O_NOP: return g12 ? 96u : 126u;
    case O_SEND: return 49u;
    case O_SENDC: return 50u;
    case O_SYNC: return 1u;
    }
    return 0;
}

/* brw_reg_type.c: gfx8_hw_type y gfx12_hw_type (registro e inmediato) */
static uint32_t tipo_hw(int tipo, int imm, int g)
{
    if (g >= 12) {
        switch (tipo) {
        case T_F: return 0xAu; case T_D: return 6u; case T_UD: return 2u; case T_W: return 5u; case T_UW: return 1u;
        case T_V: return 4u;
        }
        return 0;
    }
    switch (tipo) {
    case T_F: return 7u; case T_D: return 1u; case T_UD: return 0u; case T_W: return 3u; case T_UW: return 2u;
    case T_V: return imm ? 6u : 0u;
    }
    return 0;
}
static uint32_t cod_vs(int v) { return v == 0 ? 0u : v == 1 ? 1u : v == 2 ? 2u : v == 4 ? 3u : v == 8 ? 4u : 5u; }
static uint32_t cod_w(int v)  { return v == 1 ? 0u : v == 2 ? 1u : v == 4 ? 2u : v == 8 ? 3u : 4u; }
static uint32_t cod_hs(int v) { return v == 0 ? 0u : v == 1 ? 1u : v == 2 ? 2u : 3u; }
static uint32_t cod_exec(int e) { return e == 1 ? 0u : e == 2 ? 1u : e == 4 ? 2u : e == 8 ? 3u : 4u; }
static uint32_t arq_nr(const eop_t *o) { return o->arq == R_FLAG ? 0x30u + o->nr : o->arq == R_IP ? 0x40u : o->nr; }
static int fontes(int op) { return op == O_SEL || op == O_AND || op == O_CMP || op == O_ADD || op == O_MUL ? 2 : op == O_MATH ? 2 : 1; }
static int e_salto(int op) { return op == O_IF || op == O_ELSE || op == O_ENDIF || op == O_WHILE || op == O_BREAK || op == O_CONT; }

static void cod_gen8(const lins_t *x, uint32_t *w)
{
    const int g = 9;
    w[0] = w[1] = w[2] = w[3] = 0;
    bits(w, 6, 0, opcode(x->op, g));
    if (x->op == O_NOP) return;
    bits(w, 13, 12, (uint32_t)(x->grupo / 8)); bits(w, 11, 11, (uint32_t)((x->grupo / 4) & 1));
    bits(w, 19, 16, x->pred); bits(w, 20, 20, x->pinv);
    bits(w, 23, 21, cod_exec(x->exec));
    bits(w, 27, 24, x->op == O_MATH ? x->math : x->cmod);
    if (x->sat) bits(w, 31, 31, 1);
    bits(w, 32, 32, x->fsub); bits(w, 33, 33, x->flag);
    if (x->nomask) bits(w, 34, 34, 1);
    if (x->op == O_SEND || x->op == O_SENDC) {
        /* brw_set_desc_ex con el descriptor inmediato en src1 (como i9eu_send, probado en v1-v3) */
        bits(w, 27, 24, x->sfid);
        bits(w, 36, 35, x->d.arq == R_GRF ? 1u : 0u); bits(w, 40, 37, tipo_hw(T_UW, 0, g));
        bits(w, 60, 53, x->d.nr); bits(w, 62, 61, 1);
        bits(w, 42, 41, 1); bits(w, 46, 43, tipo_hw(x->sfid == SFID_RENDER ? T_F : T_UD, 0, g));
        bits(w, 76, 69, x->a.nr);
        bits(w, 90, 89, 3); bits(w, 94, 91, tipo_hw(T_UD, 1, g));
        w[3] = (x->desc & 0x7FFFFFFFu) | (x->eot ? 0x80000000u : 0u);
        return;
    }
    if (e_salto(x->op)) {
        /* brw_IF/ELSE/ENDIF/WHILE/BREAK/CONT de Gen8-11: destino nulo (o ip en CONT), src0 inmediato D 0; luego JIP en
         * 127:96 y UIP en 95:64 */
        int ip = x->op == O_CONT;
        if (x->op != O_ENDIF) {
            bits(w, 36, 35, 0); bits(w, 40, 37, tipo_hw(ip ? T_UD : T_D, 0, g));
            bits(w, 60, 53, ip ? 0x40u : 0u); bits(w, 62, 61, 1);
        }
        bits(w, 42, 41, 3); bits(w, 46, 43, tipo_hw(T_D, 1, g));
        bits(w, 90, 89, 0); bits(w, 94, 91, tipo_hw(T_D, 1, g));
        if (x->op == O_ELSE) bits(w, 28, 28, 1);       /* branch_ctrl (Wa_220160235): el JIP apunta al NOP antes del ENDIF */
        w[3] = (uint32_t)x->jip;
        if (x->op == O_IF || x->op == O_ELSE || x->op == O_BREAK || x->op == O_CONT) w[2] = (uint32_t)x->uip;
        return;
    }
    const eop_t *d = &x->d, *a = &x->a, *b = &x->b;
    bits(w, 36, 35, d->arq == R_GRF ? 1u : 0u); bits(w, 40, 37, tipo_hw(d->tipo, 0, g));
    bits(w, 52, 48, d->sub); bits(w, 60, 53, arq_nr(d)); bits(w, 62, 61, cod_hs(d->hs ? d->hs : 1));
    bits(w, 42, 41, a->arq == R_GRF ? 1u : a->arq == R_IMM ? 3u : 0u); bits(w, 46, 43, tipo_hw(a->tipo, a->arq == R_IMM, g));
    if (a->arq == R_IMM) {
        w[3] = a->imm;
        bits(w, 90, 89, 0); bits(w, 94, 91, tipo_hw(a->tipo, 1, g));   /* como brw_set_src0 */
        return;
    }
    bits(w, 68, 64, a->sub); bits(w, 76, 69, arq_nr(a));
    if (a->abs) bits(w, 77, 77, 1);
    if (a->neg) bits(w, 78, 78, 1);
    bits(w, 81, 80, cod_hs(a->hs)); bits(w, 84, 82, cod_w(a->w)); bits(w, 88, 85, cod_vs(a->vs));
    if (fontes(x->op) < 2) return;
    bits(w, 90, 89, b->arq == R_GRF ? 1u : b->arq == R_IMM ? 3u : 0u); bits(w, 94, 91, tipo_hw(b->tipo, b->arq == R_IMM, g));
    if (b->arq == R_IMM) { w[3] = b->imm; return; }
    bits(w, 100, 96, b->sub); bits(w, 108, 101, arq_nr(b));
    if (b->abs) bits(w, 109, 109, 1);
    if (b->neg) bits(w, 110, 110, 1);
    bits(w, 113, 112, cod_hs(b->hs)); bits(w, 116, 114, cod_w(b->w)); bits(w, 120, 117, cod_vs(b->vs));
}

static void cod_gen12(const lins_t *x, uint32_t *w)
{
    const int g = 12;
    w[0] = w[1] = w[2] = w[3] = 0;
    bits(w, 6, 0, opcode(x->op, g));
    bits(w, 15, 8, x->swsb);
    if (x->op == O_SYNC) { bits(w, 31, 31, 1); return; }   /* sync.nop (como i9eu_esperar) */
    if (x->op == O_NOP) return;
    bits(w, 18, 16, cod_exec(x->exec));
    bits(w, 19, 19, (uint32_t)((x->grupo / 4) & 1)); bits(w, 21, 20, (uint32_t)(x->grupo / 8));
    bits(w, 22, 22, x->fsub); bits(w, 23, 23, x->flag);
    bits(w, 27, 24, x->pred); bits(w, 28, 28, x->pinv);
    if (x->nomask) bits(w, 31, 31, 1);
    if (x->op == O_SEND || x->op == O_SENDC) {
        /* brw_inst_set_send_desc de Gen12 con src1 nulo (como i9eu_send) */
        if (x->eot) bits(w, 34, 34, 1);
        bits(w, 50, 50, x->d.arq == R_GRF); bits(w, 63, 56, x->d.nr);
        bits(w, 66, 66, 1); bits(w, 79, 72, x->a.nr);
        bits(w, 98, 98, 0); bits(w, 111, 104, 0);
        bits(w, 95, 92, x->sfid);
        uint32_t desc = x->desc;
        bits(w, 123, 122, desc >> 30); bits(w, 71, 67, desc >> 25); bits(w, 55, 51, desc >> 20);
        bits(w, 121, 113, desc >> 11); bits(w, 91, 81, desc);
        return;
    }
    if (x->sat) bits(w, 34, 34, 1);
    if (e_salto(x->op)) {
        /* Gen12: destino nulo D (ip UD en CONT); src0 inmediato D 0 en ENDIF, BREAK y CONT; JIP con src0_is_imm, UIP con
         * src1_is_imm (brw_inst_set_jip / set_uip) */
        int ip = x->op == O_CONT;
        if (x->op != O_ENDIF) {
            bits(w, 39, 36, tipo_hw(ip ? T_UD : T_D, 0, g)); bits(w, 50, 50, 0);
            bits(w, 63, 56, ip ? 0x40u : 0u); bits(w, 49, 48, 1);
        }
        if (x->op == O_ENDIF || x->op == O_BREAK || x->op == O_CONT) bits(w, 43, 40, tipo_hw(T_D, 1, g));
        bits(w, 46, 46, 1);
        w[3] = (uint32_t)x->jip;
        if (x->op == O_IF || x->op == O_ELSE || x->op == O_BREAK || x->op == O_CONT) { bits(w, 47, 47, 1); w[2] = (uint32_t)x->uip; }
        return;
    }
    const eop_t *d = &x->d, *a = &x->a, *b = &x->b;
    bits(w, 95, 92, x->op == O_MATH ? x->math : x->cmod);
    bits(w, 39, 36, tipo_hw(d->tipo, 0, g)); bits(w, 50, 50, d->arq == R_GRF);
    bits(w, 49, 48, cod_hs(d->hs ? d->hs : 1)); bits(w, 55, 51, d->sub); bits(w, 63, 56, arq_nr(d));
    bits(w, 43, 40, tipo_hw(a->tipo, a->arq == R_IMM, g));
    if (a->arq == R_IMM) { bits(w, 46, 46, 1); w[3] = a->imm; return; }
    bits(w, 66, 66, a->arq == R_GRF); bits(w, 71, 67, a->sub); bits(w, 79, 72, arq_nr(a));
    if (a->abs) bits(w, 44, 44, 1);
    if (a->neg) bits(w, 45, 45, 1);
    bits(w, 65, 64, cod_hs(a->hs)); bits(w, 83, 81, cod_w(a->w)); bits(w, 87, 84, cod_vs(a->vs));
    if (fontes(x->op) < 2) return;
    bits(w, 91, 88, tipo_hw(b->tipo, b->arq == R_IMM, g));
    if (b->arq == R_IMM) { bits(w, 47, 47, 1); w[3] = b->imm; return; }
    bits(w, 98, 98, b->arq == R_GRF); bits(w, 103, 99, b->sub); bits(w, 111, 104, arq_nr(b));
    if (b->abs) bits(w, 120, 120, 1);
    if (b->neg) bits(w, 121, 121, 1);
    bits(w, 97, 96, cod_hs(b->hs)); bits(w, 115, 113, cod_w(b->w)); bits(w, 119, 116, cod_vs(b->vs));
}

/* ---------------------------------------------------------------- saltos (brw_set_uip_jip y patch_IF_ELSE de Mesa) */
static int fim_bloco(const tr_t *t, int i)
{
    int prof = 0;
    for (int k = i + 1; k < t->n; k++) {
        switch (t->L[k].op) {
        case O_IF: prof++; break;
        case O_ENDIF: if (prof == 0) return k; prof--; break;
        case O_WHILE: if (t->L[k].alvo > i) break; if (prof == 0) return k; break;
        case O_ELSE: if (prof == 0) return k; break;
        default: break;
        }
    }
    return -1;
}
static int fim_laco(const tr_t *t, int i)
{
    for (int k = i + 1; k < t->n; k++) if (t->L[k].op == O_WHILE && t->L[k].alvo <= i) return k;
    return -1;
}
static void resolver_saltos(tr_t *t)
{
    int pil[64], np = 0;
    for (int i = 0; i < t->n && !t->erro; i++) {
        lins_t *x = &t->L[i];
        switch (x->op) {
        case O_IF: if (np >= 64) { falha(t, "IF anidados de mas"); return; } pil[np++] = i; break;
        case O_ELSE: if (np >= 64) { falha(t, "IF anidados de mas"); return; } pil[np++] = i; break;
        case O_ENDIF: {
            if (!np) { falha(t, "ENDIF sin IF"); return; }
            int e = -1, f = pil[--np];
            if (t->L[f].op == O_ELSE) { e = f; if (!np) { falha(t, "ELSE sin IF"); return; } f = pil[--np]; }
            lins_t *I = &t->L[f];
            if (e < 0) { I->jip = I->uip = 16 * (i - f); }
            else {
                lins_t *E = &t->L[e];
                I->jip = 16 * (e - f + 1);
                I->uip = 16 * (i - f);
                /* Gen8-10: el ELSE salta al NOP justo antes del ENDIF (con branch_ctrl); Gen11+: al ENDIF */
                E->jip = t->g >= 12 ? 16 * (i - e) : 16 * (i - e - 1);
                E->uip = 16 * (i - e);
            }
            int b = fim_bloco(t, i);
            x->jip = b < 0 ? 16 : 16 * (b - i);
            break;
        }
        case O_WHILE: x->jip = 16 * (x->alvo - i); break;
        case O_BREAK: case O_CONT: {
            int b = fim_bloco(t, i), l = fim_laco(t, i);
            if (b < 0 || l < 0) { falha(t, "BREAK fuera de un bucle"); return; }
            x->jip = 16 * (b - i); x->uip = 16 * (l - i);
            break;
        }
        default: break;
        }
    }
    if (np) falha(t, "IF sin ENDIF");
}

/* ---------------------------------------------------------------- reparto de registros */
typedef struct { int ini, fim, ler1; } vida_t;

/* Los registros a los que puede ir un índice dinámico sobre el registro «ind» del fichero «arq»: los temporales de arrays
 * con índice dinámico (tarr) si cae dentro; si no, el fichero entero (con la sujeción a los bordes de la CPU). */
static void faixa(const ri_prog_t *p, int arq, int ind, int *ini, int *n)
{
    *ini = 0;
    *n = arq == RI_TEMP ? p->ntemp : arq == RI_ENT ? p->nent : arq == RI_SAI ? p->nsai : arq == RI_UNI ? p->nuni : 0;
    if (arq != RI_TEMP || p->tarr_n <= 0) return;
    if (p->tarr_nl > 0 && p->tarr_nl <= RI_MAX_TARR) {
        /* el array más grande que contiene ind (con elementos de varios registros, ind puede no ser el primero) */
        int mel = -1;
        for (int q = 0; q < p->tarr_nl; q++)
            if (ind >= p->tarr_lb[q] && ind < p->tarr_lb[q] + p->tarr_ln[q] && (mel < 0 || p->tarr_ln[q] > p->tarr_ln[mel])) mel = q;
        if (mel >= 0) { *ini = p->tarr_lb[mel]; *n = p->tarr_ln[mel]; return; }
    }
    if (ind >= p->tarr_base && ind < p->tarr_base + p->tarr_n) { *ini = p->tarr_base; *n = p->tarr_n; }
}

static int laco_de(const ri_prog_t *p, int b) { return p->ins[b].alvo; }

/* Intervalos de vida de cada componente de cada temporal: el primero y el último acceso; si toca un bucle, el bucle
 * entero (también los de fuera, hasta que no cambie). ler1: el primer acceso es una lectura (o una escritura dentro de
 * un IF o un bucle): hay que ponerlo a 0 al empezar, como la CPU. */
static void vidas(tr_t *t, vida_t *v)
{
    const ri_prog_t *p = t->p;
    int nt = p->ntemp * 4;
    for (int k = 0; k < nt; k++) { v[k].ini = -1; v[k].fim = -1; v[k].ler1 = 0; }
    int prof = 0;
    for (int i = 0; i < p->nins; i++) {
        const ri_ins_t *I = &p->ins[i];
        if (I->op == RI_ENDIF || I->op == RI_ENDLOOP) prof--;
        int nf = ri_lin_nfontes(I->op);
        if (I->op == RI_IF) nf = 1;
        if (I->op == RI_TEX || I->op == RI_TXB || I->op == RI_TXL) nf = 1;
        for (int k = 0; k < nf && k < 3; k++) {
            const ri_fonte_t *f = &I->f[k];
            if (f->arq != RI_TEMP) continue;
            int le = ri_lin_le(I, k);
            if (I->op == RI_IF) le = 1 << RI_SW_C(f->sw, 0);
            if (f->rel) { int r0, nr; faixa(p, RI_TEMP, f->ind, &r0, &nr); for (int r = r0; r < r0 + nr; r++) for (int c = 0; c < 4; c++) if (le & (1 << c)) { vida_t *x = &v[r * 4 + c]; if (x->ini < 0) { x->ini = i; x->ler1 = 1; } x->fim = i; } continue; }
            for (int c = 0; c < 4; c++) if (le & (1 << c)) {
                vida_t *x = &v[f->ind * 4 + c];
                if (x->ini < 0) { x->ini = i; x->ler1 = 1; }
                x->fim = i;
            }
        }
        if (I->d.arq == RI_TEMP && I->op != RI_ARL && I->op != RI_IF) {
            for (int c = 0; c < 4; c++) if (I->d.masc & (1 << c)) {
                if (I->d.rel) { int r0, nr; faixa(p, RI_TEMP, I->d.ind, &r0, &nr); for (int r = r0; r < r0 + nr; r++) { vida_t *x = &v[r * 4 + c]; if (x->ini < 0) { x->ini = i; x->ler1 = 1; } if (x->fim < i) x->fim = i; } continue; }
                vida_t *x = &v[I->d.ind * 4 + c];
                if (x->ini < 0) { x->ini = i; x->ler1 = 0; }   /* una primera escritura dentro de un IF: leer sin escribir es indefinido en GLSL */
                if (x->fim < i) x->fim = i;
            }
        }
        if (I->op == RI_IF || I->op == RI_BGNLOOP) prof++;
    }
    /* los bucles */
    for (int mud = 1; mud;) {
        mud = 0;
        for (int b = 0; b < p->nins; b++) {
            if (p->ins[b].op != RI_BGNLOOP) continue;
            int e = laco_de(p, b);
            for (int k = 0; k < nt; k++) {
                vida_t *x = &v[k];
                if (x->ini < 0 || x->fim < b || x->ini > e) continue;
                if (x->ini > b) { x->ini = b; mud = 1; }
                if (x->fim < e) { x->fim = e; mud = 1; }
            }
        }
    }
    /* arrays con índice dinámico: todo el programa */
    int na = p->tarr_nl > 0 && p->tarr_nl <= RI_MAX_TARR ? p->tarr_nl : (p->tarr_n > 0 ? 1 : 0);
    for (int q = 0; q < na; q++) {
        int r0 = p->tarr_nl > 0 && p->tarr_nl <= RI_MAX_TARR ? p->tarr_lb[q] : p->tarr_base;
        int nr = p->tarr_nl > 0 && p->tarr_nl <= RI_MAX_TARR ? p->tarr_ln[q] : p->tarr_n;
        for (int r = r0; r < r0 + nr && r < p->ntemp; r++)
            for (int c = 0; c < 4; c++) { vida_t *x = &v[r * 4 + c]; if (x->ini >= 0) { x->ini = 0; x->fim = p->nins; x->ler1 = 1; } }
    }
}

static int repartir(tr_t *t, int livre0, int livre1)
{
    const ri_prog_t *p = t->p;
    int nt = p->ntemp * 4;
    vida_t *v = aloca((size_t)(nt ? nt : 1) * sizeof *v);
    if (!v) { falha(t, "sin memoria"); return 0; }
    vidas(t, v);
    int livre_ate[128];
    for (int r = 0; r < 128; r++) livre_ate[r] = -2;   /* el registro está ocupado hasta esa instrucción (incluida) */
    int usados = livre0;
    for (int k = 0; k < nt; k++) t->treg[k] = -1;
    /* por orden de comienzo (los que empiezan a 0, al principio del programa: -1); un registro se reutiliza solo después
     * de la última instrucción del anterior (nunca en la misma: una componente escrita podría pisar otra que aún se lee) */
    for (int ini = -1; ini <= p->nins; ini++)
        for (int k = 0; k < nt; k++) {
            if (v[k].ini < 0) continue;
            int ik = v[k].ler1 ? -1 : v[k].ini;
            if (ik != ini) continue;
            int r = -1;
            for (int g = livre0; g < livre1; g++) if (livre_ate[g] < ik) { r = g; break; }
            if (r < 0) {
                char mm[96];
                formatar_texto(mm, sizeof mm, "demasiados temporales para los registros de la GPU (%d libres, en la instruccion %d, tarr %d+%d)", livre1 - livre0, ini, p->tarr_base, p->tarr_n);
                libera(v); falha(t, mm); return 0;
            }
            livre_ate[r] = v[k].fim;
            t->treg[k] = (int16_t)r;
            if (r + 1 > usados) usados = r + 1;
        }
    /* los que se leen antes de escribirse empiezan a 0 (como la CPU), al principio */
    for (int k = 0; k < nt; k++) if (t->treg[k] >= 0 && v[k].ler1) mov(t, 0, o_vec(t->treg[k]), o_imm(0));
    t->est.temps_grf = usados - livre0;
    libera(v);
    return 1;
}

/* ---------------------------------------------------------------- operandos */
static float imed(const tr_t *t, int ind, int c) { return t->p->imed[ind][c]; }

static eop_t aplicar_mod(eop_t o, int mod)
{
    if (o.arq == R_IMM) {
        uint32_t u = o.imm;
        if (mod & RI_ABS) u &= 0x7FFFFFFFu;
        if (mod & RI_NEG) u ^= 0x80000000u;
        o.imm = u;
        return o;
    }
    if (mod & RI_ABS) { o.abs = 1; o.neg = 0; }
    if (mod & RI_NEG) o.neg = (uint8_t)!o.neg;
    return o;
}

/* El GRF del componente c del registro r del fichero «arq» (sin modificadores). */
static eop_t reg_de(tr_t *t, int arq, int r, int c)
{
    const ri_prog_t *p = t->p;
    switch (arq) {
    case RI_TEMP:
        if (r < 0 || r >= p->ntemp || t->treg[r * 4 + c] < 0) return o_imm(0);
        return o_vec(t->treg[r * 4 + c]);
    case RI_ENT:
        if (r < 0 || r >= p->nent || t->ereg[r][c] < 0) return o_imm(0);
        return o_vec(t->ereg[r][c]);
    case RI_SAI:
        if (r < 0 || r >= p->nsai) return o_vec(t->lixo);
        return o_vec(t->sreg[r][c]);
    case RI_UNI:
        if (r < 0 || r >= p->nuni) return o_imm(0);
        return o_esc(t->grf_ent + r / 2, ((r & 1) * 4 + c) * 4, T_F);
    case RI_IMED:
        if (r < 0 || r >= p->nimed) return o_imm(0);
        return o_imm(fbits(imed(t, r, c)));
    case RI_END:
        return o_vec(t->a0);
    }
    falha(t, "fichero de registros desconocido");
    return o_imm(0);
}

/* Lectura con índice (ind + a0.x) de las componentes «cs» de una fuente a los registros de paso sc[8 + c]: una cadena sobre
 * el fichero entero; empieza por el primer registro y cada uno cuyo número no pase de a0 lo sustituye: el resultado es el
 * registro de ind + a0 sujeto a los bordes del fichero, como la CPU (ler_rel). */
static void ler_rel(tr_t *t, const ri_fonte_t *f, int cs)
{
    int j0, n;
    faixa(t->p, f->arq, f->ind, &j0, &n);
    if (n <= 0 || f->arq == RI_IMED) { falha(t, "indice dinamico sobre un fichero que no se puede indexar"); return; }
    t->est.cadeias++;
    for (int c = 0; c < 4; c++) if (cs & (1 << c)) mov(t, 0, o_vec(t->sc0 + 8 + c), reg_de(t, f->arq, j0, c));
    for (int j = j0 + 1; j < j0 + n && !t->erro; j++) {
        cmp(t, C_GE, o_vec(t->a0), o_imm(fbits((float)(j - (int)f->ind))));
        for (int c = 0; c < 4; c++) if (cs & (1 << c)) { mov(t, 0, o_vec(t->sc0 + 8 + c), reg_de(t, f->arq, j, c)); predicar(t, 0); }
    }
}

/* El operando de la componente c (del destino) de la fuente k, con su swizzle y sus modificadores. */
static eop_t fonte(tr_t *t, const ri_ins_t *I, int k, int c)
{
    const ri_fonte_t *f = &I->f[k];
    int cc = RI_SW_C(f->sw, c);
    eop_t o = f->rel ? o_vec(t->sc0 + 8 + cc) : reg_de(t, f->arq, f->ind, cc);
    return aplicar_mod(o, f->mod);
}

/* ---------------------------------------------------------------- traducción de cada instrucción */
#define SC(i) o_vec(t->sc0 + (i))

/* Componentes que el destino de I escribe y que una fuente lee después en su mismo registro (hace falta calcular en
 * registros de paso). */
static int perigo(tr_t *t, const ri_ins_t *I, int nf)
{
    if (I->d.rel) return 1;
    for (int c = 0; c < 4; c++) {
        if (!(I->d.masc & (1 << c))) continue;
        eop_t d = reg_de(t, I->d.arq, I->d.ind, c);
        for (int c2 = c + 1; c2 < 4; c2++) {
            if (!(I->d.masc & (1 << c2))) continue;
            for (int k = 0; k < nf; k++) { eop_t s = fonte(t, I, k, c2); if (mesmo_reg(&d, &s)) return 1; }
        }
    }
    return 0;
}

/* Escribe la componente c del destino: «v» ya calculado (registro de paso) con la saturación. */
static void escrever_rel(tr_t *t, const ri_ins_t *I, int cs)
{
    int j0, n;
    faixa(t->p, I->d.arq, I->d.ind, &j0, &n);
    if (n <= 0 || (I->d.arq != RI_TEMP && I->d.arq != RI_SAI)) { falha(t, "escritura indexada en un fichero que no se puede indexar"); return; }
    t->est.cadeias++;
    for (int j = j0; j < j0 + n && !t->erro; j++) {
        cmp(t, C_Z, o_vec(t->a0), o_imm(fbits((float)(j - (int)I->d.ind))));
        for (int c = 0; c < 4; c++) if (cs & (1 << c)) { mov(t, 0, reg_de(t, I->d.arq, j, c), SC(4 + c)); predicar(t, 0); }
    }
}

/* Dos fuentes con el inmediato a la derecha (src0 no puede ser inmediato salvo en MOV); conmuta si se puede. */
static void par(tr_t *t, eop_t *a, eop_t *b, int conmuta, int sc)
{
    if (e_imm(a) && !e_imm(b) && conmuta) { eop_t x = *a; *a = *b; *b = x; return; }
    if (e_imm(a)) { mov(t, 0, SC(sc), *a); *a = SC(sc); }
}
static int cmod_inv(int c) { return c == C_L ? C_G : c == C_G ? C_L : c == C_GE ? C_LE : c == C_LE ? C_GE : c; }

static void op_comp(tr_t *t, const ri_ins_t *I)
{
    int nf = ri_lin_nfontes(I->op);
    int pas = perigo(t, I, nf);
    int masc = I->d.masc;
    for (int c = 0; c < 4 && !t->erro; c++) {
        if (!(masc & (1 << c))) continue;
        eop_t d = pas ? SC(4 + c) : reg_de(t, I->d.arq, I->d.ind, c);
        int sat = pas ? 0 : I->d.sat;
        eop_t a = fonte(t, I, 0, c), b = nf > 1 ? fonte(t, I, 1, c) : o_imm(0), e = nf > 2 ? fonte(t, I, 2, c) : o_imm(0);
        switch (I->op) {
        case RI_MOV: mov(t, sat, d, a); break;
        case RI_ADD: par(t, &a, &b, 1, 0); alu(t, O_ADD, sat, d, a, b); break;
        case RI_MUL: par(t, &a, &b, 1, 0); alu(t, O_MUL, sat, d, a, b); break;
        case RI_MAD:
            par(t, &a, &b, 1, 0);
            alu(t, O_MUL, 0, SC(1), a, b);
            alu(t, O_ADD, sat, d, SC(1), e);
            break;
        case RI_MIN: case RI_MAX: {
            par(t, &a, &b, 1, 0);
            lins_t *x = nova(t, O_SEL);
            x->cmod = I->op == RI_MIN ? C_L : C_GE; x->sat = (uint8_t)sat; x->d = d; x->a = a; x->b = b;
            break;
        }
        case RI_FLR: case RI_FRC: case RI_TRUNC:
            if (e_imm(&a)) { mov(t, 0, SC(0), a); a = SC(0); }
            alu(t, I->op == RI_FLR ? O_RNDD : I->op == RI_FRC ? O_FRC : O_RNDZ, sat, d, a, o_nulo(T_F));
            break;
        case RI_SLT: case RI_SGE: case RI_SEQ: case RI_SNE: {
            int cm = I->op == RI_SLT ? C_L : I->op == RI_SGE ? C_GE : I->op == RI_SEQ ? C_Z : C_NZ;
            if (e_imm(&a) && !e_imm(&b)) { eop_t x = a; a = b; b = x; cm = cmod_inv(cm); }
            else if (e_imm(&a)) { mov(t, 0, SC(0), a); a = SC(0); }
            cmp(t, cm, a, b);
            mov(t, 0, d, o_imm(0));
            mov(t, 0, d, o_imm(0x3F800000u)); predicar(t, 0);
            break;
        }
        case RI_CMP: {
            if (e_imm(&a)) { mov(t, 0, SC(0), a); a = SC(0); }
            cmp(t, C_L, a, o_imm(0));
            if (e_imm(&b) && e_imm(&e)) { mov(t, sat, d, e); mov(t, sat, d, b); predicar(t, 0); }
            else if (e_imm(&b)) { lins_t *x = nova(t, O_SEL); x->sat = (uint8_t)sat; x->d = d; x->a = e; x->b = b; x->pred = 1; x->pinv = 1; }
            else { lins_t *x = nova(t, O_SEL); x->sat = (uint8_t)sat; x->d = d; x->a = b; x->b = e; x->pred = 1; }
            break;
        }
        default: falha(t, "operacion sin traducir"); return;
        }
    }
    if (pas && !t->erro) {
        if (I->d.rel) { if (I->d.sat) for (int c = 0; c < 4; c++) if (masc & (1 << c)) mov(t, 1, SC(4 + c), SC(4 + c)); escrever_rel(t, I, masc); }
        else for (int c = 0; c < 4; c++) if (masc & (1 << c)) mov(t, I->d.sat, reg_de(t, I->d.arq, I->d.ind, c), SC(4 + c));
    }
}

/* Un valor ya calculado en un registro (de paso o no) a todas las componentes del destino. */
static void espalhar(tr_t *t, const ri_ins_t *I, eop_t v)
{
    if (I->d.rel) {
        for (int c = 0; c < 4; c++) if (I->d.masc & (1 << c)) mov(t, I->d.sat, SC(4 + c), v);
        escrever_rel(t, I, I->d.masc);
        return;
    }
    for (int c = 0; c < 4; c++) if (I->d.masc & (1 << c)) mov(t, I->d.sat, reg_de(t, I->d.arq, I->d.ind, c), v);
}

static void op_dot(tr_t *t, const ri_ins_t *I, int n)
{
    for (int k = 0; k < n; k++) {
        eop_t a = fonte(t, I, 0, k), b = fonte(t, I, 1, k);
        par(t, &a, &b, 1, 2);
        alu(t, O_MUL, 0, SC(k ? 1 : 0), a, b);
        if (k) alu(t, O_ADD, 0, SC(0), SC(0), SC(1));
    }
    espalhar(t, I, SC(0));
}

static void op_escalar(tr_t *t, const ri_ins_t *I)
{
    eop_t a = fonte(t, I, 0, 0), b = o_nulo(T_F);
    if (e_imm(&a)) { mov(t, 0, SC(1), a); a = SC(1); }
    int f = 0;
    switch (I->op) {
    case RI_RCP: f = M_INV; break;
    case RI_RSQ: f = M_RSQ; a.abs = 1; a.neg = 0; break;
    case RI_EX2: f = M_EXP; break;
    case RI_LG2: f = M_LOG; break;
    case RI_SIN: f = M_SIN; break;
    case RI_COS: f = M_COS; break;
    case RI_POW: f = M_POW; b = fonte(t, I, 1, 0); if (e_imm(&b)) { mov(t, 0, SC(2), b); b = SC(2); } break;
    }
    math(t, f, SC(0), a, b);
    espalhar(t, I, SC(0));
}

static void op_deriv(tr_t *t, const ri_ins_t *I)
{
    int pas = perigo(t, I, 1);
    for (int c = 0; c < 4 && !t->erro; c++) {
        if (!(I->d.masc & (1 << c))) continue;
        eop_t d = pas ? SC(4 + c) : reg_de(t, I->d.arq, I->d.ind, c);
        int sat = pas ? 0 : I->d.sat;
        eop_t a = fonte(t, I, 0, c);
        if (a.arq != R_GRF || a.hs == 0) { mov(t, sat, d, o_imm(0)); continue; }   /* uniforme o inmediato: 0 */
        if (I->op == RI_DDX) {
            /* fine: <2;2,0>.1 - <2;2,0>.0 (FS_OPCODE_DDX_FINE) */
            eop_t x1 = a, x0 = a;
            x1.vs = 2; x1.w = 2; x1.hs = 0; x1.sub = 4;
            x0.vs = 2; x0.w = 2; x0.hs = 0; x0.sub = 0; x0.neg = (uint8_t)!x0.neg;
            alu(t, O_ADD, sat, d, x1, x0);
        } else {
            /* fine en Gen11+ (y válido en Gen9): dos ADD de 4 canales, <0;2,1>.2 - <0;2,1>.0 en cada cuadrado */
            for (int q = 0; q < 2; q++) {
                eop_t x2 = a, x0 = a, dd = d;
                x2.vs = 0; x2.w = 2; x2.hs = 1; x2.sub = (uint8_t)(16 * q + 8);
                x0.vs = 0; x0.w = 2; x0.hs = 1; x0.sub = (uint8_t)(16 * q); x0.neg = (uint8_t)!x0.neg;
                dd.sub = (uint8_t)(16 * q);
                lins_t *x = nova(t, O_ADD);
                x->exec = 4; x->grupo = (uint8_t)(4 * q); x->sat = (uint8_t)sat; x->d = dd; x->a = x2; x->b = x0;
            }
        }
    }
    if (pas && !t->erro) {
        if (I->d.rel) { if (I->d.sat) for (int c = 0; c < 4; c++) if (I->d.masc & (1 << c)) mov(t, 1, SC(4 + c), SC(4 + c)); escrever_rel(t, I, I->d.masc); }
        else for (int c = 0; c < 4; c++) if (I->d.masc & (1 << c)) mov(t, I->d.sat, reg_de(t, I->d.arq, I->d.ind, c), SC(4 + c));
    }
}

static void enviar(tr_t *t, int op, int sfid, eop_t d, int src, uint32_t desc, int eot)
{
    lins_t *x = nova(t, op);
    x->sfid = (uint8_t)sfid; x->d = d; x->a = o_vec(src); x->desc = desc; x->eot = (uint8_t)eot;
    t->est.envios++;
    if (t->g >= 12 && !eot) {
        /* el testigo (0..14) y su espera en seguida: nada se solapa con la lectura (sencillo) */
        x->swsb = (uint8_t)(0x90 | t->testigo);   /* @1 (la carga la escribió la anterior) y $t */
        lins_t *s = nova(t, O_SYNC);
        s->swsb = (uint8_t)(0x20 | t->testigo);
        t->testigo = (t->testigo + 1) % 15;
    }
}

static uint32_t desc_msg(uint32_t mlen, uint32_t rlen, int cab) { return (mlen & 0xFu) << 25 | (rlen & 0x1Fu) << 20 | (cab ? 1u << 19 : 0u); }

static void op_tex(tr_t *t, const ri_ins_t *I)
{
    int amost = I->f[1].ind;
    if (amost < 0 || amost >= t->p->namost || amost >= I4V4_MAX_AMOST) { falha(t, "sampler fuera de rango"); return; }
    int cubo = I->tex == RI_TEX_CUBO, nc = cubo ? 3 : 2, tipo, n = 0;
    eop_t lod = o_imm(0);
    if (!t->fs) { tipo = 2; if (I->op == RI_TXL) lod = fonte(t, I, 0, 3); }
    else { tipo = I->op == RI_TEX ? 0 : I->op == RI_TXB ? 1 : 2; if (tipo) lod = fonte(t, I, 0, 3); }
    /* la carga: [sesgo o nivel], u, v[, r]; con NoMask (las ocho vías, como la CPU para el LOD del cuadrado) */
    if (tipo) { mov(t, 0, SC(n), lod); t->L[t->n - 1].nomask = 1; n++; }
    for (int c = 0; c < nc; c++) { mov(t, 0, SC(n), fonte(t, I, 0, c)); t->L[t->n - 1].nomask = 1; n++; }
    uint32_t bti = (uint32_t)(t->fs ? 1 + amost : amost);
    uint32_t desc = desc_msg((uint32_t)n, 4, 0) | (uint32_t)tipo << 12 | 1u << 17 | ((uint32_t)amost & 0xFu) << 8 | (bti & 0xFFu);
    enviar(t, O_SEND, SFID_SAMPLER, o_vec(t->sc0 + 4), t->sc0, desc, 0);
    if (I->d.rel) { for (int c = 0; c < 4; c++) if ((I->d.masc & (1 << c)) && I->d.sat) mov(t, 1, SC(4 + c), SC(4 + c)); escrever_rel(t, I, I->d.masc); return; }
    for (int c = 0; c < 4; c++) if (I->d.masc & (1 << c)) mov(t, I->d.sat, reg_de(t, I->d.arq, I->d.ind, c), SC(4 + c));
}

static void op_if(tr_t *t, const ri_ins_t *I)
{
    eop_t a = fonte(t, I, 0, 0);
    if (e_imm(&a)) { mov(t, 0, SC(0), a); a = SC(0); }
    cmp(t, C_NZ, a, o_imm(0));
    lins_t *x = nova(t, O_IF);
    x->pred = 1;
    if (t->nif >= 64) { falha(t, "IF anidados de mas"); return; }
    t->pilha_if[t->nif] = t->n - 1; t->tem_else[t->nif] = 0; t->nif++;
    t->est.saltos++;
}
static void op_else(tr_t *t)
{
    if (!t->nif) { falha(t, "ELSE sin IF"); return; }
    t->tem_else[t->nif - 1] = 1;
    nova(t, O_ELSE);
    t->est.saltos++;
}
static void op_endif(tr_t *t)
{
    if (!t->nif) { falha(t, "ENDIF sin IF"); return; }
    t->nif--;
    if (t->g < 12 && t->tem_else[t->nif]) nova(t, O_NOP);   /* Wa_220160235 (brw_ENDIF en Gen8-10) */
    nova(t, O_ENDIF);
}
static void op_bgnloop(tr_t *t)
{
    if (t->prof_laco >= t->nlaco) { falha(t, "bucles anidados de mas"); return; }
    int r = t->cnt[t->prof_laco];
    mov(t, 0, o_vec(r), o_imm(0));
    t->laco_ini[t->prof_laco] = t->n;
    t->prof_laco++;
    /* el contador: más de 16384 vueltas en esta entrada, fuera */
    alu(t, O_ADD, 0, o_vec(r), o_vec(r), o_imm(0x3F800000u));
    cmp(t, C_G, o_vec(r), o_imm(LIM_VOLTAS));
    nova(t, O_BREAK)->pred = 1;
    t->est.saltos++;
}
static void op_endloop(tr_t *t)
{
    if (!t->prof_laco) { falha(t, "ENDLOOP sin BGNLOOP"); return; }
    t->prof_laco--;
    lins_t *x = nova(t, O_WHILE);
    x->alvo = t->laco_ini[t->prof_laco];
    t->est.saltos++;
}
static void op_kill(tr_t *t)
{
    /* (+f1.0) cmp.nz.f1.0 null g0 g0: las vías activas, fuera de la máscara de vivos (nir_intrinsic_discard de Mesa) */
    lins_t *x = nova(t, O_CMP);
    x->cmod = C_NZ; x->pred = 1; x->flag = 1; x->d = o_nulo(T_UW);
    x->a = o_reg(0, T_UW, 0, 8, 8, 1); x->b = o_reg(0, T_UW, 0, 8, 8, 1);
}

/* ---------------------------------------------------------------- entradas y salidas */
static int ent_sem(const ri_prog_t *p, int r) { return p->ent[r].sem; }

/* Qué componentes de cada entrada se leen (para interpolar solo esas). */
static void entradas_lidas(const ri_prog_t *p, uint8_t *m)
{
    for (int r = 0; r < RI_MAX_ENT; r++) m[r] = 0;
    for (int i = 0; i < p->nins; i++) {
        const ri_ins_t *I = &p->ins[i];
        int nf = ri_lin_nfontes(I->op);
        if (I->op == RI_IF || I->op == RI_TEX || I->op == RI_TXB || I->op == RI_TXL) nf = 1;
        for (int k = 0; k < nf && k < 3; k++) {
            const ri_fonte_t *f = &I->f[k];
            if (f->arq != RI_ENT) continue;
            int le = I->op == RI_IF ? 1 << RI_SW_C(f->sw, 0) : ri_lin_le(I, k);
            if (f->rel) { for (int r = 0; r < p->nent; r++) m[r] |= (uint8_t)le; continue; }
            if (f->ind < RI_MAX_ENT) m[f->ind] |= (uint8_t)le;
        }
    }
}

static int usa_laco(const ri_prog_t *p, int *prof_max)
{
    int prof = 0, m = 0;
    for (int i = 0; i < p->nins; i++) {
        if (p->ins[i].op == RI_BGNLOOP) { prof++; if (prof > m) m = prof; }
        else if (p->ins[i].op == RI_ENDLOOP) prof--;
    }
    *prof_max = m;
    return m > 0;
}

int sgl_intel_gerar(const ri_prog_t *p, const int *gen, unsigned caps, void *saida, int max, char *erro, int max_erro)
{
    static tr_t T;
    tr_t *t = &T;
    memset(t, 0, sizeof *t);
    t->p = p; t->gen = gen; t->fs = p->tipo == 1;
    t->g = (int)I4V4_CAPS_GEN(caps);
    int bytes = -1;
    static int16_t treg_mem[1];
    t->treg = treg_mem;
    #define SAIR(m) do { falha(t, (m)); goto fim; } while (0)
    if (t->g != 9 && t->g != 12) SAIR("generacion de las EU sin traductor");
    if (p->nent > RI_MAX_ENT || p->nsai > RI_MAX_SAI || p->namost > I4V4_MAX_AMOST) SAIR("demasiados registros");
    if (p->nuni > 2 * I4V4_MAX_PUSH) SAIR("demasiados uniformes para las constantes empujadas");
    t->treg = aloca((size_t)(p->ntemp ? p->ntemp : 1) * 4 * sizeof(int16_t));
    if (!t->treg) { t->treg = treg_mem; SAIR("sin memoria"); }
    t->npush = (p->nuni + 1) / 2;
    i4v4_cab_t cab;
    memset(&cab, 0, sizeof cab);
    cab.magia = I4V4_MAGIA; cab.versao = I4V4_VERSAO; cab.tipo = t->fs ? 1u : 0u; cab.gen = (unsigned)t->g;
    for (int r = 0; r < RI_MAX_ENT; r++) for (int c = 0; c < 4; c++) t->ereg[r][c] = -1;
    uint8_t lidas[RI_MAX_ENT];
    entradas_lidas(p, lidas);
    int prox, fim_livre;
    int prof_laco;
    usa_laco(p, &prof_laco);
    if (prof_laco > MAX_LACO) SAIR("bucles anidados de mas");
    if (!t->fs) {
        if (p->nent > I4V4_MAX_ATRIB) SAIR("demasiados atributos");
        t->grf_ent = 2;
        t->base_atr = 2 + t->npush;
        for (int r = 0; r < p->nent; r++) for (int c = 0; c < 4; c++) t->ereg[r][c] = (int16_t)(t->base_atr + 4 * r + c);
        prox = t->base_atr + 4 * p->nent;
        /* las salidas: la VUE (0 cabecera, 1 posición, 2 + k el varying k) */
        int nv = 0;
        for (int r = 0; r < p->nsai; r++) {
            int s = p->sai[r].sem;
            if (s == RI_SEM_GENERICO && gen && gen[r] >= 0) { if (gen[r] >= I4V4_MAX_VARY) SAIR("varying fuera de rango"); if (gen[r] + 1 > nv) nv = gen[r] + 1; }
        }
        t->nvary = nv;
        t->nslots = (2 + nv + 1) & ~1;
        t->nmsg = t->nslots / 2;
        t->msg0 = 128 - 9 * t->nmsg;
        fim_livre = t->msg0;
        cab.natrib = (unsigned)p->nent; cab.nvary = (unsigned)nv; cab.nranuras = (unsigned)t->nslots;
    } else {
        int pos = -1, face = -1, nv = 0;
        for (int r = 0; r < p->nent; r++) {
            int s = ent_sem(p, r);
            if (s == RI_SEM_PONTO_COORD) SAIR("gl_PointCoord no se traduce (los puntos van por la CPU)");
            if (s == RI_SEM_POSICAO) pos = r;
            else if (s == RI_SEM_FACE) face = r;
            else if (s == RI_SEM_GENERICO) { int k = gen ? gen[r] : -1; if (k >= I4V4_MAX_VARY) SAIR("varying fuera de rango"); if (k + 1 > nv) nv = k + 1; }
            else SAIR("entrada de fragmentos desconocida");
        }
        t->usa_zw = pos >= 0 && (lidas[pos] & 0xC);
        t->usa_coord = pos >= 0 && (lidas[pos] & 0x3);
        t->usa_face = face >= 0 && (lidas[face] & 1);
        t->grf_ent = t->usa_zw ? 6 : 4;
        t->base_set = t->grf_ent + t->npush;
        t->nvary = nv;
        prox = t->base_set + 2 * nv;
        fim_livre = I4V4_GRF_COR;
        cab.nvary = (unsigned)nv;
        cab.flags = (p->usa_kill ? I4V4_F_KILL : 0) | (t->usa_zw ? I4V4_F_ZW : 0) | (t->usa_face ? I4V4_F_FACE : 0) |
                    (t->usa_coord ? I4V4_F_COORD : 0);
        /* entradas: un GRF por componente leída (interpolada al empezar) */
        for (int r = 0; r < p->nent; r++) for (int c = 0; c < 4; c++) {
            if (!(lidas[r] & (1 << c))) continue;
            int s = ent_sem(p, r);
            if (s == RI_SEM_FACE && c) continue;   /* y, z, w de gl_FrontFacing: 0 */
            if (s == RI_SEM_GENERICO && (!gen || gen[r] < 0)) continue;
            t->ereg[r][c] = (int16_t)prox++;
        }
    }
    if (prox > fim_livre - N_SC - MAX_LACO - 3) SAIR("demasiadas entradas para los registros de la GPU");
    t->sc0 = fim_livre - N_SC;
    t->a0 = t->sc0 - 1;
    t->lixo = t->sc0 - 2;
    t->nlaco = prof_laco;
    for (int k = 0; k < prof_laco; k++) t->cnt[k] = t->sc0 - 3 - k;
    int livre1 = t->sc0 - 3 - prof_laco;
    t->grf_max = fim_livre;
    if (!t->fs) {
        /* las salidas en sus registros de mensaje: ranura s, componente c -> mensaje s / 2, dato 1 + (s % 2) * 4 + c */
        for (int r = 0; r < p->nsai; r++) {
            int s = p->sai[r].sem, sl = -1;
            if (s == RI_SEM_POSICAO) sl = 1;
            else if (s == RI_SEM_GENERICO && gen && gen[r] >= 0) sl = 2 + gen[r];
            for (int c = 0; c < 4; c++) t->sreg[r][c] = (int16_t)(sl < 0 ? t->lixo : t->msg0 + 9 * (sl / 2) + 1 + (sl % 2) * 4 + c);
        }
        t->grf_max = 128;
    } else {
        for (int r = 0; r < p->nsai; r++) {
            int s = p->sai[r].sem;
            for (int c = 0; c < 4; c++) t->sreg[r][c] = (int16_t)(s == RI_SEM_COR ? I4V4_GRF_COR + c : t->lixo);
        }
        t->grf_max = I4V4_GRF_COR + 4;
    }

    /* ---- el principio */
    if (t->fs) {
        if (p->usa_kill) {
            /* f1.0 = los píxeles despachados (g1.7) */
            lins_t *x = nova(t, O_MOV);
            x->exec = 1; x->nomask = 1; x->d = o_reg(0, T_UW, 0, 0, 1, 1); x->d.arq = R_FLAG; x->d.nr = 1;
            x->a = o_esc(1, 28, T_UW);   /* g1.7 (dword 7) como UW */
        }
        /* varyings: v0 + b1 (v1 - v0) + b2 (v2 - v0), como v1-v3 (sin PLN) */
        for (int r = 0; r < p->nent; r++) {
            int s = ent_sem(p, r);
            if (s != RI_SEM_GENERICO) continue;
            int k = gen ? gen[r] : -1;
            if (k < 0) continue;
            for (int c = 0; c < 4; c++) {
                int d = t->ereg[r][c];
                if (d < 0) continue;
                int rr = t->base_set + 2 * k + c / 2, ss = (c & 1) * 16;
                alu(t, O_MUL, 0, o_vec(d), o_vec(2), o_esc(rr, ss, T_F));
                alu(t, O_ADD, 0, o_vec(d), o_vec(d), o_esc(rr, ss + 12, T_F));
                alu(t, O_MUL, 0, SC(0), o_vec(3), o_esc(rr, ss + 4, T_F));
                alu(t, O_ADD, 0, o_vec(d), o_vec(d), SC(0));
            }
        }
        for (int r = 0; r < p->nent; r++) {
            int s = ent_sem(p, r);
            if (s == RI_SEM_POSICAO) {
                if (t->ereg[r][0] >= 0 || t->ereg[r][1] >= 0) {
                    /* x, y: add(16) xy:UW g1.4<1;4,0>:UW 0x11001010:V (NoMask), como emit_interpolation_setup_gfx6 */
                    lins_t *x = nova(t, O_ADD);
                    x->exec = 16; x->nomask = 1; x->d = o_reg(t->sc0, T_UW, 0, 0, 1, 1);
                    x->a = o_reg(1, T_UW, 8, 1, 4, 0); x->b = o_immt(0x11001010u, T_V);
                    if (t->ereg[r][0] >= 0) {
                        mov(t, 0, o_vec(t->ereg[r][0]), o_reg(t->sc0, T_UW, 0, 8, 4, 1));
                        alu(t, O_ADD, 0, o_vec(t->ereg[r][0]), o_vec(t->ereg[r][0]), o_imm(0x3F000000u));
                    }
                    if (t->ereg[r][1] >= 0) {
                        mov(t, 0, o_vec(t->ereg[r][1]), o_reg(t->sc0, T_UW, 8, 8, 4, 1));
                        alu(t, O_ADD, 0, o_vec(t->ereg[r][1]), o_vec(t->ereg[r][1]), o_imm(0x3F000000u));
                    }
                }
                if (t->ereg[r][2] >= 0) mov(t, 0, o_vec(t->ereg[r][2]), o_vec(4));
                if (t->ereg[r][3] >= 0) math(t, M_INV, o_vec(t->ereg[r][3]), o_vec(5), o_nulo(T_F));
            } else if (s == RI_SEM_FACE && t->ereg[r][0] >= 0) {
                /* el bit 15 de g0.0 (Gen9) o de g1.1 (Gen12; dword 1, como W) a 1 = de espaldas (emit_frontfacing_interpolation) */
                eop_t f = t->g >= 12 ? o_esc(1, 4, T_W) : o_esc(0, 0, T_W);
                cmp(t, C_L, f, o_immt(0, T_W));
                mov(t, 0, o_vec(t->ereg[r][0]), o_imm(0x3F800000u));
                mov(t, 0, o_vec(t->ereg[r][0]), o_imm(0)); predicar(t, 0);
            }
        }
        for (int c = 0; c < 4; c++) mov(t, 0, o_vec(I4V4_GRF_COR + c), o_imm(0));
    } else {
        /* la VUE entera a 0 (la cabecera también) */
        for (int j = 0; j < t->nmsg; j++) for (int q = 1; q < 9; q++) mov(t, 0, o_vec(t->msg0 + 9 * j + q), o_imm(0));
    }
    mov(t, 0, o_vec(t->a0), o_imm(0));   /* a0 empieza a 0, como en la CPU */
    if (!repartir(t, prox, livre1)) goto fim;

    /* ---- el cuerpo */
    for (int i = 0; i < p->nins && !t->erro; i++) {
        const ri_ins_t *I = &p->ins[i];
        /* fuentes con índice: a los registros de paso 8..11 (una por instrucción) */
        int nrel = 0, nf = ri_lin_nfontes(I->op);
        if (I->op == RI_IF || I->op == RI_TEX || I->op == RI_TXB || I->op == RI_TXL) nf = 1;
        for (int k = 0; k < nf && k < 3; k++) if (I->f[k].rel) {
            if (++nrel > 1) SAIR("dos fuentes con indice dinamico en una instruccion");
            int le = I->op == RI_IF ? 1 << RI_SW_C(I->f[k].sw, 0) : ri_lin_le(I, k);
            ler_rel(t, &I->f[k], le);
        }
        switch (I->op) {
        case RI_NOP: break;
        case RI_FIM: i = p->nins; break;
        case RI_MOV: case RI_ADD: case RI_MUL: case RI_MAD: case RI_MIN: case RI_MAX: case RI_FLR: case RI_FRC: case RI_TRUNC:
        case RI_SLT: case RI_SGE: case RI_SEQ: case RI_SNE: case RI_CMP:
            if (I->d.masc) op_comp(t, I);
            break;
        case RI_DP2: if (I->d.masc) op_dot(t, I, 2); break;
        case RI_DP3: if (I->d.masc) op_dot(t, I, 3); break;
        case RI_DP4: if (I->d.masc) op_dot(t, I, 4); break;
        case RI_RCP: case RI_RSQ: case RI_EX2: case RI_LG2: case RI_SIN: case RI_COS: case RI_POW:
            if (I->d.masc) op_escalar(t, I);
            break;
        case RI_ARL: {
            eop_t a = fonte(t, I, 0, 0);
            if (e_imm(&a)) { mov(t, 0, SC(0), a); a = SC(0); }
            alu(t, O_RNDD, 0, o_vec(t->a0), a, o_nulo(T_F));
            break;
        }
        case RI_TEX: case RI_TXB: case RI_TXL: if (I->d.masc) op_tex(t, I); break;
        case RI_DDX: case RI_DDY:
            if (!t->fs) SAIR("derivadas en vertices");
            if (I->d.masc) op_deriv(t, I);
            break;
        case RI_IF: op_if(t, I); break;
        case RI_ELSE: op_else(t); break;
        case RI_ENDIF: op_endif(t); break;
        case RI_BGNLOOP: op_bgnloop(t); break;
        case RI_ENDLOOP: op_endloop(t); break;
        case RI_BRK: nova(t, O_BREAK); t->est.saltos++; break;
        case RI_CONT: nova(t, O_CONT); t->est.saltos++; break;
        case RI_KILL: if (!t->fs) SAIR("discard en vertices"); op_kill(t); break;
        default: SAIR("operacion de la RI sin traducir");
        }
    }
    if (t->erro) goto fim;
    if (t->nif || t->prof_laco) SAIR("control de flujo sin cerrar");

    /* ---- el final */
    if (t->fs) {
        enviar(t, O_SENDC, SFID_RENDER, o_nulo(T_UW), I4V4_GRF_COR,
               desc_msg(4, 0, 0) | 12u << 14 | 1u << 12 | 4u << 8 | 0u, 1);
        if (p->usa_kill) { lins_t *x = &t->L[t->n - 1]; x->pred = 1; x->flag = 1; }
    } else {
        for (int j = 0; j < t->nmsg; j++) {
            int m = t->msg0 + 9 * j, ult = j == t->nmsg - 1;
            lins_t *x = nova(t, O_MOV);
            x->nomask = 1; x->d = o_tipo(o_vec(m), T_UD); x->a = o_tipo(o_vec(1), T_UD);
            lins_t *s = nova(t, O_SEND);
            s->sfid = SFID_URB; s->d = o_nulo(T_UD); s->a = o_vec(m); s->eot = (uint8_t)ult;
            s->desc = desc_msg(9, 0, 1) | ((uint32_t)(2 * j) & 0x7FFu) << 4 | 7u;
            t->est.envios++;
            /* Gen12: los que no terminan llevan testigo (nadie los espera: no devuelven nada); el del EOT, @1 */
            if (t->g >= 12) s->swsb = ult ? 0x01 : (uint8_t)(0x90 | (4 + j));
        }
    }
    resolver_saltos(t);
    if (t->erro) goto fim;
    /* Gen12: @1 en las instrucciones en orden (ALU); los saltos, sin nada (como Mesa); los SEND ya tienen su testigo */
    if (t->g >= 12)
        for (int i = 0; i < t->n; i++) {
            lins_t *x = &t->L[i];
            if (x->op == O_SEND || x->op == O_SENDC || x->op == O_SYNC || e_salto(x->op) || x->op == O_NOP) {
                if (x->op == O_SENDC || (x->op == O_SEND && x->eot)) x->swsb = 0x01;
                continue;
            }
            if (x->op == O_MATH) {
                /* MATH no va en orden en Tiger Lake: el testigo 15 y la espera detrás (lo de i9eu_math) */
                x->swsb = 0x80 | 0x10 | 15;
                continue;
            }
            x->swsb = 0x01;
        }

    /* ---- la salida */
    {
        int nmath = 0;
        if (t->g >= 12) for (int i = 0; i < t->n; i++) if (t->L[i].op == O_MATH) nmath++;
        int ninst = t->n + nmath;
        if (ninst > (int)I4V4_MAX_INST) SAIR("programa demasiado largo para la GPU");
        int total = (int)sizeof cab + 16 * ninst + 4;
        if (total > max) SAIR("el programa no cabe en el bufer");
        cab.ninst = (unsigned)ninst;
        cab.npush = (unsigned)t->npush; cab.nuni = (unsigned)p->nuni;
        cab.namost = (unsigned)p->namost;
        for (int i = 0; i < p->namost; i++) if (p->amost_tipo[i] == RI_TEX_CUBO) cab.cubo |= 1u << i;
        cab.grf_ent = (unsigned)t->grf_ent;
        cab.grf_max = (unsigned)t->grf_max;
        uint8_t *o = saida;
        memcpy(o, &cab, sizeof cab);
        uint32_t *w = (uint32_t *)(void *)(o + sizeof cab);
        /* en Gen12 cada MATH lleva detrás su espera: los saltos que la cruzan cuentan una instrucción más */
        if (nmath) {
            static int novo[MAX_LINS + 1];
            int k = 0;
            for (int i = 0; i < t->n; i++) { novo[i] = k; k += t->L[i].op == O_MATH ? 2 : 1; }
            novo[t->n] = k;
            for (int i = 0; i < t->n; i++) {
                lins_t *x = &t->L[i];
                if (!e_salto(x->op)) continue;
                int alvo_j = i + x->jip / 16, alvo_u = i + x->uip / 16;
                x->jip = 16 * (novo[alvo_j] - novo[i]);
                if (x->op == O_IF || x->op == O_ELSE || x->op == O_BREAK || x->op == O_CONT) x->uip = 16 * (novo[alvo_u] - novo[i]);
            }
        }
        for (int i = 0; i < t->n; i++) {
            if (t->g >= 12) cod_gen12(&t->L[i], w); else cod_gen8(&t->L[i], w);
            w += 4;
            if (t->g >= 12 && t->L[i].op == O_MATH) {
                lins_t s; memset(&s, 0, sizeof s); s.op = O_SYNC; s.swsb = 0x20 | 15;
                cod_gen12(&s, w); w += 4;
            }
        }
        *w = 0;
        bytes = total;
        t->est.inst = ninst;
        t->est.grf = t->grf_max;
    }
fim:
    if (t->erro) { copia_texto(erro, t->motivo, (size_t)max_erro); bytes = -1; }
    if (t->treg != treg_mem) libera(t->treg);
    ult_est = t->est;
    (void)bitsf;
    return bytes;
    #undef SAIR
}
