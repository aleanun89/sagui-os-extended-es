// SPDX-License-Identifier: GPL-3.0-only
/* sgl_r600.c - la RI de SaguiGL 2.0 (D475) al código máquina de las Radeon R6xx/R7xx: fase 3b, D491.
 *
 * Lo que sale es el formato de kernel/inc/r600_v4.h (cabecera + código); el driver (gpu3d_r600.c) lo comprueba y lo
 * copia a la VRAM. Diseño, a propósito sencillo (la política del mantenedor: un agrupado VLIW sencillo y correcto
 * vale más que uno óptimo y frágil):
 *
 *  - Cada instrucción de la RI se baja a «ranuras» (una operación escalar por canal: x, y, z, w y la «t» de las
 *    transcendentes) y forma un grupo VLIW. Una instrucción sola siempre cumple las reglas de lectura con el reparto
 *    fijo VEC_012 / SCL_210 (cada fuente lee en su ciclo un solo registro), salvo por las constantes y los literales:
 *    si no caben, esas fuentes se copian antes a un registro auxiliar. Después, el grupo de la instrucción siguiente
 *    se junta con el anterior si no usa nada de lo que este escribe, las ranuras están libres y las reglas de lectura
 *    (comprobadas como check_vector/check_scalar/reserve_cfile de Mesa, r600_asm.c) se siguen cumpliendo.
 *  - Uniformes en el «constant file» (DX9_CONSTS del estado base: lo mismo que usa v3, D457, probado en el dv7);
 *    inmediatos como literales del grupo (o las constantes 0, 1 y 0,5 del ALU).
 *  - Control de flujo como el camino TGSI de Mesa (r600_shader.c, emit_if/tgsi_else/tgsi_endif/tgsi_bgnloop/
 *    tgsi_endloop/tgsi_loop_brk_cont): IF = cláusula ALU_PUSH_BEFORE con PRED_SETNE + JUMP; ELSE; POP; bucles con
 *    LOOP_START_DX10 / LOOP_END / LOOP_BREAK / LOOP_CONTINUE. La pila, con la fórmula de callstack_update_max_depth
 *    (entradas de 8 en las de onda de 16 y 32, como la RV710; el hardware cuenta de 4 en 4) y una entrada de margen.
 *  - Texturas en cláusulas TEX (8 lecturas como mucho; una lectura que depende de otra abre cláusula nueva); cubos con
 *    CUBE + RECIP_IEEE + MULADD 1,5 (tgsi_tex de Mesa); derivadas con GET_GRADIENTS_H/V.
 *  - SIN/COS con la reducción de tgsi_setup_trig (en R7xx el seno es de «vueltas»: 2*pi*x; en R6xx, radianes de -pi a
 *    pi); a0 como tgsi_r600_arl + load_ar (FLOOR, FLT_TO_INT en la ranura t y MOVA_INT al empezar cada cláusula que lo
 *    usa; MOVA_GPR_INT en las R6xx que no son RV670); un grupo vacío tras escribir con índice (R6-06).
 *  - Lo que no se traduce (gl_PointCoord, demasiados registros, un programa que no cabe) devuelve -1 y ese programa va
 *    por la CPU sin más.
 * Números de instrucciones, campos y reglas: Mesa (src/gallium/drivers/r600: r600_sq.h, r600_isa.c, r600_asm.c,
 * r600_shader.c; MIT) y xf86-video-ati (r600_shader.h; MIT), solo valores y reglas; el código es propio. */
#include "sgl_r600.h"
#include "sgl2_base.h"

/* ---------------------------------------------------------------- números del ISA */
#define OP_ADD       0x00
#define OP_MUL       0x01
#define OP_MAX       0x03
#define OP_MIN       0x04
#define OP_SETE      0x08
#define OP_SETGT     0x09
#define OP_SETGE     0x0A
#define OP_SETNE     0x0B
#define OP_FRACT     0x10
#define OP_TRUNC     0x11
#define OP_FLOOR     0x14
#define OP_MOVA_INT  0x18
#define OP_MOV       0x19
#define OP_NOP       0x1A
#define OP_PRED_SETNE 0x23
#define OP_KILLGT    0x2D
#define OP_DOT4      0x50
#define OP_CUBE      0x52
#define OP_MOVA_GPR_INT 0x60
#define OP_EXP_IEEE  0x61
#define OP_LOG_IEEE  0x63
#define OP_RECIP_IEEE 0x66
#define OP_RSQ_IEEE  0x69
#define OP_FLT_TO_INT 0x6B
#define OP_SIN       0x6E
#define OP_COS       0x6F
#define OP3_MULADD   0x10
#define OP3_CNDGE    0x1A

#define SRC_0        248
#define SRC_1        249
#define SRC_05       252
#define SRC_LIT      253
#define SRC_CFILE    256

#define CF_NOP       0
#define CF_TEX       1
#define CF_VTX       2
#define CF_LOOP_START_DX10 6
#define CF_LOOP_CONTINUE 8
#define CF_LOOP_BREAK 9
#define CF_JUMP      10
#define CF_ELSE      13
#define CF_POP       14
#define CF_EXPORT    0x27
#define CF_EXPORT_DONE 0x28
#define CF_LOOP_END  5
#define CFA_ALU      8
#define CFA_PUSH_BEFORE 9

#define TEX_GRAD_H   0x07
#define TEX_GRAD_V   0x08
#define TEX_SAMPLE   0x10
#define TEX_SAMPLE_L 0x11
#define TEX_SAMPLE_LB 0x12
#define TEX_SAMPLE_LZ 0x13

#define EXP_PIXEL    0
#define EXP_POS      1
#define EXP_PARAM    2

#define SEL_X 0
#define SEL_Y 1
#define SEL_Z 2
#define SEL_W 3
#define SEL_0 4
#define SEL_1 5
#define SEL_M 7

#define F_UM      0x3F800000u
#define F_MEIO    0x3F000000u
#define F_1_5     0x3FC00000u
#define F_INV2PI  0x3E22F983u      /* 1 / (2 pi) */
#define F_2PI     0x40C90FDBu
#define F_MPI     0xC0490FDBu      /* -pi */

/* ---------------------------------------------------------------- estado de la traducción */
#define MAX_ALU   12288           /* palabras de ALU */
#define MAX_FETCH 2048            /* palabras de lecturas (4 por instrucción) */
#define MAX_CF    1024
#define MAX_NIV   48

typedef struct { uint16_t sel; uint8_t chan, neg, abs, rel; uint32_t lit; } op_t;
typedef struct {
    uint8_t  usada, op3, drel, clamp, wm, pred, idx;
    uint16_t op;
    uint8_t  ns, dst, ch;
    op_t     s[3];
} slot_t;
typedef struct { slot_t s[5]; uint8_t so; } grp_t;        /* so: el grupo no se junta con otros (PRED, MOVA, NOP, KILL) */

typedef struct { uint32_t w0, w1; int alu_off, fetch_off, tipo; } cf_t;   /* tipo 1: cláusula ALU, 2: lecturas */
typedef struct { int tipo, cf, cf_else; int brk[64], nbrk; } niv_t;

typedef struct {
    const ri_prog_t *p;
    const int *gen;
    int   r7, ondas8, r6_ar, fs;
    int   ent_gpr[RI_MAX_ENT], ent_desl, ent_ident;
    int   t_base, s_base, x_base, ngpr;
    int   pos_gpr, face_gpr;
    /* salida */
    uint32_t alu[MAX_ALU]; int nalu;
    uint32_t fet[MAX_FETCH]; int nfet;
    cf_t  cf[MAX_CF]; int ncf;
    /* cláusula abierta: 0 ninguna, 1 ALU, 2 TEX */
    int   cl, cl_ini, cl_n, cl_cf;
    int   ar_carregado, ar_valido;
    uint8_t tex_esc[128][4];       /* lo que escribió la cláusula TEX abierta */
    /* el grupo pendiente (aún sin emitir) */
    grp_t pend; int tem_pend;
    /* control de flujo */
    niv_t niv[MAX_NIV]; int nniv;
    int   push, loop, pilha_max;
    /* estadísticas */
    int   grupos, ranuras, ncl_alu, ncl_tex, nlit;
    int   erro;
    char  motivo[96];
    uint16_t vtx_pal[R6V4_MAX_ATRIB];
} tr_t;

