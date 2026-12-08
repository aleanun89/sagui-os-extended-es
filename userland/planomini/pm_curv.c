// SPDX-License-Identifier: GPL-3.0-or-later
// PlanoMini, © 2026 Alejandro Anuncibay: prototipo original (C++/SDL) del mantenedor; versión nativa de SaguiOS.
/* pm_curv.c - curvas y entidades nuevas de PlanoMini (D570): elipse (entera o arco), spline (por puntos de ajuste o
 * de control), rectas infinitas y rayos recortados a la vista. Todas se reducen a puntos de una polilínea fina:
 * lo demás (pantalla, PDF, DXF, selección, referencia a objetos) lo resuelven las piezas de siempre. */
#include "pm.h"

double pm_inf_caja[4];
int pm_inf_fija;

/* ============================================================ elipse */

double pm_el_barrido(const pm_ent_t *e)
{
    double s = e->a1 - e->a0;
    if (s >= 2 * PM_PI - 1e-9 || s <= 1e-12) return 2 * PM_PI;
    return s;
}

void pm_el_punto(const pm_ent_t *e, double t, double *x, double *y)
{
    double c = gm_cos(t), s = gm_sin(t) * e->r;
    *x = e->p[0] + c * e->p[2] - s * e->p[3];
    *y = e->p[1] + c * e->p[3] + s * e->p[2];
}

double pm_el_param(const pm_ent_t *e, double x, double y)
{
    double mx = e->p[2], my = e->p[3], m = gm_hypot(mx, my);
    if (m < PM_EPS || e->r < PM_EPS) return 0;
    double dx = x - e->p[0], dy = y - e->p[1];
    double u = (dx * mx + dy * my) / m, v = (-dx * my + dy * mx) / m;
    return gm_atan2(v / e->r, u);
}

int pm_el_aplanar(const pm_ent_t *e, int n, double *xs, double *ys, int max)
{
    double sw = pm_el_barrido(e);
    if (n < 4) n = 4;
    if (n + 1 > max) n = max - 1;
    for (int i = 0; i <= n; i++) pm_el_punto(e, e->a0 + sw * i / n, &xs[i], &ys[i]);
    if (sw >= 2 * PM_PI - 1e-9) { xs[n] = xs[0]; ys[n] = ys[0]; }
    return n + 1;
}

/* Elipse por el centro, el extremo de un eje y un punto del otro eje (distancia al primer eje). */
void pm_el_desde_ejes(pm_ent_t *e, double cx, double cy, double ax, double ay, double bx, double by)
{
    double mx = ax - cx, my = ay - cy, m = gm_hypot(mx, my);
    e->p[0] = cx; e->p[1] = cy; e->p[2] = mx; e->p[3] = my;
    double d = m < PM_EPS ? 0 : gm_abs((bx - cx) * (-my / m) + (by - cy) * (mx / m));
    e->r = m < PM_EPS ? 1 : d / m;
    if (e->r > 1) {                     /* el segundo eje es el mayor: se intercambian */
        double q = e->r;
        e->p[2] = -my * q; e->p[3] = mx * q;
        e->r = 1 / q;
    }
    if (e->r < 1e-6) e->r = 1e-6;
    e->a0 = 0; e->a1 = 2 * PM_PI;
}

/* ============================================================ spline */

static double raiz(double a, double b, double c, double d) { double v = gm_hypot(c - a, d - b); return gm_sqrt(v) + 1e-6; }

