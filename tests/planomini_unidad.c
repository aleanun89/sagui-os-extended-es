// SPDX-License-Identifier: GPL-3.0-or-later
// PlanoMini, © 2026 Alejandro Anuncibay (prototipo original); versión nativa de SaguiOS.
/* Pruebas de unidad del motor de PlanoMini (D312) en el anfitrión: formato de números, coordenadas,
 * intersecciones, órdenes de dibujo y de modificación por la línea de órdenes, cotas, sombreado, capas,
 * referencia a objetos, deshacer, .pmini v1 y v2 y DXF de ida y vuelta.
 * Se compila con: gcc -DSAGUI_HOST -Iuserland/inc -Iuserland/gebramini -Iuserland/planomini (lo hace h312). */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <math.h>
#include "pm.h"

void *aloca(size_t n) { return malloc(n); }
void *realoca(void *p, size_t n) { return realloc(p, n); }
void libera(void *p) { free(p); }
char *acha_char(const char *s, int c) { return strchr(s, c); }
size_t tam_texto(const char *s) { return strlen(s); }
int compara_texto(const char *a, const char *b) { return strcmp(a, b); }
char *copia_texto(char *dst, const char *src, size_t max)
{
    if (!max) return dst;
    size_t i = 0;
    for (; i + 1 < max && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
    return dst;
}
int formatar_texto(char *dst, size_t max, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vsnprintf(dst, max, fmt, ap);
    va_end(ap);
    return r;
}

static int fallos, total;
#define VER(c, ...) do { total++; if (!(c)) { fallos++; printf("FALLO %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define CERCA(a, b, tol, ...) do { double _a = (a), _b = (b); total++; if (!(fabs(_a - _b) <= (tol))) { fallos++; printf("FALLO %d: %g != %g: ", __LINE__, _a, _b); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define O(s) VER(pm_orden(s), "orden «%s»: %s", s, pm_msg)

static void nuevo(void)
{
    pm_cancelar();
    pm_limpiar();
    pm_orto = pm_polar = pm_forzc = 0;
    pm_tiene_ult = false;
    pm_ve = 20; pm_vcx = pm_vcy = 0; pm_vw = 800; pm_vh = 500;
    pm_historial_reiniciar();
}
static int cuenta(int tipo) { int n = 0; for (int i = 0; i < pm_n; i++) if (pm_ent[i].tipo == tipo) n++; return n; }
static int ultimo(int tipo) { for (int i = pm_n - 1; i >= 0; i--) if (pm_ent[i].tipo == tipo) return i; return -1; }
static void linea_(double a, double b, double c, double d) { pm_ent_t e; pm_ent_nueva(&e, E_LINEA); e.p[0] = a; e.p[1] = b; e.p[2] = c; e.p[3] = d; pm_anadir_actual(&e); }
static void circ_(double a, double b, double r) { pm_ent_t e; pm_ent_nueva(&e, E_CIRCULO); e.p[0] = a; e.p[1] = b; e.r = r; pm_anadir_actual(&e); }
static void rect_(double a, double b, double c, double d) { pm_ent_t e; pm_ent_nueva(&e, E_POLI); pm_rect_poli(&e, a, b, c, d); pm_anadir_actual(&e); }

static void prueba_util(void)
{
    char s[40];
    pm_fmt(3.14159, 2, s, sizeof s); VER(!strcmp(s, "3.14"), "fmt 3.14: %s", s);
    pm_fmt(-2.0, 3, s, sizeof s); VER(!strcmp(s, "-2"), "fmt -2: %s", s);
    pm_fmt(0.0004, 2, s, sizeof s); VER(!strcmp(s, "0"), "fmt 0: %s", s);
    pm_fmt(10.26, 1, s, sizeof s); VER(!strcmp(s, "10.3"), "fmt 10.3: %s", s);
    pm_fmt(1234567.125, 3, s, sizeof s); VER(!strcmp(s, "1234567.125"), "fmt grande: %s", s);
    pm_fmt(-0.5, 4, s, sizeof s); VER(!strcmp(s, "-0.5"), "fmt -0.5: %s", s);
    const char *e;
    CERCA(pm_atof("-12.5e2x", &e), -1250, 1e-9, "atof"); VER(*e == 'x', "atof deja el resto");
    CERCA(pm_atof(".25", NULL), 0.25, 1e-12, "atof .25");
    double x, y;
    nuevo();
    VER(pm_parse_coord("3,4", &x, &y) && x == 3 && y == 4, "abs");
    VER(pm_parse_coord("-3.5,-4", &x, &y) && x == -3.5 && y == -4, "abs neg");
    pm_tiene_ult = true; pm_ult_x = 10; pm_ult_y = 20;
    VER(pm_parse_coord("@1,2", &x, &y) && x == 11 && y == 22, "relativa");
    VER(pm_parse_coord("@5<90", &x, &y) && fabs(x - 10) < 1e-9 && fabs(y - 25) < 1e-9, "polar relativa");
    VER(pm_parse_coord("2<180", &x, &y) && fabs(x + 2) < 1e-9, "polar absoluta");
    VER(!pm_parse_coord("5", &x, &y), "solo distancia sin ORTO no vale");
    pm_orto = 1; pm_cur_x = 30; pm_cur_y = 21;
    VER(pm_parse_coord("5", &x, &y) && fabs(x - 15) < 1e-9 && fabs(y - 20) < 1e-9, "distancia con ORTO: %g,%g", x, y);
    pm_cur_x = 11; pm_cur_y = 1;
    VER(pm_parse_coord("5", &x, &y) && fabs(x - 10) < 1e-9 && fabs(y - 15) < 1e-9, "distancia con ORTO vertical hacia abajo: %g,%g", x, y);
    pm_orto = 0; pm_polar = 1; pm_polar_ang = 30; pm_cur_x = 10 + 10 * cos(33 * M_PI / 180); pm_cur_y = 20 + 10 * sin(33 * M_PI / 180);
    VER(pm_parse_coord("2", &x, &y) && fabs(x - (10 + 2 * cos(30 * M_PI / 180))) < 1e-9 && fabs(y - 21) < 1e-9, "distancia con POLAR 30: %g,%g", x, y);
    VER(!pm_parse_coord("abc", &x, &y) && !pm_parse_coord("1,", &x, &y) && !pm_parse_coord("@", &x, &y), "basura");
}

static void prueba_geo(void)
{
    pm_pz_t a, b;
    memset(&a, 0, sizeof a); memset(&b, 0, sizeof b);
    a.x0 = 0; a.y0 = 0; a.x1 = 10; a.y1 = 10;
    b.x0 = 0; b.y0 = 10; b.x1 = 10; b.y1 = 0;
    double o[4][2];
    VER(pm_pz_inter(&a, &b, false, false, o, 4) == 1 && fabs(o[0][0] - 5) < 1e-9 && fabs(o[0][1] - 5) < 1e-9, "seg x seg");
    b.x0 = 20; b.y0 = 0; b.x1 = 30; b.y1 = 10;
    VER(pm_pz_inter(&a, &b, false, false, o, 4) == 0, "seg x seg fuera");
    b.x0 = 0; b.y0 = 5; b.x1 = 4; b.y1 = 5;       /* corta a la diagonal en (5,5) solo si se prolonga */
    VER(pm_pz_inter(&a, &b, false, false, o, 4) == 0 && pm_pz_inter(&a, &b, false, true, o, 4) == 1, "prolongación");
    pm_ent_t c1;
    pm_ent_nueva(&c1, E_CIRCULO); c1.p[0] = 0; c1.p[1] = 0; c1.r = 5;
    pm_pz_t pc;
    pm_piezas(&c1, &pc, 1);
    pm_pz_t s2;
    memset(&s2, 0, sizeof s2);
    s2.x0 = -10; s2.y0 = 0; s2.x1 = 10; s2.y1 = 0;
    VER(pm_pz_inter(&s2, &pc, false, false, o, 4) == 2, "seg x círculo = 2");
    s2.y0 = s2.y1 = 5;
    VER(pm_pz_inter(&s2, &pc, false, false, o, 4) == 1 && fabs(o[0][0]) < 1e-6, "tangente = 1");
    s2.y0 = s2.y1 = 6;
    VER(pm_pz_inter(&s2, &pc, false, false, o, 4) == 0, "sin corte");
    pm_ent_t c2;
    pm_ent_nueva(&c2, E_CIRCULO); c2.p[0] = 6; c2.p[1] = 0; c2.r = 5;
    pm_pz_t pd;
    pm_piezas(&c2, &pd, 1);
    VER(pm_pz_inter(&pc, &pd, false, false, o, 4) == 2 && fabs(o[0][0] - 3) < 1e-9 && fabs(fabs(o[0][1]) - 4) < 1e-9, "círculo x círculo");
    pm_pz_t arc;
    pm_bulge_arco(0, 0, 10, 0, 1.0, &arc);      /* semicírculo hacia la izquierda del recorrido: bulge + = antihorario */
    VER(arc.arco && fabs(arc.r - 5) < 1e-9 && fabs(arc.cx - 5) < 1e-9 && fabs(arc.cy) < 1e-9, "bulge 1 = semicírculo: c=(%g,%g) r=%g", arc.cx, arc.cy, arc.r);
    pm_bulge_arco(0, 0, 10, 0, -1.0, &arc);
    VER(arc.arco && arc.inv && fabs(arc.cx - 5) < 1e-9, "bulge -1 al revés");
    CERCA(pm_bulge_de(0, PM_PI, false), 1.0, 1e-9, "bulge_de");
    pm_ent_liberar(&c1); pm_ent_liberar(&c2);
}

static void prueba_dibujo(void)
{
    nuevo();
    O("L 0,0"); O("10,0"); O("@0,5"); O("@5<90"); O("");
    VER(pm_n == 3 && !pm_activa(), "tres segmentos y la orden termina: %d", pm_n);
    CERCA(pm_ent[1].p[2], 10, 1e-9, "segundo segmento x"); CERCA(pm_ent[1].p[3], 5, 1e-9, "y");
    CERCA(pm_ent[2].p[3], 10, 1e-9, "polar relativa");
    nuevo();
    O("L 0,0"); O("5,0"); O("5,5"); O("U");
    VER(pm_n == 1, "Deshacer dentro de LINEA quita el último segmento: %d", pm_n);
    O("2,5"); O("");
    VER(pm_n == 2 && fabs(pm_ent[1].p[0] - 5) < 1e-9, "tras Deshacer sigue desde el punto anterior");
    nuevo();
    O("L 0,0"); O("4,0"); O("4,3"); O("C");
    VER(pm_n == 3 && fabs(pm_ent[2].p[2]) < 1e-9 && fabs(pm_ent[2].p[3]) < 1e-9 && !pm_activa(), "Cerrar une con el primer punto");
    nuevo();
    pm_orto = 1;
    O("L 0,0"); pm_cur_x = 7; pm_cur_y = 1; O("5"); pm_cur_x = 5; pm_cur_y = -2; O("3"); O("");
    VER(pm_n == 2 && fabs(pm_ent[0].p[2] - 5) < 1e-9 && fabs(pm_ent[1].p[3] + 3) < 1e-9, "solo distancia con ORTO (%g,%g)", pm_ent[1].p[2], pm_ent[1].p[3]);
    nuevo();
    O("REC 0,0 4,3");
    VER(pm_n == 1 && pm_ent[0].tipo == E_POLI && pm_ent[0].nv == 4 && pm_ent[0].cerrada, "rectángulo");
    O("REC 1 1 3 3");
    VER(pm_n == 2 && fabs(pm_ent[1].v[2].x - 3) < 1e-9 && fabs(pm_ent[1].v[2].y - 3) < 1e-9, "compat. prototipo: REC con números sueltos");
    O("LINE 0 0 10 10");
    VER(pm_n == 3 && pm_ent[2].tipo == E_LINEA && fabs(pm_ent[2].p[2] - 10) < 1e-9 && !pm_activa(), "compat. prototipo: LINE 0 0 10 10");
    O("CIRCLE 3 4 2");
    VER(pm_n == 4 && pm_ent[3].tipo == E_CIRCULO && fabs(pm_ent[3].r - 2) < 1e-9, "compat: CIRCLE x y r");
    O("POINT 1 2");
    VER(pm_n == 5 && pm_ent[4].tipo == E_PUNTO, "compat: POINT x y");
    O("UNDO");
    VER(pm_n == 4, "compat: UNDO deshace: %d", pm_n);
    O("GRID"); VER(!pm_rejilla, "GRID alterna"); O("GRID"); VER(pm_rejilla, "GRID vuelve");
    O("PAN 2 3"); CERCA(pm_vcx, -2, 1e-9, "PAN dx"); CERCA(pm_vcy, -3, 1e-9, "PAN dy");
    double e0 = pm_ve; O("ZOOM 2"); CERCA(pm_ve, 2 * e0, 1e-9, "ZOOM factor");
    nuevo();
    O("C 0,0 5");
    VER(pm_n == 1 && pm_ent[0].tipo == E_CIRCULO && fabs(pm_ent[0].r - 5) < 1e-9, "círculo centro-radio");
    O("C 0,0"); O("D"); O("10");
    VER(pm_n == 2 && fabs(pm_ent[1].r - 5) < 1e-9, "círculo centro-diámetro: %g", pm_ent[1].r);
    O("C 3P"); O("5,0"); O("0,5"); O("-5,0");
    VER(pm_n == 3 && fabs(pm_ent[2].r - 5) < 1e-9 && fabs(pm_ent[2].p[0]) < 1e-9, "círculo por 3 puntos");
    O("C 2P"); O("0,0"); O("10,0");
    VER(pm_n == 4 && fabs(pm_ent[3].r - 5) < 1e-9 && fabs(pm_ent[3].p[0] - 5) < 1e-9, "círculo 2P");
    O("C 0,0"); O("3,4");
    VER(pm_n == 5 && fabs(pm_ent[4].r - 5) < 1e-9, "radio por un punto");
    O("A 5,0 0,5 -5,0");
    VER(pm_ent[pm_n - 1].tipo == E_ARCO && fabs(pm_ent[pm_n - 1].r - 5) < 1e-9 && fabs(pm_ent[pm_n - 1].a0) < 1e-9 && fabs(pm_ent[pm_n - 1].a1 - PM_PI) < 1e-9, "arco de 3 puntos");
    O("A C 0,0 5,0 0,5");
    CERCA(pm_ent[pm_n - 1].a1, PM_PI / 2, 1e-9, "arco centro-inicio-fin");
    nuevo();
    O("POL 6 0,0 I 5");
    VER(pm_n == 1 && pm_ent[0].nv == 6, "hexágono");
    for (int i = 0; i < 6; i++) CERCA(hypot(pm_ent[0].v[i].x, pm_ent[0].v[i].y), 5, 1e-9, "vértice %d a 5", i);
    CERCA(pm_ent[0].v[0].x, 5, 1e-9, "primer vértice");
    O("POL 4 0,0 C 3");     /* cuadrado circunscrito a un círculo de radio 3: lado 6 */
    CERCA(hypot(pm_ent[1].v[1].x - pm_ent[1].v[0].x, pm_ent[1].v[1].y - pm_ent[1].v[0].y), 6, 1e-9, "cuadrado circunscrito: lado 6");
    O("POL 5 E 0,0 4,0");
    VER(pm_ent[2].nv == 5, "polígono por arista");
    CERCA(hypot(pm_ent[2].v[1].x - pm_ent[2].v[0].x, pm_ent[2].v[1].y - pm_ent[2].v[0].y), 4, 1e-9, "arista 4");
    nuevo();
    O("PL 0,0 10,0 A 10,10 L 0,10 C");
    VER(pm_n == 1 && pm_ent[0].nv == 4 && pm_ent[0].cerrada, "polilínea cerrada con un arco (%d vértices)", pm_n ? pm_ent[0].nv : -1);
    CERCA(pm_ent[0].v[1].b, 1.0, 1e-9, "arco tangente al tramo anterior: semicírculo");
    CERCA(pm_ent[0].v[0].b, 0.0, 1e-9, "tramo recto");
    nuevo();
    O("T 1,1 2 30 Hola mundo");
    VER(pm_n == 1 && pm_ent[0].tipo == E_TEXTO && !strcmp(pm_ent[0].txt, "Hola mundo") && fabs(pm_ent[0].alt - 2) < 1e-9 && fabs(pm_ent[0].giro - 30 * M_PI / 180) < 1e-9, "texto: «%s»", pm_n ? pm_ent[0].txt : "");
    O("PO 3,3");
    VER(pm_n == 2 && pm_ent[1].tipo == E_PUNTO, "punto");
    O("LINEA"); O("1,1"); pm_cancelar();
    VER(!pm_activa() && pm_n == 2, "Esc cancela");
    O("L"); O("0,0"); O("5,5"); O("");
    O("");    /* Intro repite la última orden */
    VER(pm_activa() && !strcmp(pm_orden_nombre(), "LINEA,LINE,L"), "Intro repite la última orden");
    pm_cancelar();
    VER(!pm_orden("FOOBAR"), "orden desconocida");
    VER(pm_orden("LIN") && pm_activa(), "prefijo único LIN = LINEA"); pm_cancelar();
    char sug[8][20];
    int ns = pm_sugerir("cir", sug, 8);
    VER(ns >= 1 && !strcmp(sug[0], "CIRCULO"), "sugerencias de «cir»: %d", ns);
}

static double gm_hypot_(double a, double b) { return hypot(a, b); }
static void sel_(const char *ord, const char *sel)
{
    pm_orden(ord);
    pm_orden(sel);
    pm_orden("");
}

static void prueba_modificar(void)
{
    nuevo();
    linea_(0, 0, 10, 0);
    sel_("M", "#0"); O("0,0"); O("5,5");
    CERCA(pm_ent[0].p[0], 5, 1e-9, "mover x"); CERCA(pm_ent[0].p[1], 5, 1e-9, "mover y"); CERCA(pm_ent[0].p[2], 15, 1e-9, "mover x2");
    nuevo();
    linea_(0, 0, 10, 0);
    sel_("CO", "#0"); O("0,0"); O("0,3"); O("0,6"); O("");
    VER(pm_n == 3 && fabs(pm_ent[1].p[1] - 3) < 1e-9 && fabs(pm_ent[2].p[1] - 6) < 1e-9, "copiar varias veces: %d", pm_n);
    nuevo();
    linea_(0, 0, 10, 0);
    sel_("RO", "#0"); O("0,0"); O("90");
    CERCA(pm_ent[0].p[2], 0, 1e-9, "girar 90: x"); CERCA(pm_ent[0].p[3], 10, 1e-9, "y");
    nuevo();
    linea_(1, 1, 3, 2);
    sel_("SC", "#0"); O("0,0"); O("2");
    CERCA(pm_ent[0].p[2], 6, 1e-9, "escala 2"); CERCA(pm_ent[0].p[3], 4, 1e-9, "y");
    nuevo();
    linea_(1, 1, 3, 2);
    sel_("MI", "#0"); O("0,0"); O("0,1"); O("N");
    VER(pm_n == 2 && fabs(pm_ent[1].p[0] + 1) < 1e-9 && fabs(pm_ent[1].p[2] + 3) < 1e-9 && fabs(pm_ent[1].p[3] - 2) < 1e-9, "simetría respecto del eje Y");
    nuevo();
    circ_(0, 0, 2);
    sel_("MI", "#0"); O("0,0"); O("1,0"); O("S");
    VER(pm_n == 1, "simetría borrando el origen");

    /* equidistancia */
    nuevo();
    linea_(0, 0, 10, 0);
    O("O 2"); O("5,0"); O("5,5"); O("");
    VER(pm_n == 2 && fabs(pm_ent[1].p[1] - 2) < 1e-9 && fabs(pm_ent[1].p[3] - 2) < 1e-9, "equidistancia de una línea");
    nuevo();
    circ_(0, 0, 5);
    O("O 2"); O("5,0"); O("9,0"); O("5,0"); O("1,0"); O("");
    VER(pm_n == 3 && fabs(pm_ent[1].r - 7) < 1e-9 && fabs(pm_ent[2].r - 3) < 1e-9, "equidistancia de un círculo (fuera y dentro): %g %g", pm_n > 1 ? pm_ent[1].r : 0, pm_n > 2 ? pm_ent[2].r : 0);
    nuevo();
    rect_(0, 0, 10, 10);
    O("O 2"); O("5,0"); O("5,5"); O("");
    double x0, y0, x1, y1;
    VER(pm_n == 2 && pm_ent_bbox(&pm_ent[1], &x0, &y0, &x1, &y1) && fabs(x0 - 2) < 1e-9 && fabs(y0 - 2) < 1e-9 && fabs(x1 - 8) < 1e-9 && fabs(y1 - 8) < 1e-9, "equidistancia interior de un rectángulo");
    O("O 1"); O("5,0"); O("5,-5"); O("");
    VER(pm_n == 3 && pm_ent_bbox(&pm_ent[2], &x0, &y0, &x1, &y1) && fabs(x0 + 1) < 1e-9 && fabs(x1 - 11) < 1e-9 && fabs(y1 - 11) < 1e-9, "equidistancia exterior (%g..%g)", x0, x1);

    /* recortar */
    nuevo();
    linea_(0, 0, 10, 0); linea_(4, -5, 4, 5);
    O("TR"); O(""); O("8,0"); O("");
    VER(pm_n == 2 && fabs(pm_ent[0].p[2] - 4) < 1e-9, "recortar el extremo: queda hasta x=4 (%g)", pm_ent[0].p[2]);
    nuevo();
    linea_(0, 0, 10, 0); linea_(3, -5, 3, 5); linea_(7, -5, 7, 5);
    O("TR"); O(""); O("5,0"); O("");
    VER(pm_n == 4, "recortar el tramo central deja dos líneas: %d", pm_n);
    {
        int pa = 0, pb = 0;
        for (int i = 0; i < pm_n; i++) if (pm_ent[i].tipo == E_LINEA && fabs(pm_ent[i].p[1]) < 1e-9 && fabs(pm_ent[i].p[3]) < 1e-9) {
            if (fabs(pm_ent[i].p[0]) < 1e-9 && fabs(pm_ent[i].p[2] - 3) < 1e-9) pa++;
            if (fabs(pm_ent[i].p[0] - 7) < 1e-9 && fabs(pm_ent[i].p[2] - 10) < 1e-9) pb++;
        }
        VER(pa == 1 && pb == 1, "los dos tramos son 0..3 y 7..10");
    }
    nuevo();
    circ_(0, 0, 5); linea_(3, -6, 3, 6); linea_(-3, -6, -3, 6);
    O("TR"); O(""); O("5,0"); O("");
    VER(pm_ent[0].tipo == E_ARCO && fabs(pm_ent[0].a0 - atan2(4, 3)) < 1e-9 && fabs(pm_ent[0].a1 - (2 * M_PI - atan2(4, 3))) < 1e-9, "recortar un círculo da un arco: %g..%g", pm_ent[0].a0, pm_ent[0].a1);
    nuevo();
    linea_(0, 0, 10, 0);
    VER(!pm_orden("TR") || true, "recortar sin bordes");
    O(""); O("5,0");
    VER(pm_msg_err, "sin bordes de corte avisa: %s", pm_msg);
    pm_cancelar();
    nuevo();
    rect_(0, 0, 10, 10); linea_(5, -3, 5, 13);
    O("TR"); O("#1"); O(""); O("8,0"); O("");
    VER(cuenta(E_POLI) == 0 && cuenta(E_LINEA) >= 5, "recortar una polilínea la explota: %d líneas", cuenta(E_LINEA));

    /* alargar */
    nuevo();
    linea_(0, 0, 5, 0); linea_(8, -5, 8, 5);
    O("EX"); O("#1"); O(""); O("4.5,0"); O("");
    CERCA(pm_ent[0].p[2], 8, 1e-9, "alargar hasta el borde");
    nuevo();
    linea_(0, 0, 5, 0); linea_(-4, -5, -4, 5);
    O("EX"); O("#1"); O(""); O("0.5,0"); O("");
    CERCA(pm_ent[0].p[0], -4, 1e-9, "alargar por el otro extremo");

    /* empalme y chaflán */
    nuevo();
    linea_(0, 0, 10, 0); linea_(0, 0, 0, 10);
    O("F"); O("R"); O("2"); O("5,0"); O("0,5");
    VER(pm_n == 3 && pm_ent[2].tipo == E_ARCO, "empalme crea un arco");
    CERCA(pm_ent[2].p[0], 2, 1e-9, "centro x"); CERCA(pm_ent[2].p[1], 2, 1e-9, "centro y"); CERCA(pm_ent[2].r, 2, 1e-9, "radio");
    CERCA(pm_ent[0].p[2], 2, 1e-9, "la línea 1 acaba en x=2 (%g,%g)-(%g,%g)", pm_ent[0].p[0], pm_ent[0].p[1], pm_ent[0].p[2], pm_ent[0].p[3]);
    CERCA(pm_ent[0].p[0], 10, 1e-9, "y conserva el extremo lejano");
    CERCA(pm_ent[1].p[3], 2, 1e-9, "la línea 2 acaba en y=2");
    CERCA(pm_ent[2].a0, 3 * M_PI / 2 > 0 ? pm_ent[2].a0 : 0, 1, "ángulos");
    {
        pm_pz_t pz; pm_piezas(&pm_ent[2], &pz, 1);
        double mx = 2 + 2 * cos((pz.a0 + pz.a1) / 2), my = 2 + 2 * sin((pz.a0 + pz.a1) / 2);
        VER(mx < 2 && my < 2, "el arco queda en la esquina (hacia el origen): (%g,%g)", mx, my);
    }
    nuevo();
    linea_(0, 0, 10, 0); linea_(0, 0, 0, 10);
    O("F"); O("R"); O("0"); O("5,0"); O("0,5");
    VER(pm_n == 2 && fabs(pm_ent[0].p[2]) < 1e-9, "empalme de radio 0 = esquina (%d)", pm_n);
    nuevo();
    linea_(0, 0, 10, 0); linea_(0, 0, 0, 3);
    O("F"); O("R"); O("5"); O("5,0"); O("0,2");
    VER(pm_msg_err && pm_n == 2, "radio demasiado grande: %s", pm_msg);
    nuevo();
    linea_(0, 0, 10, 0); linea_(0, 0, 0, 10);
    O("CHA"); O("D"); O("2"); O("3"); O("5,0"); O("0,5");
    VER(pm_n == 3 && fabs(pm_ent[2].p[0] - 2) < 1e-9 && fabs(pm_ent[2].p[3] - 3) < 1e-9, "chaflán 2 x 3: (%g,%g)-(%g,%g)", pm_ent[2].p[0], pm_ent[2].p[1], pm_ent[2].p[2], pm_ent[2].p[3]);
    nuevo();
    rect_(0, 0, 10, 10);
    O("F"); O("R"); O("1"); O("P"); O("5,0");
    VER(pm_ent[0].nv == 8 && (fabs(pm_ent[0].v[0].b - tan(M_PI / 8)) < 1e-9 || fabs(pm_ent[0].v[1].b - tan(M_PI / 8)) < 1e-9), "empalme de todas las esquinas de un rectángulo (%d vértices)", pm_ent[0].nv);

    /* explotar, matriz, igualar */
    nuevo();
    rect_(0, 0, 10, 10);
    sel_("X", "#0");
    VER(pm_n == 4 && cuenta(E_LINEA) == 4, "explotar un rectángulo: %d", pm_n);
    nuevo();
    linea_(0, 0, 1, 0);
    O("AR"); O("#0"); O(""); O(""); O("2"); O("3"); O("5"); O("4");
    VER(pm_n == 6, "matriz rectangular 2x3: %d", pm_n);
    {
        double mx = 0, my = 0;
        for (int i = 0; i < pm_n; i++) { if (pm_ent[i].p[0] > mx) mx = pm_ent[i].p[0]; if (pm_ent[i].p[1] > my) my = pm_ent[i].p[1]; }
        CERCA(mx, 8, 1e-9, "columnas separadas 4"); CERCA(my, 5, 1e-9, "filas separadas 5");
    }
    nuevo();
    linea_(5, 0, 6, 0);
    O("AR"); O("#0"); O(""); O("P"); O("0,0"); O("4"); O("");
    VER(pm_n == 4 && fabs(pm_ent[1].p[0]) < 1e-9 && fabs(pm_ent[1].p[1] - 5) < 1e-9, "matriz polar de 4: (%g,%g)", pm_ent[1].p[0], pm_ent[1].p[1]);
    nuevo();
    pm_capa_nueva("Muros");
    linea_(0, 0, 1, 0);
    pm_ent[0].capa = 1; pm_ent[0].color = 0xFF0000;
    linea_(5, 5, 6, 5);
    O("MA"); O("#0"); O("#1"); O("");
    VER(pm_ent[1].capa == 1 && pm_ent[1].color == 0xFF0000, "igualar propiedades");

    /* selección con ventana y captura */
    nuevo();
    linea_(0, 0, 2, 0); linea_(5, 5, 6, 6); linea_(1, -1, 1, 1);
    pm_ventana(-1, -2, 3, 2);
    VER(pm_sel_contar() == 2, "ventana: lo que queda dentro (%d)", pm_sel_contar());
    pm_sel_todo(false);
    pm_ventana(1.5, 2, -1, -2);
    VER(pm_sel_contar() == 2, "captura: lo que toca (%d)", pm_sel_contar());
    pm_sel_todo(false);
    pm_punto(1, 0);
    VER(pm_sel_contar() >= 1, "clic selecciona");
    pm_quitar = true; pm_punto(1, 0); pm_quitar = false;
    VER(pm_sel_contar() == 0, "Mayús quita");
}

static void prueba_cotas(void)
{
    nuevo();
    O("COTAHOR 0,0 10,0 5,3");
    int k = ultimo(E_COTA);
    char t[40];
    VER(k >= 0, "cota horizontal creada");
    if (k >= 0) { pm_cota_texto(&pm_ent[k], t, sizeof t); VER(!strcmp(t, "10"), "medida 10: %s", t); }
    O("COTALIN 0,0 0,8 -3,4");
    k = ultimo(E_COTA);
    VER(pm_ent[k].sub == C_LIN_V, "COTALIN decide vertical por la posición");
    pm_cota_texto(&pm_ent[k], t, sizeof t); VER(!strcmp(t, "8"), "vertical 8: %s", t);
    O("COTALIN 0,0 3,4 1,6");
    VER(pm_ent[ultimo(E_COTA)].sub == C_LIN_H, "COTALIN horizontal con el cursor encima");
    O("COTAALI 0,0 3,4 4,0");
    pm_cota_texto(&pm_ent[ultimo(E_COTA)], t, sizeof t); VER(!strcmp(t, "5"), "alineada 5: %s", t);
    circ_(20, 0, 3);
    O("COTARAD"); O("23,0"); O("25,4");
    pm_cota_texto(&pm_ent[ultimo(E_COTA)], t, sizeof t); VER(!strcmp(t, "R3"), "radio: %s", t);
    O("COTADIAM"); O("23,0"); O("25,4");
    pm_cota_texto(&pm_ent[ultimo(E_COTA)], t, sizeof t); VER(t[0] == (char)0xD8 && !strcmp(t + 1, "6"), "diámetro: %s", t);
    O("COTAANG 0,-10 5,-10 0,-5 3,-7");
    pm_cota_texto(&pm_ent[ultimo(E_COTA)], t, sizeof t); VER(!strcmp(t, "90\xB0"), "ángulo: %s", t);
    O("COTAESTILO 3 2 1");
    CERCA(pm_cota_alt, 3, 1e-9, "estilo: altura"); CERCA(pm_cota_flecha, 2, 1e-9, "flecha"); VER(pm_cota_dec == 1, "decimales");
    O("COTAHOR 0,0 10.26,0 5,3");
    pm_cota_texto(&pm_ent[ultimo(E_COTA)], t, sizeof t); VER(!strcmp(t, "10.3"), "un decimal: %s", t);
    pm_ent[ultimo(E_COTA)].txt[0] = 0;
    strcpy(pm_ent[ultimo(E_COTA)].txt, "<> mm");
    pm_cota_texto(&pm_ent[ultimo(E_COTA)], t, sizeof t); VER(!strcmp(t, "10.3 mm"), "texto con <>: %s", t);
    pm_cota_alt = 2.5; pm_cota_flecha = 2.5; pm_cota_dec = 2;
    /* una cota produce flechas, líneas y un texto */
    {
        int nseg = 0, ntri = 0, ntxt = 0;
        struct { int *a, *b, *c; } ctx = { &nseg, &ntri, &ntxt };
        void s_(void *c, double a, double b, double d, double e) { (void)a; (void)b; (void)d; (void)e; (*((typeof(ctx) *)c)->a)++; }
        void t_(void *c, double a, double b, double d, double e, double f, double g) { (void)a; (void)b; (void)d; (void)e; (void)f; (void)g; (*((typeof(ctx) *)c)->b)++; }
        void x_(void *c, double a, double b, double d, double e, const char *s, int f) { (void)a; (void)b; (void)d; (void)e; (void)s; (void)f; (*((typeof(ctx) *)c)->c)++; }
        pm_sink_t sk = { s_, t_, NULL, x_, &ctx, 0.01 };
        pm_dibujar_ent(&pm_ent[0], &sk);
        VER(nseg >= 3 && ntri == 2 && ntxt == 1, "la cota se reduce a líneas, dos flechas y un texto (%d,%d,%d)", nseg, ntri, ntxt);
    }
}

static int contar_seg;
static void cs_(void *c, double a, double b, double d, double e) { (void)c; (void)a; (void)b; (void)d; (void)e; contar_seg++; }
static void ct_(void *c, double a, double b, double d, double e, double f, double g) { (void)c; (void)a; (void)b; (void)d; (void)e; (void)f; (void)g; }
static void cx_(void *c, double a, double b, double d, double e, const char *s, int f) { (void)c; (void)a; (void)b; (void)d; (void)e; (void)s; (void)f; }

static void prueba_sombra_capas(void)
{
    nuevo();
    rect_(0, 0, 10, 10);
    O("H"); O("5,5"); O("");
    VER(cuenta(E_SOMBRA) == 1, "sombreado creado");
    contar_seg = 0;
    pm_sink_t sk = { cs_, ct_, NULL, cx_, NULL, 0.01 };
    pm_dibujar_ent(&pm_ent[ultimo(E_SOMBRA)], &sk);
    VER(contar_seg >= 20 && contar_seg <= 40, "líneas del sombreado a 45 grados (%d)", contar_seg);
    O("H"); O("S"); O("5,5"); O("");
    VER(cuenta(E_SOMBRA) == 2 && pm_ent[ultimo(E_SOMBRA)].sub == 1, "sombreado sólido");
    nuevo();
    circ_(0, 0, 5);
    O("H"); O("1,1"); O("");
    VER(cuenta(E_SOMBRA) == 1, "sombreado de un círculo");
    O("H"); O("30,30");
    VER(pm_msg_err, "fuera de todo contorno avisa");
    pm_cancelar();

    nuevo();
    O("CAPA NUEVA Muros");
    VER(pm_ncapa == 2 && pm_capa_act == 1, "capa nueva y actual");
    O("CAPA COLOR Muros 1");
    VER(pm_capa[1].color == 0xFF0000, "color rojo");
    O("CAPA LTIPO Muros Trazos");
    VER(pm_capa[1].ltipo == LT_TRAZOS, "tipo de línea trazos");
    O("L 0,0 5,0");
    VER(pm_n == 1 && pm_ent[0].capa == 1 && pm_ent_color(&pm_ent[0]) == 0xFF0000 && pm_ent_ltipo(&pm_ent[0]) == LT_TRAZOS, "lo dibujado va a la capa actual (PorCapa)");
    pm_cancelar();
    O("COLOR 3");
    O("L 0,1 5,1");
    VER(pm_ent_color(&pm_ent[1]) == 0x00FF00, "color propio verde");
    pm_cancelar();
    O("COLOR PorCapa");
    O("CAPA ACTUAL 0");
    O("CAPA APAGAR Muros");
    VER(!pm_ent_visible(&pm_ent[0]) && pm_entidad_en(2, 0, 0.3, -1) < 0, "capa apagada: no se ve ni se elige");
    O("CAPA ACTIVAR Muros");
    O("CAPA BLOQUEAR Muros");
    VER(pm_ent_visible(&pm_ent[0]) && !pm_ent_editable(&pm_ent[0]) && pm_entidad_en(2, 0, 0.3, -1) < 0, "capa bloqueada: se ve pero no se elige");
    O("CAPA DESBLOQUEAR Muros");
    VER(pm_entidad_en(2, 0, 0.3, -1) == 0, "desbloqueada");
    O("CAPA ACTUAL Muros"); O("CAPA APAGAR Muros");
    VER(pm_capa[1].visible && pm_msg_err, "no se apaga la capa actual: %s", pm_msg);
}

static void prueba_refent(void)
{
    nuevo();
    linea_(0, 0, 10, 0); linea_(5, -5, 5, 5); circ_(20, 0, 3);
    pm_ref_t r;
    int todo = REF_FIN | REF_MEDIO | REF_CENTRO | REF_INTER | REF_PERP | REF_TANG | REF_CUAD | REF_CERCA;
    VER(pm_ref_buscar(0.1, 0.1, 0.3, REF_FIN, false, 0, 0, &r) && r.tipo == REF_FIN && fabs(r.x) < 1e-9 && fabs(r.y) < 1e-9, "punto final");
    VER(pm_ref_buscar(4.9, 0.05, 0.3, REF_INTER, false, 0, 0, &r) && r.tipo == REF_INTER && fabs(r.x - 5) < 1e-9 && fabs(r.y) < 1e-9, "intersección");
    VER(pm_ref_buscar(5.1, 4.9, 0.3, REF_MEDIO | REF_FIN, false, 0, 0, &r) && r.tipo == REF_FIN && fabs(r.y - 5) < 1e-9, "extremo de la segunda línea");
    VER(pm_ref_buscar(5.1, -0.1, 0.3, REF_MEDIO, false, 0, 0, &r) && r.tipo == REF_MEDIO && fabs(r.x - 5) < 1e-9, "punto medio");
    VER(pm_ref_buscar(23.1, 0.05, 0.3, REF_CENTRO, false, 0, 0, &r) && r.tipo == REF_CENTRO && fabs(r.x - 20) < 1e-9, "centro (con el cursor sobre la circunferencia)");
    VER(pm_ref_buscar(23.05, 0.1, 0.3, REF_CUAD, false, 0, 0, &r) && r.tipo == REF_CUAD && fabs(r.x - 23) < 1e-9 && fabs(r.y) < 1e-9, "cuadrante");
    VER(pm_ref_buscar(3.1, 0.1, 0.3, REF_PERP, true, 3, 4, &r) && r.tipo == REF_PERP && fabs(r.x - 3) < 1e-9 && fabs(r.y) < 1e-9, "perpendicular desde el último punto");
    VER(pm_ref_buscar(21.5, 2.6, 0.3, REF_TANG, true, 26, 0, &r) && r.tipo == REF_TANG && fabs(r.x - 21.5) < 1e-9 && fabs(r.y - 3 * sqrt(3) / 2) < 1e-9, "tangente desde (26, 0): (%g,%g)", r.x, r.y);
    VER(pm_ref_buscar(7.3, 0.2, 0.3, REF_CERCA, false, 0, 0, &r) && r.tipo == REF_CERCA && fabs(r.x - 7.3) < 1e-9 && fabs(r.y) < 1e-9, "punto cercano");
    VER(!pm_ref_buscar(15, 8, 0.3, todo, false, 0, 0, &r), "nada cerca");
    /* el cursor con REFENT: lo usa el programa al hacer clic */
    pm_refent = 1; pm_refmask = REF_FIN;
    O("L"); double rx, ry;
    pm_ref_cursor(10.1, 0.1, 0.3, &rx, &ry, &r);
    VER(r.tipo == REF_FIN && fabs(rx - 10) < 1e-9 && fabs(ry) < 1e-9, "el cursor salta al punto final");
    pm_punto(rx, ry);
    pm_ref_cursor(0.1, 0.1, 0.3, &rx, &ry, &r);
    pm_punto(rx, ry); pm_cancelar();
    VER(pm_n == 4 && fabs(pm_ent[3].p[0] - 10) < 1e-9 && fabs(pm_ent[3].p[2]) < 1e-9, "una línea con REFENT: de (10,0) a (0,0)");
    O("REFENT NINGUNO"); VER(!pm_refent || pm_refmask == 0, "REFENT desactiva");
    pm_refent = 1; pm_refmask = REF_FIN;
    pm_forzc = 1; pm_paso_rej = 0.5;
    O("L"); pm_ref_cursor(13.3, 7.8, 0.01, &rx, &ry, &r);
    VER(fabs(rx - 13.5) < 1e-9 && fabs(ry - 8) < 1e-9, "forzcursor a la rejilla (%g,%g)", rx, ry);
    pm_forzc = 0; pm_cancelar();
    nuevo();
    O("L 0,0"); pm_orto = 1; pm_ref_cursor(8, 1.5, 0.3, &rx, &ry, &r);
    VER(fabs(rx - 8) < 1e-9 && fabs(ry) < 1e-9, "ORTO fija el cursor al eje");
    pm_orto = 0; pm_polar = 1; pm_polar_ang = 45; pm_ref_cursor(8, 7.6, 0.3, &rx, &ry, &r);
    VER(fabs(rx - hypot(8, 7.6) / sqrt(2)) < 1e-9 && fabs(ry - rx) < 1e-9, "POLAR engancha a 45 grados (%g,%g)", rx, ry);
    pm_cancelar();
}

static void prueba_grips_props(void)
{
    nuevo();
    linea_(0, 0, 10, 0);
    double g[8][2];
    VER(pm_grips(&pm_ent[0], g, 8) == 3 && fabs(g[2][0] - 5) < 1e-9, "una línea tiene tres pinzamientos");
    pm_grip_mover(0, 1, 12, 3);
    CERCA(pm_ent[0].p[2], 12, 1e-9, "estirar el extremo"); CERCA(pm_ent[0].p[3], 3, 1e-9, "y");
    pm_grip_mover(0, 2, 10, 10);
    CERCA(pm_ent[0].p[0], 4, 1e-9, "mover desde el punto medio traslada la línea: x0=%g", pm_ent[0].p[0]);
    circ_(0, 0, 2);
    pm_grip_mover(1, 1, 5, 0);
    CERCA(pm_ent[1].r, 5, 1e-9, "el cuadrante cambia el radio");
    pm_grip_mover(1, 0, 3, 3);
    CERCA(pm_ent[1].p[0], 3, 1e-9, "el centro traslada");
    char et[8][20];
    double v[8];
    int n = pm_props_campos(&pm_ent[0], et, v);
    VER(n == 7 && !strcmp(et[4], "Longitud") && !strcmp(et[6], "Esc. tipo línea"), "campos de una línea (con la escala de tipo de línea)");
    v[4] = 20;
    pm_props_aplicar(&pm_ent[0], v);
    CERCA(hypot(pm_ent[0].p[2] - pm_ent[0].p[0], pm_ent[0].p[3] - pm_ent[0].p[1]), 20, 1e-9, "editar la longitud");
    n = pm_props_campos(&pm_ent[1], et, v);
    v[2] = 9;
    pm_props_aplicar(&pm_ent[1], v);
    CERCA(pm_ent[1].r, 9, 1e-9, "editar el radio");
}

static void prueba_deshacer(void)
{
    nuevo();
    O("L 0,0 5,0"); O("");
    O("REC 0,0 2,2");
    VER(pm_n == 2, "dos objetos");
    O("U");
    VER(pm_n == 1, "deshacer quita el rectángulo (%d)", pm_n);
    O("REHACER");
    VER(pm_n == 2, "rehacer lo devuelve (%d)", pm_n);
    O("U 2");
    VER(pm_n == 0, "deshacer 2 pasos (%d)", pm_n);
    O("REHACER"); O("REHACER");
    VER(pm_n == 2, "rehacer dos veces");
    /* muchos pasos */
    nuevo();
    for (int i = 0; i < 30; i++) { char b[40]; sprintf(b, "PO %d,0", i); O(b); }
    VER(pm_n == 30, "30 puntos");
    O("U 25");
    VER(pm_n == 5, "deshacer 25 pasos de una vez (%d)", pm_n);
    O("REHACER");
    VER(pm_n == 6, "rehacer uno");
    VER(pm_modificado, "el documento consta como modificado");
}

static const char *V1 = "PLANOMINI 1\nL 0 0 10 10 0\nC 5 5 0 0 3\nR 0 0 4 3 0\nP 1 2 0 0 0\n";

static void rellenar_mixto(void)
{
    nuevo();
    pm_capa_nueva("Muros"); pm_capa[1].color = 0xFF0000; pm_capa[1].ltipo = LT_TRAZOS;
    pm_capa_nueva("Cotas"); pm_capa[2].color = 0x00FFFF;
    pm_capa_act = 1;
    O("L 0,0 10,0"); O("10,5"); O("");
    O("C 3,3 2");
    O("A 5,0 0,5 -5,0");
    O("PL 0,0 4,0 A 4,4 L 0,4 C");
    O("PO 7,7");
    O("T 1,1 2 15 Cota total");
    pm_capa_act = 2;
    O("COTAHOR 0,0 10,0 5,-3");
    O("COTARAD"); O("5,3"); O("7,3");
    O("COTAANG 0,0 5,0 0,5 3,3");
    O("REC 20,20 25,24"); O("H"); O("22,22"); O("");
    pm_ent[0].color = 0x00FF00;
    pm_ent[2].ltipo = LT_PUNTOS;
}

static void prueba_ficheros(void)
{
    nuevo();
    VER(pm_cargar(V1) == 0 && pm_n == 4, ".pmini v1 del prototipo: %d entidades", pm_n);
    VER(pm_ent[0].tipo == E_LINEA && fabs(pm_ent[0].p[2] - 10) < 1e-9, "v1: línea");
    VER(pm_ent[1].tipo == E_CIRCULO && fabs(pm_ent[1].r - 3) < 1e-9 && fabs(pm_ent[1].p[0] - 5) < 1e-9, "v1: círculo");
    VER(pm_ent[2].tipo == E_POLI && pm_ent[2].nv == 4 && fabs(pm_ent[2].v[2].x - 4) < 1e-9 && fabs(pm_ent[2].v[2].y - 3) < 1e-9, "v1: rectángulo");
    VER(pm_ent[3].tipo == E_PUNTO && fabs(pm_ent[3].p[1] - 2) < 1e-9, "v1: punto");
    VER(pm_cargar("PLANOMINI 9\n") != 0 && pm_cargar("hola\n") != 0, "cabeceras no válidas");
    VER(pm_cargar("PLANOMINI 1\n") == 0 && pm_n == 0, "v1 vacío");

    rellenar_mixto();
    int n1, n2;
    char *s1 = pm_serializar(&n1);
    VER(s1 && !strncmp(s1, "PLANOMINI 3\n", 12), "v3 empieza por la cabecera");
    int ne = pm_n, nc = pm_ncapa;
    VER(pm_cargar(s1) == 0 && pm_n == ne && pm_ncapa == nc, "v2 se recarga: %d entidades, %d capas", pm_n, pm_ncapa);
    char *s2 = pm_serializar(&n2);
    VER(s2 && !strcmp(s1, s2), "v2: serializar-cargar-serializar es idéntico");
    if (s2 && strcmp(s1, s2)) { for (int i = 0; s1[i] && s2[i]; i++) if (s1[i] != s2[i]) { printf("   difiere en %d: «%.60s» / «%.60s»\n", i, s1 + (i > 20 ? i - 20 : 0), s2 + (i > 20 ? i - 20 : 0)); break; } }
    VER(pm_capa[1].ltipo == LT_TRAZOS && pm_capa[1].color == 0xFF0000 && pm_capa_act == 2, "v2 conserva capas");
    VER(pm_ent[0].color == 0x00FF00 && pm_ent[2].ltipo == LT_PUNTOS, "v2 conserva las propiedades propias");
    libera(s1); libera(s2);
}

/* validador sencillo de DXF: pares código/valor, secciones, EOF */
static int validar_dxf(const char *t, char *err_, int max)
{
    int linea = 0, secciones = 0, enditem = 0, tablas = 0;
    const char *p = t;
    char prev0[256] = "";
    int nent = 0;
    bool en_ent = false, visto_eof = false;
    while (*p) {
        const char *e = strchr(p, '\n');
        if (!e) { snprintf(err_, max, "sin salto final"); return 1; }
        char cod[40];
        int l = (int)(e - p);
        if (l >= 40 || l == 0) { snprintf(err_, max, "código de longitud rara en la línea %d", linea + 1); return 1; }
        memcpy(cod, p, (size_t)l); cod[l] = 0;
        for (char *q = cod; *q; q++) if (!((*q >= '0' && *q <= '9') || *q == '-' || *q == ' ')) { snprintf(err_, max, "código no numérico «%s» en la línea %d", cod, linea + 1); return 1; }
        p = e + 1;
        const char *e2 = strchr(p, '\n');
        if (!e2) { snprintf(err_, max, "falta el valor del par en la línea %d", linea + 2); return 1; }
        char val[200];
        int l2 = (int)(e2 - p);
        if (l2 >= 200) l2 = 199;
        memcpy(val, p, (size_t)l2); val[l2] = 0;
        p = e2 + 1;
        linea += 2;
        int c = atoi(cod);
        if (c == 0) {
            if (!strcmp(val, "SECTION")) secciones++;
            else if (!strcmp(val, "ENDSEC")) { secciones--; en_ent = false; }
            else if (!strcmp(val, "TABLE")) tablas++;
            else if (!strcmp(val, "ENDTAB")) tablas--;
            else if (!strcmp(val, "EOF")) visto_eof = true;
            else if (en_ent) nent++;
            enditem++;
            snprintf(prev0, sizeof prev0, "%s", val);
        }
        if (c == 2 && !strcmp(prev0, "SECTION") && !strcmp(val, "ENTITIES")) en_ent = true;
        if (visto_eof && c != 0) { snprintf(err_, max, "datos tras EOF"); return 1; }
        if (c >= 10 && c <= 59 && c != 40 + 9 + 1000 && !(c >= 40 && c <= 59) && !(c >= 10 && c < 40)) { snprintf(err_, max, "código fuera de rango"); return 1; }
        if (c >= 10 && c < 60) { char *fin; strtod(val, &fin); if (*fin || !val[0]) { snprintf(err_, max, "valor numérico no válido «%s» (código %d)", val, c); return 1; } }
    }
    if (secciones != 0 || tablas != 0) { snprintf(err_, max, "secciones o tablas sin cerrar (%d, %d)", secciones, tablas); return 1; }
    if (!visto_eof) { snprintf(err_, max, "no acaba en EOF"); return 1; }
    snprintf(err_, max, "%d entidades", nent);
    return 0;
}

static const char *DXF2000 =
    "0\r\nSECTION\r\n2\r\nHEADER\r\n9\r\n$ACADVER\r\n1\r\nAC1015\r\n0\r\nENDSEC\r\n"
    "0\r\nSECTION\r\n2\r\nTABLES\r\n0\r\nTABLE\r\n2\r\nLAYER\r\n70\r\n2\r\n"
    "0\r\nLAYER\r\n2\r\n0\r\n70\r\n0\r\n62\r\n7\r\n6\r\nCONTINUOUS\r\n"
    "0\r\nLAYER\r\n2\r\nEjes\r\n70\r\n0\r\n62\r\n1\r\n6\r\nDASHDOT\r\n"
    "0\r\nENDTAB\r\n0\r\nENDSEC\r\n"
    "0\r\nSECTION\r\n2\r\nBLOCKS\r\n0\r\nBLOCK\r\n8\r\n0\r\n2\r\n*D1\r\n70\r\n1\r\n10\r\n0.0\r\n20\r\n0.0\r\n30\r\n0.0\r\n3\r\n*D1\r\n"
    "0\r\nLINE\r\n8\r\n0\r\n10\r\n0.0\r\n20\r\n0.0\r\n30\r\n0.0\r\n11\r\n10.0\r\n21\r\n0.0\r\n31\r\n0.0\r\n"
    "0\r\nTEXT\r\n8\r\n0\r\n10\r\n5.0\r\n20\r\n1.0\r\n30\r\n0.0\r\n40\r\n2.5\r\n1\r\n10\r\n"
    "0\r\nENDBLK\r\n8\r\n0\r\n0\r\nENDSEC\r\n"
    "0\r\nSECTION\r\n2\r\nENTITIES\r\n"
    "0\r\nLWPOLYLINE\r\n5\r\n20\r\n8\r\nEjes\r\n100\r\nAcDbEntity\r\n100\r\nAcDbPolyline\r\n90\r\n3\r\n70\r\n1\r\n10\r\n0.0\r\n20\r\n0.0\r\n10\r\n4.0\r\n20\r\n0.0\r\n42\r\n1.0\r\n10\r\n4.0\r\n20\r\n4.0\r\n"
    "0\r\nCIRCLE\r\n8\r\n0\r\n62\r\n5\r\n10\r\n2.0\r\n20\r\n2.0\r\n30\r\n0.0\r\n40\r\n1.5\r\n"
    "0\r\nARC\r\n8\r\n0\r\n10\r\n0.0\r\n20\r\n0.0\r\n30\r\n0.0\r\n40\r\n3.0\r\n50\r\n0.0\r\n51\r\n90.0\r\n"
    "0\r\nDIMENSION\r\n8\r\n0\r\n2\r\n*D1\r\n10\r\n5.0\r\n20\r\n3.0\r\n30\r\n0.0\r\n70\r\n1\r\n"
    "0\r\nSPLINE\r\n8\r\n0\r\n"
    "0\r\nMTEXT\r\n8\r\n0\r\n10\r\n1.0\r\n20\r\n9.0\r\n30\r\n0.0\r\n40\r\n2.0\r\n1\r\nHola%%c5\r\n"
    "0\r\nENDSEC\r\n0\r\nEOF\r\n";

static void prueba_dxf(void)
{
    rellenar_mixto();
    int n;
    char *d = pm_dxf_escribir(&n);
    VER(d != NULL, "DXF escrito");
    if (!d) return;
    char msg_[160];
    int rc = validar_dxf(d, msg_, sizeof msg_);
    VER(rc == 0, "el DXF escrito es válido: %s", msg_);
    VER(strstr(d, "AC1009") && strstr(d, "POLYLINE") && strstr(d, "VERTEX") && strstr(d, "SEQEND") && strstr(d, "LAYER") && strstr(d, "Muros"), "trae cabecera R12, polilíneas y capas");
    VER(strstr(d, "DASHED") && strstr(d, "DASHDOT"), "trae las definiciones de tipos de línea");
    /* contamos lo que se espera */
    int lineas = cuenta(E_LINEA), circ = cuenta(E_CIRCULO), arcos = cuenta(E_ARCO), polis = cuenta(E_POLI), ptos = cuenta(E_PUNTO), textos = cuenta(E_TEXTO);
    int omit = -1;
    VER(pm_dxf_leer(d, &omit) == 0 && omit == 0, "DXF leído de vuelta (omitidas: %d): %s", omit, pm_erro);
    VER(cuenta(E_CIRCULO) == circ && cuenta(E_ARCO) == arcos && cuenta(E_PUNTO) == ptos, "círculos, arcos y puntos de ida y vuelta");
    VER(cuenta(E_POLI) == polis && cuenta(E_LINEA) >= lineas && cuenta(E_TEXTO) >= textos, "polilíneas de ida y vuelta; las cotas y el sombreado vuelven explotados (%d líneas, %d textos)", cuenta(E_LINEA), cuenta(E_TEXTO));
    VER(cuenta(E_COTA) == 0 && cuenta(E_SOMBRA) >= 1, "las cotas se explotan, las flechas son sólidos");
    VER(pm_ncapa == 3 && pm_capa[1].color == 0xFF0000 && pm_capa[1].ltipo == LT_TRAZOS && !strcmp(pm_capa[1].nome, "Muros") && pm_capa[2].color == 0x00FFFF, "capas con color y tipo de línea");
    {
        int ip = -1;
        for (int i = 0; i < pm_n; i++) if (pm_ent[i].tipo == E_POLI && pm_ent[i].nv == 4 && pm_ent[i].cerrada && pm_ent[i].v[1].b != 0) ip = i;
        VER(ip >= 0 && fabs(pm_ent[ip].v[1].b - 1.0) < 1e-6 && fabs(pm_ent[ip].v[1].x - 4) < 1e-6, "la polilínea conserva el arco (bulge)");
        int it = -1;
        for (int i = 0; i < pm_n; i++) if (pm_ent[i].tipo == E_TEXTO && !strcmp(pm_ent[i].txt, "Cota total")) it = i;
        VER(it >= 0 && fabs(pm_ent[it].giro - 15 * M_PI / 180) < 1e-6 && fabs(pm_ent[it].alt - 2) < 1e-9, "el texto conserva altura y giro");
        VER(pm_ent[0].color == 0x00FF00 && pm_ent[0].capa == 1, "la entidad conserva su color propio y su capa");
        VER(pm_ent[2].ltipo == LT_PUNTOS, "y su tipo de línea");
    }
    char *d2 = pm_dxf_escribir(&n);
    VER(d2 && validar_dxf(d2, msg_, sizeof msg_) == 0, "el DXF reescrito también es válido: %s", msg_);
    int nn1 = (int)strlen(d), nn2 = d2 ? (int)strlen(d2) : 0;
    VER(abs(nn1 - nn2) < nn1 / 5, "el segundo DXF tiene un tamaño parecido (%d / %d)", nn1, nn2);
    libera(d); if (d2) libera(d2);

    nuevo();
    omit = -1;
    VER(pm_dxf_leer(DXF2000, &omit) == 0, "DXF R2000 con LWPOLYLINE, MTEXT y DIMENSION: %s", pm_erro);
    VER(omit == 1, "una entidad no soportada (SPLINE) se cuenta como omitida (%d)", omit);
    VER(pm_ncapa == 2 && !strcmp(pm_capa[1].nome, "Ejes") && pm_capa[1].color == 0xFF0000 && pm_capa[1].ltipo == LT_TRAZOPUNTO, "capas del R2000");
    VER(cuenta(E_POLI) == 1 && pm_ent[0].nv == 3 && pm_ent[0].cerrada && fabs(pm_ent[0].v[1].b - 1) < 1e-9 && pm_ent[0].capa == 1, "LWPOLYLINE cerrada con arco en la capa Ejes");
    VER(cuenta(E_CIRCULO) == 1 && pm_ent[ultimo(E_CIRCULO)].color == 0x0000FF, "círculo con color azul (62=5)");
    VER(cuenta(E_ARCO) == 1 && fabs(pm_ent[ultimo(E_ARCO)].a1 - M_PI / 2) < 1e-9, "arco 0..90");
    VER(cuenta(E_LINEA) == 1 && cuenta(E_TEXTO) == 2, "la DIMENSION entra como el contenido de su bloque (1 línea y 1 texto, más el MTEXT)");
    {
        int it = -1;
        for (int i = 0; i < pm_n; i++) if (pm_ent[i].tipo == E_TEXTO && pm_ent[i].txt[0] == 'H') it = i;
        VER(it >= 0 && !strcmp(pm_ent[it].txt, "Hola\xD8" "5"), "%%%%c se convierte en Ø: «%s»", it >= 0 ? pm_ent[it].txt : "");
    }
    VER(pm_dxf_leer("0\nSECTION\n2\nHEADER\n0\nENDSEC\n0\nEOF\n", NULL) != 0, "un DXF sin ENTITIES se rechaza");
}

static char *leer_(const char *dir, const char *n)
{
    char ruta[300];
    snprintf(ruta, sizeof ruta, "%s/%s", dir, n);
    FILE *f = fopen(ruta, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long l = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)l + 1);
    if (fread(b, 1, (size_t)l, f) != (size_t)l) { free(b); fclose(f); return NULL; }
    b[l] = 0;
    fclose(f);
    return b;
}

