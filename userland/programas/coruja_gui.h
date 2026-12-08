// SPDX-License-Identifier: GPL-3.0-only
/* coruja_gui.h - la ventana de Coruja (D626). Se incluye desde coruja.c.
 * Tres pestañas: Consola (historial, línea de órdenes con autocompletar y lista de variables), Resolver (asistente por
 * tipo de problema: rellenar campos y ver la solución, el método y las órdenes equivalentes) y Gráfico (curvas con
 * zoom con la rueda, desplazamiento arrastrando, rejilla, puntos marcados y exportación a PNG). */
#ifndef CORUJA_GUI_H
#define CORUJA_GUI_H

#include <ctype.h>
#include "gui.h"

#define HIST_MAX 64
#define VARS_MAX 64
#define SAL_MAX (192 * 1024)

enum { P_CONSOLA, P_RESOLVER, P_GRAFICO };
enum { D_CONSOLA, D_RESULTADO };

typedef struct {
    const char *nombre;          /* en el desplegable */
    int         ncampos;
    const char *etiqueta[4];
    const char *ejemplo[4];
    const char *metodo;
} problema_t;

static const problema_t PROBLEMAS[] = {
    { "Ecuación f(x) = 0", 2, { "f(x) =", "Valor inicial o intervalo", "", "" }, { "x^3 - 2*x - 5", "2", "", "" },
      "Método: Newton con derivada numérica; si no converge se busca un cambio de signo cerca y se aplica Brent (con un intervalo [a b] se usa Brent directamente)." },
    { "Sistema lineal A x = b", 2, { "Matriz A", "Vector b", "", "" }, { "[2 1; 1 3]", "[3; 5]", "", "" },
      "Método: eliminación con pivote parcial (LU); si A no es cuadrada, mínimos cuadrados con la pseudoinversa (SVD)." },
    { "Sistema no lineal F(x) = 0", 2, { "F(x) (vector, con x(1), x(2)...)", "Valor inicial (vector)", "", "" }, { "[x(1)^2 + x(2)^2 - 4; x(1) - x(2)]", "[1; 1]", "", "" },
      "Método: Newton amortiguado con Jacobiano por diferencias finitas y búsqueda de línea." },
    { "Integral definida", 3, { "f(x) =", "Límite inferior a", "Límite superior b", "" }, { "sin(x)", "0", "%pi", "" },
      "Método: cuadratura adaptativa de Gauss-Kronrod de 15 puntos con estimación del error (admite %inf)." },
    { "Derivada en un punto", 2, { "f(x) =", "Punto x0", "", "" }, { "x^3 - 2*x", "2", "", "" },
      "Método: diferencias centrales con extrapolación de Richardson (primera y segunda derivada)." },
    { "Máximos y mínimos", 3, { "f(x) =", "Desde a", "Hasta b", "" }, { "x^3 - 3*x", "-3", "3", "" },
      "Método: exploración del intervalo y refinamiento de cada extremo local con el método de Brent." },
    { "EDO y sistemas (y' = f(t, y))", 4, { "f(t, y) =", "Condición inicial y0", "Tiempo inicial t0", "Tiempo final tf" }, { "-2*y", "1", "0", "3" },
      "Método: Runge-Kutta de Dormand-Prince 5(4) con paso adaptativo (error relativo 1e-10). Un sistema: f = [y(2); -y(1)], y0 = [1; 0]." },
    { "Regresión polinómica", 3, { "Datos x", "Datos y", "Grado", "" }, { "[1 2 3 4 5 6]", "[2.1 3.9 6.2 7.8 10.1 12.2]", "1", "" },
      "Método: mínimos cuadrados con la pseudoinversa (SVD); se da el coeficiente de determinación R^2." },
    { "Raíces de un polinomio", 1, { "Coeficientes (mayor grado primero)", "", "", "" }, { "[1 -6 11 -6]", "", "", "" },
      "Método: autovalores de la matriz compañera (QR complejo con desplazamiento de Wilkinson)." },
    { "Matriz: autovalores y más", 1, { "Matriz A", "", "", "" }, { "[2 1 0; 1 3 1; 0 1 4]", "", "", "" },
      "Método: autovalores por Hessenberg y QR; rango y número de condición por SVD de Jacobi; determinante por LU." },
};
#define N_PROBLEMAS ((int)(sizeof PROBLEMAS / sizeof PROBLEMAS[0]))

typedef struct {
    jan_t     *j;
    motor_t   *m;
    int        pestana, destino;
    segmentado_t seg;
    /* consola */
    area_t     salida;
    caixa_t    entrada;
    botao_t    b_ejec, b_ayuda;
    lista_t    vars;
    char       vars_items[VARS_MAX][64];
    char       hist[HIST_MAX][128];
    int        nh, ih;
    char      *sal;
    int        sal_n;
    char      *acum;
    char       pista[160];
    /* resolver */
    combo_t    combo;
    caixa_t    campos[4];
    botao_t    b_resolver, b_ejemplo;
    area_t     resultado;
    char      *res;
    int        res_n;
    /* gráfico */
    vista_t    vista;
    int        auto_vista, arrastrando, arr_x, arr_y, version;
    vista_t    vista_arr;
    rect_t     marco;          /* donde se dibuja el gráfico */
    int        px_x, px_y, px_l, px_a;   /* el área de trazado dentro del búfer (para convertir ratón a datos) */
    unsigned  *buf;
    int        buf_n;
    botao_t    b_ajustar, b_rejilla, b_limpiar, b_png;
    caixa_t    ruta;
    char       estado[120];
    int        salir;
} gui_t;

static gui_t G;

