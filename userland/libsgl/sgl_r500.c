// SPDX-License-Identifier: GPL-3.0-only
/* sgl_r500.c - la RI de SaguiGL 2.0 -> código de la R500 (PVS y US), D490. Ver sgl_r500.h.
 *
 * Referencias (Mesa 25.2.5, MIT; valores de los campos y reglas de la máquina, el código es propio):
 * src/gallium/drivers/r300/r300_reg.h (formato de las instrucciones del PVS y del US), compiler/r3xx_vertprog.c
 * (operaciones del PVS, conflictos de orígenes, MAD de tres temporales), compiler/r500_fragprog_emit.c y
 * compiler/radeon_pair_translate.c (instrucciones del US, CMP al revés, MOV = MAX, SOP), compiler/radeon_program_alu.c
 * (MDH/MDV con B = -1, RSQ de |x|), compiler/r300_nir_algebraic.py (argumento de SIN/COS) y
 * compiler/radeon_pair_schedule.c (semáforos de las lecturas de textura). */
#include "sgl_r500.h"
#include "sgl_ri_plano.h"
#include "sgl2_base.h"
#ifdef SGL_ANFITRIAO
#include "../../kernel/inc/abi.h"
#endif

#define K_VP_ESC   0xFFF0u          /* «uniformes» escondidos: la ventana, para gl_FragCoord */
#define K_VP_DESL  0xFFF1u
#define PI_F       3.14159265358979323846f

/* ------------------------------------------------------------ código lineal */
typedef struct { ri_ins_t *v; int n, cap; } vlin_t;

static int vl_por(vlin_t *l, const ri_ins_t *I)
{
    if (l->n >= l->cap) {
        int c = l->cap * 2 + 64;
        ri_ins_t *nv = aloca((size_t)c * sizeof *nv);
        if (!nv) return 0;
        if (l->n) memcpy(nv, l->v, (size_t)l->n * sizeof *nv);
        if (l->v) libera(l->v);
        l->v = nv; l->cap = c;
    }
    l->v[l->n++] = *I;
    return 1;
}

static int k_imed(ri_plano_t *o, float a, float b, float c, float d)
{
    float v[4] = { a, b, c, d };
    for (int i = 0; i < o->nimed; i++) if (!memcmp(o->imed[i], v, 16)) return i;
    if (o->nimed >= o->cimed) {
        int cap = o->cimed * 2 + 16;
        float (*n)[4] = aloca((size_t)cap * 16);
        if (!n) return 0;
        if (o->nimed) memcpy(n, o->imed, (size_t)o->nimed * 16);
        libera(o->imed);
        o->imed = n; o->cimed = cap;
    }
    memcpy(o->imed[o->nimed], v, 16);
    return o->nimed++;
}

static ri_fonte_t F(uint8_t arq, int ind, uint8_t sw, uint8_t mod) { ri_fonte_t f = { arq, sw, mod, 0, (uint16_t)ind }; return f; }
static ri_fonte_t FK(ri_plano_t *o, float x) { return F(RI_IMED, k_imed(o, x, x, x, x), RI_SW_XYZW, 0); }
static ri_fonte_t FT(int t) { return F(RI_TEMP, t, RI_SW_XYZW, 0); }
static ri_fonte_t FTx(int t) { return F(RI_TEMP, t, RI_SW(0, 0, 0, 0), 0); }
static ri_fonte_t fneg(ri_fonte_t f) { f.mod ^= RI_NEG; return f; }
/* la posición 0 del operando en las cuatro */
static ri_fonte_t frep(ri_fonte_t f) { int c = RI_SW_C(f.sw, 0); f.sw = RI_SW(c, c, c, c); return f; }
static ri_dest_t DT(int t, int m) { ri_dest_t d = { RI_TEMP, (uint8_t)m, 0, 0, (uint16_t)t }; return d; }
static ri_ins_t I3(int op, ri_dest_t d, ri_fonte_t a, ri_fonte_t b, ri_fonte_t c)
{
    ri_ins_t I;
    memset(&I, 0, sizeof I);
    I.op = (uint8_t)op; I.d = d; I.f[0] = a; I.f[1] = b; I.f[2] = c;
    return I;
}
static ri_ins_t I1(int op, ri_dest_t d, ri_fonte_t a) { ri_fonte_t z = { 0, 0, 0, 0, 0 }; return I3(op, d, a, z, z); }
static ri_ins_t I2(int op, ri_dest_t d, ri_fonte_t a, ri_fonte_t b) { ri_fonte_t z = { 0, 0, 0, 0, 0 }; return I3(op, d, a, b, z); }

static void falha(char *m, const char *t) { if (!m[0]) copia_texto(m, t, 96); }

/* ------------------------------------------------------------ bajadas comunes */
/* FLR: x - fract(x) */
static int b_flr(vlin_t *L, ri_plano_t *o, const ri_ins_t *I)
{
    int t = o->ntemp++, m = I->d.masc;
    ri_ins_t a = I1(RI_FRC, DT(t, m), I->f[0]);
    ri_ins_t b = I2(RI_ADD, I->d, I->f[0], fneg(FT(t)));
    return vl_por(L, &a) && vl_por(L, &b);
}
/* TRUNC: x < 0 ? x + fract(-x) : x - fract(x) */
static int b_trunc(vlin_t *L, ri_plano_t *o, const ri_ins_t *I)
{
    int m = I->d.masc, t1 = o->ntemp++, t2 = o->ntemp++, p = o->ntemp++, q = o->ntemp++;
    ri_ins_t a = I1(RI_FRC, DT(t1, m), I->f[0]);
    ri_ins_t b = I1(RI_FRC, DT(t2, m), fneg(I->f[0]));
    ri_ins_t c = I2(RI_ADD, DT(p, m), I->f[0], fneg(FT(t1)));
    ri_ins_t d = I2(RI_ADD, DT(q, m), I->f[0], FT(t2));
    ri_ins_t e = I3(RI_CMP, I->d, I->f[0], FT(q), FT(p));
    return vl_por(L, &a) && vl_por(L, &b) && vl_por(L, &c) && vl_por(L, &d) && vl_por(L, &e);
}
/* POW: 2^(b * log2(a)) */
static int b_pow(vlin_t *L, ri_plano_t *o, const ri_ins_t *I)
{
    int t = o->ntemp++;
    ri_ins_t a = I1(RI_LG2, DT(t, 1), I->f[0]);
    ri_ins_t b = I2(RI_MUL, DT(t, 1), FTx(t), frep(I->f[1]));
    ri_ins_t c = I1(RI_EX2, I->d, FTx(t));
    return vl_por(L, &a) && vl_por(L, &b) && vl_por(L, &c);
}
/* SIN/COS con el argumento llevado a [-pi, pi]: fract(x / 2pi + 0.5) * 2pi - pi (el PVS; el US con SGL_R5_OP_SENO_RAD) */
static int b_trig_rad(vlin_t *L, ri_plano_t *o, const ri_ins_t *I)
{
    int t = o->ntemp++;
    ri_ins_t a = I3(RI_MAD, DT(t, 1), frep(I->f[0]), FK(o, 1.0f / (2.0f * PI_F)), FK(o, 0.5f));
    ri_ins_t b = I1(RI_FRC, DT(t, 1), FTx(t));
    ri_ins_t c = I3(RI_MAD, DT(t, 1), FTx(t), FK(o, 2.0f * PI_F), FK(o, -PI_F));
    ri_ins_t d = I1(I->op, I->d, FTx(t));
    return vl_por(L, &a) && vl_por(L, &b) && vl_por(L, &c) && vl_por(L, &d);
}
/* SIN/COS del US: toman fract(x / 2pi) (vueltas) */
static int b_trig_us(vlin_t *L, ri_plano_t *o, const ri_ins_t *I)
{
    int t = o->ntemp++;
    ri_ins_t a = I2(RI_MUL, DT(t, 1), frep(I->f[0]), FK(o, 1.0f / (2.0f * PI_F)));
    ri_ins_t b = I1(RI_FRC, DT(t, 1), FTx(t));
    ri_ins_t c = I1(I->op, I->d, FTx(t));
    return vl_por(L, &a) && vl_por(L, &b) && vl_por(L, &c);
}