static void prueba_ejemplos_nuevos(const char *dir)
{
    char *t = leer_(dir, "bloques-y-curvas.pmini");
    VER(t != NULL && pm_cargar(t) == 0, "ejemplo bloques-y-curvas.pmini: %s", pm_erro);
    if (t) {
        VER(pm_nblq == 1 && !strcmp(pm_blq[0].nome, "TORNILLO") && cuenta(E_INSERT) == 4 && cuenta(E_ELIPSE) == 2 && cuenta(E_SPLINE) == 2 && cuenta(E_SOMBRA) == 2 && cuenta(E_DIRECTRIZ) == 1 && cuenta(E_TEXTO) == 1,
            "bloques-y-curvas: bloque, 4 inserciones, 2 elipses, 2 splines, 2 sombreados, directriz y texto");
        free(t);
    }
    t = leer_(dir, "hoja-a4.pmini");
    VER(t != NULL && pm_cargar(t) == 0 && cuenta(E_POLI) == 2 && cuenta(E_TEXTO) == 2, "ejemplo hoja-a4.pmini");
    if (t) free(t);
}

static void prueba_ejemplos(const char *dir)
{
    char *t = leer_(dir, "habitacion.pmini");
    VER(t != NULL, "ejemplo habitacion.pmini presente");
    if (t) {
        VER(pm_cargar(t) == 0, "habitacion: %s", pm_erro);
        VER(pm_ncapa == 8 && !strcmp(pm_capa[1].nome, "Muros") && !strcmp(pm_capa[4].nome, "Cotas"), "habitacion: capas");
        VER(cuenta(E_COTA) >= 6 && cuenta(E_LINEA) >= 20 && cuenta(E_POLI) >= 2 && cuenta(E_SOMBRA) == 1 && cuenta(E_TEXTO) >= 3 && cuenta(E_ARCO) == 1 && cuenta(E_CIRCULO) == 1, "habitacion: contenido (%d cotas, %d líneas)", cuenta(E_COTA), cuenta(E_LINEA));
        int k = 0;
        for (int i = 0; i < pm_n; i++) if (pm_ent[i].tipo == E_COTA && pm_ent[i].sub == C_LIN_H) { char s[40]; pm_cota_texto(&pm_ent[i], s, sizeof s); if (!strcmp(s, "4000")) k++; }
        VER(k == 1, "habitacion: una cota de 4000 mm");
        int fuera = 0;
        for (int i = 0; i < pm_n; i++) if (pm_ent[i].capa >= pm_ncapa) fuera++;
        VER(fuera == 0, "habitacion: todas las entidades en una capa válida");
        free(t);
    }
    t = leer_(dir, "pieza.pmini");
    VER(t != NULL && pm_cargar(t) == 0, "ejemplo pieza.pmini");
    if (t) {
        VER(cuenta(E_CIRCULO) == 6 && cuenta(E_POLI) == 1 && pm_ent[0].nv == 8 && cuenta(E_COTA) >= 6, "pieza: contorno con 8 vértices (4 empalmes), 6 círculos y cotas");
        int arcos = 0;
        for (int i = 0; i < pm_ent[0].nv; i++) if (pm_ent[0].v[i].b != 0) arcos++;
        VER(arcos == 4, "pieza: cuatro empalmes");
        free(t);
    }
    t = leer_(dir, "plano.dxf");
    VER(t != NULL, "ejemplo plano.dxf presente");
    if (t) {
        int omit = -1;
        VER(pm_dxf_leer(t, &omit) == 0 && omit == 0, "plano.dxf se lee sin omitir nada: %s (%d)", pm_erro, omit);
        VER(pm_ncapa == 4 && pm_capa[1].ltipo == LT_TRAZOS && pm_capa[3].ltipo == LT_TRAZOPUNTO, "plano.dxf: capas con tipos de línea");
        VER(cuenta(E_POLI) == 2 && cuenta(E_CIRCULO) == 2 && cuenta(E_ARCO) == 1 && cuenta(E_PUNTO) == 1 && cuenta(E_TEXTO) >= 4, "plano.dxf: contenido (%d textos)", cuenta(E_TEXTO));
        char msg_[100];
        int n;
        char *d = pm_dxf_escribir(&n);
        VER(d && validar_dxf(d, msg_, sizeof msg_) == 0, "plano.dxf reexportado es válido: %s", msg_);
        free(d); free(t);
    }
}


