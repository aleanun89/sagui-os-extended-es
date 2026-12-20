/* paneles.c
 *
 * Micropolis para SaguiOS (D660) -- los paneles fijos de la interfaz: barra superior (menú con iconos, fondos,
 * población, fecha y velocidad), herramientas a la izquierda (agrupadas, con globo de coste), panel derecho (ciudad,
 * minimapa con capas y leyenda, demanda RCI, consulta) y barra inferior.
 */

#include "ui.h"
#include "mp_idioma.h"
#include "mp_evaluate.h"
#include "mp_tool.h"
#include "mp_ext.h"

#include <stdio.h>
#include <string.h>

static const char *const k_meses[12] = { N_("ene"), N_("feb"), N_("mar"), N_("abr"), N_("may"), N_("jun"), N_("jul"), N_("ago"), N_("sep"), N_("oct"), N_("nov"), N_("dic") };

/* ------------------------------------------------------------------ */
/* Barra superior                                                       */
/* ------------------------------------------------------------------ */

/* Ficha de un dato con icono: devuelve su ancho. Se dibuja de derecha a izquierda (xder es el borde derecho). */
static int ficha(App *a, int xder, int y, int ico, const char *txt, Uint32 col, const char *pista)
{
    int w = ui_ancho(a, a->f_b, txt) + 44;
    SDL_Rect r = { xder - w, y, w, 34 };
    ui_redondo(a, r, 8, C_CARTA, 255);
    ui_icono(a, ico, r.x + 10, r.y + 7, 20, col, 255);
    ui_texto(a, a->f_b, txt, r.x + 35, r.y + 9, C_TEXTO);
    if (ui_hover(a, r) && pista) {
        snprintf(a->ayuda, sizeof(a->ayuda), "%s", pista);
    }
    return w;
}

/* D674b: res_pop, com_pop, ind_pop y los demás contadores del censo se ponen a cero en cada ciclo y suben mientras se recorre
 * el mapa (fases 1 a 8). Evaluar a mitad daría población y puntuación de un censo parcial: se espera a que acabe. */
void evaluar_ciudad(App *a)
{
    if (mp_censo_parcial(a->sim)) { a->eval_pend = 1; return; }
    a->eval_pend = 0;
    mp_city_evaluation(a->sim);
}

