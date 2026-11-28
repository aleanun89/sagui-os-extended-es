// SPDX-License-Identifier: GPL-3.0-only
/* sgl_ri_plano.c - aplanar la RI de SaguiGL 2.0 (D490): sin saltos ni índices dinámicos (ver sgl_ri_plano.h).
 *
 * Cómo:
 *   - se recorre el programa en orden, con un «retículo» por componente de cada temporal (y de una copia de cada salida):
 *     K = valor conocido (solo depende de inmediatos), S = la GPU lo calcula pero aquí se sabe su valor porque depende de
 *     uniformes que conocemos (se apunta de cuáles), D = no se sabe. El valor es el que ven las vías activas en ese punto;
 *     «hw» dice si el registro de la GPU ya lo tiene en todas las vías (un K con hw = 0 es el mismo valor en todas);
 *   - el predicado actual es «siempre», «nunca» o una máscara en un temporal (.x = +1 activa, -1 no), así no hay que
 *     fiarse del signo del cero; Y es MIN, O es MAX y NO es la fuente negada. Una escritura con predicado es la operación
 *     en un temporal nuevo y CMP destino, máscara, destino, nuevo;
 *   - IF con condición conocida: solo esa rama; si no, las dos ramas con su máscara y al final se juntan los retículos;
 *   - bucles: se desenrollan vuelta a vuelta hasta que no queda ninguna vía dentro (lo normal: el contador es K y la
 *     condición de salida también); un BRK/CONT con predicado quita esas vías; los retículos de las salidas se juntan;
 *   - ARL con valor conocido: los índices pasan a ser fijos (los recorta como la CPU, sgl_ri_cpu.c).
 * Los valores K se calculan con las mismas operaciones que la CPU (sgl_ri_cpu.c) y solo para las operaciones exactas; seno,
 * exponenciales, etc. siempre las hace la GPU. */
#include "sgl_ri_plano.h"
#include "sgl2_base.h"

#define PL_MAX_VOLTAS 1024           /* vueltas de un bucle */
#define PL_MAX_PASSOS 400000L        /* instrucciones de la RI recorridas (bucles anidados) */
#define PL_MAX_TEMPS  60000

enum { PL_K = 1, PL_S = 2, PL_D = 3 };
typedef struct { uint8_t st, hw; float v; uint32_t dep[8]; } pl_val_t;
typedef struct { uint8_t k, neg; int reg; } pl_pred_t;   /* k: 0 nunca, 1 siempre, 2 máscara en reg.x */

typedef struct {
    pl_pred_t qbrk, qcont;
    pl_val_t *ac_brk, *ac_cont;
    int tem_brk, tem_cont;
} pl_laco_t;

typedef struct {
    const ri_prog_t *p;
    const float (*uni)[4];
    ri_plano_t *o;
    int nlat, ia0;                 /* entradas del retículo; la última es a0 */
    pl_val_t *lat;
    int base_sai, prox;
    int sai_masc[RI_MAX_SAI];
    int max_ins, falhou, acabou;
    long passos;
} pl_t;

static const pl_pred_t NUNCA = { 0, 0, 0 }, SEMPRE = { 1, 0, 0 };

static void falha(pl_t *s, const char *m)
{
    if (s->falhou) return;
    s->falhou = 1;
    copia_texto(s->o->motivo, m, sizeof s->o->motivo);
}

/* ------------------------------------------------------------ utilidades de código lineal */
int ri_lin_nfontes(int op)
{
    switch (op) {
    case RI_MOV: case RI_FLR: case RI_FRC: case RI_TRUNC: case RI_RCP: case RI_RSQ: case RI_EX2: case RI_LG2:
    case RI_SIN: case RI_COS: case RI_DDX: case RI_DDY: case RI_ARL: case RI_KILL: case RI_IF: return 1;
    case RI_ADD: case RI_MUL: case RI_MIN: case RI_MAX: case RI_SLT: case RI_SGE: case RI_SEQ: case RI_SNE:
    case RI_DP2: case RI_DP3: case RI_DP4: case RI_POW: case RI_TEX: case RI_TXB: case RI_TXL: return 2;
    case RI_MAD: case RI_CMP: return 3;
    default: return 0;
    }
}

static int eh_escalar(int op) { return op >= RI_RCP && op <= RI_POW; }
static int n_dot(int op) { return op == RI_DP2 ? 2 : op == RI_DP3 ? 3 : op == RI_DP4 ? 4 : 0; }

