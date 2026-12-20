// SPDX-License-Identifier: GPL-3.0-only
/* r500_falso.c - una R500 de mentira en el PC para gpu3d v4 (D490): se enchufa en sgl2_gpu.c (sgl2_op_anfitriao) cuando el
 * entorno tiene SGL2_R500_FALSO=1, y así es20conf y es20demo del PC pasan por TODO el camino de la libsgl de la R500 (traducción
 * en el primer dibujo, variantes, constantes, limpiezas, autoprueba escena a escena, recursos y lecturas) sin la tarjeta.
 *
 * Los programas se ejecutan con el simulador (r500_sim.h): el de vértices por vértice y el de fragmentos de 2x2 en 2x2. El resto
 * es un rasterizador sencillo (coma flotante, centros de píxel, corrección de perspectiva, sin recorte: los triángulos con
 * alguna w <= 0 se descartan), muestreo con niveles por las derivadas del cuadrado, Z, esténcil de las dos caras, mezcla,
 * máscaras y tijera, como lo pide gpu3d v4 (abi.h). No es un modelo de la R500 para medir píxeles finos: sirve para que el
 * código de la libsgl y la traducción corran de verdad y para ver errores gordos (h490 «falso»).
 *
 * Se compila con la libsgl del anfitrión: gcc ... -DSGL_ANFITRIAO -DSGL_ES2 programa.c tests/sgl/r500_falso.c libsgl... -lm */
#include "sgl_ri.h"
#include "../../kernel/inc/abi.h"
#include "r500_sim.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

extern int (*sgl2_op_anfitriao)(unsigned o, unsigned a, unsigned b, unsigned c, const void *ptr);
const void *sgl2_ptr(unsigned h);
#define P(h) ((const void *)sgl2_ptr(h))

typedef struct { int usado; gpu3d_r5_prog_t hv, hf; uint32_t *pv, *pf; } fprog_t;
typedef struct {
    int usado; unsigned tipo, larg, alt, niveis, faces, zbits, est;
    uint32_t *px[6][G3D4_NIVEIS];       /* 0xAARRGGBB, fila 0 = abajo (t = 0) */
    float *z; uint8_t *e;
} frec_t;
static fprog_t PR[G3D4_PROGRAMAS];
static frec_t *RS;
static unsigned n_des, n_rech, n_npot_rech;

static unsigned nivel_l(const frec_t *r, int k) { unsigned v = r->larg >> k; return v ? v : 1; }
static unsigned nivel_a(const frec_t *r, int k) { unsigned v = r->alt >> k; return v ? v : 1; }
static float fl(uint32_t b) { float f; memcpy(&f, &b, 4); return f; }

static void rec_soltar(frec_t *r)
{
    for (int f = 0; f < 6; f++) for (int k = 0; k < G3D4_NIVEIS; k++) free(r->px[f][k]);
    free(r->z); free(r->e);
    memset(r, 0, sizeof *r);
}

/* ------------------------------------------------------------ texturas */
static const gpu3d_v4_des_t *D;   /* el dibujo en curso (para el muestreo) */

static void texel(const frec_t *r, int face, int k, int x, int y, unsigned wrap_s, unsigned wrap_t, float o[4])
{
    int l = (int)nivel_l(r, k), a = (int)nivel_a(r, k);
    #define ENV(c, n, w) do { if ((w) == 0) { c %= n; if (c < 0) c += n; } else if ((w) == 2) { int p = 2 * n; c %= p; if (c < 0) c += p; if (c >= n) c = p - 1 - c; } \
                              else { if (c < 0) c = 0; if (c >= n) c = n - 1; } } while (0)
    ENV(x, l, wrap_s); ENV(y, a, wrap_t);
    #undef ENV
    uint32_t p = r->px[face][k] ? r->px[face][k][y * l + x] : 0xFF000000u;
    o[0] = ((p >> 16) & 255) / 255.0f; o[1] = ((p >> 8) & 255) / 255.0f; o[2] = (p & 255) / 255.0f; o[3] = (p >> 24) / 255.0f;
}