void panel_superior(App *a)
{
    MpSim *sim = a->sim;
    SDL_Rect area = { 0, 0, a->W, TOP_H };

    if (a->eval_pend) evaluar_ciudad(a);
    const struct { int ico, ven; const char *pista; } bt[] = {
        { ICO_NUEVA, -1, TR("Nueva ciudad, con o sin módulos (Ctrl+N)") },
        { ICO_ABRIR, -2, TR("Abrir una ciudad (Ctrl+O)") },
        { ICO_GUARDAR, -3, TR("Guardar la ciudad (Ctrl+S)") },
        { ICO_ESCENARIOS, VEN_ESCENARIOS, TR("Escenarios") },
        { 0, 0, NULL },
        { ICO_PRESUPUESTO, VEN_PRESUPUESTO, TR("Presupuesto (F2)") },
        { ICO_EVALUACION, VEN_EVALUACION, TR("Evaluación (F3)") },
        { 0, 0, NULL },
        { ICO_AYUDA, VEN_AYUDA, TR("Ayuda (F1)") },
        { ICO_PARADA_BUS, VEN_TRANSPORTE, TR("Transporte público: líneas, flota y tarifas") },
        { ICO_HOTEL, VEN_TURISMO, TR("Turismo: atractivo, visitantes, hoteles y tasa hotelera") },
        { ICO_AJUSTES, VEN_AJUSTES, TR("Ajustes: tamaño de los botones y paneles") },
    };
    static const int vel_ico[4] = { ICO_PAUSA, ICO_PLAY1, ICO_PLAY2, ICO_PLAY3 };
    const char *const velp[4] = { TR("Pausa (Espacio)"), TR("Lenta (2)"), TR("Normal (3)"), TR("Rápida (4)") };
    int x = 12, i, xr, y = (TOP_H - 34) / 2;
    int bw = 36, paso = 38, sep = 9;      /* ancho y paso de los botones, y hueco del separador */
    char b[64], b2[32];

    ui_rect(a, area, C_BARRA);
    ui_rect(a, (SDL_Rect){ 0, TOP_H - 1, a->W, 1 }, 0x0a0d11u);

    /* logotipo: tres edificios sobre el acento */
    {
        SDL_Rect l = { x, (TOP_H - 30) / 2, 30, 30 };
        ui_redondo(a, l, 8, C_ACENTO, 255);
        ui_rect(a, (SDL_Rect){ l.x + 6, l.y + 14, 5, 10 }, ui_sobre_acento);
        ui_rect(a, (SDL_Rect){ l.x + 12, l.y + 7, 6, 17 }, ui_sobre_acento);
        ui_rect(a, (SDL_Rect){ l.x + 19, l.y + 11, 5, 13 }, ui_sobre_acento);
        x += 38;
        int extra = ((mp_ext_modulos(sim) & MPX_TRANSPORTE) ? 1 : 0) + ((mp_ext_modulos(sim) & MPX_TURISMO) ? 1 : 0);
        if (a->W >= 1000 + 60 * extra) {      /* D666: sin el nombre si los botones de los módulos no caben */
            ui_texto(a, a->f_t, "Micropolis", x, (TOP_H - 20) / 2, C_TEXTO);
            x += ui_ancho(a, a->f_t, "Micropolis") + 16;
        }
        if (extra && a->W < 1000) { bw = 31; paso = 32; sep = 5; }   /* D674b: que el dinero no tape Turismo y Ajustes */
    }
    for (i = 0; i < (int)(sizeof(bt) / sizeof(bt[0])); i++) {
        SDL_Rect r = { x, (TOP_H - 36) / 2, bw, 36 };
        if (bt[i].ven == VEN_TRANSPORTE && !(mp_ext_modulos(sim) & MPX_TRANSPORTE)) continue;   /* D665 */
        if (bt[i].ven == VEN_TURISMO && !(mp_ext_modulos(sim) & MPX_TURISMO)) continue;         /* D666 */
        if (bt[i].pista == NULL) {
            ui_rect(a, (SDL_Rect){ x + sep / 2, 14, 1, TOP_H - 28 }, C_BORDE);
            x += sep;
            continue;
        }
        if (ui_boton_ico(a, r, bt[i].ico, bt[i].ven > 0 && a->ventana == bt[i].ven, bt[i].pista)) {
            if (bt[i].ven == -1) a->ventana = VEN_NUEVA;           /* elige los módulos (D664) */
#ifdef __ANDROID__
            else if (bt[i].ven == -2 || bt[i].ven == -3) {      /* D665: la ventana de ciudades */
                a->ventana = VEN_ARCHIVO;
                a->archivo_modo = bt[i].ven == -3;
                a->archivo_pag = 0;
                a->archivo_conf[0] = 0;
            }
#else
            else if (bt[i].ven == -2) app_abrir(a);
            else if (bt[i].ven == -3) app_guardar(a);
#endif
            else {
                a->ventana = a->ventana == bt[i].ven ? VEN_NINGUNA : bt[i].ven;
                if (a->ventana == VEN_EVALUACION) evaluar_ciudad(a);
            }
        }
        x += paso;
    }

    /* velocidad (control segmentado), de derecha a izquierda */
    xr = a->W - 10;
    {
        SDL_Rect g = { xr - 4 * 34 - 8, y, 4 * 34 + 8, 34 };
        ui_redondo(a, g, 9, C_CARTA, 255);
        for (i = 0; i < 4; i++) {
            SDL_Rect r = { g.x + 4 + i * 34, g.y + 3, 34, 28 };
            if (ui_boton_ico(a, r, vel_ico[i], sim->sim_speed == i, velp[i])) {
                app_velocidad(a, i);
            }
        }
        xr = g.x - 8;
    }
    {
        int year = sim->starting_year + sim->city_time / 48;
        int mes = (sim->city_time % 48) / 4;
        snprintf(b, sizeof(b), "%s %d", TR(k_meses[mes % 12]), year);
        xr -= ficha(a, xr, y, ICO_CALENDARIO, b, 0x9fb4c8u, TR("Fecha de la ciudad")) + 8;
    }
    xr -= ficha(a, xr, y, ICO_PERSONAS, ui_num(b2, mp_poblacion_censada(sim)), C_ZONA_R, TR("Población")) + 8;
    snprintf(b, sizeof(b), "$%s", ui_num(b2, sim->total_funds));
    ficha(a, xr, y, ICO_MONEDA, b, sim->total_funds < 1000 ? C_MALO : C_AVISO, TR("Fondos de la ciudad"));
}

/* ------------------------------------------------------------------ */
/* Herramientas                                                         */
/* ------------------------------------------------------------------ */

#define HG 4       /* separación */

/* D665: el tamaño de los botones sale de los ajustes; si con tres columnas no caben todas las herramientas (con los
 * módulos hay muchas), el panel se ensancha a cuatro, cinco o seis columnas, y solo como último recurso los botones
 * encogen. Devuelve el lado del botón, las columnas y el ancho del panel. */
static void herr_metricas(App *a, int alto, int *hb_o, int *cols_o, int *ancho_o)
{
    static const int lados[3] = { 34, 42, 52 };
    HerrDef lista[48];
    int n = herr_lista(a, lista, 48), hb = lados[a->herr_tam < 0 || a->herr_tam > 2 ? 1 : a->herr_tam], cols = 3;
    int i, ult = -1, cuenta = 0, maxg = 1;

    /* más columnas que el grupo más largo no ahorran filas */
    for (i = 0; i < n; i++) {
        if (lista[i].grupo != ult) { cuenta = 0; ult = lista[i].grupo; }
        if (++cuenta > maxg) maxg = cuenta;
    }
    if (maxg > 6) maxg = 6;
    for (;;) {
        int col = 0, filas = 0, grupos = 0, h;
        ult = -1;
        for (i = 0; i < n; i++) {
            if (lista[i].grupo != ult) { grupos++; filas++; col = 0; ult = lista[i].grupo; }
            else if (++col == cols) { filas++; col = 0; }
        }
        h = 10 + grupos * 21 + filas * (hb + HG) + 80;
        if (h <= alto) break;
        if (cols < maxg) cols++;
        else if (hb > 28) hb -= 4;
        else break;
    }
    *hb_o = hb;
    if (cols > maxg) cols = maxg < 3 ? 3 : maxg;
    *cols_o = cols;
    *ancho_o = cols * (hb + HG) - HG + 16;
    if (*ancho_o < LEFT_W) *ancho_o = LEFT_W;
}

