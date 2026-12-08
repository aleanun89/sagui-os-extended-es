// SPDX-License-Identifier: GPL-3.0-or-later
/* quati_dibujo.h - cómo se dibuja una página de Quati (D496).
 *
 * Una sola descripción (dib_pagina) que se envía a un «sumidero» (sink_t) en twips, con el origen arriba a la izquierda de la hoja:
 * el rasterizador (la pantalla y el PNG, con antialias y giros) y el de PDF (vectores, texto real con fuentes incrustadas, imágenes
 * a su resolución). Lo que se ve y lo que se imprime sale del mismo código. Solo enteros. */
#ifndef QUATI_DIBUJO_H
#define QUATI_DIBUJO_H
#include "galeria.h"

extern const unsigned char fonte_sagui[256][16];

typedef struct sink {
    void *ctx;
    void (*guardar)(void *ctx);
    void (*restaurar)(void *ctx);
    void (*girar)(void *ctx, int cx, int cy, int grados);
    void (*recorte)(void *ctx, int x, int y, int l, int a);
    void (*poli)(void *ctx, const int *xy, int n, bool cerrado, uint32_t rel, uint32_t lin, int grosor, int guiones);
    void (*elipse)(void *ctx, int x, int y, int l, int a, uint32_t rel, uint32_t lin, int grosor, int guiones);
    void (*redond)(void *ctx, int x, int y, int l, int a, int r, uint32_t rel, uint32_t lin, int grosor, int guiones);
    void (*texto)(void *ctx, int x, int ybase, int fam, int est, int tam, uint32_t col, const char *t, int n, int extra);
    /* una imagen: destino x,y,l,a y la parte de la imagen que se ve (sx,sy,sl,sa en píxeles) */
    void (*imagen)(void *ctx, int res, int x, int y, int l, int a, int sx, int sy, int sl, int sa);
    void (*rgba)(void *ctx, const imagem_t *img, const uint8_t *alfa, int x, int y, int l, int a);
    bool pdf;                                  /* el sumidero PDF pide el WordArt a más resolución */
    /* un elemento de la galería (D538) como trazados vectoriales; solo lo tiene el PDF (NULL: se pasa por rgba) */
    void (*galeria)(void *ctx, const gal_item_t *it, int x, int y, int l, int a, uint32_t rel, uint32_t lin, int grosor);
} sink_t;

/* ------------------------------------------------------------ imágenes y WordArt en memoria */
static imagem_t RIMG[MAXRES];
static uint8_t  RIMG_ok[MAXRES];               /* 0 sin probar, 1 lista, 2 no se pudo */
static const imagem_t *res_imagen(int r)
{
    if (r < 0 || r >= D.nres || !D.res[r].datos) return NULL;
    if (RIMG_ok[r] == 0) {
        RIMG_ok[r] = imagem_decodificar(D.res[r].datos, D.res[r].n, &RIMG[r]) == 0 ? 1 : 2;
    }
    return RIMG_ok[r] == 1 ? &RIMG[r] : NULL;
}
static void res_cache_vaciar(void)
{
    for (int i = 0; i < MAXRES; i++) { if (RIMG_ok[i] == 1) imagem_liberar(&RIMG[i]); RIMG_ok[i] = 0; }
}

#define WA_N 24
typedef struct { bool vivo; char txt[TXT_WA]; int est, fam, sty, l, a; imagem_t img; uint8_t *alfa; } wa_cache_t;
static wa_cache_t WA[WA_N];
static int WA_sig;
static void wa_vaciar(void) { for (int i = 0; i < WA_N; i++) { if (WA[i].vivo) { imagem_liberar(&WA[i].img); libera(WA[i].alfa); } WA[i].vivo = false; } }
static const wa_cache_t *wa_obtener(const cuadro_t *c, int l, int a)
{
    for (int i = 0; i < WA_N; i++)
        if (WA[i].vivo && WA[i].est == c->west && WA[i].fam == c->wfam && WA[i].sty == c->wsty && WA[i].l == l && WA[i].a == a && compara_texto(WA[i].txt, c->wtxt) == 0) return &WA[i];
    wa_cache_t *w = &WA[WA_sig];
    WA_sig = (WA_sig + 1) % WA_N;
    if (w->vivo) { imagem_liberar(&w->img); libera(w->alfa); w->vivo = false; }
    if (!wordart_renderizar_rgba(c->wtxt, c->west, c->wfam, c->wsty, l, a, &w->img, &w->alfa)) return NULL;
    copia_texto(w->txt, c->wtxt, sizeof w->txt);
    w->est = c->west; w->fam = c->wfam; w->sty = c->wsty; w->l = l; w->a = a; w->vivo = true;
    return w;
}

/* ------------------------------------------------------------ formas */
static int qsen(int g) { return edvista_seno(g); }                  /* seno x 1000, grados enteros */
static int arco_pts(int *xy, int n, int cx, int cy, int rx, int ry, int g0, int g1, int pasos)
{
    for (int k = 0; k <= pasos; k++) {
        int g = g0 + (g1 - g0) * k / pasos;
        xy[2 * n] = cx + (int)((long long)rx * qsen(g + 90) / 1000);
        xy[2 * n + 1] = cy + (int)((long long)ry * qsen(g) / 1000);
        n++;
    }
    return n;
}
/* Los puntos de una forma poligonal en x,y,l,a (twips). Devuelve cuántos. */
static int forma_pts(int sub, int x, int y, int l, int a, int *xy)
{
    switch (sub) {
    case F_RECT: xy[0] = x; xy[1] = y; xy[2] = x + l; xy[3] = y; xy[4] = x + l; xy[5] = y + a; xy[6] = x; xy[7] = y + a; return 4;
    case F_TRIANGULO: xy[0] = x + l / 2; xy[1] = y; xy[2] = x + l; xy[3] = y + a; xy[4] = x; xy[5] = y + a; return 3;
    case F_ROMBO: xy[0] = x + l / 2; xy[1] = y; xy[2] = x + l; xy[3] = y + a / 2; xy[4] = x + l / 2; xy[5] = y + a; xy[6] = x; xy[7] = y + a / 2; return 4;
    case F_ESTRELLA: {
        int n = 0, cx = x + l / 2, cy = y + a / 2;
        for (int k = 0; k < 10; k++) {
            int g = -90 + 36 * k, rr = k & 1 ? 40 : 100;
            xy[2 * n] = cx + (int)((long long)(l / 2) * rr / 100 * qsen(g + 90) / 1000);
            xy[2 * n + 1] = cy + (int)((long long)(a / 2) * rr / 100 * qsen(g) / 1000);
            n++;
        }
        return n;
    }
    case F_FLECHA: {
        int cuerpo = a * 30 / 100, punta = l * 40 / 100;
        if (punta > l * 60 / 100) punta = l * 60 / 100;
        int ym = y + a / 2;
        int p[14] = { x, ym - cuerpo, x + l - punta, ym - cuerpo, x + l - punta, y, x + l, ym, x + l - punta, y + a, x + l - punta, ym + cuerpo, x, ym + cuerpo };
        memcpy(xy, p, sizeof p);
        return 7;
    }
    default: return 0;
    }
}

/* ------------------------------------------------------------ dibujo de un cuadro */
typedef struct { int pagnum; bool maestra; bool vista; } dopc_t;    /* vista: pantalla (se saltan cosas de impresión) */

static int celda_ancho_ok(int famid, int est, int tam_tw, const char *t, int n, int maxw)
{
    int w = 0, k = 0;
    for (; k < n; k++) {
        int cw = (int)((long long)pdfw_largura_char(famid, est, (unsigned char)t[k]) * tam_tw / 1000);
        if (w + cw > maxw) break;
        w += cw;
    }
    return k;
}