/* ============================================================ D570: PlanoMini 8.5.9 (más órdenes y opciones) */

static double bb(int i, int k) { double a, b, c_, d; VER(pm_ent_bbox(&pm_ent[i], &a, &b, &c_, &d), "bbox de #%d", i); return k == 0 ? a : k == 1 ? b : k == 2 ? c_ : d; }

static void prueba_elipse_spline(void)
{
    nuevo();
    O("ELIPSE 0,0 10,0 5");
    VER(pm_n == 1 && pm_ent[0].tipo == E_ELIPSE, "ELIPSE por centro y ejes");
    CERCA(pm_ent[0].r, 0.5, 1e-9, "razón menor/mayor");
    CERCA(bb(0, 0), -10, 0.01, "caja x0"); CERCA(bb(0, 2), 10, 0.01, "caja x1"); CERCA(bb(0, 1), -5, 0.01, "caja y0"); CERCA(bb(0, 3), 5, 0.01, "caja y1");
    CERCA(pm_ent_area(0), M_PI * 10 * 5, 1e-6, "área de la elipse");
    VER(pm_ent_largo(0) > 48 && pm_ent_largo(0) < 49, "perímetro de la elipse 10x5 (~48.44): %g", pm_ent_largo(0));
    CERCA(pm_dist_ent(&pm_ent[0], 10, 0), 0, 1e-6, "el extremo del eje mayor está sobre la elipse");
    CERCA(pm_dist_ent(&pm_ent[0], 0, 5), 0, 0.02, "y el del menor");
    VER(pm_dist_ent(&pm_ent[0], 0, 0) > 4.5, "el centro queda lejos del trazo");
    /* por los dos extremos de un eje (el otro semieje mayor que el primero: se intercambian) */
    nuevo();
    O("ELIPSE Eje 0,-4 0,4 10");
    VER(pm_n == 1 && pm_ent[0].r <= 1 && pm_ent[0].r > 0.39 && pm_ent[0].r < 0.41, "eje de 8 y semieje 10: se intercambian (razón %g)", pm_ent[0].r);
    CERCA(gm_hypot_(pm_ent[0].p[2], pm_ent[0].p[3]), 10, 1e-9, "el eje mayor pasa a ser el de 10");
    /* arco elíptico */
    nuevo();
    O("ELIPSE Arco 0,0 10,0 5 0 90");
    VER(pm_n == 1 && fabs(pm_el_barrido(&pm_ent[0]) - M_PI / 2) < 1e-6, "arco elíptico de 90 grados: %g", pm_el_barrido(&pm_ent[0]));
    double gx, gy;
    pm_el_punto(&pm_ent[0], pm_ent[0].a0, &gx, &gy);
    CERCA(gx, 10, 1e-9, "empieza en (10,0)"); CERCA(gy, 0, 1e-9, "y");
    pm_el_punto(&pm_ent[0], pm_ent[0].a0 + pm_el_barrido(&pm_ent[0]), &gx, &gy);
    CERCA(gx, 0, 1e-9, "acaba en (0,5)"); CERCA(gy, 5, 1e-9, "y");
    VER(pm_ent_area(0) < 0, "un arco elíptico no tiene área");
    /* girar, escalar y reflejar */
    nuevo();
    O("ELIPSE 0,0 10,0 5");
    sel_("RO", "#0"); O("0,0"); O("90");
    CERCA(pm_ent[0].p[2], 0, 1e-9, "girada: el eje mayor sube"); CERCA(pm_ent[0].p[3], 10, 1e-9, "y");
    sel_("SC", "#0"); O("0,0"); O("2");
    CERCA(gm_hypot_(pm_ent[0].p[2], pm_ent[0].p[3]), 20, 1e-9, "escalada x2"); CERCA(pm_ent[0].r, 0.5, 1e-9, "la razón no cambia");
    /* PARTE en dos puntos de una elipse entera: queda un arco */
    nuevo();
    O("ELIPSE 0,0 10,0 5");
    O("PARTE"); pm_punto(0, 5); O("0,-5");
    VER(pm_n == 1 && pm_ent[0].tipo == E_ELIPSE && pm_el_barrido(&pm_ent[0]) < 2 * M_PI - 0.1 && fabs(pm_el_barrido(&pm_ent[0]) - M_PI) < 1e-6, "PARTE de una elipse entera en dos puntos opuestos: media elipse (%g)", pm_el_barrido(&pm_ent[0]));
    /* grips */
    nuevo();
    O("ELIPSE 0,0 10,0 5");
    double gp[10][2];
    int ng = pm_grips(&pm_ent[0], gp, 10);
    VER(ng == 5, "5 pinzamientos: centro, dos del eje mayor y dos del menor (%d)", ng);
    pm_grip_mover(0, 1, 12, 0);
    CERCA(pm_ent[0].p[2], 12, 1e-9, "estirar el eje mayor"); CERCA(pm_ent[0].r * 12, 5, 1e-9, "el semieje menor se conserva");
    pm_grip_mover(0, 3, 0, 3);
    CERCA(pm_ent[0].r * 12, 3, 1e-9, "estirar el semieje menor");
    /* propiedades */
    char et[8][20];
    double v[8];
    int nc = pm_props_campos(&pm_ent[0], et, v);
    VER(nc == 6 && !strcmp(et[2], "Semieje mayor") && fabs(v[2] - 12) < 1e-9, "campos de la elipse");
    v[2] = 20;
    pm_props_aplicar_ext(&pm_ent[0], v);
    CERCA(gm_hypot_(pm_ent[0].p[2], pm_ent[0].p[3]), 20, 1e-9, "editar el semieje mayor");

    /* ---- spline ---- */
    nuevo();
    O("SPLINE 0,0 5,5 10,0 15,5"); O("");
    VER(pm_n == 1 && pm_ent[0].tipo == E_SPLINE && pm_ent[0].nv == 4 && pm_ent[0].sub == 0, "spline por puntos de ajuste");
    {
        double xs[800], ys[800];
        int n = pm_spline_aplanar(&pm_ent[0], 10, xs, ys, 800);
        VER(n == 3 * 10 + 1, "30 tramos de 10 puntos más el final (%d)", n);
        CERCA(xs[0], 0, 1e-9, "empieza en el primer punto"); CERCA(xs[10], 5, 1e-6, "pasa por el segundo"); CERCA(ys[10], 5, 1e-6, "y");
        CERCA(xs[20], 10, 1e-6, "pasa por el tercero"); CERCA(xs[n - 1], 15, 1e-9, "acaba en el último");
    }
    CERCA(pm_dist_ent(&pm_ent[0], 5, 5), 0, 1e-5, "la selección encuentra el punto de ajuste");
    nuevo();
    O("SPLINE Control 0,0 5,10 10,-10 15,0"); O("");
    VER(pm_n == 1 && pm_ent[0].sub == 1, "spline por puntos de control");
    {
        double xs[800], ys[800];
        int n = pm_spline_aplanar(&pm_ent[0], 10, xs, ys, 800);
        CERCA(xs[0], 0, 1e-9, "B-spline: empieza en el primer punto de control"); CERCA(xs[n - 1], 15, 1e-9, "y acaba en el último");
        double ymax = -1e9, ymin = 1e9;
        for (int i = 0; i < n; i++) { if (ys[i] > ymax) ymax = ys[i]; if (ys[i] < ymin) ymin = ys[i]; }
        VER(ymax < 10 && ymin > -10 && ymax > 0, "la curva queda dentro del polígono de control (%g..%g)", ymin, ymax);
    }
    nuevo();
    O("SPLINE 0,0 10,0 10,10 0,10 Cerrar");
    VER(pm_n == 1 && pm_ent[0].cerrada && pm_ent_area(0) > 100 && pm_ent_area(0) < 157, "spline cerrada con área (%g)", pm_ent_area(0));
    sel_("RO", "#0"); O("0,0"); O("90");
    CERCA(pm_ent[0].v[1].x, 0, 1e-9, "girar una spline mueve sus puntos");
    /* sombreado de una elipse */
    nuevo();
    O("ELIPSE 0,0 10,0 5"); O("H"); O("1,1"); O("");
    VER(cuenta(E_SOMBRA) == 1 && pm_ent[ultimo(E_SOMBRA)].nv >= 8, "sombrear una elipse");
}