/* ------------------------------------------------------------ bajadas del PVS */
static int vs_baixar(ri_plano_t *o, char *mot)
{
    vlin_t L = { 0, 0, 0 };
    int ok = 1;
    for (int i = 0; i < o->nins && ok; i++) {
        const ri_ins_t *I = &o->ins[i];
        switch (I->op) {
        case RI_TEX: case RI_TXB: case RI_TXL: falha(mot, "texturas en el sombreador de vertices"); ok = 0; break;
        case RI_DDX: case RI_DDY: case RI_KILL: falha(mot, "operacion de fragmentos en vertices"); ok = 0; break;
        case RI_FLR: ok = b_flr(&L, o, I); break;
        case RI_TRUNC: ok = b_trunc(&L, o, I); break;
        case RI_POW: ok = b_pow(&L, o, I); break;
        case RI_SIN: case RI_COS: ok = b_trig_rad(&L, o, I); break;
        default: ok = vl_por(&L, I); break;
        }
    }
    if (!ok) { if (L.v) libera(L.v); falha(mot, "sin memoria"); return 0; }
    /* CMP con tres temporales distintos (también los que salen de TRUNC): m = a < 0; t = c * (1 - m); d = b * m + t. Exacto
     * (uno de los dos productos es 0); la MAD de tres temporales va con la macro (r500_nir_lower_fcsel.c de Mesa hace lo mismo
     * con un LRP). */
    vlin_t M = { 0, 0, 0 };
    for (int i = 0; i < L.n && ok; i++) {
        const ri_ins_t *I = &L.v[i];
        if (I->op == RI_CMP && I->f[0].arq == RI_TEMP && I->f[1].arq == RI_TEMP && I->f[2].arq == RI_TEMP &&
            I->f[0].ind != I->f[1].ind && I->f[0].ind != I->f[2].ind && I->f[1].ind != I->f[2].ind) {
            int mm = o->ntemp++, t = o->ntemp++, m = I->d.masc;
            ri_ins_t a = I2(RI_SLT, DT(mm, m), I->f[0], FK(o, 0.0f));
            ri_ins_t b = I3(RI_MAD, DT(t, m), I->f[2], fneg(FT(mm)), I->f[2]);
            ri_ins_t c = I3(RI_MAD, I->d, I->f[1], FT(mm), FT(t));
            ok = vl_por(&M, &a) && vl_por(&M, &b) && vl_por(&M, &c);
        } else ok = vl_por(&M, I);
    }
    libera(L.v);
    if (!ok) { if (M.v) libera(M.v); falha(mot, "sin memoria"); return 0; }
    libera(o->ins);
    o->ins = M.v; o->nins = M.n; o->cins = M.cap;
    return 1;
}

/* ------------------------------------------------------------ bajadas del US */
static int fs_baixar(ri_plano_t *o, int ent_pos, uint32_t opcoes, uint32_t envolver, char *mot)
{
    vlin_t L = { 0, 0, 0 };
    int ok = 1, fc = -1;
    if (ent_pos >= 0) {
        /* gl_FragCoord desde la posición de recorte interpolada: (xyz / w) * escala + desplazamiento, w = 1 / w */
        int r = o->ntemp++;
        fc = o->ntemp++;
        ri_ins_t a = I1(RI_RCP, DT(r, 1), F(RI_ENT, ent_pos, RI_SW(3, 3, 3, 3), 0));
        ri_ins_t b = I2(RI_MUL, DT(fc, 7), F(RI_ENT, ent_pos, RI_SW_XYZW, 0), FTx(r));
        ri_ins_t c = I3(RI_MAD, DT(fc, 7), FT(fc), F(RI_UNI, K_VP_ESC, RI_SW_XYZW, 0), F(RI_UNI, K_VP_DESL, RI_SW_XYZW, 0));
        ri_ins_t d = I1(RI_MOV, DT(fc, 8), FTx(r));
        ok = vl_por(&L, &a) && vl_por(&L, &b) && vl_por(&L, &c) && vl_por(&L, &d);
    }
    for (int i = 0; i < o->nins && ok; i++) {
        ri_ins_t J = o->ins[i];
        for (int k = 0; k < 3; k++) if (fc >= 0 && J.f[k].arq == RI_ENT && J.f[k].ind == ent_pos) { J.f[k].arq = RI_TEMP; J.f[k].ind = (uint16_t)fc; }
        const ri_ins_t *I = &J;
        switch (I->op) {
        case RI_SLT: case RI_SGE: case RI_SEQ: case RI_SNE: {
            /* t = a - b; SLT: t < 0; SGE: !(t < 0); SEQ: !(-|t| < 0); SNE: -|t| < 0 */
            int t = o->ntemp++;
            ri_ins_t a = I2(RI_ADD, DT(t, I->d.masc), I->f[0], fneg(I->f[1]));
            ri_fonte_t c = FT(t), um = FK(o, 1.0f), zero = FK(o, 0.0f);
            if (I->op == RI_SEQ || I->op == RI_SNE) c.mod = RI_ABS | RI_NEG;
            int lt = I->op == RI_SLT || I->op == RI_SNE;
            ri_ins_t b = I3(RI_CMP, I->d, c, lt ? um : zero, lt ? zero : um);
            ok = vl_por(&L, &a) && vl_por(&L, &b);
            break;
        }
        case RI_FLR: ok = b_flr(&L, o, I); break;
        case RI_TRUNC: ok = b_trunc(&L, o, I); break;
        case RI_POW: ok = b_pow(&L, o, I); break;
        case RI_SIN: case RI_COS: ok = (opcoes & SGL_R5_OP_SENO_RAD) ? b_trig_rad(&L, o, I) : b_trig_us(&L, o, I); break;
        case RI_RSQ: { ri_ins_t K = *I; K.f[0].mod = RI_ABS; ok = vl_por(&L, &K); break; }
        case RI_DDX: case RI_DDY: {
            /* MDH/MDV no miran el swizzle: el origen tal cual (r500_fragprog.c de Mesa) */
            ri_ins_t K = *I;
            if ((K.f[0].arq != RI_TEMP && K.f[0].arq != RI_ENT) || K.f[0].sw != RI_SW_XYZW || K.f[0].mod) {
                int t = o->ntemp++;
                ri_ins_t a = I1(RI_MOV, DT(t, 15), K.f[0]);
                ok = vl_por(&L, &a);
                K.f[0] = FT(t);
            }
            int neg = (I->op == RI_DDX && (opcoes & SGL_R5_OP_DDX_NEG)) || (I->op == RI_DDY && (opcoes & SGL_R5_OP_DDY_NEG));
            if (neg) {
                int t = o->ntemp++;
                ri_ins_t a = K;
                a.d = DT(t, I->d.masc);
                ri_ins_t b = I1(RI_MOV, I->d, fneg(FT(t)));
                ok = ok && vl_por(&L, &a) && vl_por(&L, &b);
            } else ok = ok && vl_por(&L, &K);
            break;
        }
        case RI_TEX: case RI_TXB: case RI_TXL: {
            ri_ins_t K = *I;
            /* D678: una textura NPOT con REPEAT o MIRRORED_REPEAT: la R5xx solo sabe recortar con NPOT (el driver la muestrea
             * con CLAMP_TO_EDGE), así que la repetición se hace aquí, en x e y de la coordenada, como Mesa
             * (radeon_program_tex.c): repetir = fract(v); reflejar = 1 - |fract(v / 2) * 2 - 1|. z y w (sesgo, nivel) igual. */
            uint32_t env = K.f[1].ind < 8 ? (envolver >> (4u * K.f[1].ind)) & 15u : 0u;
            if (env) {
                int t = o->ntemp++;
                ri_ins_t a = I1(RI_MOV, DT(t, 15), K.f[0]);
                ok = vl_por(&L, &a);
                for (int eixo = 0; eixo < 2; eixo++) {   /* x (S) y luego y (T): cada una con su modo */
                    uint32_t modo = (env >> (2 * eixo)) & 3u;
                    int m = 1 << eixo;
                    if (modo == SGL_R5_ENV_REPETIR) {
                        ri_ins_t b = I1(RI_FRC, DT(t, m), FT(t));
                        ok = ok && vl_por(&L, &b);
                    } else if (modo == SGL_R5_ENV_REFLEJAR) {
                        ri_ins_t b = I2(RI_MUL, DT(t, m), FT(t), FK(o, 0.5f));
                        ri_ins_t c = I1(RI_FRC, DT(t, m), FT(t));
                        ri_ins_t d = I3(RI_MAD, DT(t, m), FT(t), FK(o, 2.0f), FK(o, -1.0f));
                        ri_fonte_t ab = FT(t);
                        ab.mod = RI_ABS | RI_NEG;
                        ri_ins_t e = I2(RI_ADD, DT(t, m), FK(o, 1.0f), ab);
                        ok = ok && vl_por(&L, &b) && vl_por(&L, &c) && vl_por(&L, &d) && vl_por(&L, &e);
                    }
                }
                K.f[0] = FT(t);
            }
            if ((K.f[0].arq != RI_TEMP && K.f[0].arq != RI_ENT) || K.f[0].mod) {
                int t = o->ntemp++;
                ri_ins_t a = I1(RI_MOV, DT(t, 15), K.f[0]);
                ok = vl_por(&L, &a);
                K.f[0] = FT(t);
            }
            ok = ok && vl_por(&L, &K);
            break;
        }
        case RI_KILL: {
            /* KIL descarta si alguna componente es < 0; la máscara es +1 donde hay que descartar */
            int t = o->ntemp++;
            ri_ins_t a = I1(RI_MOV, DT(t, 15), fneg(frep(I->f[0])));
            ri_ins_t b = *I;
            b.f[0] = FT(t);
            ok = vl_por(&L, &a) && vl_por(&L, &b);
            break;
        }
        default: ok = vl_por(&L, I); break;
        }
    }
    if (!ok) { if (L.v) libera(L.v); falha(mot, "sin memoria"); return 0; }
    libera(o->ins);
    o->ins = L.v; o->nins = L.n; o->cins = L.cap;
    return 1;
}

