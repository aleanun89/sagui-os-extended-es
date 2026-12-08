// SPDX-License-Identifier: GPL-3.0-only
/* coruja_trazado.h - dibujo de las curvas de Coruja (D626) sobre un búfer de píxeles 0x00RRGGBB.
 * Lo usan la ventana (zoom y desplazamiento con el ratón) y el exportador a PNG (xs2png). No depende de la
 * interfaz: solo del búfer y de la tipografía 8x16 del sistema. Los números van en double (x87). */
#ifndef CORUJA_TRAZADO_H
#define CORUJA_TRAZADO_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "motor.h"

extern const unsigned char fonte_sagui[256][16];

typedef struct { double x0, x1, y0, y1; } vista_t;
typedef struct { int x, y, l, a; } rect_t;

static const unsigned TRZ_PALETA[12] = { 0x2A6FD8, 0xE5832B, 0x1E9E6B, 0xC8453C, 0x8E5BD0, 0x8C6D46, 0xE07BB0, 0x7F7F7F, 0xB8A41F, 0x17A2B8, 0x222222, 0x5B8C2A };
#define TRZ_FONDO  0xFFFFFF
#define TRZ_TEXTO  0x202020
#define TRZ_REJILLA 0xE2E2E2
#define TRZ_EJE    0x606060

static void trz_pixel(unsigned *px, int W, int H, int x, int y, unsigned c)
{
    if (x >= 0 && y >= 0 && x < W && y < H) px[y * W + x] = c;
}

static void trz_texto(unsigned *px, int W, int H, int x, int y, const char *s, unsigned c)
{
    for (; *s; s++, x += 8) {
        const unsigned char *g = fonte_sagui[(unsigned char)*s];
        for (int j = 0; j < 16; j++) for (int i = 0; i < 8; i++) if (g[j] & (0x80 >> i)) trz_pixel(px, W, H, x + i, y + j, c);
    }
}

/* texto girado 90 grados hacia arriba (etiqueta del eje y); (x, y) es la esquina inferior izquierda */
static void trz_texto_vert(unsigned *px, int W, int H, int x, int y, const char *s, unsigned c)
{
    for (; *s; s++, y -= 8) {
        const unsigned char *g = fonte_sagui[(unsigned char)*s];
        for (int j = 0; j < 16; j++) for (int i = 0; i < 8; i++) if (g[j] & (0x80 >> i)) trz_pixel(px, W, H, x + j, y - i, c);
    }
}

static void trz_rect(unsigned *px, int W, int H, int x, int y, int l, int a, unsigned c)
{
    for (int j = y; j < y + a; j++) for (int i = x; i < x + l; i++) trz_pixel(px, W, H, i, j, c);
}

/* línea con recorte al rectángulo r y grosor 2 */
static void trz_linea(unsigned *px, int W, int H, rect_t r, double x0, double y0, double x1, double y1, unsigned c, int dash, int grosor)
{
    /* recorte de Liang-Barsky */
    double dx = x1 - x0, dy = y1 - y0, t0 = 0, t1 = 1;
    double p[4] = { -dx, dx, -dy, dy }, q[4] = { x0 - r.x, r.x + r.l - 1 - x0, y0 - r.y, r.y + r.a - 1 - y0 };
    for (int k = 0; k < 4; k++) {
        if (p[k] == 0) { if (q[k] < 0) return; }
        else {
            double t = q[k] / p[k];
            if (p[k] < 0) { if (t > t1) return; if (t > t0) t0 = t; }
            else { if (t < t0) return; if (t < t1) t1 = t; }
        }
    }
    double ax = x0 + t0 * dx, ay = y0 + t0 * dy, bx = x0 + t1 * dx, by = y0 + t1 * dy;
    int n = (int)(fmax(fabs(bx - ax), fabs(by - ay)) + 1);
    for (int i = 0; i <= n; i++) {
        if (dash && ((i / 6) & 1)) continue;
        double t = n ? (double)i / n : 0;
        int x = (int)floor(ax + (bx - ax) * t + 0.5), y = (int)floor(ay + (by - ay) * t + 0.5);
        for (int g = 0; g < grosor; g++) { trz_pixel(px, W, H, x, y + g, c); if (grosor > 1) trz_pixel(px, W, H, x + g, y, c); }
    }
}