/* posiciones del operando que se leen (bits 0-3) */
static int pos_lidas(const ri_ins_t *I, int k)
{
    int op = I->op;
    if (k >= ri_lin_nfontes(op)) return 0;
    if (op == RI_TEX || op == RI_TXB || op == RI_TXL) return k == 0 ? 15 : 0;
    if (op == RI_KILL || op == RI_IF || op == RI_ARL || eh_escalar(op)) return 1;
    int n = n_dot(op);
    if (n) return (1 << n) - 1;
    return I->d.masc & 15;
}

int ri_lin_le(const ri_ins_t *I, int k)
{
    int pos = pos_lidas(I, k), m = 0;
    for (int c = 0; c < 4; c++) if (pos & (1 << c)) m |= 1 << RI_SW_C(I->f[k].sw, c);
    return m;
}

void ri_lin_morto(ri_ins_t *ins, int *nins, int ntemp)
{
    uint8_t *vivo = aloca_zerado((size_t)(ntemp > 0 ? ntemp : 1));
    if (!vivo) return;
    int n = *nins;
    for (int i = n - 1; i >= 0; i--) {
        ri_ins_t *I = &ins[i];
        int manter = 0;
        if (I->op == RI_KILL || I->op == RI_FIM) manter = 1;
        else if (I->d.arq == RI_SAI) manter = 1;
        else if (I->d.arq == RI_TEMP && I->d.ind < ntemp) {
            int lm = I->d.masc & vivo[I->d.ind];
            if (lm) { I->d.masc = (uint8_t)lm; vivo[I->d.ind] &= (uint8_t)~lm; manter = 1; }
        }
        if (!manter) { I->op = RI_NOP; continue; }
        for (int k = 0; k < 3; k++)
            if (I->f[k].arq == RI_TEMP && I->f[k].ind < ntemp) vivo[I->f[k].ind] |= (uint8_t)ri_lin_le(I, k);
    }
    int j = 0;
    for (int i = 0; i < n; i++) if (ins[i].op != RI_NOP) ins[j++] = ins[i];
    *nins = j;
    libera(vivo);
}

/* ------------------------------------------------------------ salida */
static void emitir(pl_t *s, const ri_ins_t *I)
{
    if (s->falhou) return;
    ri_plano_t *o = s->o;
    if (o->nins >= o->cins) { falha(s, "demasiadas instrucciones al aplanar"); return; }
    o->ins[o->nins++] = *I;
}

static int imed(pl_t *s, const float v[4])
{
    ri_plano_t *o = s->o;
    for (int i = 0; i < o->nimed; i++) if (!memcmp(o->imed[i], v, 16)) return i;
    if (o->nimed >= o->cimed) {
        int c = o->cimed * 2 + 16;
        float (*n)[4] = aloca((size_t)c * 16);
        if (!n) { falha(s, "sin memoria"); return 0; }
        if (o->nimed) memcpy(n, o->imed, (size_t)o->nimed * 16);
        libera(o->imed);
        o->imed = n; o->cimed = c;
    }
    memcpy(o->imed[o->nimed], v, 16);
    return o->nimed++;
}

static int novo(pl_t *s)
{
    if (s->prox >= PL_MAX_TEMPS) { falha(s, "demasiados temporales"); return 0; }
    return s->prox++;
}

static ri_fonte_t f_reg(uint8_t arq, int ind, uint8_t sw, uint8_t mod) { ri_fonte_t f = { arq, sw, mod, 0, (uint16_t)ind }; return f; }
static ri_fonte_t f_imed(pl_t *s, const float v[4]) { return f_reg(RI_IMED, imed(s, v), RI_SW_XYZW, 0); }
static ri_fonte_t f_k(pl_t *s, float x) { float v[4] = { x, x, x, x }; return f_imed(s, v); }
static ri_dest_t d_temp(int ind, int masc) { ri_dest_t d = { RI_TEMP, (uint8_t)masc, 0, 0, (uint16_t)ind }; return d; }

static ri_ins_t ins0(int op, ri_dest_t d)
{
    ri_ins_t I;
    memset(&I, 0, sizeof I);
    I.op = (uint8_t)op; I.d = d;
    return I;
}

/* ------------------------------------------------------------ el retículo */
static void dep_or(uint32_t *d, const uint32_t *o) { for (int i = 0; i < 8; i++) d[i] |= o[i]; }
static void dep_reg(pl_t *s, const uint32_t *dep) { dep_or(s->o->dep, dep); }