static const char *const NOMBRES_PROBLEMAS[N_PROBLEMAS] = {
    "Ecuación f(x) = 0", "Sistema lineal A x = b", "Sistema no lineal F(x) = 0", "Integral definida", "Derivada en un punto",
    "Máximos y mínimos", "EDO y sistemas (y' = f(t, y))", "Regresión polinómica", "Raíces de un polinomio", "Matriz: autovalores y más",
};

/* ------------------------------------------------------------------ texto de salida */

static void agregar_texto(char **buf, int *n, const char *t)
{
    int l = (int)strlen(t);
    if (*n + l > SAL_MAX) {                      /* se recorta lo más viejo */
        int quitar = *n + l - SAL_MAX + SAL_MAX / 4;
        if (quitar > *n) quitar = *n;
        memmove(*buf, *buf + quitar, (size_t)(*n - quitar));
        *n -= quitar;
    }
    memcpy(*buf + *n, t, (size_t)l);
    *n += l;
    (*buf)[*n] = 0;
}

/* agrega un párrafo cortando las líneas en los espacios para que quepan en la zona de texto */
static void agregar_ajustado(char **buf, int *n, const char *t, int ancho)
{
    char linea[512];
    int k = 0;
    while (*t) {
        const char *fin = t;
        while (*fin && *fin != ' ') fin++;
        int l = (int)(fin - t);
        if (k > 0 && k + 1 + l > ancho) { linea[k++] = '\n'; linea[k] = 0; agregar_texto(buf, n, linea); k = 0; }
        if (k > 0) linea[k++] = ' ';
        if (k + l >= (int)sizeof linea - 2) l = (int)sizeof linea - 2 - k;
        memcpy(linea + k, t, (size_t)l);
        k += l;
        t = fin;
        while (*t == ' ') t++;
    }
    linea[k++] = '\n'; linea[k] = 0;
    agregar_texto(buf, n, linea);
}

static void ver_final(area_t *a, const char *texto, int n)
{
    area_definir(a, texto, n);
    int lineas = 0;
    for (int i = 0; i < n; i++) if (texto[i] == '\n') lineas++;
    a->cursor = n;
    int vis = area_linhas_visiveis(a);
    a->topo = lineas - vis + 1 > 0 ? lineas - vis + 1 : 0;
}

static void emitir_gui(void *ctx, const char *t)
{
    gui_t *g = ctx;
    if (g->destino == D_RESULTADO) agregar_texto(&g->res, &g->res_n, t);
    else agregar_texto(&g->sal, &g->sal_n, t);
}

/* una línea en el registro del sistema (serie) con lo que salió: la prueba h624 la lee */
static void registrar_salida(const char *prefijo, const char *texto, int desde)
{
    char b[400];
    int k = 0;
    for (int i = desde; texto[i] && k < (int)sizeof b - 2; i++) b[k++] = texto[i] == '\n' ? '|' : texto[i];
    b[k] = 0;
    registrar("%s %s\n", prefijo, b);
}

/* ------------------------------------------------------------------ dibujo */

static void actualizar_vars(gui_t *g)
{
    int n = motor_n_variables(g->m);
    if (n > VARS_MAX) n = VARS_MAX;
    for (int i = 0; i < n; i++) motor_resumen_variable(g->m, i, g->vars_items[i], 64);
    g->vars.qtd = n;
    if (g->vars.sel >= n) g->vars.sel = -1;
}

#define TECLA_F1_ 0x10A

/* Ayuda del sistema (el visor de Markdown): el manual de Coruja, página coruja */
static void abrir_ayuda(void)
{
    char *argv[] = { "ayuda-gui", "coruja", NULL };
    executar("/bin/ayuda-gui", argv);
    registrar("coruja: ayuda abierta\n");
}

static void disponer(gui_t *g)
{
    jan_t *j = g->j;
    int W = j->larg, H = j->alt;
    g->b_ayuda = (botao_t){ W - 8 - 84, 4, 84, 26, "Ayuda (F1)", false };
    g->seg.x = 8; g->seg.y = 6;
    /* consola */
    int ancho_vars = W > 700 ? 200 : 0;
    g->salida.x = 8; g->salida.y = 42;
    area_mudar_tamanho(&g->salida, W - 16 - (ancho_vars ? ancho_vars + 8 : 0), H - 42 - 8 - 30 - 20);
    g->vars.x = W - ancho_vars - 8; g->vars.y = 42; g->vars.l = ancho_vars; g->vars.a = H - 42 - 8 - 30 - 20;
    g->entrada.x = 8; g->entrada.y = H - 8 - 26; g->entrada.l = W - 16 - 92;
    g->b_ejec = (botao_t){ W - 8 - 84, H - 8 - 26, 84, 26, "Ejecutar", false };
    /* resolver */
    g->combo.x = 150; g->combo.y = 42; g->combo.l = W - 160 > 380 ? 380 : W - 160;
    for (int i = 0; i < 4; i++) { g->campos[i].x = 8 + 0; g->campos[i].l = W - 16; }
    g->b_resolver = (botao_t){ 8, 0, 100, 28, "Resolver", false };
    g->b_ejemplo = (botao_t){ 116, 0, 100, 28, "Ejemplo", false };
    /* gráfico */
    g->marco = (rect_t){ 8, 42, W - 16, H - 42 - 8 - 34 };
    g->b_ajustar = (botao_t){ 8, H - 8 - 28, 80, 28, "Ajustar", false };
    g->b_rejilla = (botao_t){ 96, H - 8 - 28, 80, 28, "Rejilla", false };
    g->b_limpiar = (botao_t){ 184, H - 8 - 28, 80, 28, "Limpiar", false };
    g->ruta.x = 272; g->ruta.y = H - 8 - 26; g->ruta.l = W - 272 - 8 - 130 > 120 ? W - 272 - 8 - 130 : 120;
    g->b_png = (botao_t){ g->ruta.x + g->ruta.l + 6, H - 8 - 28, 118, 28, "Guardar PNG", false };
}

