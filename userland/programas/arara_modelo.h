// SPDX-License-Identifier: GPL-3.0-or-later
/* arara_modelo.h - el documento de Arara (D465): páginas, figuras, conectores, geometría de los
 * conectores, historial de deshacer y formato de texto `.arara` (JSON sencillo).
 *
 * Todo en enteros (la libsagui no usa coma flotante, D076). Las coordenadas del mundo van en
 * [-MUNDO_MAX, MUNDO_MAX] para que los productos de las comprobaciones de acierto no se desborden.
 * El texto del documento es Latin-1 (como el resto del sistema); el archivo `.arara` es UTF-8. */
#ifndef ARARA_MODELO_H
#define ARARA_MODELO_H

#define MUNDO_MAX 15000
#define MAX_FIG   300
#define MAX_CON   300
#define MAX_PAG   8
#define TXT_FIG   96
#define MAX_CAPA  8          /* capas por página (D539) */
#define MAX_GRU   32         /* grupos por página (D539) */
#define MAX_WP    6          /* puntos intermedios de un conector (D539, sobre todo importados de .drawio) */
#define ETQ_LONG  40         /* etiqueta de un conector */

/* ------------------------------------------------------------ tipos de figura */

enum {
    T_RECT, T_REDOND, T_ELIPSE, T_ROMBO, T_TRIANGULO, T_TEXTO,                        /* básicas */
    T_INICIO, T_PROCESO, T_DECISION, T_ES, T_DOCUMENTO, T_BD,                          /* diagrama de flujo */
    T_PC, T_SERVIDOR, T_ROUTER, T_NUBE, T_IMPRESORA,                                   /* red */
    T_PERSONA,                                                                         /* organigrama */
    T_GAL,                                                                             /* forma, icono o ilustración de la galería (D538) */
    T_N
};
enum { CAT_BASICAS, CAT_FLUJO, CAT_RED, CAT_ORGANI, CAT_N };

typedef struct {
    const char *clave;       /* nombre en el archivo .arara */
    const char *nombre;      /* nombre en la interfaz (se traduce con _()) */
    int cat, l, a;           /* paleta y tamaño por defecto (múltiplos de la rejilla de 16) */
    uint32_t relleno, linea; /* colores por defecto 0xAARRGGBB */
} tipo_info_t;

static const tipo_info_t TIPOS[T_N] = {
    { "rect",       N_("Rectángulo"),          CAT_BASICAS, 112,  64, 0xFFDCEBFA, 0xFF2F5F8F },
    { "redond",     N_("Rectángulo redondeado"), CAT_BASICAS, 112, 64, 0xFFE3F2E1, 0xFF3F7F3F },
    { "elipse",     N_("Elipse"),              CAT_BASICAS, 112,  64, 0xFFFDE8D0, 0xFFB5651D },
    { "rombo",      N_("Rombo"),               CAT_BASICAS, 112,  80, 0xFFFFF2B8, 0xFF9A7B00 },
    { "triangulo",  N_("Triángulo"),           CAT_BASICAS,  96,  80, 0xFFF3DDF3, 0xFF8A3F8A },
    { "texto",      N_("Texto"),               CAT_BASICAS, 112,  32, 0x00FFFFFF, 0x00000000 },
    { "inicio",     N_("Inicio / fin"),        CAT_FLUJO,   112,  48, 0xFFD5F0DD, 0xFF2E7D4B },
    { "proceso",    N_("Proceso"),             CAT_FLUJO,   112,  64, 0xFFDCEBFA, 0xFF2F5F8F },
    { "decision",   N_("Decisión"),            CAT_FLUJO,   128,  80, 0xFFFFF2B8, 0xFF9A7B00 },
    { "es",         N_("Entrada / salida"),    CAT_FLUJO,   128,  48, 0xFFE8E0F5, 0xFF5B3F9A },
    { "documento",  N_("Documento"),           CAT_FLUJO,   112,  64, 0xFFFFFFFF, 0xFF555555 },
    { "bd",         N_("Base de datos"),       CAT_FLUJO,    80,  96, 0xFFD6E4F0, 0xFF35566F },
    { "pc",         N_("PC"),                  CAT_RED,      80,  80, 0xFFC9D6E2, 0xFF3E4C59 },
    { "servidor",   N_("Servidor"),            CAT_RED,      80,  96, 0xFFC9D6E2, 0xFF3E4C59 },
    { "router",     N_("Router"),              CAT_RED,      96,  64, 0xFFBFD9F2, 0xFF2F5F8F },
    { "nube",       N_("Nube"),                CAT_RED,     112,  80, 0xFFE6F1FB, 0xFF5B8DB8 },
    { "impresora",  N_("Impresora"),           CAT_RED,      80,  80, 0xFFD9D9D9, 0xFF444444 },
    { "persona",    N_("Persona"),             CAT_ORGANI,  176,  64, 0xFFFFFFFF, 0xFF2F5F8F },
    { "gal",        N_("Galería"),             -1,          112,  80, 0xFFDCEBFA, 0xFF2F5F8F },
};
static const char *const CATEGORIAS[CAT_N] = { N_("Básicas"), N_("Diagrama de flujo"), N_("Red"), N_("Organigrama") };

static bool tipo_es_red(int t) { return t >= T_PC && t <= T_IMPRESORA; }

/* ------------------------------------------------------------ figuras, conectores y páginas */

typedef struct {
    int id, tipo, x, y, l, a, grosor;
    uint32_t relleno, linea;
    char texto[TXT_FIG];
    char gal[32];             /* T_GAL: identificador «biblioteca:elemento» de la galería (D538); el dibujo se rehace a cualquier tamaño */
    int capa;                 /* índice de capa (D539); 0 = la primera */
    int grupo;                /* id de grupo (D539); 0 = suelta */
    bool bloq;                /* figura bloqueada: no se elige ni se mueve (D539) */
    bool sel;                 /* no se guarda */
} fig_t;

enum { C_RECTO, C_ANGULO };
#define RUTA_MAX 24
typedef struct {
    int id, tipo;
    int de, pde, a, pa;        /* figura (id, 0 = suelto) y punto de conexión 0 N, 1 E, 2 S, 3 O */
    int x0, y0, x1, y1;        /* extremos sueltos */
    bool flecha_ini, flecha_fin;
    uint32_t linea;
    int grosor;
    char etq[ETQ_LONG];        /* etiqueta que acompaña a la línea (D539) */
    int etq_des;               /* desplazamiento de la etiqueta sobre el punto medio, en % del recorrido (-50..50) */
    int capa;                  /* capa del conector (D539) */
    int nwp, wp[MAX_WP][2];    /* puntos intermedios fijos (los trae .drawio); con ellos no se busca ruta */
    bool sel;
    /* caché de la ruta (no se guarda): la búsqueda de ruta solo se repite si cambia la geometría */
    uint32_t c_hash;
    int c_n, c_pts[RUTA_MAX][2];
} con_t;

typedef struct { char nombre[24]; bool vis, bloq; } capa_t;
typedef struct { int id; char nombre[24]; bool marco; uint32_t relleno, linea; } grupo_t;

typedef struct {
    char nombre[32];
    fig_t *fig; int nfig;
    con_t *con; int ncon;
    int sig_id;
    int vzoom, vox, voy;       /* vista de esa página */
    capa_t capa[MAX_CAPA]; int ncapa, capa_act;      /* capas (D539): la 0 va al fondo; capa_act recibe lo nuevo */
    grupo_t gru[MAX_GRU]; int ngru;                  /* grupos con estilo propio (D539) */
} pag_t;

static pag_t pag[MAX_PAG];
static int npag, cur;

static pag_t *P(void) { return &pag[cur]; }