/* ------------------------------------------------------------ reparto de registros */
/* Intervalos de vida [primera escritura, última lectura] de cada temporal; el primer registro libre desde «base». Un registro
 * se puede reusar en la misma instrucción que lee por última vez al anterior (las dos máquinas leen antes de escribir). */
static int alocar(const ri_ins_t *ins, int n, int ntemp, int base, int max, int *mapa, int *usados)
{
    int *pri = aloca((size_t)(ntemp + 1) * sizeof(int)), *ult = aloca((size_t)(ntemp + 1) * sizeof(int));
    int *ocup = aloca((size_t)(max + 1) * sizeof(int)), *ordem = aloca((size_t)(ntemp + 1) * sizeof(int));
    int ok = pri && ult && ocup && ordem;
    if (ok) {
        for (int t = 0; t < ntemp; t++) { pri[t] = -1; ult[t] = -1; mapa[t] = -1; }
        for (int r = 0; r < max; r++) ocup[r] = -1;
        for (int i = 0; i < n; i++) {
            const ri_ins_t *I = &ins[i];
            for (int k = 0; k < 3; k++)
                if (k < ri_lin_nfontes(I->op) && I->f[k].arq == RI_TEMP && I->f[k].ind < ntemp) {
                    int t = I->f[k].ind;
                    if (pri[t] < 0) pri[t] = 0;   /* leído antes de escribirse: vive desde el principio */
                    ult[t] = i;
                }
            if (I->d.arq == RI_TEMP && I->d.ind < ntemp && I->op != RI_KILL) {
                int t = I->d.ind;
                if (pri[t] < 0) pri[t] = i;
                if (ult[t] < i) ult[t] = i;
            }
        }
        int no = 0;
        for (int i = 0; i < n; i++)   /* por orden de primera escritura */
            for (int t = 0; t < ntemp; t++) if (pri[t] == i) ordem[no++] = t;
        *usados = base;
        for (int j = 0; j < no && ok; j++) {
            int t = ordem[j], r = base;
            while (r < max && ocup[r] >= 0 && ocup[r] > pri[t]) r++;
            if (r >= max) { ok = 0; break; }
            mapa[t] = r; ocup[r] = ult[t];
            if (r + 1 > *usados) *usados = r + 1;
        }
    }
    if (pri) libera(pri);
    if (ult) libera(ult);
    if (ocup) libera(ocup);
    if (ordem) libera(ordem);
    return ok;
}

/* ------------------------------------------------------------ constantes */
static int kslot(sgl_r5_prog_t *o, int e, const ri_fonte_t *f)
{
    uint8_t tipo = SGL_R5_K_UNI;
    uint16_t ind = f->ind;
    if (f->arq == RI_IMED) tipo = SGL_R5_K_IMED;
    else if (f->ind == K_VP_ESC) { tipo = SGL_R5_K_VP_ESC; ind = 0; }
    else if (f->ind == K_VP_DESL) { tipo = SGL_R5_K_VP_DESL; ind = 0; }
    for (int i = 0; i < o->nk[e]; i++) if (o->k[e][i].tipo == tipo && o->k[e][i].ind == ind) return i;
    if (o->nk[e] >= G3D4_R5_CONSTS) return -1;
    o->k[e][o->nk[e]].tipo = tipo; o->k[e][o->nk[e]].ind = ind;
    return o->nk[e]++;
}

void sgl_r5_constantes(const sgl_r5_prog_t *o, int e, const float (*uni)[4], int nuni, const float vp[8], float (*out)[4])
{
    for (int i = 0; i < o->nk[e]; i++) {
        const sgl_r5_k_t *k = &o->k[e][i];
        static const float zero[4] = { 0, 0, 0, 0 };
        const float *v = zero;
        if (k->tipo == SGL_R5_K_UNI && uni && k->ind < nuni) v = uni[k->ind];
        else if (k->tipo == SGL_R5_K_IMED && k->ind < o->nimed[e]) v = o->imed[e][k->ind];
        else if (k->tipo == SGL_R5_K_VP_ESC && vp) v = vp;
        else if (k->tipo == SGL_R5_K_VP_DESL && vp) v = vp + 4;
        memcpy(out[i], v, 16);
    }
}