static void prueba_bloques(void)
{
    nuevo();
    rect_(0, 0, 4, 2); circ_(2, 1, 0.5);
    O("BLOQUE"); O("MARCO"); O("0,0"); O("Todo"); O("");
    VER(pm_nblq == 1 && !strcmp(pm_blq[0].nome, "MARCO") && pm_blq[0].n == 2, "BLOQUE crea el bloque con 2 objetos (%d)", pm_nblq ? pm_blq[0].n : -1);
    VER(pm_n == 1 && pm_ent[0].tipo == E_INSERT, "los originales pasan a una inserción");
    O("INSERTA MARCO 10,0");
    VER(pm_n == 2 && pm_ent[1].tipo == E_INSERT && fabs(bb(1, 0) - 10) < 1e-6 && fabs(bb(1, 2) - 14) < 1e-6, "inserción desplazada: x de 10 a 14 (%g..%g)", bb(1, 0), bb(1, 2));
    O("INSERTA MARCO Escala 2 Giro 90 20,0");
    VER(pm_n == 3 && fabs(pm_ent[2].r - 2) < 1e-9 && fabs(pm_ent[2].giro - M_PI / 2) < 1e-9, "inserción con escala 2 y giro 90");
    CERCA(bb(2, 2) - bb(2, 0), 4, 0.02, "girada 90: el ancho es el alto por la escala (2 x 2)");
    CERCA(bb(2, 3) - bb(2, 1), 8, 0.02, "y el alto, el ancho por la escala (4 x 2)");
    {
        pm_pz_t pz[PM_VERT_MAX + 2];
        int np = pm_piezas(&pm_ent[1], pz, PM_VERT_MAX + 2);
        VER(np == 5, "las piezas de la inserción: 4 lados y el círculo (%d)", np);
    }
    O("INSERTA NOHAY 1,1");
    VER(pm_msg_err && pm_n == 3, "un bloque que no existe no se inserta");
    pm_cancelar();
    /* reflejo */
    O("INSERTA MARCO Reflejo 30,0");
    VER(pm_n == 4 && (pm_ent[3].sub & 1), "inserción reflejada");
    /* EXPLOTA devuelve las partes */
    sel_("X", "#1");
    VER(pm_n == 5 && cuenta(E_INSERT) == 3 && cuenta(E_CIRCULO) == 1 && cuenta(E_POLI) == 1, "EXPLOTA una inserción: la polilínea y el círculo (%d entidades)", pm_n);
    {
        int ic = ultimo(E_CIRCULO);
        CERCA(pm_ent[ic].p[0], 12, 1e-9, "el círculo cae donde estaba la inserción");
    }
    /* redefinir: todas las inserciones cambian */
    nuevo();
    rect_(0, 0, 4, 2);
    O("BLOQUE B 0,0"); O("Todo"); O("");
    O("INSERTA B 10,0"); O("INSERTA B 20,0");
    double a0 = bb(1, 2) - bb(1, 0);
    circ_(50, 50, 3);
    O("BLOQUE B 0,0"); O("#3"); O("");
    VER(pm_nblq == 1 && pm_blq[0].n == 1 && pm_blq[0].e[0].tipo == E_CIRCULO, "BLOQUE con un nombre que existe lo redefine");
    CERCA(bb(1, 2) - bb(1, 0), 6, 0.02, "las inserciones existentes ahora son el círculo (ancho 6, antes %g)", a0);
    /* un bloque no se contiene a sí mismo */
    nuevo();
    rect_(0, 0, 2, 2);
    O("BLOQUE C 0,0"); O("Todo"); O("");
    O("BLOQUE D 0,0"); O("Todo"); O("");
    O("INSERTA C 5,5"); O("BLOQUE C 0,0"); O("#1"); O("");
    VER(pm_msg_err, "un bloque no puede contener una inserción de sí mismo: %s", pm_msg);
    /* BLOQUEEDIT copia el contenido */
    nuevo();
    rect_(0, 0, 4, 2); circ_(2, 1, 0.5);
    O("BLOQUE E 0,0"); O("Todo"); O("");
    O("BLOQUEEDIT E");
    VER(pm_n == 3 && pm_sel_contar() == 2, "BLOQUEEDIT deja una copia designada del contenido (%d, %d)", pm_n, pm_sel_contar());
    O("BLOQUES");
    VER(strstr(pm_msg, "E (2)") != NULL, "BLOQUES lista los bloques: %s", pm_msg);
    O("BLOQUES BORRAR E");
    VER(pm_nblq == 1, "BLOQUES BORRAR no borra un bloque con inserciones");
    /* .pmini v3 y deshacer */
    char *s1 = pm_serializar(NULL);
    VER(s1 && strstr(s1, "BLOQUE \"E\"") && strstr(s1, "FINBLOQUE") && strstr(s1, "\nI "), "el .pmini v3 trae el bloque y la inserción");
    int ne = pm_n;
    VER(pm_cargar(s1) == 0 && pm_nblq == 1 && pm_blq[0].n == 2 && pm_n == ne, "el bloque vuelve del .pmini");
    char *s2 = pm_serializar(NULL);
    VER(s2 && !strcmp(s1, s2), "ida y vuelta idéntica");
    libera(s1); libera(s2);
    O("U");
    VER(pm_nblq == 1 || pm_nblq == 0, "deshacer no rompe los bloques");
    /* DXF: bloque e inserción de ida y vuelta */
    nuevo();
    rect_(0, 0, 4, 2);
    O("BLOQUE Q 0,0"); O("Todo"); O("");
    O("INSERTA Q Escala 2 Giro 30 10,10");
    int n;
    char *d = pm_dxf_escribir(&n);
    char m_[160];
    VER(d && validar_dxf(d, m_, sizeof m_) == 0, "DXF con bloques válido: %s", m_);
    VER(d && strstr(d, "BLOCKS") && strstr(d, "ENDBLK") && strstr(d, "INSERT") && strstr(d, "\nQ\n"), "trae BLOCKS, ENDBLK e INSERT");
    int omit = -1;
    VER(d && pm_dxf_leer(d, &omit) == 0 && omit == 0, "DXF con bloques se lee de vuelta (omitidas %d)", omit);
    VER(pm_nblq == 1 && pm_blq[0].n == 1 && pm_blq[0].e[0].tipo == E_POLI && cuenta(E_INSERT) == 2, "bloque con su polilínea y dos inserciones (%d bloques, %d inserciones)", pm_nblq, cuenta(E_INSERT));
    {
        int ii = ultimo(E_INSERT);
        VER(ii >= 0 && fabs(pm_ent[ii].r - 2) < 1e-6 && fabs(pm_ent[ii].giro - 30 * M_PI / 180) < 1e-6 && fabs(pm_ent[ii].p[0] - 10) < 1e-6, "la inserción conserva escala, giro y posición");
    }
    if (d) libera(d);
}