int panel_herramientas_ancho(App *a, int alto)
{
    int hb, cols, w;
    herr_metricas(a, alto, &hb, &cols, &w);
    return w;
}

void panel_herramientas(App *a, SDL_Rect area)
{
    HerrDef lista[48];
    int n = herr_lista(a, lista, 48);
    int i, y, col = 0, ult = -1, HB, COLS, ancho, x0, ilado;
    char b[96], b2[24];
    const HerrDef *sel = NULL;

    herr_metricas(a, area.h, &HB, &COLS, &ancho);
    x0 = area.x + (area.w - (COLS * (HB + HG) - HG)) / 2;
    ilado = HB * 32 / 42;
    col = 0;
    ult = -1;
    y = area.y + 10;

    ui_rect(a, area, C_PANEL);
    ui_rect(a, (SDL_Rect){ area.x + area.w - 1, area.y, 1, area.h }, 0x0a0d11u);
    for (i = 0; i < n; i++) {
        const HerrDef *h = &lista[i];
        SDL_Rect r;
        int hover, activo = h->tool == a->tool, cost;

        if (h->grupo != ult) {
            if (ult >= 0) y += HB + 6;
            ui_texto_mayus(a, a->f_xs, TR(herr_grupos[h->grupo]), x0 + 4, y, C_TENUE);
            y += 15;
            col = 0;
            ult = h->grupo;
        } else if (col == COLS) {
            col = 0;
            y += HB + HG;
        }
        if (activo) sel = h;
        r = (SDL_Rect){ x0 + col * (HB + HG), y, HB, HB };
        hover = ui_hover(a, r);
        if (activo) {
            ui_redondo(a, r, 9, C_ACENTO, 255);
            ui_redondo(a, (SDL_Rect){ r.x + 2, r.y + 2, r.w - 4, r.h - 4 }, 7, ui_mezcla(C_CARTA, C_ACENTO, 70), 255);
        } else {
            ui_redondo(a, r, 9, hover ? C_HOVER : C_CARTA, 255);
        }
        ui_icono(a, h->icono, r.x + (HB - ilado) / 2, r.y + (HB - ilado) / 2 - (hover && !activo ? 1 : 0), ilado, 0xffffffu, 255);
        if (hover) {
            char l1[64], l2[96];
            cost = herr_coste(h->tool);
            if (h->tecla && cost > 0) snprintf(l1, sizeof(l1), TR("$%s  ·  tecla %c"), ui_num(b2, cost), h->tecla - 32);
            else if (cost > 0) snprintf(l1, sizeof(l1), "$%s", ui_num(b2, cost));
            else snprintf(l1, sizeof(l1), TR("Gratis  ·  tecla %c"), h->tecla - 32);
            snprintf(l2, sizeof(l2), "%s", es_herramienta_desc(h->tool));
            ui_globo(a, r, es_herramienta(h->tool), l1, l2, cost > a->sim->total_funds ? C_MALO : C_AVISO);
            snprintf(a->ayuda, sizeof(a->ayuda), "%s: %s", es_herramienta(h->tool), es_herramienta_desc(h->tool));
            if (ui_clic(a, r)) {
                a->tool = h->tool;
            }
        }
        col++;
    }
    y += HB + 16;

    /* la herramienta elegida, abajo */
    if (sel != NULL && y + 64 < area.y + area.h) {
        SDL_Rect c = { area.x + 8, area.y + area.h - 72, area.w - 16, 62 };
        int cost = herr_coste(sel->tool);
        ui_redondo(a, c, 9, C_CARTA, 255);
        ui_icono(a, sel->icono, c.x + 8, c.y + 8, 32, 0xffffffu, 255);
        ui_texto(a, a->f_b, es_herramienta(sel->tool), c.x + 46, c.y + 9, C_TEXTO);
        if (cost > 0) snprintf(b, sizeof(b), "$%s", ui_num(b2, cost));
        else snprintf(b, sizeof(b), "%s", TR("Gratis"));
        ui_texto(a, a->f_s, b, c.x + 46, c.y + 27, cost > a->sim->total_funds ? C_MALO : C_AVISO);
        int hw, hh;
        herr_medida(sel->tool, &hw, &hh);
        if (hw > 1 || hh > 1) {
            snprintf(b, sizeof(b), "%dx%d", hw, hh);
            ui_texto(a, a->f_s, b, c.x + 46, c.y + 43, C_TENUE);
        } else if (a->subsuelo) {
            ui_texto(a, a->f_s, TR("subsuelo"), c.x + 46, c.y + 43, C_AZUL);
        }
    }
}

/* ------------------------------------------------------------------ */
/* Panel derecho                                                        */
/* ------------------------------------------------------------------ */

void modulos_consulta(App *a, int x, int y, char *b, int n);
void modulos_resumen(App *a, SDL_Rect c);

static void titulo_carta(App *a, SDL_Rect c, const char *t)
{
    ui_texto_mayus(a, a->f_xs, t, c.x + 12, c.y + 10, C_TENUE);
}