static int tipo_actual(const gui_t *g) { return g->combo.sel < 0 ? 0 : g->combo.sel >= N_PROBLEMAS ? N_PROBLEMAS - 1 : g->combo.sel; }
static int filas_campo(const gui_t *g) { return PROBLEMAS[tipo_actual(g)].ncampos; }

static void disponer_resolver(gui_t *g)
{
    int W = g->j->larg, H = g->j->alt, n = filas_campo(g);
    for (int i = 0; i < n; i++) { g->campos[i].x = 230; g->campos[i].y = 78 + i * 30; g->campos[i].l = W - 230 - 8; }
    int y = 78 + n * 30 + 4;
    g->b_resolver.y = y; g->b_ejemplo.y = y;
    int alto_res = (H - y - 40) * 45 / 100;
    if (alto_res < 90) alto_res = H - y - 40;
    g->resultado.x = 8; g->resultado.y = y + 36;
    area_mudar_tamanho(&g->resultado, W - 16, alto_res);
}

static void pintar_grafico(gui_t *g, int x, int y, int l, int a)
{
    jan_t *j = g->j;
    if (l < 80 || a < 60) return;
    if (g->buf_n < l * a) {
        free(g->buf);
        g->buf = malloc(sizeof(unsigned) * (size_t)l * (size_t)a);
        g->buf_n = g->buf ? l * a : 0;
        if (!g->buf) return;
    }
    figura_t *f = motor_figura(g->m);
    if (g->auto_vista || g->vista.x1 <= g->vista.x0) { if (!trz_vista_auto(f, &g->vista)) { g->vista = (vista_t){ -5, 5, -3, 3 }; } g->auto_vista = 1; }
    trz_dibujar(g->m, f, &g->vista, g->buf, l, a, &g->px_x, &g->px_y, &g->px_l, &g->px_a);
    if (f->n == 0 && f->np == 0) trz_texto(g->buf, l, a, l / 2 - 150, a / 2 - 8, "Aún no hay gráfico: usa plot, fplot o Resolver", 0x808080);
    for (int fila = 0; fila < a; fila++) memcpy(j->px + (size_t)(y + fila) * (size_t)j->larg + x, g->buf + (size_t)fila * (size_t)l, sizeof(unsigned) * (size_t)l);
    g->marco.x = x; g->marco.y = y; g->marco.l = l; g->marco.a = a;
}

static void dibujar(gui_t *g)
{
    jan_t *j = g->j;
    int W = j->larg, H = j->alt;
    g_retangulo(j, 0, 0, W, H, COR_FUNDO);
    segmentado_desenhar(j, &g->seg);
    botao_desenhar(j, &g->b_ayuda);
    if (g->pestana == P_CONSOLA) {
        area_desenhar(j, &g->salida);
        if (g->vars.l) {
            rotulo(j, g->vars.x, 26, "Variables", COR_TEXTO_FRACO);
            lista_desenhar(j, &g->vars);
        }
        rotulo(j, 8, H - 8 - 26 - 18, g->pista, COR_TEXTO_FRACO);
        caixa_desenhar(j, &g->entrada);
        botao_desenhar(j, &g->b_ejec);
    } else if (g->pestana == P_RESOLVER) {
        const problema_t *p = &PROBLEMAS[tipo_actual(g)];
        rotulo(j, 8, 46, "Tipo de problema:", COR_TEXTO);
        combo_desenhar(j, &g->combo);
        for (int i = 0; i < p->ncampos; i++) {
            rotulo(j, 8, g->campos[i].y + 4, p->etiqueta[i], COR_TEXTO);
            caixa_desenhar(j, &g->campos[i]);
        }
        botao_desenhar(j, &g->b_resolver);
        botao_desenhar(j, &g->b_ejemplo);
        area_desenhar(j, &g->resultado);
        int yv = g->resultado.y + g->resultado.a + 8;
        int av = H - yv - 8;
        if (av >= 120) {
            figura_t *f = motor_figura(g->m);
            if (f->n > 0 || f->np > 0) {
                vista_t v;
                if (trz_vista_auto(f, &v)) {
                    vista_t guardada = g->vista; int au = g->auto_vista;
                    g->vista = v; g->auto_vista = 0;
                    pintar_grafico(g, 8, yv, W - 16, av);
                    g->vista = guardada; g->auto_vista = au;
                }
            }
        }
    } else {
        pintar_grafico(g, g->marco.x, 42, W - 16, H - 42 - 8 - 34);
        botao_desenhar(j, &g->b_ajustar);
        botao_desenhar(j, &g->b_rejilla);
        botao_desenhar(j, &g->b_limpiar);
        caixa_desenhar(j, &g->ruta);
        botao_desenhar(j, &g->b_png);
        rotulo(j, W - 8 - (int)strlen(g->estado) * 8, 30, g->estado, COR_TEXTO_FRACO);
    }
    jan_mostrar(j);
}

/* ------------------------------------------------------------------ ejecución */

static void poner_pista(gui_t *g, const char *t)
{
    snprintf(g->pista, sizeof g->pista, "%s", t);
    if (t[0]) registrar("coruja-pista: %s\n", g->pista);
}

/* Ejecuta un texto y deja su salida donde diga g->destino. Devuelve 1 si pidió salir. */
static int ejecutar_texto(gui_t *g, const char *txt)
{
    int r = motor_ejecutar(g->m, txt);
    if (r < 0) {
        char b[300];
        snprintf(b, sizeof b, "error: %s\n", motor_error(g->m));
        emitir_gui(g, b);
    }
    return r == 1;
}