static int iabs(int v) { return v < 0 ? -v : v; }
static int limitar(int v, int a, int b) { return v < a ? a : v > b ? b : v; }
static int mundo(int v) { return limitar(v, -MUNDO_MAX, MUNDO_MAX); }
static int fdivi(int a, int b) { int q = a / b; if ((a % b) < 0) q--; return q; }
static unsigned raiz_u(unsigned n)
{
    unsigned r = 0, b = 1u << 30;
    while (b > n) b >>= 2;
    while (b) {
        if (n >= r + b) { n -= r + b; r = (r >> 1) + b; } else r >>= 1;
        b >>= 2;
    }
    return r;
}

static bool pag_iniciar(pag_t *p, const char *nombre)
{
    memset(p, 0, sizeof *p);
    p->fig = aloca_zerado(sizeof(fig_t) * MAX_FIG);
    p->con = aloca_zerado(sizeof(con_t) * MAX_CON);
    if (!p->fig || !p->con) { libera(p->fig); libera(p->con); p->fig = NULL; p->con = NULL; return false; }
    copia_texto(p->nombre, nombre, sizeof p->nombre);
    p->sig_id = 1;
    p->vzoom = 1000; p->vox = 40; p->voy = 40;
    p->ncapa = 1; p->capa_act = 0;
    copia_texto(p->capa[0].nombre, _("Capa 1"), sizeof p->capa[0].nombre);
    p->capa[0].vis = true;
    return true;
}
static void pag_liberar(pag_t *p)
{
    libera(p->fig); libera(p->con);
    memset(p, 0, sizeof *p);
}
static void doc_vaciar(void)
{
    for (int i = 0; i < npag; i++) pag_liberar(&pag[i]);
    npag = 0; cur = 0;
}
static bool doc_nuevo(void)
{
    doc_vaciar();
    if (!pag_iniciar(&pag[0], _("Página 1"))) return false;
    npag = 1;
    return true;
}

static int fig_idx(const pag_t *p, int id)
{
    for (int i = 0; i < p->nfig; i++) if (p->fig[i].id == id) return i;
    return -1;
}
static int con_idx(const pag_t *p, int id)
{
    for (int i = 0; i < p->ncon; i++) if (p->con[i].id == id) return i;
    return -1;
}

/* Una figura nueva con los valores por defecto de su tipo, al frente. Devuelve su índice o -1. */
static int fig_nueva(pag_t *p, int tipo, int x, int y)
{
    if (p->nfig >= MAX_FIG) return -1;
    fig_t *f = &p->fig[p->nfig];
    memset(f, 0, sizeof *f);
    f->id = p->sig_id++;
    f->tipo = tipo; f->l = TIPOS[tipo].l; f->a = TIPOS[tipo].a;
    f->x = mundo(x); f->y = mundo(y);
    f->relleno = TIPOS[tipo].relleno; f->linea = TIPOS[tipo].linea; f->grosor = tipo == T_TEXTO ? 1 : 2;
    f->capa = p->capa_act;
    return p->nfig++;
}

/* Una figura de la galería (D538): tamaño con la proporción del elemento, colores por defecto de las formas. */
static int fig_nueva_gal(pag_t *p, const gal_item_t *it, int x, int y)
{
    int i = fig_nueva(p, T_GAL, x, y);
    if (i < 0) return -1;
    fig_t *f = &p->fig[i];
    int l, a;
    gal_ajustar(it, 112, 96, &l, &a);
    f->l = limitar((l + 4) / 8 * 8, 16, 4000); f->a = limitar((a + 4) / 8 * 8, 16, 4000);
    gal_id_texto(it, f->gal, sizeof f->gal);
    return i;
}

/* ------------------------------------------------------------ puntos de conexión y rutas */

/* Punto de conexión pt (0 N, 1 E, 2 S, 3 O) de una figura; dir = hacia dónde sale (0 arriba, 1 derecha, 2 abajo, 3 izquierda). */
static void fig_punto(const fig_t *f, int pt, int *x, int *y, int *dir)
{
    int cx = f->x + f->l / 2, cy = f->y + f->a / 2;
    int ia = tipo_es_red(f->tipo) ? f->a - 18 : f->a;     /* las figuras de red llevan su rótulo debajo */
    switch (pt & 3) {
    case 0: *x = cx; *y = f->y; break;
    case 1: *x = f->x + f->l; *y = tipo_es_red(f->tipo) ? f->y + ia / 2 : cy; if (f->tipo == T_TRIANGULO) *x = f->x + f->l * 3 / 4; break;
    case 2: *x = cx; *y = f->y + f->a; break;
    default: *x = f->x; *y = tipo_es_red(f->tipo) ? f->y + ia / 2 : cy; if (f->tipo == T_TRIANGULO) *x = f->x + f->l / 4; break;
    }
    if (dir) *dir = pt & 3;
}

static int dir_hacia(int dx, int dy)
{
    if (dx < 0 ? -dx > (dy < 0 ? -dy : dy) : dx > (dy < 0 ? -dy : dy)) return dx > 0 ? 1 : 3;
    return dy > 0 ? 2 : 0;
}

/* Extremos del conector: posición y dirección de salida de cada uno. */
static void con_extremos(const pag_t *p, const con_t *c, int *x0, int *y0, int *d0, int *x1, int *y1, int *d1)
{
    int i0 = c->de ? fig_idx(p, c->de) : -1, i1 = c->a ? fig_idx(p, c->a) : -1;
    if (i0 >= 0) fig_punto(&p->fig[i0], c->pde, x0, y0, d0); else { *x0 = c->x0; *y0 = c->y0; *d0 = -1; }
    if (i1 >= 0) fig_punto(&p->fig[i1], c->pa, x1, y1, d1); else { *x1 = c->x1; *y1 = c->y1; *d1 = -1; }
    if (*d0 < 0) *d0 = dir_hacia(*x1 - *x0, *y1 - *y0);
    if (*d1 < 0) *d1 = dir_hacia(*x0 - *x1, *y0 - *y1);
}

#define TOPE_RUTA 16       /* tramo mínimo que sale de una figura antes de girar */

static void dir_vec(int d, int *dx, int *dy)
{
    *dx = d == 1 ? 1 : d == 3 ? -1 : 0;
    *dy = d == 2 ? 1 : d == 0 ? -1 : 0;
}

/* Quita puntos repetidos y los que quedan en línea recta; devuelve el número de puntos. */
static int ruta_limpiar(int pts[][2], int n)
{
    int m = 1;
    for (int i = 1; i < n; i++) {
        if (pts[i][0] == pts[m - 1][0] && pts[i][1] == pts[m - 1][1]) continue;
        if (m >= 2) {
            int ux = pts[m - 1][0] - pts[m - 2][0], uy = pts[m - 1][1] - pts[m - 2][1], vx = pts[i][0] - pts[m - 1][0], vy = pts[i][1] - pts[m - 1][1];
            if ((ux == 0 && vx == 0 && (uy > 0) == (vy > 0)) || (uy == 0 && vy == 0 && (ux > 0) == (vx > 0))) { pts[m - 1][0] = pts[i][0]; pts[m - 1][1] = pts[i][1]; continue; }
        }
        pts[m][0] = pts[i][0]; pts[m][1] = pts[i][1]; m++;
    }
    return m < 2 ? (n < 2 ? n : 2) : m;
}