static void cr_punto(const double *p0, const double *p1, const double *p2, const double *p3, double u, double *o)
{
    double t0 = 0, t1 = t0 + raiz(p0[0], p0[1], p1[0], p1[1]), t2 = t1 + raiz(p1[0], p1[1], p2[0], p2[1]), t3 = t2 + raiz(p2[0], p2[1], p3[0], p3[1]);
    double t = t1 + (t2 - t1) * u;
    double a1[2], a2[2], a3[2], b1[2], b2[2];
    for (int k = 0; k < 2; k++) {
        a1[k] = (t1 - t) / (t1 - t0) * p0[k] + (t - t0) / (t1 - t0) * p1[k];
        a2[k] = (t2 - t) / (t2 - t1) * p1[k] + (t - t1) / (t2 - t1) * p2[k];
        a3[k] = (t3 - t) / (t3 - t2) * p2[k] + (t - t2) / (t3 - t2) * p3[k];
        b1[k] = (t2 - t) / (t2 - t0) * a1[k] + (t - t0) / (t2 - t0) * a2[k];
        b2[k] = (t3 - t) / (t3 - t1) * a2[k] + (t - t1) / (t3 - t1) * a3[k];
        o[k] = (t2 - t) / (t2 - t1) * b1[k] + (t - t1) / (t2 - t1) * b2[k];
    }
}

static int spline_ajuste(const pm_ent_t *e, int per, double *xs, double *ys, int max)
{
    int n = e->nv, nseg = e->cerrada ? n : n - 1, np = 0;
    if (n < 2) return 0;
    if (n == 2) { xs[0] = e->v[0].x; ys[0] = e->v[0].y; xs[1] = e->v[1].x; ys[1] = e->v[1].y; return 2; }
    for (int s = 0; s < nseg; s++) {
        double P[4][2];
        for (int k = 0; k < 4; k++) {
            int i = s - 1 + k;
            if (e->cerrada) i = ((i % n) + n) % n;
            else if (i < 0) { P[k][0] = 2 * e->v[0].x - e->v[1].x; P[k][1] = 2 * e->v[0].y - e->v[1].y; continue; }
            else if (i >= n) { P[k][0] = 2 * e->v[n - 1].x - e->v[n - 2].x; P[k][1] = 2 * e->v[n - 1].y - e->v[n - 2].y; continue; }
            P[k][0] = e->v[i].x; P[k][1] = e->v[i].y;
        }
        for (int q = 0; q < per && np < max - 1; q++) {
            double o[2];
            cr_punto(P[0], P[1], P[2], P[3], (double)q / per, o);
            xs[np] = o[0]; ys[np] = o[1]; np++;
        }
    }
    int u = e->cerrada ? 0 : n - 1;
    if (np < max) { xs[np] = e->v[u].x; ys[np] = e->v[u].y; np++; }
    return np;
}

/* B-spline de grado p con vector de nudos dado: algoritmo de de Boor. */
static void deboor(const double (*c)[2], int nc, int p, const double *kn, double t, double *o)
{
    int k = p;
    while (k < nc - 1 && t >= kn[k + 1]) k++;
    double d[8][2];
    for (int j = 0; j <= p; j++) { d[j][0] = c[j + k - p][0]; d[j][1] = c[j + k - p][1]; }
    for (int r = 1; r <= p; r++)
        for (int j = p; j >= r; j--) {
            double den = kn[j + 1 + k - r] - kn[j + k - p];
            double a = den < 1e-12 ? 0 : (t - kn[j + k - p]) / den;
            d[j][0] = (1 - a) * d[j - 1][0] + a * d[j][0];
            d[j][1] = (1 - a) * d[j - 1][1] + a * d[j][1];
        }
    o[0] = d[p][0]; o[1] = d[p][1];
}