static sgl_r600_est_t ultima;

static void falha(tr_t *t, const char *m)
{
    if (t->erro) return;
    t->erro = 1;
    copia_texto(t->motivo, m, sizeof t->motivo);
}

/* ---------------------------------------------------------------- reglas de lectura de un grupo */
/* VEC_012 para x..w (la fuente i en el ciclo i) y SCL_210 para la t (la fuente i en el ciclo 2 - i), como el
 * BANK_SWIZZLE 0 que emitimos; las del «constant file»: 4 lecturas (sel, canal) distintas en R6xx, 2 (sel, pareja
 * de canales) en R7xx; la t: 2 constantes como mucho y ningún registro en un ciclo anterior a ellas; 4 literales. */
static int grupo_ok(const grp_t *g, int r7, uint32_t lit[4], int *nlit)
{
    int hw[3][4], ka[4], kc[4], nk = 0, nl = 0;
    for (int c = 0; c < 3; c++) for (int k = 0; k < 4; k++) hw[c][k] = -1;
    for (int r = 0; r < 5; r++) {
        const slot_t *x = &g->s[r];
        if (!x->usada) continue;
        int consts = 0;
        for (int i = 0; i < x->ns; i++) {
            const op_t *s = &x->s[i];
            if (s->sel >= SRC_CFILE && s->sel < 512) {
                int el = r7 ? s->chan / 2 : s->chan, j = 0;
                while (j < nk && !(ka[j] == s->sel && kc[j] == el)) j++;
                if (j == nk) { if (nk == (r7 ? 2 : 4)) return 0; ka[nk] = s->sel; kc[nk] = el; nk++; }
                consts++;
            } else if (s->sel == SRC_LIT) {
                int j = 0;
                while (j < nl && lit[j] != s->lit) j++;
                if (j == nl) { if (nl == 4) return 0; lit[nl++] = s->lit; }
                consts++;
            } else if (s->sel >= SRC_0 && s->sel <= SRC_05) consts++;
        }
        if (r == 4 && consts > 2) return 0;
        for (int i = 0; i < x->ns; i++) {
            const op_t *s = &x->s[i];
            if (s->sel >= 128) continue;
            int ciclo = r == 4 ? 2 - i : i;
            if (r == 4 && ciclo < consts) return 0;
            if (r < 4 && i == 1 && s->sel == x->s[0].sel && s->chan == x->s[0].chan) continue;
            int *h = &hw[ciclo][s->chan & 3];
            if (*h == -1) *h = s->sel;
            else if (*h != s->sel) return 0;
        }
    }
    *nlit = nl;
    return 1;
}

/* ---------------------------------------------------------------- emisión de grupos y cláusulas */
static void cf_por(tr_t *t, uint32_t w0, uint32_t w1, int tipo, int alu_off, int fetch_off)
{
    if (t->ncf >= MAX_CF) { falha(t, "demasiadas instrucciones de flujo"); return; }
    t->cf[t->ncf++] = (cf_t){ w0, w1, alu_off, fetch_off, tipo };
}

static void fechar_clausula(tr_t *t)
{
    if (t->cl == 1 && t->cl_n) {
        /* CF_ALU_WORD1: COUNT (ranuras - 1) en 18, CF_INST en 26, BARRIER */
        t->cf[t->cl_cf].w1 = ((uint32_t)(t->cl_n - 1) << 18) | (t->cf[t->cl_cf].w1 & (0xFu << 26)) | (1u << 31);
    } else if (t->cl == 2 && t->cl_n) {
        uint32_t c = (uint32_t)t->cl_n - 1;
        t->cf[t->cl_cf].w1 = ((c & 7u) << 10) | ((c >> 3) << 19) | ((uint32_t)CF_TEX << 23) | (1u << 31);
    }
    t->cl = 0; t->cl_n = 0;
    t->ar_carregado = 0;
}

static void abrir_alu(tr_t *t, int tipo)
{
    fechar_clausula(t);
    t->cl = 1; t->cl_ini = t->nalu; t->cl_n = 0; t->cl_cf = t->ncf;
    cf_por(t, 0, (uint32_t)tipo << 26, 1, t->nalu, 0);
    t->ncl_alu++;
}

static int tam_grupo(const tr_t *t, const grp_t *g, int *nlit)
{
    uint32_t lit[4];
    int n = 0;
    for (int r = 0; r < 5; r++) if (g->s[r].usada) n++;
    if (!grupo_ok(g, t->r7, lit, nlit)) *nlit = 4;
    return n + (*nlit + 1) / 2;
}

static void grupo_escrever(tr_t *t, const grp_t *g)
{
    uint32_t lit[4];
    int nlit = 0;
    if (!grupo_ok(g, t->r7, lit, &nlit)) { falha(t, "grupo que no cumple las reglas de lectura (error interno)"); return; }
    int ult = -1, n = 0;
    for (int r = 0; r < 5; r++) if (g->s[r].usada) { ult = r; n++; }
    if (ult < 0) return;
    int pal = n + (nlit + 1) / 2;                 /* ranuras de 64 bits */
    if (t->nalu + 2 * pal > MAX_ALU) { falha(t, "el programa no cabe"); return; }
    for (int r = 0; r < 5; r++) {
        const slot_t *x = &g->s[r];
        if (!x->usada) continue;
        op_t s[3];
        for (int i = 0; i < 3; i++) {
            s[i] = i < x->ns ? x->s[i] : (op_t){ 0, 0, 0, 0, 0, 0 };
            if (s[i].sel == SRC_LIT) { int j = 0; while (lit[j] != s[i].lit) j++; s[i].chan = (uint8_t)j; }
        }
        uint32_t w0 = s[0].sel | (uint32_t)s[0].rel << 9 | (uint32_t)s[0].chan << 10 | (uint32_t)s[0].neg << 12 |
                      (uint32_t)s[1].sel << 13 | (uint32_t)s[1].rel << 22 | (uint32_t)s[1].chan << 23 | (uint32_t)s[1].neg << 25 |
                      (uint32_t)x->idx << 26 | (r == ult ? 1u << 31 : 0u);
        uint32_t w1;
        if (x->op3)
            w1 = s[2].sel | (uint32_t)s[2].rel << 9 | (uint32_t)s[2].chan << 10 | (uint32_t)s[2].neg << 12 | (uint32_t)x->op << 13;
        else
            w1 = (uint32_t)s[0].abs | (uint32_t)s[1].abs << 1 | (uint32_t)x->pred << 2 | (uint32_t)x->wm << 4 |
                 (uint32_t)x->op << (t->r7 ? 7 : 8);
        w1 |= (uint32_t)x->dst << 21 | (uint32_t)x->drel << 28 | (uint32_t)x->ch << 29 | (uint32_t)x->clamp << 31;
        t->alu[t->nalu++] = w0;
        t->alu[t->nalu++] = w1;
    }
    for (int i = 0; i < nlit; i++) t->alu[t->nalu++] = lit[i];
    if (nlit & 1) t->alu[t->nalu++] = 0;
    t->cl_n += pal;
    t->grupos++; t->ranuras += n; t->nlit += nlit;
}