/* el temporal de la RI (o la copia de la salida) -> índice del retículo, o -1 */
static int lat_reg(pl_t *s, int arq, int ind)
{
    /* los temporales del programa y, detrás, las copias de las salidas (los mismos números en la salida) */
    if (arq == RI_TEMP && ind >= 0 && ind < s->base_sai + s->p->nsai) return ind;
    if (arq == RI_SAI && ind >= 0 && ind < s->p->nsai) return s->base_sai + ind;
    return -1;
}

static pl_val_t vk(float v) { pl_val_t r; memset(&r, 0, sizeof r); r.st = PL_K; r.v = v; return r; }
static pl_val_t vd(void) { pl_val_t r; memset(&r, 0, sizeof r); r.st = PL_D; r.hw = 1; return r; }

static int lim_arq(pl_t *s, int arq)
{
    switch (arq) {
    case RI_TEMP: return s->p->ntemp;
    case RI_ENT: return s->p->nent;
    case RI_UNI: return s->p->nuni;
    case RI_IMED: return s->p->nimed;
    case RI_SAI: return s->p->nsai;
    default: return 1;
    }
}

/* el índice de una fuente (con a0 si es relativa); 0 si a0 no se sabe */
static int pl_resolver(pl_t *s, const ri_fonte_t *f, int *ind)
{
    *ind = f->ind;
    if (!f->rel) return 1;
    pl_val_t *a = &s->lat[s->ia0];
    if (a->st != PL_K && a->st != PL_S) { falha(s, "indice dinamico"); return 0; }
    if (a->st == PL_S) dep_reg(s, a->dep);
    int r = f->ind + (int)a->v, lim = lim_arq(s, f->arq);
    if (r < 0) r = 0;
    if (r >= lim) r = lim - 1;
    *ind = r;
    return 1;
}

/* valor abstracto de la componente «comp» del registro (sin modificadores) */
static pl_val_t ler_reg(pl_t *s, int arq, int ind, int comp)
{
    switch (arq) {
    case RI_TEMP: {
        int r = lat_reg(s, arq, ind);
        return r >= 0 ? s->lat[r * 4 + comp] : vk(0);
    }
    case RI_IMED: return ind < s->p->nimed ? vk(s->p->imed[ind][comp]) : vk(0);
    case RI_UNI:
        if (s->uni && ind < s->p->nuni) {
            pl_val_t r = vk(s->uni[ind][comp]);
            r.st = PL_S; r.hw = 1;
            r.dep[(ind & 255) >> 5] |= 1u << (ind & 31);
            return r;
        }
        return vd();
    default: return vd();
    }
}

static float f_abs(float x) { union { float f; uint32_t u; } a = { x }; a.u &= 0x7FFFFFFFu; return a.f; }

/* posición «pos» del operando k con su swizzle y modificadores */
static pl_val_t ler_pos(pl_t *s, const ri_fonte_t *f, int ind, int pos)
{
    pl_val_t v = ler_reg(s, f->arq, ind, RI_SW_C(f->sw, pos));
    if (v.st == PL_K || v.st == PL_S) {
        if (f->mod & RI_ABS) v.v = f_abs(v.v);
        if (f->mod & RI_NEG) v.v = -v.v;
    }
    return v;
}

/* deja en el registro de la GPU las componentes K (hw = 0) de «masc» de la entrada r del retículo */
static void materializar(pl_t *s, int r, int masc)
{
    int m = 0;
    float v[4] = { 0, 0, 0, 0 };
    for (int c = 0; c < 4; c++) {
        pl_val_t *x = &s->lat[r * 4 + c];
        if ((masc & (1 << c)) && x->st == PL_K && !x->hw) { m |= 1 << c; v[c] = x->v; }
    }
    if (!m) return;
    ri_ins_t I = ins0(RI_MOV, d_temp(r, m));
    I.f[0] = f_imed(s, v);
    emitir(s, &I);
    for (int c = 0; c < 4; c++) if (m & (1 << c)) s->lat[r * 4 + c].hw = 1;
}

/* la fuente k de I tal como irá a la GPU: un inmediato si lo que lee es conocido, si no el registro (con lo conocido
 * escrito antes en él). pos: posiciones que se leen. */