static void trz_disco(unsigned *px, int W, int H, int cx, int cy, int rad, unsigned c)
{
    for (int j = -rad; j <= rad; j++) for (int i = -rad; i <= rad; i++) if (i * i + j * j <= rad * rad) trz_pixel(px, W, H, cx + i, cy + j, c);
}

/* paso "bonito" (1, 2 o 5 por una potencia de 10) para unas n marcas */
static double trz_paso(double span, int n)
{
    if (!(span > 0)) return 1;
    double crudo = span / n, e = floor(log10(crudo)), f = crudo / pow(10, e);
    double b = f < 1.5 ? 1 : f < 3.5 ? 2 : f < 7.5 ? 5 : 10;
    return b * pow(10, e);
}

static void trz_fmt(double v, double paso, char *b, int tam)
{
    if (fabs(v) < 1e-9 * paso) { snprintf(b, tam, "0"); return; }
    if (fabs(v) >= 1e6 || fabs(v) < 1e-3) { snprintf(b, tam, "%.3g", v); return; }
    int dec = paso >= 1 ? 0 : (int)ceil(-log10(paso) - 1e-9);
    if (dec > 8) dec = 8;
    snprintf(b, tam, "%.*f", dec, v);
}

/* ¿hay datos? Calcula la vista que abarca todas las curvas y puntos marcados */
static int trz_vista_auto(const figura_t *f, vista_t *v)
{
    if (f->limites_fijos) { v->x0 = f->xmin; v->x1 = f->xmax; v->y0 = f->ymin; v->y1 = f->ymax; return 1; }
    double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
    for (int t = 0; t < f->n; t++) {
        const traza_t *z = &f->trazas[t];
        /* las funciones con asíntotas (tan, 1/x) dan valores enormes: la escala usa el cuerpo de los datos */
        double lo = 1e300, hi = -1e300;
        double *ys = z->n ? malloc(sizeof(double) * z->n) : NULL;
        int c = 0;
        for (int i = 0; i < z->n; i++) {
            if (!isfinite(z->x[i]) || !isfinite(z->y[i])) continue;
            if (z->x[i] < x0) x0 = z->x[i];
            if (z->x[i] > x1) x1 = z->x[i];
            if (ys) ys[c++] = z->y[i];
        }
        if (ys && c) {
            /* percentiles 2% y 98% si hay valores muy lejos de la mediana */
            double mn = ys[0], mx = ys[0];
            for (int i = 1; i < c; i++) { if (ys[i] < mn) mn = ys[i]; if (ys[i] > mx) mx = ys[i]; }
            lo = mn; hi = mx;
            if (c > 20) {
                for (int i = 1; i < c; i++) { double k = ys[i]; int j = i - 1; while (j >= 0 && ys[j] > k) { ys[j + 1] = ys[j]; j--; } ys[j + 1] = k; }
                double q1 = ys[c / 4], q3 = ys[(3 * c) / 4], iqr = q3 - q1;
                double cota_i = q1 - 8 * iqr, cota_s = q3 + 8 * iqr;
                if (iqr > 0 && (mn < cota_i || mx > cota_s)) { lo = fmax(mn, cota_i); hi = fmin(mx, cota_s); }
            }
        }
        free(ys);
        if (lo < y0) y0 = lo;
        if (hi > y1) y1 = hi;
    }
    for (int i = 0; i < f->np; i++) {
        if (f->puntos[i].x < x0) x0 = f->puntos[i].x;
        if (f->puntos[i].x > x1) x1 = f->puntos[i].x;
        if (f->puntos[i].y < y0) y0 = f->puntos[i].y;
        if (f->puntos[i].y > y1) y1 = f->puntos[i].y;
    }
    if (x0 > x1) return 0;
    if (x0 == x1) { x0 -= 1; x1 += 1; }
    if (y0 > y1) { y0 = -1; y1 = 1; }
    if (y0 == y1) { y0 -= 1; y1 += 1; }
    double my = (y1 - y0) * 0.06;
    v->x0 = x0; v->x1 = x1; v->y0 = y0 - my; v->y1 = y1 + my;
    return 1;
}

/* Dibuja la figura en px (W x H) con la vista v. Si hay un motor y la curva es una función, la vuelve a muestrear
 * en el intervalo visible (así el zoom no pierde calidad); con m == NULL usa los puntos guardados. */