static void amostra_nivel(const frec_t *r, const gpu3d_v4_amostra_t *s, int face, int k, float u, float v, int linear, float o[4])
{
    int l = (int)nivel_l(r, k), a = (int)nivel_a(r, k);
    float x = u * l - 0.5f, y = v * a - 0.5f;
    if (!linear) { texel(r, face, k, (int)floorf(u * l), (int)floorf(v * a), s->wrap_s, s->wrap_t, o); return; }
    int x0 = (int)floorf(x), y0 = (int)floorf(y);
    float fx = x - x0, fy = y - y0, t[4][4];
    texel(r, face, k, x0, y0, s->wrap_s, s->wrap_t, t[0]); texel(r, face, k, x0 + 1, y0, s->wrap_s, s->wrap_t, t[1]);
    texel(r, face, k, x0, y0 + 1, s->wrap_s, s->wrap_t, t[2]); texel(r, face, k, x0 + 1, y0 + 1, s->wrap_s, s->wrap_t, t[3]);
    for (int c = 0; c < 4; c++) o[c] = (t[0][c] * (1 - fx) + t[1][c] * fx) * (1 - fy) + (t[2][c] * (1 - fx) + t[3][c] * fx) * fy;
}

/* dirección -> cara y (s, t), como GL */
static int cubo_face(const float d[3], float *s, float *t)
{
    float ax = fabsf(d[0]), ay = fabsf(d[1]), az = fabsf(d[2]), ma, sc, tc;
    int f;
    if (ax >= ay && ax >= az) { ma = ax; f = d[0] > 0 ? 0 : 1; sc = d[0] > 0 ? -d[2] : d[2]; tc = -d[1]; }
    else if (ay >= az) { ma = ay; f = d[1] > 0 ? 2 : 3; sc = d[0]; tc = d[1] > 0 ? d[2] : -d[2]; }
    else { ma = az; f = d[2] > 0 ? 4 : 5; sc = d[2] > 0 ? d[0] : -d[0]; tc = -d[1]; }
    if (ma == 0) ma = 1;
    *s = 0.5f * (sc / ma + 1); *t = 0.5f * (tc / ma + 1);
    return f;
}

static void amostrar4(int unid, int cubo, int op, float c[4][4], float out[4][4])
{
    const gpu3d_v4_amostra_t *s = &D->am[1][unid];
    const frec_t *r = s->rec < G3D4_RECURSOS ? &RS[s->rec] : NULL;
    if (!r || !r->usado) { for (int v = 0; v < 4; v++) { out[v][0] = out[v][1] = out[v][2] = 0; out[v][3] = 1; } return; }
    float u[4], w[4];
    int face[4];
    for (int v = 0; v < 4; v++) {
        if (cubo) face[v] = cubo_face(c[v], &u[v], &w[v]);
        else { face[v] = 0; u[v] = c[v][0]; w[v] = c[v][1]; }
    }
    /* el nivel de detalle por las derivadas del cuadrado (vías 0 1 / 2 3) */
    float dux = (u[1] - u[0]) * r->larg, dvx = (w[1] - w[0]) * r->alt, duy = (u[2] - u[0]) * r->larg, dvy = (w[2] - w[0]) * r->alt;
    float rho = fmaxf(sqrtf(dux * dux + dvx * dvx), sqrtf(duy * duy + dvy * dvy));
    float lod = rho > 0 ? log2f(rho) : -100.0f;
    for (int v = 0; v < 4; v++) {
        float l = lod;
        if (op == 4) l += c[v][3];
        if (op == 5) l = c[v][3];
        int mag = l <= 0 || r->niveis <= 1 || !s->min_mip;
        if (mag) { amostra_nivel(r, s, face[v], 0, u[v], w[v], l <= 0 ? (int)s->mag_img : (int)s->min_img, out[v]); continue; }
        float lc = l > (float)(r->niveis - 1) ? (float)(r->niveis - 1) : l;
        if (s->min_mip == 1) { int k = (int)floorf(lc + 0.5f); amostra_nivel(r, s, face[v], k, u[v], w[v], (int)s->min_img, out[v]); }
        else {
            int k = (int)floorf(lc); float f = lc - k, a[4], b[4];
            int k1 = k + 1 < (int)r->niveis ? k + 1 : k;
            amostra_nivel(r, s, face[v], k, u[v], w[v], (int)s->min_img, a); amostra_nivel(r, s, face[v], k1, u[v], w[v], (int)s->min_img, b);
            for (int q = 0; q < 4; q++) out[v][q] = a[q] * (1 - f) + b[q] * f;
        }
    }
}

