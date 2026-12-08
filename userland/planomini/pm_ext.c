// SPDX-License-Identifier: GPL-3.0-or-later
// PlanoMini, © 2026 Alejandro Anuncibay: prototipo original (C++/SDL) del mantenedor; versión nativa de SaguiOS.
/* pm_ext.c - modificaciones y consultas nuevas de PlanoMini (D570): cotas asociadas, estirar, partir, unir, alargar por
 * longitud, alinear, invertir, dividir y graduar, empalme de línea con arco o círculo, áreas y longitudes, orden de
 * dibujo, selección rápida y aislamiento de capas. Todo trabaja con las piezas (segmentos y arcos) de pm_geo.c. */
#include "pm.h"

static int fallo(const char *t) { copia_texto(pm_erro, t, sizeof pm_erro); return -1; }
static bool ang_igual(double a, double b) { double d = pm_angnorm(a - b); return d < 1e-9 || d > 2 * PM_PI - 1e-9; }

/* ============================================================ cotas asociadas */

static double *as_pts;           /* puntos clave de cada entidad (los pinzamientos) antes de la operación */
static int *as_off, *as_cnt;
static double *as_r;
static int as_n;

static void as_libera(void)
{
    if (as_pts) libera(as_pts);
    if (as_off) libera(as_off);
    if (as_cnt) libera(as_cnt);
    if (as_r) libera(as_r);
    as_pts = NULL; as_off = NULL; as_cnt = NULL; as_r = NULL; as_n = 0;
}

void pm_asoc_toma(void)
{
    as_libera();
    if (!pm_cota_asoc || pm_n == 0) return;
    int total = 0;
    static double gp[PM_VERT_MAX + 8][2];
    as_off = aloca((size_t)pm_n * sizeof(int));
    as_cnt = aloca((size_t)pm_n * sizeof(int));
    as_r = aloca((size_t)pm_n * sizeof(double));
    if (!as_off || !as_cnt || !as_r) { as_libera(); return; }
    for (int i = 0; i < pm_n; i++) {
        as_off[i] = total;
        as_cnt[i] = pm_ent[i].tipo == E_COTA ? 0 : pm_grips(&pm_ent[i], gp, PM_VERT_MAX + 8);
        total += as_cnt[i];
        as_r[i] = pm_ent[i].r;
    }
    as_pts = aloca((size_t)(total + 1) * 2 * sizeof(double));
    if (!as_pts) { as_libera(); return; }
    for (int i = 0; i < pm_n; i++) {
        int n = pm_grips(&pm_ent[i], gp, PM_VERT_MAX + 8);
        if (pm_ent[i].tipo == E_COTA) continue;
        for (int k = 0; k < n && k < as_cnt[i]; k++) { as_pts[2 * (as_off[i] + k)] = gp[k][0]; as_pts[2 * (as_off[i] + k) + 1] = gp[k][1]; }
    }
    as_n = pm_n;
}

typedef struct { double ox, oy, nx, ny; } mov_t;
static bool buscar_mov(const mov_t *m, int n, double x, double y, double *nx, double *ny)
{
    double tol = 1e-7 + 1e-9 * (gm_abs(x) + gm_abs(y));
    for (int i = 0; i < n; i++) if (gm_abs(m[i].ox - x) <= tol && gm_abs(m[i].oy - y) <= tol) { *nx = m[i].nx; *ny = m[i].ny; return true; }
    return false;
}

static void asoc_aplicar_(bool liberar);
void pm_asoc_aplicar(void) { asoc_aplicar_(true); }
void pm_asoc_aplicar_sigue(void) { asoc_aplicar_(false); }
void pm_asoc_libera(void) { as_libera(); }
static void asoc_aplicar_(bool liberar)
{
    if (!as_pts || as_n == 0) { as_libera(); return; }
    int nm = 0, cap = 0;
    for (int i = 0; i < as_n && i < pm_n; i++) cap += as_cnt[i];
    mov_t *mv = aloca((size_t)(cap + 1) * sizeof(mov_t));
    if (!mv) { as_libera(); return; }
    static double gp[PM_VERT_MAX + 8][2];
    for (int i = 0; i < as_n && i < pm_n; i++) {
        if (pm_ent[i].tipo == E_COTA) continue;
        int n = pm_grips(&pm_ent[i], gp, PM_VERT_MAX + 8);
        if (n != as_cnt[i]) continue;
        for (int k = 0; k < n; k++) {
            double ox = as_pts[2 * (as_off[i] + k)], oy = as_pts[2 * (as_off[i] + k) + 1];
            if (gm_abs(ox - gp[k][0]) > 1e-12 || gm_abs(oy - gp[k][1]) > 1e-12) { mv[nm].ox = ox; mv[nm].oy = oy; mv[nm].nx = gp[k][0]; mv[nm].ny = gp[k][1]; nm++; }
        }
    }
    for (int i = 0; i < pm_n; i++) {
        pm_ent_t *e = &pm_ent[i];
        if (e->tipo != E_COTA || e->sel || e->libre) continue;
        double nx, ny;
        if (e->sub == C_RADIO || e->sub == C_DIAM) {
            /* el círculo o arco que tenía ese centro y ese radio antes de la operación */
            for (int q = 0; q < as_n && q < pm_n; q++) {
                const pm_ent_t *c = &pm_ent[q];
                if ((c->tipo != E_CIRCULO && c->tipo != E_ARCO) || gm_abs(as_r[q] - e->r) > 1e-7 || as_cnt[q] < 1) continue;
                double ox = as_pts[2 * as_off[q] + (c->tipo == E_CIRCULO ? 0 : 2 * (as_cnt[q] - 1))], oy = as_pts[2 * as_off[q] + 1 + (c->tipo == E_CIRCULO ? 0 : 2 * (as_cnt[q] - 1))];
                if (gm_abs(ox - e->p[0]) > 1e-7 || gm_abs(oy - e->p[1]) > 1e-7) continue;
                e->p[0] = c->p[0]; e->p[1] = c->p[1]; e->r = c->r;
                break;
            }
            continue;
        }
        if (nm == 0) continue;
        int np = e->sub == C_ANGULAR ? 4 : e->sub == C_COORD ? 2 : 2;
        double d0x = 0, d0y = 0, d1x = 0, d1y = 0;
        bool m0 = false, m1 = false;
        for (int k = 0; k < np; k++) {
            if (buscar_mov(mv, nm, e->p[2 * k], e->p[2 * k + 1], &nx, &ny)) {
                if (k == 0) { m0 = true; d0x = nx - e->p[0]; d0y = ny - e->p[1]; }
                if (k == 1) { m1 = true; d1x = nx - e->p[2]; d1y = ny - e->p[3]; }
                e->p[2 * k] = nx; e->p[2 * k + 1] = ny;
            }
        }
        if (e->sub <= C_ALINEADA && m0 && m1 && gm_abs(d0x - d1x) < 1e-9 && gm_abs(d0y - d1y) < 1e-9) { e->p[4] += d0x; e->p[5] += d0y; }
        else if (e->sub == C_COORD && m0) { e->p[2] += d0x; e->p[3] += d0y; }
    }
    libera(mv);
    if (liberar) as_libera();
}

/* ============================================================ estirar */