static void tras_ejecutar(gui_t *g, int ir_a_grafico)
{
    figura_t *f = motor_figura(g->m);
    if (f->version != g->version) {
        g->version = f->version;
        g->auto_vista = 1;
        if (ir_a_grafico && (f->n > 0 || f->np > 0)) { g->pestana = P_GRAFICO; g->seg.sel = P_GRAFICO; }
    }
    actualizar_vars(g);
}

static void enviar_linea(gui_t *g)
{
    const char *t = g->entrada.texto;
    int vacia = 1;
    for (const char *p = t; *p; p++) if (*p != ' ') vacia = 0;
    if (vacia && !g->acum) return;
    if (!vacia && (g->nh == 0 || strcmp(g->hist[g->nh - 1], t))) {
        if (g->nh == HIST_MAX) { memmove(g->hist[0], g->hist[1], sizeof g->hist[0] * (HIST_MAX - 1)); g->nh--; }
        snprintf(g->hist[g->nh++], sizeof g->hist[0], "%s", t);
    }
    g->ih = g->nh;
    char eco[200];
    snprintf(eco, sizeof eco, "%s%s\n", g->acum ? "..  " : "--> ", t);
    agregar_texto(&g->sal, &g->sal_n, eco);
    size_t tam = (g->acum ? strlen(g->acum) : 0) + strlen(t) + 2;
    char *nuevo = realloc(g->acum, tam);
    if (!nuevo) return;
    if (!g->acum) nuevo[0] = 0;
    g->acum = nuevo;
    strcat(g->acum, t);
    strcat(g->acum, "\n");
    caixa_definir(&g->entrada, "");
    if (motor_incompleto(g->acum)) { poner_pista(g, "(bloque abierto: sigue escribiendo; end lo cierra)"); return; }
    g->destino = D_CONSOLA;
    if (!strncmp(g->acum, "clc", 3) && (g->acum[3] == '\n' || g->acum[3] == ';')) { g->sal_n = 0; g->sal[0] = 0; }
    else {
        int antes = g->sal_n;
        if (ejecutar_texto(g, g->acum)) g->salir = 1;
        registrar_salida("coruja-salida:", g->sal, antes);
    }
    int traza = strstr(g->acum, "plot") != NULL || strstr(g->acum, "fplot") != NULL;
    free(g->acum);
    g->acum = NULL;
    poner_pista(g, "");
    tras_ejecutar(g, traza);
}

/* Tab: completa el nombre que hay antes del cursor */
static void autocompletar(gui_t *g)
{
    caixa_t *c = &g->entrada;
    int fin = c->cursor, ini = fin;
    while (ini > 0 && (isalnum((unsigned char)c->texto[ini - 1]) || c->texto[ini - 1] == '_' || c->texto[ini - 1] == '%')) ini--;
    if (fin - ini < 1) { poner_pista(g, "Escribe el principio de una función y pulsa Tab."); return; }
    char pre[48];
    snprintf(pre, sizeof pre, "%.*s", fin - ini > 40 ? 40 : fin - ini, c->texto + ini);
    const char *lista[40];
    int n = motor_completar(g->m, pre, lista, 40);
    if (n == 0) { poner_pista(g, "Sin coincidencias."); return; }
    int comun = (int)strlen(lista[0]);
    for (int i = 1; i < n; i++) { int k = 0; while (k < comun && lista[i][k] == lista[0][k]) k++; comun = k; }
    int extra = comun - (fin - ini);
    if (extra > 0 && (int)strlen(c->texto) + extra < (int)sizeof c->texto - 1) {
        memmove(c->texto + fin + extra, c->texto + fin, strlen(c->texto + fin) + 1);
        memcpy(c->texto + fin, lista[0] + (fin - ini), (size_t)extra);
        c->cursor += extra;
    }
    if (n == 1) { poner_pista(g, motor_ayuda(lista[0]) ? motor_ayuda(lista[0]) : ""); return; }
    char b[160] = "Posibles: ";
    for (int i = 0; i < n && strlen(b) < 120; i++) { strcat(b, lista[i]); strcat(b, " "); }
    poner_pista(g, b);
}

static void pista_automatica(gui_t *g)
{
    caixa_t *c = &g->entrada;
    int fin = c->cursor, ini = fin;
    while (ini > 0 && (isalnum((unsigned char)c->texto[ini - 1]) || c->texto[ini - 1] == '_')) ini--;
    if (fin - ini < 2) { poner_pista(g, ""); return; }
    char pre[48];
    snprintf(pre, sizeof pre, "%.*s", fin - ini > 40 ? 40 : fin - ini, c->texto + ini);
    const char *lista[8];
    int n = motor_completar(g->m, pre, lista, 8);
    if (n == 0) { poner_pista(g, ""); return; }
    if (n == 1 && motor_ayuda(lista[0])) { poner_pista(g, motor_ayuda(lista[0])); return; }
    char b[160] = "Tab: ";
    for (int i = 0; i < n && strlen(b) < 120; i++) { strcat(b, lista[i]); strcat(b, " "); }
    poner_pista(g, b);
}

/* ------------------------------------------------------------------ resolver */

static void citar(char *dst, size_t tam, const char *src)
{
    size_t k = 0;
    for (; *src && k + 2 < tam; src++) { if (*src == '"') dst[k++] = '"'; dst[k++] = *src; }
    dst[k] = 0;
}

static int es_intervalo(const char *s)
{
    while (*s == ' ') s++;
    if (*s != '[') return 0;
    return strchr(s, ' ') != NULL || strchr(s, ',') != NULL;
}