static void dib_texto_cuadro(const sink_t *s, const cuadro_t *c, const dopc_t *o)
{
    if (c->his < 0 || c->his >= D.nhis) return;
    disp_t tmp, *d;
    bool propio = false;
    if (o->maestra && o->pagnum > 0) {          /* maestra con un número de página real */
        cuadro_t *fr[48];
        int nfr = cadena_de(c->his, fr, 48);
        lay_flujo(&D.his[c->his], fr, nfr, o->pagnum, &tmp);
        d = &tmp; propio = true;
    } else { lay_todo(); d = &LAY[c->his]; }
    int fx = dmm_tw(c->x), fy = dmm_tw(c->y);
    for (int i = 0; i < d->n; i++) {
        const linea_t *l = &d->l[i];
        if (l->fid != c->id || (l->fin <= l->ini && !l->lista)) continue;
        int x = fx + l->x, yb = fy + l->y;
        if (l->lista) {                              /* viñeta o número del párrafo */
            const estilo_t *e = &D.est[l->mkst];
            int tam = e->tam * 20, yb0 = fy + l->y, xm = fx + l->mx;
            uint32_t col = 0xFF000000u | e->color;
            if (l->lista == LI_DISCO || l->lista == LI_CIRCULO) {
                int dd = tam * 3 / 10;
                s->elipse(s->ctx, xm + tam / 20, yb0 - tam * 35 / 100 - dd / 2, dd, dd, l->lista == LI_DISCO ? col : 0, col, tam / 30 + 5, 0);
            } else if (l->lista == LI_CUADRADO) {
                int dd = tam * 27 / 100, xy[8];
                forma_pts(F_RECT, xm + tam / 20, yb0 - tam * 35 / 100 - dd / 2, dd, dd, xy);
                s->poli(s->ctx, xy, 4, true, col, 0, 0, 0);
            } else if (l->mk[0]) s->texto(s->ctx, xm, yb0, e->famid, e->est & 3, tam, col, l->mk, (int)tam_texto(l->mk), 0);
        }
        int ini = l->ini, ti = l->tab0;
        while (ini < l->fin) {                       /* un tramo por cada cambio de estilo y por cada tabulador */
            int st = d->s[ini], fin = ini;
            const estilo_t *e = &D.est[st];
            int tam = e->tam * 20;
            if (d->t[ini] == '\t') {                 /* el tabulador: solo avanza, con su guía de relleno */
                const tabw_t *tb = &d->tw[ti++];
                if (tb->rell && tb->w > 0) {
                    int xy[4] = { x + tb->w / 8, yb - tam / 14, x + tb->w - tb->w / 8 - (tb->w > tam ? tam / 8 : 0), yb - tam / 14 };
                    int gr = tam / 18 + 4;
                    if (xy[2] > xy[0]) s->poli(s->ctx, xy, 2, false, 0, 0xFF000000u | e->color, tb->rell == REL_PUNTOS ? gr + 4 : gr, tb->rell == REL_PUNTOS ? 2 : tb->rell == REL_GUIONES ? 1 : 0);
                }
                x += tb->w;
                ini++;
                continue;
            }
            long ancho = 0;
            int sp = 0;
            while (fin < l->fin && d->s[fin] == st && d->t[fin] != '\t') { ancho += ancho_car(st, (unsigned char)d->t[fin]); if (d->t[fin] == ' ') sp++; fin++; }
            int extra = l->extra;
            int w = (int)((ancho + 500) / 1000) + extra * sp;
            s->texto(s->ctx, x, yb, e->famid, e->est & 3, tam, 0xFF000000u | e->color, d->t + ini, fin - ini, extra);
            if (e->sub) {
                int yy[4] = { x, yb + tam / 9, x + w, yb + tam / 9 };
                s->poli(s->ctx, yy, 2, false, 0, 0xFF000000u | e->color, tam / 16 + 6, 0);
            }
            x += w;
            ini = fin;
        }
    }
    if (propio) disp_liberar(&tmp);
}

/* ---- tablas (D537): varias líneas por celda con ajuste, celdas unidas, borde y fondo por celda y alto de fila automático ----
 * Texto de las celdas: filas separadas por \n, columnas por \t y saltos de línea dentro de la celda con \v. Formato de celdas (c->tabx, separado por «;»):
 *   u,fila,col,filas,cols   une un rectángulo de celdas (la celda de arriba a la izquierda manda)
 *   f,fila,col,RRGGBB       fondo de la celda     b,fila,col,grosor_dmm,RRGGBB   borde de la celda */