static void trz_dibujar(motor_t *m, const figura_t *f, const vista_t *v, unsigned *px, int W, int H, int *l_plot_x, int *l_plot_y, int *l_plot_l, int *l_plot_a)
{
    trz_rect(px, W, H, 0, 0, W, H, TRZ_FONDO);
    rect_t r = { 58, f->titulo[0] ? 30 : 12, W - 58 - 14, 0 };
    r.a = H - r.y - (f->etiqueta_x[0] ? 52 : 36);
    if (r.l < 40 || r.a < 40) return;
    if (l_plot_x) { *l_plot_x = r.x; *l_plot_y = r.y; *l_plot_l = r.l; *l_plot_a = r.a; }
    double sx = r.l / (v->x1 - v->x0), sy = r.a / (v->y1 - v->y0);
#define PX_(vx) (r.x + ((vx) - v->x0) * sx)
#define PY_(vy) (r.y + r.a - 1 - ((vy) - v->y0) * sy)
    double px_ = trz_paso(v->x1 - v->x0, r.l / 70 > 2 ? r.l / 70 : 2), py_ = trz_paso(v->y1 - v->y0, r.a / 40 > 2 ? r.a / 40 : 2);
    char b[40];
    /* rejilla y marcas */
    for (double x = ceil(v->x0 / px_) * px_; x <= v->x1 + px_ * 1e-9; x += px_) {
        int X = (int)floor(PX_(x) + 0.5);
        if (f->rejilla) trz_linea(px, W, H, r, X, r.y, X, r.y + r.a - 1, TRZ_REJILLA, 0, 1);
        trz_linea(px, W, H, r, X, r.y + r.a - 1, X, r.y + r.a + 3, TRZ_EJE, 0, 1);
        trz_fmt(x, px_, b, sizeof b);
        trz_texto(px, W, H, X - (int)strlen(b) * 4, r.y + r.a + 6, b, TRZ_TEXTO);
    }
    for (double y = ceil(v->y0 / py_) * py_; y <= v->y1 + py_ * 1e-9; y += py_) {
        int Y = (int)floor(PY_(y) + 0.5);
        if (f->rejilla) trz_linea(px, W, H, r, r.x, Y, r.x + r.l - 1, Y, TRZ_REJILLA, 0, 1);
        trz_linea(px, W, H, r, r.x - 4, Y, r.x, Y, TRZ_EJE, 0, 1);
        trz_fmt(y, py_, b, sizeof b);
        trz_texto(px, W, H, r.x - 8 - (int)strlen(b) * 8, Y - 8, b, TRZ_TEXTO);
    }
    /* ejes en x = 0 e y = 0 si están a la vista, y el marco */
    if (v->x0 < 0 && v->x1 > 0) { int X = (int)floor(PX_(0) + 0.5); trz_linea(px, W, H, r, X, r.y, X, r.y + r.a - 1, TRZ_EJE, 0, 1); }
    if (v->y0 < 0 && v->y1 > 0) { int Y = (int)floor(PY_(0) + 0.5); trz_linea(px, W, H, r, r.x, Y, r.x + r.l - 1, Y, TRZ_EJE, 0, 1); }
    trz_linea(px, W, H, r, r.x, r.y, r.x + r.l - 1, r.y, TRZ_EJE, 0, 1);
    trz_linea(px, W, H, r, r.x, r.y + r.a - 1, r.x + r.l - 1, r.y + r.a - 1, TRZ_EJE, 0, 1);
    trz_linea(px, W, H, r, r.x, r.y, r.x, r.y + r.a - 1, TRZ_EJE, 0, 1);
    trz_linea(px, W, H, r, r.x + r.l - 1, r.y, r.x + r.l - 1, r.y + r.a - 1, TRZ_EJE, 0, 1);
    /* curvas */
    for (int t = 0; t < f->n; t++) {
        const traza_t *z = &f->trazas[t];
        unsigned col = TRZ_PALETA[z->color % 12];
        const double *xs = z->x, *ys = z->y;
        int n = z->n;
        double *mx = NULL, *my = NULL;
        if (m && z->funcion[0]) {
            int N = r.l < 120 ? 120 : r.l * 2;
            mx = malloc(sizeof(double) * N); my = malloc(sizeof(double) * N);
            if (mx && my) {
                for (int i = 0; i < N; i++) mx[i] = v->x0 + (v->x1 - v->x0) * i / (N - 1);
                if (motor_muestrear(m, z->funcion, mx, N, my) == 0) { xs = mx; ys = my; n = N; }
            }
        }
        int ant = 0;
        double ax = 0, ay = 0, span = v->y1 - v->y0;
        for (int i = 0; i < n; i++) {
            if (!isfinite(xs[i]) || !isfinite(ys[i])) { ant = 0; continue; }
            double X = PX_(xs[i]), Y = PY_(ys[i]);
            if (ant && z->linea) {
                int salto = fabs(ys[i] - ys[i - 1]) > 4 * span && ((ys[i] > 0) != (ys[i - 1] > 0));    /* asíntota: no unir */
                if (!salto) trz_linea(px, W, H, r, ax, ay, X, Y, col, z->linea == 2, 2);
            }
            if (z->marca && X >= r.x && X < r.x + r.l && Y >= r.y && Y < r.y + r.a) {
                int cx = (int)X, cy = (int)Y;
                if (z->marca == 1) { trz_disco(px, W, H, cx, cy, 3, col); trz_disco(px, W, H, cx, cy, 1, TRZ_FONDO); }
                else if (z->marca == 2) { trz_linea(px, W, H, r, cx - 3, cy - 3, cx + 3, cy + 3, col, 0, 1); trz_linea(px, W, H, r, cx - 3, cy + 3, cx + 3, cy - 3, col, 0, 1); }
                else trz_rect(px, W, H, cx - 2, cy - 2, 5, 5, col);
            }
            ant = 1; ax = X; ay = Y;
        }
        free(mx); free(my);
    }
    /* puntos marcados (raíces, extremos) con su valor */
    for (int i = 0; i < f->np; i++) {
        const punto_t *p = &f->puntos[i];
        double X = PX_(p->x), Y = PY_(p->y);
        if (X < r.x || X >= r.x + r.l || Y < r.y || Y >= r.y + r.a) continue;
        trz_disco(px, W, H, (int)X, (int)Y, 4, 0xC8453C);
        trz_disco(px, W, H, (int)X, (int)Y, 2, TRZ_FONDO);
        if (p->texto[0]) {
            int tx = (int)X + 7, ty = (int)Y - 18;
            if (tx + (int)strlen(p->texto) * 8 > r.x + r.l) tx = (int)X - 7 - (int)strlen(p->texto) * 8;
            if (ty < r.y) ty = (int)Y + 4;
            trz_texto(px, W, H, tx, ty, p->texto, 0x8A2A22);
        }
    }
    /* leyenda */
    if (f->leyenda && f->n > 0) {
        int mxl = 0;
        for (int t = 0; t < f->n; t++) { int l = (int)strlen(f->trazas[t].nombre); if (l > mxl) mxl = l; }
        if (mxl > 28) mxl = 28;
        int lw = mxl * 8 + 34, lh = f->n * 18 + 8, lx = r.x + r.l - lw - 8, ly = r.y + 8;
        if (lx > r.x) {
            trz_rect(px, W, H, lx, ly, lw, lh, 0xFAFAFA);
            for (int k = 0; k < lw; k++) { trz_pixel(px, W, H, lx + k, ly, 0xBBBBBB); trz_pixel(px, W, H, lx + k, ly + lh - 1, 0xBBBBBB); }
            for (int k = 0; k < lh; k++) { trz_pixel(px, W, H, lx, ly + k, 0xBBBBBB); trz_pixel(px, W, H, lx + lw - 1, ly + k, 0xBBBBBB); }
            for (int t = 0; t < f->n; t++) {
                unsigned col = TRZ_PALETA[f->trazas[t].color % 12];
                trz_rect(px, W, H, lx + 6, ly + 8 + t * 18 + 6, 16, 3, col);
                char nb[32];
                snprintf(nb, sizeof nb, "%.28s", f->trazas[t].nombre);
                trz_texto(px, W, H, lx + 28, ly + 4 + t * 18, nb, TRZ_TEXTO);
            }
        }
    }
    if (f->titulo[0]) trz_texto(px, W, H, r.x + r.l / 2 - (int)strlen(f->titulo) * 4, 6, f->titulo, TRZ_TEXTO);
    if (f->etiqueta_x[0]) trz_texto(px, W, H, r.x + r.l / 2 - (int)strlen(f->etiqueta_x) * 4, H - 22, f->etiqueta_x, TRZ_TEXTO);
    if (f->etiqueta_y[0]) trz_texto_vert(px, W, H, 4, r.y + r.a / 2 + (int)strlen(f->etiqueta_y) * 4, f->etiqueta_y, TRZ_TEXTO);
#undef PX_
#undef PY_
}

#endif