/* Barra vertical de demanda centrada en cero. */
static void barra_demanda(App *a, int x, int ymid, int alto, const char *t, int valor, int maximo, Uint32 col)
{
    int h = valor * alto / maximo;
    if (h > alto) h = alto;
    if (h < -alto) h = -alto;
    ui_redondo(a, (SDL_Rect){ x, ymid - alto, 22, 2 * alto }, 5, 0x141920u, 255);
    if (h > 0) ui_redondo(a, (SDL_Rect){ x, ymid - h, 22, h }, h >= 10 ? 5 : 2, col, 255);
    else if (h < 0) ui_redondo(a, (SDL_Rect){ x, ymid, 22, -h }, -h >= 10 ? 5 : 2, ui_mezcla(col, 0x141920u, 150), 255);
    ui_texto_c(a, a->f_b, t, (SDL_Rect){ x, ymid + alto + 2, 22, 18 }, col);
}

/* D665: el panel plegado: una barra estrecha con el botón para ampliarlo, la demanda en tres barritas y la capa */
static void panel_derecho_plegado(App *a, SDL_Rect area)
{
    MpSim *sim = a->sim;
    static const char *const let[3] = { "R", "C", "I" };
    static const Uint32 col[3] = { C_ZONA_R, C_ZONA_C, C_ZONA_I };
    int v[3], maxv[3] = { 2000, 1500, 1500 }, i, x = area.x + 8, y = area.y + 10, ymid, h = 56;
    SDL_Rect c;

    v[0] = sim->res_valve; v[1] = sim->com_valve; v[2] = sim->ind_valve;
    ui_rect(a, area, C_PANEL);
    ui_rect(a, (SDL_Rect){ area.x, area.y, 1, area.h }, 0x0a0d11u);
    if (ui_boton_ico(a, (SDL_Rect){ x, y, area.w - 16, 40 }, ICO_IZQ, 0, TR("Mostrar el panel de información (F7)"))) { a->der_plegado = 0; ajustes_guardar(a); }
    y += 52;
    c = (SDL_Rect){ x, y, area.w - 16, 2 * h + 34 };
    ui_redondo(a, c, 8, C_CARTA, 255);
    ymid = c.y + 8 + h;
    ui_rect(a, (SDL_Rect){ c.x + 4, ymid, c.w - 8, 1 }, C_BORDE);
    for (i = 0; i < 3; i++) {
        int bx = c.x + 6 + i * 14, bh = v[i] * h / maxv[i];
        if (bh > h) bh = h;
        if (bh < -h) bh = -h;
        if (bh > 0) ui_rect(a, (SDL_Rect){ bx, ymid - bh, 10, bh }, col[i]);
        else if (bh < 0) ui_rect(a, (SDL_Rect){ bx, ymid + 1, 10, -bh }, ui_mezcla(col[i], C_PANEL, 110));
        ui_texto_c(a, a->f_xs, let[i], (SDL_Rect){ bx - 2, c.y + c.h - 20, 14, 16 }, col[i]);
    }
    if (ui_hover(a, c)) snprintf(a->ayuda, sizeof(a->ayuda), "%s", TR("Demanda de zonas R C I: hacia arriba, hacen falta más"));
    y += c.h + 12;
    {
        int nc = capas_total(a);
        if (ui_boton_ico(a, (SDL_Rect){ x, y, area.w - 16, 40 }, ICO_CAPAS, a->capa != CAPA_CIUDAD, TR("Capa siguiente del minimapa (F4)"))) {
            a->capa = (a->capa + 1) % nc;
            mini_actualizar(a);
        }
    }
}