/* La ruta en ángulo recto «de manual» (hasta 6 puntos), sin mirar si pasa por encima de otras figuras. */
static int con_ruta_simple(const pag_t *p, const con_t *c, int pts[][2])
{
    int x0, y0, d0, x1, y1, d1;
    con_extremos(p, c, &x0, &y0, &d0, &x1, &y1, &d1);
    int n = 0;
    pts[n][0] = x0; pts[n][1] = y0; n++;
    if (c->tipo == C_RECTO) { pts[n][0] = x1; pts[n][1] = y1; n++; return n; }
    int ax, ay, bx, by, dx, dy;
    dir_vec(d0, &dx, &dy); ax = x0 + dx * TOPE_RUTA; ay = y0 + dy * TOPE_RUTA;
    dir_vec(d1, &dx, &dy); bx = x1 + dx * TOPE_RUTA; by = y1 + dy * TOPE_RUTA;
    bool h0 = d0 == 1 || d0 == 3, h1 = d1 == 1 || d1 == 3;
    /* si el destino queda por delante de la salida no hace falta el tramo corto */
    if (h0 && h1) {
        if ((d0 == 1 && x1 >= x0 + 2 * TOPE_RUTA && d1 == 3) || (d0 == 3 && x1 <= x0 - 2 * TOPE_RUTA && d1 == 1)) { ax = x0; bx = x1; }
        int mx = (ax + bx) / 2;
        if (ax == x0 && bx == x1) {
            pts[n][0] = mx; pts[n][1] = y0; n++;
            pts[n][0] = mx; pts[n][1] = y1; n++;
        } else {
            pts[n][0] = ax; pts[n][1] = ay; n++;
            pts[n][0] = mx; pts[n][1] = ay; n++;
            pts[n][0] = mx; pts[n][1] = by; n++;
            pts[n][0] = bx; pts[n][1] = by; n++;
        }
    } else if (!h0 && !h1) {
        if ((d0 == 2 && y1 >= y0 + 2 * TOPE_RUTA && d1 == 0) || (d0 == 0 && y1 <= y0 - 2 * TOPE_RUTA && d1 == 2)) { ay = y0; by = y1; }
        int my = (ay + by) / 2;
        if (ay == y0 && by == y1) {
            pts[n][0] = x0; pts[n][1] = my; n++;
            pts[n][0] = x1; pts[n][1] = my; n++;
        } else {
            pts[n][0] = ax; pts[n][1] = ay; n++;
            pts[n][0] = ax; pts[n][1] = my; n++;
            pts[n][0] = bx; pts[n][1] = my; n++;
            pts[n][0] = bx; pts[n][1] = by; n++;
        }
    } else if (h0) {                                /* sale en horizontal y entra en vertical: una esquina */
        bool ok = (d0 == 1 ? x1 > x0 : x1 < x0) && (d1 == 0 ? y0 < y1 : y0 > y1);
        if (ok) { pts[n][0] = x1; pts[n][1] = y0; n++; }
        else {
            pts[n][0] = ax; pts[n][1] = ay; n++;
            pts[n][0] = ax; pts[n][1] = by; n++;
            pts[n][0] = bx; pts[n][1] = by; n++;
        }
    } else {
        bool ok = (d0 == 2 ? y1 > y0 : y1 < y0) && (d1 == 3 ? x0 > x1 : x0 < x1);
        if (ok) { pts[n][0] = x0; pts[n][1] = y1; n++; }
        else {
            pts[n][0] = ax; pts[n][1] = ay; n++;
            pts[n][0] = bx; pts[n][1] = ay; n++;
            pts[n][0] = bx; pts[n][1] = by; n++;
        }
    }
    pts[n][0] = x1; pts[n][1] = y1; n++;
    return ruta_limpiar(pts, n);
}

/* ------------------------------------------------------------ capas y visibilidad (D539) */

static int capa_de(const pag_t *p, int k) { return k < 0 ? 0 : k >= p->ncapa ? p->ncapa - 1 : k; }
static bool fig_visible(const pag_t *p, const fig_t *f) { return p->capa[capa_de(p, f->capa)].vis; }
static bool con_visible(const pag_t *p, const con_t *c) { return p->capa[capa_de(p, c->capa)].vis; }
/* Una figura bloqueada (ella o su capa) no se elige ni se mueve. */
static bool fig_fija(const pag_t *p, const fig_t *f) { return f->bloq || p->capa[capa_de(p, f->capa)].bloq; }

/* ------------------------------------------------------------ búsqueda de ruta que esquiva las figuras (D539) */

typedef struct { int x0, y0, x1, y1; } caja_t;
#define OBS_MAX 320

static bool seg_dentro(int ax, int ay, int bx, int by, const caja_t *o)    /* ¿el tramo (horizontal o vertical) pisa el interior de la caja? */
{
    int xa = ax < bx ? ax : bx, xb = ax < bx ? bx : ax, ya = ay < by ? ay : by, yb = ay < by ? by : ay;
    return xb > o->x0 && xa < o->x1 && yb > o->y0 && ya < o->y1;
}
static bool punto_dentro(int x, int y, const caja_t *o) { return x > o->x0 && x < o->x1 && y > o->y0 && y < o->y1; }

/* Las cajas de las figuras visibles que sirven de obstáculo: no cuenta una que rodee a un extremo (un contenedor). */
static int obstaculos(const pag_t *p, int xa, int ya, int xb, int yb, caja_t *o)
{
    int n = 0;
    for (int i = 0; i < p->nfig && n < OBS_MAX; i++) {
        const fig_t *f = &p->fig[i];
        if (!fig_visible(p, f)) continue;
        caja_t c = { f->x, f->y, f->x + f->l, f->y + f->a };
        if (punto_dentro(xa, ya, &c) || punto_dentro(xb, yb, &c)) continue;
        o[n++] = c;
    }
    return n;
}

/* ¿Algún tramo pisa una figura o va pegado a su borde (a menos de 5)? */
static bool ruta_choca(const int pts[][2], int n, const caja_t *o, int no)
{
    for (int i = 0; i + 1 < n; i++)
        for (int k = 0; k < no; k++) {
            caja_t c = { o[k].x0 - 5, o[k].y0 - 5, o[k].x1 + 5, o[k].y1 + 5 };
            if (seg_dentro(pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1], &c)) return true;
        }
    return false;
}

static void ordenar_int(int *v, int n)
{
    for (int a = 1; a < n; a++) { int x = v[a], b = a - 1; while (b >= 0 && v[b] > x) { v[b + 1] = v[b]; b--; } v[b + 1] = x; }
}
/* Ordena, quita repetidos y añade el punto medio de los huecos anchos (para que la ruta pase por el centro de los pasillos). */
static int lineas_rejilla(int *v, int n, int *sal, int max)
{
    ordenar_int(v, n);
    int m = 0;
    for (int i = 0; i < n; i++) {
        if (m && v[i] == sal[m - 1]) continue;
        if (m && v[i] - sal[m - 1] >= 40) { if (m >= max - 1) return -1; sal[m] = (sal[m - 1] + v[i]) / 2; m++; }
        if (m >= max) return -1;
        sal[m++] = v[i];
    }
    return m;
}

#define TURN_COSTE 40
typedef struct { int f, s; } hnodo_t;

/* A* sobre la rejilla irregular que forman los bordes de las figuras (con margen): menos esquinas (cada giro cuesta), nunca por dentro de una figura.
 * Va de (ax, ay), que sale en la dirección d0, a (bx, by), a donde se llega yendo hacia (d1+2)%4. Devuelve los puntos (con las esquinas) o 0. */