static ri_fonte_t mat(pl_t *s, const ri_fonte_t *f, int ind, int pos)
{
    ri_fonte_t o = *f;
    o.rel = 0; o.ind = (uint16_t)ind;
    if (f->arq != RI_TEMP) return o;
    int r = lat_reg(s, RI_TEMP, ind);
    if (r < 0) return o;
    int todos_k = 1, regs = 0;
    for (int c = 0; c < 4; c++) {
        if (!(pos & (1 << c))) continue;
        int comp = RI_SW_C(f->sw, c);
        regs |= 1 << comp;
        if (s->lat[r * 4 + comp].st != PL_K) todos_k = 0;
    }
    if (todos_k) {
        float v[4] = { 0, 0, 0, 0 };
        for (int c = 0; c < 4; c++) if (pos & (1 << c)) v[c] = s->lat[r * 4 + RI_SW_C(f->sw, c)].v;
        ri_fonte_t k = f_imed(s, v);
        k.mod = f->mod;
        return k;
    }
    materializar(s, r, regs);
    return o;
}

static pl_val_t *copia_lat(pl_t *s)
{
    pl_val_t *c = aloca((size_t)s->nlat * sizeof(pl_val_t));
    if (!c) { falha(s, "sin memoria"); return NULL; }
    memcpy(c, s->lat, (size_t)s->nlat * sizeof(pl_val_t));
    return c;
}

/* d = junta(d, o): lo que vale en las dos */
static void juntar(pl_t *s, pl_val_t *d, const pl_val_t *o)
{
    for (int i = 0; i < s->nlat; i++) {
        pl_val_t *a = &d[i];
        const pl_val_t *b = &o[i];
        int hw = a->hw | b->hw;
        if ((a->st == PL_K || a->st == PL_S) && (b->st == PL_K || b->st == PL_S) && !memcmp(&a->v, &b->v, 4)) {
            if (b->st == PL_S) { a->st = PL_S; dep_or(a->dep, b->dep); }
            a->hw = (uint8_t)hw;
        } else {
            memset(a, 0, sizeof *a);
            a->st = PL_D; a->hw = 1;
        }
    }
}

/* el retículo pasa a ser «o» (los valores), con lo que ya está en la GPU */
static void restaurar(pl_t *s, const pl_val_t *o)
{
    for (int i = 0; i < s->nlat; i++) {
        uint8_t hw = s->lat[i].hw | o[i].hw;
        s->lat[i] = o[i];
        s->lat[i].hw = hw;
    }
}

/* ------------------------------------------------------------ predicados */
static ri_fonte_t f_pred(pl_pred_t p) { return f_reg(RI_TEMP, p.reg, RI_SW(0, 0, 0, 0), p.neg ? RI_NEG : 0); }

static pl_pred_t p_op(pl_t *s, int op, pl_pred_t a, pl_pred_t b)
{
    int t = novo(s);
    ri_ins_t I = ins0(op, d_temp(t, 1));
    I.f[0] = f_pred(a); I.f[1] = f_pred(b);
    emitir(s, &I);
    pl_pred_t r = { 2, 0, t };
    return r;
}
static pl_pred_t p_e(pl_t *s, pl_pred_t a, pl_pred_t b)
{
    if (!a.k || !b.k) return NUNCA;
    if (a.k == 1) return b;
    if (b.k == 1) return a;
    if (a.reg == b.reg && a.neg == b.neg) return a;
    return p_op(s, RI_MIN, a, b);
}
static pl_pred_t p_ou(pl_t *s, pl_pred_t a, pl_pred_t b)
{
    if (a.k == 1 || b.k == 1) return SEMPRE;
    if (!a.k) return b;
    if (!b.k) return a;
    if (a.reg == b.reg && a.neg == b.neg) return a;
    return p_op(s, RI_MAX, a, b);
}
static pl_pred_t p_nao(pl_pred_t a)
{
    if (a.k < 2) { pl_pred_t r = { (uint8_t)!a.k, 0, 0 }; return r; }
    a.neg ^= 1;
    return a;
}