#define TB_FM 12
#define TB_CM 8
#define TB_LIN 12                                  /* líneas por celda que se dibujan */
typedef struct {
    int nf, nc, x[TB_CM + 1], y[TB_FM + 1];        /* límites de columnas y filas (twips, desde el cuadro) */
    uint8_t nr[TB_FM][TB_CM], ncs[TB_FM][TB_CM];   /* tamaño de la celda unida en su origen; 0 = tapada por otra */
    uint32_t fill[TB_FM][TB_CM], bcol[TB_FM][TB_CM];
    int bgr[TB_FM][TB_CM];
    const char *tx[TB_FM][TB_CM]; int ln[TB_FM][TB_CM];
    int alto;                                      /* alto que pide el contenido (twips) */
    bool desborda;                                 /* la tabla es más alta que su cuadro */
} tgeo_t;
static int tcel_lineas(int famid, int est, int tam, const char *t, int n, int maxw, int *ini, int *len, int maxl)
{
    int k = 0, i = 0;
    while (i <= n && k < maxl) {
        int pf = i;
        while (pf < n && t[pf] != '\v') pf++;
        int li = i;
        if (pf == li) { ini[k] = li; len[k] = 0; k++; }
        while (li < pf && k < maxl) {
            long w = 0;
            int j = li, sp = -1;
            for (; j < pf; j++) {
                int cw = pdfw_largura_char(famid, est, (unsigned char)t[j]) * tam / 1000;
                if (w + cw > maxw && j > li) break;
                if (t[j] == ' ') sp = j;
                w += cw;
            }
            int fin = j;
            int sig = j;
            if (j < pf && sp > li) { fin = sp; sig = sp + 1; }
            ini[k] = li; len[k] = fin - li; k++;
            li = sig;
        }
        i = pf + 1;
    }
    return k ? k : 1;
}
static void tabla_geom(const cuadro_t *c, tgeo_t *g)
{
    memset(g, 0, sizeof *g);
    g->nf = limitar_i(c->nf, 1, TB_FM); g->nc = limitar_i(c->nc, 1, TB_CM);
    int W = dmm_tw(c->l), H = dmm_tw(c->a);
    for (int r = 0; r < g->nf; r++) for (int k = 0; k < g->nc; k++) { g->nr[r][k] = 1; g->ncs[r][k] = 1; }
    const char *p = c->tabx;
    while (*p) {                                                    /* formato de celdas */
        char tipo = *p;
        int v[5] = { 0, 0, 0, 0, 0 }, nv = 0;
        uint32_t col = 0;
        p++;
        while (*p == ',') {
            p++;
            if (nv == 2 + (tipo == 'b') && (tipo == 'f' || tipo == 'b')) { while ((*p >= '0' && *p <= '9') || (*p >= 'a' && *p <= 'f') || (*p >= 'A' && *p <= 'F')) { int d = *p <= '9' ? *p - '0' : (*p | 32) - 'a' + 10; col = col * 16 + (uint32_t)d; p++; } nv++; break; }
            if (nv < 5) { int x = 0; while (*p >= '0' && *p <= '9') x = x * 10 + (*p++ - '0'); v[nv++] = x; } else break;
        }
        while (*p && *p != ';') p++;
        if (*p == ';') p++;
        int r = v[0], k = v[1];
        if (r < 0 || r >= g->nf || k < 0 || k >= g->nc) continue;
        if (tipo == 'u') {
            int nr = limitar_i(v[2], 1, g->nf - r), nk = limitar_i(v[3], 1, g->nc - k);
            if (nr * nk < 2) continue;
            g->nr[r][k] = (uint8_t)nr; g->ncs[r][k] = (uint8_t)nk;
        } else if (tipo == 'f') g->fill[r][k] = 0xFF000000u | col;
        else if (tipo == 'b') { g->bgr[r][k] = v[2] > 0 ? dmm_tw(v[2]) : 10; g->bcol[r][k] = 0xFF000000u | col; }
    }
    for (int r = 0; r < g->nf; r++) for (int k = 0; k < g->nc; k++)    /* las celdas tapadas */
        if (g->nr[r][k] > 1 || g->ncs[r][k] > 1)
            for (int a = r; a < r + g->nr[r][k]; a++) for (int b = k; b < k + g->ncs[r][k]; b++) if (a != r || b != k) { g->nr[a][b] = 0; g->ncs[a][b] = 0; }
    int cw = W / g->nc;
    for (int k = 0; k <= g->nc; k++) g->x[k] = k == g->nc ? cw * g->nc : k * cw;
    const char *q = c->celdas;                                      /* texto de cada celda */
    for (int r = 0; r < g->nf; r++) {
        for (int k = 0; k < g->nc; k++) {
            const char *ini = q;
            while (*q && *q != '\t' && *q != '\n') q++;
            g->tx[r][k] = ini; g->ln[r][k] = (int)(q - ini);
            if (*q == '\t') q++;
            else { if (*q == '\n') q++; for (int z = k + 1; z < g->nc; z++) { g->tx[r][z] = q; g->ln[r][z] = 0; } break; }
        }
    }
    int tam = c->tam * 20, lh = tam * 117 / 100, pad = 80, padv = 40;
    int famid = D.est[0].famid;
    int minh = H / g->nf;
    int alto[TB_FM];
    for (int r = 0; r < g->nf; r++) alto[r] = minh;
    int ini_l[TB_LIN], len_l[TB_LIN];
    for (int r = 0; r < g->nf; r++) for (int k = 0; k < g->nc; k++) {          /* alto automático: lo que pide el texto de cada celda */
        if (!g->nr[r][k]) continue;
        int w = g->x[k + g->ncs[r][k]] - g->x[k] - 2 * pad;
        int nl = tcel_lineas(famid, c->cabecera && r == 0 ? 1 : 0, tam, g->tx[r][k], g->ln[r][k], w > 100 ? w : 100, ini_l, len_l, TB_LIN);
        int need = nl * lh + 2 * padv;
        int last = r + g->nr[r][k] - 1, have = 0;
        for (int a = r; a <= last; a++) have += alto[a];
        if (need > have) alto[last] += need - have;
    }
    g->y[0] = 0;
    for (int r = 0; r < g->nf; r++) g->y[r + 1] = g->y[r] + alto[r];
    g->alto = g->y[g->nf];
    g->desborda = g->alto > H + 2;
}
static bool tabla_desborda(const cuadro_t *c) { tgeo_t g; tabla_geom(c, &g); return g.desborda; }
static void dib_tabla(const sink_t *s, const cuadro_t *c)
{
    tgeo_t g;
    tabla_geom(c, &g);
    int fx = dmm_tw(c->x), fy = dmm_tw(c->y), W = dmm_tw(c->l);
    uint32_t borde = (c->linea >> 24) ? c->linea : 0xFF666666u;
    int gr = c->grosor > 0 ? dmm_tw(c->grosor) : 10;
    int tam = c->tam * 20, lh = tam * 117 / 100, famid = D.est[0].famid;
    if ((c->relleno >> 24)) { int xy[8]; forma_pts(F_RECT, fx, fy, W, g.alto, xy); s->poli(s->ctx, xy, 4, true, c->relleno, 0, 0, 0); }
    for (int r = 0; r < g.nf; r++) for (int k = 0; k < g.nc; k++) {
        if (!g.nr[r][k]) continue;
        int x0 = fx + g.x[k], y0 = fy + g.y[r], l = g.x[k + g.ncs[r][k]] - g.x[k], a = g.y[r + g.nr[r][k]] - g.y[r];
        uint32_t fondo = g.fill[r][k] ? g.fill[r][k] : (c->cabecera && r == 0 ? 0xFFE3E8EE : 0);
        int xy[8];
        forma_pts(F_RECT, x0, y0, l, a, xy);
        if (fondo) s->poli(s->ctx, xy, 4, true, fondo, 0, 0, 0);
        s->poli(s->ctx, xy, 4, true, 0, g.bgr[r][k] ? g.bcol[r][k] : borde, g.bgr[r][k] ? g.bgr[r][k] : gr, 0);
    }
    int ini_l[TB_LIN], len_l[TB_LIN];
    for (int r = 0; r < g.nf; r++) for (int k = 0; k < g.nc; k++) {
        if (!g.nr[r][k] || g.ln[r][k] == 0) continue;
        bool neg = c->cabecera && r == 0;
        int l = g.x[k + g.ncs[r][k]] - g.x[k], a = g.y[r + g.nr[r][k]] - g.y[r];
        int nl = tcel_lineas(famid, neg ? 1 : 0, tam, g.tx[r][k], g.ln[r][k], l - 160 > 100 ? l - 160 : 100, ini_l, len_l, TB_LIN);
        int y = fy + g.y[r] + (a - nl * lh) / 2 + tam * 93 / 100;
        for (int q = 0; q < nl; q++, y += lh)
            if (len_l[q] > 0) s->texto(s->ctx, fx + g.x[k] + 80, y, famid, neg ? 1 : 0, tam, 0xFF000000u, g.tx[r][k] + ini_l[q], len_l[q], 0);
    }
}

/* Dónde cae una imagen en su cuadro (destino en twips) y qué parte de ella se ve (en píxeles). false = sin imagen. */
static bool img_geom(const cuadro_t *c, int *odx, int *ody, int *odl, int *oda, int *osx, int *osy, int *osl, int *osa)
{
    int fx = dmm_tw(c->x), fy = dmm_tw(c->y), W = dmm_tw(c->l), H = dmm_tw(c->a);
    if (!(c->res >= 0 && c->res < D.nres && D.res[c->res].datos)) return false;
    int iw = D.res[c->res].ancho, ih = D.res[c->res].alto;
    if (iw <= 0 || ih <= 0) return false;
    {
        {
            int sx = (int)((long long)c->rx * iw / 1000), sy = (int)((long long)c->ry * ih / 1000);
            int sl = (int)((long long)c->rl * iw / 1000), sa = (int)((long long)c->ra * ih / 1000);
            if (sl < 1) sl = 1;
            if (sa < 1) sa = 1;
            if (sx + sl > iw) sl = iw - sx;
            if (sy + sa > ih) sa = ih - sy;
            if (sl < 1 || sa < 1) { sx = sy = 0; sl = iw; sa = ih; }
            int dx = fx, dy = fy, dl = W, da = H;
            if (c->sub == AJ_AJUSTAR) {
                if ((long long)sl * H > (long long)sa * W) { da = (int)((long long)W * sa / sl); dy = fy + (H - da) / 2; }
                else { dl = (int)((long long)H * sl / sa); dx = fx + (W - dl) / 2; }
            } else if (c->sub == AJ_RELLENAR) {
                if ((long long)sl * H > (long long)sa * W) {             /* sobra ancho: se recorta a los lados */
                    int nl = (int)((long long)sa * W / H);
                    sx += (sl - nl) / 2; sl = nl > 0 ? nl : 1;
                } else {
                    int na = (int)((long long)sl * H / W);
                    sy += (sa - na) / 2; sa = na > 0 ? na : 1;
                }
            }
            *odx = dx; *ody = dy; *odl = dl; *oda = da; *osx = sx; *osy = sy; *osl = sl; *osa = sa;
            return true;
        }
    }
    return false;
}