static int ruta_buscar(int ax, int ay, int d0, int bx, int by, int d1, const caja_t *obs, int nobs, int margen, int wx0, int wy0, int wx1, int wy1, int pts[][2], int maxp)
{
    enum { CAP = 150, LIN = 230 };
    int rx[CAP + 4], ry[CAP + 4], xs[LIN], ys[LIN], nrx = 0, nry = 0;
    caja_t ib[OBS_MAX];
    int nib = 0;
    rx[nrx++] = ax; rx[nrx++] = bx; rx[nrx++] = wx0; rx[nrx++] = wx1;
    ry[nry++] = ay; ry[nry++] = by; ry[nry++] = wy0; ry[nry++] = wy1;
    for (int i = 0; i < nobs; i++) {
        caja_t c = { obs[i].x0 - margen, obs[i].y0 - margen, obs[i].x1 + margen, obs[i].y1 + margen };
        if (c.x1 < wx0 || c.x0 > wx1 || c.y1 < wy0 || c.y0 > wy1) continue;
        if (nrx + 2 > CAP || nry + 2 > CAP) return 0;
        ib[nib++] = c;
        rx[nrx++] = c.x0; rx[nrx++] = c.x1; ry[nry++] = c.y0; ry[nry++] = c.y1;
    }
    int nx = lineas_rejilla(rx, nrx, xs, LIN), ny = lineas_rejilla(ry, nry, ys, LIN);
    if (nx < 2 || ny < 2) return 0;
    int nn = nx * ny, ns = nn * 4;
    int *g = aloca(sizeof(int) * (size_t)ns * 2);
    hnodo_t *hp = aloca(sizeof(hnodo_t) * (size_t)(ns * 3 + 16));
    if (!g || !hp) { libera(g); libera(hp); return 0; }
    int *pr = g + ns;
    for (int i = 0; i < ns; i++) { g[i] = 0x7FFFFFFF; pr[i] = -1; }
    int ia = -1, ja = -1, ib_ = -1, jb = -1;
    for (int i = 0; i < nx; i++) { if (xs[i] == ax) ia = i; if (xs[i] == bx) ib_ = i; }
    for (int j = 0; j < ny; j++) { if (ys[j] == ay) ja = j; if (ys[j] == by) jb = j; }
    int res = 0;
    if (ia < 0 || ja < 0 || ib_ < 0 || jb < 0) goto fin;
    int want = (d1 + 2) & 3, nh = 0;
    int s0 = (ja * nx + ia) * 4 + (d0 & 3);
    g[s0] = 0;
    hp[nh].f = iabs(ax - bx) + iabs(ay - by); hp[nh].s = s0; nh++;
    int meta = -1;
    while (nh > 0) {
        hnodo_t top = hp[0];                                       /* sacar el mínimo */
        hp[0] = hp[--nh];
        for (int i = 0;;) {
            int l = 2 * i + 1, r = l + 1, m = i;
            if (l < nh && hp[l].f < hp[m].f) m = l;
            if (r < nh && hp[r].f < hp[m].f) m = r;
            if (m == i) break;
            hnodo_t t = hp[i]; hp[i] = hp[m]; hp[m] = t; i = m;
        }
        int s = top.s, nodo = s >> 2, dir = s & 3, ix = nodo % nx, iy = nodo / nx;
        int cx = xs[ix], cy = ys[iy];
        int h = iabs(cx - bx) + iabs(cy - by);
        if (top.f > g[s] + h) continue;                            /* entrada vieja */
        if (ix == ib_ && iy == jb && dir == want) { meta = s; break; }
        for (int nd = 0; nd < 5; nd++) {
            int ni = ix, nj = iy, nds = nd, coste;
            if (nd == 4) {                                         /* en el destino, girar hacia donde se entra */
                if (!(ix == ib_ && iy == jb) || dir == want) continue;
                nds = want; coste = TURN_COSTE;
            } else {
                if (nd == ((dir + 2) & 3)) continue;
                if (nd == 0) nj--; else if (nd == 1) ni++; else if (nd == 2) nj++; else ni--;
                if (ni < 0 || nj < 0 || ni >= nx || nj >= ny) continue;
                bool bl = false;
                for (int k = 0; k < nib && !bl; k++) if (seg_dentro(cx, cy, xs[ni], ys[nj], &ib[k])) bl = true;
                if (bl) continue;
                coste = iabs(xs[ni] - cx) + iabs(ys[nj] - cy) + (nd != dir ? TURN_COSTE : 0);
            }
            int t = (nj * nx + ni) * 4 + nds;
            int ng = g[s] + coste;
            if (ng < g[t] && nh < ns * 3 + 8) {
                g[t] = ng; pr[t] = s;
                int f = ng + iabs(xs[ni] - bx) + iabs(ys[nj] - by);
                int i = nh++;
                hp[i].f = f; hp[i].s = t;
                while (i > 0 && hp[(i - 1) / 2].f > hp[i].f) { hnodo_t tt = hp[i]; hp[i] = hp[(i - 1) / 2]; hp[(i - 1) / 2] = tt; i = (i - 1) / 2; }
            }
        }
    }
    if (meta >= 0) {
        int largo = 0;
        for (int s = meta; s >= 0; s = pr[s]) largo++;
        int *cam = aloca(sizeof(int) * (size_t)largo * 2);
        if (cam) {
            int k = largo;
            for (int s = meta; s >= 0; s = pr[s]) { k--; int nodo = s >> 2; cam[2 * k] = xs[nodo % nx]; cam[2 * k + 1] = ys[nodo / nx]; }
            int n = 0;
            for (int i = 0; i < largo && n < maxp; i++) { pts[n][0] = cam[2 * i]; pts[n][1] = cam[2 * i + 1]; n++; }
            libera(cam);
            n = ruta_limpiar(pts, n);
            res = n;
        }
    }
fin:
    libera(g); libera(hp);
    return res;
}

static uint32_t h_mez(uint32_t h, int v) { return (h ^ (uint32_t)v) * 16777619u; }

/* Ruta en ángulo recto que pasa por los puntos fijos que trae el conector (sin buscar nada). */
static int ruta_por_puntos(const con_t *c, int x0, int y0, int d0, int x1, int y1, int pts[][2])
{
    int n = 0;
    pts[n][0] = x0; pts[n][1] = y0; n++;
    bool horiz = d0 == 1 || d0 == 3;
    for (int k = 0; k <= c->nwp && n < RUTA_MAX - 2; k++) {
        int vx = k < c->nwp ? c->wp[k][0] : x1, vy = k < c->nwp ? c->wp[k][1] : y1;
        int ux = pts[n - 1][0], uy = pts[n - 1][1];
        if (c->tipo == C_ANGULO && ux != vx && uy != vy) {
            if (horiz) { pts[n][0] = vx; pts[n][1] = uy; } else { pts[n][0] = ux; pts[n][1] = vy; }
            n++;
        }
        if (ux != vx) horiz = true; else if (uy != vy) horiz = false;
        if (c->tipo == C_ANGULO && ux != vx && uy != vy) horiz = !horiz;
        pts[n][0] = vx; pts[n][1] = vy; n++;
    }
    return ruta_limpiar(pts, n);
}