/* ------------------------------------------------------------ PVS */
#define PVS_T 0u      /* clases de origen (r300_reg.h, PVS_SRC_REG_*) */
#define PVS_E 1u
#define PVS_K 2u
#define PVS_DT 0u     /* clases de destino */
#define PVS_DS 2u
enum { VE_DOT = 1, VE_MUL = 2, VE_ADD = 3, VE_MAD = 4, VE_FRC = 6, VE_MAX = 7, VE_MIN = 8, VE_SGE = 9, VE_SLT = 10,
       VE_CMP_GTE = 25, VE_SEQ = 27, VE_SNE = 28 };
enum { ME_RCP_DX = 6, ME_RSQ_DX = 8, ME_EX2_DX = 11, ME_LG2_DX = 12, ME_SIN = 16, ME_COS = 17 };

typedef struct { uint32_t cls, ind; uint8_t sw[4]; uint8_t neg, abs; } vop_t;

static uint32_t pvs_d(uint32_t op, int math, int macro, uint32_t cls, uint32_t ind, uint32_t masc, int sat)
{
    return (op & 63u) | ((uint32_t)math << 6) | ((uint32_t)macro << 7) | (cls << 8) | ((ind & 127u) << 13) | ((masc & 15u) << 20) |
           ((uint32_t)(sat ? 1 : 0) << (math ? 25 : 24));
}
static uint32_t pvs_o(const vop_t *o)
{
    return o->cls | ((uint32_t)o->abs << 3) | ((o->ind & 255u) << 5) | ((uint32_t)o->sw[0] << 13) | ((uint32_t)o->sw[1] << 16) |
           ((uint32_t)o->sw[2] << 19) | ((uint32_t)o->sw[3] << 22) | ((o->neg ? 15u : 0u) << 25);
}
/* el cero de un origen que no se usa: el mismo registro con las cuatro a 0 (D386) */
static uint32_t pvs_z(const vop_t *o) { vop_t z = *o; z.sw[0] = z.sw[1] = z.sw[2] = z.sw[3] = 4; z.neg = 0; z.abs = 0; return pvs_o(&z); }

typedef struct {
    sgl_r5_prog_t *o;
    const int *mapa;           /* temporal -> registro */
    uint32_t *w; int n, max;   /* palabras */
    int scratch;               /* el primero de los dos temporales de los conflictos */
    char *mot;
} vctx_t;

static void v_ins(vctx_t *c, uint32_t a, uint32_t b, uint32_t d, uint32_t e)
{
    if (c->n + 4 > c->max) { falha(c->mot, "el programa de vertices no cabe (1024 instrucciones)"); return; }
    c->w[c->n++] = a; c->w[c->n++] = b; c->w[c->n++] = d; c->w[c->n++] = e;
}

static int v_op(vctx_t *c, const ri_fonte_t *f, vop_t *o)
{
    memset(o, 0, sizeof *o);
    for (int k = 0; k < 4; k++) o->sw[k] = (uint8_t)RI_SW_C(f->sw, k);
    o->neg = (f->mod & RI_NEG) != 0; o->abs = (f->mod & RI_ABS) != 0;
    switch (f->arq) {
    case RI_TEMP: o->cls = PVS_T; o->ind = (uint32_t)c->mapa[f->ind]; return c->mapa[f->ind] >= 0;
    case RI_ENT: o->cls = PVS_E; o->ind = f->ind; return 1;
    case RI_UNI: case RI_IMED: {
        int k = kslot(c->o, 0, f);
        if (k < 0) { falha(c->mot, "demasiadas constantes en vertices"); return 0; }
        o->cls = PVS_K; o->ind = (uint32_t)k;
        return 1;
    }
    }
    falha(c->mot, "origen raro en vertices");
    return 0;
}

static int v_conflito(const vop_t *a, const vop_t *b) { return a->cls == b->cls && a->cls != PVS_T && a->ind != b->ind; }
/* copia el registro de «o» a un temporal de los conflictos y deja «o» apuntando a él */
static void v_mover(vctx_t *c, vop_t *o, int qual)
{
    vop_t s = *o;
    for (int k = 0; k < 4; k++) s.sw[k] = (uint8_t)k;
    s.neg = 0; s.abs = 0;
    uint32_t t = (uint32_t)(c->scratch + qual);
    v_ins(c, pvs_d(VE_ADD, 0, 0, PVS_DT, t, 15, 0), pvs_o(&s), pvs_z(&s), pvs_z(&s));
    o->cls = PVS_T; o->ind = t;
}

/* una instrucción al destino (cls, ind) */
static void v_emitir(vctx_t *c, const ri_ins_t *I, uint32_t cls, uint32_t ind)
{
    int nf = ri_lin_nfontes(I->op);
    vop_t s[3];
    for (int k = 0; k < nf; k++) if (!v_op(c, &I->f[k], &s[k])) return;
    if (nf == 3 && (v_conflito(&s[1], &s[2]) || v_conflito(&s[0], &s[2]))) v_mover(c, &s[2], 1);
    if (nf >= 2 && v_conflito(&s[0], &s[1])) v_mover(c, &s[1], 0);
    uint32_t m = I->d.masc & 15u;
    int sat = I->d.sat;
    switch (I->op) {
    case RI_MOV: v_ins(c, pvs_d(VE_ADD, 0, 0, cls, ind, m, sat), pvs_o(&s[0]), pvs_z(&s[0]), pvs_z(&s[0])); break;
    case RI_FRC: v_ins(c, pvs_d(VE_FRC, 0, 0, cls, ind, m, sat), pvs_o(&s[0]), pvs_z(&s[0]), pvs_z(&s[0])); break;
    case RI_ADD: case RI_MUL: case RI_MIN: case RI_MAX: case RI_SLT: case RI_SGE: case RI_SEQ: case RI_SNE: {
        uint32_t op = I->op == RI_ADD ? VE_ADD : I->op == RI_MUL ? VE_MUL : I->op == RI_MIN ? VE_MIN : I->op == RI_MAX ? VE_MAX :
                      I->op == RI_SLT ? VE_SLT : I->op == RI_SGE ? VE_SGE : I->op == RI_SEQ ? VE_SEQ : VE_SNE;
        v_ins(c, pvs_d(op, 0, 0, cls, ind, m, sat), pvs_o(&s[0]), pvs_o(&s[1]), pvs_z(&s[1]));
        break;
    }
    case RI_DP2: case RI_DP3: case RI_DP4: {
        int n = I->op == RI_DP2 ? 2 : I->op == RI_DP3 ? 3 : 4;
        for (int k = n; k < 4; k++) { s[0].sw[k] = 4; s[1].sw[k] = 4; }
        v_ins(c, pvs_d(VE_DOT, 0, 0, cls, ind, m, sat), pvs_o(&s[0]), pvs_o(&s[1]), pvs_z(&s[1]));
        break;
    }
    case RI_MAD: {
        int macro = s[0].cls == PVS_T && s[1].cls == PVS_T && s[2].cls == PVS_T && s[0].ind != s[1].ind && s[0].ind != s[2].ind &&
                    s[1].ind != s[2].ind;
        v_ins(c, pvs_d(macro ? 0u : VE_MAD, 0, macro, cls, ind, m, sat), pvs_o(&s[0]), pvs_o(&s[1]), pvs_o(&s[2]));
        break;
    }
    case RI_CMP:   /* a < 0 ? b : c = COND_MUX_GTE(a, c, b) */
        v_ins(c, pvs_d(VE_CMP_GTE, 0, 0, cls, ind, m, sat), pvs_o(&s[0]), pvs_o(&s[2]), pvs_o(&s[1]));
        break;
    case RI_RCP: case RI_RSQ: case RI_EX2: case RI_LG2: case RI_SIN: case RI_COS: {
        uint32_t op = I->op == RI_RCP ? ME_RCP_DX : I->op == RI_RSQ ? ME_RSQ_DX : I->op == RI_EX2 ? ME_EX2_DX :
                      I->op == RI_LG2 ? ME_LG2_DX : I->op == RI_SIN ? ME_SIN : ME_COS;
        uint8_t x = s[0].sw[0];
        s[0].sw[1] = s[0].sw[2] = s[0].sw[3] = x;
        if (I->op == RI_RSQ) { s[0].abs = 1; s[0].neg = 0; }
        v_ins(c, pvs_d(op, 1, 0, cls, ind, m, sat), pvs_o(&s[0]), pvs_z(&s[0]), pvs_z(&s[0]));
        break;
    }
    default: falha(c->mot, "operacion sin traduccion en vertices"); break;
    }
}