/* ------------------------------------------------------------ fragmentos */
static int cmp(unsigned f, float a, float b)
{
    switch (f & 7) { case 0: return 0; case 1: return a < b; case 2: return a == b; case 3: return a <= b; case 4: return a > b; case 5: return a != b; case 6: return a >= b; default: return 1; }
}
static uint8_t est_op(unsigned op, uint8_t v, uint8_t ref)
{
    switch (op & 7) { case 0: return v; case 1: return 0; case 2: return ref; case 3: return v < 255 ? v + 1 : 255; case 4: return v ? v - 1 : 0;
                      case 5: return (uint8_t)(v + 1); case 6: return (uint8_t)(v - 1); default: return (uint8_t)~v; }
}
static float fator(unsigned f, const float s[4], const float d[4], int c)
{
    switch (f) {
    case 0: return 0; case 1: return 1; case 2: return s[c]; case 3: return 1 - s[c]; case 4: return d[c]; case 5: return 1 - d[c];
    case 6: return s[3]; case 7: return 1 - s[3]; case 8: return d[3]; case 9: return 1 - d[3];
    case 14: return c == 3 ? 1 : fminf(s[3], 1 - d[3]);
    default: return 1;
    }
}

static void pixel(frec_t *rc, frec_t *rz, int x, int y, float z, const float cor[4], int frente)
{
    const gpu3d_v4_estado_t *e = &D->e;
    if (x < 0 || y < 0 || x >= (int)rc->larg || y >= (int)rc->alt) return;
    if (e->tij_on && (x < e->tij[0] || y < e->tij[1] || x >= e->tij[0] + e->tij[2] || y >= e->tij[1] + e->tij[3])) return;
    int zi = rz ? y * (int)rz->larg + x : 0;
    if (rz && e->est_on && rz->e) {
        const gpu3d_v4_est_t *s = &e->est[frente ? 0 : 1];
        uint8_t v = rz->e[zi], m = (uint8_t)s->masc_v, ref = (uint8_t)s->ref;
        int pasa = cmp(s->func, (float)(ref & m), (float)(v & m));
        if (!pasa) { rz->e[zi] = (uint8_t)((v & ~s->masc_e) | (est_op(s->falha, v, ref) & s->masc_e)); return; }
        int zp = !e->z_on || cmp(e->z_func, z, rz->z[zi]);
        rz->e[zi] = (uint8_t)((v & ~s->masc_e) | (est_op(zp ? s->zpassa : s->zfalha, v, ref) & s->masc_e));
        if (!zp) return;
    } else if (rz && e->z_on && !cmp(e->z_func, z, rz->z[zi])) return;
    if (rz && e->z_on && e->z_escrita) rz->z[zi] = z;
    uint32_t *p = &rc->px[0][0][y * (int)rc->larg + x];
    float d[4] = { ((*p >> 16) & 255) / 255.0f, ((*p >> 8) & 255) / 255.0f, (*p & 255) / 255.0f, (*p >> 24) / 255.0f }, s[4], o[4];
    for (int c = 0; c < 4; c++) s[c] = cor[c] < 0 ? 0 : cor[c] > 1 ? 1 : cor[c];
    if (e->mez_on) {
        for (int c = 0; c < 4; c++) {
            unsigned fs = c < 3 ? e->src_rgb : e->src_a, fd = c < 3 ? e->dst_rgb : e->dst_a, q = c < 3 ? e->eq_rgb : e->eq_a;
            float a = s[c] * fator(fs, s, d, c), b = d[c] * fator(fd, s, d, c);
            o[c] = q == 1 ? a - b : q == 2 ? b - a : a + b;
            o[c] = o[c] < 0 ? 0 : o[c] > 1 ? 1 : o[c];
        }
    } else memcpy(o, s, 16);
    uint32_t n = *p;
    static const int sh[4] = { 16, 8, 0, 24 };
    for (int c = 0; c < 4; c++) if (e->masc_cor & (1u << c)) n = (n & ~(255u << sh[c])) | ((uint32_t)(o[c] * 255.0f + 0.5f) << sh[c]);
    *p = n;
}

typedef struct { float x, y, z, iw; float tc[G3D4_R5_VARYINGS][4]; int ok; } fvert_t;