static void dib_imagen(const sink_t *s, const cuadro_t *c)
{
    int fx = dmm_tw(c->x), fy = dmm_tw(c->y), W = dmm_tw(c->l), H = dmm_tw(c->a);
    if ((c->relleno >> 24)) { int xy[8]; forma_pts(F_RECT, fx, fy, W, H, xy); s->poli(s->ctx, xy, 4, true, c->relleno, 0, 0, 0); }
    int dx, dy, dl, da, sx, sy, sl, sa;
    if (img_geom(c, &dx, &dy, &dl, &da, &sx, &sy, &sl, &sa)) s->imagen(s->ctx, c->res, dx, dy, dl, da, sx, sy, sl, sa);
    else {                                                          /* imagen que falta: aspa gris */
        int xy[8]; forma_pts(F_RECT, fx, fy, W, H, xy);
        s->poli(s->ctx, xy, 4, true, 0xFFEFEFEF, 0xFF999999, 10, 0);
        int d1[4] = { fx, fy, fx + W, fy + H }, d2[4] = { fx + W, fy, fx, fy + H };
        s->poli(s->ctx, d1, 2, false, 0, 0xFF999999, 10, 0); s->poli(s->ctx, d2, 2, false, 0, 0xFF999999, 10, 0);
    }
    if ((c->linea >> 24) && c->grosor > 0) { int xy[8]; forma_pts(F_RECT, fx, fy, W, H, xy); s->poli(s->ctx, xy, 4, true, 0, c->linea, dmm_tw(c->grosor), c->guiones); }
}

static void flecha_pts(int x0, int y0, int x1, int y1, int gr, int *xy)     /* punta en (x1, y1) viniendo de (x0, y0) */
{
    int dx = x1 - x0, dy = y1 - y0;
    int len = (int)raiz_u((unsigned)((long long)dx * dx / 16 + (long long)dy * dy / 16) ) * 4;
    if (len < 1) len = 1;
    int lp = gr * 5 + 120, hp = gr * 2 + 60;
    int ux = (int)((long long)dx * 1000 / len), uy = (int)((long long)dy * 1000 / len);
    int bx = x1 - ux * lp / 1000, by = y1 - uy * lp / 1000;
    xy[0] = x1; xy[1] = y1;
    xy[2] = bx - uy * hp / 1000; xy[3] = by + ux * hp / 1000;
    xy[4] = bx + uy * hp / 1000; xy[5] = by - ux * hp / 1000;
}

#include "quati_galeria.h"

/* Un elemento de la galería: vectorial en el PDF, rasterizado a 200 ppp en pantalla; si falta, un cuadro tachado. */
static void dib_galeria(const sink_t *s, const cuadro_t *c, int fx, int fy, int W, int H, int gr)
{
    gq_asegurar();
    const gal_item_t *it = gal_por_id(c->wtxt);
    int g = gr ? gr : 20;
    if (!it) {
        int xy[8] = { fx, fy, fx + W, fy, fx + W, fy + H, fx, fy + H };
        s->poli(s->ctx, xy, 4, true, 0xFFF4F4F4, 0xFF999999, 10, 0);
        int d1[4] = { fx, fy, fx + W, fy + H }, d2[4] = { fx + W, fy, fx, fy + H };
        s->poli(s->ctx, d1, 2, false, 0, 0xFF999999, 10, 0);
        s->poli(s->ctx, d2, 2, false, 0, 0xFF999999, 10, 0);
    } else if (s->galeria) s->galeria(s->ctx, it, fx, fy, W, H, c->relleno, c->linea, g);
    else {
        int pl = c->l * 200 / 254, pa = c->a * 200 / 254;
        if (pl > 1000 || pa > 1000) { int m = pl > pa ? pl : pa; pl = pl * 1000 / m; pa = pa * 1000 / m; }
        pl = limitar_i(pl, 8, 1000); pa = limitar_i(pa, 8, 1000);
        const gq_cache_t *q = gq_obtener(c, it, pl, pa, limitar_i(g * 200 / 1440, 1, 40));
        if (q) s->rgba(s->ctx, &q->img, q->alfa, fx, fy, W, H);
    }
}

static void dib_cuadro(const sink_t *s, const cuadro_t *c, const dopc_t *o)
{
    int fx = dmm_tw(c->x), fy = dmm_tw(c->y), W = dmm_tw(c->l), H = dmm_tw(c->a);
    bool gira = c->rot % 360 != 0;
    if (gira) { s->guardar(s->ctx); s->girar(s->ctx, fx + W / 2, fy + H / 2, c->rot); }
    int gr = c->grosor > 0 ? dmm_tw(c->grosor) : 0;
    switch (c->tipo) {
    case Q_FORMA: {
        uint32_t rel = c->relleno, lin = gr ? c->linea : 0;
        if (c->sub == F_ELIPSE) s->elipse(s->ctx, fx, fy, W, H, rel, lin, gr, c->guiones);
        else if (c->sub == F_REDOND) s->redond(s->ctx, fx, fy, W, H, (W < H ? W : H) / 6, rel, lin, gr, c->guiones);
        else { int xy[40]; int n = forma_pts(c->sub, fx, fy, W, H, xy); s->poli(s->ctx, xy, n, true, rel, lin, gr, c->guiones); }
        break;
    }
    case Q_LINEA: {
        int x0 = fx, y0 = c->sub ? fy + H : fy, x1 = fx + W, y1 = c->sub ? fy : fy + H;
        int xy[4] = { x0, y0, x1, y1 };
        int g = gr ? gr : 20;
        s->poli(s->ctx, xy, 2, false, 0, c->linea, g, c->guiones);
        int fl[6];
        if (c->flecha_fin) { flecha_pts(x0, y0, x1, y1, g, fl); s->poli(s->ctx, fl, 3, true, c->linea, c->linea, 1, 0); }
        if (c->flecha_ini) { flecha_pts(x1, y1, x0, y0, g, fl); s->poli(s->ctx, fl, 3, true, c->linea, c->linea, 1, 0); }
        break;
    }
    case Q_TEXTO: {
        int xy[8];
        if ((c->relleno >> 24) || (gr && (c->linea >> 24))) { forma_pts(F_RECT, fx, fy, W, H, xy); s->poli(s->ctx, xy, 4, true, c->relleno, gr ? c->linea : 0, gr, c->guiones); }
        dib_texto_cuadro(s, c, o);
        break;
    }
    case Q_IMAGEN: dib_imagen(s, c); break;
    case Q_TABLA: dib_tabla(s, c); break;
    case Q_GAL: dib_galeria(s, c, fx, fy, W, H, gr); break;
    case Q_WORDART: {
        if (!c->wtxt[0]) break;
        int pl = c->l * (s->pdf ? 300 : 100) / 254, pa = c->a * (s->pdf ? 300 : 100) / 254;
        if (!s->pdf) { pl = pl * 2; pa = pa * 2; }
        pl = limitar_i(pl, 24, 2400); pa = limitar_i(pa, 16, 1600);
        const wa_cache_t *w = wa_obtener(c, pl, pa);
        if (w) s->rgba(s->ctx, &w->img, w->alfa, fx, fy, W, H);
        break;
    }
    }
    if (gira) s->restaurar(s->ctx);
}

/* Una página: su maestra, y encima sus cuadros. */
static void dib_pagina(const sink_t *s, int k, bool vista)
{
    const pagina_t *p = &D.pag[k];
    dopc_t o = { k + 1, false, vista };
    if (p->maestra >= 0 && p->maestra < D.nmae) {
        const pagina_t *m = &D.mae[p->maestra];
        dopc_t om = { k + 1, true, vista };
        for (int i = 0; i < m->n; i++) dib_cuadro(s, &m->c[i], &om);
    }
    for (int i = 0; i < p->n; i++) dib_cuadro(s, &p->c[i], &o);
}
static void dib_maestra(const sink_t *s, int k)
{
    dopc_t o = { 0, true, true };
    const pagina_t *m = &D.mae[k];
    for (int i = 0; i < m->n; i++) dib_cuadro(s, &m->c[i], &o);
}

/* ------------------------------------------------------------ el rasterizador */
#define RD_ROT_MAX 3
typedef struct {
    uint32_t *px; int stride, cx0, cy0, cx1, cy1;
    int ox, oy;                      /* píxel donde cae el origen de la hoja */
    int zoom;                        /* milésimas de píxel por dmm */
    int nrot; struct { int cx, cy, s, c; } rot[RD_ROT_MAX];   /* seno y coseno x 1000 */
    int nclip; int clip[RD_ROT_MAX][4];
} rd_t;