/* La poligonal del conector (hasta RUTA_MAX puntos). Recto: dos puntos (o los fijos). En ángulo recto: tramos horizontales y verticales que esquivan las figuras. */
static int con_ruta(const pag_t *p, const con_t *c, int pts[][2])
{
    int x0, y0, d0, x1, y1, d1;
    con_extremos(p, c, &x0, &y0, &d0, &x1, &y1, &d1);
    uint32_t h = 2166136261u;
    h = h_mez(h, x0); h = h_mez(h, y0); h = h_mez(h, d0); h = h_mez(h, x1); h = h_mez(h, y1); h = h_mez(h, d1);
    h = h_mez(h, c->tipo); h = h_mez(h, c->nwp);
    for (int k = 0; k < c->nwp; k++) { h = h_mez(h, c->wp[k][0]); h = h_mez(h, c->wp[k][1]); }
    if (c->tipo == C_ANGULO && !c->nwp)
        for (int i = 0; i < p->nfig; i++) {
            const fig_t *f = &p->fig[i];
            if (!fig_visible(p, f)) continue;
            h = h_mez(h, f->x); h = h_mez(h, f->y); h = h_mez(h, f->l); h = h_mez(h, f->a);
        }
    con_t *cc = (con_t *)c;                          /* la caché no cambia lo que significa el conector */
    if (cc->c_hash == h && cc->c_n >= 2) {
        for (int i = 0; i < cc->c_n; i++) { pts[i][0] = cc->c_pts[i][0]; pts[i][1] = cc->c_pts[i][1]; }
        return cc->c_n;
    }
    int n;
    if (c->nwp) n = ruta_por_puntos(c, x0, y0, d0, x1, y1, pts);
    else {
        n = con_ruta_simple(p, c, pts);
        if (c->tipo == C_ANGULO) {
            caja_t obs[OBS_MAX];
            int no = obstaculos(p, x0, y0, x1, y1, obs);
            if (ruta_choca((const int (*)[2])pts, n, obs, no)) {
                int dx, dy, ax, ay, bx, by;
                dir_vec(d0, &dx, &dy); ax = x0 + dx * TOPE_RUTA; ay = y0 + dy * TOPE_RUTA;
                dir_vec(d1, &dx, &dy); bx = x1 + dx * TOPE_RUTA; by = y1 + dy * TOPE_RUTA;
                int mx0 = (ax < bx ? ax : bx) - 160, my0 = (ay < by ? ay : by) - 160, mx1 = (ax > bx ? ax : bx) + 160, my1 = (ay > by ? ay : by) + 160;
                int mid[RUTA_MAX][2];
                int m = 0;
                for (int pasada = 0; pasada < 4 && !m; pasada++) {
                    int mar = pasada < 2 ? 12 : 5;
                    int wx0 = mx0, wy0 = my0, wx1 = mx1, wy1 = my1;
                    if (pasada & 1) {                            /* segunda opción: el diagrama entero */
                        wx0 = wy0 = 0x7FFFFFFF; wx1 = wy1 = -0x7FFFFFFF;
                        for (int i = 0; i < no; i++) { if (obs[i].x0 < wx0) wx0 = obs[i].x0; if (obs[i].y0 < wy0) wy0 = obs[i].y0; if (obs[i].x1 > wx1) wx1 = obs[i].x1; if (obs[i].y1 > wy1) wy1 = obs[i].y1; }
                        wx0 = wx0 < ax ? wx0 : ax; wx0 = wx0 < bx ? wx0 : bx; wy0 = wy0 < ay ? wy0 : ay; wy0 = wy0 < by ? wy0 : by;
                        wx1 = wx1 > ax ? wx1 : ax; wx1 = wx1 > bx ? wx1 : bx; wy1 = wy1 > ay ? wy1 : ay; wy1 = wy1 > by ? wy1 : by;
                        wx0 -= 48; wy0 -= 48; wx1 += 48; wy1 += 48;
                    }
                    m = ruta_buscar(ax, ay, d0, bx, by, d1, obs, no, mar, wx0, wy0, wx1, wy1, mid, RUTA_MAX - 2);
                }
                if (m > 0) {
                    int k = 0;
                    pts[k][0] = x0; pts[k][1] = y0; k++;
                    for (int i = 0; i < m && k < RUTA_MAX - 1; i++) { pts[k][0] = mid[i][0]; pts[k][1] = mid[i][1]; k++; }
                    pts[k][0] = x1; pts[k][1] = y1; k++;
                    n = ruta_limpiar(pts, k);
                }
            }
        }
    }
    cc->c_hash = h; cc->c_n = n;
    for (int i = 0; i < n && i < RUTA_MAX; i++) { cc->c_pts[i][0] = pts[i][0]; cc->c_pts[i][1] = pts[i][1]; }
    return n;
}

/* Punto de la poligonal a «pct» % de su longitud (para la etiqueta). */
static void ruta_en(const int pts[][2], int n, int pct, int *x, int *y)
{
    int tot = 0;
    for (int i = 0; i + 1 < n; i++) tot += iabs(pts[i + 1][0] - pts[i][0]) + iabs(pts[i + 1][1] - pts[i][1]);
    if (tot == 0) { *x = pts[0][0]; *y = pts[0][1]; return; }
    int meta = (int)((long long)tot * limitar(pct, 0, 100) / 100);
    for (int i = 0; i + 1 < n; i++) {
        int sl = iabs(pts[i + 1][0] - pts[i][0]) + iabs(pts[i + 1][1] - pts[i][1]);
        if (meta <= sl || i + 2 == n) {
            int t = sl ? meta * 1000 / sl : 0;
            *x = pts[i][0] + (pts[i + 1][0] - pts[i][0]) * t / 1000;
            *y = pts[i][1] + (pts[i + 1][1] - pts[i][1]) * t / 1000;
            return;
        }
        meta -= sl;
    }
}

/* Saltos (puentes): donde un tramo horizontal de este conector cruza un tramo vertical de otro, la línea salta en un arco de radio SALTO_R.
 * Escribe la poligonal con los arcos en xy y devuelve su número de puntos; *saltos cuenta los cruces. */
#define SALTO_R 5
#define SALTOS_MAX 24
#define POLI_MAX (RUTA_MAX + SALTOS_MAX * 7 + 8)
static int con_con_saltos(const pag_t *p, const con_t *c, int *xy, int *saltos)
{
    int pts[RUTA_MAX][2];
    int n = con_ruta(p, c, pts), m = 0, ns = 0;
    xy[0] = pts[0][0]; xy[1] = pts[0][1]; m = 1;
    for (int i = 0; i + 1 < n; i++) {
        int ax = pts[i][0], ay = pts[i][1], bx = pts[i + 1][0], by = pts[i + 1][1];
        if (ay == by && ax != bx) {                                           /* tramo horizontal: busca los cruces */
            int cr[SALTOS_MAX], nc = 0, sg = bx > ax ? 1 : -1, lo = ax < bx ? ax : bx, hi = ax < bx ? bx : ax;
            for (int j = 0; j < p->ncon && nc < SALTOS_MAX; j++) {
                const con_t *o = &p->con[j];
                if (o == c || !con_visible(p, o)) continue;
                int q[RUTA_MAX][2];
                int nq = con_ruta(p, o, q);
                for (int k = 0; k + 1 < nq && nc < SALTOS_MAX; k++) {
                    if (q[k][0] != q[k + 1][0]) continue;
                    int vx = q[k][0], ya = q[k][1] < q[k + 1][1] ? q[k][1] : q[k + 1][1], yb = q[k][1] < q[k + 1][1] ? q[k + 1][1] : q[k][1];
                    if (vx - SALTO_R - 1 <= lo || vx + SALTO_R + 1 >= hi || ay <= ya + 1 || ay >= yb - 1) continue;
                    cr[nc++] = vx;
                }
            }
            for (int a = 1; a < nc; a++) { int v = cr[a], b = a - 1; while (b >= 0 && (sg > 0 ? cr[b] > v : cr[b] < v)) { cr[b + 1] = cr[b]; b--; } cr[b + 1] = v; }
            int ult = ax - sg * 100000;
            for (int k = 0; k < nc && m + 8 < POLI_MAX; k++) {
                if (iabs(cr[k] - ult) < 2 * SALTO_R + 2) continue;               /* dos cruces pegados: uno solo */
                ult = cr[k];
                xy[2 * m] = cr[k] - sg * SALTO_R; xy[2 * m + 1] = ay; m++;
                for (int q = 1; q < 6; q++) {                                   /* semicírculo hacia arriba */
                    int gr = 180 - 180 * q / 6;
                    xy[2 * m] = cr[k] + sg * SALTO_R * edvista_seno(gr + 90) / 1000;
                    xy[2 * m + 1] = ay - SALTO_R * edvista_seno(gr) / 1000;
                    m++;
                }
                xy[2 * m] = cr[k] + sg * SALTO_R; xy[2 * m + 1] = ay; m++;
                ns++;
            }
        }
        xy[2 * m] = bx; xy[2 * m + 1] = by; m++;
    }
    if (saltos) *saltos = ns;
    return m;
}

/* Punta de flecha en el extremo (px, py) de un tramo que viene de (qx, qy): triángulo de tres puntos. */
static void flecha_puntos(int qx, int qy, int px, int py, int grosor, int *xy)
{
    int dx = px - qx, dy = py - qy;
    unsigned l2 = (unsigned)(dx * dx) + (unsigned)(dy * dy);
    int len = (int)raiz_u(l2);
    if (len < 1) len = 1;
    int lg = 9 + grosor * 2, an = 4 + grosor;
    int ux = dx * 1000 / len, uy = dy * 1000 / len;          /* unitario x1000 */
    int bx = px - ux * lg / 1000, by = py - uy * lg / 1000;
    xy[0] = px; xy[1] = py;
    xy[2] = bx - uy * an / 1000; xy[3] = by + ux * an / 1000;
    xy[4] = bx + uy * an / 1000; xy[5] = by - ux * an / 1000;
}

/* ------------------------------------------------------------ aciertos */