static void triangulo(const fprog_t *P, const fvert_t *a, const fvert_t *b, const fvert_t *c, frec_t *rc, frec_t *rz, const float (*kf)[4])
{
    if (!a->ok || !b->ok || !c->ok) return;
    float area = (b->x - a->x) * (c->y - a->y) - (c->x - a->x) * (b->y - a->y);
    if (area == 0) return;
    int ccw = area > 0, frente = D->e.frente_ccw ? ccw : !ccw;
    if ((D->e.cull & 1) && frente) return;
    if ((D->e.cull & 2) && !frente) return;
    if (area < 0) { const fvert_t *t = b; b = c; c = t; area = -area; }
    /* regla de arriba-izquierda (con y hacia arriba y en sentido antihorario): un píxel sobre una arista compartida, una vez */
    const fvert_t *ar[3][2] = { { b, c }, { c, a }, { a, b } };
    int tl[3];
    for (int k = 0; k < 3; k++) { float dx = ar[k][1]->x - ar[k][0]->x, dy = ar[k][1]->y - ar[k][0]->y; tl[k] = dy < 0 || (dy == 0 && dx < 0); }
    int x0 = (int)floorf(fminf(a->x, fminf(b->x, c->x))), x1 = (int)ceilf(fmaxf(a->x, fmaxf(b->x, c->x)));
    int y0 = (int)floorf(fminf(a->y, fminf(b->y, c->y))), y1 = (int)ceilf(fmaxf(a->y, fmaxf(b->y, c->y)));
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > (int)rc->larg) x1 = (int)rc->larg;
    if (y1 > (int)rc->alt) y1 = (int)rc->alt;
    x0 &= ~1; y0 &= ~1;
    int ntc = (int)P->hf.ntc;
    for (int qy = y0; qy < y1; qy += 2)
        for (int qx = x0; qx < x1; qx += 2) {
            float w[4][3];
            int dentro = 0;
            for (int v = 0; v < 4; v++) {
                float px = qx + (v & 1) + 0.5f, py = qy + (v >> 1) + 0.5f;
                w[v][0] = ((b->x - px) * (c->y - py) - (c->x - px) * (b->y - py)) / area;
                w[v][1] = ((c->x - px) * (a->y - py) - (a->x - px) * (c->y - py)) / area;
                w[v][2] = ((a->x - px) * (b->y - py) - (b->x - px) * (a->y - py)) / area;
                int ok = 1;
                for (int k = 0; k < 3; k++) if (w[v][k] < 0 || (w[v][k] == 0 && !tl[k])) ok = 0;
                if (ok) dentro |= 1 << v;
            }
            if (!dentro) continue;
            static r5sim_fs_t m;
            memset(&m, 0, sizeof m);
            memcpy(m.k, kf, sizeof m.k);
            float z[4];
            for (int v = 0; v < 4; v++) {
                float pw = w[v][0] * a->iw + w[v][1] * b->iw + w[v][2] * c->iw;
                z[v] = w[v][0] * a->z + w[v][1] * b->z + w[v][2] * c->z;
                for (int k = 0; k < ntc; k++)
                    for (int q = 0; q < 4; q++)
                        m.t[2 + k][q][v] = (w[v][0] * a->tc[k][q] * a->iw + w[v][1] * b->tc[k][q] * b->iw + w[v][2] * c->tc[k][q] * c->iw) / pw;
            }
            if (!r5sim_fs(&m, P->pf, (int)P->hf.n, NULL, P->hf.cubo)) { fprintf(stderr, "r500_falso: %s\n", m.erro); return; }
            for (int v = 0; v < 4; v++) {
                if (!((dentro >> v) & 1) || ((m.morto >> v) & 1)) continue;
                float cor[4] = { m.cor[0][v], m.cor[1][v], m.cor[2][v], m.cor[3][v] };
                pixel(rc, rz, qx + (v & 1), qy + (v >> 1), z[v], cor, frente);
            }
        }
}