static bool dentro(double x, double y, double a, double b, double c, double d) { return x >= a - 1e-9 && x <= c + 1e-9 && y >= b - 1e-9 && y <= d + 1e-9; }

int pm_estirar(double x0, double y0, double x1, double y1, double dx, double dy)
{
    if (x0 > x1) { double t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { double t = y0; y0 = y1; y1 = t; }
    int hechos = 0;
    pm_asoc_toma();
#define IN(i) dentro(e->p[i], e->p[(i) + 1], x0, y0, x1, y1)
#define MV(i) do { e->p[i] += dx; e->p[(i) + 1] += dy; } while (0)
    for (int i = 0; i < pm_n; i++) {
        pm_ent_t *e = &pm_ent[i];
        if (!e->sel || !pm_ent_editable(e)) continue;
        bool cambio = false;
        double m[6];
        pm_mat_traslacion(m, dx, dy);
        switch (e->tipo) {
        case E_LINEA: if (IN(0)) { MV(0); cambio = true; } if (IN(2)) { MV(2); cambio = true; } break;
        case E_PUNTO: case E_TEXTO: case E_CIRCULO: case E_ELIPSE: case E_INSERT: case E_ARANDELA: case E_XLINEA:
            if (IN(0)) { pm_ent_transformar(e, m); cambio = true; }
            break;
        case E_ARCO: {
            double sw = pm_angnorm(e->a1 - e->a0);
            if (sw < 1e-12) sw = 2 * PM_PI;
            double sx = e->p[0] + e->r * gm_cos(e->a0), sy = e->p[1] + e->r * gm_sin(e->a0), ex = e->p[0] + e->r * gm_cos(e->a0 + sw), ey = e->p[1] + e->r * gm_sin(e->a0 + sw);
            if (IN(0)) { pm_ent_transformar(e, m); cambio = true; }
            else {
                if (dentro(sx, sy, x0, y0, x1, y1)) { e->a0 = pm_ang(sx + dx - e->p[0], sy + dy - e->p[1]); cambio = true; }
                if (dentro(ex, ey, x0, y0, x1, y1)) { e->a1 = pm_ang(ex + dx - e->p[0], ey + dy - e->p[1]); cambio = true; }
            }
            break;
        }
        case E_POLI: case E_SPLINE: case E_DIRECTRIZ: case E_SOMBRA:
            for (int k = 0; k < e->nv; k++) if (dentro(e->v[k].x, e->v[k].y, x0, y0, x1, y1)) { e->v[k].x += dx; e->v[k].y += dy; cambio = true; }
            break;
        case E_COTA: {
            int np = e->sub == C_ANGULAR ? 4 : e->sub == C_COORD ? 2 : e->sub == C_RADIO || e->sub == C_DIAM ? 1 : 3;
            for (int k = 0; k < np; k++) if (dentro(e->p[2 * k], e->p[2 * k + 1], x0, y0, x1, y1)) { e->p[2 * k] += dx; e->p[2 * k + 1] += dy; cambio = true; }
            break;
        }
        }
        if (cambio) hechos++;
    }
#undef IN
#undef MV
    pm_asoc_aplicar();
    if (!hechos) return fallo("Nada dentro de la captura se puede estirar");
    return hechos;
}

/* ============================================================ partir */

/* Punto de una pieza a una fracción «t» de su recorrido (0 = inicio del recorrido, 1 = final). */
static void pz_en(const pm_pz_t *p, double t, double *x, double *y)
{
    if (!p->arco) { *x = p->x0 + (p->x1 - p->x0) * t; *y = p->y0 + (p->y1 - p->y0) * t; return; }
    double a = p->inv ? p->a1 - (p->a1 - p->a0) * t : p->a0 + (p->a1 - p->a0) * t;
    *x = p->cx + p->r * gm_cos(a); *y = p->cy + p->r * gm_sin(a);
}
static double pz_frac(const pm_pz_t *p, double x, double y)
{
    if (!p->arco) {
        double dx = p->x1 - p->x0, dy = p->y1 - p->y0, l2 = dx * dx + dy * dy;
        double t = l2 < PM_EPS ? 0 : ((x - p->x0) * dx + (y - p->y0) * dy) / l2;
        return t < 0 ? 0 : t > 1 ? 1 : t;
    }
    double sw = p->a1 - p->a0, u = pm_angnorm(pm_ang(x - p->cx, y - p->cy) - p->a0);
    if (u > sw) u = (u - sw < 2 * PM_PI - u) ? sw : 0;
    double f = sw < 1e-12 ? 0 : u / sw;
    return p->inv ? 1 - f : f;
}
/* Tramo [t0, t1] de un segmento con bulge b. */
static double bulge_parcial(double b, double t0, double t1)
{
    if (b == 0) return 0;
    double th = 4 * gm_atan(b);
    return gm_tan(th * (t1 - t0) / 4);
}

typedef struct { int seg; double t; double x, y; } ppos_t;

static void poli_pos(const pm_ent_t *e, double px, double py, ppos_t *o)
{
    pm_pz_t pz[PM_VERT_MAX + 2];
    int np = pm_piezas(e, pz, PM_VERT_MAX + 2), mejor = 0;
    double dm = 1e300;
    for (int i = 0; i < np; i++) { double d = pm_pz_dist(&pz[i], px, py, NULL, NULL); if (d < dm) { dm = d; mejor = i; } }
    o->seg = mejor;
    o->t = pz_frac(&pz[mejor], px, py);
    pz_en(&pz[mejor], o->t, &o->x, &o->y);
}

/* Polilínea del recorrido de a a b (hacia delante, dando la vuelta si es cerrada). */
static int poli_tramo(const pm_ent_t *e, const ppos_t *a, const ppos_t *b, pm_ent_t *out, bool vuelta)
{
    int ns = e->cerrada ? e->nv : e->nv - 1;
    pm_ent_nueva(out, E_POLI);
    out->capa = e->capa; out->color = e->color; out->ltipo = e->ltipo;
    if (a->seg == b->seg && b->t >= a->t && !vuelta) {
        pm_poli_vert(out, a->x, a->y, bulge_parcial(e->v[a->seg].b, a->t, b->t));
        pm_poli_vert(out, b->x, b->y, 0);
        return 0;
    }
    pm_poli_vert(out, a->x, a->y, bulge_parcial(e->v[a->seg].b, a->t, 1));
    int sg = a->seg + 1;
    if (e->cerrada) sg %= ns;
    for (int guardia = 0; guardia < PM_VERT_MAX + 2; guardia++) {
        if (sg == b->seg) {
            pm_poli_vert(out, e->v[sg].x, e->v[sg].y, bulge_parcial(e->v[sg].b, 0, b->t));
            pm_poli_vert(out, b->x, b->y, 0);
            break;
        }
        pm_poli_vert(out, e->v[sg].x, e->v[sg].y, e->v[sg].b);
        sg++;
        if (e->cerrada) sg %= ns; else if (sg >= ns) break;
    }
    return 0;
}

static double largo_poli_min(const pm_ent_t *e) { return e->nv >= 2 ? 1 : 0; }

int pm_partir(int idx, double x1, double y1, double x2, double y2, bool en_un_punto)
{
    if (idx < 0 || idx >= pm_n) return fallo("Entidad inexistente");
    pm_ent_t *e = &pm_ent[idx];
    if (!pm_ent_editable(e)) return fallo("La capa está bloqueada");
    if (en_un_punto) { x2 = x1; y2 = y1; }
    switch (e->tipo) {
    case E_LINEA: {
        pm_pz_t p;
        pm_piezas(e, &p, 1);
        double t1 = pz_frac(&p, x1, y1), t2 = pz_frac(&p, x2, y2);
        if (t1 > t2) { double t = t1; t1 = t2; t2 = t; }
        double ax = e->p[0], ay = e->p[1], dx = e->p[2] - ax, dy = e->p[3] - ay;
        pm_ent_t b;
        pm_ent_clonar(&b, e);
        bool a_ok = t1 > 1e-9, b_ok = t2 < 1 - 1e-9;
        if (!a_ok && !b_ok) { pm_borrar(idx); return 0; }
        if (a_ok) { e->p[2] = ax + dx * t1; e->p[3] = ay + dy * t1; if (b_ok) { b.p[0] = ax + dx * t2; b.p[1] = ay + dy * t2; pm_anadir(&b); } }
        else { e->p[0] = ax + dx * t2; e->p[1] = ay + dy * t2; }
        pm_ent_liberar(&b);
        return 0;
    }
    case E_CIRCULO: {
        if (en_un_punto) return fallo("Un círculo no se parte en un punto: indica dos puntos");
        double a1 = pm_ang(x1 - e->p[0], y1 - e->p[1]), a2 = pm_ang(x2 - e->p[0], y2 - e->p[1]);
        if (ang_igual(a1, a2)) return fallo("Los dos puntos coinciden");
        e->tipo = E_ARCO; e->a0 = a2; e->a1 = a1;
        return 0;
    }
    case E_ARCO: {
        double sw = pm_angnorm(e->a1 - e->a0);
        if (sw < 1e-12) sw = 2 * PM_PI;
        double u1 = pm_angnorm(pm_ang(x1 - e->p[0], y1 - e->p[1]) - e->a0), u2 = pm_angnorm(pm_ang(x2 - e->p[0], y2 - e->p[1]) - e->a0);
        if (u1 > sw) u1 = (u1 - sw < 2 * PM_PI - u1) ? sw : 0;
        if (u2 > sw) u2 = (u2 - sw < 2 * PM_PI - u2) ? sw : 0;
        if (u1 > u2) { double t = u1; u1 = u2; u2 = t; }
        double a0 = e->a0;
        pm_ent_t b;
        pm_ent_clonar(&b, e);
        bool a_ok = u1 > 1e-9, b_ok = u2 < sw - 1e-9;
        if (!a_ok && !b_ok) { pm_ent_liberar(&b); pm_borrar(idx); return 0; }
        if (a_ok) { e->a0 = pm_angnorm(a0); e->a1 = pm_angnorm(a0 + u1); if (b_ok) { b.a0 = pm_angnorm(a0 + u2); b.a1 = pm_angnorm(a0 + sw); pm_anadir(&b); } }
        else { e->a0 = pm_angnorm(a0 + u2); e->a1 = pm_angnorm(a0 + sw); }
        pm_ent_liberar(&b);
        return 0;
    }
    case E_ELIPSE: {
        double sw = pm_el_barrido(e);
        double t1 = pm_el_param(e, x1, y1), t2 = pm_el_param(e, x2, y2);
        if (sw >= 2 * PM_PI - 1e-9) {
            if (en_un_punto) return fallo("Una elipse no se parte en un punto: indica dos puntos");
            if (ang_igual(t1, t2)) return fallo("Los dos puntos coinciden");
            e->a0 = pm_angnorm(t2); e->a1 = e->a0 + pm_angnorm(t1 - t2);
            return 0;
        }
        double u1 = pm_angnorm(t1 - e->a0), u2 = pm_angnorm(t2 - e->a0), a0 = e->a0;
        if (u1 > sw) u1 = (u1 - sw < 2 * PM_PI - u1) ? sw : 0;
        if (u2 > sw) u2 = (u2 - sw < 2 * PM_PI - u2) ? sw : 0;
        if (u1 > u2) { double t = u1; u1 = u2; u2 = t; }
        pm_ent_t b;
        pm_ent_clonar(&b, e);
        bool a_ok = u1 > 1e-9, b_ok = u2 < sw - 1e-9;
        if (!a_ok && !b_ok) { pm_ent_liberar(&b); pm_borrar(idx); return 0; }
        if (a_ok) { e->a0 = a0; e->a1 = a0 + u1; if (b_ok) { b.a0 = pm_angnorm(a0 + u2); b.a1 = b.a0 + (sw - u2); pm_anadir(&b); } }
        else { e->a0 = pm_angnorm(a0 + u2); e->a1 = e->a0 + (sw - u2); }
        pm_ent_liberar(&b);
        return 0;
    }
    case E_POLI: {
        if (e->nv < 2) return fallo("Polilínea vacía");
        ppos_t a, b;
        poli_pos(e, x1, y1, &a);
        poli_pos(e, x2, y2, &b);
        bool antes = a.seg < b.seg || (a.seg == b.seg && a.t <= b.t);
        if (!antes) { ppos_t t = a; a = b; b = t; }
        int ns = e->cerrada ? e->nv : e->nv - 1;
        pm_ent_t c1, c2;
        memset(&c1, 0, sizeof c1); memset(&c2, 0, sizeof c2);
        bool d1 = false, d2 = false;
        if (e->cerrada) {
            if (en_un_punto || (gm_abs(a.x - b.x) < 1e-9 && gm_abs(a.y - b.y) < 1e-9)) {     /* se abre en ese punto */
                poli_tramo(e, &a, &a, &c1, true);
                d1 = true;
            } else { poli_tramo(e, &b, &a, &c1, true); d1 = true; }
        } else {
            ppos_t ini = { 0, 0, e->v[0].x, e->v[0].y }, fin = { ns - 1, 1, e->v[e->nv - 1].x, e->v[e->nv - 1].y };
            if (a.seg > 0 || a.t > 1e-9) { poli_tramo(e, &ini, &a, &c1, false); d1 = true; }
            if (b.seg < ns - 1 || b.t < 1 - 1e-9) { poli_tramo(e, &b, &fin, &c2, false); d2 = true; }
        }
        (void)largo_poli_min;
        if (!d1 && !d2) { pm_borrar(idx); return 0; }
        pm_ent_t *dst = &pm_ent[idx];
        pm_ent_liberar(dst);
        pm_ent_t *primero = d1 ? &c1 : &c2;
        uint8_t capa = e->capa;
        (void)capa;
        *dst = *primero;
        dst->sel = 0;
        if (d1 && d2) { pm_anadir(&c2); pm_ent_liberar(&c2); }
        return 0;
    }
    default: return fallo("PARTE funciona con líneas, círculos, arcos, elipses y polilíneas");
    }
}

/* ============================================================ unir */

typedef struct { pm_vert_t v[PM_VERT_MAX + 4]; int n; int closed; } cadena_t;

static bool cerca(double ax, double ay, double bx, double by) { return gm_hypot(ax - bx, ay - by) <= 1e-6 + 1e-9 * (gm_abs(ax) + gm_abs(ay)); }

/* Segmentos de una entidad como (x0,y0,b)->(x1,y1): en vertices v[0..n], bulge de cada tramo en v[i].b. */
static int ent_vertices(const pm_ent_t *e, pm_vert_t *v, int max)
{
    int n = 0;
    if (e->tipo == E_LINEA) { v[0].x = e->p[0]; v[0].y = e->p[1]; v[0].b = 0; v[1].x = e->p[2]; v[1].y = e->p[3]; v[1].b = 0; return 2; }
    if (e->tipo == E_ARCO) {
        double sw = pm_angnorm(e->a1 - e->a0);
        if (sw < 1e-12) sw = 2 * PM_PI;
        v[0].x = e->p[0] + e->r * gm_cos(e->a0); v[0].y = e->p[1] + e->r * gm_sin(e->a0); v[0].b = gm_tan(sw / 4);
        v[1].x = e->p[0] + e->r * gm_cos(e->a0 + sw); v[1].y = e->p[1] + e->r * gm_sin(e->a0 + sw); v[1].b = 0;
        return 2;
    }
    if (e->tipo == E_POLI && !e->cerrada) { for (int i = 0; i < e->nv && i < max; i++) v[n++] = e->v[i]; if (n) v[n - 1].b = 0; return n; }
    return 0;
}
static void invierte(pm_vert_t *v, int n)
{
    pm_vert_t t[PM_VERT_MAX + 4];
    for (int i = 0; i < n; i++) { t[i] = v[n - 1 - i]; t[i].b = i < n - 1 ? -v[n - 2 - i].b : 0; }
    for (int i = 0; i < n; i++) v[i] = t[i];
}

int pm_unir(const int *idx, int n)
{
    if (n < 2) return fallo("Hacen falta al menos dos objetos para unir");
    cadena_t *ch = aloca(sizeof *ch);
    if (!ch) return fallo("Sin memoria");
    bool usada[64];
    int cnt = n > 64 ? 64 : n, primero = -1;
    for (int i = 0; i < cnt; i++) usada[i] = false;
    for (int i = 0; i < cnt; i++) {
        const pm_ent_t *e = &pm_ent[idx[i]];
        if ((e->tipo == E_LINEA || e->tipo == E_ARCO || (e->tipo == E_POLI && !e->cerrada)) && pm_ent_editable(e)) { primero = i; break; }
    }
    if (primero < 0) { libera(ch); return fallo("UNIR funciona con líneas, arcos y polilíneas abiertas"); }
    ch->n = ent_vertices(&pm_ent[idx[primero]], ch->v, PM_VERT_MAX);
    usada[primero] = true;
    int unidos = 1;
    bool progreso = true;
    pm_vert_t tmp[PM_VERT_MAX + 4];
    while (progreso) {
        progreso = false;
        for (int i = 0; i < cnt; i++) {
            if (usada[i]) continue;
            const pm_ent_t *e = &pm_ent[idx[i]];
            int k = ent_vertices(e, tmp, PM_VERT_MAX);
            if (k < 2 || ch->n + k - 1 > PM_VERT_MAX) continue;
            if (cerca(ch->v[ch->n - 1].x, ch->v[ch->n - 1].y, tmp[0].x, tmp[0].y)) {
                ch->v[ch->n - 1].b = tmp[0].b;
                for (int q = 1; q < k; q++) ch->v[ch->n++] = tmp[q];
            } else if (cerca(ch->v[ch->n - 1].x, ch->v[ch->n - 1].y, tmp[k - 1].x, tmp[k - 1].y)) {
                invierte(tmp, k);
                ch->v[ch->n - 1].b = tmp[0].b;
                for (int q = 1; q < k; q++) ch->v[ch->n++] = tmp[q];
            } else if (cerca(ch->v[0].x, ch->v[0].y, tmp[k - 1].x, tmp[k - 1].y)) {
                memmove(ch->v + (k - 1), ch->v, (size_t)ch->n * sizeof(pm_vert_t));
                for (int q = 0; q < k - 1; q++) ch->v[q] = tmp[q];
                ch->n += k - 1;
            } else if (cerca(ch->v[0].x, ch->v[0].y, tmp[0].x, tmp[0].y)) {
                invierte(tmp, k);
                memmove(ch->v + (k - 1), ch->v, (size_t)ch->n * sizeof(pm_vert_t));
                for (int q = 0; q < k - 1; q++) ch->v[q] = tmp[q];
                ch->n += k - 1;
            } else continue;
            usada[i] = true; unidos++; progreso = true;
        }
    }
    if (unidos < 2) { libera(ch); return fallo("Los objetos no se tocan por los extremos"); }
    ch->closed = 0;
    if (ch->n >= 3 && cerca(ch->v[0].x, ch->v[0].y, ch->v[ch->n - 1].x, ch->v[ch->n - 1].y)) { ch->n--; ch->closed = 1; }
    const pm_ent_t *base = &pm_ent[idx[primero]];
    pm_ent_t r;
    pm_ent_nueva(&r, E_POLI);
    r.capa = base->capa; r.color = base->color; r.ltipo = base->ltipo;
    /* ¿todo líneas alineadas?: una línea; ¿todo arcos del mismo círculo?: un arco o un círculo */
    bool todo_rect = !ch->closed, todo_arco = true;
    double cx = 0, cy = 0, rr = 0, sumsw = 0;
    bool primero_arco = true;
    for (int i = 0; i < ch->n - (ch->closed ? 0 : 1); i++) {
        if (ch->v[i].b != 0) todo_rect = false;
        else todo_arco = false;
    }
    if (todo_rect && ch->n >= 3) {
        double dx = ch->v[ch->n - 1].x - ch->v[0].x, dy = ch->v[ch->n - 1].y - ch->v[0].y, l = gm_hypot(dx, dy);
        for (int i = 1; i < ch->n - 1; i++) { double c_ = (ch->v[i].x - ch->v[0].x) * dy - (ch->v[i].y - ch->v[0].y) * dx; if (l < PM_EPS || gm_abs(c_) / l > 1e-6) todo_rect = false; }
        if (todo_rect) {
            r.tipo = E_LINEA; r.p[0] = ch->v[0].x; r.p[1] = ch->v[0].y; r.p[2] = ch->v[ch->n - 1].x; r.p[3] = ch->v[ch->n - 1].y;
        }
    } else todo_rect = false;
    if (!todo_rect && todo_arco && ch->n >= 2) {
        int nt = ch->closed ? ch->n : ch->n - 1;
        for (int i = 0; i < nt && todo_arco; i++) {
            const pm_vert_t *a = &ch->v[i], *b = &ch->v[(i + 1) % ch->n];
            pm_pz_t p;
            pm_bulge_arco(a->x, a->y, b->x, b->y, a->b, &p);
            if (!p.arco || a->b < 0) { todo_arco = false; break; }       /* solo arcos antihorarios continuos */
            if (primero_arco) { cx = p.cx; cy = p.cy; rr = p.r; primero_arco = false; }
            else if (!cerca(cx, cy, p.cx, p.cy) || gm_abs(rr - p.r) > 1e-6) { todo_arco = false; break; }
            sumsw += p.a1 - p.a0;
        }
        if (todo_arco && !primero_arco) {
            if (sumsw >= 2 * PM_PI - 1e-6) { r.tipo = E_CIRCULO; r.p[0] = cx; r.p[1] = cy; r.r = rr; }
            else if (sumsw > 1e-9) {
                r.tipo = E_ARCO; r.p[0] = cx; r.p[1] = cy; r.r = rr;
                r.a0 = pm_ang(ch->v[0].x - cx, ch->v[0].y - cy); r.a1 = pm_angnorm(r.a0 + sumsw);
            } else todo_arco = false;
        } else todo_arco = false;
    } else if (!todo_rect) todo_arco = false;
    if (!todo_rect && !todo_arco) {
        for (int i = 0; i < ch->n; i++) pm_poli_vert(&r, ch->v[i].x, ch->v[i].y, ch->v[i].b);
        r.cerrada = (uint8_t)ch->closed;
    }
    libera(ch);
    int ord[64], no = 0;
    for (int i = 0; i < cnt; i++) if (usada[i]) ord[no++] = idx[i];
    for (int a = 1; a < no; a++) { int v = ord[a], q = a - 1; while (q >= 0 && ord[q] < v) { ord[q + 1] = ord[q]; q--; } ord[q + 1] = v; }
    for (int i = 0; i < no; i++) pm_borrar(ord[i]);
    int res = pm_anadir(&r);
    pm_ent_liberar(&r);
    return res;
}

/* ============================================================ alargar por longitud */

int pm_longitud(int idx, double px, double py, int modo, double valor)
{
    if (idx < 0 || idx >= pm_n) return fallo("Entidad inexistente");
    pm_ent_t *e = &pm_ent[idx];
    if (!pm_ent_editable(e)) return fallo("La capa está bloqueada");
    if (e->tipo == E_LINEA) {
        double dx = e->p[2] - e->p[0], dy = e->p[3] - e->p[1], L = gm_hypot(dx, dy);
        if (L < PM_EPS) return fallo("Línea de longitud cero");
        bool fin = gm_hypot(px - e->p[2], py - e->p[3]) <= gm_hypot(px - e->p[0], py - e->p[1]);
        double nl = modo == 0 ? L + valor : modo == 1 ? L * valor / 100.0 : valor;
        if (nl <= PM_EPS) return fallo("La longitud resultante no es positiva");
        double ux = dx / L, uy = dy / L;
        if (fin) { e->p[2] = e->p[0] + ux * nl; e->p[3] = e->p[1] + uy * nl; }
        else { e->p[0] = e->p[2] - ux * nl; e->p[1] = e->p[3] - uy * nl; }
        return 0;
    }
    if (e->tipo == E_ARCO) {
        double sw = pm_angnorm(e->a1 - e->a0);
        if (sw < 1e-12) sw = 2 * PM_PI;
        double L = sw * e->r, nl = modo == 0 ? L + valor : modo == 1 ? L * valor / 100.0 : valor;
        if (nl <= PM_EPS || nl / e->r >= 2 * PM_PI - 1e-9) return fallo("La longitud resultante no es válida");
        double nsw = nl / e->r;
        double sx = e->p[0] + e->r * gm_cos(e->a0), sy = e->p[1] + e->r * gm_sin(e->a0);
        double ex = e->p[0] + e->r * gm_cos(e->a0 + sw), ey = e->p[1] + e->r * gm_sin(e->a0 + sw);
        bool fin = gm_hypot(px - ex, py - ey) <= gm_hypot(px - sx, py - sy);
        if (fin) e->a1 = pm_angnorm(e->a0 + nsw); else e->a0 = pm_angnorm(e->a0 + sw - nsw);
        return 0;
    }
    return fallo("ALARGA por longitud: solo líneas y arcos");
}

int pm_longitud_dinamica(int idx, double px, double py, double qx, double qy)
{
    if (idx < 0 || idx >= pm_n) return fallo("Entidad inexistente");
    pm_ent_t *e = &pm_ent[idx];
    if (e->tipo == E_LINEA) {
        bool fin = gm_hypot(px - e->p[2], py - e->p[3]) <= gm_hypot(px - e->p[0], py - e->p[1]);
        if (fin) { e->p[2] = qx; e->p[3] = qy; } else { e->p[0] = qx; e->p[1] = qy; }
        return 0;
    }
    if (e->tipo == E_ARCO) {
        double sw = pm_angnorm(e->a1 - e->a0);
        if (sw < 1e-12) sw = 2 * PM_PI;
        double ex = e->p[0] + e->r * gm_cos(e->a0 + sw), ey = e->p[1] + e->r * gm_sin(e->a0 + sw), sx = e->p[0] + e->r * gm_cos(e->a0), sy = e->p[1] + e->r * gm_sin(e->a0);
        bool fin = gm_hypot(px - ex, py - ey) <= gm_hypot(px - sx, py - sy);
        double a = pm_ang(qx - e->p[0], qy - e->p[1]);
        if (fin) e->a1 = a; else e->a0 = a;
        return 0;
    }
    return fallo("ALARGA dinámico: solo líneas y arcos");
}

/* ============================================================ alinear, invertir */

int pm_alinear(double s1x, double s1y, double d1x, double d1y, bool dos, double s2x, double s2y, double d2x, double d2y, bool escalar)
{
    double m[6], t[6];
    pm_asoc_toma();
    if (!dos) pm_mat_traslacion(m, d1x - s1x, d1y - s1y);
    else {
        double as = pm_ang(s2x - s1x, s2y - s1y), ad = pm_ang(d2x - d1x, d2y - d1y);
        double ls = gm_hypot(s2x - s1x, s2y - s1y), ld = gm_hypot(d2x - d1x, d2y - d1y);
        if (ls < PM_EPS || ld < PM_EPS) return fallo("Los dos puntos de cada par deben ser distintos");
        double f = escalar ? ld / ls : 1.0, c = gm_cos(ad - as) * f, s = gm_sin(ad - as) * f;
        m[0] = c; m[1] = -s; m[3] = s; m[4] = c;
        m[2] = d1x - (c * s1x - s * s1y); m[5] = d1y - (s * s1x + c * s1y);
    }
    (void)t;
    int n = 0;
    for (int i = 0; i < pm_n; i++) if (pm_ent[i].sel && pm_ent_editable(&pm_ent[i])) { pm_ent_transformar(&pm_ent[i], m); n++; }
    pm_asoc_aplicar();
    return n;
}

int pm_invertir(int idx)
{
    if (idx < 0 || idx >= pm_n) return fallo("Entidad inexistente");
    pm_ent_t *e = &pm_ent[idx];
    if (!pm_ent_editable(e)) return fallo("La capa está bloqueada");
    switch (e->tipo) {
    case E_LINEA: { double a = e->p[0], b = e->p[1]; e->p[0] = e->p[2]; e->p[1] = e->p[3]; e->p[2] = a; e->p[3] = b; return 0; }
    case E_POLI: {
        int n = e->nv;
        pm_vert_t *t = aloca((size_t)n * sizeof(pm_vert_t));
        if (!t) return fallo("Sin memoria");
        for (int k = 0; k < n; k++) {
            int src = e->cerrada ? (n - k) % n : n - 1 - k;
            t[k].x = e->v[src].x; t[k].y = e->v[src].y;
            int bi = e->cerrada ? (n - k - 1) % n : n - k - 2;
            t[k].b = (bi >= 0 && (e->cerrada || k < n - 1)) ? -e->v[bi].b : 0;
        }
        memcpy(e->v, t, (size_t)n * sizeof(pm_vert_t));
        libera(t);
        return 0;
    }
    case E_SPLINE: case E_DIRECTRIZ: {
        for (int a = 0, b = e->nv - 1; a < b; a++, b--) { pm_vert_t t = e->v[a]; e->v[a] = e->v[b]; e->v[b] = t; }
        return 0;
    }
    case E_ARCO: case E_CIRCULO: case E_ELIPSE: return 0;           /* siempre antihorarios: no hay nada que cambiar */
    }
    return fallo("INVERTIR: líneas, polilíneas, splines y directrices");
}

/* ============================================================ dividir y graduar */

double pm_poli_area(const double *xs, const double *ys, int n)
{
    double a = 0;
    for (int i = 0; i < n; i++) { int j = (i + 1) % n; a += xs[i] * ys[j] - xs[j] * ys[i]; }
    return gm_abs(a) / 2;
}

double pm_ent_largo(int idx)
{
    if (idx < 0 || idx >= pm_n) return -1;
    const pm_ent_t *e = &pm_ent[idx];
    if (e->tipo == E_PUNTO || e->tipo == E_TEXTO || e->tipo == E_COTA || e->tipo == E_SOMBRA || e->tipo == E_XLINEA || e->tipo == E_INSERT) return -1;
    if (e->tipo == E_ARANDELA) return 2 * PM_PI * e->r;
    pm_pz_t pz[PM_VERT_MAX + 2];
    int n = pm_piezas(e, pz, PM_VERT_MAX + 2);
    double L = 0;
    for (int i = 0; i < n; i++) L += pz[i].arco ? pz[i].r * (pz[i].a1 - pz[i].a0) : gm_hypot(pz[i].x1 - pz[i].x0, pz[i].y1 - pz[i].y0);
    return L;
}

double pm_ent_area(int idx)
{
    if (idx < 0 || idx >= pm_n) return -1;
    const pm_ent_t *e = &pm_ent[idx];
    switch (e->tipo) {
    case E_CIRCULO: return PM_PI * e->r * e->r;
    case E_ARANDELA: return PM_PI * (e->r * e->r - e->a0 * e->a0);
    case E_ELIPSE: if (pm_el_barrido(e) >= 2 * PM_PI - 1e-9) { double a = gm_hypot(e->p[2], e->p[3]); return PM_PI * a * a * e->r; } return -1;
    case E_POLI: {
        if (!e->cerrada || e->nv < 3) return -1;
        double xs[PM_VERT_MAX + 2], ys[PM_VERT_MAX + 2], a = 0, seg = 0;
        for (int i = 0; i < e->nv; i++) { xs[i] = e->v[i].x; ys[i] = e->v[i].y; }
        for (int i = 0; i < e->nv; i++) { int j = (i + 1) % e->nv; a += xs[i] * ys[j] - xs[j] * ys[i]; }
        a /= 2;
        for (int i = 0; i < e->nv; i++) {
            double b = e->v[i].b;
            if (b == 0) continue;
            const pm_vert_t *p = &e->v[i], *q = &e->v[(i + 1) % e->nv];
            double d = gm_hypot(q->x - p->x, q->y - p->y), th = 4 * gm_atan(gm_abs(b)), r = d / (2 * gm_sin(th / 2));
            double s = r * r / 2 * (th - gm_sin(th));
            seg += b > 0 ? s : -s;
        }
        return gm_abs(a >= 0 ? a + seg : a - seg);
    }
    case E_SPLINE: case E_SOMBRA: {
        if (e->tipo == E_SPLINE && !e->cerrada) return -1;
        static double xs[800], ys[800];
        int n = pm_aplanar(e, xs, ys, 800);
        if (e->tipo == E_SPLINE) { n = pm_curva_puntos(e, xs, ys, PM_VERT_MAX + 1); n--; }
        return n >= 3 ? pm_poli_area(xs, ys, n) : -1;
    }
    }
    return -1;
}

/* Posición y tangente a una distancia «s» del inicio del recorrido. */
static bool recorrido(const pm_pz_t *pz, int np, double s, double *x, double *y, double *ang)
{
    for (int i = 0; i < np; i++) {
        double L = pz[i].arco ? pz[i].r * (pz[i].a1 - pz[i].a0) : gm_hypot(pz[i].x1 - pz[i].x0, pz[i].y1 - pz[i].y0);
        if (s <= L + 1e-9 || i == np - 1) {
            double t = L < 1e-12 ? 0 : s / L;
            if (t > 1) t = 1;
            pz_en(&pz[i], t, x, y);
            if (!pz[i].arco) *ang = pm_ang(pz[i].x1 - pz[i].x0, pz[i].y1 - pz[i].y0);
            else {
                double a = pz[i].inv ? pz[i].a1 - (pz[i].a1 - pz[i].a0) * t : pz[i].a0 + (pz[i].a1 - pz[i].a0) * t;
                *ang = pm_angnorm(a + (pz[i].inv ? -PM_PI / 2 : PM_PI / 2));
            }
            return true;
        }
        s -= L;
    }
    return false;
}

int pm_divide(int idx, int n, double largo, int bloque, bool alinear)
{
    if (idx < 0 || idx >= pm_n) return fallo("Entidad inexistente");
    const pm_ent_t *e = &pm_ent[idx];
    if (e->tipo == E_PUNTO || e->tipo == E_TEXTO || e->tipo == E_COTA || e->tipo == E_SOMBRA || e->tipo == E_XLINEA || e->tipo == E_INSERT)
        return fallo("Ese objeto no se puede dividir ni graduar");
    static pm_pz_t pz[PM_VERT_MAX + 2];
    pm_ent_t copia;
    pm_ent_clonar(&copia, e);
    int np = pm_piezas(&copia, pz, PM_VERT_MAX + 2);
    pm_ent_liberar(&copia);
    if (np < 1) return fallo("Objeto sin longitud");
    double L = 0;
    for (int i = 0; i < np; i++) L += pz[i].arco ? pz[i].r * (pz[i].a1 - pz[i].a0) : gm_hypot(pz[i].x1 - pz[i].x0, pz[i].y1 - pz[i].y0);
    if (L < PM_EPS) return fallo("Objeto sin longitud");
    bool cerrado = e->tipo == E_CIRCULO || (e->tipo == E_POLI && e->cerrada) || (e->tipo == E_SPLINE && e->cerrada) || (e->tipo == E_ELIPSE && pm_el_barrido(e) >= 2 * PM_PI - 1e-9);
    double paso;
    int primero, ultimo;
    if (n > 0) {
        if (n < 2 || n > 500) return fallo("El número de segmentos debe estar entre 2 y 500");
        paso = L / n; primero = cerrado ? 0 : 1; ultimo = n - 1;
    } else {
        if (largo <= PM_EPS) return fallo("La longitud del segmento debe ser positiva");
        paso = largo; primero = 0; ultimo = (int)gm_floor((L - 1e-9) / largo);
        if (ultimo > 2000) return fallo("Demasiados puntos");
    }
    int hechos = 0;
    for (int k = primero; k <= ultimo; k++) {
        double x, y, a;
        if (!recorrido(pz, np, k * paso, &x, &y, &a)) break;
        pm_ent_t p;
        if (bloque >= 0 && bloque < pm_nblq) {
            pm_ent_nueva(&p, E_INSERT);
            copia_texto(p.txt, pm_blq[bloque].nome, sizeof p.txt);
            p.p[0] = x; p.p[1] = y; p.r = 1; p.giro = alinear ? a : 0;
        } else { pm_ent_nueva(&p, E_PUNTO); p.p[0] = x; p.p[1] = y; }
        if (pm_anadir_actual(&p) < 0) return -1;
        hechos++;
        if (pm_n >= PM_ENT_MAX) break;
    }
    return hechos;
}

/* ============================================================ empalme de línea con arco o círculo */

typedef struct { bool linea; double ax, ay, bx, by; double cx, cy, r; } curv_t;

static bool curva_de(const pm_ent_t *e, curv_t *c)
{
    if (e->tipo == E_LINEA) { c->linea = true; c->ax = e->p[0]; c->ay = e->p[1]; c->bx = e->p[2]; c->by = e->p[3]; return gm_hypot(c->bx - c->ax, c->by - c->ay) > PM_EPS; }
    if (e->tipo == E_ARCO || e->tipo == E_CIRCULO) { c->linea = false; c->cx = e->p[0]; c->cy = e->p[1]; c->r = e->r; return true; }
    return false;
}

/* Candidatas al centro del empalme: intersecciones de las curvas desplazadas «r». */
static int centros(const curv_t *a, const curv_t *b, double r, double (*out)[2], int max)
{
    pm_pz_t pa[2], pb[2];
    int na = 0, nb = 0;
    for (int k = 0; k < 2; k++) {
        const curv_t *c = k ? b : a;
        pm_pz_t *pz = k ? pb : pa;
        int *nn = k ? &nb : &na;
        if (c->linea) {
            double dx = c->bx - c->ax, dy = c->by - c->ay, l = gm_hypot(dx, dy);
            for (int s = -1; s <= 1; s += 2) {
                memset(&pz[*nn], 0, sizeof pz[0]);
                double nx = -dy / l * r * s, ny = dx / l * r * s;
                pz[*nn].x0 = c->ax + nx; pz[*nn].y0 = c->ay + ny; pz[*nn].x1 = c->bx + nx; pz[*nn].y1 = c->by + ny;
                (*nn)++;
            }
        } else {
            double rs[2] = { c->r + r, gm_abs(c->r - r) };
            for (int q = 0; q < 2; q++) {
                if (rs[q] < 1e-9) continue;
                memset(&pz[*nn], 0, sizeof pz[0]);
                pz[*nn].arco = 1; pz[*nn].cx = c->cx; pz[*nn].cy = c->cy; pz[*nn].r = rs[q]; pz[*nn].a0 = 0; pz[*nn].a1 = 2 * PM_PI;
                (*nn)++;
            }
        }
    }
    int n = 0;
    for (int i = 0; i < na; i++)
        for (int j = 0; j < nb; j++) {
            double o[2][2];
            int k = pm_pz_inter(&pa[i], &pb[j], true, true, o, 2);
            for (int q = 0; q < k && n < max; q++) { out[n][0] = o[q][0]; out[n][1] = o[q][1]; n++; }
        }
    return n;
}

static void tangente_en(const curv_t *c, double fx, double fy, double *tx, double *ty)
{
    if (c->linea) {
        double dx = c->bx - c->ax, dy = c->by - c->ay, l2 = dx * dx + dy * dy, t = ((fx - c->ax) * dx + (fy - c->ay) * dy) / l2;
        *tx = c->ax + t * dx; *ty = c->ay + t * dy;
    } else {
        double d = gm_hypot(fx - c->cx, fy - c->cy);
        if (d < 1e-12) { *tx = c->cx + c->r; *ty = c->cy; return; }
        *tx = c->cx + (fx - c->cx) / d * c->r; *ty = c->cy + (fy - c->cy) / d * c->r;
    }
}

/* Recorta la entidad en el punto de tangencia dejando el lado donde se pinchó. */
static void recorta_hasta(pm_ent_t *e, double tx, double ty, double px, double py)
{
    if (e->tipo == E_LINEA) {
        double dx = e->p[2] - e->p[0], dy = e->p[3] - e->p[1], l2 = dx * dx + dy * dy;
        double tt = ((tx - e->p[0]) * dx + (ty - e->p[1]) * dy) / l2, pp = ((px - e->p[0]) * dx + (py - e->p[1]) * dy) / l2;
        double ax = e->p[0], ay = e->p[1], bx = e->p[2], by = e->p[3];
        if (pp < tt) { e->p[2] = tx; e->p[3] = ty; e->p[0] = ax; e->p[1] = ay; } else { e->p[0] = tx; e->p[1] = ty; e->p[2] = bx; e->p[3] = by; }
    } else if (e->tipo == E_ARCO) {
        double sw = pm_angnorm(e->a1 - e->a0);
        if (sw < 1e-12) sw = 2 * PM_PI;
        double uT = pm_angnorm(pm_ang(tx - e->p[0], ty - e->p[1]) - e->a0), up = pm_angnorm(pm_ang(px - e->p[0], py - e->p[1]) - e->a0);
        if (uT > sw) { if (uT - sw >= 2 * PM_PI - uT) uT -= 2 * PM_PI; }
        if (up > sw) up = (up - sw < 2 * PM_PI - up) ? sw : 0;
        double a0 = e->a0;
        if (up < uT) { e->a0 = pm_angnorm(a0); e->a1 = pm_angnorm(a0 + uT); }
        else { e->a0 = pm_angnorm(a0 + uT); e->a1 = pm_angnorm(a0 + sw); }
    }
}

int pm_empalme_gen(int i1, double p1x, double p1y, int i2, double p2x, double p2y, double r)
{
    if (i1 < 0 || i2 < 0 || i1 >= pm_n || i2 >= pm_n) return fallo("Entidad inexistente");
    if (i1 == i2) return fallo("Hay que elegir dos objetos distintos");
    if (r <= 0) return fallo("El radio debe ser positivo para empalmar líneas con arcos o círculos");
    pm_ent_t *a = &pm_ent[i1], *b = &pm_ent[i2];
    if (!pm_ent_editable(a) || !pm_ent_editable(b)) return fallo("La capa está bloqueada");
    curv_t ca, cb;
    if (!curva_de(a, &ca) || !curva_de(b, &cb)) return fallo("EMPALME: líneas, arcos y círculos");
    double cand[16][2];
    int nc = centros(&ca, &cb, r, cand, 16);
    int mejor = -1;
    double dm = 1e300, tx1 = 0, ty1 = 0, tx2 = 0, ty2 = 0;
    for (int i = 0; i < nc; i++) {
        double t1x, t1y, t2x, t2y;
        tangente_en(&ca, cand[i][0], cand[i][1], &t1x, &t1y);
        tangente_en(&cb, cand[i][0], cand[i][1], &t2x, &t2y);
        if (gm_hypot(t1x - t2x, t1y - t2y) < 1e-9) continue;
        double d = gm_hypot(t1x - p1x, t1y - p1y) + gm_hypot(t2x - p2x, t2y - p2y);
        if (d < dm) { dm = d; mejor = i; tx1 = t1x; ty1 = t1y; tx2 = t2x; ty2 = t2y; }
    }
    if (mejor < 0) return fallo("No hay empalme con ese radio entre esos objetos");
    double cx = cand[mejor][0], cy = cand[mejor][1];
    pm_ent_t arco;
    pm_ent_nueva(&arco, E_ARCO);
    double aa = pm_ang(tx1 - cx, ty1 - cy), bb = pm_ang(tx2 - cx, ty2 - cy), sw = pm_angnorm(bb - aa);
    arco.p[0] = cx; arco.p[1] = cy; arco.r = r;
    if (sw <= PM_PI) { arco.a0 = aa; arco.a1 = bb; } else { arco.a0 = bb; arco.a1 = aa; }
    arco.capa = a->capa; arco.color = a->color; arco.ltipo = a->ltipo;
    if (a->tipo != E_CIRCULO) recorta_hasta(a, tx1, ty1, p1x, p1y);       /* los círculos no se recortan */
    if (b->tipo != E_CIRCULO) recorta_hasta(b, tx2, ty2, p2x, p2y);
    pm_anadir(&arco);
    return 0;
}

/* ============================================================ orden de dibujo, selección rápida, aislar */

int pm_orden_dibujo(bool delante)
{
    int n = 0;
    for (int i = 0; i < pm_n; i++) if (pm_ent[i].sel) n++;
    if (!n || n == pm_n) return n;
    pm_ent_t *t = aloca((size_t)pm_n * sizeof(pm_ent_t));
    if (!t) return fallo("Sin memoria");
    int k = 0;
    for (int pasada = 0; pasada < 2; pasada++) {
        bool quiero_sel = delante ? pasada == 1 : pasada == 0;
        for (int i = 0; i < pm_n; i++) if ((pm_ent[i].sel != 0) == quiero_sel) t[k++] = pm_ent[i];
    }
    memcpy(pm_ent, t, (size_t)pm_n * sizeof(pm_ent_t));
    libera(t);
    return n;
}

int pm_selec_rapida(int tipo, int capa, int usar_color, int32_t color, bool anadir)
{
    int n = 0;
    if (!anadir) for (int i = 0; i < pm_n; i++) pm_ent[i].sel = 0;
    for (int i = 0; i < pm_n; i++) {
        const pm_ent_t *e = &pm_ent[i];
        if (!pm_ent_editable(e)) continue;
        if (tipo >= 0 && e->tipo != tipo) continue;
        if (capa >= 0 && e->capa != capa) continue;
        if (usar_color && (int32_t)pm_ent_color(e) != color) continue;
        pm_ent[i].sel = 1;
        n++;
    }
    return n;
}

static uint32_t aislado_mask;
static int aislado_activo;
int pm_aislar(bool aislar)
{
    if (!aislar) {
        if (!aislado_activo) return 0;
        for (int i = 0; i < pm_ncapa; i++) if (!pm_capa[i].congel) pm_capa[i].visible = (aislado_mask >> i) & 1 ? 1 : 0;
        aislado_activo = 0;
        return 1;
    }
    uint32_t usadas = 0;
    int n = 0;
    for (int i = 0; i < pm_n; i++) if (pm_ent[i].sel) usadas |= 1u << pm_ent[i].capa;
    if (!usadas) return fallo("Designa objetos para aislar sus capas");
    if (!aislado_activo) { aislado_mask = 0; for (int i = 0; i < pm_ncapa; i++) if (pm_capa[i].visible) aislado_mask |= 1u << i; }
    for (int i = 0; i < pm_ncapa; i++) {
        bool v = (usadas >> i) & 1;
        if (!v && pm_capa[i].visible) n++;
        pm_capa[i].visible = v ? 1 : 0;
        if (v) pm_capa[i].congel = 0;
    }
    aislado_activo = 1;
    return n;
}

/* ============================================================ plantillas de dibujo */

static void pl_linea(double a, double b, double c_, double d, int capa)
{
    pm_ent_t e;
    pm_ent_nueva(&e, E_LINEA);
    e.p[0] = a; e.p[1] = b; e.p[2] = c_; e.p[3] = d; e.capa = (uint8_t)capa;
    pm_anadir(&e);
}
static void pl_texto(double x, double y, double alt, const char *t, int capa)
{
    pm_ent_t e;
    pm_ent_nueva(&e, E_TEXTO);
    e.p[0] = x; e.p[1] = y; e.alt = alt; copia_texto(e.txt, t, sizeof e.txt); e.capa = (uint8_t)capa;
    pm_anadir(&e);
}

/* Hoja apaisada A4 (297 x 210) o A3 (420 x 297) en milímetros: marco, cajetín y las capas de uso corriente. */
void pm_plantilla(int papel)
{
    static const struct { const char *n; uint32_t col; uint8_t lt; } CAPAS[] = {
        { "Contorno", 0xFFFFFF, LT_CONT }, { "Ejes", 0xFF0000, LT_TRAZOPUNTO }, { "Ocultas", 0x00FFFF, LT_TRAZOS },
        { "Cotas", 0x00FF00, LT_CONT }, { "Texto", 0xFFFF00, LT_CONT }, { "Marco", 0xC0C0C0, LT_CONT },
    };
    double W = papel ? 420 : 297, H = papel ? 297 : 210;
    pm_limpiar();
    for (unsigned i = 0; i < sizeof CAPAS / sizeof CAPAS[0]; i++) {
        int k = pm_capa_nueva(CAPAS[i].n);
        if (k >= 0) { pm_capa[k].color = CAPAS[i].col; pm_capa[k].ltipo = CAPAS[i].lt; }
    }
    int marco = pm_capa_buscar("Marco"), txt = pm_capa_buscar("Texto");
    pm_capa_act = pm_capa_buscar("Contorno");
    pm_ent_t r;
    pm_ent_nueva(&r, E_POLI);
    pm_rect_poli(&r, 10, 10, W - 10, H - 10);
    r.capa = (uint8_t)marco;
    pm_anadir(&r);
    pm_ent_liberar(&r);
    double x0 = W - 10 - 180, y0 = 10, y1 = 40;            /* cajetín de 180 x 30 */
    pm_ent_nueva(&r, E_POLI);
    pm_rect_poli(&r, x0, y0, W - 10, y1);
    r.capa = (uint8_t)marco;
    pm_anadir(&r);
    pm_ent_liberar(&r);
    pl_linea(x0, 25, W - 10, 25, marco);
    pl_linea(x0 + 90, y0, x0 + 90, 25, marco);
    pl_linea(x0 + 130, y0, x0 + 130, 25, marco);
    pl_linea(x0 + 120, 25, x0 + 120, y1, marco);
    pl_texto(x0 + 2, 33, 2.0, "PROYECTO:", txt);
    pl_texto(x0 + 122, 33, 2.0, "FECHA:", txt);
    pl_texto(x0 + 2, 18, 2.0, "PLANO:", txt);
    pl_texto(x0 + 92, 18, 2.0, "ESCALA:", txt);
    pl_texto(x0 + 132, 18, 2.0, papel ? "HOJA A3" : "HOJA A4", txt);
    pl_texto(x0 + 2, 12, 2.0, "DIBUJADO:", txt);
    pm_cota_alt = 2.5; pm_cota_flecha = 2.5; pm_cota_dec = 1;
    pm_zoom_ext();
}