void panel_derecho(App *a, SDL_Rect area, SDL_Rect vista)
{
    MpSim *sim = a->sim;
    int x = area.x + 10, y = area.y + 10, w = area.w - 20;
    char b[96], b2[32];
    SDL_Rect c, mini;
    int mh;

    if (a->der_plegado) {
        panel_derecho_plegado(a, area);
        return;
    }
    ui_rect(a, area, C_PANEL);
    ui_rect(a, (SDL_Rect){ area.x, area.y, 1, area.h }, 0x0a0d11u);

    /* ciudad */
    c = (SDL_Rect){ x, y, w, 66 };
    ui_redondo(a, c, 10, C_CARTA, 255);
    if (sim->city_name[0]) {
        snprintf(b, sizeof(b), "%s", sim->city_name);
    } else if (a->ruta[0]) {           /* sin nombre: el del fichero, sin la carpeta ni el .cty, con mayúscula */
        const char *n = strrchr(a->ruta, '/');
        size_t l;
        snprintf(b, sizeof(b), "%s", n ? n + 1 : a->ruta);
        l = strlen(b);
        if (l > 4 && strcmp(b + l - 4, ".cty") == 0) b[l - 4] = 0;
        if (b[0] >= 'a' && b[0] <= 'z') b[0] = (char)(b[0] - 32);
    } else {
        snprintf(b, sizeof(b), "%s", TR("Ciudad nueva"));
    }
    if (ui_boton_ico(a, (SDL_Rect){ c.x + c.w - 34, c.y + 6, 28, 28 }, ICO_DER, 0, TR("Plegar el panel de información (F7)"))) { a->der_plegado = 1; ajustes_guardar(a); }
    {   /* el nombre, recortado para no pisar el botón */
        size_t l = strlen(b);
        while (l > 1 && ui_ancho(a, a->f_t, b) > c.w - 56) {
            do { b[--l] = 0; } while (l > 0 && ((unsigned char)b[l] & 0xc0) == 0x80);
        }
    }
    ui_texto(a, a->f_t, b, c.x + 12, c.y + 9, C_TEXTO);
    {
        const char *cl = es_clase(sim->city_class);
        int cw = ui_ancho(a, a->f_xs, cl) + 16;
        SDL_Rect chip = { c.x + 12, c.y + 37, cw, 18 };
        ui_redondo(a, chip, 9, ui_mezcla(C_CARTA, C_ACENTO, 90), 255);
        ui_texto_c(a, a->f_xs, cl, chip, C_ACENTO2);
        snprintf(b, sizeof(b), TR("Puntuación %d"), sim->city_score);
        ui_texto(a, a->f_s, b, chip.x + cw + 8, c.y + 39, C_TENUE);
    }
    y += c.h + 10;

    /* minimapa y capas */
    {   /* D674b: en una ventana baja el minimapa se encoge (hasta 110 px) para que quepa la tarjeta de población */
        int total = 66 + 10 + (MINI_H + 84 + 10) + (118 + 10) + (78 + 10) + 10;
        mh = MINI_H;
        if (total > area.h) mh = MINI_H - (total - area.h) < 110 ? 110 : MINI_H - (total - area.h);
    }
    c = (SDL_Rect){ x, y, w, mh + 84 };
    ui_redondo(a, c, 10, C_CARTA, 255);
    mini = (SDL_Rect){ c.x + (w - MINI_W) / 2, c.y + 8, MINI_W, mh };
    mini_dibujar(a, mini, vista);
    if (ui_clic(a, mini)) {
        mini_clic(a, mini, a->click_x, a->click_y);
        a->arrastra = 4;
    }
    if (!a->bloquea && a->arrastra == 4 && a->boton_izq && ui_dentro((SDL_Rect){ mini.x - 20, mini.y - 20, mini.w + 40, mini.h + 40 }, a->mx, a->my)) {
        int mx = a->mx < mini.x ? mini.x : (a->mx >= mini.x + mini.w ? mini.x + mini.w - 1 : a->mx);
        int my = a->my < mini.y ? mini.y : (a->my >= mini.y + mini.h ? mini.y + mini.h - 1 : a->my);
        mini_clic(a, mini, mx, my);
    }
    {
        int yy = mini.y + mini.h + 10;
        SDL_Rect izq = { c.x + 8, yy, 28, 28 }, der = { c.x + w - 36, yy, 28, 28 };
        int nc = capas_total(a);
        if (ui_boton_ico(a, izq, ICO_IZQ, 0, TR("Capa anterior (Mayús+F4)"))) { a->capa = (a->capa + nc - 1) % nc; mini_actualizar(a); }
        if (ui_boton_ico(a, der, ICO_DER, 0, TR("Capa siguiente (F4)"))) { a->capa = (a->capa + 1) % nc; mini_actualizar(a); }
        ui_icono(a, ICO_CAPAS, c.x + 44, yy + 4, 20, C_TENUE, 255);
        ui_texto(a, a->f_b, capa_nombre(a, a->capa), c.x + 70, yy + 6, C_TEXTO);
        yy += 34;
        /* leyenda */
        {
            Uint32 c0, c1, c2;
            const char *bajo, *alto;
            mini_leyenda_app(a, &c0, &c1, &c2, &bajo, &alto);
            if (bajo != NULL) {
                int i, lw = w - 24;
                for (i = 0; i < lw; i++) {
                    int t = i * 255 / (lw - 1);
                    Uint32 cc = t < 128 ? ui_mezcla(c0, c1, t * 2) : ui_mezcla(c1, c2, (t - 128) * 2);
                    ui_rect(a, (SDL_Rect){ c.x + 12 + i, yy, 1, 6 }, cc);
                }
                ui_texto(a, a->f_xs, bajo, c.x + 12, yy + 9, C_TENUE);
                ui_texto_d(a, a->f_xs, alto, c.x + 12 + lw, yy + 9, C_TENUE);
            } else if (a->capa == CAPA_ENERGIA) {
                ui_circulo(a, c.x + 17, yy + 8, 4, 0x3fd08cu, 255);
                ui_texto(a, a->f_xs, TR("con luz"), c.x + 25, yy + 3, C_TENUE);
                ui_circulo(a, c.x + 87, yy + 8, 4, C_MALO, 255);
                ui_texto(a, a->f_xs, TR("sin luz"), c.x + 95, yy + 3, C_TENUE);
                ui_circulo(a, c.x + 155, yy + 8, 4, C_AVISO, 255);
                ui_texto(a, a->f_xs, TR("red"), c.x + 163, yy + 3, C_TENUE);
            } else {
                ui_texto(a, a->f_xs, a->capa == CAPA_CIUDAD ? TR("Clic o arrastra para moverte") : TR("Resaltada la zona elegida"),
                         c.x + 12, yy + 3, C_TENUE);
            }
        }
    }
    y += c.h + 10;

    /* demanda */
    c = (SDL_Rect){ x, y, w, 118 };
    ui_redondo(a, c, 10, C_CARTA, 255);
    titulo_carta(a, c, TR("DEMANDA"));
    {
        int ymid = c.y + 66, bx = c.x + 24;
        ui_rect(a, (SDL_Rect){ c.x + 14, ymid, 3 * 22 + 2 * 18 + 20, 1 }, C_BORDE);
        barra_demanda(a, bx, ymid, 34, "R", sim->res_valve, 2000, C_ZONA_R);
        barra_demanda(a, bx + 40, ymid, 34, "C", sim->com_valve, 1500, C_ZONA_C);
        barra_demanda(a, bx + 80, ymid, 34, "I", sim->ind_valve, 1500, C_ZONA_I);
        /* D674b: al lado, el mismo valor que dibuja la barra (la demanda del motor, de -2000 a 2000 en las viviendas y de
         * -1500 a 1500 en comercio e industria); antes ponía la población y no coincidía con la altura de las barras */
        static const char *const nom[3] = { N_("RESIDENCIAL"), N_("COMERCIAL"), N_("INDUSTRIAL") };
        const int val[3] = { sim->res_valve, sim->com_valve, sim->ind_valve };
        int k;
        for (k = 0; k < 3; k++) {
            char num[24];
            snprintf(num, sizeof(num), "%s%s", val[k] > 0 ? "+" : "", ui_num(b2, val[k]));
            ui_texto(a, a->f_xs, TR(nom[k]), c.x + 138, c.y + 30 + 28 * k, C_TENUE);
            ui_texto(a, a->f_s, num, c.x + 138, c.y + 41 + 28 * k, val[k] > 0 ? C_TEXTO : C_TENUE);
        }
    }
    if (ui_hover(a, c)) snprintf(a->ayuda, sizeof(a->ayuda), "%s", TR("Demanda de zonas: hacia arriba, hacen falta más de ese tipo"));
    y += c.h + 10;

    /* D674b: población de cada zona, aparte de la demanda. En el motor res_pop, com_pop e ind_pop son unidades de 20
     * habitantes y la población de la ciudad es (res + (com + ind) * 8) * 20 (mp_evaluate.c); se rotulan como habitantes
     * equivalentes con ese mismo peso. Salen de la copia del censo completo (censo_*), no de res_pop & co., que suben desde
     * 0 en cada ciclo; la barra superior usa esa misma copia (mp_poblacion_censada), así que las tres cifras suman el total. */
    if (y + 78 <= area.y + area.h - 4) {
        const int32_t hab[3] = { sim->censo_res * 20, sim->censo_com * 160, sim->censo_ind * 160 };
        static const char *const nom3[3] = { N_("Residencial"), N_("Comercial"), N_("Industrial") };
        static const Uint32 col3[3] = { C_ZONA_R, C_ZONA_C, C_ZONA_I };
        int k;
        c = (SDL_Rect){ x, y, w, 78 };
        ui_redondo(a, c, 10, C_CARTA, 255);
        titulo_carta(a, c, TR("POBLACIÓN POR ZONA"));
        for (k = 0; k < 3; k++) {
            ui_circulo(a, c.x + 15, c.y + 36 + 15 * k, 3, col3[k], 255);
            ui_texto(a, a->f_s, TR(nom3[k]), c.x + 24, c.y + 29 + 15 * k, C_TEXTO);
            ui_texto_d(a, a->f_s, ui_num(b2, hab[k]), c.x + c.w - 12, c.y + 29 + 15 * k, C_TEXTO);
        }
        if (ui_hover(a, c)) snprintf(a->ayuda, sizeof(a->ayuda), "%s", TR("Habitantes equivalentes de cada zona, con el peso que usa la población total (comercio e industria pesan 8 veces)"));
        y += c.h + 10;
    }

    /* consulta */
    if (a->consulta_x >= 0 && y + 110 < area.y + area.h) {
        int qx = a->consulta_x, qy = a->consulta_y, yy;
        char ext[96];
        modulos_consulta(a, qx, qy, ext, sizeof(ext));
        c = (SDL_Rect){ x, y, w, ext[0] && y + 128 < area.y + area.h ? 128 : 112 };
        ui_redondo(a, c, 10, C_CARTA, 255);
        snprintf(b, sizeof(b), TR("CONSULTA  (%d, %d)"), qx, qy);
        titulo_carta(a, c, b);
        yy = c.y + 28;
        {
            const char *const n[5] = { TR("Valor del suelo"), TR("Crimen"), TR("Contaminación"), TR("Tráfico"), TR("Densidad") };
            const MpMap *m[5] = { &sim->land_value_map, &sim->crime_rate_map, &sim->pollution_density_map,
                                  &sim->traffic_density_map, &sim->population_density_map };
            static const Uint32 col[5] = { 0x3a9d6cu, 0x8a5acdu, 0xa64fd8u, 0xe8c13bu, 0x3c9fb8u };
            int i;
            for (i = 0; i < 5; i++) {
                int v = mp_map_world_get(m[i], qx, qy), bw;
                ui_texto(a, a->f_s, n[i], c.x + 12, yy, C_TEXTO);
                bw = v * 70 / 255;
                if (bw > 70) bw = 70;
                ui_redondo(a, (SDL_Rect){ c.x + w - 84, yy + 4, 70, 7 }, 3, 0x141920u, 255);
                if (bw > 0) ui_redondo(a, (SDL_Rect){ c.x + w - 84, yy + 4, bw < 6 ? 6 : bw, 7 }, 3, col[i], 255);
                yy += 16;
            }
        }
        if (c.h > 112) ui_texto(a, a->f_xs, ext, c.x + 12, yy + 1, C_ACENTO2);
    } else if (a->sim->ext != NULL) {
        uint32_t m = mp_ext_modulos(a->sim);
        int cx, cy, hay = mp_ext_consejo(a->sim, 0, &cx, &cy) != NULL;     /* D669: el primer consejo */
        int h = 52 + 16 * (((m & MPX_AGUA) ? 1 : 0) + ((m & MPX_TRANSPORTE) ? 1 : 0) + ((m & MPX_TURISMO) ? 2 : 0) +
                           ((m & MPX_SOLAR) ? 1 : 0) + ((m & MPX_EDUCACION) ? 2 : 0) + ((m & MPX_APARCAMIENTOS) ? 1 : 0) +
                           (hay ? 3 : 0));
        if (y + h < area.y + area.h) modulos_resumen(a, (SDL_Rect){ x, y, w, h });
    }
}