static int usa_rel(const grp_t *g)
{
    for (int r = 0; r < 5; r++) {
        const slot_t *x = &g->s[r];
        if (!x->usada) continue;
        for (int i = 0; i < x->ns; i++) if (x->s[i].rel) return 1;
    }
    return 0;
}
static int escreve_rel(const grp_t *g)
{
    for (int r = 0; r < 5; r++) if (g->s[r].usada && g->s[r].drel) return 1;
    return 0;
}

static void grupo_mova(tr_t *t, grp_t *g)
{
    memset(g, 0, sizeof *g);
    slot_t *x = &g->s[0];
    x->usada = 1; x->ns = 1; x->s[0] = (op_t){ (uint16_t)(t->x_base + 4), 0, 0, 0, 0, 0 };
    if (t->r6_ar) x->op = OP_MOVA_GPR_INT;
    else { x->op = OP_MOVA_INT; x->idx = 4; }     /* INDEX_MODE_LOOP, como load_ar */
    g->so = 1;
}

/* Lleva un grupo a la cláusula ALU abierta (o a una nueva): con a0 cargado antes si lo usa, y un grupo vacío detrás si
 * escribe con índice. */
static void grupo_cl(tr_t *t, const grp_t *g)
{
    int nlit, tam = tam_grupo(t, g, &nlit), rel = usa_rel(g) || escreve_rel(g);
    if (rel && !t->ar_valido) { falha(t, "índice sin ARL antes"); return; }
    int extra = (rel && !t->ar_carregado ? 1 : 0) + (escreve_rel(g) ? 1 : 0);
    if (t->cl != 1 || t->cl_n + tam + extra > 120) abrir_alu(t, CFA_ALU);
    if (rel && !t->ar_carregado) {
        grp_t m;
        grupo_mova(t, &m);
        grupo_escrever(t, &m);
        t->ar_carregado = 1;
    }
    grupo_escrever(t, g);
    if (escreve_rel(g)) {
        grp_t n;
        memset(&n, 0, sizeof n);
        n.s[0].usada = 1; n.s[0].op = OP_NOP; n.s[0].ns = 0;
        grupo_escrever(t, &n);
    }
}

static void fluxo_pend(tr_t *t)
{
    if (!t->tem_pend) return;
    t->tem_pend = 0;
    grupo_cl(t, &t->pend);
}

/* ¿Se puede juntar «g» con el pendiente? Que no lea lo que el pendiente escribe, ranuras libres, sin índices y con las
 * reglas de lectura cumplidas. */
static int juntar(tr_t *t, const grp_t *g, grp_t *res)
{
    const grp_t *a = &t->pend;
    if (a->so || g->so || usa_rel(a) || usa_rel(g) || escreve_rel(a) || escreve_rel(g)) return 0;
    for (int r = 0; r < 5; r++) if (a->s[r].usada && g->s[r].usada) return 0;
    for (int r = 0; r < 5; r++) {
        const slot_t *y = &g->s[r];
        if (!y->usada) continue;
        for (int q = 0; q < 5; q++) {
            const slot_t *x = &a->s[q];
            if (!x->usada || !x->wm) continue;
            for (int i = 0; i < y->ns; i++) if (y->s[i].sel == x->dst && y->s[i].chan == x->ch) return 0;
            if (y->wm && y->dst == x->dst && y->ch == x->ch) return 0;
        }
    }
    *res = *a;
    for (int r = 0; r < 5; r++) if (g->s[r].usada) res->s[r] = g->s[r];
    uint32_t lit[4];
    int nl;
    return grupo_ok(res, t->r7, lit, &nl);
}

/* Un grupo nuevo: se junta con el pendiente si se puede; si no, el pendiente va a la cláusula (grupo_cl abre la
 * cláusula ALU cuando hace falta: nunca queda una vacía) y este pasa a ser el pendiente. */
static void grupo(tr_t *t, const grp_t *g)
{
    if (t->erro) return;
    grp_t j;
    if (t->tem_pend && juntar(t, g, &j)) { t->pend = j; return; }
    fluxo_pend(t);
    t->pend = *g; t->tem_pend = 1;
}

/* ---------------------------------------------------------------- operandos */
static op_t o_gpr(int r, int c) { op_t o = { (uint16_t)r, (uint8_t)(c & 3), 0, 0, 0, 0 }; return o; }
static op_t o_esp(int sel) { op_t o = { (uint16_t)sel, 0, 0, 0, 0, 0 }; return o; }
static op_t o_lit(uint32_t v)
{
    if (v == 0) return o_esp(SRC_0);
    if (v == 0x80000000u) { op_t o = o_esp(SRC_0); o.neg = 1; return o; }
    if (v == F_UM) return o_esp(SRC_1);
    if (v == (F_UM | 0x80000000u)) { op_t o = o_esp(SRC_1); o.neg = 1; return o; }
    if (v == F_MEIO) return o_esp(SRC_05);
    if (v == (F_MEIO | 0x80000000u)) { op_t o = o_esp(SRC_05); o.neg = 1; return o; }
    op_t o = { SRC_LIT, 0, 0, 0, 0, v };
    return o;
}
static op_t o_neg(op_t o) { if (o.sel == SRC_LIT) o.lit ^= 0x80000000u; else o.neg ^= 1; return o; }

static uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }

/* El GPR de un registro de la RI (fuente o destino); -1 si no tiene. */
static int gpr_de(tr_t *t, int arq, int ind)
{
    switch (arq) {
    case RI_TEMP: return t->t_base + ind;
    case RI_SAI:  return t->s_base + ind;
    case RI_ENT:  return ind < RI_MAX_ENT ? t->ent_gpr[ind] : -1;
    }
    return -1;
}

/* El operando de la componente c (ya pasada por el swizzle) de una fuente de la RI. */
static op_t fonte(tr_t *t, const ri_fonte_t *f, int c)
{
    int sw = RI_SW_C(f->sw, c);
    op_t o = { 0, (uint8_t)sw, 0, 0, 0, 0 };
    switch (f->arq) {
    case RI_UNI:
        o.sel = (uint16_t)(SRC_CFILE + f->ind); o.rel = f->rel;
        if (f->ind >= 256) falha(t, "uniforme fuera del banco");
        break;
    case RI_IMED: {
        if (f->rel || f->ind >= t->p->nimed) { falha(t, "inmediato con índice"); return o; }
        float v = t->p->imed[f->ind][sw];
        if (f->mod & RI_ABS) v = v < 0 ? -v : v;
        if (f->mod & RI_NEG) v = -v;
        return o_lit(fbits(v));
    }
    case RI_TEMP: case RI_ENT: case RI_SAI: {
        int g = gpr_de(t, f->arq, f->ind);
        if (g < 0) { falha(t, "registro sin GPR"); return o; }
        if (f->rel && f->arq == RI_ENT && !t->ent_ident) { falha(t, "entrada con índice"); return o; }
        o.sel = (uint16_t)g; o.rel = f->rel;
        break;
    }
    default:
        falha(t, "fuente desconocida");
        return o;
    }
    o.abs = (f->mod & RI_ABS) ? 1 : 0;
    o.neg = (f->mod & RI_NEG) ? 1 : 0;
    return o;
}

static int fonte_e_gpr_puro(const ri_fonte_t *f)
{
    return (f->arq == RI_TEMP || f->arq == RI_ENT || f->arq == RI_SAI) && !f->mod && !f->rel;
}

/* ---------------------------------------------------------------- bajar las instrucciones */
static slot_t *ranura(grp_t *g, int r, int op, int ns, int dst, int ch)
{
    slot_t *x = &g->s[r];
    memset(x, 0, sizeof *x);
    x->usada = 1; x->op = (uint16_t)op; x->ns = (uint8_t)ns; x->dst = (uint8_t)dst; x->ch = (uint8_t)ch; x->wm = 1;
    return x;
}