static void resolver_problema(gui_t *g)
{
    const problema_t *p = &PROBLEMAS[tipo_actual(g)];
    char c[4][256], q[4][512];
    for (int i = 0; i < 4; i++) {
        snprintf(c[i], sizeof c[i], "%s", i < p->ncampos ? g->campos[i].texto : "");
        citar(q[i], sizeof q[i], c[i]);
        if (i < p->ncampos && !c[i][0]) { char b[200]; snprintf(b, sizeof b, "Falta rellenar «%s».", p->etiqueta[i]); poner_pista(g, b); snprintf(g->estado, sizeof g->estado, "%s", b); g->res_n = 0; agregar_texto(&g->res, &g->res_n, b); ver_final(&g->resultado, g->res, g->res_n); return; }
    }
    char s[3000], h[400];
    int t = tipo_actual(g);
    s[0] = 0;
    snprintf(h, sizeof h, "Problema: %s\n", p->nombre);
    g->res_n = 0; g->res[0] = 0;
    agregar_texto(&g->res, &g->res_n, h);
    char *ord = malloc(1200);
    if (!ord) return;
    ord[0] = 0;
    switch (t) {
    case 0:
        if (es_intervalo(c[1])) {
            snprintf(ord, 1200, "fzero(\"%s\", %s)", q[0], c[1]);
            snprintf(s, sizeof s, "clf(); deff(\"y=__g(x)\", \"%s\"); __r = fzero(\"%s\", %s);\nprintf(\"x = %%.12g\\nf(x) = %%.3g (residuo)\\n\", __r, __g(__r));\nfplot(\"%s\", [__r-1.5-abs(__r)/2, __r+1.5+abs(__r)/2]); marcar(__r, 0, \"x=\"+string(round(__r*1e6)/1e6)); xtitle(\"Raíz de f(x)\", \"x\", \"f(x)\");",
                     q[0], q[0], c[1], q[0]);
        } else {
            snprintf(ord, 1200, "fsolve(%s, \"%s\")", c[1], q[0]);
            snprintf(s, sizeof s, "clf(); deff(\"y=__g(x)\", \"%s\"); __r = fsolve(%s, \"%s\");\nprintf(\"x = %%.12g\\nf(x) = %%.3g (residuo)\\n\", __r, __g(__r));\nfplot(\"%s\", [__r-1.5-abs(__r)/2, __r+1.5+abs(__r)/2]); marcar(__r, 0, \"x=\"+string(round(__r*1e6)/1e6)); xtitle(\"Raíz de f(x)\", \"x\", \"f(x)\");",
                     q[0], c[1], q[0], q[0]);
        }
        break;
    case 1:
        snprintf(ord, 1200, "A = %s; b = %s; x = A\\b", c[0], c[1]);
        snprintf(s, sizeof s, "__A = %s; __b = %s; __x = __A\\__b;\nprintf(\"Solución x:\\n\"); disp(__x);\nprintf(\"det(A) = %%.8g   rango = %%d   cond(A) = %%.4g\\n\", det(__A), rank(__A), cond(__A));\nprintf(\"|A*x - b| = %%.3g\\n\", norm(__A*__x - __b));",
                 c[0], c[1]);
        break;
    case 2:
        snprintf(ord, 1200, "[x, v, info] = fsolve(%s, \"%s\")", c[1], q[0]);
        snprintf(s, sizeof s, "[__x, __v, __i] = fsolve(%s, \"%s\");\nprintf(\"Solución x:\\n\"); disp(__x);\nprintf(\"|F(x)| = %%.3g\\n\", norm(__v));",
                 c[1], q[0]);
        break;
    case 3:
        snprintf(ord, 1200, "[I, err] = intg(%s, %s, \"%s\")", c[1], c[2], q[0]);
        snprintf(s, sizeof s, "clf(); [__I, __e] = intg(%s, %s, \"%s\");\nprintf(\"Integral = %%.12g\\nError estimado = %%.2g\\n\", __I, __e);\nif isinf(%s) | isinf(%s) then disp(\"(intervalo infinito: no se dibuja)\"); else fplot(\"%s\", [%s, %s]); xtitle(\"f(x) en [a, b]\", \"x\", \"f(x)\"); end",
                 c[1], c[2], q[0], c[1], c[2], q[0], c[1], c[2]);
        break;
    case 4:
        snprintf(ord, 1200, "derivative(\"%s\", %s), derivative(\"%s\", %s, 2)", q[0], c[1], q[0], c[1]);
        snprintf(s, sizeof s, "clf(); deff(\"y=__g(x)\", \"%s\"); __x0 = %s;\nprintf(\"f(x0) = %%.10g\\nf'(x0) = %%.10g\\nf''(x0) = %%.8g\\n\", __g(__x0), derivative(\"%s\", __x0), derivative(\"%s\", __x0, 2));\nfplot(\"%s\", [__x0-3, __x0+3]); marcar(__x0, __g(__x0), \"x0\"); xtitle(\"f(x) cerca de x0\", \"x\", \"f(x)\");",
                 q[0], c[1], q[0], q[0], q[0]);
        break;
    case 5:
        snprintf(ord, 1200, "extremos(\"%s\", %s, %s)", q[0], c[1], c[2]);
        snprintf(s, sizeof s, "clf(); __e = extremos(\"%s\", %s, %s);\nif size(__e, 1) == 0 then disp(\"No hay máximos ni mínimos locales en el intervalo.\"); else for __i = 1:size(__e, 1), if __e(__i, 3) > 0 then __t = \"máximo\"; else __t = \"mínimo\"; end; printf(\"%%s en x = %%.8g, f(x) = %%.8g\\n\", __t, __e(__i, 1), __e(__i, 2)); end; marcar(__e(:, 1), __e(:, 2)); end\nfplot(\"%s\", [%s, %s]); xtitle(\"Máximos y mínimos\", \"x\", \"f(x)\");",
                 q[0], c[1], c[2], q[0], c[1], c[2]);
        break;
    case 6:
        snprintf(ord, 1200, "t = linspace(%s, %s, 200); y = ode(%s, %s, t, \"%s\")", c[2], c[3], c[1], c[2], q[0]);
        snprintf(s, sizeof s, "clf(); __t = linspace(%s, %s, 200); __y = ode(%s, %s, __t, \"%s\");\nprintf(\"En t = %%g:\\n\", __t($)); disp(__y(:, $));\nplot(__t, __y'); xtitle(\"Solución de la EDO\", \"t\", \"y\");",
                 c[2], c[3], c[1], c[2], q[0]);
        break;
    case 7:
        snprintf(ord, 1200, "[p, r2] = polyfit(%s, %s, %s)", c[0], c[1], c[2]);
        snprintf(s, sizeof s, "clf(); __x = %s; __y = %s; [__p, __r2] = polyfit(__x, __y, %s);\nprintf(\"Coeficientes (mayor grado primero):\\n\"); disp(__p);\nprintf(\"R^2 = %%.8g\\n\", __r2);\n__xx = linspace(min(__x), max(__x), 200); plot(__x, __y, \"bo\"); plot(__xx, polyval(__p, __xx), \"r-\"); legend(\"datos\", \"ajuste\"); xtitle(\"Regresión polinómica\", \"x\", \"y\");",
                 c[0], c[1], c[2]);
        break;
    case 8:
        snprintf(ord, 1200, "roots(%s)", c[0]);
        snprintf(s, sizeof s, "clf(); __c = %s; __r = roots(__c);\nprintf(\"Raíces:\\n\"); disp(__r);\n__rr = real(__r(imag(__r) == 0));\nif size(__rr, 1) > 0 then deff(\"y=__p(x)\", \"polyval(__c, x)\"); marcar(__rr, zeros(__rr), \"\"); fplot(\"__p\", [min(__rr)-1, max(__rr)+1]); xtitle(\"Polinomio y sus raíces reales\", \"x\", \"p(x)\"); end",
                 c[0]);
        break;
    default:
        snprintf(ord, 1200, "spec(%s)", c[0]);
        snprintf(s, sizeof s, "__A = %s;\nprintf(\"Autovalores:\\n\"); disp(spec(__A));\nif size(__A, 1) == size(__A, 2) then printf(\"det = %%.8g   traza = %%.8g\\n\", det(__A), trace(__A)); end\nprintf(\"rango = %%d   cond = %%.4g\\n\", rank(__A), cond(__A)); printf(\"valores singulares:\\n\"); disp(svd(__A));",
                 c[0]);
        break;
    }
    int cols = (g->j->larg - 48) / 8;
    agregar_ajustado(&g->res, &g->res_n, p->metodo, cols);
    char lin_ord[1300];
    snprintf(lin_ord, sizeof lin_ord, "Órdenes equivalentes en la consola: %s", ord);
    agregar_ajustado(&g->res, &g->res_n, lin_ord, cols);
    agregar_texto(&g->res, &g->res_n, "\n");
    free(ord);
    g->destino = D_RESULTADO;
    int antes_res = g->res_n;
    ejecutar_texto(g, s);
    registrar_salida("coruja-resultado:", g->res, antes_res);
    tras_ejecutar(g, 0);
    g->auto_vista = 1;
    ver_final(&g->resultado, g->res, g->res_n);
    snprintf(g->estado, sizeof g->estado, "listo");
}