/* ------------------------------------------------------------ US */
#define US_NADA   (1u << 7)         /* dirección de un origen sin usar (r500_fragprog_emit.c: use_source) */
#define US_K      0x100u            /* constante */
#define S0 4u
#define SH 5u
#define S1 6u
enum { RO_MAD = 0, RO_DP3 = 1, RO_DP4 = 2, RO_MIN = 4, RO_MAX = 5, RO_CMP = 8, RO_FRC = 9, RO_SOP = 10, RO_MDH = 11, RO_MDV = 12 };
enum { AO_MAD = 0, AO_DP = 1, AO_MIN = 2, AO_MAX = 3, AO_CMP = 6, AO_FRC = 7, AO_EX2 = 8, AO_LN2 = 9, AO_RCP = 10, AO_RSQ = 11,
       AO_SIN = 12, AO_COS = 13, AO_MDH = 14, AO_MDV = 15 };

typedef struct { uint32_t addr; uint8_t sw[4]; uint8_t mod; } uop_t;      /* mod: 1 neg, 2 abs, 3 -|x| */
typedef struct { int k; uint8_t s[3]; uint8_t mod; } argc_t;             /* k: operando o -1 (solo constantes del swizzle) */
typedef struct { int k; uint8_t s; uint8_t mod; } arga_t;

typedef struct {
    sgl_r5_prog_t *o;
    const int *mapa;
    const int *ent_hw;             /* registro de entrada de la RI -> registro del US */
    uint32_t *w; int n, max;       /* instrucciones (6 palabras) */
    int ult_tex;                   /* última lectura de textura del bloque abierto (-1) */
    uint8_t pend[G3D4_R5_FS_TEMPS];
    int max_temp;
    char *mot;
} uctx_t;

static uint32_t *u_nova(uctx_t *c)
{
    if (c->n >= c->max) { falha(c->mot, "el programa de fragmentos no cabe (512 instrucciones)"); return NULL; }
    uint32_t *w = c->w + (size_t)c->n * 6;
    memset(w, 0, 24);
    c->n++;
    return w;
}

static void u_usa(uctx_t *c, uint32_t addr) { if (!(addr & (US_K | US_NADA)) && (int)addr > c->max_temp) c->max_temp = (int)addr; }

static int u_op(uctx_t *c, const ri_fonte_t *f, uop_t *o)
{
    memset(o, 0, sizeof *o);
    for (int k = 0; k < 4; k++) o->sw[k] = (uint8_t)RI_SW_C(f->sw, k);
    o->mod = (uint8_t)(((f->mod & RI_NEG) ? 1 : 0) | ((f->mod & RI_ABS) ? 2 : 0));
    switch (f->arq) {
    case RI_TEMP: if (c->mapa[f->ind] < 0) break; o->addr = (uint32_t)c->mapa[f->ind]; return 1;
    case RI_ENT: if (f->ind >= RI_MAX_ENT || c->ent_hw[f->ind] < 0) { falha(c->mot, "entrada de fragmentos sin interpolar"); return 0; }
        o->addr = (uint32_t)c->ent_hw[f->ind]; return 1;
    case RI_UNI: case RI_IMED: {
        int k = kslot(c->o, 1, f);
        if (k < 0) { falha(c->mot, "demasiadas constantes en fragmentos"); return 0; }
        o->addr = US_K | (uint32_t)k;
        return 1;
    }
    }
    falha(c->mot, "origen raro en fragmentos");
    return 0;
}

static void u_fechar_bloco(uctx_t *c)
{
    if (c->ult_tex < 0) return;
    uint32_t *w = c->w + (size_t)c->ult_tex * 6;
    w[0] |= 1u << 2;               /* TEX_SEM_WAIT */
    w[1] |= 1u << 25;              /* TEX_SEM_ACQUIRE */
    c->ult_tex = -1;
    memset(c->pend, 0, sizeof c->pend);
}

/* los orígenes (tres por instrucción, cada uno con su parte de color y su parte de alfa) */
typedef struct { uint32_t rgb[3], alfa[3]; } uslots_t;
static int u_slot(uslots_t *S, uint32_t addr, int rgb, int alfa)
{
    for (int pasada = 0; pasada < 2; pasada++)
        for (int i = 0; i < 3; i++) {
            int r_ok = !rgb || S->rgb[i] == addr || (pasada && S->rgb[i] == US_NADA);
            int a_ok = !alfa || S->alfa[i] == addr || (pasada && S->alfa[i] == US_NADA);
            if (!r_ok || !a_ok) continue;
            if (!pasada && !((rgb && S->rgb[i] == addr) || (alfa && S->alfa[i] == addr))) continue;
            if (rgb) S->rgb[i] = addr;
            if (alfa) S->alfa[i] = addr;
            return i;
        }
    return -1;
}