/* dst.c = MOV de un operando (sat si se pide), en la ranura de su canal. */
static void mov1(tr_t *t, int dst, int c, op_t o, int sat)
{
    grp_t g;
    memset(&g, 0, sizeof g);
    slot_t *x = ranura(&g, c, OP_MOV, 1, dst, c);
    x->s[0] = o; x->clamp = (uint8_t)sat;
    grupo(t, &g);
}

/* Copia la fuente k de la instrucción (las cuatro componentes ya con swizzle y modificadores) a un auxiliar; devuelve
 * una fuente de la RI que lo lee tal cual. */
static ri_fonte_t a_auxiliar(tr_t *t, const ri_ins_t *I, int k, int aux)
{
    int r = t->x_base + aux;
    grp_t g;
    memset(&g, 0, sizeof g);
    for (int c = 0; c < 4; c++) { slot_t *x = ranura(&g, c, OP_MOV, 1, r, c); x->s[0] = fonte(t, &I->f[k], c); }
    uint32_t lit[4];
    int nl;
    if (!grupo_ok(&g, t->r7, lit, &nl)) {   /* imposible con una fuente (4 literales como mucho), pero por si acaso */
        for (int c = 0; c < 4; c++) mov1(t, r, c, fonte(t, &I->f[k], c), 0);
    } else grupo(t, &g);
    ri_fonte_t f = { RI_TEMP, RI_SW_XYZW, 0, 0, 0 };
    f.ind = (uint16_t)(r - t->t_base);
    return f;
}

/* Operaciones por componente: una ranura por canal de la máscara. */
typedef struct { int op, op3, ns, perm[3]; } pc_t;
static int pc_de(int riop, pc_t *o)
{
    o->op3 = 0; o->perm[0] = 0; o->perm[1] = 1; o->perm[2] = 2;
    switch (riop) {
    case RI_MOV:  o->op = OP_MOV; o->ns = 1; return 1;
    case RI_ADD:  o->op = OP_ADD; o->ns = 2; return 1;
    case RI_MUL:  o->op = OP_MUL; o->ns = 2; return 1;
    case RI_MAD:  o->op = OP3_MULADD; o->op3 = 1; o->ns = 3; return 1;
    case RI_MIN:  o->op = OP_MIN; o->ns = 2; return 1;
    case RI_MAX:  o->op = OP_MAX; o->ns = 2; return 1;
    case RI_FLR:  o->op = OP_FLOOR; o->ns = 1; return 1;
    case RI_FRC:  o->op = OP_FRACT; o->ns = 1; return 1;
    case RI_TRUNC: o->op = OP_TRUNC; o->ns = 1; return 1;
    case RI_SLT:  o->op = OP_SETGT; o->ns = 2; o->perm[0] = 1; o->perm[1] = 0; return 1;   /* a < b = b > a */
    case RI_SGE:  o->op = OP_SETGE; o->ns = 2; return 1;
    case RI_SEQ:  o->op = OP_SETE; o->ns = 2; return 1;
    case RI_SNE:  o->op = OP_SETNE; o->ns = 2; return 1;
    case RI_CMP:  o->op = OP3_CNDGE; o->op3 = 1; o->ns = 3; o->perm[0] = 0; o->perm[1] = 2; o->perm[2] = 1; return 1;   /* a<0?b:c = a>=0?c:b */
    }
    return 0;
}

/* El destino de la instrucción como GPR (con índice si lo lleva). */
static int dest_gpr(tr_t *t, const ri_dest_t *d, int *rel)
{
    int g = gpr_de(t, d->arq, d->ind);
    if (g < 0 || (d->arq != RI_TEMP && d->arq != RI_SAI)) { falha(t, "destino desconocido"); return 0; }
    *rel = d->rel;
    return g;
}

/* Un grupo de una operación por componente; si las fuentes no caben en las reglas, las constantes y literales van
 * antes a auxiliares (y, sin esas, siempre cabe: cada fuente lee un solo registro en su ciclo). */
static void op_componentes(tr_t *t, const ri_ins_t *I0, const pc_t *pc)
{
    ri_ins_t I = *I0;
    int rel, dst = dest_gpr(t, &I.d, &rel);
    for (int tentativa = 0; tentativa < 2; tentativa++) {
        grp_t g;
        memset(&g, 0, sizeof g);
        for (int c = 0; c < 4; c++) {
            if (!(I.d.masc & (1 << c))) continue;
            slot_t *x = ranura(&g, c, pc->op, pc->ns, dst, c);
            x->op3 = (uint8_t)pc->op3; x->clamp = I.d.sat; x->drel = (uint8_t)rel;
            for (int i = 0; i < pc->ns; i++) x->s[i] = fonte(t, &I.f[pc->perm[i]], c);
        }
        /* MULADD y CNDGE (OP3) no tienen valor absoluto: esas fuentes pasan por un auxiliar */
        int abs3 = 0;
        if (pc->op3) for (int k = 0; k < 3; k++) if (I.f[k].mod & RI_ABS) abs3 |= 1 << k;
        uint32_t lit[4];
        int nl;
        if (!abs3 && grupo_ok(&g, t->r7, lit, &nl)) { grupo(t, &g); return; }
        if (tentativa) { falha(t, "instrucción que no cabe en un grupo (error interno)"); return; }
        for (int k = 0; k < pc->ns; k++) {
            const ri_fonte_t *f = &I.f[k];
            if ((abs3 & (1 << k)) || f->arq == RI_UNI || f->arq == RI_IMED) I.f[k] = a_auxiliar(t, &I, k, k);
        }
    }
}

static void op_dot(tr_t *t, const ri_ins_t *I0, int n)
{
    ri_ins_t I = *I0;
    int rel, dst = dest_gpr(t, &I.d, &rel);
    for (int tentativa = 0; tentativa < 2; tentativa++) {
        grp_t g;
        memset(&g, 0, sizeof g);
        for (int c = 0; c < 4; c++) {
            slot_t *x = ranura(&g, c, OP_DOT4, 2, dst, c);
            x->wm = (I.d.masc >> c) & 1; x->clamp = I.d.sat; x->drel = (uint8_t)rel;
            if (c < n) { x->s[0] = fonte(t, &I.f[0], c); x->s[1] = fonte(t, &I.f[1], c); }
            else { x->s[0] = o_esp(SRC_0); x->s[1] = o_esp(SRC_0); }
        }
        uint32_t lit[4];
        int nl;
        if (grupo_ok(&g, t->r7, lit, &nl)) { grupo(t, &g); return; }
        if (tentativa) { falha(t, "producto escalar que no cabe (error interno)"); return; }
        for (int k = 0; k < 2; k++) if (I.f[k].arq == RI_UNI || I.f[k].arq == RI_IMED) I.f[k] = a_auxiliar(t, &I, k, k);
    }
}

/* Una transcendente en la ranura t: dst.c = op(o) (y luego MOV a los demás canales de la máscara). */
static void trans(tr_t *t, int op, int dst, int c, op_t o, int sat, int rel)
{
    grp_t g;
    memset(&g, 0, sizeof g);
    slot_t *x = ranura(&g, 4, op, 1, dst, c);
    x->s[0] = o; x->clamp = (uint8_t)sat; x->drel = (uint8_t)rel;
    grupo(t, &g);
}