/* Lo que dicen los módulos de una casilla (una línea). */
void modulos_consulta(App *a, int x, int y, char *b, int n)
{
    const char *const tipo[3] = { TR("calle"), TR("avenida"), TR("autovía") };
    const char *const modo[3] = { TR("autobús"), TR("tranvía"), TR("metro") };
    MpSim *sim = a->sim;
    uint32_t m = mp_ext_modulos(sim);
    int k = 0, c;
    b[0] = 0;
    if (!m) return;
    if (mp_test_bounds(x, y)) {      /* D669: edificios del subsuelo con su casilla arriba y centrales solares */
        int ed = (mp_ext_sub(sim, x, y) & MPX_S_EDIF) >> MPX_S_EDIF_SH, i = x * MP_WORLD_H + y;
        const char *const nom[MPX_E_N] = { "", TR("bomba de agua"), TR("depósito"), TR("depuradora"), TR("estación de metro") };
        if (ed != MPX_E_NADA) {
            const char *estado = !mp_ext_edificio_funciona(sim, i) ? TR(" sin calle: no funciona") :
                                 (ed == MPX_E_BOMBA && !mpx_corriente_cerca(sim, x, y) ? TR(" sin corriente") : "");
            k += snprintf(b + k, n - k, "%s%s ", nom[ed], estado);
        }
        if ((c = mp_ext_solar_de(sim, x, y)) >= 0) {
            k += snprintf(b + k, n - k, TR("central solar: %d casillas este mes "), mp_ext(sim)->solares[c].produccion);
        }
        if ((c = mp_ext_edif_de(sim, x, y)) >= 0) {      /* D674 */
            const MpxEdif *ed = &mp_ext(sim)->edif[c];
            k += snprintf(b + k, n - k, "%s%s ", mp_ext_nombre_edif(ed->tipo),
                          (ed->estado & MPX_EDIF_FUNCIONA) ? "" : (!(ed->estado & MPX_EDIF_CALLE) ? TR(": sin calle, no funciona") :
                                                                   TR(": sin corriente, no funciona")));
        }
        if (k >= n) return;
    }
    if (mp_ext_es_carretera(sim, x, y) && (m & (MPX_CARRETERAS | MPX_CONTROL))) {
        uint8_t v = mp_ext_via(sim, x, y);
        k += snprintf(b + k, n - k, "%s%s ", tipo[mp_ext_tipo_via(sim, x, y)],
                      (v & MPX_V_ROTONDA) ? TR(" con rotonda") : ((v & MPX_V_SEMAFORO) ? TR(" con semáforos") : ""));
    }
    if ((m & MPX_AGUA) && k < n) {
        int ag = mp_ext_agua(sim, x, y);
        k += snprintf(b + k, n - k, "%s", ag == 1 ? TR("· red de agua ") : (ag == 2 ? TR("· con agua ") : (ag == 3 ? TR("· tubería seca ") : TR("· sin agua "))));
    }
    if ((m & MPX_TRANSPORTE) && k < n && (c = mp_ext_cobertura(sim, x, y)) >= 0) {
        k += snprintf(b + k, n - k, "· %s ", modo[c]);
    }
    if ((m & MPX_TURISMO) && k < n && (c = mp_ext_hotel_de(sim, x, y)) >= 0) {     /* D666 */
        const MpxHotel *h = &mp_ext(sim)->hoteles[c];
        if (h->plazas > 0) snprintf(b + k, n - k, TR("· hotel: %d de %d plazas ocupadas"), h->ocupadas, h->plazas);
        else snprintf(b + k, n - k, "%s", TR("· hotel cerrado (sin crecer o sin corriente)"));
    }
}