static int u_alu(uctx_t *c, const ri_ins_t *I, int saida)
{
    int nf = ri_lin_nfontes(I->op);
    uop_t s[3];
    for (int k = 0; k < nf; k++) if (!u_op(c, &I->f[k], &s[k])) return 0;
    int m = I->d.masc & 15, mr = m & 7, ma = (m >> 3) & 1;
    int rop = RO_MAD, aop = AO_MAD, omod = 0, usa_rgb = mr != 0, usa_alfa = ma != 0;
    argc_t ca[3]; arga_t aa[3];
    for (int i = 0; i < 3; i++) { ca[i].k = -1; ca[i].s[0] = ca[i].s[1] = ca[i].s[2] = S0; ca[i].mod = 0; aa[i].k = -1; aa[i].s = S0; aa[i].mod = 0; }
    /* el argumento de color del operando k para una operación componente a componente */
    #define CR(i, kk) do { ca[i].k = (kk); ca[i].mod = s[kk].mod; for (int q = 0; q < 3; q++) ca[i].s[q] = (mr & (1 << q)) ? s[kk].sw[q] : S0; } while (0)
    #define CRD(i, kk, n) do { ca[i].k = (kk); ca[i].mod = s[kk].mod; for (int q = 0; q < 3; q++) ca[i].s[q] = q < (n) ? s[kk].sw[q] : S0; } while (0)
    #define CK(i, v, md) do { ca[i].k = -1; ca[i].s[0] = ca[i].s[1] = ca[i].s[2] = (v); ca[i].mod = (md); } while (0)
    #define AR(i, kk, pos) do { aa[i].k = (kk); aa[i].s = s[kk].sw[pos]; aa[i].mod = s[kk].mod; } while (0)
    #define AK(i, v, md) do { aa[i].k = -1; aa[i].s = (v); aa[i].mod = (md); } while (0)
    switch (I->op) {
    case RI_MOV:
        rop = RO_MAX; aop = AO_MAX;
        CR(0, 0); CR(1, 0); if (ma) { AR(0, 0, 3); AR(1, 0, 3); }
        omod = I->d.sat ? 0 : 7;   /* sin modificador de salida: los bits tal cual (radeon_pair_translate.c) */
        break;
    case RI_ADD: CR(0, 0); CK(1, S1, 0); CR(2, 1); if (ma) { AR(0, 0, 3); AK(1, S1, 0); AR(2, 1, 3); } break;
    case RI_MUL: CR(0, 0); CR(1, 1); if (ma) { AR(0, 0, 3); AR(1, 1, 3); } break;
    case RI_MAD: CR(0, 0); CR(1, 1); CR(2, 2); if (ma) { AR(0, 0, 3); AR(1, 1, 3); AR(2, 2, 3); } break;
    case RI_MIN: case RI_MAX:
        rop = I->op == RI_MIN ? RO_MIN : RO_MAX; aop = I->op == RI_MIN ? AO_MIN : AO_MAX;
        CR(0, 0); CR(1, 1); if (ma) { AR(0, 0, 3); AR(1, 1, 3); }
        break;
    case RI_FRC: rop = RO_FRC; aop = AO_FRC; CR(0, 0); if (ma) AR(0, 0, 3); break;
    case RI_CMP:   /* a < 0 ? b : c -> CMP(A = c, B = b, C = a): C >= 0 ? A : B */
        rop = RO_CMP; aop = AO_CMP;
        CR(0, 2); CR(1, 1); CR(2, 0); if (ma) { AR(0, 2, 3); AR(1, 1, 3); AR(2, 0, 3); }
        break;
    case RI_DP2: case RI_DP3:
        rop = RO_DP3; usa_rgb = 1;
        CRD(0, 0, I->op == RI_DP2 ? 2 : 3); CRD(1, 1, I->op == RI_DP2 ? 2 : 3);
        if (ma) { aop = AO_DP; AR(0, 0, 3); AR(1, 1, 3); }
        break;
    case RI_DP4:
        rop = RO_DP4; aop = AO_DP; usa_rgb = usa_alfa = 1;
        CRD(0, 0, 3); CRD(1, 1, 3); AR(0, 0, 3); AR(1, 1, 3);
        break;
    case RI_RCP: case RI_RSQ: case RI_EX2: case RI_LG2: case RI_SIN: case RI_COS:
        aop = I->op == RI_RCP ? AO_RCP : I->op == RI_RSQ ? AO_RSQ : I->op == RI_EX2 ? AO_EX2 : I->op == RI_LG2 ? AO_LN2 :
              I->op == RI_SIN ? AO_SIN : AO_COS;
        usa_alfa = 1;
        AR(0, 0, 0);
        if (mr) rop = RO_SOP;
        break;
    case RI_DDX: case RI_DDY:
        rop = I->op == RI_DDX ? RO_MDH : RO_MDV; aop = I->op == RI_DDX ? AO_MDH : AO_MDV;
        CRD(0, 0, 3); CK(1, S1, 1); CRD(2, 0, 3);
        if (ma) { AR(0, 0, 3); AK(1, S1, 1); AR(2, 0, 3); }
        /* la instrucción anterior (si no es una lectura de textura) lleva NOP (r500_fragprog_emit.c) */
        if (c->n > 0 && (c->w[(size_t)(c->n - 1) * 6] & 3u) != 3u) c->w[(size_t)(c->n - 1) * 6] |= 1u << 9;
        break;
    default: falha(c->mot, "operacion sin traduccion en fragmentos"); return 0;
    }
    #undef CR
    #undef CRD
    #undef CK
    #undef AR
    #undef AK
    /* orígenes */
    uslots_t S;
    for (int i = 0; i < 3; i++) S.rgb[i] = S.alfa[i] = US_NADA;
    uint32_t selc[3] = { 0, 0, 0 }, sela[3] = { 0, 0, 0 };
    for (int i = 0; i < 3; i++) {
        if (ca[i].k >= 0) {
            int r = 0, a = 0;
            for (int q = 0; q < 3; q++) { if (ca[i].s[q] < 3) r = 1; else if (ca[i].s[q] == 3) a = 1; }
            if (r || a) {
                int sl = u_slot(&S, s[ca[i].k].addr, r, a);
                if (sl < 0) { falha(c->mot, "no caben los origenes en una instruccion"); return 0; }
                selc[i] = (uint32_t)sl;
            }
        }
        if (aa[i].k >= 0 && aa[i].s <= 3) {
            int r = aa[i].s < 3, a = aa[i].s == 3;
            int sl = u_slot(&S, s[aa[i].k].addr, r, a);
            if (sl < 0) { falha(c->mot, "no caben los origenes en una instruccion"); return 0; }
            sela[i] = (uint32_t)sl;
        }
    }
    for (int i = 0; i < 3; i++) { u_usa(c, S.rgb[i]); u_usa(c, S.alfa[i]); }
    uint32_t *w = u_nova(c);
    if (!w) return 0;
    uint32_t dest = 0;
    if (!saida) {
        if (I->d.arq != RI_TEMP || c->mapa[I->d.ind] < 0) { falha(c->mot, "destino raro en fragmentos"); return 0; }
        dest = (uint32_t)c->mapa[I->d.ind];
        u_usa(c, dest);
    }
    uint32_t i0 = (saida ? 1u : 0u) | (1u << 2);   /* ALU u OUT, con TEX_SEM_WAIT */
    if (saida) i0 |= ((uint32_t)mr << 15) | ((uint32_t)ma << 18) | (1u << 8);
    else i0 |= ((uint32_t)mr << 11) | ((uint32_t)ma << 14);
    if (I->d.sat) { if (usa_rgb) i0 |= 1u << 19; if (usa_alfa || ma) i0 |= 1u << 20; }
    w[0] = i0;
    w[1] = S.rgb[0] | (S.rgb[1] << 10) | (S.rgb[2] << 20);
    w[2] = S.alfa[0] | (S.alfa[1] << 10) | (S.alfa[2] << 20);
    #define BITS_C(i) (selc[i] | ((uint32_t)ca[i].s[0] << 2) | ((uint32_t)ca[i].s[1] << 5) | ((uint32_t)ca[i].s[2] << 8) | ((uint32_t)(ca[i].mod & 3) << 11))
    #define BITS_A(i) (sela[i] | ((uint32_t)aa[i].s << 2) | ((uint32_t)(aa[i].mod & 3) << 5))
    w[3] = BITS_C(0) | (BITS_C(1) << 13) | ((uint32_t)omod << 26);
    w[4] = (uint32_t)aop | (dest << 4) | (BITS_A(0) << 12) | (BITS_A(1) << 19) | ((uint32_t)omod << 26);
    w[5] = (uint32_t)rop | (dest << 4) | (BITS_C(2) << 12) | (BITS_A(2) << 25);
    #undef BITS_C
    #undef BITS_A
    return 1;
}