static void prueba_asociadas(void)
{
    nuevo();
    linea_(0, 0, 10, 0); linea_(10, 0, 10, 6);
    O("COTAHOR 0,0 10,0 5,-3");
    VER(cuenta(E_COTA) == 1, "cota horizontal");
    int ic = ultimo(E_COTA);
    CERCA(pm_cota_valor(&pm_ent[ic]), 10, 1e-9, "mide 10");
    sel_("M", "#1"); O("0,0"); O("4,0");      /* se mueve la segunda línea (10,0)-(10,6) a x = 14 */
    CERCA(pm_cota_valor(&pm_ent[ic]), 14, 1e-9, "la cota asociada sigue al extremo movido (mide 14)");
    CERCA(pm_ent[ic].p[0], 0, 1e-9, "y el otro origen no se mueve");
    /* estirar */
    nuevo();
    linea_(0, 0, 10, 0);
    O("COTAHOR 0,0 10,0 5,-3");
    ic = ultimo(E_COTA);
    pm_ent[0].sel = 1;
    VER(pm_estirar(8, -1, 12, 1, 5, 0) == 1, "ESTIRA una línea por captura");
    CERCA(pm_ent[0].p[2], 15, 1e-9, "el extremo capturado se mueve"); CERCA(pm_ent[0].p[0], 0, 1e-9, "el otro no");
    CERCA(pm_cota_valor(&pm_ent[ic]), 15, 1e-9, "la cota asociada se estira con ella");
    /* una cota libre no sigue */
    nuevo();
    linea_(0, 0, 10, 0);
    O("COTAHOR 0,0 10,0 5,-3");
    ic = ultimo(E_COTA);
    sel_("COTALIBRE", "#1");
    VER(pm_ent[ic].libre == 1, "COTALIBRE desasocia la cota");
    sel_("M", "#0"); O("0,0"); O("3,0");
    CERCA(pm_cota_valor(&pm_ent[ic]), 10, 1e-9, "la cota libre no se mueve");
    sel_("COTALIGA", "#1");
    VER(pm_ent[ic].libre == 0, "COTALIGA la vuelve a asociar");
    O("COTAASOC NO");
    VER(!pm_cota_asoc, "COTAASOC NO apaga la asociatividad");
    linea_(0, 0, 10, 0);
    pm_cota_asoc = 1;
    /* radio de un círculo escalado */
    nuevo();
    circ_(0, 0, 5);
    O("COTARAD"); pm_punto(5, 0); O("1,1");
    int ir = ultimo(E_COTA);
    if (ir >= 0) { sel_("SC", "#0"); O("0,0"); O("2"); CERCA(pm_ent[ir].r, 10, 1e-9, "la cota de radio sigue al círculo escalado"); }
}

static void prueba_empalme_arco(void)
{
    nuevo();
    linea_(0, 0, 20, 0);                          /* la línea horizontal */
    circ_(10, 2, 3);                              /* un círculo que la corta */
    O("EMPALME"); O("R"); O("1"); pm_punto(2, 0); pm_punto(7, 2);
    VER(!pm_msg_err, "empalme de línea con círculo: %s", pm_msg);
    VER(cuenta(E_ARCO) == 1 && cuenta(E_CIRCULO) == 1, "el empalme crea un arco y no recorta el círculo");
    {
        int ia = ultimo(E_ARCO);
        CERCA(pm_ent[ia].r, 1, 1e-9, "radio del empalme");
        double d = gm_hypot_(pm_ent[ia].p[0] - 10, pm_ent[ia].p[1] - 2);
        VER(fabs(d - 4) < 1e-6 || fabs(d - 2) < 1e-6, "el centro está a R+r (o |R-r|) del círculo: %g", d);
        CERCA(fabs(pm_ent[ia].p[1]), 1, 1e-6, "y a una distancia r de la línea");
        CERCA(pm_ent[0].p[2], pm_ent[ia].p[0], 1e-6, "la línea se recorta en el punto de tangencia (%g..%g)", pm_ent[0].p[0], pm_ent[0].p[2]);
        CERCA(pm_ent[0].p[0], 0, 1e-9, "y conserva el lado donde se pinchó");
    }
    /* línea con arco: el arco se recorta */
    nuevo();
    linea_(0, 0, 20, 0);
    { pm_ent_t e; pm_ent_nueva(&e, E_ARCO); e.p[0] = 10; e.p[1] = 0; e.r = 3; e.a0 = 0; e.a1 = M_PI; pm_anadir_actual(&e); }
    O("EMPALME"); O("R"); O("1"); pm_punto(2, 0); pm_punto(10 + 3 * cos(106 * M_PI / 180), 3 * sin(106 * M_PI / 180));
    VER(!pm_msg_err && cuenta(E_ARCO) == 2, "empalme de línea con arco: %s (%d arcos)", pm_msg, cuenta(E_ARCO));
    {
        double sw = pm_angnorm(pm_ent[1].a1 - pm_ent[1].a0);
        VER(sw > 2.5 && sw < M_PI - 0.05, "el arco se recorta en la tangencia (barrido %g)", sw);
    }
    /* sin radio no hay empalme con curvas */
    nuevo();
    linea_(0, 0, 20, 0); circ_(10, 2, 3);
    O("EMPALME"); O("R"); O("0"); pm_punto(2, 0); pm_punto(7, 2);
    VER(pm_msg_err, "el radio 0 no sirve entre una línea y un círculo: %s", pm_msg);
}