/* Tarjeta con el estado de los módulos (cuando no hay casilla consultada). */
void modulos_resumen(App *a, SDL_Rect c)
{
    MpExt *e = mp_ext(a->sim);
    char b[96], b2[24];
    int yy = c.y + 28;
    ui_redondo(a, c, 10, C_CARTA, 255);
    titulo_carta(a, c, a->subsuelo ? TR("SUBSUELO") : TR("MODULOS"));
    if (e->modulos & MPX_AGUA) {
        snprintf(b, sizeof(b), TR("Agua: %d zonas con agua, %d sin"), e->zonas_con_agua, e->zonas_sin_agua);
        ui_texto(a, a->f_s, b, c.x + 12, yy, e->zonas_sin_agua > e->zonas_con_agua ? C_MALO : C_TEXTO);
        yy += 16;
    }
    if (e->modulos & MPX_TRANSPORTE) {
        snprintf(b, sizeof(b), TR("Viajes: bus %d, tranvía %d, metro %d, tren %d"), e->viajes_mes[0], e->viajes_mes[1], e->viajes_mes[2],
                 e->viajes_mes[3]);
        ui_texto(a, a->f_s, b, c.x + 12, yy, C_TEXTO);
        yy += 16;
    }
    if (e->modulos & MPX_TURISMO) {     /* D666 */
        snprintf(b, sizeof(b), TR("Atractivo %d · %s visitantes/mes"), e->tur_atractivo, ui_num(b2, e->tur_demanda));
        ui_texto(a, a->f_s, b, c.x + 12, yy, C_TEXTO);
        yy += 16;
        snprintf(b, sizeof(b), TR("%d hoteles · %d plazas · %d %% llenos"), e->n_hoteles, (int)e->tur_plazas, e->tur_ocupacion);
        ui_texto(a, a->f_s, b, c.x + 12, yy, e->tur_demanda > e->tur_plazas ? C_AVISO : C_TEXTO);
        yy += 16;
    }
    if (e->modulos & MPX_SOLAR) {       /* D669 */
        snprintf(b, sizeof(b), TR("Solar: %d centrales · %d casillas este mes"), e->n_solares, (int)e->solar_produccion);
        ui_texto(a, a->f_s, b, c.x + 12, yy, C_TEXTO);
        yy += 16;
    }
    if (e->modulos & MPX_EDUCACION) {   /* D674 */
        snprintf(b, sizeof(b), TR("Educación media %d · %d edificios"), e->edu_indice, e->edu_funcionan);
        ui_texto(a, a->f_s, b, c.x + 12, yy, e->edu_indice < 25 && e->edu_residentes > 2000 ? C_AVISO : C_TEXTO);
        yy += 16;
        snprintf(b, sizeof(b), TR("Colegio %d %% · instituto %d %% · universidad %d %%"), e->edu_cob[0], e->edu_cob[1],
                 e->edu_cob[2]);
        ui_texto(a, a->f_s, b, c.x + 12, yy, C_TENUE);
        yy += 16;
    }
    if (e->modulos & MPX_APARCAMIENTOS) {
        snprintf(b, sizeof(b), TR("Aparcamientos: %d · %d viajes aparcan al mes"), e->n_aparca, (int)e->aparca_mes);
        ui_texto(a, a->f_s, b, c.x + 12, yy, C_TEXTO);
        yy += 16;
    }
    snprintf(b, sizeof(b), TR("Mantenimiento: $%s al año"), ui_num(b2, e->mantenimiento));
    ui_texto(a, a->f_s, b, c.x + 12, yy, C_TENUE);
    {   /* D669: el primer consejo de los módulos; un clic lleva a su casilla */
        int cx, cy;
        const char *t = mp_ext_consejo(a->sim, 0, &cx, &cy);
        if (t != NULL) {
            SDL_Rect r = { c.x + 6, yy + 16, c.w - 12, 44 };
            char l1[160];
            int corte = -1, j;
            ui_texto(a, a->f_xs, TR("CONSEJO"), c.x + 12, yy + 17, C_AVISO);
            snprintf(l1, sizeof(l1), "%s", t);
            /* en dos líneas si no cabe: se corta en el último espacio que quepa */
            for (j = 0; l1[j]; j++) {
                if (l1[j] != ' ') continue;
                l1[j] = 0;
                if (ui_ancho(a, a->f_xs, l1) <= c.w - 24) corte = j;
                l1[j] = ' ';
            }
            if (ui_ancho(a, a->f_xs, l1) > c.w - 24 && corte > 0) {
                l1[corte] = 0;
                ui_texto(a, a->f_xs, l1, c.x + 12, yy + 30, C_TEXTO);
                ui_texto(a, a->f_xs, l1 + corte + 1, c.x + 12, yy + 42, C_TEXTO);
            } else {
                ui_texto(a, a->f_xs, l1, c.x + 12, yy + 30, C_TEXTO);
            }
            if (ui_hover(a, r)) snprintf(a->ayuda, sizeof(a->ayuda), "%s", t);
            if (cx >= 0 && ui_clic(a, r)) {
                a->tgt_x = cx + 0.5f;
                a->tgt_y = cy + 0.5f;
                a->tgt_on = 1;
            }
            return;
        }
    }
    if (ui_hover(a, c)) snprintf(a->ayuda, sizeof(a->ayuda), "%s", TR("F5: ver el subsuelo (agua y metro)"));
}