/* El resultado escalar en X3.x, copiado a los canales de la máscara del destino. */
static void escalar_fim(tr_t *t, const ri_ins_t *I, int op, op_t o)
{
    int rel, dst = dest_gpr(t, &I->d, &rel);
    if (rel || I->d.masc == 0) {
        int x3 = t->x_base + 3;
        trans(t, op, x3, 0, o, 0, 0);
        if (!I->d.masc) return;
        grp_t g;
        memset(&g, 0, sizeof g);
        for (int c = 0; c < 4; c++) {
            if (!(I->d.masc & (1 << c))) continue;
            slot_t *x = ranura(&g, c, OP_MOV, 1, dst, c);
            x->s[0] = o_gpr(x3, 0); x->clamp = I->d.sat; x->drel = (uint8_t)rel;
        }
        grupo(t, &g);
        return;
    }
    int c0 = 0;
    while (!(I->d.masc & (1 << c0))) c0++;
    trans(t, op, dst, c0, o, I->d.sat, 0);
    if (I->d.masc == (1 << c0)) return;
    grp_t g;
    memset(&g, 0, sizeof g);
    for (int c = 0; c < 4; c++) {
        if (c == c0 || !(I->d.masc & (1 << c))) continue;
        slot_t *x = ranura(&g, c, OP_MOV, 1, dst, c);
        x->s[0] = o_gpr(dst, c0);
    }
    grupo(t, &g);
}

static void op_escalar(tr_t *t, const ri_ins_t *I)
{
    op_t a = fonte(t, &I->f[0], 0);
    int x3 = t->x_base + 3;
    switch (I->op) {
    case RI_RCP: escalar_fim(t, I, OP_RECIP_IEEE, a); return;
    case RI_RSQ: a.neg = 0; a.abs = 1; if (a.sel == SRC_LIT) { a.lit &= 0x7FFFFFFFu; a.abs = 0; } escalar_fim(t, I, OP_RSQ_IEEE, a); return;
    case RI_EX2: escalar_fim(t, I, OP_EXP_IEEE, a); return;
    case RI_LG2: escalar_fim(t, I, OP_LOG_IEEE, a); return;
    case RI_POW: {
        trans(t, OP_LOG_IEEE, x3, 0, a, 0, 0);                 /* X3.x = log2(a) */
        grp_t g;
        memset(&g, 0, sizeof g);
        slot_t *x = ranura(&g, 0, OP_MUL, 2, x3, 0);          /* X3.x *= b */
        x->s[0] = o_gpr(x3, 0); x->s[1] = fonte(t, &I->f[1], 0);
        grupo(t, &g);
        escalar_fim(t, I, OP_EXP_IEEE, o_gpr(x3, 0));
        return;
    }
    case RI_SIN: case RI_COS: {
        /* X3.x = fract(a / 2pi + 0,5); R7xx: - 0,5 (vueltas); R6xx: * 2pi - pi (radianes) */
        grp_t g;
        memset(&g, 0, sizeof g);
        slot_t *x = ranura(&g, 0, OP3_MULADD, 3, x3, 0);
        x->op3 = 1; x->s[0] = a; x->s[1] = o_lit(F_INV2PI); x->s[2] = o_esp(SRC_05);
        uint32_t lit[4];
        int nl;
        if (!grupo_ok(&g, t->r7, lit, &nl) || a.abs) {        /* una constante y un literal en la misma: por un auxiliar */
            ri_fonte_t f = a_auxiliar(t, I, 0, 0);
            x->s[0] = fonte(t, &f, 0);
        }
        grupo(t, &g);
        memset(&g, 0, sizeof g);
        x = ranura(&g, 0, OP_FRACT, 1, x3, 0); x->s[0] = o_gpr(x3, 0);
        grupo(t, &g);
        memset(&g, 0, sizeof g);
        x = ranura(&g, 0, OP3_MULADD, 3, x3, 0);
        x->op3 = 1; x->s[0] = o_gpr(x3, 0);
        if (t->r7) { x->s[1] = o_esp(SRC_1); x->s[2] = o_neg(o_esp(SRC_05)); }
        else { x->s[1] = o_lit(F_2PI); x->s[2] = o_lit(F_MPI); }
        grupo(t, &g);
        escalar_fim(t, I, I->op == RI_SIN ? OP_SIN : OP_COS, o_gpr(x3, 0));
        return;
    }
    }
}

/* a0 = floor(x) a X4.x como entero (FLOOR + FLT_TO_INT en t); MOVA en cada cláusula que lo use. */
static void op_arl(tr_t *t, const ri_ins_t *I)
{
    int x4 = t->x_base + 4;
    grp_t g;
    memset(&g, 0, sizeof g);
    slot_t *x = ranura(&g, 0, OP_FLOOR, 1, x4, 0);
    x->s[0] = fonte(t, &I->f[0], 0);
    grupo(t, &g);
    trans(t, OP_FLT_TO_INT, x4, 0, o_gpr(x4, 0), 0, 0);
    fluxo_pend(t);
    t->ar_valido = 1; t->ar_carregado = 0;
}

/* ---------------------------------------------------------------- lecturas de textura */
static void tex_emitir(tr_t *t, uint32_t inst, int res, int samp, int src, const int ssel[4], int dst, const int dsel[4])
{
    fluxo_pend(t);
    /* cláusula TEX: nueva si no hay, si está llena o si esta lectura usa algo que escribió otra de la misma */
    int dep = 0;
    if (t->cl == 2) for (int c = 0; c < 4; c++) if (ssel[c] < 4 && t->tex_esc[src][ssel[c]]) dep = 1;
    if (t->cl != 2 || t->cl_n >= 8 || dep) {
        fechar_clausula(t);
        t->cl = 2; t->cl_n = 0; t->cl_cf = t->ncf;
        memset(t->tex_esc, 0, sizeof t->tex_esc);
        cf_por(t, 0, 0, 2, 0, t->nfet);
        t->ncl_tex++;
    }
    if (t->nfet + 4 > MAX_FETCH) { falha(t, "demasiadas lecturas de textura"); return; }
    uint32_t *w = &t->fet[t->nfet];
    w[0] = inst | (1u << 7) | ((uint32_t)res << 8) | ((uint32_t)src << 16);                  /* FETCH_WHOLE_QUAD */
    w[1] = (uint32_t)dst | (uint32_t)dsel[0] << 9 | (uint32_t)dsel[1] << 12 | (uint32_t)dsel[2] << 15 | (uint32_t)dsel[3] << 18 |
           (0xFu << 28);                                                                     /* coordenadas normalizadas */
    w[2] = (uint32_t)samp << 15 | (uint32_t)ssel[0] << 20 | (uint32_t)ssel[1] << 23 | (uint32_t)ssel[2] << 26 | (uint32_t)ssel[3] << 29;
    w[3] = 0;
    t->nfet += 4;
    t->cl_n++;
    for (int c = 0; c < 4; c++) if (dsel[c] != SEL_M) t->tex_esc[dst][c] = 1;
}

/* El destino de una lectura: el GPR (o X3 si hay que saturar o lleva índice; luego un MOV). */
static void tex_destino(tr_t *t, const ri_ins_t *I, int *dst, int dsel[4], int *via_aux)
{
    int rel, d = dest_gpr(t, &I->d, &rel);
    *via_aux = rel || I->d.sat;
    *dst = *via_aux ? t->x_base + 3 : d;
    for (int c = 0; c < 4; c++) dsel[c] = (I->d.masc >> c) & 1 ? c : SEL_M;
}
static void tex_fim(tr_t *t, const ri_ins_t *I, int via_aux)
{
    if (!via_aux) return;
    int rel, d = dest_gpr(t, &I->d, &rel);
    grp_t g;
    memset(&g, 0, sizeof g);
    for (int c = 0; c < 4; c++) {
        if (!(I->d.masc & (1 << c))) continue;
        slot_t *x = ranura(&g, c, OP_MOV, 1, d, c);
        x->s[0] = o_gpr(t->x_base + 3, c); x->clamp = I->d.sat; x->drel = (uint8_t)rel;
    }
    grupo(t, &g);
}