static int rd_tw(const rd_t *r, int tw) { return (int)(((long long)tw * 127 * r->zoom + (tw < 0 ? -360000 : 360000)) / 720000); }
static int rd_tw16(const rd_t *r, int tw) { return (int)(((long long)tw * 127 * r->zoom * 16 + (tw < 0 ? -360000 : 360000)) / 720000); }
/* Un punto de la hoja (twips) en el dispositivo, en 1/16 de píxel y con los giros aplicados. */
static void rd_punto(const rd_t *r, int x, int y, int *dx, int *dy)
{
    int px = r->ox * 16 + rd_tw16(r, x), py = r->oy * 16 + rd_tw16(r, y);
    for (int i = r->nrot - 1; i >= 0; i--) {
        int cx = r->rot[i].cx * 16, cy = r->rot[i].cy * 16, ux = px - cx, uy = py - cy;
        int s = r->rot[i].s, c = r->rot[i].c;
        px = cx + (ux * c - uy * s) / 1000; py = cy + (ux * s + uy * c) / 1000;
    }
    *dx = px; *dy = py;
}
/* El centro de un giro se guarda ya en píxeles del dispositivo (con los giros anteriores aplicados). */
static void rd_girar(void *ctx, int cx, int cy, int g)
{
    rd_t *r = ctx;
    if (r->nrot >= RD_ROT_MAX) return;
    int px, py;
    rd_punto(r, cx, cy, &px, &py);
    r->rot[r->nrot].cx = (px + 8) / 16; r->rot[r->nrot].cy = (py + 8) / 16;
    r->rot[r->nrot].s = qsen(g); r->rot[r->nrot].c = qsen(g + 90);
    r->nrot++;
}
static void rd_guardar(void *ctx)
{
    rd_t *r = ctx;
    if (r->nclip < RD_ROT_MAX) { r->clip[r->nclip][0] = r->cx0; r->clip[r->nclip][1] = r->cy0; r->clip[r->nclip][2] = r->cx1; r->clip[r->nclip][3] = r->cy1; }
    r->nclip++;
    /* el mismo contador sirve de pila de giros: restaurar quita el último */
}
static void rd_restaurar(void *ctx)
{
    rd_t *r = ctx;
    if (r->nclip > 0) {
        r->nclip--;
        if (r->nclip < RD_ROT_MAX) { r->cx0 = r->clip[r->nclip][0]; r->cy0 = r->clip[r->nclip][1]; r->cx1 = r->clip[r->nclip][2]; r->cy1 = r->clip[r->nclip][3]; }
    }
    if (r->nrot > 0) r->nrot--;
}
static void rd_recorte(void *ctx, int x, int y, int l, int a)
{
    rd_t *r = ctx;
    int x0 = r->ox + rd_tw(r, x), y0 = r->oy + rd_tw(r, y), x1 = r->ox + rd_tw(r, x + l), y1 = r->oy + rd_tw(r, y + a);
    if (x0 > r->cx0) r->cx0 = x0;
    if (y0 > r->cy0) r->cy0 = y0;
    if (x1 < r->cx1) r->cx1 = x1;
    if (y1 < r->cy1) r->cy1 = y1;
}

static void rd_pix(const rd_t *r, int x, int y, uint32_t c, int al)        /* al: 0..255 sobre el alfa del color */
{
    if (x < r->cx0 || y < r->cy0 || x >= r->cx1 || y >= r->cy1) return;
    al = al * (int)(c >> 24) / 255;
    if (al <= 0) return;
    uint32_t *d = &r->px[y * r->stride + x];
    if (al >= 255) { *d = c & 0xFFFFFF; return; }
    uint32_t o = *d;
    int rr = (int)((((c >> 16) & 255) * al + ((o >> 16) & 255) * (255 - al)) / 255);
    int gg = (int)((((c >> 8) & 255) * al + ((o >> 8) & 255) * (255 - al)) / 255);
    int bb = (int)(((c & 255) * al + (o & 255) * (255 - al)) / 255);
    *d = (uint32_t)((rr << 16) | (gg << 8) | bb);
}

#define RD_COV_MAX 8192
static uint16_t rd_cov[RD_COV_MAX + 2];
/* Relleno con antialias: 4 muestras verticales por píxel y cobertura horizontal exacta (xy en 1/16 de píxel). Par-impar. */
static void rd_rellenar(const rd_t *r, const int *xy, int n, uint32_t c)
{
    if (n < 3 || (c >> 24) == 0) return;
    int ymin = xy[1], ymax = xy[1], xmin = xy[0], xmax = xy[0];
    for (int i = 1; i < n; i++) {
        if (xy[2 * i + 1] < ymin) ymin = xy[2 * i + 1];
        if (xy[2 * i + 1] > ymax) ymax = xy[2 * i + 1];
        if (xy[2 * i] < xmin) xmin = xy[2 * i];
        if (xy[2 * i] > xmax) xmax = xy[2 * i];
    }
    int y0 = ymin >> 4, y1 = ymax >> 4, xa = xmin >> 4, xb = (xmax >> 4) + 1;
    if (y0 < r->cy0) y0 = r->cy0;
    if (y1 >= r->cy1) y1 = r->cy1 - 1;
    if (xa < r->cx0) xa = r->cx0;
    if (xb > r->cx1) xb = r->cx1;
    if (xb - xa > RD_COV_MAX) xb = xa + RD_COV_MAX;
    if (xb <= xa) return;
    for (int y = y0; y <= y1; y++) {
        for (int x = xa; x < xb; x++) rd_cov[x - xa] = 0;
        bool alguno = false;
        for (int sub = 0; sub < 4; sub++) {
            int yy = y * 16 + sub * 4 + 2;
            int xs[96], k = 0;
            for (int i = 0, j = n - 1; i < n; j = i++) {
                int ya = xy[2 * j + 1], yb = xy[2 * i + 1];
                if ((ya <= yy && yb > yy) || (yb <= yy && ya > yy)) {
                    int xa_ = xy[2 * j], xb_ = xy[2 * i];
                    if (k < 96) xs[k++] = xa_ + (int)((long long)(yy - ya) * (xb_ - xa_) / (yb - ya));
                }
            }
            for (int p = 1; p < k; p++) { int v = xs[p], q = p - 1; while (q >= 0 && xs[q] > v) { xs[q + 1] = xs[q]; q--; } xs[q + 1] = v; }
            for (int p = 0; p + 1 < k; p += 2) {
                int a = xs[p], b = xs[p + 1];
                if (b <= a) continue;
                alguno = true;
                int pa = a >> 4, pb = (b - 1) >> 4;
                if (pa < xa) { pa = xa; a = xa * 16; }
                if (pb >= xb) { pb = xb - 1; b = xb * 16; }
                if (pb < pa) continue;
                if (pa == pb) rd_cov[pa - xa] += (uint16_t)(b - a);
                else {
                    rd_cov[pa - xa] += (uint16_t)(16 - (a & 15));
                    for (int x = pa + 1; x < pb; x++) rd_cov[x - xa] += 16;
                    rd_cov[pb - xa] += (uint16_t)(((b - 1) & 15) + 1);
                }
            }
        }
        if (!alguno) continue;
        for (int x = xa; x < xb; x++) { int cv = rd_cov[x - xa]; if (cv) rd_pix(r, x, y, c, cv * 255 / 64); }
    }
}