/* ------------------------------------------------------------------ */
/* Barra inferior                                                       */
/* ------------------------------------------------------------------ */

void panel_inferior(App *a, SDL_Rect area, SDL_Rect vista)
{
    char b[160];
    int tx, ty;

    ui_rect(a, area, C_BARRA);
    ui_rect(a, (SDL_Rect){ area.x, area.y, area.w, 1 }, 0x0a0d11u);
#ifdef __ANDROID__
    ui_texto(a, a->f_s, a->ayuda[0] ? a->ayuda : TR("Toca una herramienta y luego el mapa (arrastra para trazar). Dos dedos: mover y zoom; con la lupa, un dedo mueve."),
#else
    ui_texto(a, a->f_s, a->ayuda[0] ? a->ayuda : TR("Elige una herramienta a la izquierda y haz clic en el mapa. Rueda: zoom; botón derecho: mover."),
#endif
             area.x + 10, area.y + 6, C_TENUE);
    mapa_de_pantalla(a, vista, a->mx, a->my, &tx, &ty);
    if (ui_dentro(vista, a->mx, a->my) && mp_test_bounds(tx, ty)) {
        snprintf(b, sizeof(b), TR("(%d, %d)   zoom %d px"), tx, ty, mapa_lado(a));
    } else {
        snprintf(b, sizeof(b), TR("zoom %d px"), mapa_lado(a));
    }
    ui_texto_d(a, a->f_s, b, area.x + area.w - 10, area.y + 6, C_TENUE);
}