static int spline_control(const pm_ent_t *e, int per, double *xs, double *ys, int max)
{
    int n = e->nv;
    if (n < 2) return 0;
    int p = n - 1 < 3 ? n - 1 : 3;
    static double c[PM_VERT_MAX + 8][2], kn[PM_VERT_MAX + 20];
    int nc = n;
    for (int i = 0; i < n; i++) { c[i][0] = e->v[i].x; c[i][1] = e->v[i].y; }
    double t0, t1;
    if (e->cerrada && n >= 3) {            /* periódica: se repiten los p primeros puntos de control */
        for (int i = 0; i < p; i++) { c[n + i][0] = e->v[i].x; c[n + i][1] = e->v[i].y; }
        nc = n + p;
        for (int i = 0; i < nc + p + 1; i++) kn[i] = i;
        t0 = p; t1 = n + p;
    } else {
        for (int i = 0; i <= p; i++) kn[i] = 0;
        for (int i = 1; i < nc - p; i++) kn[p + i] = i;
        for (int i = 0; i <= p; i++) kn[nc + i] = nc - p;
        t0 = 0; t1 = nc - p;
    }
    int ns = per * (nc - p);
    if (ns < 8) ns = 8;
    if (ns > max - 1) ns = max - 1;
    int np = 0;
    for (int i = 0; i <= ns; i++) {
        double t = t0 + (t1 - t0) * i / ns;
        if (i == ns) t = t1 - 1e-9;
        double o[2];
        deboor((const double (*)[2])c, nc, p, kn, t, o);
        xs[np] = o[0]; ys[np] = o[1]; np++;
    }
    if (!(e->cerrada && n >= 3)) { xs[np - 1] = e->v[n - 1].x; ys[np - 1] = e->v[n - 1].y; }
    else { xs[np - 1] = xs[0]; ys[np - 1] = ys[0]; }
    return np;
}

int pm_spline_aplanar(const pm_ent_t *e, int por_tramo, double *xs, double *ys, int max)
{
    if (por_tramo < 2) por_tramo = 2;
    return e->sub == 1 ? spline_control(e, por_tramo, xs, ys, max) : spline_ajuste(e, por_tramo, xs, ys, max);
}

/* Puntos de una elipse o spline con la finura de las piezas (como mucho PM_VERT_MAX tramos). */
int pm_curva_puntos(const pm_ent_t *e, double *xs, double *ys, int max)
{
    if (max > PM_VERT_MAX + 1) max = PM_VERT_MAX + 1;
    if (e->tipo == E_ELIPSE) {
        int n = (int)gm_ceil(pm_el_barrido(e) / (2 * PM_PI) * 96);
        if (n < 8) n = 8;
        return pm_el_aplanar(e, n, xs, ys, max);
    }
    if (e->tipo == E_SPLINE) {
        int tr = e->cerrada ? e->nv : e->nv - 1;
        if (tr < 1) tr = 1;
        int per = (max - 2) / tr;
        if (per > 16) per = 16;
        if (per < 2) per = 2;
        return pm_spline_aplanar(e, per, xs, ys, max);
    }
    return 0;
}

/* ============================================================ rectas infinitas y rayos */

void pm_inf_caja_vista(double *c)
{
    if (pm_inf_fija) { for (int i = 0; i < 4; i++) c[i] = pm_inf_caja[i]; return; }
    double w = pm_vw / pm_ve, h = pm_vh / pm_ve;
    c[0] = pm_vcx - w * 0.6; c[1] = pm_vcy - h * 0.6; c[2] = pm_vcx + w * 0.6; c[3] = pm_vcy + h * 0.6;
}

bool pm_inf_recorte(const pm_ent_t *e, double *x0, double *y0, double *x1, double *y1)
{
    double cj[4];
    pm_inf_caja_vista(cj);
    double bx = e->p[0], by = e->p[1], dx = e->p[2], dy = e->p[3], l = gm_hypot(dx, dy);
    if (l < PM_EPS) return false;
    dx /= l; dy /= l;
    double t0 = e->sub == 1 ? 0 : -1e18, t1 = 1e18;
    double mn[2] = { cj[0], cj[1] }, mx[2] = { cj[2], cj[3] }, o[2] = { bx, by }, d[2] = { dx, dy };
    for (int k = 0; k < 2; k++) {
        if (gm_abs(d[k]) < 1e-12) { if (o[k] < mn[k] || o[k] > mx[k]) return false; continue; }
        double a = (mn[k] - o[k]) / d[k], b = (mx[k] - o[k]) / d[k];
        if (a > b) { double q = a; a = b; b = q; }
        if (a > t0) t0 = a;
        if (b < t1) t1 = b;
    }
    if (t0 > t1) return false;
    *x0 = bx + dx * t0; *y0 = by + dy * t0; *x1 = bx + dx * t1; *y1 = by + dy * t1;
    return true;
}