/* la condición de un IF (entra si f.x != 0) */
static pl_pred_t condicao(pl_t *s, const ri_fonte_t *f)
{
    int ind;
    if (!pl_resolver(s, f, &ind)) return NUNCA;
    pl_val_t v = ler_pos(s, f, ind, 0);
    if (v.st == PL_K) return v.v != 0.0f ? SEMPRE : NUNCA;
    if (v.st == PL_S) { dep_reg(s, v.dep); return v.v != 0.0f ? SEMPRE : NUNCA; }
    ri_fonte_t a = mat(s, f, ind, 1);
    int c = RI_SW_C(a.sw, 0);
    a.sw = RI_SW(c, c, c, c);
    a.mod = RI_ABS | RI_NEG;          /* -|x| < 0 si x != 0 */
    int t = novo(s);
    ri_ins_t I = ins0(RI_CMP, d_temp(t, 1));
    I.f[0] = a; I.f[1] = f_k(s, 1.0f); I.f[2] = f_k(s, -1.0f);
    emitir(s, &I);
    pl_pred_t r = { 2, 0, t };
    return r;
}

/* ------------------------------------------------------------ operaciones conocidas (como sgl_ri_cpu.c) */
static float f_piso(float x)
{
    if (!(x > -8388608.0f && x < 8388608.0f)) return x;
    float t = (float)(int)x;
    return t > x ? t - 1.0f : t;
}
static float f_trunc(float x)
{
    if (!(x > -8388608.0f && x < 8388608.0f)) return x;
    return (float)(int)x;
}
static float f_sat(float a) { if (!(a > 0.0f)) return 0.0f; return a < 1.0f ? a : 1.0f; }

static int dobravel(int op)
{
    switch (op) {
    case RI_MOV: case RI_ADD: case RI_MUL: case RI_MAD: case RI_MIN: case RI_MAX: case RI_FLR: case RI_FRC: case RI_TRUNC:
    case RI_SLT: case RI_SGE: case RI_SEQ: case RI_SNE: case RI_CMP: case RI_DP2: case RI_DP3: case RI_DP4: case RI_RCP:
        return 1;
    }
    return 0;
}

static float calc(int op, float a, float b, float c)
{
    switch (op) {
    case RI_MOV: return a;
    case RI_ADD: return a + b;
    case RI_MUL: return a * b;
    case RI_MAD: return a * b + c;
    case RI_MIN: return a < b ? a : b;
    case RI_MAX: return a > b ? a : b;
    case RI_FLR: return f_piso(a);
    case RI_FRC: return a - f_piso(a);
    case RI_TRUNC: return f_trunc(a);
    case RI_SLT: return a < b ? 1.0f : 0.0f;
    case RI_SGE: return a >= b ? 1.0f : 0.0f;
    case RI_SEQ: return a == b ? 1.0f : 0.0f;
    case RI_SNE: return a != b ? 1.0f : 0.0f;
    case RI_CMP: return a < 0.0f ? b : c;
    case RI_RCP: return 1.0f / a;
    }
    return 0.0f;
}

/* combina el estado de las entradas: D si alguna es D, si no S si alguna es S, si no K */
static void comb(pl_val_t *r, const pl_val_t *x)
{
    if (r->st == PL_D) return;
    if (x->st == PL_D) { *r = vd(); return; }
    if (x->st == PL_S) { r->st = PL_S; r->hw = 1; dep_or(r->dep, x->dep); }
}

/* los resultados abstractos de una instrucción de ALU (componentes de la máscara) */
static void avaliar(pl_t *s, const ri_ins_t *I, const int ind[3], pl_val_t r[4])
{
    int op = I->op, nf = ri_lin_nfontes(op);
    for (int c = 0; c < 4; c++) r[c] = vd();
    if (op == RI_DDX || op == RI_DDY) {
        for (int c = 0; c < 4; c++) {
            if (!(I->d.masc & (1 << c))) continue;
            pl_val_t a = ler_pos(s, &I->f[0], ind[0], c);
            if (a.st == PL_K) r[c] = vk(0.0f);
        }
        return;
    }
    if (!dobravel(op)) return;
    int n = n_dot(op);
    if (n || eh_escalar(op)) {
        pl_val_t res = vk(0.0f);
        float soma = 0.0f;
        if (n) {
            for (int i = 0; i < n; i++) {
                pl_val_t a = ler_pos(s, &I->f[0], ind[0], i), b = ler_pos(s, &I->f[1], ind[1], i);
                comb(&res, &a); comb(&res, &b);
                soma = i ? soma + a.v * b.v : a.v * b.v;
            }
        } else {
            pl_val_t a = ler_pos(s, &I->f[0], ind[0], 0);
            comb(&res, &a);
            soma = calc(op, a.v, 0, 0);
        }
        if (res.st != PL_D) { res.v = I->d.sat ? f_sat(soma) : soma; }
        for (int c = 0; c < 4; c++) if (I->d.masc & (1 << c)) r[c] = res;
        return;
    }
    for (int c = 0; c < 4; c++) {
        if (!(I->d.masc & (1 << c))) continue;
        pl_val_t res = vk(0.0f), v[3];
        for (int k = 0; k < nf; k++) { v[k] = ler_pos(s, &I->f[k], ind[k], c); comb(&res, &v[k]); }
        if (res.st != PL_D) {
            float x = calc(op, v[0].v, nf > 1 ? v[1].v : 0, nf > 2 ? v[2].v : 0);
            res.v = I->d.sat ? f_sat(x) : x;
        }
        r[c] = res;
    }
}