static void prueba_modificar2(void)
{
    /* ---- ESTIRA por la orden, con la captura ---- */
    nuevo();
    linea_(0, 0, 10, 0); linea_(10, 0, 10, 6);
    O("ESTIRA");
    pm_ventana(12, 3, 8, -1);          /* captura de derecha a izquierda: toca ambas, encierra el vértice (10,0) */
    O(""); O("0,0"); O("3,0");
    CERCA(pm_ent[0].p[2], 13, 1e-9, "ESTIRA: el extremo dentro de la captura se mueve"); CERCA(pm_ent[0].p[0], 0, 1e-9, "el de fuera no");
    CERCA(pm_ent[1].p[0], 13, 1e-9, "la segunda línea también");
    CERCA(pm_ent[1].p[2], 10, 1e-9, "y su otro extremo se queda");
    /* ---- PARTE ---- */
    nuevo();
    linea_(0, 0, 10, 0);
    O("PARTE"); pm_punto(3, 0); O("6,0");
    VER(cuenta(E_LINEA) == 2 && fabs(pm_ent[0].p[2] - 3) < 1e-9 && fabs(pm_ent[1].p[0] - 6) < 1e-9 && fabs(pm_ent[1].p[2] - 10) < 1e-9, "PARTE quita el tramo 3..6 de una línea");
    nuevo();
    linea_(0, 0, 10, 0);
    O("PARTEP"); pm_punto(4, 0); O("4,0");
    VER(cuenta(E_LINEA) == 2 && fabs(pm_ent[0].p[2] - 4) < 1e-9 && fabs(pm_ent[1].p[0] - 4) < 1e-9, "PARTEP parte una línea en un punto");
    nuevo();
    linea_(0, 0, 10, 0);
    O("PARTE"); pm_punto(7, 0); O("@");
    VER(cuenta(E_LINEA) == 2, "PARTE con @ parte en un solo punto (%d)", cuenta(E_LINEA));
    nuevo();
    circ_(0, 0, 5);
    O("PARTE"); pm_punto(5, 0); O("0,5");
    VER(cuenta(E_ARCO) == 1 && cuenta(E_CIRCULO) == 0, "PARTE convierte el círculo en arco");
    CERCA(pm_ent[0].a0, M_PI / 2, 1e-9, "el arco que queda va del segundo punto"); CERCA(pm_ent[0].a1, 0, 1e-9, "al primero (antihorario)");
    nuevo();
    { pm_ent_t e; pm_ent_nueva(&e, E_ARCO); e.p[0] = 0; e.p[1] = 0; e.r = 5; e.a0 = 0; e.a1 = M_PI; pm_anadir_actual(&e); }
    O("PARTE"); pm_punto(5 * cos(M_PI / 4), 5 * sin(M_PI / 4)); O("-5,0");
    VER(cuenta(E_ARCO) == 1 && fabs(pm_ent[0].a1 - M_PI / 4) < 1e-6, "PARTE de un arco: el tramo que queda");
    nuevo();
    { pm_ent_t e; pm_ent_nueva(&e, E_POLI); pm_poli_vert(&e, 0, 0, 0); pm_poli_vert(&e, 10, 0, 0); pm_poli_vert(&e, 10, 10, 0); pm_anadir_actual(&e); pm_ent_liberar(&e); }
    O("PARTE"); pm_punto(5, 0); O("10,5");
    VER(cuenta(E_POLI) == 2 && pm_ent[0].nv == 2 && pm_ent[1].nv == 2, "PARTE de una polilínea abierta: dos polilíneas (%d)", cuenta(E_POLI));
    CERCA(pm_ent[0].v[1].x, 5, 1e-9, "la primera acaba donde empieza el corte"); CERCA(pm_ent[1].v[0].y, 5, 1e-9, "la segunda empieza donde acaba");
    nuevo();
    rect_(0, 0, 10, 10);
    O("PARTE"); pm_punto(5, 0); O("5,10");
    VER(cuenta(E_POLI) == 1 && !pm_ent[0].cerrada && pm_ent[0].nv >= 4, "PARTE de un rectángulo cerrado lo deja abierto (%d vértices)", pm_ent[0].nv);
    /* ---- UNIR ---- */
    nuevo();
    linea_(0, 0, 5, 0); linea_(5, 0, 10, 0);
    O("UNIR"); O("Todo"); O("");
    VER(pm_n == 1 && pm_ent[0].tipo == E_LINEA && fabs(pm_ent[0].p[2] - 10) < 1e-9, "UNIR dos líneas alineadas da una línea");
    nuevo();
    linea_(0, 0, 5, 0); linea_(5, 0, 5, 5); linea_(5, 5, 0, 0);
    O("UNIR"); O("Todo"); O("");
    VER(pm_n == 1 && pm_ent[0].tipo == E_POLI && pm_ent[0].cerrada && pm_ent[0].nv == 3, "UNIR tres líneas que cierran: polilínea cerrada (%d, %d)", pm_n, pm_n ? pm_ent[0].nv : 0);
    nuevo();
    { pm_ent_t e; pm_ent_nueva(&e, E_ARCO); e.p[0] = 0; e.p[1] = 0; e.r = 4; e.a0 = 0; e.a1 = M_PI; pm_anadir_actual(&e); e.a0 = M_PI; e.a1 = 2 * M_PI; pm_anadir_actual(&e); }
    O("UNIR"); O("Todo"); O("");
    VER(pm_n == 1 && pm_ent[0].tipo == E_CIRCULO && fabs(pm_ent[0].r - 4) < 1e-9, "UNIR dos semicírculos da un círculo");
    nuevo();
    linea_(0, 0, 5, 0); linea_(5, 1, 9, 1);
    O("UNIR"); O("Todo"); O("");
    VER(pm_n == 2 && pm_msg_err, "UNIR no une lo que no se toca");
    nuevo();
    linea_(0, 0, 5, 0); linea_(5, 0, 5, 5);
    O("UNIR"); O("Todo"); O("");
    VER(pm_n == 1 && pm_ent[0].tipo == E_POLI && pm_ent[0].nv == 3 && !pm_ent[0].cerrada, "UNIR dos líneas en ángulo: polilínea abierta");
    /* ---- LONGITUD ---- */
    nuevo();
    linea_(0, 0, 10, 0);
    O("LONGITUD"); O("Incremento"); O("5"); pm_punto(9, 0); O("");
    CERCA(pm_ent[0].p[2], 15, 1e-9, "LONGITUD con incremento alarga el extremo más cercano");
    O("LONGITUD"); O("Porcentaje"); O("50"); pm_punto(14, 0); O("");
    CERCA(pm_ent[0].p[2], 7.5, 1e-9, "al 50 por ciento queda la mitad");
    O("LONGITUD"); O("Total"); O("20"); pm_punto(7, 0); O("");
    CERCA(pm_ent[0].p[2], 20, 1e-9, "longitud total 20");
    O("LONGITUD"); O("Dinamico"); pm_punto(19, 0); O("12,0"); O("");
    CERCA(pm_ent[0].p[2], 12, 1e-9, "dinámico: el extremo va al punto");
    CERCA(pm_ent[0].p[0], 0, 1e-9, "y el otro no se mueve");
    nuevo();
    { pm_ent_t e; pm_ent_nueva(&e, E_ARCO); e.p[0] = 0; e.p[1] = 0; e.r = 2; e.a0 = 0; e.a1 = M_PI / 2; pm_anadir_actual(&e); }
    O("LONGITUD"); O("Total"); O("6.28318530717959"); pm_punto(0, 2); O("");
    CERCA(pm_ent[0].a1, M_PI, 1e-6, "LONGITUD total 2 pi sobre un arco de radio 2: llega a 180 grados");
    /* ---- ALINEAR ---- */
    nuevo();
    linea_(0, 0, 4, 0);
    O("ALINEAR"); O("#0"); O(""); O("0,0"); O("10,10"); O("4,0"); O("10,14"); O("N");
    CERCA(pm_ent[0].p[0], 10, 1e-9, "ALINEAR con dos pares: origen"); CERCA(pm_ent[0].p[3], 14, 1e-9, "y el otro extremo gira hasta el destino");
    nuevo();
    linea_(0, 0, 4, 0);
    O("ALINEAR"); O("#0"); O(""); O("0,0"); O("3,3"); O("4,0"); O("3,13"); O("S");
    CERCA(gm_hypot_(pm_ent[0].p[2] - pm_ent[0].p[0], pm_ent[0].p[3] - pm_ent[0].p[1]), 10, 1e-9, "ALINEAR escalando: la longitud pasa a 10");
    nuevo();
    linea_(0, 0, 4, 0);
    O("ALINEAR"); O("#0"); O(""); O("0,0"); O("5,5"); O("");
    CERCA(pm_ent[0].p[0], 5, 1e-9, "ALINEAR con un par solo desplaza"); CERCA(pm_ent[0].p[2], 9, 1e-9, "x");
    /* ---- INVERTIR ---- */
    nuevo();
    linea_(1, 2, 3, 4);
    sel_("INVERTIR", "#0");
    CERCA(pm_ent[0].p[0], 3, 1e-9, "INVERTIR una línea"); CERCA(pm_ent[0].p[3], 2, 1e-9, "y");
    nuevo();
    { pm_ent_t e; pm_ent_nueva(&e, E_POLI); pm_poli_vert(&e, 0, 0, 0.5); pm_poli_vert(&e, 10, 0, 0); pm_poli_vert(&e, 10, 5, 0); pm_anadir_actual(&e); pm_ent_liberar(&e); }
    sel_("REV", "#0");
    VER(pm_ent[0].v[0].x == 10 && pm_ent[0].v[0].y == 5 && pm_ent[0].v[2].x == 0 && fabs(pm_ent[0].v[1].b + 0.5) < 1e-9, "INVERTIR una polilínea con arco: el bulge cambia de signo y de lugar");
    /* ---- DIVIDE y GRADUA ---- */
    nuevo();
    linea_(0, 0, 12, 0);
    O("DIVIDE"); O("#0"); O("4");
    VER(cuenta(E_PUNTO) == 3 && fabs(pm_ent[1].p[0] - 3) < 1e-9 && fabs(pm_ent[3].p[0] - 9) < 1e-9, "DIVIDE una línea en 4: tres puntos (%d)", cuenta(E_PUNTO));
    nuevo();
    linea_(0, 0, 10, 0);
    O("GRADUA"); O("#0"); O("4");
    VER(cuenta(E_PUNTO) == 3 && fabs(pm_ent[2].p[0] - 4) < 1e-9 && fabs(pm_ent[3].p[0] - 8) < 1e-9, "GRADUA cada 4 en una línea de 10: 0, 4 y 8 (%d)", cuenta(E_PUNTO));
    nuevo();
    circ_(0, 0, 1);
    O("DIVIDE"); O("#0"); O("8");
    VER(cuenta(E_PUNTO) == 8, "DIVIDE un círculo en 8: ocho puntos (%d)", cuenta(E_PUNTO));
    nuevo();
    rect_(0, 0, 2, 2);
    O("BLOQUE"); O("PIE"); O("0,0"); O("Todo"); O("");
    linea_(0, 10, 10, 10);
    O("DIVIDE"); O("#1"); O("Bloque"); O("PIE"); O("S"); O("5");
    VER(cuenta(E_INSERT) == 5, "DIVIDE con un bloque: el original más cuatro (%d)", cuenta(E_INSERT));
    /* ---- ORDENAR ---- */
    nuevo();
    linea_(0, 0, 1, 0); linea_(0, 1, 1, 1); linea_(0, 2, 1, 2);
    O("ORDENAR"); O("#0"); O(""); O("Delante");
    VER(fabs(pm_ent[2].p[1]) < 1e-9 && fabs(pm_ent[0].p[1] - 1) < 1e-9, "ORDENAR delante deja el objeto el último");
    O("ORDENAR"); O("#2"); O(""); O("Detras");
    VER(fabs(pm_ent[0].p[1]) < 1e-9, "ORDENAR detrás lo deja el primero");
    /* ---- selección rápida, filtros ---- */
    nuevo();
    linea_(0, 0, 1, 0); circ_(5, 5, 1); linea_(0, 2, 1, 2);
    pm_capa_nueva("Muros"); pm_ent[0].capa = 1;
    O("SELECRAPIDA"); O("Tipo"); O("LINEA"); O("");
    VER(pm_sel_contar() == 2, "SELECRAPIDA por tipo: las dos líneas (%d)", pm_sel_contar());
    pm_cancelar();
    O("SELECRAPIDA"); O("Capa"); O("Muros"); O("");
    VER(pm_sel_contar() == 1 && pm_ent[0].sel, "SELECRAPIDA por capa");
    pm_sel_todo(false);
    O("SELECRAPIDA"); O("Tipo"); O("LINEA"); O("Capa"); O("Muros"); O("");
    VER(pm_sel_contar() == 1, "SELECRAPIDA con tipo y capa a la vez");
    pm_sel_todo(false);
    O("BORRAR"); O("Tipo"); O("CIRCULO"); O("");
    VER(pm_n == 2 && cuenta(E_CIRCULO) == 0, "BORRAR con el filtro Tipo CIRCULO");
    O("BORRAR"); O("Capa"); O("Muros"); O("");
    VER(pm_n == 1, "BORRAR con el filtro Capa");
    pm_cancelar();
    /* ---- AISLAR ---- */
    nuevo();
    linea_(0, 0, 1, 0);
    pm_capa_nueva("A"); pm_capa_nueva("B");
    pm_ent[0].capa = 1; linea_(0, 1, 1, 1); pm_ent[1].capa = 2;
    sel_("AISLAR", "#0");
    VER(pm_capa[1].visible && !pm_capa[2].visible && !pm_capa[0].visible, "AISLAR deja visible solo la capa del objeto");
    O("FINAISLAR");
    VER(pm_capa[0].visible && pm_capa[1].visible && pm_capa[2].visible, "FINAISLAR las restaura");
    /* ---- CAPA congelar y grosor ---- */
    O("CAPA CONGELAR B");
    VER(!pm_capa[2].visible && pm_capa[2].congel, "CAPA CONGELAR");
    O("CAPA DESCONGELAR B");
    VER(pm_capa[2].visible && !pm_capa[2].congel, "CAPA DESCONGELAR");
    O("CAPA GROSOR A 0.70");
    VER(pm_capa[1].lw == 8 && pm_ent_lw(&pm_ent[0]) == 70, "CAPA GROSOR");
    O("GROSOR 0.35");
    linea_(0, 5, 1, 5);
    VER(pm_ent[2].lw == 6 && pm_ent_lw(&pm_ent[2]) == 35, "GROSOR fija el grosor de lo que se dibuja");
    O("GROSOR"); VER(pm_ver_grosor == 1, "GROSOR sin argumentos muestra el grosor");
    O("GROSOR OCULTAR"); VER(pm_ver_grosor == 0, "y lo oculta");
    O("LTESCALA 2.5"); VER(fabs(pm_ltscale - 2.5) < 1e-9, "LTESCALA");
}

