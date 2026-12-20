// SPDX-License-Identifier: GPL-3.0-only
/* sgl_gcn.c - la RI de SaguiGL 2.0 (D475) a la ISA de GCN 3 (gfx8: la APU Carrizo del HP EliteBook 745 G3): D642.
 *
 * Lo que sale es el formato de kernel/inc/gcn_v4.h (cabecera + palabras); el driver (gpu3d_gcn_v4.inc) lo comprueba
 * entero (g4v4_validar) y lo copia a la memoria de sombreadores. Diseño, a propósito sencillo (primero que funcione en
 * la máquina) y pegado a las formas de instrucción que los sombreadores fijos de la D638 y la D640 ya ejecutan en el
 * 745 G3:
 *
 *  - Escalarizado por componente: cada componente de un registro de la RI es un VGPR (un float por vía de la onda). El
 *    swizzle elige el VGPR y la máscara qué componentes se escriben. La máscara de ejecución (EXEC) hace el resto: una
 *    instrucción vectorial solo escribe en las vías activas, que es justo lo que piden IF, los bucles y discard.
 *  - Bajadas: MAD = MUL + ADD y DPn = MUL/ADD en el orden de la CPU (los mismos bits), SLT/SGE/SEQ/SNE = v_cmp + v_cndmask
 *    (0.0 / 1.0), CMP de la RI = v_cmp_gt 0, a + v_cndmask, FLR/FRC/TRUNC = v_floor/v_fract/v_trunc, RCP/RSQ/EX2/LG2 =
 *    v_rcp/v_rsq/v_exp/v_log, SIN/COS = v_sin/v_cos de fract(x / 2 pi), POW = exp(b log a), la saturación = v_max 0 +
 *    v_min 1 (NaN -> 0, como la CPU). Las derivadas con DPP (quad_perm), como ACO en gfx8. Si el destino es también una
 *    fuente que se lee después, se calcula en registros de paso.
 *  - Registros: intervalos de vida y reparto voraz para los temporales (lo que se toca dentro de un bucle vive el bucle
 *    entero), como sgl_intel.c; los arrays con índice dinámico, fijos.
 *  - Uniformes: los que el programa lee se cargan al empezar con buffer_load_format_xyzw e índice en un VGPR (la forma
 *    del VS de la D640); con índice dinámico (a0), la carga se hace en el sitio con el índice sujeto a los bordes.
 *    Atributos: lo mismo sobre el V# de los vértices, con el desplazamiento 16 k; D685, con la tabla de atributos
 *    (G4V4_F_ATAB, salvo G4V4_SEM_ATAB), el V# de cada uno se carga de la tabla del driver (s_load_dwordx4 a s24 + 4 k:
 *    los búferes residentes, con su formato y su paso) y se lee de él, todo al principio y esperado (gcn_v4.h).
 *  - Texturas: image_sample (fragmentos), _b, _l y _lz (vértices). Una sola textura en fragmentos: T# y S# en los SGPR
 *    de usuario (la forma de la D638); si no, de una tabla con s_load_dwordx8/x4.
 *  - Control de flujo sin saltos hacia delante: IF = v_cmp + s_and_saveexec_b64 (y la máscara del ELSE con s_xor_b64);
 *    ELSE y ENDIF solo cambian EXEC. Los bucles sí saltan hacia atrás (s_cbranch_execnz), con un contador que los corta
 *    a las 16384 vueltas (una GPU que no termina es una GPU colgada). BRK/CONT/KILL apuntan sus vías en una máscara y
 *    las quitan de EXEC.
 * Números y codificaciones: el manual «AMD GCN3 ISA», aco_opcodes.py de Mesa 23.1.9 (MIT; la columna de gfx8) y las
 * pruebas de MC de LLVM (VI); el código es propio (docs/terceros.md, D642). */
#include "sgl_gcn.h"
#include "sgl_ri_plano.h"   /* ri_lin_nfontes, ri_lin_le */
#include "sgl2_base.h"

/* ---------------------------------------------------------------- operandos y códigos */
enum { K_NULO = 0, K_V, K_C, K_S };            /* VGPR, constante (bits de float), SGPR o especial (su código de 9 bits) */
typedef struct { uint8_t t, neg, abs; uint16_t nr; uint32_t bits; } gop_t;

#define S_VCC   106u
#define S_M0    124u
#define S_EXEC  126u
#define S_ZERO  128u
#define S_LIT   255u

/* VOP2 (gfx8) */
#define OP_ADD  0x01u
#define OP_SUB  0x02u
#define OP_MUL  0x05u
#define OP_MIN  0x0Au
#define OP_MAX  0x0Bu
/* VOP1 */
#define U_MOV   0x01u
#define U_CVT_I32 0x08u
#define U_FRACT 0x1Bu
#define U_TRUNC 0x1Cu
#define U_FLOOR 0x1Fu
#define U_EXP   0x20u
#define U_LOG   0x21u
#define U_RCP   0x22u
#define U_RSQ   0x24u
#define U_SIN   0x29u
#define U_COS   0x2Au
/* VOPC: v_cmp_<c>_f32 = 0x40 + c */
#define C_LT    1u
#define C_EQ    2u
#define C_LE    3u
#define C_GT    4u
#define C_GE    6u
#define C_NEQ   13u
#define VC_LG_U32 0xCDu
/* VOP3 */
#define V3_CNDMASK 0x100u
#define V3_PKRTZ   0x296u
/* SOP1 / SOP2 / SOPC / SOPP */
#define S1_MOV32 0x00u
#define S1_MOV64 0x01u
#define S1_WQM64 0x07u
#define S1_AND_SAVEEXEC 0x20u
#define S2_ADD_I32 0x02u
#define S2_OR64  0x0Fu
#define S2_XOR64 0x11u
#define S2_ANDN2_64 0x13u
#define SC_LG_I32 0x01u
#define SP_ENDPGM 0x01u
#define SP_SCC0  0x04u
#define SP_EXECNZ 0x09u
#define SP_WAITCNT 0x0Cu
#define ESPERA_VM0   0x0F70u       /* vmcnt(0) */
#define ESPERA_LGKM0 0xC07Fu       /* lgkmcnt(0) */
/* MIMG */
#define M_SAMPLE    0x20u
#define M_SAMPLE_L  0x24u
#define M_SAMPLE_B  0x25u
#define M_SAMPLE_LZ 0x27u

#define N_SC      20             /* registros de paso: 0-3 cuentas, 4-7 resultados, 8-11 lectura con índice, 12-15 coordenadas, 16-18 literales */
#define MAX_LACO  4
#define MAX_IF    16

typedef struct {
    const ri_prog_t *p;
    const int *gen;
    unsigned caps;
    int fs;
    uint32_t *w; int n, cap;
    int erro; char motivo[96];
    /* registros */
    int16_t *treg;                /* [ntemp * 4]: VGPR del componente (-1: nunca se usa) */
    int16_t ereg[RI_MAX_ENT][4];  /* VGPR de cada componente de entrada (-1: 0.0) */
    int16_t sreg[RI_MAX_SAI][4];  /* VGPR de cada componente de salida */
    int16_t ureg[G4V4_MAX_UNI];   /* primer VGPR del uniforme (-1: no se carga al empezar) */
    int sc0, a0, lixo, vmax;
    int s_uni;                    /* SGPR del V# de los uniformes */
    int tab;                      /* las texturas, por la tabla */
    int atab;                     /* D685: los atributos, por la tabla de V# */
    int usa_wqm, usa_kill, usa_pos, usa_face;
    /* control de flujo */
    int s_if0, s_laco0;
    int nif, if_laco[MAX_IF];
    int nlaco, laco_ini[MAX_LACO];
    sgl_gcn_est_t est;
} tr_t;