static int u_tex(uctx_t *c, const ri_ins_t *I)
{
    uop_t s;
    if (!u_op(c, &I->f[0], &s)) return 0;
    if (s.addr & US_K) { falha(c->mot, "textura desde una constante"); return 0; }
    /* una lectura que depende de otra del bloque: se cierra el bloque y una ALU vacía espera al resultado */
    if (c->ult_tex >= 0 && c->pend[s.addr]) {
        u_fechar_bloco(c);
        uint32_t *e = u_nova(c);
        if (!e) return 0;
        /* MAD sin escribir nada, con todos los argumentos a 0 (no lee ningún origen) */
        uint32_t z3 = (S0 << 2) | (S0 << 5) | (S0 << 8);
        e[0] = 1u << 2;
        e[1] = US_NADA | (US_NADA << 10) | (US_NADA << 20);
        e[2] = e[1];
        e[3] = z3 | (z3 << 13);
        e[4] = (S0 << 14) | (S0 << 21);
        e[5] = (z3 << 12) | (S0 << 27);
    }
    uint32_t *w = u_nova(c);
    if (!w) return 0;
    u_usa(c, s.addr);
    uint32_t sw = (uint32_t)(s.sw[0] & 3) | ((uint32_t)(s.sw[1] & 3) << 2) | ((uint32_t)(s.sw[2] & 3) << 4) | ((uint32_t)(s.sw[3] & 3) << 6);
    if (I->op == RI_KILL) {
        w[0] = 3u;
        w[1] = 2u << 22;                                                   /* TEXKILL */
        w[2] = (s.addr & 127u) | (sw << 8) | (0xE4u << 24);
    } else {
        if (I->d.arq != RI_TEMP || c->mapa[I->d.ind] < 0) { falha(c->mot, "destino de textura raro"); return 0; }
        uint32_t d = (uint32_t)c->mapa[I->d.ind], unid = I->f[1].ind;
        u_usa(c, d);
        w[0] = 3u | ((uint32_t)(I->d.masc & 15) << 11);
        w[1] = (unid << 16) | ((I->op == RI_TXB ? 4u : I->op == RI_TXL ? 5u : 1u) << 22);
        w[2] = (s.addr & 127u) | (sw << 8) | ((d & 127u) << 16) | (0xE4u << 24);
        c->pend[d] = 1;
        c->o->amost |= 1u << unid;
        c->o->fs_tex++;
    }
    c->ult_tex = c->n - 1;
    return 1;
}

/* ------------------------------------------------------------ blobs */
static uint8_t *blob(const gpu3d_r5_prog_t *h, const uint32_t *w, int nw, int *nb)
{
    int n = (int)sizeof *h + nw * 4 + 1;
    uint8_t *b = aloca((size_t)n);
    if (!b) return NULL;
    memcpy(b, h, sizeof *h);
    if (nw) memcpy(b + sizeof *h, w, (size_t)nw * 4);
    b[n - 1] = 0;
    *nb = n;
    return b;
}

void sgl_r5_liberar(sgl_r5_prog_t *o)
{
    if (o->vs) libera(o->vs);
    if (o->fs) libera(o->fs);
    for (int e = 0; e < 2; e++) if (o->imed[e]) libera(o->imed[e]);
    memset(o, 0, sizeof *o);
}