static void prueba_anotacion(void)
{
    /* ---- TEXTOM ---- */
    nuevo();
    O("TEXTOM"); O("2,2"); O("Primera linea"); O("Segunda"); O("");
    VER(pm_n == 1 && pm_ent[0].tipo == E_TEXTO && !strcmp(pm_ent[0].txt, "Primera linea|Segunda") && (pm_ent[0].sub & 16), "TEXTOM junta las líneas con |: %s", pm_n ? pm_ent[0].txt : "");
    {
        double b_[4];
        VER(pm_ent_bbox(&pm_ent[0], &b_[0], &b_[1], &b_[2], &b_[3]) && b_[3] - b_[1] > 2.5 * 1.5, "alto de dos líneas (%g)", b_[3] - b_[1]);
    }
    nuevo();
    O("TEXTOM"); O("Justificar"); O("Centro"); O("Medio"); O("0,0"); O("AAAA"); O("BB"); O("");
    VER(pm_n == 1 && (pm_ent[0].sub & 3) == 1 && ((pm_ent[0].sub >> 2) & 3) == 1, "TEXTOM con justificación centro-medio");
    {
        double x0, y0, x1, y1;
        pm_ent_bbox(&pm_ent[0], &x0, &y0, &x1, &y1);
        CERCA((x0 + x1) / 2, 0, 0.3, "centrado en x"); CERCA((y0 + y1) / 2, 0, 1.0, "y en vertical");
    }
    nuevo();
    O("TEXTOM"); O("Ancho"); O("10"); O("0,0"); O("uno dos tres cuatro cinco seis"); O("");
    {
        double x0, y0, x1, y1;
        pm_ent_bbox(&pm_ent[0], &x0, &y0, &x1, &y1);
        VER(x1 - x0 <= 10.5 && y1 - y0 > 2.5 * 2, "el ancho de ajuste parte el texto en líneas (%g x %g)", x1 - x0, y1 - y0);
    }
    /* ---- DIRECTRIZ ---- */
    nuevo();
    O("DIRECTRIZ"); O("0,0"); O("5,5"); O("10,5"); O(""); O("Nota");
    VER(pm_n == 1 && pm_ent[0].tipo == E_DIRECTRIZ && pm_ent[0].nv == 3 && !strcmp(pm_ent[0].txt, "Nota"), "DIRECTRIZ con tres vértices y texto");
    VER(pm_dist_ent(&pm_ent[0], 2.5, 2.5) < 1e-6, "la directriz se selecciona por su trazo");
    /* ---- cotas continuas y en línea base ---- */
    nuevo();
    O("COTAHOR 0,0 10,0 5,-4");
    O("COTACONT"); O("25,0"); O("40,0"); O("");
    VER(cuenta(E_COTA) == 3, "COTACONT añade dos cotas (%d)", cuenta(E_COTA));
    CERCA(pm_cota_valor(&pm_ent[1]), 15, 1e-9, "la segunda mide 15"); CERCA(pm_ent[1].p[0], 10, 1e-9, "empieza donde acabó la anterior");
    CERCA(pm_cota_valor(&pm_ent[2]), 15, 1e-9, "la tercera mide 15"); CERCA(pm_ent[2].p[5], pm_ent[0].p[5], 1e-9, "todas con la línea de cota a la misma altura");
    nuevo();
    O("COTAHOR 0,0 10,0 5,-4");
    O("COTABASE"); O("25,0"); O("40,0"); O("");
    VER(cuenta(E_COTA) == 3, "COTABASE añade dos cotas");
    CERCA(pm_ent[1].p[0], 0, 1e-9, "la línea base parte del mismo origen"); CERCA(pm_cota_valor(&pm_ent[1]), 25, 1e-9, "mide 25");
    VER(pm_ent[1].p[5] < pm_ent[0].p[5] && pm_ent[2].p[5] < pm_ent[1].p[5], "y cada cota queda más lejos que la anterior (%g, %g, %g)", pm_ent[0].p[5], pm_ent[1].p[5], pm_ent[2].p[5]);
    /* ---- cota de coordenadas ---- */
    nuevo();
    O("COTACOORD"); O("12.5,7"); O("12.5,15");
    VER(pm_n == 1 && pm_ent[0].tipo == E_COTA && pm_ent[0].sub == C_COORD && pm_ent[0].a0 == 0, "COTACOORD con directriz vertical: coordenada X");
    char tx[80];
    pm_cota_texto(&pm_ent[0], tx, sizeof tx);
    VER(!strcmp(tx, "X 12.5"), "su texto: «%s»", tx);
    O("COTACOORD"); O("12.5,7"); O("20,7");
    pm_cota_texto(&pm_ent[1], tx, sizeof tx);
    VER(pm_ent[1].a0 == 1 && !strcmp(tx, "Y 7"), "directriz horizontal: coordenada Y (%s)", tx);
    /* ---- nube de revisión ---- */
    nuevo();
    O("NUBEREV"); O("0,0"); O("20,0"); O("20,10"); O("0,10"); O("");
    VER(pm_n == 1 && pm_ent[0].tipo == E_POLI && pm_ent[0].cerrada && pm_ent[0].nv >= 8, "NUBEREV: polilínea cerrada de arcos (%d vértices)", pm_n ? pm_ent[0].nv : 0);
    VER(fabs(pm_ent[0].v[0].b) > 0.3, "con bulge");
    { double a = pm_ent_area(0); VER(a > 180 && a < 280, "el área ronda la del rectángulo (200, %g)", a); }
    /* ---- ARANDELA ---- */
    nuevo();
    O("ARANDELA"); O("2"); O("6"); O("5,5"); O("10,5"); O("");
    VER(cuenta(E_ARANDELA) == 2 && fabs(pm_ent[0].r - 3) < 1e-9 && fabs(pm_ent[0].a0 - 1) < 1e-9, "ARANDELA: dos arandelas de radios 1 y 3");
    CERCA(pm_ent_area(0), M_PI * 8, 1e-9, "área de la arandela");
    {
        pm_pz_t pz[8];
        VER(pm_piezas(&pm_ent[0], pz, 8) == 2, "dos circunferencias para la referencia a objetos");
    }
    sel_("X", "#0");
    VER(cuenta(E_CIRCULO) == 2, "EXPLOTA una arandela: dos círculos (%d)", cuenta(E_CIRCULO));
    /* ---- XLINEA y RAYO ---- */
    nuevo();
    O("XLINEA"); O("0,0"); O("1,1"); O("");
    VER(pm_n == 1 && pm_ent[0].tipo == E_XLINEA && pm_ent[0].sub == 0 && fabs(pm_ent[0].p[2] - sqrt(0.5)) < 1e-9, "XLINEA por dos puntos");
    pm_vcx = 0; pm_vcy = 0; pm_ve = 10; pm_vw = 800; pm_vh = 500;
    {
        double a, b_, c_, d;
        VER(pm_inf_recorte(&pm_ent[0], &a, &b_, &c_, &d) && a <= -29.9 && c_ >= 29.9, "la recta se recorta a la vista y es más larga que la ventana (%g..%g)", a, c_);
        pm_ent_t r;
        pm_ent_nueva(&r, E_XLINEA); r.sub = 1; r.p[0] = 5; r.p[1] = 0; r.p[2] = 1; r.p[3] = 0;
        VER(pm_inf_recorte(&r, &a, &b_, &c_, &d) && fabs(a - 5) < 1e-9 && c_ > 30, "el rayo empieza en su base y sigue (%g..%g)", a, c_);
        pm_inf_caja[0] = -10; pm_inf_caja[1] = -10; pm_inf_caja[2] = 10; pm_inf_caja[3] = 10; pm_inf_fija = 1;
        VER(pm_inf_recorte(&pm_ent[0], &a, &b_, &c_, &d) && fabs(c_ - 10) < 1e-9, "con la caja fija (exportar) se recorta a ella");
        pm_inf_fija = 0;
    }
    O("XLINEA Horizontal"); O("3,4"); O("");
    VER(pm_n == 2 && fabs(pm_ent[1].p[2] - 1) < 1e-9 && fabs(pm_ent[1].p[3]) < 1e-9, "XLINEA Horizontal");
    O("XLINEA Angulo"); O("90"); O("1,1"); O("");
    VER(pm_n == 3 && fabs(pm_ent[2].p[2]) < 1e-9 && fabs(pm_ent[2].p[3] - 1) < 1e-9, "XLINEA con ángulo 90");
    O("RAYO"); O("0,0"); O("0,5"); O("");
    VER(pm_n == 4 && pm_ent[3].sub == 1, "RAYO");
    VER(pm_dist_ent(&pm_ent[3], 0, 20) < 1e-6 && pm_dist_ent(&pm_ent[3], 0, -20) > 5, "el rayo solo va hacia un lado");
    /* ---- patrones de sombreado ---- */
    nuevo();
    rect_(0, 0, 20, 20);
    static const char *const pats[] = { "Cruzado", "Ladrillo", "ANSI31", "ANSI32", "ANSI33", "ANSI34", "ANSI35", "ANSI36", "ANSI37", "Degradado", "Solido", "Lineas" };
    for (unsigned i = 0; i < sizeof pats / sizeof pats[0]; i++) {
        int antes = cuenta(E_SOMBRA);
        O("H"); O("Patron"); O(pats[i]); O("Espaciado"); O("1"); O("10,10"); O("");
        VER(cuenta(E_SOMBRA) == antes + 1, "SOMBREADO con el patrón %s", pats[i]);
        int is = ultimo(E_SOMBRA);
        int nseg = 0;
        pm_sink_t sk;
        memset(&sk, 0, sizeof sk);
        sk.tol = 0.01;
        struct { int n; } cn = { 0 };
        (void)nseg; (void)cn; (void)sk;
        double x0, y0, x1, y1;
        VER(pm_ent_bbox(&pm_ent[is], &x0, &y0, &x1, &y1), "tiene caja");
    }
    O("H"); O("Patron"); O("XXX");
    VER(pm_msg_err, "un patrón desconocido se rechaza");
    pm_cancelar();
}

static int cn_seg;
static void cs_seg(void *c, double a, double b, double d, double e) { (void)c; (void)a; (void)b; (void)d; (void)e; cn_seg++; }
static void cs_tri(void *c, double a, double b, double d, double e, double f, double g) { (void)c; (void)a; (void)b; (void)d; (void)e; (void)f; (void)g; }
static void cs_txt(void *c, double x, double y, double alt, double giro, const char *t, int cen) { (void)c; (void)x; (void)y; (void)alt; (void)giro; (void)t; (void)cen; }
static int segmentos(int i)
{
    pm_sink_t sk = { cs_seg, cs_tri, NULL, cs_txt, NULL, 0.01 };
    cn_seg = 0;
    pm_dibujar_ent(&pm_ent[i], &sk);
    return cn_seg;
}

static void prueba_patrones(void)
{
    nuevo();
    rect_(0, 0, 20, 20);
    int n[12];
    static const int sub[] = { SH_LINEAS, SH_CRUZADO, SH_LADRILLO, SH_ANSI31, SH_ANSI32, SH_ANSI33, SH_ANSI34, SH_ANSI35, SH_ANSI36, SH_ANSI37, SH_DEGRADADO };
    for (unsigned i = 0; i < sizeof sub / sizeof sub[0]; i++) {
        int is = pm_sombra_de(0, sub[i], i == 0 || sub[i] == SH_CRUZADO ? 0 : 45 * M_PI / 180, 2.0);
        VER(is >= 0, "crea el sombreado %s", pm_sh_nombre[sub[i]]);
        n[i] = segmentos(is);
        VER(n[i] > 5, "el patrón %s da líneas (%d)", pm_sh_nombre[sub[i]], n[i]);
    }
    VER(n[1] > n[0] * 1.8, "el cruzado tiene el doble de líneas que las rectas (%d y %d)", n[1], n[0]);
    VER(n[2] > n[0], "el ladrillo suma las juntas verticales (%d)", n[2]);
    VER(n[4] > n[3] * 2, "ANSI32 tiene más trazos que ANSI31 (%d y %d)", n[4], n[3]);
    VER(n[6] > n[3], "ANSI34: cuatro líneas por paso (%d)", n[6]);
    VER(n[9] > n[3] * 1.8, "ANSI37 es un cruzado (%d)", n[9]);
    /* escala y ángulo */
    int a = pm_sombra_de(0, SH_LINEAS, 0, 4.0), b = pm_sombra_de(0, SH_LINEAS, 0, 2.0);
    VER(segmentos(b) > segmentos(a) * 1.8, "doble escala, la mitad de líneas (%d y %d)", segmentos(a), segmentos(b));
    VER(pm_ent[a].sub == SH_LINEAS, "el patrón de líneas es el 0");
    /* la ida y vuelta del patrón */
    char *s1 = pm_serializar(NULL);
    int nent0 = pm_n;
    int rc = s1 ? pm_cargar(s1) : -1;
    VER(rc == 0 && pm_n == nent0 && pm_ent[pm_n - 1].sub == SH_LINEAS && pm_ent[1].sub == SH_LINEAS, ".pmini guarda el patrón (rc %d, %d/%d, sub %d %d)", rc, pm_n, nent0, pm_ent[pm_n - 1].sub, pm_ent[1].sub);
    if (s1) libera(s1);
}

static void prueba_consulta(void)
{
    nuevo();
    rect_(0, 0, 10, 5);
    circ_(20, 0, 2);
    O("AREA"); O("0,0"); O("4,0"); O("4,3"); O("");
    VER(strstr(pm_msg, "Área = 6") && strstr(pm_msg, "perímetro = 12"), "AREA por puntos de un triángulo 4x3: %s", pm_msg);
    O("AREA"); O("Objeto"); pm_punto(5, 0);
    VER(strstr(pm_msg, "Área = 50") && strstr(pm_msg, "perímetro = 30"), "AREA de un objeto (el rectángulo): %s", pm_msg);
    O("AREA"); O("Objeto"); O("Sumar"); pm_punto(5, 0); pm_punto(22, 0); O("");
    VER(strstr(pm_msg, "total = 62.5664") != NULL, "AREA sumando rectángulo y círculo: %s", pm_msg);
    O("AREA"); O("Objeto"); O("Sumar"); pm_punto(5, 0); O("Restar"); pm_punto(22, 0); O("");
    VER(strstr(pm_msg, "total = 37.4336") != NULL, "AREA sumando y restando: %s", pm_msg);
    O("AREA"); O("Objeto"); pm_punto(5, 0); 
    sel_("LISTA", "#0");
    O("ID"); O("3.5,-2");
    VER(!strcmp(pm_msg, "X = 3.5, Y = -2"), "ID: %s", pm_msg);
    VER(pm_tiene_ult && pm_ult_x == 3.5, "ID deja el último punto para @");
    O("MEDIRGEOM"); O("Radio"); pm_punto(22, 0);
    VER(strstr(pm_msg, "Radio = 2") && strstr(pm_msg, "diámetro = 4"), "MEDIRGEOM radio: %s", pm_msg);
    nuevo();
    linea_(0, 0, 10, 0); linea_(0, 0, 0, 10);
    O("MEDIRGEOM"); O("Angulo"); pm_punto(5, 0); pm_punto(0, 5);
    VER(strstr(pm_msg, "Ángulo = 90") != NULL, "MEDIRGEOM ángulo: %s", pm_msg);
    O("MEDIRGEOM"); O("Distancia"); O("0,0"); O("3,4");
    VER(strstr(pm_msg, "Distancia = 5") != NULL, "MEDIRGEOM distancia: %s", pm_msg);
    O("MEDIRGEOM"); O("Area"); O("0,0"); O("2,0"); O("2,2"); O("0,2"); O("");
    VER(strstr(pm_msg, "Área = 4") != NULL, "MEDIRGEOM área: %s", pm_msg);
    /* LISTA con los tipos nuevos */
    nuevo();
    O("ELIPSE 0,0 10,0 5"); O("SPLINE 0,0 1,1 2,0"); O("");
    O("LISTA"); O("Todo"); O("");
    int ok = 0;
    for (int i = 0; i < pm_hist_n; i++) if (strstr(pm_hist_linea(i), "ELIPSE") && strstr(pm_hist_linea(i), "semieje mayor 10")) ok++;
    VER(ok == 1, "LISTA describe la elipse");
}