static sgl_gcn_est_t ult_est;
void sgl_gcn_estatisticas(sgl_gcn_est_t *e) { *e = ult_est; }

static void falha(tr_t *t, const char *m)
{
    if (t->erro) return;
    t->erro = 1;
    copia_texto(t->motivo, m, sizeof t->motivo);
}

static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

static gop_t o_v(int nr) { gop_t o = { K_V, 0, 0, (uint16_t)nr, 0 }; return o; }
static gop_t o_c(uint32_t bits) { gop_t o = { K_C, 0, 0, 0, bits }; return o; }
static gop_t o_s(unsigned cod) { gop_t o = { K_S, 0, 0, (uint16_t)cod, 0 }; return o; }
static gop_t o_nulo(void) { gop_t o = { K_NULO, 0, 0, 0, 0 }; return o; }
#define O_ZERO o_c(0)
#define O_UM   o_c(0x3F800000u)
static int e_v(const gop_t *o) { return o->t == K_V; }
static int tem_mod(const gop_t *o) { return o->t == K_V && (o->neg || o->abs); }
static int mesmo_reg(const gop_t *a, const gop_t *b) { return a->t == K_V && b->t == K_V && a->nr == b->nr; }

static void pal(tr_t *t, uint32_t w)
{
    if (t->n >= t->cap) { falha(t, "programa demasiado largo para la GPU"); return; }
    t->w[t->n++] = w;
}

/* El código de 9 bits de un operando; *lit = 1 si hace falta la palabra literal (*lv). */
static uint32_t cod(const gop_t *o, int *lit, uint32_t *lv)
{
    if (o->t == K_V) return 256u + o->nr;
    if (o->t == K_S) return o->nr;
    if (o->t == K_NULO) return 0;
    uint32_t b = o->bits;
    if (b <= 64u) return 128u + b;
    switch (b) {
    case 0x3F000000u: return 240u; case 0xBF000000u: return 241u; case 0x3F800000u: return 242u; case 0xBF800000u: return 243u;
    case 0x40000000u: return 244u; case 0xC0000000u: return 245u; case 0x40800000u: return 246u; case 0xC0800000u: return 247u;
    }
    *lit = 1; *lv = b;
    return S_LIT;
}

/* ---------------------------------------------------------------- codificación */
static void e_sop1(tr_t *t, uint32_t op, uint32_t sdst, uint32_t ssrc, uint32_t lit)
{
    pal(t, 0xBE800000u | sdst << 16 | op << 8 | ssrc);
    if (ssrc == S_LIT) pal(t, lit);
}
static void e_sop2(tr_t *t, uint32_t op, uint32_t sdst, uint32_t s0, uint32_t s1) { pal(t, 0x80000000u | op << 23 | sdst << 16 | s1 << 8 | s0); }
static void e_sopc(tr_t *t, uint32_t op, uint32_t s0, uint32_t s1) { pal(t, 0xBF000000u | op << 16 | s1 << 8 | s0); }
static void e_sopp(tr_t *t, uint32_t op, uint32_t simm16) { pal(t, 0xBF800000u | op << 16 | (simm16 & 0xFFFFu)); }

/* VOP3: hasta tres operandos con sus modificadores; los literales no caben: pasan por un registro de paso. */
static void e_vop3(tr_t *t, uint32_t op, uint32_t d, gop_t a, gop_t b, gop_t c, int nf)
{
    gop_t *o[3] = { &a, &b, &c };
    uint32_t s[3] = { 0, 0, 0 }, neg = 0, abs = 0;
    for (int k = 0; k < nf; k++) {
        int lit = 0; uint32_t lv = 0;
        s[k] = cod(o[k], &lit, &lv);
        if (lit) {
            int r = t->sc0 + 16 + k;
            pal(t, 0x7E000000u | (uint32_t)r << 17 | U_MOV << 9 | S_LIT); pal(t, lv);
            s[k] = 256u + (uint32_t)r;
        }
        if (o[k]->t == K_V) { neg |= (uint32_t)(o[k]->neg ? 1u : 0u) << k; abs |= (uint32_t)(o[k]->abs ? 1u : 0u) << k; }
    }
    pal(t, 0xD0000000u | op << 16 | abs << 8 | d);
    pal(t, s[0] | s[1] << 9 | s[2] << 18 | neg << 29);
}

static void e_vop2(tr_t *t, uint32_t op, int d, gop_t a, int vb)
{
    int lit = 0; uint32_t lv = 0, s = cod(&a, &lit, &lv);
    pal(t, op << 25 | (uint32_t)d << 17 | (uint32_t)vb << 9 | s);
    if (lit) pal(t, lv);
}

static void un(tr_t *t, uint32_t op, int d, gop_t a)
{
    if (tem_mod(&a)) { e_vop3(t, 0x140u + op, (uint32_t)d, a, o_nulo(), o_nulo(), 1); return; }
    int lit = 0; uint32_t lv = 0, s = cod(&a, &lit, &lv);
    pal(t, 0x7E000000u | (uint32_t)d << 17 | op << 9 | s);
    if (lit) pal(t, lv);
}

static void saturar(tr_t *t, int d)
{
    e_vop2(t, OP_MAX, d, O_ZERO, d);
    e_vop2(t, OP_MIN, d, O_UM, d);
}

/* d = a <op> b */
static void bin(tr_t *t, uint32_t op, int d, gop_t a, gop_t b, int sat)
{
    if (!tem_mod(&a) && !tem_mod(&b)) {
        if (op != OP_SUB && !e_v(&b) && e_v(&a)) { gop_t x = a; a = b; b = x; }
        if (op == OP_SUB && b.t == K_C && e_v(&a)) { b.bits ^= 0x80000000u; gop_t x = a; a = b; b = x; op = OP_ADD; }   /* a - k = (-k) + a */
        if (e_v(&b)) { e_vop2(t, op, d, a, b.nr); goto fim; }
    }
    e_vop3(t, 0x100u + op, (uint32_t)d, a, b, o_nulo(), 2);
fim:
    if (sat) saturar(t, d);
}

static void mov(tr_t *t, int d, gop_t a, int sat)
{
    if (a.t == K_C) { if (a.abs) a.bits &= 0x7FFFFFFFu; if (a.neg) a.bits ^= 0x80000000u; a.neg = a.abs = 0; }
    if (tem_mod(&a)) e_vop3(t, 0x100u + OP_MUL, (uint32_t)d, a, O_UM, o_nulo(), 2);   /* x * 1.0 con el signo o el valor absoluto */
    else if (!(e_v(&a) && a.nr == d)) un(t, U_MOV, d, a);
    if (sat) saturar(t, d);
}

/* VCC = a <c> b (por vía) */
static uint32_t cond_inv(uint32_t c) { return c == C_LT ? C_GT : c == C_GT ? C_LT : c == C_LE ? C_GE : c == C_GE ? C_LE : c; }
static void cmp(tr_t *t, uint32_t c, gop_t a, gop_t b)
{
    if (!tem_mod(&a) && !tem_mod(&b)) {
        if (!e_v(&b) && e_v(&a)) { gop_t x = a; a = b; b = x; c = cond_inv(c); }
        if (e_v(&b)) {
            int lit = 0; uint32_t lv = 0, s = cod(&a, &lit, &lv);
            pal(t, 0x7C000000u | (0x40u + c) << 17 | (uint32_t)b.nr << 9 | s);
            if (lit) pal(t, lv);
            return;
        }
    }
    e_vop3(t, 0x40u + c, S_VCC, a, b, o_nulo(), 2);
}