/* ------------------------------------------------------------ instrucciones */
static void alu(pl_t *s, const ri_ins_t *I, pl_pred_t P)
{
    if (!P.k) return;
    int nf = ri_lin_nfontes(I->op), ind[3] = { 0, 0, 0 };
    for (int k = 0; k < nf; k++) if (I->f[k].arq != RI_AMOST && !pl_resolver(s, &I->f[k], &ind[k])) return;
    if (I->op == RI_ARL) {
        pl_val_t a = ler_pos(s, &I->f[0], ind[0], 0);
        pl_val_t *d = &s->lat[s->ia0];
        if (a.st == PL_K || a.st == PL_S) {
            float f = f_piso(a.v);
            *d = a;
            d->v = f > 30000.0f ? 30000.0f : f < -30000.0f ? -30000.0f : f;
        } else *d = vd();
        return;
    }
    /* destino */
    int dind = I->d.ind;
    if (I->d.rel) {
        pl_val_t *a = &s->lat[s->ia0];
        if (a->st != PL_K && a->st != PL_S) { falha(s, "escritura con indice dinamico"); return; }
        if (a->st == PL_S) dep_reg(s, a->dep);
        dind += (int)a->v;
        if (dind < 0 || dind >= lim_arq(s, I->d.arq)) return;   /* la CPU no escribe fuera */
    }
    int T = lat_reg(s, I->d.arq, dind);
    if (T < 0) return;
    if (I->d.arq == RI_SAI) s->sai_masc[dind] |= I->d.masc;
    int dm = I->d.masc & 15;
    pl_val_t r[4];
    if (I->op == RI_TEX || I->op == RI_TXB || I->op == RI_TXL) for (int c = 0; c < 4; c++) r[c] = vd();
    else avaliar(s, I, ind, r);
    int todos_k = 1;
    for (int c = 0; c < 4; c++) if ((dm & (1 << c)) && r[c].st != PL_K) todos_k = 0;
    if (P.k == 1) {
        int m = 0;
        for (int c = 0; c < 4; c++) if ((dm & (1 << c)) && r[c].st != PL_K) m |= 1 << c;
        if (m) {
            ri_ins_t J = *I;
            J.d = d_temp(T, m); J.d.sat = I->d.sat;
            for (int k = 0; k < nf; k++) if (J.f[k].arq != RI_AMOST) { J.d.masc = (uint8_t)m; J.f[k] = mat(s, &I->f[k], ind[k], pos_lidas(&J, k)); }
            emitir(s, &J);
        }
        for (int c = 0; c < 4; c++) {
            if (!(dm & (1 << c))) continue;
            s->lat[T * 4 + c] = r[c];
            s->lat[T * 4 + c].hw = r[c].st != PL_K;
        }
        return;
    }
    s->o->predicado = 1;
    materializar(s, T, dm);
    ri_fonte_t N;
    if (todos_k) {
        float v[4] = { 0, 0, 0, 0 };
        for (int c = 0; c < 4; c++) if (dm & (1 << c)) v[c] = r[c].v;
        N = f_imed(s, v);
    } else {
        int X = novo(s);
        ri_ins_t J = *I;
        J.d = d_temp(X, dm); J.d.sat = I->d.sat;
        for (int k = 0; k < nf; k++) if (J.f[k].arq != RI_AMOST) J.f[k] = mat(s, &I->f[k], ind[k], pos_lidas(&J, k));
        emitir(s, &J);
        N = f_reg(RI_TEMP, X, RI_SW_XYZW, 0);
    }
    ri_ins_t C = ins0(RI_CMP, d_temp(T, dm));
    C.f[0] = f_pred(P); C.f[1] = f_reg(RI_TEMP, T, RI_SW_XYZW, 0); C.f[2] = N;
    emitir(s, &C);
    for (int c = 0; c < 4; c++) {
        if (!(dm & (1 << c))) continue;
        s->lat[T * 4 + c] = r[c];
        s->lat[T * 4 + c].hw = 1;
    }
}