static bool fig_acierta(const fig_t *f, int wx, int wy)
{
    if (wx < f->x || wy < f->y || wx > f->x + f->l || wy > f->y + f->a) return false;
    int rx = f->l / 2, ry = f->a / 2;
    if (rx < 1) rx = 1;
    if (ry < 1) ry = 1;
    int dx = wx - (f->x + rx), dy = wy - (f->y + ry);
    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    switch (f->tipo) {
    case T_ELIPSE: {
        int u = dx * 1000 / rx, v = dy * 1000 / ry;
        return u * u + v * v <= 1000000;
    }
    case T_ROMBO: case T_DECISION: return dx * ry + dy * rx <= rx * ry;
    case T_TRIANGULO: return dx * f->a <= rx * (wy - f->y);
    default: return true;
    }
}

/* Distancia mínima (en unidades del mundo) del punto a un segmento, o -1 si supera tope. */
static bool segmento_cerca(int x0, int y0, int x1, int y1, int px, int py, int tope)
{
    int dx = x1 - x0, dy = y1 - y0;
    int cx = px - x0, cy = py - y0;
    if (dx == 0 && dy == 0) { unsigned d2 = (unsigned)(cx * cx) + (unsigned)(cy * cy); return d2 <= (unsigned)(tope * tope); }
    unsigned len = raiz_u((unsigned)(dx * dx) + (unsigned)(dy * dy));
    if (len < 1) len = 1;
    int dot = cx * dx + cy * dy;
    if (dot < -(int)(tope * len) || dot > (int)(len * len) + (int)(tope * len)) return false;
    int cruz = cx * dy - cy * dx;
    if (cruz < 0) cruz = -cruz;
    return cruz <= (int)(tope * len);
}

static bool con_acierta(const pag_t *p, const con_t *c, int wx, int wy, int tope)
{
    int pts[RUTA_MAX][2];
    int n = con_ruta(p, c, pts);
    for (int i = 0; i + 1 < n; i++) if (segmento_cerca(pts[i][0], pts[i][1], pts[i + 1][0], pts[i + 1][1], wx, wy, tope)) return true;
    return false;
}

/* ------------------------------------------------------------ texto de las figuras: líneas que caben en cpl letras */

#define LIN_MAX 12
#define LIN_LONG 96
static int texto_lineas(const char *t, int cpl, char lin[][LIN_LONG])
{
    int n = 0;
    if (cpl < 1) cpl = 1;
    if (cpl > LIN_LONG - 1) cpl = LIN_LONG - 1;
    while (*t && n < LIN_MAX) {
        const char *fin = t;
        while (*fin && *fin != '\n') fin++;
        const char *q = t;
        if (fin == t) { lin[n][0] = 0; n++; }
        while (q < fin && n < LIN_MAX) {
            int resto = (int)(fin - q);
            int cuanto = resto <= cpl ? resto : cpl;
            if (resto > cpl) {                      /* corta en el último espacio que quepa */
                int e = -1;
                for (int k = cuanto; k > 0; k--) if (q[k] == ' ') { e = k; break; }
                if (e > 0) cuanto = e;
            }
            int cp = cuanto;
            bool guion = false;
            if (resto > cpl && cuanto == cpl && cpl >= 3 && q[cpl] != ' ') {      /* una palabra que sola no cabe: se parte con guion */
                guion = true; cp = cuanto = cpl - 1;
            }
            memcpy(lin[n], q, (size_t)cp);
            if (guion) { lin[n][cp] = '-'; lin[n][cp + 1] = 0; } else lin[n][cp] = 0;
            n++;
            q += cuanto;
            while (q < fin && *q == ' ' && resto > cpl) q++;
        }
        t = *fin ? fin + 1 : fin;
    }
    return n;
}

/* Caja de texto de cada tipo de figura: porcentaje del ancho y del alto que usa y lo que resta (igual que dib_fig). */
static void tipo_zona_texto(int tipo, int *kw, int *dw, int *kh, int *dh)
{
    *kw = 100; *dw = 8; *kh = 100; *dh = 4;
    switch (tipo) {
    case T_ELIPSE: *kw = 75; *dw = 0; *kh = 75; *dh = 0; break;
    case T_ROMBO: case T_DECISION: *kw = 50; *dw = 0; *kh = 50; *dh = 0; break;
    case T_TRIANGULO: *kw = 50; *dw = 0; *kh = 50; *dh = 2; break;
    case T_INICIO: *kw = 100; *dw = 8 + 24; break;
    case T_ES: *kw = 60; *dw = 0; break;
    case T_PERSONA: *dw = 52 + 4; *dh = 8; break;
    case T_DOCUMENTO: *kh = 80; break;
    case T_BD: *kh = 50; *dh = 2; break;
    case T_PC: case T_SERVIDOR: case T_ROUTER: case T_NUBE: case T_IMPRESORA: *dw = 0; *kh = 0; *dh = 18; break;
    default: break;
    }
}

/* Agranda la figura (nunca la encoge) para que su texto quepa sin partir palabras: ancho para la palabra más larga y alto para las líneas. */
static void fig_ajustar_texto(fig_t *f)
{
    if (!f->texto[0] || f->tipo == T_GAL) return;
    int kw, dw, kh, dh, larga = 0, cur = 0;
    tipo_zona_texto(f->tipo, &kw, &dw, &kh, &dh);
    for (const char *p = f->texto;; p++) {
        if (*p == ' ' || *p == '\n' || !*p) { if (cur > larga) larga = cur; cur = 0; if (!*p) break; } else cur++;
    }
    int util = f->l * kw / 100 - dw, nec = larga * 8;
    if (util < nec) f->l = limitar((nec + dw) * 100 / kw + 1, f->l, 4000);
    char lin[12][96];
    int nl = texto_lineas(f->texto, (f->l * kw / 100 - dw) / 8, lin);
    if (tipo_es_red(f->tipo)) { if (nl > 1) f->a = limitar(f->a + (nl - 1) * 16, f->a, 4000); return; }
    int alto = nl * 16;
    int utila = f->a * kh / 100 - dh;
    if (utila < alto) f->a = limitar((alto + dh) * 100 / kh + 1, f->a, 4000);
}

/* ------------------------------------------------------------ búfer de texto y JSON: los de la libsagui (json_mini, D537) */

#include "json_mini.h"
typedef jbuf_t buf_t;
#define buf_c jbuf_c
#define buf_s jbuf_s
#define buf_f jbuf_f
#define buf_cadena jbuf_cadena           /* Latin-1 -> UTF-8 con las escapadas de JSON (true) o XML (false) */

/* ------------------------------------------------------------ formato .arara (JSON) */

static void json_color(buf_t *b, uint32_t c)
{
    if ((c >> 24) == 0xFF) buf_f(b, "\"#%06x\"", c & 0xFFFFFF);
    else buf_f(b, "\"#%08x\"", c);
}

/* ¿El documento usa algo que el formato 1 no tiene (capas, grupos, bloqueos, etiquetas, puntos de conector)? Entonces se guarda con «arara»: 2. */
static bool arara_usa_v2(void)
{
    for (int k = 0; k < npag; k++) {
        const pag_t *p = &pag[k];
        if (p->ncapa > 1 || !p->capa[0].vis || p->capa[0].bloq || p->ngru) return true;
        for (int i = 0; i < p->nfig; i++) if (p->fig[i].capa || p->fig[i].grupo || p->fig[i].bloq) return true;
        for (int i = 0; i < p->ncon; i++) if (p->con[i].etq[0] || p->con[i].nwp || p->con[i].capa || p->con[i].etq_des) return true;
    }
    return false;
}