/* Un polígono (en twips) rotado y llevado al dispositivo. */
static int rd_poli_dev(const rd_t *r, const int *xy, int n, int *d)
{
    if (n > 90) n = 90;
    for (int i = 0; i < n; i++) rd_punto(r, xy[2 * i], xy[2 * i + 1], &d[2 * i], &d[2 * i + 1]);
    return n;
}
/* Un trazo grueso como un cuadrilátero (en 1/16 de píxel), con extremos cuadrados o redondos. */
static void rd_segmento(const rd_t *r, int x0, int y0, int x1, int y1, int w16, uint32_t c, bool redondo)
{
    int dx = x1 - x0, dy = y1 - y0;
    int len = (int)raiz_u((unsigned)((long long)dx * dx / 16 + (long long)dy * dy / 16)) * 4;
    int h = w16 / 2;
    if (len == 0) {
        if (redondo || w16 >= 32) { int q[2 * 12]; for (int k = 0; k < 12; k++) { q[2 * k] = x0 + h * qsen(k * 30 + 90) / 1000; q[2 * k + 1] = y0 + h * qsen(k * 30) / 1000; } rd_rellenar(r, q, 12, c); }
        return;
    }
    int nx = (int)((long long)(-dy) * h / len), ny = (int)((long long)dx * h / len);
    int q[8] = { x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny };
    rd_rellenar(r, q, 4, c);
    if (redondo && w16 >= 40) {
        int e[2 * 12];
        for (int pt = 0; pt < 2; pt++) {
            int cx = pt ? x1 : x0, cy = pt ? y1 : y0;
            for (int k = 0; k < 12; k++) { e[2 * k] = cx + h * qsen(k * 30 + 90) / 1000; e[2 * k + 1] = cy + h * qsen(k * 30) / 1000; }
            rd_rellenar(r, e, 12, c);
        }
    }
}
static void rd_trazar(const rd_t *r, const int *d, int n, bool cerrado, int grosor_tw, int guiones, uint32_t c)
{
    if ((c >> 24) == 0 || grosor_tw <= 0) return;
    int w16 = rd_tw16(r, grosor_tw);
    if (w16 < 16) w16 = 16;
    int nseg = cerrado ? n : n - 1;
    long long pend = 0;                       /* longitud recorrida en el patrón de guiones (1/16 px) */
    int on = guiones == 1 ? w16 * 3 : guiones == 2 ? w16 : 0, off = guiones == 1 ? w16 * 2 : guiones == 2 ? w16 * 3 / 2 : 0;
    for (int i = 0; i < nseg; i++) {
        int x0 = d[2 * i], y0 = d[2 * i + 1], x1 = d[2 * ((i + 1) % n)], y1 = d[2 * ((i + 1) % n) + 1];
        if (!on) { rd_segmento(r, x0, y0, x1, y1, w16, c, true); continue; }
        int dx = x1 - x0, dy = y1 - y0;
        int len = (int)raiz_u((unsigned)((long long)dx * dx / 16 + (long long)dy * dy / 16)) * 4;
        for (int p = 0; p < len;) {
            int fase = (int)(pend % (on + off));
            int resto = fase < on ? on - fase : on + off - fase;
            int paso = resto < len - p ? resto : len - p;
            if (fase < on) {
                int ax = x0 + (int)((long long)dx * p / len), ay = y0 + (int)((long long)dy * p / len);
                int bx = x0 + (int)((long long)dx * (p + paso) / len), by = y0 + (int)((long long)dy * (p + paso) / len);
                rd_segmento(r, ax, ay, bx, by, w16, c, false);
            }
            p += paso; pend += paso;
            if (paso == 0) break;
        }
    }
}
static void rd_s_poli(void *ctx, const int *xy, int n, bool cerrado, uint32_t rel, uint32_t lin, int gr, int gui)
{
    const rd_t *r = ctx;
    int d[180];
    n = rd_poli_dev(r, xy, n, d);
    if (cerrado) rd_rellenar(r, d, n, rel);
    rd_trazar(r, d, n, cerrado, gr, gui, lin);
}
static int elipse_pts(int *xy, int x, int y, int l, int a, int n)
{
    for (int k = 0; k < n; k++) {
        int g = 360 * k / n;
        xy[2 * k] = x + l / 2 + (int)((long long)(l / 2) * qsen(g + 90) / 1000);
        xy[2 * k + 1] = y + a / 2 + (int)((long long)(a / 2) * qsen(g) / 1000);
    }
    return n;
}
static void rd_s_elipse(void *ctx, int x, int y, int l, int a, uint32_t rel, uint32_t lin, int gr, int gui)
{
    const rd_t *r = ctx;
    int xy[180];
    int n = 48 + (rd_tw(r, l) + rd_tw(r, a)) / 40;
    if (n > 88) n = 88;
    n = elipse_pts(xy, x, y, l, a, n);
    int d[180];
    rd_poli_dev(r, xy, n, d);
    rd_rellenar(r, d, n, rel);
    rd_trazar(r, d, n, true, gr, gui, lin);
}
static void rd_s_redond(void *ctx, int x, int y, int l, int a, int rad, uint32_t rel, uint32_t lin, int gr, int gui)
{
    int xy[180], n = 0;
    n = arco_pts(xy, n, x + rad, y + rad, rad, rad, 180, 270, 8);
    n = arco_pts(xy, n, x + l - rad, y + rad, rad, rad, 270, 360, 8);
    n = arco_pts(xy, n, x + l - rad, y + a - rad, rad, rad, 0, 90, 8);
    n = arco_pts(xy, n, x + rad, y + a - rad, rad, rad, 90, 180, 8);
    rd_s_poli(ctx, xy, n, true, rel, lin, gr, gui);
}

/* Un mapa de cobertura (glifo, 0..255) con su esquina en (gx, gy) del plano sin girar (en píxeles). */
static void rd_mapa(const rd_t *r, const uint8_t *g, int gl, int ga, int gx, int gy, uint32_t col)
{
    if (r->nrot == 0) {
        for (int yy = 0; yy < ga; yy++) {
            const uint8_t *lin = g + yy * gl;
            for (int xx = 0; xx < gl; xx++) if (lin[xx]) rd_pix(r, gx + xx, gy + yy, col, lin[xx]);
        }
        return;
    }
    /* giro: se recorre la caja girada y se mira de dónde viene cada píxel */
    int mnx = 0x7FFFFFFF, mny = 0x7FFFFFFF, mxx = -0x7FFFFFFF, mxy = -0x7FFFFFFF;
    for (int k = 0; k < 4; k++) {
        int px = (gx + (k & 1 ? gl : 0)) * 16, py = (gy + (k & 2 ? ga : 0)) * 16;
        for (int i = r->nrot - 1; i >= 0; i--) {
            int cx = r->rot[i].cx * 16, cy = r->rot[i].cy * 16, ux = px - cx, uy = py - cy;
            px = cx + (ux * r->rot[i].c - uy * r->rot[i].s) / 1000; py = cy + (ux * r->rot[i].s + uy * r->rot[i].c) / 1000;
        }
        if (px < mnx) mnx = px;
        if (px > mxx) mxx = px;
        if (py < mny) mny = py;
        if (py > mxy) mxy = py;
    }
    for (int y = (mny >> 4) - 1; y <= (mxy >> 4) + 1; y++)
        for (int x = (mnx >> 4) - 1; x <= (mxx >> 4) + 1; x++) {
            int ux = x * 16 + 8, uy = y * 16 + 8;
            for (int i = 0; i < r->nrot; i++) {                  /* giro inverso */
                int cx = r->rot[i].cx * 16, cy = r->rot[i].cy * 16, vx = ux - cx, vy = uy - cy;
                ux = cx + (vx * r->rot[i].c + vy * r->rot[i].s) / 1000; uy = cy + (-vx * r->rot[i].s + vy * r->rot[i].c) / 1000;
            }
            int sx = (ux >> 4) - gx, sy = (uy >> 4) - gy;
            if (sx < 0 || sy < 0 || sx >= gl || sy >= ga) continue;
            if (g[sy * gl + sx]) rd_pix(r, x, y, col, g[sy * gl + sx]);
        }
}