static void kill(pl_t *s, pl_pred_t P)
{
    if (!P.k) return;
    ri_ins_t I = ins0(RI_KILL, d_temp(0, 0));
    I.d.arq = RI_NULO;
    if (P.k == 2) s->o->predicado = 1;
    I.f[0] = P.k == 1 ? f_k(s, 1.0f) : f_pred(P);
    emitir(s, &I);
}

static void acumular(pl_t *s, pl_val_t **ac, int *tem)
{
    if (!*tem) {
        if (!*ac) *ac = aloca((size_t)s->nlat * sizeof(pl_val_t));
        if (!*ac) { falha(s, "sin memoria"); return; }
        memcpy(*ac, s->lat, (size_t)s->nlat * sizeof(pl_val_t));
        *tem = 1;
    } else juntar(s, *ac, s->lat);
}

static pl_pred_t bloco(pl_t *s, int ini, int fim, pl_pred_t P, pl_laco_t *L, int *escapou);

static void laco(pl_t *s, int ini, int fim, pl_pred_t P)
{
    pl_laco_t L;
    memset(&L, 0, sizeof L);
    pl_pred_t Pl = P;
    for (int volta = 0; Pl.k && !s->falhou && !s->acabou; volta++) {
        if (volta >= PL_MAX_VOLTAS) { falha(s, "bucle sin final conocido"); break; }
        L.qcont = NUNCA; L.tem_cont = 0;
        int esc = 0;
        pl_pred_t Pend = bloco(s, ini + 1, fim, Pl, &L, &esc);
        if (L.tem_cont) {
            if (Pend.k) juntar(s, s->lat, L.ac_cont);
            else restaurar(s, L.ac_cont);
            Pend = p_ou(s, Pend, L.qcont);
        }
        Pl = Pend;
    }
    if (L.tem_brk) restaurar(s, L.ac_brk);
    if (L.ac_brk) libera(L.ac_brk);
    if (L.ac_cont) libera(L.ac_cont);
}

static pl_pred_t bloco(pl_t *s, int ini, int fim, pl_pred_t P, pl_laco_t *L, int *escapou)
{
    const ri_prog_t *p = s->p;
    for (int i = ini; i < fim && !s->falhou && !s->acabou;) {
        if (!P.k) return P;
        if (++s->passos > PL_MAX_PASSOS) { falha(s, "demasiado largo al desenrollar"); break; }
        const ri_ins_t *I = &p->ins[i];
        switch (I->op) {
        case RI_IF: {
            int alvo = I->alvo, else_i = -1, endif_i;
            if (alvo < 0 || alvo >= p->nins) { falha(s, "IF sin enlazar"); return P; }
            if (p->ins[alvo].op == RI_ELSE) { else_i = alvo; endif_i = p->ins[alvo].alvo; } else endif_i = alvo;
            if (endif_i < 0 || endif_i >= p->nins) { falha(s, "IF sin enlazar"); return P; }
            int fim_t = else_i >= 0 ? else_i : endif_i;
            pl_pred_t c = condicao(s, &I->f[0]);
            if (c.k == 1) {
                int e = 0;
                P = bloco(s, i + 1, fim_t, P, L, &e);
                if (e) *escapou = 1;
            } else if (c.k == 0) {
                if (else_i >= 0) { int e = 0; P = bloco(s, else_i + 1, endif_i, P, L, &e); if (e) *escapou = 1; }
            } else {
                pl_val_t *S0 = copia_lat(s);
                if (!S0) return P;
                int et = 0, ee = 0;
                pl_pred_t Pt = p_e(s, P, c);
                pl_pred_t Pt_out = bloco(s, i + 1, fim_t, Pt, L, &et);
                pl_val_t *S1 = copia_lat(s);
                if (!S1) { libera(S0); return P; }
                restaurar(s, S0);
                pl_pred_t Pe = p_e(s, P, p_nao(c)), Pe_out = Pe;
                if (else_i >= 0) Pe_out = bloco(s, else_i + 1, endif_i, Pe, L, &ee);
                if (Pt_out.k && Pe_out.k) juntar(s, s->lat, S1);
                else if (Pt_out.k) restaurar(s, S1);
                libera(S0); libera(S1);
                if (et || ee) { *escapou = 1; P = p_ou(s, Pt_out, Pe_out); }
            }
            i = endif_i + 1;
            continue;
        }
        case RI_BGNLOOP:
            if (I->alvo <= i || I->alvo >= p->nins) { falha(s, "bucle sin enlazar"); return P; }
            laco(s, i, I->alvo, P);
            i = I->alvo + 1;
            continue;
        case RI_BRK:
            if (!L) { falha(s, "BRK fuera de un bucle"); return P; }
            L->qbrk = p_ou(s, L->qbrk, P);
            acumular(s, &L->ac_brk, &L->tem_brk);
            *escapou = 1;
            return NUNCA;
        case RI_CONT:
            if (!L) { falha(s, "CONT fuera de un bucle"); return P; }
            L->qcont = p_ou(s, L->qcont, P);
            acumular(s, &L->ac_cont, &L->tem_cont);
            *escapou = 1;
            return NUNCA;
        case RI_KILL: kill(s, P); break;
        case RI_FIM: s->acabou = 1; return P;
        case RI_NOP: break;
        case RI_ELSE: case RI_ENDIF: case RI_ENDLOOP: falha(s, "control de flujo mal anidado"); return P;
        default: alu(s, I, P); break;
        }
        i++;
    }
    return P;
}