/* Escribe el documento: formato 1 si no usa nada nuevo (los archivos de antes salen idénticos), formato 2 si usa capas, grupos, etc. */
static void arara_serializar(buf_t *b)
{
    bool v2 = arara_usa_v2();
    buf_f(b, "{\n  \"arara\": %d,\n  \"paginas\": [\n", v2 ? 2 : 1);
    for (int k = 0; k < npag; k++) {
        const pag_t *p = &pag[k];
        buf_s(b, "    {\n      \"nombre\": \""); buf_cadena(b, p->nombre, true);
        if (v2) {
            buf_s(b, "\",\n      \"capas\": [");
            for (int i = 0; i < p->ncapa; i++) {
                buf_s(b, i ? ", " : ""); buf_s(b, "{ \"nombre\": \""); buf_cadena(b, p->capa[i].nombre, true);
                buf_f(b, "\", \"visible\": %s, \"bloqueada\": %s }", p->capa[i].vis ? "true" : "false", p->capa[i].bloq ? "true" : "false");
            }
            buf_f(b, "],\n      \"capa_activa\": %d,\n      \"grupos\": [", p->capa_act);
            for (int i = 0; i < p->ngru; i++) {
                buf_f(b, "%s{ \"id\": %d, \"nombre\": \"", i ? ", " : "", p->gru[i].id); buf_cadena(b, p->gru[i].nombre, true);
                buf_f(b, "\", \"marco\": %s, \"relleno\": ", p->gru[i].marco ? "true" : "false");
                json_color(b, p->gru[i].relleno); buf_s(b, ", \"linea\": "); json_color(b, p->gru[i].linea); buf_s(b, " }");
            }
            buf_s(b, "]");
        }
        buf_s(b, v2 ? ",\n      \"figuras\": [\n" : "\",\n      \"figuras\": [\n");
        for (int i = 0; i < p->nfig; i++) {
            const fig_t *f = &p->fig[i];
            buf_f(b, "        { \"id\": %d, \"tipo\": \"%s\", \"x\": %d, \"y\": %d, \"l\": %d, \"a\": %d, \"relleno\": ", f->id, TIPOS[f->tipo].clave, f->x, f->y, f->l, f->a);
            json_color(b, f->relleno);
            buf_s(b, ", \"linea\": "); json_color(b, f->linea);
            buf_f(b, ", \"grosor\": %d, \"texto\": \"", f->grosor);
            buf_cadena(b, f->texto, true);
            if (f->tipo == T_GAL) { buf_s(b, "\", \"galeria\": \""); buf_cadena(b, f->gal, true); }
            buf_s(b, "\"");
            if (v2) {
                if (f->capa) buf_f(b, ", \"capa\": %d", f->capa);
                if (f->grupo) buf_f(b, ", \"grupo\": %d", f->grupo);
                if (f->bloq) buf_s(b, ", \"bloqueada\": true");
            }
            buf_s(b, i + 1 < p->nfig ? " },\n" : " }\n");
        }
        buf_s(b, "      ],\n      \"conectores\": [\n");
        for (int i = 0; i < p->ncon; i++) {
            const con_t *c = &p->con[i];
            buf_f(b, "        { \"id\": %d, \"tipo\": \"%s\"", c->id, c->tipo == C_ANGULO ? "angulo" : "recto");
            if (c->de) buf_f(b, ", \"de\": %d, \"pto_de\": %d", c->de, c->pde); else buf_f(b, ", \"x0\": %d, \"y0\": %d", c->x0, c->y0);
            if (c->a) buf_f(b, ", \"a\": %d, \"pto_a\": %d", c->a, c->pa); else buf_f(b, ", \"x1\": %d, \"y1\": %d", c->x1, c->y1);
            buf_f(b, ", \"flecha_ini\": %s, \"flecha_fin\": %s, \"linea\": ", c->flecha_ini ? "true" : "false", c->flecha_fin ? "true" : "false");
            json_color(b, c->linea);
            buf_f(b, ", \"grosor\": %d", c->grosor);
            if (v2) {
                if (c->etq[0]) { buf_s(b, ", \"etiqueta\": \""); buf_cadena(b, c->etq, true); buf_s(b, "\""); }
                if (c->etq_des) buf_f(b, ", \"etq_des\": %d", c->etq_des);
                if (c->capa) buf_f(b, ", \"capa\": %d", c->capa);
                if (c->nwp) {
                    buf_s(b, ", \"puntos\": [");
                    for (int q = 0; q < c->nwp; q++) buf_f(b, "%s[%d, %d]", q ? ", " : "", c->wp[q][0], c->wp[q][1]);
                    buf_s(b, "]");
                }
            }
            buf_f(b, " }%s\n", i + 1 < p->ncon ? "," : "");
        }
        buf_f(b, "      ]\n    }%s\n", k + 1 < npag ? "," : "");
    }
    buf_s(b, "  ]\n}\n");
}

/* --- lector: el de json_mini (mismo formato de siempre) --- */
#define json_t jm_t
#define J_ARR JM_ARR
#define j_buscar jm_buscar
#define j_int jm_int
#define j_cad jm_cad
#define j_color jm_color
#define j_hijo jm_hijo
#define j_sig jm_sig
static int j_hex(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }
static int tipo_por_clave(const char *c)
{
    for (int i = 0; i < T_N; i++) if (compara_texto(TIPOS[i].clave, c) == 0) return i;
    return -1;
}