static void poner_ejemplo(gui_t *g)
{
    const problema_t *p = &PROBLEMAS[tipo_actual(g)];
    for (int i = 0; i < p->ncampos; i++) { caixa_definir(&g->campos[i], p->ejemplo[i]); g->campos[i].foco = false; }
}

/* ------------------------------------------------------------------ gráfico: ratón */

static int en_marco(const gui_t *g, int x, int y)
{
    return x >= g->marco.x + g->px_x && x < g->marco.x + g->px_x + g->px_l && y >= g->marco.y + g->px_y && y < g->marco.y + g->px_y + g->px_a;
}

static void a_datos(const gui_t *g, int x, int y, double *dx, double *dy)
{
    double fx = (double)(x - g->marco.x - g->px_x) / g->px_l, fy = 1.0 - (double)(y - g->marco.y - g->px_y) / g->px_a;
    *dx = g->vista.x0 + fx * (g->vista.x1 - g->vista.x0);
    *dy = g->vista.y0 + fy * (g->vista.y1 - g->vista.y0);
}

static void zoom(gui_t *g, int x, int y, double factor, int solo_x, int solo_y)
{
    double cx, cy;
    a_datos(g, x, y, &cx, &cy);
    if (!solo_y) { g->vista.x0 = cx - (cx - g->vista.x0) * factor; g->vista.x1 = cx + (g->vista.x1 - cx) * factor; }
    if (!solo_x) { g->vista.y0 = cy - (cy - g->vista.y0) * factor; g->vista.y1 = cy + (g->vista.y1 - cy) * factor; }
    g->auto_vista = 0;
}