/* ------------------------------------------------------------ entrada */
void ri_plano_liberar(ri_plano_t *o)
{
    if (o->ins) libera(o->ins);
    if (o->imed) libera(o->imed);
    memset(o, 0, sizeof *o);
}

int ri_aplanar(const ri_prog_t *p, const float (*uni)[4], int max_ins, ri_plano_t *o)
{
    memset(o, 0, sizeof *o);
    pl_t s;
    memset(&s, 0, sizeof s);
    s.p = p; s.uni = uni; s.o = o; s.max_ins = max_ins;
    s.base_sai = p->ntemp;
    s.nlat = (p->ntemp + p->nsai) * 4 + 1;
    s.ia0 = s.nlat - 1;
    s.prox = p->ntemp + p->nsai;
    s.lat = aloca((size_t)s.nlat * sizeof(pl_val_t));
    o->cins = max_ins > 0 ? max_ins : 1;
    o->ins = aloca((size_t)o->cins * sizeof(ri_ins_t));
    o->cimed = p->nimed + 32;
    o->imed = aloca((size_t)o->cimed * 16);
    if (!s.lat || !o->ins || !o->imed) {
        if (s.lat) libera(s.lat);
        ri_plano_liberar(o);
        copia_texto(o->motivo, "sin memoria", sizeof o->motivo);
        return 0;
    }
    if (p->nimed) memcpy(o->imed, p->imed, (size_t)p->nimed * 16);
    o->nimed = p->nimed;
    /* como la CPU: los temporales y las salidas empiezan a cero */
    for (int i = 0; i < s.nlat; i++) s.lat[i] = vk(0.0f);
    s.lat[s.ia0] = vk(0.0f);
    int esc = 0;
    bloco(&s, 0, p->nins, SEMPRE, NULL, &esc);
    /* las salidas, al final */
    for (int i = 0; i < p->nsai && !s.falhou; i++) {
        int m = s.sai_masc[i] & 15;
        if (p->sai[i].sem == RI_SEM_COR) m = 15;   /* gl_FragColor entero (lo no escrito vale 0, como en la CPU) */
        if (!m) continue;
        int r = s.base_sai + i;
        ri_ins_t I = ins0(RI_MOV, d_temp(i, m));
        I.d.arq = RI_SAI;
        ri_fonte_t f = f_reg(RI_TEMP, r, RI_SW_XYZW, 0);
        I.f[0] = mat(&s, &f, r, m);
        emitir(&s, &I);
    }
    libera(s.lat);
    o->ntemp = s.prox;
    if (s.falhou) { char m[96]; copia_texto(m, o->motivo, sizeof m); ri_plano_liberar(o); copia_texto(o->motivo, m, sizeof o->motivo); return 0; }
    ri_lin_morto(o->ins, &o->nins, o->ntemp);
    for (int i = 0; i < 8; i++) for (uint32_t b = o->dep[i]; b; b &= b - 1) o->ndep++;
    return 1;
}