/* d = VCC ? v : f */
static void sel(tr_t *t, int d, gop_t f, gop_t v)
{
    gop_t *o[2] = { &f, &v };
    for (int k = 0; k < 2; k++) {
        if (o[k]->t == K_C) { if (o[k]->abs) o[k]->bits &= 0x7FFFFFFFu; if (o[k]->neg) o[k]->bits ^= 0x80000000u; o[k]->neg = o[k]->abs = 0; }
        if (tem_mod(o[k])) { int r = t->sc0 + 16 + k; e_vop3(t, 0x100u + OP_MUL, (uint32_t)r, *o[k], O_UM, o_nulo(), 2); *o[k] = o_v(r); }
    }
    e_vop3(t, V3_CNDMASK, (uint32_t)d, f, v, o_s(S_VCC), 3);
}

static void esperar_vm(tr_t *t) { e_sopp(t, SP_WAITCNT, ESPERA_VM0); }

/* buffer_load_format_xyzw v[d:d+3], v[idx], s[rsrc:rsrc+3], 0 idxen offset:desl */
static void carga(tr_t *t, int d, int idx, int rsrc, uint32_t desl)
{
    pal(t, 0xE0000000u | 3u << 18 | 1u << 13 | (desl & 0xFFFu));
    pal(t, (uint32_t)idx | (uint32_t)d << 8 | ((uint32_t)rsrc >> 2) << 16 | S_ZERO << 24);
    t->est.cargas++;
}

/* ---------------------------------------------------------------- reparto de registros (como sgl_intel.c) */
typedef struct { int ini, fim, ler1; } vida_t;

static void faixa(const ri_prog_t *p, int arq, int ind, int *ini, int *n)
{
    *ini = 0;
    *n = arq == RI_TEMP ? p->ntemp : arq == RI_ENT ? p->nent : arq == RI_SAI ? p->nsai : arq == RI_UNI ? p->nuni : 0;
    if (arq != RI_TEMP || p->tarr_n <= 0) return;
    if (p->tarr_nl > 0 && p->tarr_nl <= RI_MAX_TARR) {
        int mel = -1;
        for (int q = 0; q < p->tarr_nl; q++)
            if (ind >= p->tarr_lb[q] && ind < p->tarr_lb[q] + p->tarr_ln[q] && (mel < 0 || p->tarr_ln[q] > p->tarr_ln[mel])) mel = q;
        if (mel >= 0) { *ini = p->tarr_lb[mel]; *n = p->tarr_ln[mel]; return; }
    }
    if (ind >= p->tarr_base && ind < p->tarr_base + p->tarr_n) { *ini = p->tarr_base; *n = p->tarr_n; }
}

static int nfontes(const ri_ins_t *I)
{
    if (I->op == RI_IF || I->op == RI_TEX || I->op == RI_TXB || I->op == RI_TXL) return 1;
    return ri_lin_nfontes(I->op);
}
static int le_de(const ri_ins_t *I, int k) { return I->op == RI_IF ? 1 << RI_SW_C(I->f[k].sw, 0) : ri_lin_le(I, k); }