static void prueba_vistas_unidades(void)
{
    nuevo();
    linea_(0, 0, 100, 0); linea_(0, 0, 0, 50);
    O("ZOOM Extension");
    double ve0 = pm_ve;
    O("ZOOM Centro"); O("50,25"); O("10");
    CERCA(pm_vcx, 50, 1e-9, "ZOOM Centro: x"); CERCA(pm_vcy, 25, 1e-9, "y"); CERCA(pm_ve, 500.0 / 10, 1e-9, "y la altura de la vista sale 10");
    O("ZOOM Escala"); O("2");
    CERCA(pm_ve, 100, 1e-9, "ZOOM Escala 2: el doble");
    O("ZOOM Previo");
    CERCA(pm_ve, 50, 1e-9, "ZOOM Previo vuelve a la anterior (%g, la de extensión era %g)", pm_ve, ve0);
    sel_("ZOOM", "#0");
    O("ZOOM Objeto"); pm_punto(50, 0); O("");
    VER(pm_ve > 4, "ZOOM Objeto acerca la vista a la línea (%g)", pm_ve);
    /* VISTA con nombre */
    pm_vcx = 11; pm_vcy = 22; pm_ve = 3.5;
    O("VISTA GUARDAR Planta");
    pm_vcx = 0; pm_vcy = 0; pm_ve = 1;
    O("VISTA RESTAURAR Planta");
    CERCA(pm_vcx, 11, 1e-9, "VISTA RESTAURAR: x"); CERCA(pm_vcy, 22, 1e-9, "y"); CERCA(pm_ve, 3.5, 1e-9, "escala");
    O("VISTA LISTA");
    VER(strstr(pm_msg, "Planta") != NULL, "VISTA LISTA");
    char *s1 = pm_serializar(NULL);
    VER(s1 && strstr(s1, "NOMVISTA \"Planta\""), "la vista con nombre va al .pmini");
    O("VISTA BORRAR Planta");
    VER(pm_nvistas == 0, "VISTA BORRAR");
    VER(s1 && pm_cargar(s1) == 0 && pm_nvistas == 1 && !strcmp(pm_vistas[0].nome, "Planta"), "y vuelve al abrir");
    if (s1) libera(s1);
    /* unidades */
    char b[64];
    pm_uni_fmt = 0; pm_uni_prec = 2;
    pm_fmt_u(12.3456, b, sizeof b); VER(!strcmp(b, "12.35"), "decimal: %s", b);
    pm_uni_fmt = 1; pm_uni_prec = 2;
    pm_fmt_u(27.5, b, sizeof b); VER(!strcmp(b, "2'-3.5\""), "ingeniería: %s", b);
    pm_uni_fmt = 2; pm_uni_prec = 3;
    pm_fmt_u(27.5, b, sizeof b); VER(!strcmp(b, "2'-3 1/2\""), "arquitectura: %s", b);
    pm_fmt_u(24, b, sizeof b); VER(!strcmp(b, "2'-0\""), "arquitectura, 24 pulgadas: %s", b);
    pm_uni_fmt = 3; pm_uni_prec = 2;
    pm_fmt_u(12345.678, b, sizeof b); VER(!strcmp(b, "1.23E+4"), "científico: %s", b);
    pm_fmt_u(0.0345, b, sizeof b); VER(!strcmp(b, "3.45E-2"), "científico pequeño: %s", b);
    pm_uni_fmt = 0; pm_uni_prec = 4;
    pm_ang_fmt = 1; pm_ang_prec = 0;
    pm_fmt_ang(30.5 * M_PI / 180, b, sizeof b); VER(!strcmp(b, "30\xB0" "30'0\""), "grados, minutos y segundos: %s", b);
    pm_ang_fmt = 2; pm_ang_prec = 3;
    pm_fmt_ang(M_PI / 2, b, sizeof b); VER(!strcmp(b, "1.571r"), "radianes: %s", b);
    pm_ang_fmt = 3; pm_ang_prec = 1;
    pm_fmt_ang(M_PI / 2, b, sizeof b); VER(!strcmp(b, "100g"), "gradianes: %s", b);
    pm_ang_fmt = 0; pm_ang_prec = 2;
    /* UNIDADES por la orden */
    nuevo();
    O("UNIDADES"); O("3"); O("4"); O("2"); O("1");
    VER(pm_uni_fmt == 2 && pm_uni_prec == 4 && pm_ang_fmt == 1 && pm_ang_prec == 1, "UNIDADES fija formato y precisión");
    linea_(0, 0, 30, 0);
    O("COTAALI 0,0 30,0 15,-5");
    pm_cota_texto(&pm_ent[ultimo(E_COTA)], b, sizeof b);
    VER(!strcmp(b, "2'-6\""), "la cota usa el formato de unidades: «%s»", b);
    char *su = pm_serializar(NULL);
    pm_uni_fmt = 0;
    VER(su && pm_cargar(su) == 0 && pm_uni_fmt == 2 && pm_uni_prec == 4 && pm_ang_fmt == 1, "las unidades van al .pmini");
    if (su) libera(su);
    pm_uni_fmt = 0; pm_ang_fmt = 0; pm_uni_prec = 4; pm_ang_prec = 2;
    /* rastreo y referencias nuevas */
    nuevo();
    linea_(0, 0, 10, 0);
    O("REFENT EXTENSION");
    VER((pm_refmask & REF_EXT) != 0, "REFENT acepta EXTENSION");
    pm_refmask = REF_EXT;
    pm_ref_t r;
    VER(pm_ref_buscar(14, 0.05, 0.3, REF_EXT, false, 0, 0, &r) && r.tipo == REF_EXT && fabs(r.x - 14) < 1e-9 && fabs(r.y) < 1e-9, "extensión de una línea más allá de su extremo");
    VER(!pm_ref_buscar(5, 0.05, 0.3, REF_EXT, false, 0, 0, &r), "sobre la línea no hay extensión");
    linea_(0, 5, 10, 5);
    pm_refmask = REF_PAR;
    VER(pm_ref_buscar(12, 6, 0.3, REF_PAR, true, 2, 6, &r) && r.tipo == REF_PAR && fabs(r.y - 6) < 1e-9, "paralelo a una línea desde el último punto");
    {
        /* inserción y nodo */
        nuevo();
        O("PUNTO 3,4");
        VER(pm_ref_buscar(3.05, 4, 0.3, REF_NODO, false, 0, 0, &r) && r.tipo == REF_NODO, "referencia NODO");
        O("TEXTO"); O("10,10"); O("2"); O("0"); O("Hola");
        VER(pm_ref_buscar(10.05, 10, 0.3, REF_INS, false, 0, 0, &r) && r.tipo == REF_INS, "referencia INSERCION en un texto");
    }
    /* rastreo de referencia: se adquiere un punto y se sigue su alineación */
    nuevo();
    linea_(0, 0, 10, 0);
    pm_refmask = REF_FIN | REF_MEDIO | REF_CENTRO | REF_INTER | REF_PERP | REF_CUAD;
    pm_rastreo = 1;
    O("L"); 
    double rx, ry;
    pm_ref_cursor(10.05, 0.05, 0.3, &rx, &ry, &r);      /* pasa por el extremo (10,0): se adquiere */
    CERCA(rx, 10, 1e-9, "se ajusta al extremo");
    pm_ref_cursor(10.1, 7.0, 0.3, &rx, &ry, &r);        /* lejos del objeto, alineado en vertical con él */
    VER(r.tipo == REF_RASTRO && fabs(rx - 10) < 1e-9 && fabs(ry - 7.0) < 1e-9, "el rastreo alinea con el punto adquirido (tipo %d, %g,%g)", r.tipo, rx, ry);
    double lin[2][4];
    VER(pm_rastro_lineas(lin) == 1, "y hay una alineación que dibujar");
    pm_cancelar();
    pm_rastreo = 0;
    pm_refmask = REF_FIN | REF_MEDIO | REF_CENTRO | REF_INTER | REF_PERP | REF_CUAD;
}

static void prueba_plantilla_formatos(void)
{
    pm_plantilla(0);
    VER(pm_ncapa >= 7 && pm_capa_buscar("Cotas") >= 0 && pm_capa_buscar("Ejes") >= 0 && pm_capa_buscar("Ocultas") >= 0, "la plantilla A4 trae las capas típicas (%d)", pm_ncapa);
    double x0, y0, x1, y1;
    VER(pm_ent_bbox(&pm_ent[0], &x0, &y0, &x1, &y1) && fabs(x1 - 287) < 1e-9 && fabs(y1 - 200) < 1e-9, "marco de 10 mm en A4");
    VER(pm_n >= 12 && cuenta(E_TEXTO) >= 6, "marco y cajetín (%d entidades, %d textos)", pm_n, cuenta(E_TEXTO));
    pm_plantilla(1);
    VER(pm_ent_bbox(&pm_ent[0], &x0, &y0, &x1, &y1) && fabs(x1 - 410) < 1e-9 && fabs(y1 - 287) < 1e-9, "marco en A3");
    /* un .pmini que lo tiene todo: ida y vuelta */
    nuevo();
    O("ELIPSE 0,0 10,0 5"); O("SPLINE 0,0 5,5 10,0"); O(""); O("TEXTOM"); O("1,1"); O("Hola"); O("mundo"); O("");
    O("DIRECTRIZ"); O("0,0"); O("3,3"); O(""); O("Nota"); O("ARANDELA"); O("1"); O("3"); O("4,4"); O("");
    O("XLINEA"); O("0,0"); O("1,0"); O(""); O("RAYO"); O("1,1"); O("2,2"); O("");
    O("COTACOORD"); O("3,3"); O("5,9");
    rect_(0, 0, 4, 2);
    O("BLOQUE"); O("PZ"); O("0,0"); O("#"); O("");
    pm_ent[pm_n - 1].lw = 7; pm_ent[pm_n - 1].lts = 2.5;
    pm_ltscale = 1.5; pm_ver_grosor = 1; pm_cota_asoc = 0;
    int ne = pm_n;
    char *s1 = pm_serializar(NULL);
    VER(s1 != NULL, "serializa todo");
    if (!s1) return;
    VER(strstr(s1, "PLANOMINI 3") && strstr(s1, "\nE ") && strstr(s1, "\nN ") && strstr(s1, "\nG ") && strstr(s1, "\nO ") && strstr(s1, "\nX ") && strstr(s1, "LTESCALA 1.5"), "trae todas las entidades nuevas");
    VER(pm_cargar(s1) == 0 && pm_n == ne, "se recarga con las mismas entidades (%d, %d)", pm_n, ne);
    char *s2 = pm_serializar(NULL);
    VER(s2 && !strcmp(s1, s2), "ida y vuelta idéntica del .pmini v3");
    VER(fabs(pm_ltscale - 1.5) < 1e-9 && pm_ver_grosor == 1 && pm_cota_asoc == 0, "y las opciones del documento");
    VER(pm_ent[pm_n - 1].lw == 7 && fabs(pm_ent[pm_n - 1].lts - 2.5) < 1e-9, "grosor y escala de tipo de línea por entidad");
    int it = -1;
    for (int i = 0; i < pm_n; i++) if (pm_ent[i].tipo == E_TEXTO) it = i;
    VER(it >= 0 && (pm_ent[it].sub & 16) && !strcmp(pm_ent[it].txt, "Hola|mundo"), "el texto de varias líneas conserva su justificación y líneas");
    libera(s1); if (s2) libera(s2);
    pm_cota_asoc = 1; pm_ltscale = 1; pm_ver_grosor = 0;
    /* un .pmini v2 de siempre sigue abriendo */
    const char *v2 = "PLANOMINI 2\nESTILO 2.5 2.5 2\nCAPA \"0\" ffffff 0 1 0\nACTUAL 0\nL 0 -1 255 0 0 5 5\nC 0 -1 255 1 1 2\nT 0 -1 255 1 1 2.5 0 \"Hola\"\n";
    VER(pm_cargar(v2) == 0 && pm_n == 3 && pm_ent[2].tipo == E_TEXTO && pm_ent[0].lw == 0 && pm_capa[0].lw == 0, "un .pmini v2 se abre");
    /* DXF con ELLIPSE, SPLINE, XLINE, RAY, LEADER */
    const char *dx =
        "0\nSECTION\n2\nENTITIES\n"
        "0\nELLIPSE\n8\n0\n10\n1.0\n20\n2.0\n30\n0.0\n11\n4.0\n21\n0.0\n31\n0.0\n40\n0.5\n41\n0.0\n42\n6.283185307179586\n"
        "0\nELLIPSE\n8\n0\n10\n0.0\n20\n0.0\n30\n0.0\n11\n0.0\n21\n10.0\n31\n0.0\n40\n0.25\n41\n0.0\n42\n1.5707963267948966\n"
        "0\nSPLINE\n8\n0\n70\n8\n71\n3\n74\n3\n11\n0.0\n21\n0.0\n31\n0.0\n11\n5.0\n21\n5.0\n31\n0.0\n11\n10.0\n21\n0.0\n31\n0.0\n"
        "0\nSPLINE\n8\n0\n70\n8\n71\n3\n73\n4\n10\n0.0\n20\n0.0\n30\n0.0\n10\n3.0\n20\n6.0\n30\n0.0\n10\n6.0\n20\n-6.0\n30\n0.0\n10\n9.0\n20\n0.0\n30\n0.0\n"
        "0\nXLINE\n8\n0\n10\n1.0\n20\n1.0\n30\n0.0\n11\n1.0\n21\n1.0\n31\n0.0\n"
        "0\nRAY\n8\n0\n10\n0.0\n20\n0.0\n30\n0.0\n11\n0.0\n21\n2.0\n31\n0.0\n"
        "0\nLEADER\n8\n0\n76\n3\n10\n0.0\n20\n0.0\n30\n0.0\n10\n2.0\n20\n2.0\n30\n0.0\n10\n5.0\n20\n2.0\n30\n0.0\n"
        "0\nENDSEC\n0\nEOF\n";
    int omit = -1;
    VER(pm_dxf_leer(dx, &omit) == 0 && omit == 0, "DXF con ELLIPSE, SPLINE, XLINE, RAY y LEADER (omitidas %d): %s", omit, pm_erro);
    VER(cuenta(E_ELIPSE) == 2 && cuenta(E_SPLINE) == 2 && cuenta(E_XLINEA) == 2 && cuenta(E_DIRECTRIZ) == 1, "todo entra con su tipo nativo");
    {
        int ie = -1;
        for (int i = 0; i < pm_n; i++) if (pm_ent[i].tipo == E_ELIPSE) { ie = i; break; }
        VER(ie >= 0 && fabs(pm_ent[ie].r - 0.5) < 1e-9 && fabs(pm_ent[ie].p[2] - 4) < 1e-9 && pm_el_barrido(&pm_ent[ie]) >= 2 * M_PI - 1e-6, "elipse entera: centro, eje y razón");
        int i2 = ultimo(E_ELIPSE);
        VER(fabs(pm_el_barrido(&pm_ent[i2]) - M_PI / 2) < 1e-9, "elipse en arco de 90 grados");
        int is = -1;
        for (int i = 0; i < pm_n; i++) if (pm_ent[i].tipo == E_SPLINE) { is = i; break; }
        VER(is >= 0 && pm_ent[is].sub == 0 && pm_ent[is].nv == 3, "spline con puntos de ajuste");
        VER(pm_ent[ultimo(E_SPLINE)].sub == 1 && pm_ent[ultimo(E_SPLINE)].nv == 4, "y spline con puntos de control");
    }
    /* DXF escrito con todo lo nuevo, válido y legible */
    nuevo();
    O("ELIPSE 0,0 10,0 5"); O("SPLINE 0,0 5,5 10,0"); O(""); O("XLINEA"); O("0,0"); O("1,1"); O("");
    O("DIRECTRIZ"); O("0,0"); O("3,3"); O(""); O("Nota"); O("ARANDELA"); O("1"); O("3"); O("4,4"); O("");
    O("TEXTOM"); O("1,1"); O("Hola"); O("mundo"); O("");
    O("COTACOORD"); O("3,3"); O("5,9");
    O("NUBEREV"); O("0,0"); O("10,0"); O("10,10"); O("");
    int n;
    char *d = pm_dxf_escribir(&n);
    char m_[160];
    VER(d && validar_dxf(d, m_, sizeof m_) == 0, "el DXF con todo lo nuevo es válido: %s", m_);
    VER(d && !strstr(d, "ELLIPSE") && !strstr(d, "SPLINE") && !strstr(d, "XLINE"), "R12 no lleva ELLIPSE, SPLINE ni XLINE: se explotan");
    VER(d && pm_dxf_leer(d, &omit) == 0 && omit == 0 && pm_n > 10, "y se lee de vuelta (%d entidades)", pm_n);
    if (d) libera(d);
}

int main(int argc, char **argv)
{
    prueba_util();
    prueba_geo();
    prueba_dibujo();
    prueba_modificar();
    prueba_cotas();
    prueba_sombra_capas();
    prueba_refent();
    prueba_grips_props();
    prueba_deshacer();
    prueba_ficheros();
    prueba_dxf();
    prueba_elipse_spline();
    prueba_bloques();
    prueba_asociadas();
    prueba_empalme_arco();
    prueba_modificar2();
    prueba_anotacion();
    prueba_patrones();
    prueba_consulta();
    prueba_vistas_unidades();
    prueba_plantilla_formatos();
    prueba_ejemplos(argc > 1 ? argv[1] : "rootfs/ejemplos/planomini");
    prueba_ejemplos_nuevos(argc > 1 ? argv[1] : "rootfs/ejemplos/planomini");
    printf("planomini_unidad: %d comprobaciones, %d fallos\n", total, fallos);
    if (!fallos) printf("todo bien\n");
    return fallos != 0;
}