static void rd_s_texto(void *ctx, int x, int yb, int fam, int est, int tam, uint32_t col, const char *t, int n, int extra)
{
    const rd_t *r = ctx;
    const fuentes_prov_t *p = fuentes_prov_obter();
    int em = rd_tw(r, tam);
    if (em < 2) return;
    long long ax = (long long)x * 1000;                          /* avance en milésimas de twip */
    for (int i = 0; i < n; i++) {
        unsigned char ch = (unsigned char)t[i];
        int adv = pdfw_largura_char(fam, est, ch) * tam;
        if (ch > ' ' && ch != 0xA0) {
            int dx, dy;
            rd_punto(r, (int)(ax / 1000), yb, &dx, &dy);
            int bx, by;
            if (r->nrot == 0) { bx = r->ox + rd_tw(r, (int)(ax / 1000)); by = r->oy + rd_tw(r, yb); }
            else {                                                /* el glifo se coloca en el plano sin girar: se deshace el giro de la base */
                bx = r->ox + rd_tw(r, (int)(ax / 1000)); by = r->oy + rd_tw(r, yb);
            }
            int gl, ga, ox, oy;
            const uint8_t *g = p && p->glifo ? p->glifo(fam, est & 3, ch, em, &gl, &ga, &ox, &oy) : NULL;
            if (g) rd_mapa(r, g, gl, ga, bx + ox, by + oy, col);
            else {                                                /* fuente 8x16 ampliada */
                int chh = em + em / 8, cw = rd_tw(r, adv / 1000);
                if (cw < 2) cw = 2;
                if (chh < 4) chh = 4;
                if (chh * cw <= 6000) {
                    uint8_t tmp[6000];
                    const unsigned char *gg = fonte_sagui[ch];
                    for (int yy = 0; yy < chh; yy++) for (int xx = 0; xx < cw; xx++) {
                        int sy = yy * 16 / chh, sx = xx * 8 / cw;
                        tmp[yy * cw + xx] = (gg[sy] >> (7 - sx)) & 1 ? 255 : 0;
                    }
                    rd_mapa(r, tmp, cw, chh, bx, by - (chh * 13 + 8) / 16, col);
                }
            }
            (void)dx; (void)dy;
        }
        ax += adv + (ch == ' ' ? (long long)extra * 1000 : 0);
    }
}

static void rd_s_imagen(void *ctx, int res, int x, int y, int l, int a, int sx, int sy, int sl, int sa)
{
    const rd_t *r = ctx;
    const imagem_t *im = res_imagen(res);
    if (!im || sl < 1 || sa < 1) return;
    int dx0 = r->ox + rd_tw(r, x), dy0 = r->oy + rd_tw(r, y), dl = rd_tw(r, l), da = rd_tw(r, a);
    if (dl < 1 || da < 1) return;
    /* caja girada */
    int mnx = dx0, mny = dy0, mxx = dx0 + dl, mxy = dy0 + da;
    if (r->nrot) {
        mnx = mny = 0x7FFFFFFF; mxx = mxy = -0x7FFFFFFF;
        for (int k = 0; k < 4; k++) {
            int px = (dx0 + (k & 1 ? dl : 0)) * 16, py = (dy0 + (k & 2 ? da : 0)) * 16;
            for (int i = r->nrot - 1; i >= 0; i--) {
                int cx = r->rot[i].cx * 16, cy = r->rot[i].cy * 16, ux = px - cx, uy = py - cy;
                px = cx + (ux * r->rot[i].c - uy * r->rot[i].s) / 1000; py = cy + (ux * r->rot[i].s + uy * r->rot[i].c) / 1000;
            }
            if (px / 16 < mnx) mnx = px / 16;
            if (px / 16 > mxx) mxx = px / 16;
            if (py / 16 < mny) mny = py / 16;
            if (py / 16 > mxy) mxy = py / 16;
        }
        mnx -= 1; mny -= 1; mxx += 1; mxy += 1;
    }
    if (mnx < r->cx0) mnx = r->cx0;
    if (mny < r->cy0) mny = r->cy0;
    if (mxx > r->cx1) mxx = r->cx1;
    if (mxy > r->cy1) mxy = r->cy1;
    for (int py = mny; py < mxy; py++)
        for (int px = mnx; px < mxx; px++) {
            int ux = px * 16 + 8, uy = py * 16 + 8;
            for (int i = 0; i < r->nrot; i++) {
                int cx = r->rot[i].cx * 16, cy = r->rot[i].cy * 16, vx = ux - cx, vy = uy - cy;
                ux = cx + (vx * r->rot[i].c + vy * r->rot[i].s) / 1000; uy = cy + (-vx * r->rot[i].s + vy * r->rot[i].c) / 1000;
            }
            int u = ux - dx0 * 16, v = uy - dy0 * 16;
            if (u < 0 || v < 0 || u >= dl * 16 || v >= da * 16) continue;
            /* 2x2 muestras (promedia al reducir) */
            int rr = 0, gg = 0, bb = 0;
            for (int q = 0; q < 4; q++) {
                int uu = u + (q & 1 ? 4 : -4), vv = v + (q & 2 ? 4 : -4);
                if (uu < 0) uu = 0;
                if (vv < 0) vv = 0;
                int ix = sx + (int)((long long)uu * sl / (dl * 16)), iy = sy + (int)((long long)vv * sa / (da * 16));
                if (ix >= im->larg) ix = im->larg - 1;
                if (iy >= im->alt) iy = im->alt - 1;
                uint32_t c = im->px[iy * im->larg + ix];
                rr += (c >> 16) & 255; gg += (c >> 8) & 255; bb += c & 255;
            }
            rd_pix(r, px, py, 0xFF000000u | (uint32_t)(rr / 4) << 16 | (uint32_t)(gg / 4) << 8 | (uint32_t)(bb / 4), 255);
        }
}
static void rd_s_rgba(void *ctx, const imagem_t *im, const uint8_t *alfa, int x, int y, int l, int a)
{
    const rd_t *r = ctx;
    int dx0 = r->ox + rd_tw(r, x), dy0 = r->oy + rd_tw(r, y), dl = rd_tw(r, l), da = rd_tw(r, a);
    if (dl < 1 || da < 1) return;
    int mnx = dx0 - (r->nrot ? dl + da : 0), mny = dy0 - (r->nrot ? dl + da : 0), mxx = dx0 + dl + (r->nrot ? dl + da : 0), mxy = dy0 + da + (r->nrot ? dl + da : 0);
    if (mnx < r->cx0) mnx = r->cx0;
    if (mny < r->cy0) mny = r->cy0;
    if (mxx > r->cx1) mxx = r->cx1;
    if (mxy > r->cy1) mxy = r->cy1;
    for (int py = mny; py < mxy; py++)
        for (int px = mnx; px < mxx; px++) {
            int ux = px * 16 + 8, uy = py * 16 + 8;
            for (int i = 0; i < r->nrot; i++) {
                int cx = r->rot[i].cx * 16, cy = r->rot[i].cy * 16, vx = ux - cx, vy = uy - cy;
                ux = cx + (vx * r->rot[i].c + vy * r->rot[i].s) / 1000; uy = cy + (-vx * r->rot[i].s + vy * r->rot[i].c) / 1000;
            }
            int u = ux - dx0 * 16, v = uy - dy0 * 16;
            if (u < 0 || v < 0 || u >= dl * 16 || v >= da * 16) continue;
            int ix = (int)((long long)u * im->larg / (dl * 16)), iy = (int)((long long)v * im->alt / (da * 16));
            if (ix >= im->larg) ix = im->larg - 1;
            if (iy >= im->alt) iy = im->alt - 1;
            int al = alfa[iy * im->larg + ix];
            if (al) rd_pix(r, px, py, 0xFF000000u | (im->px[iy * im->larg + ix] & 0xFFFFFF), al);
        }
}
static sink_t rd_sink(rd_t *r)
{
    sink_t s = { r, rd_guardar, rd_restaurar, rd_girar, rd_recorte, rd_s_poli, rd_s_elipse, rd_s_redond, rd_s_texto, rd_s_imagen, rd_s_rgba, false, NULL };
    return s;
}