static void vidas(tr_t *t, vida_t *v)
{
    const ri_prog_t *p = t->p;
    int nt = p->ntemp * 4;
    for (int k = 0; k < nt; k++) { v[k].ini = -1; v[k].fim = -1; v[k].ler1 = 0; }
    for (int i = 0; i < p->nins; i++) {
        const ri_ins_t *I = &p->ins[i];
        int nf = nfontes(I);
        for (int k = 0; k < nf && k < 3; k++) {
            const ri_fonte_t *f = &I->f[k];
            if (f->arq != RI_TEMP) continue;
            int le = le_de(I, k);
            int r0 = f->ind, nr = 1;
            if (f->rel) faixa(p, RI_TEMP, f->ind, &r0, &nr);
            for (int r = r0; r < r0 + nr && r < p->ntemp; r++)
                for (int c = 0; c < 4; c++) if (le & (1 << c)) {
                    vida_t *x = &v[r * 4 + c];
                    if (x->ini < 0) { x->ini = i; x->ler1 = 1; }
                    x->fim = i;
                }
        }
        if (I->d.arq == RI_TEMP && I->op != RI_ARL && I->op < RI_IF) {
            int r0 = I->d.ind, nr = 1;
            if (I->d.rel) faixa(p, RI_TEMP, I->d.ind, &r0, &nr);
            for (int r = r0; r < r0 + nr && r < p->ntemp; r++)
                for (int c = 0; c < 4; c++) if (I->d.masc & (1 << c)) {
                    vida_t *x = &v[r * 4 + c];
                    if (x->ini < 0) { x->ini = i; x->ler1 = I->d.rel ? 1 : 0; }
                    if (x->fim < i) x->fim = i;
                }
        }
    }
    /* los bucles: lo que los toca vive el bucle entero */
    for (int mud = 1; mud;) {
        mud = 0;
        for (int b = 0; b < p->nins; b++) {
            if (p->ins[b].op != RI_BGNLOOP) continue;
            int e = p->ins[b].alvo;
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
    int livre_ate[256];
    for (int r = 0; r < 256; r++) livre_ate[r] = -2;
    int usados = livre0;
    for (int k = 0; k < nt; k++) t->treg[k] = -1;
    for (int ini = -1; ini <= p->nins; ini++)
        for (int k = 0; k < nt; k++) {
            if (v[k].ini < 0) continue;
            int ik = v[k].ler1 ? -1 : v[k].ini;
            if (ik != ini) continue;
            int r = -1;
            for (int g = livre0; g < livre1; g++) if (livre_ate[g] < ik) { r = g; break; }
            if (r < 0) { libera(v); falha(t, "demasiados temporales para los registros de la GPU"); return 0; }
            livre_ate[r] = v[k].fim;
            t->treg[k] = (int16_t)r;
            if (r + 1 > usados) usados = r + 1;
        }
    /* los que se leen antes de escribirse empiezan a 0 (como la CPU) */
    for (int k = 0; k < nt; k++) if (t->treg[k] >= 0 && v[k].ler1) mov(t, t->treg[k], O_ZERO, 0);
    t->est.temps = usados - livre0;
    if (usados > t->vmax) t->vmax = usados;
    libera(v);
    return 1;
}

/* ---------------------------------------------------------------- operandos de la RI */
static gop_t aplicar_mod(gop_t o, int mod)
{
    if (o.t == K_C) {
        if (mod & RI_ABS) o.bits &= 0x7FFFFFFFu;
        if (mod & RI_NEG) o.bits ^= 0x80000000u;
        return o;
    }
    if (mod & RI_ABS) { o.abs = 1; o.neg = 0; }
    if (mod & RI_NEG) o.neg = (uint8_t)!o.neg;
    return o;
}

static gop_t reg_de(tr_t *t, int arq, int r, int c)
{
    const ri_prog_t *p = t->p;
    switch (arq) {
    case RI_TEMP:
        if (r < 0 || r >= p->ntemp || t->treg[r * 4 + c] < 0) return O_ZERO;
        return o_v(t->treg[r * 4 + c]);
    case RI_ENT:
        if (r < 0 || r >= p->nent || t->ereg[r][c] < 0) return O_ZERO;
        return o_v(t->ereg[r][c]);
    case RI_SAI:
        if (r < 0 || r >= p->nsai) return o_v(t->lixo);
        return o_v(t->sreg[r][c]);
    case RI_UNI:
        if (r < 0 || r >= p->nuni || r >= G4V4_MAX_UNI || t->ureg[r] < 0) return O_ZERO;
        return o_v(t->ureg[r] + c);
    case RI_IMED:
        if (r < 0 || r >= p->nimed) return O_ZERO;
        return o_c(fbits(p->imed[r][c]));
    case RI_END:
        return o_v(t->a0);
    }
    falha(t, "fichero de registros desconocido");
    return O_ZERO;
}

/* El VGPR donde se escribe la componente c del destino (sin índice). */
static int dst_de(tr_t *t, const ri_ins_t *I, int c)
{
    gop_t o = reg_de(t, I->d.arq, I->d.ind, c);
    return (I->d.arq == RI_TEMP || I->d.arq == RI_SAI) && o.t == K_V ? o.nr : t->lixo;
}

#define SC(i) (t->sc0 + (i))

/* Lectura con índice (ind + a0.x) de las componentes «cs» de una fuente a los registros de paso 8..11. Uniformes: una
 * carga con el índice sujeto a los bordes del fichero. Lo demás: una cadena de selecciones sobre el array, que empieza
 * por su primer registro y cada uno cuyo número no pase de a0 lo sustituye (los mismos bordes que la CPU). */
static void ler_rel(tr_t *t, const ri_fonte_t *f, int cs)
{
    int j0, n;
    faixa(t->p, f->arq, f->ind, &j0, &n);
    if (n <= 0 || f->arq == RI_IMED) { falha(t, "indice dinamico sobre un fichero que no se puede indexar"); return; }
    t->est.cadeias++;
    if (f->arq == RI_UNI) {
        if (t->caps & G4V4_SEM_IND) { falha(t, "uniformes con indice dinamico (apagado)"); return; }
        bin(t, OP_ADD, SC(0), o_c(fbits((float)f->ind)), o_v(t->a0), 0);
        e_vop2(t, OP_MAX, SC(0), O_ZERO, SC(0));
        e_vop2(t, OP_MIN, SC(0), o_c(fbits((float)(n - 1))), SC(0));
        un(t, U_CVT_I32, SC(0), o_v(SC(0)));
        carga(t, SC(8), SC(0), t->s_uni, 0);
        esperar_vm(t);
        return;
    }
    for (int c = 0; c < 4; c++) if (cs & (1 << c)) mov(t, SC(8 + c), reg_de(t, f->arq, j0, c), 0);
    for (int j = j0 + 1; j < j0 + n && !t->erro; j++) {
        cmp(t, C_GE, o_v(t->a0), o_c(fbits((float)(j - (int)f->ind))));
        for (int c = 0; c < 4; c++) if (cs & (1 << c)) sel(t, SC(8 + c), o_v(SC(8 + c)), reg_de(t, f->arq, j, c));
    }
}

static gop_t fonte(tr_t *t, const ri_ins_t *I, int k, int c)
{
    const ri_fonte_t *f = &I->f[k];
    int cc = RI_SW_C(f->sw, c);
    gop_t o = f->rel ? o_v(SC(8 + cc)) : reg_de(t, f->arq, f->ind, cc);
    return aplicar_mod(o, f->mod);
}

/* ¿el destino de I pisa un registro que una fuente lee después? (hace falta calcular en registros de paso) */
static int perigo(tr_t *t, const ri_ins_t *I, int nf)
{
    if (I->d.rel) return 1;
    for (int c = 0; c < 4; c++) {
        if (!(I->d.masc & (1 << c))) continue;
        gop_t d = o_v(dst_de(t, I, c));
        for (int c2 = c + 1; c2 < 4; c2++) {
            if (!(I->d.masc & (1 << c2))) continue;
            for (int k = 0; k < nf; k++) { gop_t s = fonte(t, I, k, c2); if (mesmo_reg(&d, &s)) return 1; }
        }
    }
    return 0;
}

/* Las componentes «cs», ya en los registros de paso 4..7, al registro ind + a0 del destino (si cae en su array). */
static void escrever_rel(tr_t *t, const ri_ins_t *I, int cs)
{
    int j0, n;
    faixa(t->p, I->d.arq, I->d.ind, &j0, &n);
    if (n <= 0 || (I->d.arq != RI_TEMP && I->d.arq != RI_SAI)) { falha(t, "escritura indexada en un fichero que no se puede indexar"); return; }
    t->est.cadeias++;
    for (int j = j0; j < j0 + n && !t->erro; j++) {
        cmp(t, C_EQ, o_v(t->a0), o_c(fbits((float)(j - (int)I->d.ind))));
        for (int c = 0; c < 4; c++) if (cs & (1 << c)) {
            gop_t d = reg_de(t, I->d.arq, j, c);
            if (d.t == K_V) sel(t, d.nr, d, o_v(SC(4 + c)));
        }
    }
}

/* Lo calculado en los registros de paso 4..7, al destino (con su saturación). */
static void assentar(tr_t *t, const ri_ins_t *I)
{
    if (I->d.rel) {
        if (I->d.sat) for (int c = 0; c < 4; c++) if (I->d.masc & (1 << c)) saturar(t, SC(4 + c));
        escrever_rel(t, I, I->d.masc);
        return;
    }
    for (int c = 0; c < 4; c++) if (I->d.masc & (1 << c)) mov(t, dst_de(t, I, c), o_v(SC(4 + c)), I->d.sat);
}

/* ---------------------------------------------------------------- traducción de cada instrucción */
static void op_comp(tr_t *t, const ri_ins_t *I)
{
    int nf = ri_lin_nfontes(I->op);
    int pas = perigo(t, I, nf);
    for (int c = 0; c < 4 && !t->erro; c++) {
        if (!(I->d.masc & (1 << c))) continue;
        int d = pas ? SC(4 + c) : dst_de(t, I, c);
        int sat = pas ? 0 : I->d.sat;
        gop_t a = fonte(t, I, 0, c), b = nf > 1 ? fonte(t, I, 1, c) : O_ZERO, e = nf > 2 ? fonte(t, I, 2, c) : O_ZERO;
        switch (I->op) {
        case RI_MOV: mov(t, d, a, sat); break;
        case RI_ADD: bin(t, OP_ADD, d, a, b, sat); break;
        case RI_MUL: bin(t, OP_MUL, d, a, b, sat); break;
        case RI_MAD: bin(t, OP_MUL, SC(1), a, b, 0); bin(t, OP_ADD, d, o_v(SC(1)), e, sat); break;
        case RI_MIN: bin(t, OP_MIN, d, a, b, sat); break;
        case RI_MAX: bin(t, OP_MAX, d, a, b, sat); break;
        case RI_FLR: un(t, U_FLOOR, d, a); if (sat) saturar(t, d); break;
        case RI_FRC: un(t, U_FRACT, d, a); if (sat) saturar(t, d); break;
        case RI_TRUNC: un(t, U_TRUNC, d, a); if (sat) saturar(t, d); break;
        case RI_SLT: case RI_SGE: case RI_SEQ: case RI_SNE:
            cmp(t, I->op == RI_SLT ? C_LT : I->op == RI_SGE ? C_GE : I->op == RI_SEQ ? C_EQ : C_NEQ, a, b);
            sel(t, d, O_ZERO, O_UM);
            break;
        case RI_CMP:
            cmp(t, C_LT, a, O_ZERO);
            sel(t, d, e, b);
            if (sat) saturar(t, d);
            break;
        default: falha(t, "operacion sin traducir"); return;
        }
    }
    if (pas && !t->erro) assentar(t, I);
}

/* Un valor ya calculado en un registro a todas las componentes del destino. */
static void espalhar(tr_t *t, const ri_ins_t *I, int v)
{
    if (I->d.rel) {
        for (int c = 0; c < 4; c++) if (I->d.masc & (1 << c)) mov(t, SC(4 + c), o_v(v), I->d.sat);
        escrever_rel(t, I, I->d.masc);
        return;
    }
    for (int c = 0; c < 4; c++) if (I->d.masc & (1 << c)) mov(t, dst_de(t, I, c), o_v(v), I->d.sat);
}

static void op_dot(tr_t *t, const ri_ins_t *I, int n)
{
    for (int k = 0; k < n; k++) {
        gop_t a = fonte(t, I, 0, k), b = fonte(t, I, 1, k);
        bin(t, OP_MUL, SC(k ? 1 : 0), a, b, 0);
        if (k) e_vop2(t, OP_ADD, SC(0), o_v(SC(0)), SC(1));
    }
    espalhar(t, I, SC(0));
}

static void op_escalar(tr_t *t, const ri_ins_t *I)
{
    gop_t a = fonte(t, I, 0, 0);
    if (I->op != RI_RCP && I->op != RI_RSQ && (t->caps & G4V4_SEM_TRIG)) { falha(t, "sin, cos, exp2, log2 o pow (apagados)"); return; }
    switch (I->op) {
    case RI_RCP: un(t, U_RCP, SC(0), a); break;
    case RI_RSQ: a = aplicar_mod(a, RI_ABS); un(t, U_RSQ, SC(0), a); break;
    case RI_EX2: un(t, U_EXP, SC(0), a); break;
    case RI_LG2: un(t, U_LOG, SC(0), a); break;
    case RI_SIN: case RI_COS:
        /* la entrada de v_sin/v_cos va en vueltas (x / 2 pi) y solo vale de -256 a 256: se le quita la parte entera */
        bin(t, OP_MUL, SC(0), a, o_c(0x3E22F983u), 0);
        un(t, U_FRACT, SC(0), o_v(SC(0)));
        un(t, I->op == RI_SIN ? U_SIN : U_COS, SC(0), o_v(SC(0)));
        break;
    case RI_POW: {
        gop_t b = fonte(t, I, 1, 0);
        un(t, U_LOG, SC(0), a);
        bin(t, OP_MUL, SC(0), b, o_v(SC(0)), 0);
        un(t, U_EXP, SC(0), o_v(SC(0)));
        break;
    }
    }
    espalhar(t, I, SC(0));
}

/* v_mov_b32 / v_sub_f32 con DPP (quad_perm): la palabra de la VOP con src0 = 0xFA y detrás el registro y el control */
static void dpp(tr_t *t, uint32_t w0, int vsrc, uint32_t ctrl) { pal(t, w0 | 0xFAu); pal(t, (uint32_t)vsrc | ctrl << 8 | 0xFFu << 24); }

/* Dentro de un IF o un bucle, o tras un discard, las cuatro vías de un cuadrado pueden no estar todas activas, y las
 * derivadas (las de DPP y las que hace el muestreador para elegir el nivel) leen las cuatro: se abre EXEC al cuadrado
 * entero mientras se calcula (a registros de paso) y se devuelve después. 1 si lo abrió. */
static int abrir_quad(tr_t *t)
{
    if (!(t->nif || t->nlaco || t->usa_kill)) return 0;
    e_sop1(t, S1_MOV64, G4V4_S_TMP, S_EXEC, 0);
    e_sop1(t, S1_WQM64, S_EXEC, S_EXEC, 0);
    return 1;
}

static void op_deriv(tr_t *t, const ri_ins_t *I)
{
    if (t->caps & G4V4_SEM_DERIV) { falha(t, "derivadas (apagadas)"); return; }
    /* fino, como la CPU: DDX = (1, 1, 3, 3) - (0, 0, 2, 2); DDY = (2, 3, 2, 3) - (0, 1, 0, 1) */
    uint32_t mais = I->op == RI_DDX ? (1u | 1u << 2 | 3u << 4 | 3u << 6) : (2u | 3u << 2 | 2u << 4 | 3u << 6);
    uint32_t menos = I->op == RI_DDX ? (0u | 0u << 2 | 2u << 4 | 2u << 6) : (0u | 1u << 2 | 0u << 4 | 1u << 6);
    /* las cuatro vías de cada cuadrado tienen que estar activas para leerse unas a otras: dentro de un IF o un bucle, o
     * tras un discard, se abre EXEC al cuadrado entero mientras se calcula (a registros de paso) y se devuelve */
    int abrir = abrir_quad(t);
    for (int c = 0; c < 4 && !t->erro; c++) {
        if (!(I->d.masc & (1 << c))) continue;
        gop_t a = fonte(t, I, 0, c);
        int d = SC(4 + c);
        if (a.t != K_V) { mov(t, d, O_ZERO, 0); continue; }   /* una constante: 0 */
        uint32_t m1 = mais, m0 = menos;
        if (a.abs) { e_vop3(t, 0x100u + OP_MUL, (uint32_t)SC(1), a, O_UM, o_nulo(), 2); a = o_v(SC(1)); }
        else if (a.neg) { uint32_t x = m1; m1 = m0; m0 = x; }
        dpp(t, 0x7E000000u | (uint32_t)SC(0) << 17 | U_MOV << 9, a.nr, m0);
        dpp(t, OP_SUB << 25 | (uint32_t)d << 17 | (uint32_t)SC(0) << 9, a.nr, m1);
    }
    if (abrir) e_sop1(t, S1_MOV64, S_EXEC, G4V4_S_TMP, 0);
    if (!t->erro) assentar(t, I);
}

static void op_tex(tr_t *t, const ri_ins_t *I)
{
    int amost = I->f[1].ind;
    if (amost < 0 || amost >= t->p->namost || amost >= G4V4_MAX_AMOST) { falha(t, "sampler fuera de rango"); return; }
    uint32_t op;
    int n = 0, base = SC(12);
    if (t->fs && I->op == RI_TXB) op = M_SAMPLE_B;
    else if (I->op == RI_TXL) op = M_SAMPLE_L;
    else op = t->fs ? M_SAMPLE : M_SAMPLE_LZ;
    int abrir = (op == M_SAMPLE || op == M_SAMPLE_B) && abrir_quad(t);
    if (op == M_SAMPLE_B) mov(t, base + n++, fonte(t, I, 0, 3), 0);
    mov(t, base + n++, fonte(t, I, 0, 0), 0);
    mov(t, base + n++, fonte(t, I, 0, 1), 0);
    if (op == M_SAMPLE_L) mov(t, base + n++, fonte(t, I, 0, 3), 0);
    uint32_t rs = t->tab ? G4V4_S_TAB + 12u * (uint32_t)amost : G4V4_S_TEX_PS, ss = t->tab ? rs + 8u : G4V4_S_AMO_PS;
    pal(t, 0xF0000000u | op << 18 | 0xFu << 8);
    pal(t, (uint32_t)base | (uint32_t)SC(4) << 8 | (rs >> 2) << 16 | (ss >> 2) << 21);
    esperar_vm(t);
    if (abrir) e_sop1(t, S1_MOV64, S_EXEC, G4V4_S_TMP, 0);
    t->est.amostras++;
    assentar(t, I);
}

static void tirar_mortos(tr_t *t) { if (t->usa_kill) e_sop2(t, S2_ANDN2_64, S_EXEC, S_EXEC, G4V4_S_MORTO); }

static void op_if(tr_t *t, const ri_ins_t *I)
{
    if (t->nif >= MAX_IF) { falha(t, "IF anidados de mas"); return; }
    gop_t a = fonte(t, I, 0, 0);
    a.neg = a.abs = 0;                           /* != 0 no depende del signo */
    if (a.t == K_C) { mov(t, SC(0), a, 0); a = o_v(SC(0)); }
    cmp(t, C_NEQ, a, O_ZERO);
    int s = t->s_if0 + 4 * t->nif;
    e_sop1(t, S1_AND_SAVEEXEC, (uint32_t)s, S_VCC, 0);                /* s = EXEC; EXEC &= VCC */
    e_sop2(t, S2_XOR64, (uint32_t)s + 2, (uint32_t)s, S_EXEC);        /* las vías del ELSE */
    t->if_laco[t->nif++] = t->nlaco;
}
static void op_else(tr_t *t)
{
    if (!t->nif) { falha(t, "ELSE sin IF"); return; }
    e_sop1(t, S1_MOV64, S_EXEC, (uint32_t)(t->s_if0 + 4 * (t->nif - 1) + 2), 0);
}
static void op_endif(tr_t *t)
{
    if (!t->nif) { falha(t, "ENDIF sin IF"); return; }
    t->nif--;
    e_sop1(t, S1_MOV64, S_EXEC, (uint32_t)(t->s_if0 + 4 * t->nif), 0);
    int l = t->if_laco[t->nif];
    if (l != t->nlaco) { falha(t, "IF y bucle mal anidados"); return; }
    if (l) {
        int s = t->s_laco0 + 8 * (l - 1);
        e_sop2(t, S2_ANDN2_64, S_EXEC, S_EXEC, (uint32_t)s + 2);      /* las que salieron con break */
        e_sop2(t, S2_ANDN2_64, S_EXEC, S_EXEC, (uint32_t)s + 4);      /* las que hicieron continue */
    }
    tirar_mortos(t);
}
static void op_bgnloop(tr_t *t)
{
    if (t->caps & G4V4_SEM_FLUXO) { falha(t, "bucles (apagados)"); return; }
    if (t->nlaco >= MAX_LACO) { falha(t, "bucles anidados de mas"); return; }
    int s = t->s_laco0 + 8 * t->nlaco;
    e_sop1(t, S1_MOV64, (uint32_t)s, S_EXEC, 0);
    e_sop1(t, S1_MOV64, (uint32_t)s + 2, S_ZERO, 0);
    e_sop1(t, S1_MOV64, (uint32_t)s + 4, S_ZERO, 0);
    e_sop1(t, S1_MOV32, (uint32_t)s + 6, S_LIT, G4V4_VOLTAS);
    t->laco_ini[t->nlaco++] = t->n;
    t->est.saltos++;
}
static void op_endloop(tr_t *t)
{
    if (!t->nlaco) { falha(t, "ENDLOOP sin BGNLOOP"); return; }
    t->nlaco--;
    int s = t->s_laco0 + 8 * t->nlaco;
    e_sop2(t, S2_ANDN2_64, S_EXEC, (uint32_t)s, (uint32_t)s + 2);     /* las que entraron menos las que salieron */
    tirar_mortos(t);
    e_sop1(t, S1_MOV64, (uint32_t)s + 4, S_ZERO, 0);
    e_sop2(t, S2_ADD_I32, (uint32_t)s + 6, (uint32_t)s + 6, 193u);    /* el contador, - 1 */
    e_sopc(t, SC_LG_I32, (uint32_t)s + 6, S_ZERO);
    e_sopp(t, SP_SCC0, 1);                                            /* a cero: fuera (salta el salto) */
    e_sopp(t, SP_EXECNZ, (uint32_t)(t->laco_ini[t->nlaco] - (t->n + 1)));
    e_sop1(t, S1_MOV64, S_EXEC, (uint32_t)s, 0);
    tirar_mortos(t);
}
/* BRK, CONT y KILL: las vías activas se apuntan en su máscara y dejan de ejecutar */
static void op_sair(tr_t *t, int s)
{
    e_sop2(t, S2_OR64, (uint32_t)s, (uint32_t)s, S_EXEC);
    e_sop1(t, S1_MOV64, S_EXEC, S_ZERO, 0);
}

/* ---------------------------------------------------------------- entradas y salidas */
static void entradas_lidas(const ri_prog_t *p, uint8_t *m, uint8_t *uni, int *uni_rel)
{
    for (int r = 0; r < RI_MAX_ENT; r++) m[r] = 0;
    for (int i = 0; i < p->nins; i++) {
        const ri_ins_t *I = &p->ins[i];
        int nf = nfontes(I);
        for (int k = 0; k < nf && k < 3; k++) {
            const ri_fonte_t *f = &I->f[k];
            if (f->arq == RI_UNI) { if (f->rel) *uni_rel = 1; else if (f->ind < G4V4_MAX_UNI) uni[f->ind] = 1; continue; }
            if (f->arq != RI_ENT) continue;
            int le = le_de(I, k);
            if (f->rel) { for (int r = 0; r < p->nent; r++) m[r] |= (uint8_t)le; continue; }
            if (f->ind < RI_MAX_ENT) m[f->ind] |= (uint8_t)le;
        }
    }
}

static void profundidades(const ri_prog_t *p, int *pif, int *placo, int *tex, int *deriv)
{
    int a = 0, b = 0, ma = 0, mb = 0;
    *tex = *deriv = 0;
    for (int i = 0; i < p->nins; i++) {
        int op = p->ins[i].op;
        if (op == RI_IF) { if (++a > ma) ma = a; }
        else if (op == RI_ENDIF) a--;
        else if (op == RI_BGNLOOP) { if (++b > mb) mb = b; }
        else if (op == RI_ENDLOOP) b--;
        else if (op == RI_TEX || op == RI_TXB) *tex = 1;
        else if (op == RI_DDX || op == RI_DDY) *deriv = 1;
    }
    *pif = ma; *placo = mb;
}

static void exportar(tr_t *t, uint32_t destino, const int16_t r[4], int done, int compr, int vm)
{
    pal(t, 0xC4000000u | (vm ? 1u : 0u) << 12 | (done ? 1u : 0u) << 11 | (compr ? 1u : 0u) << 10 | destino << 4 | 0xFu);
    pal(t, (uint32_t)r[0] | (uint32_t)r[1] << 8 | (uint32_t)r[2] << 16 | (uint32_t)r[3] << 24);
}

int sgl_gcn_gerar(const ri_prog_t *p, const int *gen, unsigned caps, void *saida, int max, char *erro, int max_erro)
{
    static tr_t T;
    static uint32_t buf[G4V4_MAX_DW];
    tr_t *t = &T;
    memset(t, 0, sizeof *t);
    t->p = p; t->gen = gen; t->fs = p->tipo == 1; t->caps = caps;
    t->w = buf; t->cap = (int)G4V4_MAX_DW;
    int bytes = -1;
    static int16_t treg_mem[1];
    t->treg = treg_mem;
    #define SAIR(m) do { falha(t, (m)); goto fim; } while (0)
    if (p->nent > RI_MAX_ENT || p->nsai > RI_MAX_SAI) SAIR("demasiados registros");
    if (p->nuni > G4V4_MAX_UNI) SAIR("demasiados uniformes");
    if (p->namost > G4V4_MAX_AMOST) SAIR("demasiadas texturas en un sombreador para esta GPU (4)");
    for (int i = 0; i < p->namost; i++) if (p->amost_tipo[i] == RI_TEX_CUBO) SAIR("texturas cubo (por la CPU en esta GPU)");
    t->treg = aloca((size_t)(p->ntemp ? p->ntemp : 1) * 4 * sizeof(int16_t));
    if (!t->treg) { t->treg = treg_mem; SAIR("sin memoria"); }
    g4v4_cab_t cab;
    memset(&cab, 0, sizeof cab);
    cab.magia = G4V4_MAGIA; cab.versao = G4V4_VERSAO; cab.tipo = t->fs ? 1u : 0u;
    for (int r = 0; r < RI_MAX_ENT; r++) for (int c = 0; c < 4; c++) t->ereg[r][c] = -1;
    for (int u = 0; u < G4V4_MAX_UNI; u++) t->ureg[u] = -1;
    uint8_t lidas[RI_MAX_ENT];
    static uint8_t uni_lido[G4V4_MAX_UNI];
    memset(uni_lido, 0, sizeof uni_lido);
    int uni_rel = 0, prof_if, prof_laco, tem_tex, tem_deriv;
    entradas_lidas(p, lidas, uni_lido, &uni_rel);
    profundidades(p, &prof_if, &prof_laco, &tem_tex, &tem_deriv);
    if (prof_if > MAX_IF) SAIR("IF anidados de mas");
    if (prof_laco > MAX_LACO) SAIR("bucles anidados de mas");
    if (prof_laco && (caps & G4V4_SEM_FLUXO)) SAIR("bucles (apagados)");
    /* las texturas: en fragmentos una sola va por los SGPR de usuario; si no, por la tabla */
    t->tab = p->namost > (t->fs ? 1 : 0);
    if (t->tab && (caps & G4V4_SEM_TAB)) SAIR(t->fs ? "mas de una textura en fragmentos (tabla apagada)" : "texturas en vertices (tabla apagada)");
    t->s_uni = t->fs ? (int)G4V4_S_UNI_PS : (int)G4V4_S_UNI_VS;
    t->s_if0 = (int)G4V4_S_CF;
    t->s_laco0 = t->s_if0 + 4 * prof_if;
    if (t->s_laco0 + 8 * prof_laco > (int)(t->tab ? G4V4_S_TAB : G4V4_S_FIM)) SAIR("control de flujo demasiado anidado para los registros de la GPU");
    t->usa_kill = t->fs && p->usa_kill;
    t->usa_wqm = t->fs && (tem_tex || tem_deriv);

    /* ---- los registros: entradas del hardware, entradas de la RI, uniformes, salidas, a0, paso y temporales */
    int prox, pos0 = -1, face0 = -1, nparam = 0;
    if (!t->fs) {
        if (p->nent > G4V4_MAX_ATRIB) SAIR("demasiados atributos");
        prox = 1;
        for (int r = 0; r < p->nent; r++) { for (int c = 0; c < 4; c++) t->ereg[r][c] = (int16_t)(prox + c); prox += 4; }
        for (int r = 0; r < p->nsai; r++)
            if (p->sai[r].sem == RI_SEM_GENERICO && gen && gen[r] >= 0) { if (gen[r] >= G4V4_MAX_VARY) SAIR("varying fuera de rango"); if (gen[r] + 1 > nparam) nparam = gen[r] + 1; }
        cab.natrib = (unsigned)p->nent;
        t->atab = p->nent > 0 && !(caps & G4V4_SEM_ATAB);
    } else {
        int pos = -1, face = -1;
        unsigned em = 0;
        for (int r = 0; r < p->nent; r++) {
            int s = p->ent[r].sem;
            if (s == RI_SEM_PONTO_COORD) SAIR("gl_PointCoord no se traduce (los puntos van por la CPU)");
            if (s == RI_SEM_POSICAO) pos = r;
            else if (s == RI_SEM_FACE) face = r;
            else if (s == RI_SEM_GENERICO) {
                int k = gen ? gen[r] : -1;
                if (k >= G4V4_MAX_VARY) SAIR("varying fuera de rango");
                if (k >= 0 && lidas[r]) { em |= 1u << k; if (k + 1 > nparam) nparam = k + 1; }
            } else SAIR("entrada de fragmentos desconocida");
        }
        t->usa_pos = pos >= 0 && lidas[pos];
        t->usa_face = face >= 0 && (lidas[face] & 1);
        if (t->usa_pos && (caps & G4V4_SEM_POS)) SAIR("gl_FragCoord (apagado)");
        if (t->usa_face && (caps & G4V4_SEM_FACE)) SAIR("gl_FrontFacing (apagado)");
        prox = 2;
        if (t->usa_pos) { pos0 = prox; prox += 4; }
        if (t->usa_face) face0 = prox++;
        for (int r = 0; r < p->nent; r++) for (int c = 0; c < 4; c++) {
            if (!(lidas[r] & (1 << c))) continue;
            int s = p->ent[r].sem;
            if (s == RI_SEM_FACE && c) continue;
            if (s == RI_SEM_GENERICO && (!gen || gen[r] < 0)) continue;
            t->ereg[r][c] = (int16_t)prox++;
        }
        cab.ent_masc = em;
        cab.flags = (t->usa_kill ? G4V4_F_KILL : 0u) | (t->usa_pos ? G4V4_F_POS : 0u) | (t->usa_face ? G4V4_F_FACE : 0u);
    }
    if (uni_rel && (caps & G4V4_SEM_IND)) SAIR("uniformes con indice dinamico (apagado)");
    for (int u = 0; u < p->nuni; u++) if (uni_lido[u]) { t->ureg[u] = (int16_t)prox; prox += 4; }
    for (int r = 0; r < p->nsai; r++) {
        int s = p->sai[r].sem, tem = t->fs ? s == RI_SEM_COR : (s == RI_SEM_POSICAO || (s == RI_SEM_GENERICO && gen && gen[r] >= 0));
        for (int c = 0; c < 4; c++) t->sreg[r][c] = (int16_t)(tem ? prox + c : -1);
        if (tem) prox += 4;
    }
    t->a0 = prox++;
    t->lixo = prox++;
    t->sc0 = prox; prox += N_SC;
    for (int r = 0; r < p->nsai; r++) for (int c = 0; c < 4; c++) if (t->sreg[r][c] < 0) t->sreg[r][c] = (int16_t)t->lixo;
    if (prox > (int)G4V4_MAX_VGPR - 4) SAIR("demasiadas entradas y uniformes para los registros de la GPU");
    t->vmax = prox;

    /* ---- el principio */
    if (t->fs) {
        e_sop1(t, S1_MOV32, S_M0, G4V4_S_USER, 0);                    /* M0 = la máscara de primitivas */
        if (t->usa_wqm || t->usa_kill) e_sop1(t, S1_MOV64, G4V4_S_VIVO, S_EXEC, 0);
        if (t->usa_kill) e_sop1(t, S1_MOV64, G4V4_S_MORTO, S_ZERO, 0);
        if (t->usa_wqm) e_sop1(t, S1_WQM64, S_EXEC, S_EXEC, 0);       /* los cuatro píxeles de cada cuadrado, para las derivadas */
        for (int r = 0; r < p->nent; r++) {
            int s = p->ent[r].sem;
            if (s == RI_SEM_GENERICO) {
                int k = gen ? gen[r] : -1;
                if (k < 0) continue;
                for (int c = 0; c < 4; c++) {
                    int d = t->ereg[r][c];
                    if (d < 0) continue;
                    pal(t, 0xD4000000u | (uint32_t)d << 18 | 0u << 16 | (uint32_t)k << 10 | (uint32_t)c << 8 | 0u);   /* v_interp_p1_f32 d, v0 */
                    pal(t, 0xD4000000u | (uint32_t)d << 18 | 1u << 16 | (uint32_t)k << 10 | (uint32_t)c << 8 | 1u);   /* v_interp_p2_f32 d, v1 */
                }
            } else if (s == RI_SEM_POSICAO) {
                for (int c = 0; c < 3; c++) if (t->ereg[r][c] >= 0) mov(t, t->ereg[r][c], o_v(pos0 + c), 0);
                if (t->ereg[r][3] >= 0) un(t, U_RCP, t->ereg[r][3], o_v(pos0 + 3));   /* gl_FragCoord.w = 1 / w */
            } else if (s == RI_SEM_FACE && t->ereg[r][0] >= 0) {
                pal(t, 0x7C000000u | VC_LG_U32 << 17 | (uint32_t)face0 << 9 | S_ZERO);   /* v_cmp_lg_u32 vcc, 0, cara */
                sel(t, t->ereg[r][0], O_ZERO, O_UM);
            }
        }
    } else if (t->atab) {
        /* D685: los V# de la tabla de atributos (s[0:1]) a s24 + 4 r, esperarlos y leer cada atributo del suyo */
        for (int r = 0; r < p->nent; r++) {
            uint32_t d = G4V4_S_ATR + 4u * (uint32_t)r;
            pal(t, 0xC0000000u | 2u << 18 | 1u << 17 | d << 6 | G4V4_S_VERT >> 1); pal(t, G4V4_ATR_BYTES * (uint32_t)r);   /* s_load_dwordx4 */
        }
        e_sopp(t, SP_WAITCNT, ESPERA_LGKM0);
        for (int r = 0; r < p->nent; r++) carga(t, t->ereg[r][0], 0, (int)(G4V4_S_ATR + 4u * (uint32_t)r), 0);
    } else {
        for (int r = 0; r < p->nent; r++) carga(t, t->ereg[r][0], 0, (int)G4V4_S_VERT, 16u * (uint32_t)r);
    }
    /* los uniformes que se leen sin índice: el índice en un registro de paso y una carga cada uno */
    {
        int alguno = !t->fs && p->nent > 0;
        for (int u = 0; u < p->nuni; u++) {
            if (t->ureg[u] < 0) continue;
            un(t, U_MOV, SC(0), o_c((uint32_t)u));
            carga(t, t->ureg[u], SC(0), t->s_uni, 0);
            alguno = 1;
        }
        if (alguno) esperar_vm(t);
    }
    if (t->tab) {
        uint32_t sb = t->fs ? G4V4_S_TEX_PS : G4V4_S_TAB_VS;
        for (int i = 0; i < p->namost; i++) {
            uint32_t d = G4V4_S_TAB + 12u * (uint32_t)i;
            pal(t, 0xC0000000u | 3u << 18 | 1u << 17 | d << 6 | sb >> 1); pal(t, G4V4_TAB_BYTES * (uint32_t)i);              /* s_load_dwordx8: T# */
            pal(t, 0xC0000000u | 2u << 18 | 1u << 17 | (d + 8u) << 6 | sb >> 1); pal(t, G4V4_TAB_BYTES * (uint32_t)i + 32u);   /* s_load_dwordx4: S# */
        }
        e_sopp(t, SP_WAITCNT, ESPERA_LGKM0);
    }
    /* las salidas y a0 empiezan a 0, como en la CPU */
    for (int r = 0; r < p->nsai; r++) for (int c = 0; c < 4; c++) if (t->sreg[r][c] != t->lixo) mov(t, t->sreg[r][c], O_ZERO, 0);
    mov(t, t->a0, O_ZERO, 0);
    if (!repartir(t, prox, (int)G4V4_MAX_VGPR)) goto fim;

    /* ---- el cuerpo */
    for (int i = 0; i < p->nins && !t->erro; i++) {
        const ri_ins_t *I = &p->ins[i];
        int nrel = 0, nf = nfontes(I);
        for (int k = 0; k < nf && k < 3; k++) if (I->f[k].rel) {
            if (++nrel > 1) SAIR("dos fuentes con indice dinamico en una instruccion");
            ler_rel(t, &I->f[k], le_de(I, k));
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
        case RI_ARL: un(t, U_FLOOR, t->a0, fonte(t, I, 0, 0)); break;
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
        case RI_BRK: case RI_CONT:
            if (!t->nlaco) SAIR("break fuera de un bucle");
            op_sair(t, t->s_laco0 + 8 * (t->nlaco - 1) + (I->op == RI_BRK ? 2 : 4));
            break;
        case RI_KILL: if (!t->fs) SAIR("discard en vertices"); op_sair(t, (int)G4V4_S_MORTO); break;
        default: SAIR("operacion de la RI sin traducir");
        }
    }
    if (t->erro) goto fim;
    if (t->nif || t->nlaco) SAIR("control de flujo sin cerrar");

    /* ---- el final */
    if (t->fs) {
        int cor = -1;
        for (int r = 0; r < p->nsai; r++) if (p->sai[r].sem == RI_SEM_COR) cor = r;
        /* solo los píxeles cubiertos y sin descartar (la exportación lleva «vm»: EXEC dice cuáles valen) */
        if (t->usa_wqm || t->usa_kill) e_sop1(t, S1_MOV64, S_EXEC, G4V4_S_VIVO, 0);
        tirar_mortos(t);
        gop_t c4[4];
        for (int c = 0; c < 4; c++) c4[c] = cor >= 0 ? o_v(t->sreg[cor][c]) : O_ZERO;
        e_vop3(t, V3_PKRTZ, (uint32_t)SC(0), c4[0], c4[1], o_nulo(), 2);
        e_vop3(t, V3_PKRTZ, (uint32_t)SC(1), c4[2], c4[3], o_nulo(), 2);
        const int16_t sai[4] = { (int16_t)SC(0), (int16_t)SC(1), (int16_t)SC(0), (int16_t)SC(0) };
        exportar(t, 0, sai, 1, 1, 1);
        cab.nparam = (unsigned)nparam;
    } else {
        int16_t z4[4] = { (int16_t)SC(0), (int16_t)SC(0), (int16_t)SC(0), (int16_t)SC(0) };
        const int16_t *pos = NULL;
        mov(t, SC(0), O_ZERO, 0);
        for (int r = 0; r < p->nsai; r++) if (p->sai[r].sem == RI_SEM_POSICAO) pos = t->sreg[r];
        exportar(t, 12, pos ? pos : z4, 1, 0, 0);
        if (!nparam) nparam = 1;                 /* SPI_VS_OUT_CONFIG cuenta al menos un parámetro */
        for (int k = 0; k < nparam; k++) {
            const int16_t *v = NULL;
            for (int r = 0; r < p->nsai; r++) if (p->sai[r].sem == RI_SEM_GENERICO && gen && gen[r] == k) v = t->sreg[r];
            exportar(t, 32u + (uint32_t)k, v ? v : z4, 0, 0, 0);
        }
        cab.nparam = (unsigned)nparam;
    }
    e_sopp(t, SP_ENDPGM, 0);
    if (t->erro) goto fim;

    /* ---- la salida */
    {
        int total = (int)sizeof cab + 4 * t->n + 4;
        if (total > max) SAIR("el programa no cabe en el bufer");
        cab.ndw = (unsigned)t->n;
        cab.nvgpr = (unsigned)t->vmax;
        cab.nuni = (unsigned)p->nuni;
        cab.namost = (unsigned)p->namost;
        if (t->tab) cab.flags |= G4V4_F_TAB;
        if (t->atab) cab.flags |= G4V4_F_ATAB;
        uint8_t *o = saida;
        memcpy(o, &cab, sizeof cab);
        memcpy(o + sizeof cab, t->w, 4u * (size_t)t->n);
        memset(o + sizeof cab + 4u * (size_t)t->n, 0, 4);
        bytes = total;
        t->est.palavras = t->n;
        t->est.vgpr = t->vmax;
    }
fim:
    if (t->erro) { copia_texto(erro, t->motivo, (size_t)max_erro); bytes = -1; }
    if (t->treg != treg_mem) libera(t->treg);
    ult_est = t->est;
    return bytes;
    #undef SAIR
}