/* Carga un documento desde texto. 0 = bien; en caso de error el documento anterior queda como estaba. */
static int arara_cargar(const char *texto)
{
    json_t j;
    bool ok = jm_leer(&j, texto);
    int raiz = ok ? j.raiz : -1;
    int rc = 0;
    int pags = ok ? j_buscar(&j, raiz, "paginas") : -1;
    if (!ok || pags < 0 || jm_tipo(&j, pags) != J_ARR || (j_int(&j, raiz, "arara", 0) < 1 || j_int(&j, raiz, "arara", 0) > 2)) rc = -1;
    pag_t nuevo[MAX_PAG];
    int nn = 0;
    if (rc == 0) {
        for (int h = j_hijo(&j, pags); h >= 0 && nn < MAX_PAG; h = j_sig(&j, h)) {
            if (!pag_iniciar(&nuevo[nn], j_cad(&j, h, "nombre", "Página"))) { rc = -2; break; }
            pag_t *p = &nuevo[nn++];
            int figs = j_buscar(&j, h, "figuras"), cons = j_buscar(&j, h, "conectores");
            int caps = j_buscar(&j, h, "capas"), grus = j_buscar(&j, h, "grupos");
            if (caps >= 0 && jm_tipo(&j, caps) == J_ARR && j_hijo(&j, caps) >= 0) {          /* formato 2: capas y grupos */
                p->ncapa = 0;
                for (int q = j_hijo(&j, caps); q >= 0 && p->ncapa < MAX_CAPA; q = j_sig(&j, q)) {
                    capa_t *cp = &p->capa[p->ncapa++];
                    copia_texto(cp->nombre, j_cad(&j, q, "nombre", "Capa"), sizeof cp->nombre);
                    cp->vis = j_int(&j, q, "visible", 1) != 0; cp->bloq = j_int(&j, q, "bloqueada", 0) != 0;
                }
                p->capa_act = limitar(j_int(&j, h, "capa_activa", 0), 0, p->ncapa - 1);
            }
            for (int q = grus >= 0 ? j_hijo(&j, grus) : -1; q >= 0 && p->ngru < MAX_GRU; q = j_sig(&j, q)) {
                grupo_t *g = &p->gru[p->ngru++];
                memset(g, 0, sizeof *g);
                g->id = j_int(&j, q, "id", p->ngru);
                copia_texto(g->nombre, j_cad(&j, q, "nombre", ""), sizeof g->nombre);
                g->marco = j_int(&j, q, "marco", 0) != 0;
                g->relleno = j_color(&j, q, "relleno", 0x30DCEBFA); g->linea = j_color(&j, q, "linea", 0xFF2F5F8F);
            }
            for (int q = figs >= 0 ? j_hijo(&j, figs) : -1; q >= 0 && p->nfig < MAX_FIG; q = j_sig(&j, q)) {
                int t = tipo_por_clave(j_cad(&j, q, "tipo", ""));
                if (t < 0) continue;
                fig_t *f = &p->fig[p->nfig++];
                memset(f, 0, sizeof *f);
                f->id = j_int(&j, q, "id", p->sig_id);
                f->tipo = t;
                f->x = mundo(j_int(&j, q, "x", 0)); f->y = mundo(j_int(&j, q, "y", 0));
                f->l = limitar(j_int(&j, q, "l", TIPOS[t].l), 8, 4000); f->a = limitar(j_int(&j, q, "a", TIPOS[t].a), 8, 4000);
                f->relleno = j_color(&j, q, "relleno", TIPOS[t].relleno);
                f->linea = j_color(&j, q, "linea", TIPOS[t].linea);
                f->grosor = limitar(j_int(&j, q, "grosor", 2), 1, 12);
                copia_texto(f->texto, j_cad(&j, q, "texto", ""), sizeof f->texto);
                f->capa = limitar(j_int(&j, q, "capa", 0), 0, p->ncapa - 1);
                f->grupo = j_int(&j, q, "grupo", 0);
                f->bloq = j_int(&j, q, "bloqueada", 0) != 0;
                if (t == T_GAL) {
                    copia_texto(f->gal, j_cad(&j, q, "galeria", ""), sizeof f->gal);
                    if (!f->gal[0]) { p->nfig--; continue; }
                }
                if (f->id >= p->sig_id) p->sig_id = f->id + 1;
            }
            for (int q = j_hijo(&j, cons); q >= 0 && p->ncon < MAX_CON; q = j_sig(&j, q)) {
                con_t *c = &p->con[p->ncon++];
                memset(c, 0, sizeof *c);
                c->id = j_int(&j, q, "id", p->sig_id);
                c->tipo = compara_texto(j_cad(&j, q, "tipo", "recto"), "angulo") == 0 ? C_ANGULO : C_RECTO;
                c->de = j_int(&j, q, "de", 0); c->pde = j_int(&j, q, "pto_de", 0) & 3;
                c->a = j_int(&j, q, "a", 0); c->pa = j_int(&j, q, "pto_a", 0) & 3;
                if (c->de && fig_idx(p, c->de) < 0) c->de = 0;
                if (c->a && fig_idx(p, c->a) < 0) c->a = 0;
                c->x0 = mundo(j_int(&j, q, "x0", 0)); c->y0 = mundo(j_int(&j, q, "y0", 0));
                c->x1 = mundo(j_int(&j, q, "x1", 0)); c->y1 = mundo(j_int(&j, q, "y1", 0));
                c->flecha_ini = j_int(&j, q, "flecha_ini", 0) != 0; c->flecha_fin = j_int(&j, q, "flecha_fin", 0) != 0;
                c->linea = j_color(&j, q, "linea", 0xFF2F4F6F);
                c->grosor = limitar(j_int(&j, q, "grosor", 2), 1, 12);
                copia_texto(c->etq, j_cad(&j, q, "etiqueta", ""), sizeof c->etq);
                c->etq_des = limitar(j_int(&j, q, "etq_des", 0), -50, 50);
                c->capa = limitar(j_int(&j, q, "capa", 0), 0, p->ncapa - 1);
                int pun = j_buscar(&j, q, "puntos");
                for (int w = pun >= 0 ? j.n[pun].hijo : -1; w >= 0 && c->nwp < MAX_WP; w = j.n[w].sig) {
                    int u = j.n[w].hijo, v = u >= 0 ? j.n[u].sig : -1;
                    if (u >= 0 && v >= 0) { c->wp[c->nwp][0] = mundo(j.n[u].v); c->wp[c->nwp][1] = mundo(j.n[v].v); c->nwp++; }
                }
                if (c->id >= p->sig_id) p->sig_id = c->id + 1;
            }
        }
        if (nn == 0) rc = -1;
        for (int k = 0; k < nn && rc == 0; k++)                      /* un grupo que no existe o con una sola figura se deshace */
            for (int i = 0; i < nuevo[k].nfig; i++) {
                fig_t *f = &nuevo[k].fig[i];
                bool hay = false;
                for (int g = 0; g < nuevo[k].ngru; g++) if (nuevo[k].gru[g].id == f->grupo) hay = true;
                if (!hay) f->grupo = 0;
            }
    }
    jm_liberar(&j);
    if (rc != 0) { for (int i = 0; i < nn; i++) pag_liberar(&nuevo[i]); return rc; }
    doc_vaciar();
    for (int i = 0; i < nn; i++) pag[i] = nuevo[i];
    npag = nn; cur = 0;
    return 0;
}

/* ------------------------------------------------------------ historial: copias del documento */

typedef struct snap {
    int ref, npag, cur;
    struct { char nombre[32]; int nfig, ncon, sig_id; fig_t *fig; con_t *con; capa_t capa[MAX_CAPA]; int ncapa, capa_act; grupo_t gru[MAX_GRU]; int ngru; } p[MAX_PAG];
} snap_t;

static snap_t *snap_tomar(void)
{
    snap_t *s = aloca_zerado(sizeof *s);
    if (!s) return NULL;
    s->ref = 1; s->npag = npag; s->cur = cur;
    for (int i = 0; i < npag; i++) {
        copia_texto(s->p[i].nombre, pag[i].nombre, sizeof s->p[i].nombre);
        s->p[i].nfig = pag[i].nfig; s->p[i].ncon = pag[i].ncon; s->p[i].sig_id = pag[i].sig_id;
        memcpy(s->p[i].capa, pag[i].capa, sizeof s->p[i].capa); s->p[i].ncapa = pag[i].ncapa; s->p[i].capa_act = pag[i].capa_act;
        memcpy(s->p[i].gru, pag[i].gru, sizeof s->p[i].gru); s->p[i].ngru = pag[i].ngru;
        s->p[i].fig = aloca(sizeof(fig_t) * (size_t)(pag[i].nfig + 1));
        s->p[i].con = aloca(sizeof(con_t) * (size_t)(pag[i].ncon + 1));
        if (!s->p[i].fig || !s->p[i].con) {
            for (int k = 0; k <= i; k++) { libera(s->p[k].fig); libera(s->p[k].con); }
            libera(s);
            return NULL;
        }
        memcpy(s->p[i].fig, pag[i].fig, sizeof(fig_t) * (size_t)pag[i].nfig);
        memcpy(s->p[i].con, pag[i].con, sizeof(con_t) * (size_t)pag[i].ncon);
    }
    return s;
}
static snap_t *snap_ref(snap_t *s) { if (s) s->ref++; return s; }
static void snap_soltar(snap_t *s)
{
    if (!s || --s->ref > 0) return;
    for (int i = 0; i < s->npag; i++) { libera(s->p[i].fig); libera(s->p[i].con); }
    libera(s);
}
/* Deja el documento como estaba en la copia (las vistas de las páginas que siguen existiendo se conservan). */
static void snap_aplicar(const snap_t *s)
{
    for (int i = 0; i < s->npag; i++) {
        if (i >= npag && !pag_iniciar(&pag[i], s->p[i].nombre)) return;
        pag_t *p = &pag[i];
        copia_texto(p->nombre, s->p[i].nombre, sizeof p->nombre);
        p->nfig = s->p[i].nfig; p->ncon = s->p[i].ncon; p->sig_id = s->p[i].sig_id;
        memcpy(p->capa, s->p[i].capa, sizeof p->capa); p->ncapa = s->p[i].ncapa; p->capa_act = s->p[i].capa_act;
        memcpy(p->gru, s->p[i].gru, sizeof p->gru); p->ngru = s->p[i].ngru;
        memcpy(p->fig, s->p[i].fig, sizeof(fig_t) * (size_t)p->nfig);
        memcpy(p->con, s->p[i].con, sizeof(con_t) * (size_t)p->ncon);
        for (int k = 0; k < p->nfig; k++) p->fig[k].sel = false;
        for (int k = 0; k < p->ncon; k++) p->con[k].sel = false;
    }
    for (int i = s->npag; i < npag; i++) pag_liberar(&pag[i]);
    npag = s->npag;
    if (cur >= npag) cur = npag - 1;
}

#endif