static int desenhar(const gpu3d_v4_des_t *d)
{
    if (d->programa >= G3D4_PROGRAMAS || !PR[d->programa].usado) return 1;
    const fprog_t *P = &PR[d->programa];
    frec_t *rc = &RS[d->alvo_cor], *rz = d->alvo_ze ? &RS[d->alvo_ze] : NULL;
    if (!rc->usado || rc->tipo == G3D4_R_ZE || (rz && !rz->usado)) return 1;
    if (d->natrib != P->hv.nent || d->nunif[0] < P->hv.consts || d->nunif[1] < P->hf.consts) { n_rech++; return 1; }
    if (d->e.off_on) return 1;
    /* D678: como el driver (r5v4_tex_valida): una NPOT solo recortando y sin mipmaps; la repetición es cosa del sombreador */
    for (unsigned u = 0; u < d->namostras[1] && u < G3D4_AMOSTRAS; u++) {
        const gpu3d_v4_amostra_t *s = &d->am[1][u];
        const frec_t *r = s->rec < G3D4_RECURSOS ? &RS[s->rec] : NULL;
        if (!r || !r->usado || r->tipo == G3D4_R_ZE) continue;
        if (((r->larg & (r->larg - 1)) || (r->alt & (r->alt - 1))) && (s->wrap_s != 1 || s->wrap_t != 1 || s->min_mip)) { n_npot_rech++; n_rech++; return 1; }
    }
    D = d;
    r5sim_tex4 = amostrar4;
    static float kv[256][4], kf[256][4];
    memset(kv, 0, sizeof kv); memset(kf, 0, sizeof kf);
    if (d->nunif[0]) memcpy(kv, P(d->unif[0]), d->nunif[0] * 16u);
    if (d->nunif[1]) memcpy(kf, P(d->unif[1]), d->nunif[1] * 16u);
    /* vértices */
    fvert_t *vs = calloc(d->nverts, sizeof *vs);
    char *feito = calloc(d->nverts, 1);
    const gpu3d_v4_estado_t *e = &d->e;
    float sx = e->vp[2] * 0.5f, ox = e->vp[0] + sx, sy = e->vp[3] * 0.5f, oy = e->vp[1] + sy, sz = fl(e->z_escala), oz = fl(e->z_trasl);
    unsigned ntri = d->modo == G3D4_PRIM_TRIANGULOS ? d->n / 3 : d->n >= 3 ? d->n - 2 : 0;
    for (unsigned j = 0; j < ntri * 3; j++) {
        unsigned t = j / 3, c = j % 3, p;
        if (d->modo == G3D4_PRIM_TRIANGULOS) p = j;
        else if (d->modo == G3D4_PRIM_LEQUE) p = c == 0 ? 0 : t + c;
        else p = (t & 1) ? (c == 0 ? t + 1 : c == 1 ? t : t + 2) : t + c;
        unsigned vi = d->tipo_ind == 2 ? ((const uint16_t *)P(d->indices))[p] : d->tipo_ind == 4 ? ((const uint32_t *)P(d->indices))[p] : p;
        if (vi >= d->nverts) { fprintf(stderr, "r500_falso: indice fuera\n"); free(vs); free(feito); return 1; }
        if (feito[vi]) continue;
        feito[vi] = 1;
        static r5sim_vs_t m;
        memset(&m, 0, sizeof m);
        memcpy(m.k, kv, sizeof kv);
        for (unsigned a = 0; a < d->natrib; a++) {
            const gpu3d_v4_atrib_t *at = &d->at[a];
            for (int q = 0; q < 4; q++) m.e[a][q] = q == 3 ? 1.0f : 0.0f;
            if (!at->ativo) { for (int q = 0; q < 4; q++) m.e[a][q] = fl(at->cte[q]); continue; }
            const float *f = (const float *)((const uint8_t *)P(at->dados) + (size_t)vi * at->passo);
            for (unsigned q = 0; q < at->comps; q++) m.e[a][q] = f[q];
        }
        if (!r5sim_vs(&m, P->pv, (int)P->hv.n)) { fprintf(stderr, "r500_falso: %s\n", m.erro); free(vs); free(feito); return 1; }
        fvert_t *v = &vs[vi];
        float cw = m.s[0][3];
        v->ok = cw > 1e-6f;
        if (v->ok) {
            v->iw = 1.0f / cw;
            v->x = m.s[0][0] * v->iw * sx + ox; v->y = m.s[0][1] * v->iw * sy + oy; v->z = m.s[0][2] * v->iw * sz + oz;
            if (v->z < 0) v->z = 0;
            if (v->z > 1) v->z = 1;
        }
        for (unsigned k = 0; k < P->hv.ntc; k++) memcpy(v->tc[k], m.s[3 + k], 16);
    }
    for (unsigned t = 0; t < ntri; t++) {
        unsigned id[3];
        for (unsigned c = 0; c < 3; c++) {
            unsigned j = t * 3 + c, p;
            if (d->modo == G3D4_PRIM_TRIANGULOS) p = j;
            else if (d->modo == G3D4_PRIM_LEQUE) p = c == 0 ? 0 : t + c;
            else p = (t & 1) ? (c == 0 ? t + 1 : c == 1 ? t : t + 2) : t + c;
            id[c] = d->tipo_ind == 2 ? ((const uint16_t *)P(d->indices))[p] : d->tipo_ind == 4 ? ((const uint32_t *)P(d->indices))[p] : p;
        }
        triangulo(P, &vs[id[0]], &vs[id[1]], &vs[id[2]], rc, rz, (const float (*)[4])kf);
    }
    free(vs); free(feito);
    n_des++;
    return 0;
}