static void op_tex(tr_t *t, const ri_ins_t *I)
{
    int amost = I->f[1].ind;
    if (I->f[1].arq != RI_AMOST || amost >= R6V4_MAX_AMOST) { falha(t, "sampler fuera de rango"); return; }
    int res = t->fs ? amost : R6V4_RES_TEX_VS + amost, cubo = I->tex == RI_TEX_CUBO;
    uint32_t inst = I->op == RI_TXB ? TEX_SAMPLE_LB : I->op == RI_TXL ? TEX_SAMPLE_L : t->fs ? TEX_SAMPLE : TEX_SAMPLE_LZ;
    if (!t->fs && I->op == RI_TXB) inst = TEX_SAMPLE_LZ;   /* en vértices no hay sesgo (GLSL no lo deja) */
    ri_fonte_t f = I->f[0];
    int ssel[4], dst, dsel[4], aux;
    if (!cubo) {
        int src;
        if (fonte_e_gpr_puro(&f)) {
            src = gpr_de(t, f.arq, f.ind);
            for (int c = 0; c < 4; c++) ssel[c] = RI_SW_C(f.sw, c);
        } else {
            ri_fonte_t a = a_auxiliar(t, I, 0, 0);
            src = t->x_base + 0;
            (void)a;
            for (int c = 0; c < 4; c++) ssel[c] = c;
        }
        if (inst == TEX_SAMPLE || inst == TEX_SAMPLE_LZ) { ssel[2] = SEL_0; ssel[3] = SEL_1; }
        else ssel[2] = SEL_0;
        tex_destino(t, I, &dst, dsel, &aux);
        tex_emitir(t, inst, res, amost, src, ssel, dst, dsel);
        tex_fim(t, I, aux);
        return;
    }
    /* cubo (tgsi_tex de Mesa): X1 = CUBE(c.zzxy, c.yxzz); X1.z = 1/|X1.z|; X1.xy = X1.xy * X1.z + 1,5; X1.z = c.w (lod) */
    int cr;
    if (fonte_e_gpr_puro(&f)) cr = gpr_de(t, f.arq, f.ind);
    else { a_auxiliar(t, I, 0, 0); cr = t->x_base + 0; f = (ri_fonte_t){ RI_TEMP, RI_SW_XYZW, 0, 0, (uint16_t)(cr - t->t_base) }; }
    int x1 = t->x_base + 1;
    static const int s0[4] = { 2, 2, 0, 1 }, s1[4] = { 1, 0, 2, 2 };
    grp_t g;
    memset(&g, 0, sizeof g);
    for (int c = 0; c < 4; c++) {
        slot_t *x = ranura(&g, c, OP_CUBE, 2, x1, c);
        x->s[0] = o_gpr(cr, RI_SW_C(f.sw, s0[c])); x->s[1] = o_gpr(cr, RI_SW_C(f.sw, s1[c]));
    }
    grupo(t, &g);
    op_t az = o_gpr(x1, 2);
    az.abs = 1;
    trans(t, OP_RECIP_IEEE, x1, 2, az, 0, 0);
    memset(&g, 0, sizeof g);
    for (int c = 0; c < 2; c++) {
        slot_t *x = ranura(&g, c, OP3_MULADD, 3, x1, c);
        x->op3 = 1; x->s[0] = o_gpr(x1, c); x->s[1] = o_gpr(x1, 2); x->s[2] = o_lit(F_1_5);
    }
    if (inst != TEX_SAMPLE && inst != TEX_SAMPLE_LZ) { slot_t *x = ranura(&g, 2, OP_MOV, 1, x1, 2); x->s[0] = o_gpr(cr, RI_SW_C(f.sw, 3)); }
    grupo(t, &g);
    ssel[0] = SEL_Y; ssel[1] = SEL_X; ssel[2] = SEL_W; ssel[3] = SEL_Z;
    tex_destino(t, I, &dst, dsel, &aux);
    tex_emitir(t, inst, res, amost, x1, ssel, dst, dsel);
    tex_fim(t, I, aux);
}

static void op_deriv(tr_t *t, const ri_ins_t *I)
{
    int src, ssel[4], dst, dsel[4], aux;
    if (fonte_e_gpr_puro(&I->f[0])) {
        src = gpr_de(t, I->f[0].arq, I->f[0].ind);
        for (int c = 0; c < 4; c++) ssel[c] = RI_SW_C(I->f[0].sw, c);
    } else {
        a_auxiliar(t, I, 0, 0);
        src = t->x_base + 0;
        for (int c = 0; c < 4; c++) ssel[c] = c;
    }
    tex_destino(t, I, &dst, dsel, &aux);
    tex_emitir(t, I->op == RI_DDX ? TEX_GRAD_H : TEX_GRAD_V, 0, 0, src, ssel, dst, dsel);
    tex_fim(t, I, aux);
}

/* ---------------------------------------------------------------- control de flujo */
static void pilha_atualizar(tr_t *t, int push_vpm)
{
    int ent = t->ondas8 ? 8 : 4;
    int el = t->loop * ent + t->push;
    if (push_vpm || t->push > 0) el += 2;     /* R6xx/R7xx: con PUSH, 2 elementos para las máscaras */
    if (push_vpm || t->push > 0) el += 1;     /* el de más que Mesa pone en Evergreen: aquí, de margen */
    int e = (el + 3) / 4;
    if (e > t->pilha_max) t->pilha_max = e;
}

static int cf_flux(tr_t *t, int inst, int pop)
{
    fluxo_pend(t);
    fechar_clausula(t);
    int i = t->ncf;
    cf_por(t, 0, (uint32_t)pop | ((uint32_t)inst << 23) | (1u << 31), 0, 0, 0);
    return i;
}
static void cf_addr(tr_t *t, int i, int addr) { if (i >= 0 && i < t->ncf) t->cf[i].w0 = (uint32_t)addr; }

static void op_if(tr_t *t, const ri_ins_t *I)
{
    if (t->nniv >= MAX_NIV) { falha(t, "demasiado anidamiento"); return; }
    fluxo_pend(t);
    ri_ins_t J = *I;
    op_t c = fonte(t, &J.f[0], 0);
    if (c.rel) { J.f[0] = a_auxiliar(t, &J, 0, 0); fluxo_pend(t); c = fonte(t, &J.f[0], 0); }
    abrir_alu(t, CFA_PUSH_BEFORE);
    grp_t g;
    memset(&g, 0, sizeof g);
    slot_t *x = ranura(&g, 0, OP_PRED_SETNE, 2, t->x_base + 3, 0);
    x->wm = 0; x->pred = 3; x->s[0] = c; x->s[1] = o_esp(SRC_0);   /* UPDATE_EXECUTE_MASK y UPDATE_PRED */
    g.so = 1;
    grupo_escrever(t, &g);
    t->push++;
    pilha_atualizar(t, 1);
    int j = cf_flux(t, CF_JUMP, 0);
    t->niv[t->nniv++] = (niv_t){ 1, j, -1, { 0 }, 0 };
}

static void op_else(tr_t *t)
{
    if (!t->nniv || t->niv[t->nniv - 1].tipo != 1) { falha(t, "ELSE sin IF"); return; }
    niv_t *n = &t->niv[t->nniv - 1];
    int e = cf_flux(t, CF_ELSE, 1);
    cf_addr(t, n->cf, e);                    /* el JUMP va al ELSE (sin quitar nada de la pila) */
    n->cf_else = e;
}

static void op_endif(tr_t *t)
{
    if (!t->nniv || t->niv[t->nniv - 1].tipo != 1) { falha(t, "ENDIF sin IF"); return; }
    niv_t *n = &t->niv[--t->nniv];
    int p = cf_flux(t, CF_POP, 1);
    cf_addr(t, p, p + 1);
    if (n->cf_else < 0) {
        cf_addr(t, n->cf, p + 1);            /* sin ELSE: el JUMP salta detrás del POP y quita la entrada */
        t->cf[n->cf].w1 = (t->cf[n->cf].w1 & ~7u) | 1u;
    } else cf_addr(t, n->cf_else, p + 1);
    t->push--;
}