static void gesto_grafico(gui_t *g, const evento_t *e, int *redib)
{
    if (e->tipo == EV_RODA && en_marco(g, e->x, e->y)) {
        int n = (int)e->cliques;
        double f = 1.0;
        for (int i = 0; i < (n < 0 ? -n : n); i++) f *= n > 0 ? 1.25 : 0.8;
        zoom(g, e->x, e->y, f, e->modificadores & 1, e->modificadores & 2);
        *redib = 1;
    } else if (e->tipo == EV_CLIQUE && (e->botoes & 1) && en_marco(g, e->x, e->y)) {
        if (e->cliques >= 2) { g->auto_vista = 1; *redib = 1; return; }
        g->arrastrando = 1; g->arr_x = e->x; g->arr_y = e->y; g->vista_arr = g->vista; g->auto_vista = 0;
    } else if (e->tipo == EV_SOLTOU) g->arrastrando = 0;
    else if (e->tipo == EV_MOVER) {
        if (g->arrastrando && (e->botoes & 1)) {
            double sx = (g->vista_arr.x1 - g->vista_arr.x0) / g->px_l, sy = (g->vista_arr.y1 - g->vista_arr.y0) / g->px_a;
            double dx = (e->x - g->arr_x) * sx, dy = (e->y - g->arr_y) * sy;
            g->vista.x0 = g->vista_arr.x0 - dx; g->vista.x1 = g->vista_arr.x1 - dx;
            g->vista.y0 = g->vista_arr.y0 + dy; g->vista.y1 = g->vista_arr.y1 + dy;
            *redib = 1;
        }
        if (en_marco(g, e->x, e->y)) {
            double dx, dy;
            a_datos(g, e->x, e->y, &dx, &dy);
            char nuevo[120];
            snprintf(nuevo, sizeof nuevo, "x = %.6g   y = %.6g", dx, dy);
            if (strcmp(nuevo, g->estado)) { snprintf(g->estado, sizeof g->estado, "%s", nuevo); *redib = 1; }
        }
    } else if (e->tipo == EV_TECLA) {
        double sx = (g->vista.x1 - g->vista.x0) * 0.1, sy = (g->vista.y1 - g->vista.y0) * 0.1;
        unsigned t = e->tecla;
        if (t == '+' || t == '=') { zoom(g, g->marco.x + g->px_x + g->px_l / 2, g->marco.y + g->px_y + g->px_a / 2, 0.8, 0, 0); *redib = 1; }
        else if (t == '-') { zoom(g, g->marco.x + g->px_x + g->px_l / 2, g->marco.y + g->px_y + g->px_a / 2, 1.25, 0, 0); *redib = 1; }
        else if (t == TECLA_ESQUERDA) { g->vista.x0 -= sx; g->vista.x1 -= sx; g->auto_vista = 0; *redib = 1; }
        else if (t == TECLA_DIREITA) { g->vista.x0 += sx; g->vista.x1 += sx; g->auto_vista = 0; *redib = 1; }
        else if (t == TECLA_CIMA) { g->vista.y0 += sy; g->vista.y1 += sy; g->auto_vista = 0; *redib = 1; }
        else if (t == TECLA_BAIXO) { g->vista.y0 -= sy; g->vista.y1 -= sy; g->auto_vista = 0; *redib = 1; }
        else if (t == '0') { g->auto_vista = 1; *redib = 1; }
    }
}

/* xs2png y «Guardar PNG»: lo que se ve en la ventana (o la vista automática) a 900 x 560 */
static int exportar_gui(void *ctx, const figura_t *f, const char *ruta)
{
    gui_t *g = ctx;
    enum { W = 900, H = 560 };
    imagem_t img;
    if (!imagem_criar(&img, W, H, 0xFFFFFF)) return -1;
    vista_t v = g->vista;
    int ok = 1;
    if (g->auto_vista || v.x1 <= v.x0) ok = trz_vista_auto(f, &v);
    if (ok) trz_dibujar(NULL, f, &v, img.px, W, H, NULL, NULL, NULL, NULL);
    int r = ok ? imagem_gravar_png(ruta, &img) : -1;
    imagem_liberar(&img);
    return r == 0 ? 0 : -1;
}

static void guardar_png(gui_t *g)
{
    figura_t *f = motor_figura(g->m);
    if (f->n == 0 && f->np == 0) { snprintf(g->estado, sizeof g->estado, "No hay gráfico que guardar"); return; }
    const char *ruta = g->ruta.texto[0] ? g->ruta.texto : "coruja.png";
    if (exportar_gui(g, f, ruta) == 0) snprintf(g->estado, sizeof g->estado, "Guardado: %.80s", ruta);
    else snprintf(g->estado, sizeof g->estado, "No se pudo guardar %.80s", ruta);
}

/* ------------------------------------------------------------------ bucle */

static void repintar_tema(void) { dibujar(&G); }