/* ------------------------------------------------------------ las operaciones */
static int falso(unsigned o, unsigned a, unsigned b, unsigned c, const void *ptr)
{
    (void)b; (void)c;
    switch (o) {
    case GPU3D_OP_ABRIR: case GPU3D_OP_FECHAR:
        for (int i = 0; i < G3D4_PROGRAMAS; i++) { free(PR[i].pv); free(PR[i].pf); memset(&PR[i], 0, sizeof PR[i]); }
        for (int i = 0; i < G3D4_RECURSOS; i++) rec_soltar(&RS[i]);
        return 0;
    case GPU3D_OP_V4_CAPS: {
        gpu3d_v4_caps_t *k = (gpu3d_v4_caps_t *)ptr;
        memset(k, 0, sizeof *k);
        k->versao = 4; k->bits = G3D4_C_V4 | G3D4_C_ESTENCIL | G3D4_C_CUBO; k->max_lado = 2048; k->max_recursos = G3D4_RECURSOS;
        k->max_programas = G3D4_PROGRAMAS; k->max_bytes = G3D4_BYTES_MAX; k->formato = G3D4_FMT_R500;
        return 0;
    }
    case GPU3D_OP_V4_INFORME:
        if (a == 3 && ptr && getenv("SGL2_R500_FALSO_LOG")) fprintf(stderr, "[falso] %.*s\n", (int)b, (const char *)ptr);
        return 0;
    case GPU3D_OP_V4_PROGRAMA: {
        if (a >= G3D4_PROGRAMAS) return 1;
        free(PR[a].pv); free(PR[a].pf); memset(&PR[a], 0, sizeof PR[a]);
        if (!ptr) return 0;
        const gpu3d_v4_prog_t *g = ptr;
        const uint8_t *vs = P(g->vs), *fs = P(g->fs);
        fprog_t *p = &PR[a];
        memcpy(&p->hv, vs, sizeof p->hv); memcpy(&p->hf, fs, sizeof p->hf);
        if (p->hv.magia != G3D4_R5_MAGIA_VS || p->hf.magia != G3D4_R5_MAGIA_FS || g->nvs != 64 + p->hv.n * 16 + 1 || g->nfs != 64 + p->hf.n * 24 + 1) return 1;
        p->pv = malloc(p->hv.n * 16); p->pf = malloc(p->hf.n * 24);
        memcpy(p->pv, vs + 64, p->hv.n * 16); memcpy(p->pf, fs + 64, p->hf.n * 24);
        p->usado = 1;
        return 0;
    }
    case GPU3D_OP_V4_RECURSO: {
        const gpu3d_v4_rec_t *r = ptr;
        if (!r->id || r->id >= G3D4_RECURSOS) return -1;
        frec_t *x = &RS[r->id];
        rec_soltar(x);
        if (!r->larg) return 0;
        /* como el driver de las R6xx/R7xx (D491): sin Z de 16 con esténcil (solo DEPTH_8_24) */
        if (r->tipo == G3D4_R_ZE && r->zbits == 16 && r->estencil && getenv("SGL2_R500_FALSO_SEM_Z16E")) return 1;
        /* D678: como el driver (r5v4_dispor): una NPOT con mipmaps o de cubo no se crea */
        int npot = (r->larg & (r->larg - 1)) || (r->alt & (r->alt - 1));
        if (r->tipo != G3D4_R_ZE && npot && (r->niveis > 1 || r->tipo == G3D4_R_CUBO)) { n_npot_rech++; return 1; }
        x->usado = 1; x->tipo = r->tipo; x->larg = r->larg; x->alt = r->alt; x->niveis = r->niveis; x->faces = r->tipo == G3D4_R_CUBO ? 6 : 1;
        x->zbits = r->zbits; x->est = r->estencil;
        if (r->tipo == G3D4_R_ZE) { x->z = calloc(r->larg * r->alt, sizeof(float)); x->e = calloc(r->larg * r->alt, 1); }
        else for (unsigned f = 0; f < x->faces; f++) for (unsigned k = 0; k < r->niveis; k++) x->px[f][k] = calloc(nivel_l(x, (int)k) * nivel_a(x, (int)k), 4);
        return 0;
    }
    case GPU3D_OP_V4_SUBIR: {
        const gpu3d_v4_subir_t *s = ptr;
        frec_t *x = &RS[s->id];
        if (!x->usado || x->tipo == G3D4_R_ZE || s->nivel >= x->niveis) return 1;
        unsigned l = nivel_l(x, (int)s->nivel);
        const uint8_t *o = P(s->dados);
        for (unsigned j = 0; j < s->alt; j++) {
            unsigned y = s->y + (s->invertir ? s->alt - 1 - j : j);
            memcpy(&x->px[s->face][s->nivel][y * l + s->x], o + (size_t)j * s->passo, s->larg * 4);
        }
        return 0;
    }
    case GPU3D_OP_V4_LER: {
        const gpu3d_v4_ler_t *l = ptr;
        frec_t *x = &RS[l->rec];
        if (!x->usado || x->tipo == G3D4_R_ZE) return 1;
        uint8_t *d = (uint8_t *)P(l->dest);
        for (unsigned j = 0; j < l->alt; j++) memcpy(d + (long)j * l->passo, &x->px[0][0][(l->y + j) * x->larg + l->x], l->larg * 4);
        return 0;
    }
    case GPU3D_OP_V4_LIMPAR: {
        const gpu3d_v4_limpar_t *l = ptr;
        frec_t *rc = &RS[l->alvo_cor], *rz = l->alvo_ze ? &RS[l->alvo_ze] : NULL;
        if (!rc->usado) return 1;
        if (l->mascara & 1) {
            uint32_t p = 0;
            static const int sh[4] = { 16, 8, 0, 24 };
            for (int c = 0; c < 4; c++) { float v = fl(l->cor[c]); v = v < 0 ? 0 : v > 1 ? 1 : v; p |= (uint32_t)(v * 255.0f + 0.5f) << sh[c]; }
            for (unsigned i = 0; i < rc->larg * rc->alt; i++) rc->px[0][0][i] = p;
        }
        if (rz && rz->usado) {
            double z; uint32_t w[2] = { l->z_lo, l->z_hi }; memcpy(&z, w, 8);
            for (unsigned i = 0; i < rz->larg * rz->alt; i++) {
                if (l->mascara & 2) rz->z[i] = (float)z;
                if (l->mascara & 4) rz->e[i] = (uint8_t)l->est;
            }
        }
        return 0;
    }
    case GPU3D_OP_V4_DESENHAR: return desenhar(ptr);
    }
    return 1;
}

__attribute__((constructor)) static void enchufar(void)
{
    if (!getenv("SGL2_R500_FALSO")) return;
    RS = calloc(G3D4_RECURSOS, sizeof *RS);
    sgl2_op_anfitriao = falso;
    /* una «tarjeta» con otras convenciones: la autoprueba de la libsgl tiene que encontrarlas */
    r5sim_seno_rad = getenv("SGL2_R500_FALSO_SENO_RAD") != NULL;
    r5sim_ddy_neg = getenv("SGL2_R500_FALSO_DDY_NEG") != NULL;
}
__attribute__((destructor)) static void resumo(void)
{
    if (getenv("SGL2_R500_FALSO") && getenv("SGL2_R500_FALSO_LOG")) fprintf(stderr, "[falso] %u dibujos, %u rechazados\n", n_des, n_rech);
}