static void op_bgnloop(tr_t *t)
{
    if (t->nniv >= MAX_NIV) { falha(t, "demasiado anidamiento"); return; }
    int s = cf_flux(t, CF_LOOP_START_DX10, 0);
    t->loop++;
    pilha_atualizar(t, 0);
    t->niv[t->nniv++] = (niv_t){ 2, s, -1, { 0 }, 0 };
}

static void op_brkcont(tr_t *t, int brk)
{
    int k = t->nniv - 1;
    while (k >= 0 && t->niv[k].tipo != 2) k--;
    if (k < 0) { falha(t, "BRK fuera de un bucle"); return; }
    int i = cf_flux(t, brk ? CF_LOOP_BREAK : CF_LOOP_CONTINUE, 0);
    if (t->niv[k].nbrk >= 64) { falha(t, "demasiados BRK en un bucle"); return; }
    t->niv[k].brk[t->niv[k].nbrk++] = i;
}

static void op_endloop(tr_t *t)
{
    if (!t->nniv || t->niv[t->nniv - 1].tipo != 2) { falha(t, "ENDLOOP sin BGNLOOP"); return; }
    niv_t *n = &t->niv[--t->nniv];
    int e = cf_flux(t, CF_LOOP_END, 0);
    cf_addr(t, e, n->cf + 1);                /* LOOP_END: detrás del LOOP_START */
    cf_addr(t, n->cf, e + 1);                /* LOOP_START: detrás del LOOP_END */
    for (int i = 0; i < n->nbrk; i++) cf_addr(t, n->brk[i], e);
    t->loop--;
}

static void op_kill(tr_t *t)
{
    grp_t g;
    memset(&g, 0, sizeof g);
    slot_t *x = ranura(&g, 0, OP_KILLGT, 2, t->x_base + 3, 0);    /* 0 > -1: mata las vías activas (tgsi_kill) */
    x->wm = 0; x->s[0] = o_esp(SRC_0); x->s[1] = o_neg(o_esp(SRC_1));
    g.so = 1;
    grupo(t, &g);
}

/* ---------------------------------------------------------------- montaje */
static void cf_exp(tr_t *t, int base, int tipo, int gpr, const int sw[4], int done, int fim)
{
    fluxo_pend(t);
    fechar_clausula(t);
    uint32_t w0 = (uint32_t)base | (uint32_t)tipo << 13 | (uint32_t)gpr << 15;
    uint32_t w1 = (uint32_t)sw[0] | (uint32_t)sw[1] << 3 | (uint32_t)sw[2] << 6 | (uint32_t)sw[3] << 9 |
                  (fim ? 1u << 21 : 0u) | (uint32_t)(done ? CF_EXPORT_DONE : CF_EXPORT) << 23 | (1u << 31);
    cf_por(t, w0, w1, 0, 0, 0);
}

static int ent_sem(const ri_prog_t *p, int r) { return p->ent[r].sem; }