static int coruja_ventana(motor_t *m)
{
    gui_t *g = &G;
    memset(g, 0, sizeof *g);
    g->m = m;
    g->j = jan_abrir("Coruja", 940, 640);
    if (!g->j) { fprintf(stderr, "coruja: no se pudo abrir la ventana\n"); return 1; }
    jan_estilo(g->j, JAN_REDIMENSIONAVEL, 640, 440);
    tema_ao_mudar(repintar_tema);
    g->sal = malloc(SAL_MAX + 1); g->res = malloc(SAL_MAX + 1);
    if (!g->sal || !g->res) return 1;
    g->sal[0] = 0; g->res[0] = 0;
    motor_salida(m, emitir_gui, g);
    motor_gancho_exportar(m, exportar_gui, g);
    motor_limite_pasos(m, 30000000);
    g->seg = (segmentado_t){ .n = 3, .sel = 0, .textos = { "Consola", "Resolver", "Gráfico" }, .hover = -1 };
    segmentado_ajustar(&g->seg);
    area_iniciar(&g->salida, 8, 42, 400, 300);
    g->salida.somente_leitura = true;
    area_iniciar(&g->resultado, 8, 100, 400, 200);
    g->resultado.somente_leitura = true;
    g->entrada.foco = true;
    g->vars.sel = -1; g->vars.itens = g->vars_items;
    combo_iniciar(&g->combo, 150, 42, 360, NOMBRES_PROBLEMAS, N_PROBLEMAS, false, 7001);
    g->combo.sel = 0;
    combo_definir(&g->combo, NOMBRES_PROBLEMAS[0]);
    g->ruta.l = 200;
    caixa_definir(&g->ruta, "coruja.png");
    g->auto_vista = 1;
    snprintf(g->estado, sizeof g->estado, "rueda: zoom   arrastrar: mover   doble clic: ajustar");
    poner_ejemplo(g);
    disponer(g);
    disponer_resolver(g);
    agregar_texto(&g->sal, &g->sal_n, "Coruja: calculadora avanzada. Algunas órdenes para probar:\n"
                  "  2+3*4      A = [2 1; 1 3]      A\\[3;5]      roots([1 -3 2])\n"
                  "  fsolve(1, \"x^2-2\")      intg(0, %pi, \"sin(x)\")      fplot(\"sin(x)/x\", [-10 10])\n"
                  "Tab completa nombres, help nombre explica una función y la pestaña Resolver\n"
                  "guía paso a paso los problemas más comunes (ecuaciones, sistemas, integrales...).\n\n");
    registrar("coruja: ventana abierta\n");
    ver_final(&g->salida, g->sal, g->sal_n);
    actualizar_vars(g);
    dibujar(g);

    evento_t e;
    while (!g->salir) {
        if (esperar_evento(g->j->id, &e, -1) != 1) continue;
        if (e.tipo == EV_FECHAR) break;
        int redib = 0;
        if (e.tipo == EV_REDIMENSIONAR) {
            if (jan_redimensionar(g->j, &e)) { disponer(g); disponer_resolver(g); redib = 1; }
        } else if (e.tipo == EV_TEMA) redib = 1;
        if (e.tipo == EV_TECLA && e.tecla == TECLA_F1_) { abrir_ayuda(); continue; }
        if (botao_tratar(g->j, &g->b_ayuda, &e)) { abrir_ayuda(); redib = 1; }
        int sg = segmentado_tratar(g->j, &g->seg, &e);
        if (sg >= 0) { g->pestana = g->seg.sel; if (g->pestana == P_RESOLVER) disponer_resolver(g); redib = 1; }
        if (g->pestana == P_CONSOLA) {
            if (e.tipo == EV_TECLA && g->entrada.foco && e.tecla == '\t') { autocompletar(g); redib = 1; }
            else if (e.tipo == EV_TECLA && g->entrada.foco && e.tecla == TECLA_CIMA) {
                if (g->ih > 0) { g->ih--; caixa_definir(&g->entrada, g->hist[g->ih]); g->entrada.cursor = (int)strlen(g->entrada.texto); }
                redib = 1;
            } else if (e.tipo == EV_TECLA && g->entrada.foco && e.tecla == TECLA_BAIXO) {
                if (g->ih < g->nh - 1) { g->ih++; caixa_definir(&g->entrada, g->hist[g->ih]); g->entrada.cursor = (int)strlen(g->entrada.texto); }
                else { g->ih = g->nh; caixa_definir(&g->entrada, ""); }
                redib = 1;
            } else {
                int cambio = e.tipo == EV_TECLA;
                if (caixa_tratar(g->j, &g->entrada, &e)) { enviar_linea(g); ver_final(&g->salida, g->sal, g->sal_n); redib = 1; }
                else if (cambio) { pista_automatica(g); redib = 1; }
            }
            if (botao_tratar(g->j, &g->b_ejec, &e)) { enviar_linea(g); ver_final(&g->salida, g->sal, g->sal_n); redib = 1; }
            if (e.tipo != EV_TECLA && area_tratar(g->j, &g->salida, &e)) redib = 1;
            int lt = lista_tratar(g->j, &g->vars, &e);
            if (lt == LISTA_ATIVOU && g->vars.sel >= 0) {
                const char *n = motor_nombre_variable(g->m, g->vars.sel);
                if ((int)strlen(g->entrada.texto) + (int)strlen(n) < (int)sizeof g->entrada.texto - 1) {
                    strcat(g->entrada.texto, n);
                    g->entrada.cursor = (int)strlen(g->entrada.texto);
                }
                g->entrada.foco = true;
                redib = 1;
            } else if (lt == LISTA_SELECIONOU) redib = 1;
            if (e.tipo == EV_MENU) redib = 1;
            if (g->salida.topo < 0) g->salida.topo = 0;
        } else if (g->pestana == P_RESOLVER) {
            int c = combo_tratar(g->j, &g->combo, &e);
            if (c == COMBO_SELECIONOU) { disponer_resolver(g); poner_ejemplo(g); g->res_n = 0; g->res[0] = 0; area_definir(&g->resultado, "", 0); redib = 1; }
            int n = filas_campo(g);
            for (int i = 0; i < n; i++) if (caixa_tratar(g->j, &g->campos[i], &e)) { resolver_problema(g); redib = 1; }
            if (e.tipo == EV_TECLA) redib = 1;
            if (botao_tratar(g->j, &g->b_resolver, &e)) { resolver_problema(g); redib = 1; }
            if (botao_tratar(g->j, &g->b_ejemplo, &e)) { poner_ejemplo(g); redib = 1; }
            if (e.tipo != EV_TECLA && area_tratar(g->j, &g->resultado, &e)) redib = 1;
            if (e.tipo == EV_MENU) redib = 1;
        } else {
            gesto_grafico(g, &e, &redib);
            if (botao_tratar(g->j, &g->b_ajustar, &e)) { g->auto_vista = 1; redib = 1; }
            if (botao_tratar(g->j, &g->b_rejilla, &e)) { figura_t *f = motor_figura(g->m); f->rejilla = !f->rejilla; redib = 1; }
            if (botao_tratar(g->j, &g->b_limpiar, &e)) { ejecutar_texto(g, "clf();"); g->version = motor_figura(g->m)->version; g->auto_vista = 1; redib = 1; }
            if (botao_tratar(g->j, &g->b_png, &e) || caixa_tratar(g->j, &g->ruta, &e)) { guardar_png(g); redib = 1; }
            if (e.tipo == EV_TECLA && g->ruta.foco) redib = 1;
        }
        if (redib) dibujar(g);
    }
    jan_fechar(g->j);
    free(g->sal); free(g->res); free(g->buf); free(g->acum);
    return 0;
}
#endif