/* ------------------------------------------------------------ todo */
int sgl_r5_traduzir(const sgl_r5_entrada_t *e, sgl_r5_prog_t *o)
{
    memset(o, 0, sizeof *o);
    const ri_prog_t *pv = e->pv, *pf = e->pf;
    char *mot = o->motivo;
    ri_plano_t lv, lf;
    memset(&lv, 0, sizeof lv); memset(&lf, 0, sizeof lf);
    int *mv = NULL, *mf = NULL, ok = 0;
    uint32_t *wv = NULL, *wf = NULL;
    /* entradas del FS: las varyings van a las coordenadas 0 .. nvary - 1 (registros 2 ..), gl_FragCoord detrás */
    int ent_hw[RI_MAX_ENT], ent_pos = -1;
    for (int r = 0; r < RI_MAX_ENT; r++) ent_hw[r] = -1;
    if (e->nvary > G3D4_R5_VARYINGS) { falha(mot, "demasiadas varyings"); goto fim; }
    for (int k = 0; k < e->nvary; k++) if (e->vary_ent[k] >= 0 && e->vary_ent[k] < RI_MAX_ENT) ent_hw[e->vary_ent[k]] = 2 + k;
    for (int r = 0; r < pf->nent; r++) {
        int sem = pf->ent[r].sem;
        if (sem == RI_SEM_POSICAO) ent_pos = r;
        else if (sem == RI_SEM_FACE && pf->usa_face) { falha(mot, "gl_FrontFacing"); goto fim; }
        else if (sem == RI_SEM_PONTO_COORD && pf->usa_ponto_coord) { falha(mot, "gl_PointCoord"); goto fim; }
    }
    if (ent_pos >= 0 && !pf->usa_fragcoord) ent_pos = -1;
    /* lo que la autoprueba de esta tarjeta vio mal (sgl2_gpu.c) */
    if (e->opcoes & (SGL_R5_OP_SEM_TRIG | SGL_R5_OP_SEM_DERIV | SGL_R5_OP_SEM_KILL)) {
        for (int i = 0; i < pf->nins; i++) {
            int op = pf->ins[i].op;
            if ((e->opcoes & SGL_R5_OP_SEM_TRIG) && (op == RI_SIN || op == RI_COS)) { falha(mot, "seno/coseno (la autoprueba los vio mal)"); goto fim; }
            if ((e->opcoes & SGL_R5_OP_SEM_DERIV) && (op == RI_DDX || op == RI_DDY)) { falha(mot, "derivadas (la autoprueba las vio mal)"); goto fim; }
            if ((e->opcoes & SGL_R5_OP_SEM_KILL) && op == RI_KILL) { falha(mot, "discard (la autoprueba lo vio mal)"); goto fim; }
        }
    }
    if (ent_pos >= 0 && (e->opcoes & SGL_R5_OP_SEM_FCOORD)) { falha(mot, "gl_FragCoord (la autoprueba lo vio mal)"); goto fim; }
    o->fragcoord = ent_pos >= 0;
    o->ntc = e->nvary + o->fragcoord;
    if (o->ntc > G3D4_R5_VARYINGS) { falha(mot, "demasiadas varyings con gl_FragCoord"); goto fim; }
    /* 1. sin saltos */
    if (!ri_aplanar(pv, e->uv, 6 * G3D4_R5_VS_INST, &lv)) { copia_texto(mot, "vertices: ", 96); copia_texto(mot + 10, lv.motivo, 86); goto fim; }
    if (!ri_aplanar(pf, e->uf, 6 * G3D4_R5_FS_INST, &lf)) { copia_texto(mot, "fragmentos: ", 96); copia_texto(mot + 12, lf.motivo, 84); goto fim; }
    if ((e->opcoes & SGL_R5_OP_SEM_PRED) && (lv.predicado || lf.predicado)) { falha(mot, "condiciones por pixel (la autoprueba las vio mal)"); goto fim; }
    memcpy(o->dep[0], lv.dep, sizeof lv.dep); memcpy(o->dep[1], lf.dep, sizeof lf.dep);
    o->ndep = lv.ndep + lf.ndep;
    /* 2. lo que la máquina no tiene */
    if (!vs_baixar(&lv, mot) || !fs_baixar(&lf, ent_pos, e->opcoes, e->envolver, mot)) goto fim;
    ri_lin_morto(lv.ins, &lv.nins, lv.ntemp);
    ri_lin_morto(lf.ins, &lf.nins, lf.ntemp);
    /* 3. registros */
    mv = aloca((size_t)(lv.ntemp + 1) * sizeof(int));
    mf = aloca((size_t)(lf.ntemp + 1) * sizeof(int));
    if (!mv || !mf) { falha(mot, "sin memoria"); goto fim; }
    int usv = 0, usf = 0;
    if (!alocar(lv.ins, lv.nins, lv.ntemp, 0, G3D4_R5_VS_TEMPS - 2, mv, &usv)) { falha(mot, "vertices: no caben en 30 temporales"); goto fim; }
    if (!alocar(lf.ins, lf.nins, lf.ntemp, 2 + o->ntc, G3D4_R5_FS_TEMPS, mf, &usf)) { falha(mot, "fragmentos: no caben en 128 temporales"); goto fim; }
    /* 4. el PVS: salida 0 la posición, 1 y 2 los colores (a cero, como v2), 3 + k la coordenada k */
    wv = aloca((size_t)G3D4_R5_VS_INST * 16);
    wf = aloca((size_t)G3D4_R5_FS_INST * 24);
    if (!wv || !wf) { falha(mot, "sin memoria"); goto fim; }
    vctx_t vc = { o, mv, wv, 0, G3D4_R5_VS_INST * 4, usv, mot };
    int sai_pos = -1;
    for (int r = 0; r < pv->nsai; r++) if (pv->sai[r].sem == RI_SEM_POSICAO) sai_pos = r;
    int escrita_tc[G3D4_R5_VARYINGS] = { 0 }, escrita_pos = 0;
    for (int i = 0; i < lv.nins && !mot[0]; i++) {
        const ri_ins_t *I = &lv.ins[i];
        if (I->d.arq == RI_TEMP) { v_emitir(&vc, I, PVS_DT, (uint32_t)mv[I->d.ind]); continue; }
        if (I->d.arq != RI_SAI) continue;
        if (I->d.ind == sai_pos) {
            v_emitir(&vc, I, PVS_DS, 0); escrita_pos = 1;
            if (o->fragcoord) { v_emitir(&vc, I, PVS_DS, 3u + (uint32_t)e->nvary); escrita_tc[e->nvary] = 1; }
        }
        for (int k = 0; k < e->nvary; k++)
            if (e->mapa_vary[e->vary_ent[k]] == I->d.ind) { v_emitir(&vc, I, PVS_DS, 3u + (uint32_t)k); escrita_tc[k] = 1; }
    }
    {
        /* lo que nadie escribe, a cero (un origen cualquiera con las cuatro componentes a 0) */
        vop_t z;
        memset(&z, 0, sizeof z);
        z.cls = PVS_T; z.sw[0] = z.sw[1] = z.sw[2] = z.sw[3] = 4;
        if (!escrita_pos) v_ins(&vc, pvs_d(VE_ADD, 0, 0, PVS_DS, 0, 15, 0), pvs_o(&z), pvs_z(&z), pvs_z(&z));
        for (uint32_t s = 1; s <= 2; s++) v_ins(&vc, pvs_d(VE_ADD, 0, 0, PVS_DS, s, 15, 0), pvs_o(&z), pvs_z(&z), pvs_z(&z));
        for (int k = 0; k < o->ntc; k++)
            if (!escrita_tc[k]) v_ins(&vc, pvs_d(VE_ADD, 0, 0, PVS_DS, 3u + (uint32_t)k, 15, 0), pvs_o(&z), pvs_z(&z), pvs_z(&z));
    }
    if (mot[0]) goto fim;
    /* 5. el US */
    uctx_t uc;
    memset(&uc, 0, sizeof uc);
    uc.o = o; uc.mapa = mf; uc.ent_hw = ent_hw; uc.w = wf; uc.max = G3D4_R5_FS_INST; uc.ult_tex = -1; uc.max_temp = 1 + o->ntc; uc.mot = mot;
    if (ent_pos >= 0) ent_hw[ent_pos] = 2 + e->nvary;
    int saiu = 0;
    for (int i = 0; i < lf.nins && !mot[0]; i++) {
        const ri_ins_t *I = &lf.ins[i];
        if (I->op == RI_TEX || I->op == RI_TXB || I->op == RI_TXL || I->op == RI_KILL) {
            if (I->op != RI_KILL && pf->amost_tipo[I->f[1].ind] == RI_TEX_CUBO) o->cubo |= 1u << I->f[1].ind;
            u_tex(&uc, I);
            continue;
        }
        u_fechar_bloco(&uc);
        if (I->d.arq == RI_SAI) {
            if (pf->sai[I->d.ind].sem != RI_SEM_COR || saiu) continue;
            u_alu(&uc, I, 1);
            saiu = 1;
            continue;
        }
        u_alu(&uc, I, 0);
    }
    if (!saiu && !mot[0]) {
        /* sin gl_FragColor: negro transparente (como la CPU, que empieza las salidas a cero) */
        u_fechar_bloco(&uc);
        uint32_t *w = u_nova(&uc);
        if (w) {
            w[0] = 1u | (1u << 2) | (7u << 15) | (1u << 18) | (1u << 8);
            w[1] = w[2] = US_NADA | (US_NADA << 10) | (US_NADA << 20);
            w[3] = (S0 << 2) | (S0 << 5) | (S0 << 8) | (((S0 << 2) | (S0 << 5) | (S0 << 8)) << 13);
            w[4] = (S0 << 14) | (S0 << 21);
            w[5] = (((S0 << 2) | (S0 << 5) | (S0 << 8)) << 12) | (S0 << 27);
        }
    }
    if (mot[0]) goto fim;
    /* la salida tiene que ser la última (r500_fragprog_emit.c) */
    if ((uc.w[(size_t)(uc.n - 1) * 6] & 3u) != 1u) { falha(mot, "la salida no es la ultima instruccion"); goto fim; }
    /* 6. los binarios */
    gpu3d_r5_prog_t h;
    memset(&h, 0, sizeof h);
    h.magia = G3D4_R5_MAGIA_VS; h.versao = G3D4_R5_VERSAO; h.n = (uint32_t)(vc.n / 4);
    h.temps = (uint32_t)(usv + 2); h.consts = (uint32_t)o->nk[0]; h.nent = (uint32_t)pv->nent; h.ntc = (uint32_t)o->ntc;
    o->vs = blob(&h, wv, vc.n, &o->nvs);
    memset(&h, 0, sizeof h);
    h.magia = G3D4_R5_MAGIA_FS; h.versao = G3D4_R5_VERSAO; h.n = (uint32_t)uc.n;
    h.temps = (uint32_t)uc.max_temp + 1; h.consts = (uint32_t)o->nk[1]; h.nent = (uint32_t)o->ntc; h.ntc = (uint32_t)o->ntc;
    h.amost = o->amost; h.cubo = o->cubo;
    o->fs = blob(&h, wf, uc.n * 6, &o->nfs);
    if (!o->vs || !o->fs) { falha(mot, "sin memoria"); goto fim; }
    o->vs_inst = vc.n / 4; o->fs_inst = uc.n; o->vs_temps = usv + 2; o->fs_temps = uc.max_temp + 1;
    /* los inmediatos se quedan con el programa (los lee sgl_r5_constantes en cada dibujo) */
    o->imed[0] = lv.imed; o->nimed[0] = lv.nimed; lv.imed = NULL;
    o->imed[1] = lf.imed; o->nimed[1] = lf.nimed; lf.imed = NULL;
    ok = 1;
fim:
    ri_plano_liberar(&lv);
    ri_plano_liberar(&lf);
    if (mv) libera(mv);
    if (mf) libera(mf);
    if (wv) libera(wv);
    if (wf) libera(wf);
    if (!ok) {
        char m[96];
        copia_texto(m, o->motivo[0] ? o->motivo : "no se pudo traducir", sizeof m);
        sgl_r5_liberar(o);
        copia_texto(o->motivo, m, sizeof o->motivo);
    }
    return ok;
}