int sgl_r600_gerar(const ri_prog_t *p, const int *gen, unsigned caps, void *saida, int max, char *erro, int max_erro)
{
    static tr_t T;
    tr_t *t = &T;
    memset(t, 0, sizeof *t);
    t->p = p; t->gen = gen; t->fs = p->tipo == 1;
    int fam = (int)R6V4_CAPS_FAMILIA(caps);
    t->r7 = (caps & R6V4_CAPS_R7) != 0;
    /* onda de 16 o 32 (RV610/620, RS780/880, RV630/635, RV730, RV710): entradas de la pila de 8 (stack_entry_size) */
    t->ondas8 = fam == 1 || fam == 3 || fam == 5 || fam == 6 || fam == 8;
    t->r6_ar = !t->r7 && fam != 7;           /* AR_HANDLE_RV6XX salvo la RV670 */
    #define SAIR(m) do { falha(t, (m)); goto fim; } while (0)
    if (p->nent > RI_MAX_ENT || p->nsai > RI_MAX_SAI || p->nuni > 256 || p->namost > R6V4_MAX_AMOST) SAIR("demasiados registros");
    for (int r = 0; r < p->nent; r++) t->ent_gpr[r] = -1;
    t->pos_gpr = t->face_gpr = R6V4_NADA;
    r6v4_cab_t cab;
    memset(&cab, 0, sizeof cab);
    cab.magia = R6V4_MAGIA; cab.versao = R6V4_VERSAO; cab.tipo = t->fs ? 1u : 0u;
    cab.flags = (t->r7 ? R6V4_F_R7 : 0) | (p->usa_kill ? R6V4_F_KILL : 0);
    for (int k = 0; k < R6V4_MAX_ATRIB; k++) cab.vtx_pal[k] = 0xFFFF;
    int prox;
    if (!t->fs) {
        if (p->nent > R6V4_MAX_ATRIB) SAIR("demasiados atributos");
        for (int r = 0; r < p->nent; r++) t->ent_gpr[r] = 1 + r;
        t->ent_ident = 1;
        prox = 1 + p->nent;
        cab.natrib = (unsigned)p->nent;
    } else {
        /* fragmentos: la entrada r en el GPR r (como el camino TGSI de Mesa: gl_FragCoord y gl_FrontFacing también son
         * entradas del SPI, con su GPR en el mismo orden) */
        if (p->nent > R6V4_MAX_PARAM) SAIR("demasiadas entradas");
        for (int r = 0; r < p->nent; r++) {
            int s = ent_sem(p, r);
            t->ent_gpr[r] = r;
            if (s == RI_SEM_PONTO_COORD) SAIR("gl_PointCoord no se traduce (los puntos van por la CPU)");
            if (s == RI_SEM_POSICAO) { if (t->pos_gpr != R6V4_NADA) SAIR("dos gl_FragCoord"); t->pos_gpr = r; cab.sem[r] = 0; }
            else if (s == RI_SEM_FACE) { if (t->face_gpr != R6V4_NADA) SAIR("dos gl_FrontFacing"); t->face_gpr = r; cab.sem[r] = 0; }
            else if (s == RI_SEM_GENERICO) { int k = gen ? gen[r] : -1; cab.sem[r] = k >= 0 && k < 32 ? R6V4_SEM_VARY(k) : R6V4_SEM_RELLENO; }
            else SAIR("entrada de fragmentos desconocida");
        }
        int n = p->nent;
        if (!n) { cab.sem[0] = R6V4_SEM_RELLENO; n = 1; }
        cab.nparam = (unsigned)n;
        prox = n;
        t->ent_ident = 1;
    }
    t->t_base = prox; t->s_base = t->t_base + p->ntemp; t->x_base = t->s_base + p->nsai;
    t->ngpr = t->x_base + 5;
    if (t->ngpr > (t->fs ? R6V4_MAX_GPR : R6V4_MAX_GPR_VS)) SAIR("demasiados registros para la GPU");
    cab.pos_gpr = (unsigned)t->pos_gpr; cab.face_gpr = (unsigned)t->face_gpr;
    cab.nuni = (unsigned)p->nuni;
    cab.namost = (unsigned)p->namost;
    for (int i = 0; i < p->namost; i++) cab.amost_cubo[i] = p->amost_tipo[i] == RI_TEX_CUBO;

    /* vértices: las lecturas de los atributos (el formato lo pone el driver al dibujar) */
    if (!t->fs) {
        for (int r0 = 0; r0 < p->nent; r0 += 8) {
            int n = p->nent - r0 > 8 ? 8 : p->nent - r0;
            int c = t->ncf;
            uint32_t k = (uint32_t)n - 1;
            cf_por(t, 0, ((k & 7u) << 10) | ((k >> 3) << 19) | ((uint32_t)CF_VTX << 23) | (1u << 31), 2, 0, t->nfet);
            (void)c;
            for (int r = r0; r < r0 + n; r++) {
                uint32_t *w = &t->fet[t->nfet];
                cab.vtx_pal[r] = (unsigned short)t->nfet;   /* provisional: se suma el principio de las lecturas */
                w[0] = ((uint32_t)r << 8) | (0u << 16) | (31u << 26);                          /* recurso 160 + r, índice R0.x */
                w[1] = (uint32_t)(1 + r) | (SEL_X << 9) | (SEL_Y << 12) | (SEL_Z << 15) | (SEL_W << 18) | (0x23u << 22) |
                       (2u << 28) | (1u << 30);                                                  /* 4 floats (el driver lo cambia) */
                w[2] = 1u << 19;                                                                 /* MEGA_FETCH */
                w[3] = 0;
                t->nfet += 4;
            }
        }
    } else {
        /* fragmentos: gl_FrontFacing = (cara >= 0) en las cuatro; gl_FragCoord.w = 1 / w */
        if (t->face_gpr != R6V4_NADA) {
            grp_t g;
            memset(&g, 0, sizeof g);
            for (int c = 0; c < 4; c++) { slot_t *x = ranura(&g, c, OP_SETGE, 2, t->face_gpr, c); x->s[0] = o_gpr(t->face_gpr, 0); x->s[1] = o_esp(SRC_0); }
            grupo(t, &g);
        }
        if (t->pos_gpr != R6V4_NADA) trans(t, OP_RECIP_IEEE, t->pos_gpr, 3, o_gpr(t->pos_gpr, 3), 0, 0);
    }

    for (int i = 0; i < p->nins && !t->erro; i++) {
        const ri_ins_t *I = &p->ins[i];
        pc_t pc;
        switch (I->op) {
        case RI_NOP: break;
        case RI_FIM: i = p->nins; break;
        case RI_DP2: if (I->d.masc) op_dot(t, I, 2); break;
        case RI_DP3: if (I->d.masc) op_dot(t, I, 3); break;
        case RI_DP4: if (I->d.masc) op_dot(t, I, 4); break;
        case RI_RCP: case RI_RSQ: case RI_EX2: case RI_LG2: case RI_SIN: case RI_COS: case RI_POW:
            if (I->d.masc) op_escalar(t, I);
            break;
        case RI_ARL: op_arl(t, I); break;
        case RI_TEX: case RI_TXB: case RI_TXL: if (I->d.masc) op_tex(t, I); break;
        case RI_DDX: case RI_DDY:
            if (!t->fs) SAIR("derivadas en vértices");
            if (I->d.masc) op_deriv(t, I);
            break;
        case RI_IF: op_if(t, I); break;
        case RI_ELSE: op_else(t); break;
        case RI_ENDIF: op_endif(t); break;
        case RI_BGNLOOP: op_bgnloop(t); break;
        case RI_ENDLOOP: op_endloop(t); break;
        case RI_BRK: op_brkcont(t, 1); break;
        case RI_CONT: op_brkcont(t, 0); break;
        case RI_KILL: op_kill(t); break;
        default:
            if (!pc_de(I->op, &pc)) SAIR("operación desconocida");
            if (I->d.masc) op_componentes(t, I, &pc);
        }
    }
    if (t->erro) goto fim;
    if (t->nniv) SAIR("control de flujo sin cerrar");

    /* exportaciones */
    static const int xyzw[4] = { SEL_X, SEL_Y, SEL_Z, SEL_W };
    if (!t->fs) {
        int pos = -1, nexp = 0, exp_gpr[R6V4_MAX_PARAM];
        for (int r = 0; r < p->nsai; r++) {
            if (p->sai[r].sem == RI_SEM_POSICAO) pos = t->s_base + r;
            else if (p->sai[r].sem == RI_SEM_GENERICO) {
                int k = gen ? gen[r] : -1;
                if (k < 0) continue;              /* nadie lo lee */
                if (nexp >= R6V4_MAX_PARAM) SAIR("demasiados varyings");
                exp_gpr[nexp] = t->s_base + r; cab.sem[nexp] = R6V4_SEM_VARY(k); nexp++;
            }
        }
        if (pos < 0) {                            /* sin gl_Position: (0, 0, 0, 1) */
            pos = t->x_base + 3;
            for (int c = 0; c < 4; c++) mov1(t, pos, c, o_esp(c == 3 ? SRC_1 : SRC_0), 0);
        }
        if (!nexp) { exp_gpr[0] = pos; cab.sem[0] = R6V4_SEM_RELLENO; nexp = 1; }
        cab.nparam = (unsigned)nexp;
        cf_exp(t, 60, EXP_POS, pos, xyzw, 1, 0);
        for (int j = 0; j < nexp; j++) cf_exp(t, j, EXP_PARAM, exp_gpr[j], xyzw, j == nexp - 1, j == nexp - 1);
    } else {
        int cor = -1;
        for (int r = 0; r < p->nsai; r++) if (p->sai[r].sem == RI_SEM_COR) cor = t->s_base + r;
        if (cor < 0) {
            cor = t->x_base + 3;
            for (int c = 0; c < 4; c++) mov1(t, cor, c, o_esp(SRC_0), 0);
        }
        cf_exp(t, 0, EXP_PIXEL, cor, xyzw, 1, 1);
    }
    if (t->erro) goto fim;

    /* montaje: CF, lecturas (alineadas a 16 bytes) y ALU; las direcciones de las cláusulas, en palabras de 64 bits */
    {
        int fet_ini = (t->ncf + 1) & ~1, alu_ini = fet_ini + t->nfet / 2;
        int npal = 2 * alu_ini + t->nalu;
        int bytes = (int)sizeof cab + 4 * npal + 4;
        if (bytes > max || bytes > 32768) SAIR("el programa no cabe");
        uint8_t *o = (uint8_t *)saida;
        uint32_t *c = (uint32_t *)(void *)(o + sizeof cab);
        for (int i = 0; i < npal + 1; i++) c[i] = 0;
        for (int i = 0; i < t->ncf; i++) {
            cf_t *x = &t->cf[i];
            uint32_t w0 = x->w0;
            if (x->tipo == 1) w0 = (uint32_t)(alu_ini + x->alu_off / 2) | (w0 & ~0x3FFFFFu);
            else if (x->tipo == 2) w0 = (uint32_t)(fet_ini + x->fetch_off / 2);
            c[2 * i] = w0;
            c[2 * i + 1] = x->w1;
        }
        for (int i = 0; i < t->nfet; i++) c[2 * fet_ini + i] = t->fet[i];
        for (int i = 0; i < t->nalu; i++) c[2 * alu_ini + i] = t->alu[i];
        for (int k = 0; k < R6V4_MAX_ATRIB; k++) if (cab.vtx_pal[k] != 0xFFFF) cab.vtx_pal[k] = (unsigned short)(cab.vtx_pal[k] + 2 * fet_ini);
        cab.npal = (unsigned)npal;
        cab.ngpr = (unsigned)t->ngpr;
        cab.pilha = (unsigned)(t->pilha_max ? t->pilha_max + 1 : 0);
        if (cab.pilha > R6V4_MAX_PILHA) SAIR("pila demasiado honda");
        memcpy(o, &cab, sizeof cab);
        ultima = (sgl_r600_est_t){ t->grupos, t->ranuras, t->ncl_alu, t->ncl_tex, t->ncf, t->nlit, t->ngpr, (int)cab.pilha, npal };
        return bytes;
    }
fim:
    if (erro && max_erro > 0) copia_texto(erro, t->motivo[0] ? t->motivo : "error", (size_t)max_erro);
    return -1;
    #undef SAIR
}

void sgl_r600_estatisticas(sgl_r600_est_t *e) { *e = ultima; }