/* Una página entera a una imagen con dpi dados (para exportar PNG y para las miniaturas). Devuelve false si no cabe. */
static bool pagina_a_imagen(int k, int dpi, imagem_t *img, bool maestra)
{
    int l = D.ancho * dpi / 254, a = D.alto * dpi / 254;
    if (l < 8 || a < 8 || l > 6000 || a > 6000 || (long long)l * a > 24000000) return false;
    if (!imagem_criar(img, l, a, 0xFFFFFF)) return false;
    rd_t r;
    memset(&r, 0, sizeof r);
    r.px = img->px; r.stride = l; r.cx1 = l; r.cy1 = a; r.zoom = dpi * 1000 / 254;
    sink_t s = rd_sink(&r);
    if (maestra) dib_maestra(&s, k); else dib_pagina(&s, k, false);
    return true;
}

/* ------------------------------------------------------------ el sumidero de PDF */
typedef struct { pdfw_t *w; int ox, oy; int pdfx; } pdfs_t;     /* ox, oy: desplazamiento de la hoja dentro de la página del PDF (twips) */
static void pf_guardar(void *ctx) { pdfw_guardar(((pdfs_t *)ctx)->w); }
static void pf_restaurar(void *ctx) { pdfw_restaurar(((pdfs_t *)ctx)->w); }
static void pf_girar(void *ctx, int cx, int cy, int g) { pdfs_t *p = ctx; pdfw_girar(p->w, cx + p->ox, cy + p->oy, g); }
static void pf_recorte(void *ctx, int x, int y, int l, int a) { pdfs_t *p = ctx; pdfw_recorte(p->w, x + p->ox, y + p->oy, l, a); }
static void pf_poli(void *ctx, const int *xy, int n, bool cerrado, uint32_t rel, uint32_t lin, int gr, int gui)
{
    pdfs_t *p = ctx;
    if (n < 2) return;
    pdfw_ruta_mover(p->w, xy[0] + p->ox, xy[1] + p->oy);
    for (int i = 1; i < n; i++) pdfw_ruta_linea(p->w, xy[2 * i] + p->ox, xy[2 * i + 1] + p->oy);
    if (cerrado) pdfw_ruta_cerrar(p->w);
    pdfw_ruta_pintar(p->w, cerrado ? rel : 0, lin, gr, gui);
}
static void pf_elipse(void *ctx, int x, int y, int l, int a, uint32_t rel, uint32_t lin, int gr, int gui)
{
    pdfs_t *p = ctx;
    int cx = x + l / 2 + p->ox, cy = y + a / 2 + p->oy, rx = l / 2, ry = a / 2;
    int kx = rx * 5523 / 10000, ky = ry * 5523 / 10000;
    pdfw_ruta_mover(p->w, cx + rx, cy);
    pdfw_ruta_curva(p->w, cx + rx, cy + ky, cx + kx, cy + ry, cx, cy + ry);
    pdfw_ruta_curva(p->w, cx - kx, cy + ry, cx - rx, cy + ky, cx - rx, cy);
    pdfw_ruta_curva(p->w, cx - rx, cy - ky, cx - kx, cy - ry, cx, cy - ry);
    pdfw_ruta_curva(p->w, cx + kx, cy - ry, cx + rx, cy - ky, cx + rx, cy);
    pdfw_ruta_cerrar(p->w);
    pdfw_ruta_pintar(p->w, rel, lin, gr, gui);
}
static void pf_redond(void *ctx, int x, int y, int l, int a, int r, uint32_t rel, uint32_t lin, int gr, int gui)
{
    pdfs_t *p = ctx;
    x += p->ox; y += p->oy;
    int k = r * 4476 / 10000;                       /* 1 - 0,5523 */
    pdfw_ruta_mover(p->w, x + r, y);
    pdfw_ruta_linea(p->w, x + l - r, y);
    pdfw_ruta_curva(p->w, x + l - k, y, x + l, y + k, x + l, y + r);
    pdfw_ruta_linea(p->w, x + l, y + a - r);
    pdfw_ruta_curva(p->w, x + l, y + a - k, x + l - k, y + a, x + l - r, y + a);
    pdfw_ruta_linea(p->w, x + r, y + a);
    pdfw_ruta_curva(p->w, x + k, y + a, x, y + a - k, x, y + a - r);
    pdfw_ruta_linea(p->w, x, y + r);
    pdfw_ruta_curva(p->w, x, y + k, x + k, y, x + r, y);
    pdfw_ruta_cerrar(p->w);
    pdfw_ruta_pintar(p->w, rel, lin, gr, gui);
}
static void pf_texto(void *ctx, int x, int yb, int fam, int est, int tam, uint32_t col, const char *t, int n, int extra)
{
    pdfs_t *p = ctx;
    pdfw_texto(p->w, x + p->ox, yb + p->oy, fam, est, tam, col & 0xFFFFFF, t, n, extra);
}
static void pf_imagen(void *ctx, int res, int x, int y, int l, int a, int sx, int sy, int sl, int sa)
{
    pdfs_t *p = ctx;
    const recurso_t *rc = &D.res[res];
    /* la imagen entera, ampliada de modo que su parte (sx, sy, sl, sa) caiga en el destino, y recortada al destino */
    int iw = rc->ancho, ih = rc->alto;
    long long fx = (long long)l * iw / sl, fy = (long long)a * ih / sa;
    int X = x - (int)((long long)sx * l / sl) + p->ox, Y = y - (int)((long long)sy * a / sa) + p->oy;
    int L = (int)fx, A = (int)fy;
    pdfw_guardar(p->w);
    pdfw_recorte(p->w, x + p->ox, y + p->oy, l, a);
    int jw = 0, jh = 0, nc = 0;
    int sof = rc->formato == RF_JPEG ? jpeg_info(rc->datos, rc->n, &jw, &jh, &nc) : 0;
    /* X-1a: un JPEG en RGB no vale (se decodifica y se convierte a CMYK); solo se pasa tal cual el de grises */
    bool directo = sof && (sof == 0xC0 || sof == 0xC1) && (nc == 1 || (nc == 3 && p->pdfx != PDFW_X1A));
    if (directo) pdfw_imagem_jpeg(p->w, X, Y, L, A, rc->datos, rc->n, jw, jh, nc);
    else {
        const imagem_t *im = res_imagen(res);
        if (im) {
            int ppi = l > 0 ? (int)((long long)sl * 1440 / l) : 0;        /* píxeles por pulgada efectivos de lo que se ve */
            if (p->pdfx == PDFW_X1A && ppi > 450) {                        /* en CMYK son cuatro bytes por píxel: se baja a 300 ppp efectivos */
                imagem_t red;
                int nw = (int)((long long)im->larg * 300 / ppi), nh = (int)((long long)im->alt * 300 / ppi);
                if (nw < 1) nw = 1;
                if (nh < 1) nh = 1;
                if (imagem_escalar(&red, im, nw, nh, true)) { pdfw_imagem_rgb(p->w, X, Y, L, A, red.px, red.larg, red.alt); imagem_liberar(&red); }
            } else pdfw_imagem_rgb(p->w, X, Y, L, A, im->px, im->larg, im->alt);
        }
    }
    pdfw_restaurar(p->w);
}
static void pf_rgba(void *ctx, const imagem_t *im, const uint8_t *alfa, int x, int y, int l, int a)
{
    pdfs_t *p = ctx;
    pdfw_imagem_rgba(p->w, x + p->ox, y + p->oy, l, a, im->px, alfa, im->larg, im->alt);
}
static void pf_galeria(void *ctx, const gal_item_t *it, int x, int y, int l, int a, uint32_t rel, uint32_t lin, int gr)
{
    pdfs_t *p = ctx;
    gq_a_pdf(p->w, it, x + p->ox, y + p->oy, l, a, rel, lin, gr);
}
static sink_t pdf_sink(pdfs_t *p)
{
    sink_t s = { p, pf_guardar, pf_restaurar, pf_girar, pf_recorte, pf_poli, pf_elipse, pf_redond, pf_texto, pf_imagen, pf_rgba, true, pf_galeria };
    return s;
}

#endif
