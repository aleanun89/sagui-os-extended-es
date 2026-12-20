/* ventanas.c
 *
 * Micropolis para SaguiOS (D660) -- ventanas de presupuesto, evaluación, ayuda y escenarios, y los avisos
 * (notificaciones que se cierran solas y llevan a la zona). Las gráficas se pintan con pintura.c en una textura
 * que solo se rehace cuando cambian los datos.
 */

#include "ui.h"
#include "mp_idioma.h"
#include "pintura.h"
#include "mp_budget.h"
#include "mp_evaluate.h"
#include "mp_message.h"
#include "mp_ext.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define HIST_PUNTOS 120

/* ------------------------------------------------------------------ */
/* Marco de las ventanas modales                                        */
/* ------------------------------------------------------------------ */

static SDL_Rect marco(App *a, int w, int h, int ico, const char *titulo)
{
    SDL_Rect full = { 0, 0, a->W, a->H };
    SDL_Rect r, cerrar;

    if (w > a->W - 16) w = a->W - 16;
    if (h > a->H - 16) h = a->H - 16;
    r.w = w; r.h = h;
    r.x = (a->W - w) / 2;
    r.y = (a->H - h) / 2;
    ui_rect_a(a, full, 0x05070au, 150);
    ui_sombra(a, r, 14, 150);
    ui_redondo_b(a, r, 14, C_PANEL, C_BORDE);
    ui_redondo(a, (SDL_Rect){ r.x + 16, r.y + 14, 32, 32 }, 9, ui_mezcla(C_CARTA, C_ACENTO, 80), 255);
    ui_icono(a, ico, r.x + 22, r.y + 20, 20, C_ACENTO2, 255);
    ui_texto(a, a->f_g, titulo, r.x + 58, r.y + 17, C_TEXTO);
    cerrar = (SDL_Rect){ r.x + r.w - 46, r.y + 12, 34, 34 };
    a->bloquea = 0;
    if (ui_boton_ico(a, cerrar, ICO_CERRAR, 0, TR("Cerrar (Esc)"))) {
        a->ventana = VEN_NINGUNA;
    }
    if (a->click && a->click_btn == SDL_BUTTON_LEFT && !ui_dentro(r, a->click_x, a->click_y) && a->arrastra != 5) {
        a->ventana = VEN_NINGUNA;
        a->click = 0;
    }
    return (SDL_Rect){ r.x + 20, r.y + 62, r.w - 40, r.h - 80 };
}

static void carta(App *a, SDL_Rect r)
{
    ui_redondo(a, r, 10, C_CARTA, 255);
}

static void seccion(App *a, int x, int y, const char *t)
{
    ui_texto_mayus(a, a->f_xs, t, x, y, C_TENUE);      /* D674c: con la tilde de Ñ y Ó (la fuente la recorta a este tamaño) */
}

/* Barra horizontal redondeada de 0..maximo. */
static void barra_h(App *a, SDL_Rect r, int valor, int maximo, Uint32 col)
{
    int w;
    ui_redondo(a, r, r.h / 2, 0x141920u, 255);
    if (maximo > 0 && valor > 0) {
        w = (int)((long long)r.w * (valor > maximo ? maximo : valor) / maximo);
        if (w < r.h) w = r.h;
        ui_redondo(a, (SDL_Rect){ r.x, r.y, w, r.h }, r.h / 2, col, 255);
    }
}

/* Deslizador: devuelve el valor (entre mn y mx) tras el clic o el arrastre. id distingue los de una ventana. */
static int deslizador(App *a, SDL_Rect r, int valor, int mn, int mx, int id, Uint32 col)
{
    static int activo = -1;
    SDL_Rect zona = { r.x - 8, r.y - 10, r.w + 16, r.h + 20 };
    int kx, hover;

    a->bloquea = 0;
    hover = ui_hover(a, zona);
    if (ui_clic(a, zona)) {
        activo = id;
        a->arrastra = 5;
    }
    a->bloquea = 1;
    if (a->arrastra == 5 && activo == id && a->boton_izq) {
        int v = mn + (int)((long long)(a->mx - r.x) * (mx - mn) * 2 + r.w) / (2 * r.w);
        valor = v < mn ? mn : (v > mx ? mx : v);
    } else if (activo == id && !a->boton_izq) {
        activo = -1;
    }
    kx = r.x + (int)((long long)(valor - mn) * r.w / (mx > mn ? mx - mn : 1));
    ui_redondo(a, (SDL_Rect){ r.x, r.y + r.h / 2 - 3, r.w, 6 }, 3, 0x141920u, 255);
    ui_redondo(a, (SDL_Rect){ r.x, r.y + r.h / 2 - 3, kx - r.x + 3, 6 }, 3, col, 255);
    ui_circulo(a, kx, r.y + r.h / 2, hover || activo == id ? 9 : 8, 0xffffffu, 255);
    ui_circulo(a, kx, r.y + r.h / 2, 4, col, 255);
    return valor;
}

/* Interruptor: devuelve 1 si se pulsó. */
static int interruptor(App *a, SDL_Rect r, int encendido, const char *t)
{
    int c;
    SDL_Rect zona = { r.x, r.y, r.w + 10 + ui_ancho(a, a->f_n, t), r.h };
    a->bloquea = 0;
    c = ui_clic(a, zona);
    a->bloquea = 1;
    ui_redondo(a, r, r.h / 2, encendido ? C_ACENTO : C_HOVER, 255);
    ui_circulo(a, encendido ? r.x + r.w - r.h / 2 : r.x + r.h / 2, r.y + r.h / 2, r.h / 2 - 3, 0xffffffu, 255);
    ui_texto(a, a->f_n, t, r.x + r.w + 10, r.y + (r.h - 16) / 2, C_TEXTO);
    return c;
}

/* Un botón dentro de una ventana modal (los botones normales no responden con a->bloquea). */
static int boton_v(App *a, SDL_Rect r, const char *t, int estilo, const char *pista)
{
    int r2;
    a->bloquea = 0;
    r2 = ui_boton(a, r, t, estilo, pista);
    a->bloquea = 1;
    return r2;
}

static int boton_ico_v(App *a, SDL_Rect r, int ico, int activo, const char *pista)
{
    int r2;
    a->bloquea = 0;
    r2 = ui_boton_ico(a, r, ico, activo, pista);
    a->bloquea = 1;
    return r2;
}

/* ------------------------------------------------------------------ */
/* Presupuesto                                                          */
/* ------------------------------------------------------------------ */

static const float k_f_levels[3] = { 1.4f, 1.2f, 0.8f };

static float nivel_f(const MpSim *sim)
{
    int lvl = sim->game_level;
    if (lvl < 0 || lvl > 2) lvl = 0;
    return k_f_levels[lvl];
}

/* Lo que se recaudará al año. D666: con impuestos por sector o turismo, `por` (si no es NULL) recibe cada parte (los
 * tres sectores y la tasa hotelera), ya con el multiplicador de la dificultad. */
static int estimar_impuestos(const MpSim *sim, int tasa, int32_t por[MPX_NSECTORES + 1])
{
    int32_t t;
    int k;

    t = (int32_t)sim->total_pop * (int32_t)sim->land_value_average;
    t = t / 120;
    t = t * tasa;
    if (sim->ext) {
        t = mp_ext_recaudacion(sim, t, por);
        if (por != NULL) {
            for (k = 0; k <= MPX_NSECTORES; k++) por[k] = (int32_t)((float)por[k] * nivel_f(sim));
        }
    }
    return (int)((float)t * nivel_f(sim));
}

/* D666: una fila de impuesto: nombre, cifra, botones y deslizador, y lo que recauda. Devuelve la tasa nueva. */
static int fila_impuesto(App *a, SDL_Rect k, int y, const char *nombre, int tasa, int id, Uint32 col, int32_t recauda)
{
    char b[48], b2[32];
    int t2 = tasa;
    ui_circulo(a, k.x + 20, y + 13, 5, col, 255);
    ui_texto(a, a->f_b, nombre, k.x + 32, y + 4, C_TEXTO);
    snprintf(b, sizeof(b), "%d %%", tasa);
    ui_texto(a, a->f_b, b, k.x + 150, y + 4, C_AVISO);
    if (boton_ico_v(a, (SDL_Rect){ k.x + 196, y + 2, 24, 24 }, ICO_MENOS, 0, TR("Bajar")) && t2 > 0) t2--;
    t2 = deslizador(a, (SDL_Rect){ k.x + 230, y + 6, 190, 16 }, t2, 0, MPX_TASA_MAX, id, col);
    if (boton_ico_v(a, (SDL_Rect){ k.x + 430, y + 2, 24, 24 }, ICO_MAS, 0, TR("Subir")) && t2 < MPX_TASA_MAX) t2++;
    snprintf(b, sizeof(b), "$%s", ui_num(b2, recauda));
    ui_texto_d(a, a->f_b, b, k.x + k.w - 16, y + 4, C_TEXTO);
    return t2;
}

static void cifra(App *a, SDL_Rect c, const char *titulo, const char *valor, Uint32 col)
{
    ui_texto(a, a->f_xs, titulo, c.x, c.y, C_TENUE);
    ui_texto(a, a->f_g, valor, c.x, c.y + 14, col);
}

void ven_presupuesto(App *a)
{
    MpSim *sim = a->sim;
    uint32_t mods = mp_ext_modulos(sim);
    int filas_imp = ((mods & MPX_IMPUESTOS) ? 3 : 0) + ((mods & MPX_TURISMO) ? 1 : 0);
    SDL_Rect c = marco(a, 640, 520 + (filas_imp ? filas_imp * 32 + ((mods & MPX_IMPUESTOS) ? -8 : 28) : 0),
                       ICO_PRESUPUESTO, TR("Presupuesto"));
    char b[64], b2[64];
    int y = c.y, i, ingresos, gastos, manual = !sim->auto_budget, tasa;
    int32_t por[MPX_NSECTORES + 1];
    struct { const char *n; int32_t fondo; float *pct; Uint32 col; } dep[3];
    SDL_Rect k;

    dep[0].n = TR("Policía");     dep[0].fondo = sim->police_fund; dep[0].pct = &sim->police_percent; dep[0].col = 0x4f7fe0u;
    dep[1].n = TR("Bomberos");    dep[1].fondo = sim->fire_fund;   dep[1].pct = &sim->fire_percent;   dep[1].col = 0xe2553du;
    dep[2].n = TR("Carreteras");  dep[2].fondo = sim->road_fund;   dep[2].pct = &sim->road_percent;   dep[2].col = 0x9aa3adu;

    /* impuestos */
    if (mods & (MPX_IMPUESTOS | MPX_TURISMO)) {
        /* D666: un impuesto por sector (o el único) y la tasa hotelera */
        static const Uint32 k_col[MPX_NSECTORES] = { C_ZONA_R, C_ZONA_C, C_ZONA_I };
        MpExt *e = mp_ext(sim);
        int yy, kk, nt;
        ingresos = estimar_impuestos(sim, sim->city_tax, por);
        k = (SDL_Rect){ c.x, y, c.w, 40 + filas_imp * 32 + ((mods & MPX_IMPUESTOS) ? 22 : 58) };
        carta(a, k);
        seccion(a, k.x + 14, k.y + 12, (mods & MPX_IMPUESTOS) ? TR("IMPUESTOS POR SECTOR") : TR("IMPUESTOS"));
        ui_texto(a, a->f_xs, TR("RECAUDA AL AÑO"), k.x + k.w - 120, k.y + 12, C_TENUE);
        yy = k.y + 34;
        if (mods & MPX_IMPUESTOS) {
            for (kk = 0; kk < MPX_NSECTORES; kk++, yy += 32) {
                nt = fila_impuesto(a, k, yy, mp_ext_nombre_sector(kk), e->tasa[kk], 20 + kk, k_col[kk], por[kk]);
                if (nt != e->tasa[kk]) mp_ext_poner_tasa(sim, kk, nt);
            }
        } else {
            nt = fila_impuesto(a, k, yy, TR("Impuesto"), sim->city_tax, 1, C_AVISO, por[0] + por[1] + por[2]);
            if (nt != sim->city_tax) mp_set_city_tax(sim, (int16_t)nt);
            yy += 32;
        }
        if (mods & MPX_TURISMO) {
            nt = fila_impuesto(a, k, yy, TR("Tasa hotelera"), e->tasa_hotel, 30, 0x3fd0c8u, por[MPX_NSECTORES]);
            if (nt != e->tasa_hotel) {
                mp_ext_poner_tasa_hotel(sim, nt);
                mp_ext_fase(sim, 11);
            }
            yy += 32;
        }
        snprintf(b, sizeof(b), TR("Impuesto medio: %d %%. %s"), sim->city_tax,
                 sim->city_tax > 9 ? TR("Alto: frena el crecimiento.") : TR("Entre 5 y 9 % la ciudad crece bien."));
        ui_texto(a, a->f_s, b, k.x + 14, yy + 2, sim->city_tax > 9 ? C_MALO : C_TENUE);
        y += k.h + 12;
    } else {
    k = (SDL_Rect){ c.x, y, c.w, 92 };
    carta(a, k);
    seccion(a, k.x + 14, k.y + 12, TR("IMPUESTOS"));
    snprintf(b, sizeof(b), "%d %%", sim->city_tax);
    ui_texto(a, a->f_g, b, k.x + 14, k.y + 32, C_AVISO);
    if (boton_ico_v(a, (SDL_Rect){ k.x + 92, k.y + 34, 28, 28 }, ICO_MENOS, 0, TR("Bajar los impuestos")) && sim->city_tax > 0) {
        mp_set_city_tax(sim, (int16_t)(sim->city_tax - 1));
    }
    tasa = deslizador(a, (SDL_Rect){ k.x + 134, k.y + 38, 210, 18 }, sim->city_tax, 0, 20, 1, C_AVISO);
    if (tasa != sim->city_tax) mp_set_city_tax(sim, (int16_t)tasa);
    if (boton_ico_v(a, (SDL_Rect){ k.x + 356, k.y + 34, 28, 28 }, ICO_MAS, 0, TR("Subir los impuestos")) && sim->city_tax < 20) {
        mp_set_city_tax(sim, (int16_t)(sim->city_tax + 1));
    }
    ingresos = estimar_impuestos(sim, sim->city_tax, NULL);
    ui_texto(a, a->f_xs, TR("INGRESO ANUAL"), k.x + k.w - 170, k.y + 26, C_TENUE);
    snprintf(b, sizeof(b), "$%s", ui_num(b2, ingresos));
    ui_texto(a, a->f_t, b, k.x + k.w - 170, k.y + 42, C_TEXTO);
    ui_texto(a, a->f_s, sim->city_tax > 9 ? TR("Impuestos altos: frenan el crecimiento") : TR("Entre 5 % y 9 % la ciudad crece bien"),
             k.x + 14, k.y + 70, sim->city_tax > 9 ? C_MALO : C_TENUE);
    y += k.h + 12;
    }

    /* servicios */
    k = (SDL_Rect){ c.x, y, c.w, 182 };
    carta(a, k);
    seccion(a, k.x + 14, k.y + 12, TR("GASTO EN SERVICIOS"));
    if (interruptor(a, (SDL_Rect){ k.x + k.w - 200, k.y + 8, 38, 22 }, sim->auto_budget, TR("Reparto automático"))) {
        sim->auto_budget = !sim->auto_budget;
        sim->must_update_options = 1;
        manual = !sim->auto_budget;
    }
    gastos = 0;
    for (i = 0; i < 3; i++) {
        int yy = k.y + 44 + i * 44;
        int pct = (int)(*dep[i].pct * 100.0f + 0.5f);
        int asign;
        ui_circulo(a, k.x + 20, yy + 10, 5, dep[i].col, 255);
        ui_texto(a, a->f_b, dep[i].n, k.x + 32, yy + 2, C_TEXTO);
        snprintf(b, sizeof(b), TR("pide $%s"), ui_num(b2, dep[i].fondo));
        ui_texto(a, a->f_s, b, k.x + 32, yy + 20, C_TENUE);
        if (manual) {
            int np = deslizador(a, (SDL_Rect){ k.x + 170, yy + 2, 240, 18 }, pct, 0, 100, 10 + i, dep[i].col);
            if (np != pct) { pct = np; *dep[i].pct = pct / 100.0f; }
        } else {
            barra_h(a, (SDL_Rect){ k.x + 170, yy + 8, 240, 6 }, 100, 100, ui_mezcla(dep[i].col, C_CARTA, 60));
        }
        asign = manual ? (int)(dep[i].fondo * *dep[i].pct) : dep[i].fondo;
        snprintf(b, sizeof(b), "%d %%", manual ? pct : 100);
        ui_texto_d(a, a->f_b, b, k.x + 470, yy + 3, manual ? C_TEXTO : C_TENUE);
        snprintf(b, sizeof(b), "$%s", ui_num(b2, asign));
        ui_texto_d(a, a->f_b, b, k.x + k.w - 16, yy + 3, C_TEXTO);
        gastos += asign;
    }
    y += k.h + 12;

    /* resumen */
    k = (SDL_Rect){ c.x, y, c.w, 76 };
    carta(a, k);
    {
        int cw = k.w / 4;
        snprintf(b, sizeof(b), "$%s", ui_num(b2, ingresos));
        cifra(a, (SDL_Rect){ k.x + 16, k.y + 14, cw, 40 }, TR("INGRESOS"), b, C_ZONA_R);
        snprintf(b, sizeof(b), "$%s", ui_num(b2, gastos));
        cifra(a, (SDL_Rect){ k.x + 16 + cw, k.y + 14, cw, 40 }, TR("GASTOS"), b, 0xe8907au);
        snprintf(b, sizeof(b), "%s$%s", ingresos - gastos < 0 ? "-" : "+", ui_num(b2, ingresos - gastos < 0 ? gastos - ingresos : ingresos - gastos));
        cifra(a, (SDL_Rect){ k.x + 16 + 2 * cw, k.y + 14, cw, 40 }, TR("BALANCE"), b, ingresos - gastos < 0 ? C_MALO : C_ACENTO2);
        snprintf(b, sizeof(b), "$%s", ui_num(b2, sim->total_funds));
        cifra(a, (SDL_Rect){ k.x + 16 + 3 * cw, k.y + 14, cw, 40 }, TR("FONDOS"), b, C_AVISO);
    }
    y += k.h + 10;
    if (sim->ext != NULL) {      /* D664: el mantenimiento de los módulos se cobra aparte, también en enero */
        char bm[128];
        snprintf(bm, sizeof(bm), TR("Mantenimiento de los módulos: $%s al año (el año pasado, $%s)."),
                 ui_num(b2, mp_ext(sim)->mantenimiento), ui_num(b2 + 16, mp_ext(sim)->ultimo_cobro));
        ui_texto(a, a->f_s, bm, c.x + 2, y + 2, C_AVISO);
        y += 16;
    }
    ui_texto(a, a->f_s, TR("El presupuesto se cobra y se paga una vez al año, en enero. Los cambios valen desde ya."), c.x + 2, y + 10, C_TENUE);
    if (boton_v(a, (SDL_Rect){ c.x + c.w - 120, c.y + c.h - 34, 120, 34 }, TR("Hecho"), 1, NULL)) {
        a->ventana = VEN_NINGUNA;
    }
}

/* ------------------------------------------------------------------ */
/* Evaluación                                                           */
/* ------------------------------------------------------------------ */

typedef struct Grafica {
    SDL_Texture *tex;
    int w, h;
    unsigned huella;
} Grafica;

static unsigned huella_series(int16_t *serie[3], int n, int base, int largo, int w, int h)
{
    unsigned hh = 2166136261u ^ (unsigned)(largo * 131 + w * 7 + h);
    int s, i;
    for (s = 0; s < n; s++) {
        for (i = 0; i < HIST_PUNTOS; i++) hh = (hh ^ (unsigned)(uint16_t)serie[s][base + i]) * 16777619u;
    }
    return hh;
}

/* Gráfica de hasta 3 series con relleno degradado bajo cada línea; la textura solo se rehace si cambian los datos. */
static void grafica(App *a, Grafica *g, SDL_Rect r, const char *titulo, int largo, int centrada,
                    int16_t *serie[3], const Uint32 col[3], const char *const nombres[3], int n)
{
    int s, base = largo ? 120 : 0;
    SDL_Rect area = { r.x + 12, r.y + 34, r.w - 24, r.h - 62 };
    unsigned hh;

    carta(a, r);
    ui_texto(a, a->f_b, titulo, r.x + 14, r.y + 11, C_TEXTO);
    if (g->tex == NULL || g->w != area.w || g->h != area.h) {
        if (g->tex) SDL_DestroyTexture(g->tex);
        g->w = area.w; g->h = area.h;
        g->tex = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, g->w, g->h);
        if (g->tex) SDL_SetTextureBlendMode(g->tex, SDL_BLENDMODE_BLEND);
        g->huella = 0;
    }
    hh = huella_series(serie, n, base, largo, g->w, g->h);
    if (g->tex && hh != g->huella) {
        static uint32_t *px;
        static int cap;
        Lienzo l;
        int s2, i, x, maxv = 1, w = g->w, h = g->h;
        static float pts[HIST_PUNTOS][2];

        if (cap < w * h) {
            free(px);
            px = malloc((size_t)w * h * 4);
            cap = px ? w * h : 0;
        }
        if (px) {
            l.px = px; l.w = w; l.h = h;
            lz_limpiar(&l, 0);
            for (i = 1; i < 4; i++) lz_linea(&l, 0, (float)h * i / 4, (float)w, (float)h * i / 4, 1.0f, 0x16ffffffu);
            for (s2 = 0; s2 < n; s2++) {
                for (i = 0; i < HIST_PUNTOS; i++) {
                    if (serie[s2][base + i] > maxv) maxv = serie[s2][base + i];
                }
            }
            if (centrada) maxv = 255;
            for (s2 = 0; s2 < n; s2++) {
                uint32_t c = 0xff000000u | col[s2];
                for (i = 0; i < HIST_PUNTOS; i++) {
                    int v = serie[s2][base + i];
                    if (v < 0) v = 0;
                    pts[i][0] = (float)(w - 2) - (float)i * (w - 4) / (HIST_PUNTOS - 1);
                    pts[i][1] = (float)(h - 3) - (float)v * (h - 8) / maxv;
                }
                for (x = 0; x < w; x++) {
                    float fi = ((float)(w - 2) - x) * (HIST_PUNTOS - 1) / (w - 4);
                    int i0 = (int)fi, y, yt;
                    float t = fi - i0;
                    if (fi < 0 || i0 >= HIST_PUNTOS - 1) continue;
                    yt = (int)(pts[i0][1] + (pts[i0 + 1][1] - pts[i0][1]) * t);
                    for (y = yt < 0 ? 0 : yt; y < h; y++) {
                        lz_punto(&l, x, y, c, 46 - 40 * (y - yt) / (h - yt + 1));
                    }
                }
                for (i = 1; i < HIST_PUNTOS; i++) lz_linea(&l, pts[i - 1][0], pts[i - 1][1], pts[i][0], pts[i][1], 2.0f, c);
            }
            SDL_UpdateTexture(g->tex, NULL, px, w * 4);
            g->huella = hh;
        }
    }
    if (g->tex) SDL_RenderCopy(a->ren, g->tex, NULL, &area);
    ui_texto(a, a->f_xs, largo ? TR("hace 120 años") : TR("hace 10 años"), area.x, area.y + area.h + 4, C_TENUE);
    ui_texto_d(a, a->f_xs, TR("ahora"), area.x + area.w, area.y + area.h + 4, C_TENUE);
    {
        int lx = r.x + r.w - 14;
        for (s = n - 1; s >= 0; s--) {
            int tw = ui_ancho(a, a->f_s, nombres[s]);
            lx -= tw;
            ui_texto(a, a->f_s, nombres[s], lx, r.y + 12, C_TENUE);
            ui_circulo(a, lx - 9, r.y + 19, 4, col[s], 255);
            lx -= 22;
        }
    }
}

void ven_evaluacion(App *a)
{
    static int largo = 0;
    static Grafica g1, g2;
    MpSim *sim = a->sim;
    SDL_Rect c = marco(a, 800, 620, ICO_EVALUACION, TR("Evaluación de la ciudad"));
    char b[96], b2[40];
    int i, nprob;
    int si = sim->city_yes, no = 100 - si;
    int16_t *pob[3] = { sim->res_hist, sim->com_hist, sim->ind_hist };
    int16_t *eco[3] = { sim->money_hist, sim->crime_hist, sim->pollution_hist };
    static const Uint32 col_pob[3] = { C_ZONA_R, C_ZONA_C, C_ZONA_I };
    static const Uint32 col_eco[3] = { 0xd9dde2u, C_MALO, 0xb06fe0u };
    const char *const n_pob[3] = { TR("Residencial"), TR("Comercial"), TR("Industrial") };
    const char *const n_eco[3] = { TR("Dinero"), TR("Crimen"), TR("Contaminación") };
    SDL_Rect k;
    int cw = (c.w - 12) / 2;

    /* opinión */
    k = (SDL_Rect){ c.x, c.y, cw, 96 };
    carta(a, k);
    seccion(a, k.x + 14, k.y + 12, TR("¿HACE BIEN SU TRABAJO EL ALCALDE?"));
    snprintf(b, sizeof(b), "%d %%", si);
    ui_texto(a, a->f_g, b, k.x + 14, k.y + 32, si >= 50 ? C_ACENTO2 : C_MALO);
    ui_texto(a, a->f_s, si >= 50 ? TR("de los vecinos dice que sí") : TR("de los vecinos dice que sí (pocos)"), k.x + 80, k.y + 38, C_TENUE);
    {
        SDL_Rect bar = { k.x + 14, k.y + 66, k.w - 28, 12 };
        int ws = (bar.w * si) / 100;
        ui_redondo(a, bar, 6, ui_mezcla(C_MALO, C_CARTA, 60), 255);
        if (ws > 0) ui_redondo(a, (SDL_Rect){ bar.x, bar.y, ws < 12 ? 12 : ws, bar.h }, 6, C_ACENTO, 255);
        (void)no;
    }

    /* estadísticas */
    k = (SDL_Rect){ c.x + cw + 12, c.y, cw, 96 };
    carta(a, k);
    seccion(a, k.x + 14, k.y + 12, TR("PUNTOS"));
    snprintf(b, sizeof(b), "%d", sim->city_score);
    ui_texto(a, a->f_g, b, k.x + 14, k.y + 30, C_AVISO);
    snprintf(b, sizeof(b), "%s%d", sim->city_score_delta >= 0 ? "+" : "", sim->city_score_delta);
    ui_texto(a, a->f_s, b, k.x + 20 + ui_ancho(a, a->f_g, "0000"), k.y + 37, sim->city_score_delta >= 0 ? C_ACENTO2 : C_MALO);
    {
        int x2 = k.x + k.w / 2 - 6, yy = k.y + 12;
        snprintf(b, sizeof(b), "%s", es_clase(sim->city_class));
        ui_texto(a, a->f_xs, TR("CLASE"), x2, yy, C_TENUE);
        ui_texto(a, a->f_b, b, x2, yy + 12, C_TEXTO);
        snprintf(b, sizeof(b), "%s (%s%s)", ui_num(b2, sim->city_pop), sim->city_pop_delta >= 0 ? "+" : "",
                 ui_num(b2 + 20, sim->city_pop_delta));
        ui_texto(a, a->f_xs, TR("HABITANTES"), x2, yy + 36, C_TENUE);
        ui_texto(a, a->f_b, b, x2, yy + 48, C_TEXTO);
        snprintf(b, sizeof(b), TR("Valor catastral: $%s"), ui_num(b2, sim->city_assessed_value));
        ui_texto(a, a->f_s, b, k.x + 14, k.y + 70, C_TENUE);
    }

    /* problemas */
    k = (SDL_Rect){ c.x, c.y + 108, c.w, 110 };
    carta(a, k);
    seccion(a, k.x + 14, k.y + 12, TR("PROBLEMAS PRINCIPALES"));
    nprob = mp_count_problems(sim);
    if (nprob == 0) {
        ui_texto(a, a->f_n, TR("Ninguno: los vecinos están contentos."), k.x + 14, k.y + 36, C_TENUE);
    }
    for (i = 0; i < nprob && i < 4; i++) {
        int p = mp_get_problem_number(sim, i);
        int v = mp_get_problem_votes(sim, i);
        int col = i % 2, fila = i / 2;
        int x0 = k.x + 14 + col * (k.w / 2), y0 = k.y + 34 + fila * 34;
        ui_texto(a, a->f_n, es_problema(p), x0, y0, C_TEXTO);
        barra_h(a, (SDL_Rect){ x0, y0 + 19, k.w / 2 - 80, 7 }, v, 100, i == 0 ? C_MALO : C_AVISO);
        snprintf(b, sizeof(b), "%d %%", v);
        ui_texto(a, a->f_b, b, x0 + k.w / 2 - 70, y0 + 13, C_TENUE);
    }

    /* gráficas */
    {
        int gy = c.y + 230, gh = c.h - 230 - 44;
        if (boton_v(a, (SDL_Rect){ c.x + c.w - 220, c.y + c.h - 34, 104, 32 }, TR("10 años"), largo ? 0 : 1, NULL)) largo = 0;
        if (boton_v(a, (SDL_Rect){ c.x + c.w - 108, c.y + c.h - 34, 108, 32 }, TR("120 años"), largo ? 1 : 0, NULL)) largo = 1;
        grafica(a, &g1, (SDL_Rect){ c.x, gy, cw, gh }, TR("Población"), largo, 0, pob, col_pob, n_pob, 3);
        grafica(a, &g2, (SDL_Rect){ c.x + cw + 12, gy, cw, gh }, TR("Economía"), largo, 1, eco, col_eco, n_eco, 3);
        ui_texto(a, a->f_s, TR("La evaluación se rehace cada año."), c.x + 2, c.y + c.h - 26, C_TENUE);
    }
}

/* ------------------------------------------------------------------ */
/* Ayuda y escenarios                                                   */
/* ------------------------------------------------------------------ */

static void tecla(App *a, int x, int y, const char *k, const char *t)
{
    int w = ui_ancho(a, a->f_b, k) + 14;
    if (w < 26) w = 26;
    ui_redondo(a, (SDL_Rect){ x, y + 2, w, 22 }, 5, 0x0f1318u, 255);
    ui_redondo(a, (SDL_Rect){ x, y, w, 22 }, 5, C_HOVER, 255);
    ui_texto_c(a, a->f_b, k, (SDL_Rect){ x, y, w, 22 }, C_TEXTO);
    ui_texto(a, a->f_n, t, x + w + 10, y + 3, C_TEXTO);
}

void ven_ayuda(App *a)
{
    const struct { const char *k, *t; } izq[] = {
#ifdef __ANDROID__
        { TR("Tocar"), TR("usar la herramienta (arrastra: carreteras...)") },
        { TR("Dos dedos"), TR("arrastrar: mover el mapa; pellizcar: zoom") },
        { TR("Lupa"), TR("un dedo mueve el mapa; tocar, consultar") },
        { TR("Atrás"), TR("cerrar la ventana abierta") },
        { TR("Botones"), TR("+ y - de la esquina del mapa: zoom") },
        { TR("Minimapa"), TR("tocar o arrastrar para ir a otro sitio") },
        { TR("Al salir"), TR("la ciudad se guarda sola") },
#else
        { TR("Clic"), TR("usar la herramienta (arrastra: carreteras...)") },
        { TR("Clic dcho."), TR("bulldozer; arrastrando, mover el mapa") },
        { TR("Rueda"), TR("zoom en el punto del ratón") },
        { TR("Flechas"), TR("mover el mapa (también los bordes)") },
        { TR("Espacio"), TR("pausa / seguir") },
        { "1 2 3 4", TR("pausa, lenta, normal, rápida") },
        { "F2", TR("presupuesto") },
        { "F3", TR("evaluación") },
        { "F4", TR("capa del minimapa") },
        { "F7", TR("plegar o ampliar el panel de información") },
        { TR("Ctrl+S"), TR("guardar  (Ctrl+O abrir, Ctrl+N nueva)") },
#endif
    };
    const struct { const char *k, *t; } der[] = {
        { "Q", TR("consultar") }, { "B", TR("bulldozer") }, { TR("R C I"), TR("zonas residencial, comercial, industrial") },
        { "T", TR("carretera") }, { "V", TR("vía de tren") }, { "E", TR("línea eléctrica") },
        { TR("U X"), TR("central de carbón, nuclear") }, { TR("P F H"), TR("comisaría, bomberos, hospital") },
        { TR("G S"), TR("iglesia, estadio") }, { TR("O A"), TR("puerto, aeropuerto") }, { TR("K Y"), TR("parque, árboles") },
    };
    SDL_Rect c = marco(a, 820, 500, ICO_AYUDA, TR("Ayuda"));
    int i, y;

    ui_texto(a, a->f_n, TR("Traza carreteras, pon zonas junto a ellas y llévales electricidad desde una central."), c.x, c.y, C_TENUE);
    ui_texto(a, a->f_n, TR("Vigila los impuestos, los servicios y lo que piden los vecinos en los avisos."), c.x, c.y + 18, C_TENUE);
    y = c.y + 50;
    for (i = 0; i < (int)(sizeof(izq) / sizeof(izq[0])); i++) tecla(a, c.x, y + i * 30, izq[i].k, izq[i].t);
    for (i = 0; i < (int)(sizeof(der) / sizeof(der[0])); i++) tecla(a, c.x + c.w / 2 + 10, y + i * 30, der[i].k, der[i].t);
}

void ven_escenarios(App *a)
{
    const char *const desc[9] = { "",
        TR("Un pueblo dormido: hazlo crecer"), TR("Terremoto: reconstruye la ciudad"), TR("Bombardeo: levántala de nuevo"),
        TR("Tráfico: arregla los atascos"), TR("Un monstruo ataca la bahía"), TR("Crimen: devuelve la seguridad"),
        TR("Fusión nuclear: recupera Boston"), TR("Inundaciones: protege la costa") };
    SDL_Rect c = marco(a, 600, 470, ICO_ESCENARIOS, TR("Escenarios"));
    int i;

    ui_texto(a, a->f_n, TR("Cada escenario es una ciudad con un problema y un plazo para resolverlo."), c.x, c.y, C_TENUE);
    for (i = 1; i <= 8; i++) {
        int col = (i - 1) % 2, fila = (i - 1) / 2;
        SDL_Rect r = { c.x + col * (c.w / 2 + 6), c.y + 28 + fila * 84, c.w / 2 - 6, 76 };
        int hover;
        a->bloquea = 0;
        hover = ui_hover(a, r);
        ui_redondo(a, r, 10, hover ? C_HOVER : C_CARTA, 255);
        if (hover) ui_redondo(a, (SDL_Rect){ r.x, r.y + 12, 3, r.h - 24 }, 1, C_ACENTO, 255);
        ui_texto(a, a->f_t, es_escenario(i), r.x + 16, r.y + 14, C_TEXTO);
        ui_texto(a, a->f_s, desc[i], r.x + 16, r.y + 42, C_TENUE);
        if (ui_clic(a, r)) {
            a->bloquea = 1;
            a->ventana = VEN_NINGUNA;
            app_escenario(a, i);
            return;
        }
        a->bloquea = 1;
    }
}

/* ------------------------------------------------------------------ */
/* Avisos                                                               */
/* ------------------------------------------------------------------ */

#ifdef __ANDROID__
/* ------------------------------------------------------------------ */
/* Abrir y guardar en Android (D665)                                    */
/* ------------------------------------------------------------------ */
/* En el móvil no hay diálogo de ficheros: una ventana con las ciudades de la carpeta de la app (que se ve desde el PC
 * por USB) ordenadas de la más reciente a la más antigua, y las de ejemplo del juego. Guardar crea una partida nueva
 * con nombre automático o sobrescribe una existente; sobrescribir y borrar piden un segundo toque. */

#include <dirent.h>
#include <sys/stat.h>
#include <time.h>
#include <stdio.h>

typedef struct { char nombre[96]; time_t t; } Fich;

static int fich_por_fecha(const void *x, const void *y)
{
    const Fich *p = x, *q = y;
    return p->t < q->t ? 1 : p->t > q->t ? -1 : 0;
}

static int fich_por_nombre(const void *x, const void *y)
{
    return strcmp(((const Fich *)x)->nombre, ((const Fich *)y)->nombre);
}

static int listar_cty(const char *dir, Fich *f, int max, int por_nombre)
{
    DIR *d = opendir(dir);
    struct dirent *e;
    int n = 0;
    if (d == NULL) return 0;
    while ((e = readdir(d)) != NULL && n < max) {
        size_t l = strlen(e->d_name);
        char r[400];
        struct stat st;
        if (l < 5 || l >= sizeof(f[0].nombre) || strcmp(e->d_name + l - 4, ".cty") != 0) continue;
        snprintf(r, sizeof(r), "%s/%s", dir, e->d_name);
        if (stat(r, &st) != 0 || !S_ISREG(st.st_mode)) continue;
        snprintf(f[n].nombre, sizeof(f[n].nombre), "%s", e->d_name);
        f[n].t = st.st_mtime;
        n++;
    }
    closedir(d);
    qsort(f, (size_t)n, sizeof(Fich), por_nombre ? fich_por_nombre : fich_por_fecha);
    return n;
}

static void sin_cty(const char *f, char *b, size_t n)
{
    size_t l;
    snprintf(b, n, "%s", f);
    l = strlen(b);
    if (l > 4 && strcmp(b + l - 4, ".cty") == 0) b[l - 4] = 0;
    if (b[0] >= 'a' && b[0] <= 'z') b[0] = (char)(b[0] - 'a' + 'A');
}

/* nombre para una partida nueva: «Ciudad 1905 - 13-12 00.25» (año de la ciudad y fecha real) */
static void nombre_nuevo(App *a, char *b, size_t n)
{
    time_t t = time(NULL);
    struct tm *tm = localtime(&t);
    char base[120], r[400];
    int k;
    snprintf(base, sizeof(base), TR("Ciudad %d - %02d-%02d %02d.%02d"), a->sim->starting_year + a->sim->city_time / 48,
             tm ? tm->tm_mday : 1, tm ? tm->tm_mon + 1 : 1, tm ? tm->tm_hour : 0, tm ? tm->tm_min : 0);
    snprintf(b, n, "%s.cty", base);
    for (k = 2; k < 50; k++) {
        struct stat st;
        snprintf(r, sizeof(r), "%s/%s", a->dir_ciudades, b);
        if (stat(r, &st) != 0) return;
        snprintf(b, n, "%s (%d).cty", base, k);
    }
}

void ven_archivo(App *a)
{
    static Fich f[200];
    enum { POR_PAG = 6, FILA = 56 };
    int guardar = a->archivo_modo == 1, ejemplos = !guardar && a->archivo_tab == 1;
    const char *dir = ejemplos ? app_dir_ejemplos() : a->dir_ciudades;
    SDL_Rect c = marco(a, 760, 600, guardar ? ICO_GUARDAR : ICO_ABRIR, guardar ? TR("Guardar la ciudad") : TR("Abrir una ciudad"));
    int n = listar_cty(dir, f, 200, ejemplos), paginas = n > 0 ? (n + POR_PAG - 1) / POR_PAG : 1, i, y = c.y;
    char b[160], r[400];

    if (a->ventana != VEN_ARCHIVO) return;            /* se cerró con la X */
    if (a->archivo_pag >= paginas) a->archivo_pag = paginas - 1;
    if (a->archivo_pag < 0) a->archivo_pag = 0;

    /* cabecera: pestañas al abrir, «partida nueva» al guardar */
    if (guardar) {
        if (boton_v(a, (SDL_Rect){ c.x, y, 300, 40 }, TR("+ Guardar como partida nueva"), 1, NULL)) {
            nombre_nuevo(a, b, sizeof(b));
            snprintf(r, sizeof(r), "%s/%s", a->dir_ciudades, b);
            if (app_guardar_ruta(a, r)) a->ventana = VEN_NINGUNA;
            return;
        }
        ui_texto(a, a->f_s, TR("o toca una partida para sobrescribirla"), c.x + 316, y + 12, C_TENUE);
    } else {
        if (boton_v(a, (SDL_Rect){ c.x, y, 170, 40 }, TR("Mis ciudades"), a->archivo_tab == 0 ? 1 : 0, NULL)) { a->archivo_tab = 0; a->archivo_pag = 0; a->archivo_conf[0] = 0; }
        if (boton_v(a, (SDL_Rect){ c.x + 180, y, 170, 40 }, TR("Ejemplos"), a->archivo_tab == 1 ? 1 : 0, NULL)) { a->archivo_tab = 1; a->archivo_pag = 0; a->archivo_conf[0] = 0; }
    }
    y += 50;
    ui_texto(a, a->f_xs, ejemplos ? TR("Ciudades de ejemplo del juego original") :
             TR("Carpeta: Android/data/org.saguios.micropolis/files/ciudades (se ve desde el PC por USB)"), c.x, y, C_TENUE);
    y += 22;

    if (n == 0) {
        ui_texto(a, a->f_n, guardar ? TR("Aún no hay partidas guardadas.") : TR("No hay ciudades guardadas: usa Guardar o copia ficheros .cty a la carpeta."),
                 c.x, y + 20, C_TENUE);
    }
    for (i = a->archivo_pag * POR_PAG; i < n && i < (a->archivo_pag + 1) * POR_PAG; i++) {
        SDL_Rect fila = { c.x, y, c.w - (ejemplos ? 0 : 58), FILA - 8 };
        SDL_Rect borrar = { c.x + c.w - 50, y, 50, FILA - 8 };
        char nom[100], fecha[40], conf_s[210], conf_b[210];
        int hover, sobre;
        struct tm *tm = localtime(&f[i].t);
        sin_cty(f[i].nombre, nom, sizeof(nom));
        snprintf(conf_s, sizeof(conf_s), "s:%s", f[i].nombre);
        snprintf(conf_b, sizeof(conf_b), "b:%s", f[i].nombre);
        snprintf(r, sizeof(r), "%s/%s", dir, f[i].nombre);
        if (tm != NULL) snprintf(fecha, sizeof(fecha), "%02d/%02d/%04d %02d:%02d", tm->tm_mday, tm->tm_mon + 1, tm->tm_year + 1900, tm->tm_hour, tm->tm_min);
        else fecha[0] = 0;

        a->bloquea = 0;
        hover = ui_hover(a, fila);
        sobre = !strcmp(a->archivo_conf, conf_s);
        ui_redondo(a, fila, 10, sobre ? ui_mezcla(C_CARTA, C_MALO, 90) : hover ? C_HOVER : C_CARTA, 255);
        if (a->ruta[0] && !strcmp(a->ruta, r)) ui_redondo(a, (SDL_Rect){ fila.x, fila.y + 10, 3, fila.h - 20 }, 1, C_ACENTO, 255);
        ui_texto(a, a->f_t, nom, fila.x + 16, fila.y + 12, C_TEXTO);
        ui_texto(a, a->f_s, sobre ? TR("Toca otra vez para sobrescribirla") : (ejemplos ? "" : fecha), fila.x + fila.w - 250, fila.y + 16,
                 sobre ? C_AVISO : C_TENUE);
        if (ui_clic(a, fila)) {
            if (!guardar) {
                a->bloquea = 1;
                if (app_abrir_ruta(a, r)) a->ventana = VEN_NINGUNA;
                return;
            }
            if (sobre) {
                a->bloquea = 1;
                a->archivo_conf[0] = 0;
                if (app_guardar_ruta(a, r)) a->ventana = VEN_NINGUNA;
                return;
            }
            snprintf(a->archivo_conf, sizeof(a->archivo_conf), "%s", conf_s);
        }
        if (!ejemplos) {
            int pide = !strcmp(a->archivo_conf, conf_b);
            hover = ui_hover(a, borrar);
            ui_redondo(a, borrar, 10, pide ? C_MALO : hover ? C_HOVER : C_CARTA, 255);
            ui_icono(a, ICO_CERRAR, borrar.x + 15, borrar.y + 14, 20, pide ? 0xffffffu : C_TENUE, 255);
            if (ui_clic(a, borrar)) {
                if (pide) {
                    remove(r);
                    if (!strcmp(a->ruta, r)) a->ruta[0] = 0;
                    a->archivo_conf[0] = 0;
                    snprintf(a->ayuda, sizeof(a->ayuda), TR("Borrada %s"), nom);
                } else {
                    snprintf(a->archivo_conf, sizeof(a->archivo_conf), "%s", conf_b);
                    snprintf(a->ayuda, sizeof(a->ayuda), TR("Toca otra vez la X roja para borrar %s"), nom);
                }
            }
        }
        a->bloquea = 1;
        y += FILA;
    }

    /* páginas */
    if (paginas > 1) {
        int py = c.y + c.h - 40;
        snprintf(b, sizeof(b), TR("Página %d de %d"), a->archivo_pag + 1, paginas);
        ui_texto_c(a, a->f_n, b, (SDL_Rect){ c.x, py, c.w, 40 }, C_TENUE);
        if (a->archivo_pag > 0 && boton_v(a, (SDL_Rect){ c.x, py, 120, 40 }, TR("< Anterior"), 0, NULL)) { a->archivo_pag--; a->archivo_conf[0] = 0; }
        if (a->archivo_pag < paginas - 1 && boton_v(a, (SDL_Rect){ c.x + c.w - 120, py, 120, 40 }, TR("Siguiente >"), 0, NULL)) { a->archivo_pag++; a->archivo_conf[0] = 0; }
    }
}
#endif

/* ------------------------------------------------------------------ */
/* Ciudad nueva: con qué módulos de ampliación (D664)                   */
/* ------------------------------------------------------------------ */

void ven_nueva(App *a)
{
    static const int ico[10] = { ICO_AVENIDA, ICO_SEMAFORO, ICO_BOMBA, ICO_PARADA_BUS, ICO_MONEDA, ICO_HOTEL, ICO_SOLAR,
                                 ICO_COLEGIO, ICO_APARCAMIENTO, ICO_PARQUE };
    SDL_Rect c = marco(a, 760, 690, ICO_NUEVA, TR("Ciudad nueva"));
    int i, k = 0, y = c.y, bw;
    char t[64];

    /* D666: tamaño del mapa y tipo de terreno */
    ui_texto(a, a->f_t, TR("Tamaño del mapa"), c.x, y, C_TEXTO);
    y += 26;
    bw = (c.w - 4 * 8) / TAM_N;
    for (i = 0; i < TAM_N; i++) {
        snprintf(t, sizeof(t), "%s %dx%d", TR(k_tamanos_nombre[i]), k_tamanos[i][0], k_tamanos[i][1]);
        if (boton_v(a, (SDL_Rect){ c.x + i * (bw + 8), y, bw, 34 }, t, a->nueva_tam == i, NULL)) a->nueva_tam = i;
    }
    y += 44;
    ui_texto(a, a->f_t, TR("Terreno"), c.x, y, C_TEXTO);
    y += 26;
    bw = (c.w - (TERRENO_N - 1) * 8) / TERRENO_N;
    for (i = 0; i < TERRENO_N; i++) {
        if (boton_v(a, (SDL_Rect){ c.x + i * (bw + 8), y, bw, 34 }, TR(k_terrenos_nombre[i]), a->nueva_terreno == i, NULL)) {
            a->nueva_terreno = i;
        }
    }
    y += 40;
    if (a->nueva_terreno >= 0 && a->nueva_terreno < TERRENO_N) {
        ui_texto(a, a->f_s, TR(k_terrenos_nota[a->nueva_terreno]), c.x + 2, y, C_TENUE);
    }
    y += 28;

    ui_texto(a, a->f_t, TR("Módulos de ampliación"), c.x, y, C_TEXTO);
    ui_texto(a, a->f_s, TR("(sin ninguno, es el Micropolis de siempre)"), c.x + 210, y + 3, C_TENUE);
    y += 28;
    for (i = 0; i < mp_ext_n_modulos; i++) {
        const MpxModulo *m = mp_ext_tabla[i];
        SDL_Rect r, caja;
        int marcado, hover;
        if (m->bit == 0) continue;
        marcado = (a->nueva_mods & m->bit) != 0;
        r = (SDL_Rect){ c.x, y, c.w, 37 };      /* D674: nueve módulos (filas más bajas, que quepa la nota) */
        a->bloquea = 0;
        hover = ui_hover(a, r);
        if (ui_clic(a, r)) {
            a->nueva_mods ^= m->bit;
            marcado = !marcado;
        }
        a->bloquea = 1;
        ui_redondo(a, r, 10, hover ? C_HOVER : C_CARTA, 255);
        if (marcado) ui_redondo(a, (SDL_Rect){ r.x, r.y + 8, 3, r.h - 16 }, 1, C_ACENTO, 255);
        ui_icono(a, ico[k < 10 ? k : 9], r.x + 18, r.y + 6, 25, 0xffffffu, 255);
        ui_texto(a, a->f_t, TR(m->nombre), r.x + 58, r.y + 1, C_TEXTO);
        ui_texto(a, a->f_s, TR(m->descripcion), r.x + 58, r.y + 20, C_TENUE);
        caja = (SDL_Rect){ r.x + r.w - 44, r.y + 7, 23, 23 };
        ui_redondo(a, caja, 6, marcado ? C_ACENTO : 0x141920u, 255);
        if (!marcado) ui_marco_a(a, caja, C_BORDE, 255);
        else ui_icono(a, ICO_MARCA, caja.x + 2, caja.y + 2, 20, ui_sobre_acento, 255);
        y += 39;
        k++;
    }
    ui_texto(a, a->f_s, (a->nueva_mods & (MPX_AGUA | MPX_TRANSPORTE)) ?
             TR("Con agua o metro, F5 (o el botón sobre el zoom) cambia a la vista del subsuelo.") :
             TR("Los módulos se guardan con la ciudad; una ciudad clásica se abre igual que siempre."), c.x + 2, y + 2, C_TENUE);
    if (boton_v(a, (SDL_Rect){ c.x + c.w - 150, c.y + c.h - 34, 150, 34 }, TR("Crear la ciudad"), 1, NULL)) {
        a->ventana = VEN_NINGUNA;
        app_nueva_conf(a, 0, a->nueva_mods, a->nueva_tam, a->nueva_terreno);
        return;
    }
    if (boton_v(a, (SDL_Rect){ c.x + c.w - 270, c.y + c.h - 34, 110, 34 }, TR("Cancelar"), 0, NULL)) {
        a->ventana = VEN_NINGUNA;
    }
}

static void poner_toast(App *a, const char *t, int x, int y, int tipo);

void ven_nuevo_aviso(App *a, const MpMsg *m)
{
    const char *t = es_aviso(m->num);
    int tipo = 1;

    if (t[0] == 0) {
        return;
    }
    switch (m->num) {
        case MP_MESSAGE_FIRE_REPORTED: case MP_MESSAGE_MONSTER_SIGHTED: case MP_MESSAGE_TORNADO_SIGHTED:
        case MP_MESSAGE_EARTHQUAKE: case MP_MESSAGE_PLANE_CRASHED: case MP_MESSAGE_SHIP_CRASHED:
        case MP_MESSAGE_TRAIN_CRASHED: case MP_MESSAGE_HELICOPTER_CRASHED: case MP_MESSAGE_FIREBOMBING:
        case MP_MESSAGE_FLOODING_REPORTED: case MP_MESSAGE_NUCLEAR_MELTDOWN: case MP_MESSAGE_RIOTS_REPORTED:
        case MP_MESSAGE_EXPLOSION_REPORTED: case MP_MESSAGE_NO_MONEY: case MP_MESSAGE_SCENARIO_LOST:
            tipo = 2; break;
        case MP_MESSAGE_REACHED_TOWN: case MP_MESSAGE_REACHED_CITY: case MP_MESSAGE_REACHED_CAPITAL:
        case MP_MESSAGE_REACHED_METROPOLIS: case MP_MESSAGE_REACHED_MEGALOPOLIS: case MP_MESSAGE_SCENARIO_WON:
        case MP_MESSAGE_STARTED_NEW_CITY: case MP_MESSAGE_LOADED_SAVED_CITY:
            tipo = 0; break;
        default: break;
    }
    poner_toast(a, t, m->x, m->y, tipo);
}

/* D669: los avisos de los módulos (edificios perdidos, bombas sin corriente, tramos cortados...). */
void ven_aviso_modulo(App *a, const MpxAviso *av)
{
    const char *const nom[MPX_E_N] = { TR("un edificio"), TR("la bomba de agua"), TR("el depósito"), TR("la depuradora"),
                                              TR("la estación de metro") };
    const char *ed = av->dato > 0 && av->dato < MPX_E_N ? nom[av->dato] : nom[0];
    char t[96];
    int tipo = 1;
    switch (av->codigo) {
        case MPX_AV_DERRIBADO: snprintf(t, sizeof(t), TR("Se ha derribado %s: lo de debajo se pierde"), ed); break;
        case MPX_AV_QUEMADO: snprintf(t, sizeof(t), TR("Se ha perdido %s (fuego o agua)"), ed); tipo = 2; break;
        case MPX_AV_SIN_CALLE: snprintf(t, sizeof(t), TR("Sin calle al lado, %s no funciona"), ed); break;
        case MPX_AV_BOMBA_SIN_LUZ: snprintf(t, sizeof(t), "%s", TR("Una bomba de agua no tiene corriente cerca")); break;
        case MPX_AV_RED_SIN_BOMBA: snprintf(t, sizeof(t), TR("Tramo de tubería sin bomba: %d zonas sin agua"), av->dato); break;
        case MPX_AV_FALTA_AGUA: snprintf(t, sizeof(t), TR("Faltan bombas: %d zonas se quedan sin agua"), av->dato); break;
        case MPX_AV_ESTACION_SOLA: snprintf(t, sizeof(t), "%s", TR("Una estación de metro no tiene túnel a otra")); break;
        case MPX_AV_SOLAR_PERDIDA:
            if (av->dato) snprintf(t, sizeof(t), "%s", TR("Central solar derribada"));
            else { snprintf(t, sizeof(t), "%s", TR("Se ha perdido una central solar (fuego o agua)")); tipo = 2; }
            break;
        case MPX_AV_EDIF_PERDIDO:       /* D674 */
            if (av->dato >> 8) snprintf(t, sizeof(t), TR("Se ha derribado: %s"), mp_ext_nombre_edif(av->dato & 255));
            else { snprintf(t, sizeof(t), TR("Se ha perdido: %s (fuego o agua)"), mp_ext_nombre_edif(av->dato & 255)); tipo = 2; }
            break;
        case MPX_AV_EDIF_SIN_CALLE:
            snprintf(t, sizeof(t), TR("%s sin calle al lado: no funciona"), mp_ext_nombre_edif(av->dato));
            break;
        case MPX_AV_EDIF_SIN_LUZ:
            snprintf(t, sizeof(t), TR("%s sin corriente: no funciona"), mp_ext_nombre_edif(av->dato));
            break;
        case MPX_AV_EDU_BAJA:           /* D674b: dice qué construir según lo que falte */
            switch ((av->dato >> 8) - 1) {
                case MPX_ED_COLEGIO: snprintf(t, sizeof(t), TR("Educación media baja (%d): construye un colegio en los barrios sin escuela"), av->dato & 255); break;
                case MPX_ED_INSTITUTO: snprintf(t, sizeof(t), TR("Educación media baja (%d): faltan institutos, construye uno"), av->dato & 255); break;
                case MPX_ED_BIBLIOTECA: snprintf(t, sizeof(t), TR("Educación media baja (%d): una biblioteca es barata y sube la educación"), av->dato & 255); break;
                case MPX_ED_UNIVERSIDAD: snprintf(t, sizeof(t), TR("Educación media baja (%d): una universidad subiría la educación"), av->dato & 255); break;
                default: snprintf(t, sizeof(t), TR("Educación media baja (%d): faltan colegios e institutos"), av->dato & 255); break;
            }
            break;
        default: return;
    }
    poner_toast(a, t, av->x, av->y, tipo);
}

static void poner_toast(App *a, const char *t, int x, int y, int tipo)
{
    int i;
    Uint32 ahora = SDL_GetTicks();
    for (i = 0; i < a->n_toasts; i++) {
        if (strcmp(a->toasts[i].texto, t) == 0) {
            a->toasts[i].nace = ahora;
            if (x >= 0 && y >= 0) { a->toasts[i].x = x; a->toasts[i].y = y; }
            return;
        }
    }
    if (a->n_toasts >= 4) {
        memmove(&a->toasts[0], &a->toasts[1], sizeof(Toast) * 3);
        a->n_toasts = 3;
    }
    snprintf(a->toasts[a->n_toasts].texto, sizeof(a->toasts[0].texto), "%s", t);
    a->toasts[a->n_toasts].x = (x >= 0 && y >= 0) ? x : -1;
    a->toasts[a->n_toasts].y = y;
    a->toasts[a->n_toasts].nace = ahora;
    a->toasts[a->n_toasts].tipo = tipo;
    a->n_toasts++;
}

#define TOAST_VIDA 8000

void ven_toasts(App *a, SDL_Rect area)
{
    Uint32 ahora = SDL_GetTicks();
    int i, y = area.y + 12;

    for (i = 0; i < a->n_toasts;) {
        if (ahora - a->toasts[i].nace > TOAST_VIDA) {
            memmove(&a->toasts[i], &a->toasts[i + 1], sizeof(Toast) * (size_t)(a->n_toasts - i - 1));
            a->n_toasts--;
        } else {
            i++;
        }
    }
    for (i = a->n_toasts - 1; i >= 0; i--) {
        Toast *t = &a->toasts[i];
        int w = ui_ancho(a, a->f_b, t->texto) + (t->x >= 0 ? 100 : 64);
        int edad = (int)(ahora - t->nace);
        int alfa = edad < 200 ? edad * 255 / 200 : (edad > TOAST_VIDA - 600 ? (TOAST_VIDA - edad) * 255 / 600 : 255);
        int desliza = edad < 200 ? (200 - edad) / 10 : 0;
        SDL_Rect r = { area.x + (area.w - w) / 2, y - desliza, w, 42 };
        Uint32 col = t->tipo == 2 ? C_MALO : (t->tipo == 1 ? C_AVISO : C_ACENTO);
        int hover = ui_hover(a, r);

        a->toast_r[i] = r;
        if (alfa < 0) alfa = 0;
        if (hover) { alfa = 255; t->nace = ahora - 300 < t->nace ? t->nace : (edad > 300 ? ahora - 300 : t->nace); }
        ui_redondo(a, (SDL_Rect){ r.x - 2, r.y + 2, r.w + 4, r.h + 4 }, 12, 0x000000u, alfa / 3);
        ui_redondo(a, r, 11, hover ? 0x1d2430u : 0x141920u, alfa * 240 / 255);
        ui_circulo(a, r.x + 21, r.y + 21, 12, col, alfa);
        ui_icono(a, t->tipo == 0 ? ICO_INFO : ICO_AVISO, r.x + 11, r.y + 11, 20, 0xffffffu, alfa);
        ui_texto(a, a->f_b, t->texto, r.x + 42, r.y + 13, C_TEXTO);
        if (t->x >= 0) {
            ui_texto_d(a, a->f_s, TR("Ver  ›"), r.x + r.w - 14, r.y + 14, ui_mezcla(col, 0xffffffu, 60));
        }
        /* lo que le queda */
        {
            int pw = (r.w - 24) * (TOAST_VIDA - edad) / TOAST_VIDA;
            if (pw > 0) ui_rect_a(a, (SDL_Rect){ r.x + 12, r.y + r.h - 3, pw, 2 }, col, alfa / 2);
        }
        if (ui_clic(a, r)) {
            if (t->x >= 0) {
                app_ir_a(a, t->x, t->y);
            }
            t->nace = ahora - TOAST_VIDA + 250;   /* se cierra */
        }
        y += 50;
    }
}

/* ------------------------------------------------------------------ */
/* Ajustes (D665): tamaño de los botones de herramientas y panel derecho */
/* ------------------------------------------------------------------ */

/* D670: el idioma del sistema: el de SaguiOS (Configuración), el del móvil o, en el PC, LC_ALL, LC_MESSAGES o LANG. */
static int idioma_sistema(void)
{
#if defined(SAGUI_MICROPOLIS)
    extern const char *idioma_actual(void);
    return mp_idioma_de_codigo(idioma_actual());
#elif defined(__ANDROID__)
    SDL_Locale *l = SDL_GetPreferredLocales();
    int i = -1, k;
    for (k = 0; l != NULL && l[k].language != NULL && i < 0; k++) i = mp_idioma_de_codigo(l[k].language);
    SDL_free(l);
    return i;
#else
    static const char *const var[3] = { "LC_ALL", "LC_MESSAGES", "LANG" };
    int k;
    for (k = 0; k < 3; k++) {
        const char *v = getenv(var[k]);
        if (v != NULL && v[0]) return mp_idioma_de_codigo(v);   /* «C» o «POSIX»: español, el original */
    }
    return -1;
#endif
}

void idioma_aplicar(const App *a)
{
    int i = a->idioma_cli > 0 ? a->idioma_cli - 1 : (a->idioma > 0 ? a->idioma - 1 : idioma_sistema());
    mp_idioma_poner(i >= 0 ? i : MP_IDIOMA_ES);
}

void ajustes_cargar(App *a)
{
    char ruta[260], l[64];
    FILE *f;
    int v;

    snprintf(ruta, sizeof(ruta), "%s/ajustes.txt", a->dir_conf);
    f = fopen(ruta, "r");
    if (f == NULL) return;
    while (fgets(l, sizeof(l), f) != NULL) {
        if (sscanf(l, "iconos=%d", &v) == 1 && v >= 0 && v <= 2) a->herr_tam = v;
        else if (sscanf(l, "panel_plegado=%d", &v) == 1) a->der_plegado = v != 0;
        else if (sscanf(l, "musica=%d", &v) == 1) a->mus_on = v != 0;                         /* D669 */
        else if (sscanf(l, "volumen_musica=%d", &v) == 1 && v >= 0 && v <= 10) a->mus_vol = v;
        else if (sscanf(l, "pantalla_completa=%d", &v) == 1) a->completa_cfg = v != 0;          /* D674c */
        else if (sscanf(l, "escala_interfaz=%d", &v) == 1 && (v == 0 || v == 100 || v == 125 || v == 150 || v == 200)) a->escala_cfg = v;
        else if (!strncmp(l, "idioma=", 7)) {                                                   /* D670 */
            char *fin = l + strcspn(l, "\r\n");
            *fin = 0;
            a->idioma = mp_idioma_de_codigo(l + 7) + 1;
        }
    }
    fclose(f);
}

void ajustes_guardar(App *a)
{
    char ruta[260];
    FILE *f;

    snprintf(ruta, sizeof(ruta), "%s/ajustes.txt", a->dir_conf);
    f = fopen(ruta, "w");
    if (f == NULL) return;
    fprintf(f, "iconos=%d\npanel_plegado=%d\nmusica=%d\nvolumen_musica=%d\n", a->herr_tam, a->der_plegado, a->mus_on, a->mus_vol);
    fprintf(f, "pantalla_completa=%d\nescala_interfaz=%d\n", a->completa_cfg, a->escala_cfg);     /* D674c */
    if (a->idioma > 0) fprintf(f, "idioma=%s\n", mp_idioma_codigo(a->idioma - 1));   /* D670: sin la línea, el del sistema */
    fclose(f);
}

void ven_ajustes(App *a)
{
    const char *const tam[3] = { TR("Pequeños"), TR("Normales"), TR("Grandes") };
    static const int k_esc[5] = { 0, 100, 125, 150, 200 };
    /* D674c: dos columnas (herramientas, panel y música a la izquierda; pantalla, interfaz e idioma a la derecha) */
    SDL_Rect c = marco(a, 860, 420, ICO_AJUSTES, TR("Ajustes"));
    int i, y = c.y, cambio = 0, x2 = c.x + 430, w2 = c.w - 430, y2 = c.y;

    a->bloquea = 1;
    seccion(a, c.x, y, TR("TAMAÑO DE LOS BOTONES DE HERRAMIENTAS"));
    y += 22;
    for (i = 0; i < 3; i++) {
        if (boton_v(a, (SDL_Rect){ c.x + i * 140, y, 134, 38 }, tam[i], a->herr_tam == i ? 1 : 0, NULL) && a->herr_tam != i) {
            a->herr_tam = i;
            cambio = 1;
        }
    }
    y += 46;
    ui_texto(a, a->f_s, TR("Si con los módulos no caben, el panel se ensancha solo."), c.x + 2, y, C_TENUE);
    y += 34;
    seccion(a, c.x, y, TR("PANEL DE INFORMACIÓN"));
    y += 22;
    if (interruptor(a, (SDL_Rect){ c.x, y, 46, 26 }, a->der_plegado, TR("Plegado: solo la demanda y la capa (F7)"))) {
        a->der_plegado = !a->der_plegado;
        cambio = 1;
    }
    y += 44;
    /* D669: música de fondo (piezas libres, ver la ayuda) */
    seccion(a, c.x, y, TR("MÚSICA"));
    y += 22;
    if (interruptor(a, (SDL_Rect){ c.x, y, 46, 26 }, a->mus_on, a->sin_musica ? TR("Música (apagada con --sin-musica)") :
                    (musica_piezas() > 0 || !a->mus_on ? TR("Música de fondo (piano y ragtime)") : TR("Música de fondo (sin tarjeta de sonido)")))) {
        a->mus_on = !a->mus_on;
        if (a->mus_on) musica_encender(a);
        cambio = 1;
    }
    y += 36;
    {
        char b[32];
        int i2;
        ui_texto(a, a->f_s, TR("Volumen"), c.x + 2, y + 8, C_TEXTO);
        if (boton_v(a, (SDL_Rect){ c.x + 90, y, 40, 32 }, "-", 0, NULL) && a->mus_vol > 0) { a->mus_vol--; cambio = 1; }
        for (i2 = 0; i2 < 10; i2++) {
            ui_redondo(a, (SDL_Rect){ c.x + 140 + i2 * 18, y + 8, 14, 16 }, 3, i2 < a->mus_vol ? C_ACENTO : 0x141920u, 255);
        }
        if (boton_v(a, (SDL_Rect){ c.x + 330, y, 40, 32 }, "+", 0, NULL) && a->mus_vol < 10) { a->mus_vol++; cambio = 1; }
        snprintf(b, sizeof(b), "%d", a->mus_vol);
        ui_texto(a, a->f_s, b, c.x + 380, y + 8, C_TENUE);
    }

    /* D674c: pantalla completa y tamaño de la interfaz */
    seccion(a, x2, y2, TR("PANTALLA"));
    y2 += 22;
    if (interruptor(a, (SDL_Rect){ x2, y2, 46, 26 }, a->completa, TR("Pantalla completa (F11)"))) {
        app_pantalla_completa(a, !a->completa);
        a->completa_cfg = a->completa;
        cambio = 1;
    }
    y2 += 44;
    seccion(a, x2, y2, TR("TAMAÑO DE LA INTERFAZ Y DE LOS TEXTOS"));
    y2 += 22;
    {
        int bw = (w2 - 4 * 6) / 5;
        char b[48];
        for (i = 0; i < 5; i++) {
            if (k_esc[i] == 0) snprintf(b, sizeof(b), "%s", TR("Auto"));
            else snprintf(b, sizeof(b), "%d %%", k_esc[i]);
            if (boton_v(a, (SDL_Rect){ x2 + i * (bw + 6), y2, bw, 36 }, b, a->escala_cfg == k_esc[i] ? 1 : 0, NULL) &&
                a->escala_cfg != k_esc[i]) {
                a->escala_cfg = k_esc[i];
                cambio = 1;
            }
        }
        y2 += 44;
        snprintf(b, sizeof(b), TR("Ahora: %d %% (%dx%d)"), a->k4 * 25, a->fis_w, a->fis_h);
        ui_texto(a, a->f_s, b, x2 + 2, y2, C_TENUE);
        y2 += 34;
    }
    /* D670: idioma de la interfaz; cada idioma va escrito en él mismo, para encontrar el propio aunque no se entienda el actual */
    seccion(a, x2, y2, TR("IDIOMA"));
    y2 += 22;
    for (i = 0; i <= MP_IDIOMA_N; i++) {
        int bw = (w2 - 2 * 6) / 3;
        SDL_Rect r = { x2 + (i % 3) * (bw + 6), y2 + (i / 3) * 44, bw, 38 };
        if (boton_v(a, r, i == 0 ? TR("Del sistema") : mp_idioma_nombre(i - 1), a->idioma == i ? 1 : 0, NULL) && a->idioma != i) {
            a->idioma = i;
            idioma_aplicar(a);
            mini_actualizar(a);
            cambio = 1;
        }
    }
    if (cambio) ajustes_guardar(a);
    if (boton_v(a, (SDL_Rect){ c.x + c.w - 120, c.y + c.h - 34, 120, 34 }, TR("Hecho"), 1, NULL)) a->ventana = VEN_NINGUNA;
}

/* ------------------------------------------------------------------ */
/* Transporte público (D665): líneas, flota y tarifas                   */
/* ------------------------------------------------------------------ */

static const int k_ico_modo[MPX_NMODOS] = { ICO_PARADA_BUS, ICO_TRANVIA, ICO_ESTACION, ICO_EST_TREN };

static int toque(App *a, SDL_Rect r, int *hover)
{
    int c;
    a->bloquea = 0;
    *hover = ui_hover(a, r);
    c = ui_clic(a, r);
    a->bloquea = 1;
    return c;
}

static void resultado_flota(App *a, int r, const char *bien)
{
    snprintf(a->ayuda, sizeof(a->ayuda), "%s", r == MP_TOOLRESULT_OK ? bien :
             (r == MP_TOOLRESULT_NO_MONEY ? TR("No hay fondos suficientes") : TR("No se puede (como mucho 40 vehículos por línea)")));
}

static void dato(App *a, SDL_Rect r, const char *titulo, const char *valor, Uint32 col)
{
    carta(a, r);
    ui_texto(a, a->f_xs, titulo, r.x + 10, r.y + 8, C_TENUE);
    ui_texto(a, a->f_t, valor, r.x + 10, r.y + 26, col);
}

void ven_transporte(App *a)
{
    static int pag = 0;
    MpSim *sim = a->sim;
    MpExt *e = mp_ext(sim);
    SDL_Rect c = marco(a, 940, 610, ICO_PARADA_BUS, TR("Transporte público"));
    int lw = 300, x, y, i, n, hov, l, lista[MPX_MAX_LINEAS], nl = 0, nf;
    char b[160], b2[32], b3[32];

    a->bloquea = 1;
    if (e == NULL || !(e->modulos & MPX_TRANSPORTE)) {
        ui_texto(a, a->f_n, TR("Esta ciudad no tiene el módulo de transporte público."), c.x, c.y, C_TEXTO);
        return;
    }
    for (l = 0; l < MPX_MAX_LINEAS; l++) if (e->lineas[l].usada) lista[nl++] = l;
    if (a->linea_sel >= 0 && (a->linea_sel >= MPX_MAX_LINEAS || !e->lineas[a->linea_sel].usada)) a->linea_sel = -1;
    if (a->linea_sel < 0 && nl > 0) a->linea_sel = lista[0];

    /* ---- columna izquierda: las líneas ---- */
    y = c.y;
    seccion(a, c.x, y, TR("LÍNEAS"));
    y += 20;
    nf = (c.h - 20 - 170) / 50;
    if (nf < 1) nf = 1;
    if (pag * nf >= nl) pag = 0;
    if (nl == 0) {
        ui_texto(a, a->f_s, TR("Todavía no hay líneas."), c.x + 4, y + 6, C_TENUE);
        ui_texto(a, a->f_s, TR("Pon paradas con las herramientas y"), c.x + 4, y + 28, C_TENUE);
        ui_texto(a, a->f_s, TR("crea aquí una línea de su tipo."), c.x + 4, y + 46, C_TENUE);
    }
    for (i = pag * nf; i < nl && i < (pag + 1) * nf; i++) {
        const MpxLinea *L = &e->lineas[lista[i]];
        SDL_Rect r = { c.x, y, lw, 44 };
        int sel = lista[i] == a->linea_sel;
        if (toque(a, r, &hov)) { a->linea_sel = lista[i]; a->linea_borrar = -1; }
        ui_redondo(a, r, 8, sel ? ui_mezcla(C_CARTA, C_ACENTO, 60) : (hov ? C_HOVER : C_CARTA), 255);
        ui_redondo(a, (SDL_Rect){ r.x + 6, r.y + 8, 5, 28 }, 2, mod_color_linea(L->color), 255);
        ui_icono(a, k_ico_modo[L->modo], r.x + 18, r.y + 10, 24, 0xffffffu, 255);
        snprintf(b, sizeof(b), "%s %d", mp_ext_nombre_modo(L->modo), L->numero);
        ui_texto(a, a->f_n, b, r.x + 50, r.y + 4, C_TEXTO);
        if (L->activa) snprintf(b, sizeof(b), TR("%d paradas · %d %s"), L->validas, L->vehiculos, L->vehiculos == 1 ? TR("vehículo") : TR("vehículos"));
        else snprintf(b, sizeof(b), "%s", L->vehiculos == 0 ? TR("Sin vehículos") : TR("Faltan paradas en la misma red"));
        ui_texto(a, a->f_xs, b, r.x + 50, r.y + 24, L->activa ? C_TENUE : C_AVISO);
        snprintf(b, sizeof(b), "%s", ui_num(b2, L->viajes_mes));
        ui_texto(a, a->f_s, b, r.x + r.w - 10 - ui_ancho(a, a->f_s, b), r.y + 6, C_TEXTO);
        ui_texto(a, a->f_xs, TR("viajes/mes"), r.x + r.w - 10 - ui_ancho(a, a->f_xs, TR("viajes/mes")), r.y + 24, C_TENUE);
        y += 50;
    }
    if (nl > nf) {
        int py = c.y + 20 + nf * 50;
        if (boton_v(a, (SDL_Rect){ c.x, py, 40, 30 }, "<", 0, TR("Anteriores")) && pag > 0) pag--;
        snprintf(b, sizeof(b), "%d / %d", pag + 1, (nl + nf - 1) / nf);
        ui_texto_c(a, a->f_s, b, (SDL_Rect){ c.x + 40, py, lw - 80, 30 }, C_TENUE);
        if (boton_v(a, (SDL_Rect){ c.x + lw - 40, py, 40, 30 }, ">", 0, TR("Siguientes")) && (pag + 1) * nf < nl) pag++;
    }
    y = c.y + c.h - 140;
    seccion(a, c.x, y, TR("NUEVA LÍNEA"));
    y += 20;
    for (i = 0; i < MPX_NMODOS; i++) {
        snprintf(b, sizeof(b), TR("Nueva línea de %s"), i == MPX_BUS ? TR("autobús") : (i == MPX_TRANVIA_M ? TR("tranvía") : (i == MPX_METRO ? TR("metro") : TR("tren"))));
        if (boton_ico_v(a, (SDL_Rect){ c.x + i * 76, y, 68, 44 }, k_ico_modo[i], 0, b)) {
            l = mp_ext_linea_nueva(sim, i);
            if (l >= 0) {
                a->linea_sel = l;
                a->linea_borrar = -1;
                a->hay_cambios = 1;
                snprintf(a->ayuda, sizeof(a->ayuda), "%s", TR("Línea creada: elige sus paradas en el mapa y compra vehículos"));
            } else {
                snprintf(a->ayuda, sizeof(a->ayuda), TR("No caben más líneas (%d)"), MPX_MAX_LINEAS);
            }
        }
    }
    y += 52;
    if (boton_v(a, (SDL_Rect){ c.x, y, lw, 32 }, TR("Crear líneas de las paradas sueltas"), 0,
                TR("Una línea por cada red con paradas sin línea, con dos vehículos"))) {
        n = mp_ext_lineas_automaticas(sim);
        snprintf(a->ayuda, sizeof(a->ayuda), n > 0 ? TR("Se crearon %d líneas") : TR("No hay paradas sueltas que unir (%d)"), n);
        a->hay_cambios |= n > 0;
    }
    snprintf(b, sizeof(b), TR("Flota: $%s al año · billetes: $%s el último año"), ui_num(b2, e->transporte_coste_ano),
             ui_num(b3, e->transporte_ingresos));
    ui_texto(a, a->f_xs, b, c.x, c.y + c.h - 14, C_TENUE);

    /* ---- columna derecha: la línea elegida ---- */
    x = c.x + lw + 24;
    {
        int rw = c.w - lw - 24;
        MpxLinea *L;
        const MpxModelo *mo;
        const char *const vel[4] = { "", TR("lenta"), TR("normal"), TR("rápida") };
        const char *const tarifa[MPX_NTARIFAS] = { TR("Barata"), TR("Normal"), TR("Cara") };

        ui_rect(a, (SDL_Rect){ x - 12, c.y, 1, c.h }, C_BORDE);
        if (a->linea_sel < 0) {
            y = c.y + 10;
            ui_texto(a, a->f_t, TR("Cómo funciona"), x, y, C_TEXTO);
            y += 34;
            ui_texto(a, a->f_s, TR("1. Pon paradas (autobús, tranvía, metro o tren) con las herramientas."), x, y, C_TENUE); y += 22;
            ui_texto(a, a->f_s, TR("2. Crea aquí una línea de ese tipo y toca sus paradas en el mapa."), x, y, C_TENUE); y += 22;
            ui_texto(a, a->f_s, TR("3. Elige el vehículo, compra unos cuantos y pon la tarifa."), x, y, C_TENUE); y += 22;
            ui_texto(a, a->f_s, TR("Las zonas cerca de las paradas usan la línea: menos coches y más valor"), x, y, C_TENUE); y += 18;
            ui_texto(a, a->f_s, TR("del suelo, más cuanto más frecuente y barata sea."), x, y, C_TENUE);
            goto pie;
        }
        L = &e->lineas[a->linea_sel];
        mo = mp_ext_modelo(L->modo, L->modelo);
        y = c.y;
        {   /* cabecera: color (tocar para cambiarlo), nombre y estado */
            SDL_Rect sw = { x, y + 2, 30, 30 };
            if (toque(a, sw, &hov)) { L->color = (uint8_t)((L->color + 1) & 15); a->hay_cambios = 1; }
            ui_redondo(a, sw, 8, mod_color_linea(L->color), 255);
            if (hov) snprintf(a->ayuda, sizeof(a->ayuda), "%s", TR("Tocar para cambiar el color de la línea"));
            ui_icono(a, k_ico_modo[L->modo], x + 40, y + 3, 28, 0xffffffu, 255);
            snprintf(b, sizeof(b), "%s %d", mp_ext_nombre_modo(L->modo), L->numero);
            ui_texto(a, a->f_g, b, x + 76, y + 2, C_TEXTO);
            snprintf(b, sizeof(b), "%s", L->activa ? TR("Funciona") : (L->vehiculos == 0 ? TR("Sin vehículos") :
                     (L->n_paradas < 2 ? TR("Elige al menos dos paradas") : TR("Las paradas no están en la misma red"))));
            ui_texto(a, a->f_n, b, x + rw - ui_ancho(a, a->f_n, b), y + 8, L->activa ? C_ACENTO2 : C_AVISO);
        }
        y += 44;
        seccion(a, x, y, TR("VEHÍCULO"));
        y += 18;
        for (i = 0; i < MPX_MODELOS_POR_MODO; i++) {
            const MpxModelo *m = mp_ext_modelo(L->modo, i);
            int cw = (rw - 2 * 10) / 3;
            SDL_Rect r = { x + i * (cw + 10), y, cw, 100 };
            if (toque(a, r, &hov) && i != L->modelo) {
                int res = mp_ext_linea_modelo(sim, a->linea_sel, i);
                resultado_flota(a, res, TR("Modelo cambiado: los vehículos viejos se venden a mitad de precio"));
                a->hay_cambios = 1;
            }
            ui_redondo(a, r, 8, i == L->modelo ? ui_mezcla(C_CARTA, C_ACENTO, 60) : (hov ? C_HOVER : C_CARTA), 255);
            if (i == L->modelo) ui_marco_a(a, r, C_ACENTO, 255);
            ui_texto(a, a->f_b, TR(m->nombre), r.x + 10, r.y + 8, C_TEXTO);
            snprintf(b, sizeof(b), TR("$%s · %d plazas"), ui_num(b2, m->precio), m->plazas);
            ui_texto(a, a->f_s, b, r.x + 10, r.y + 32, C_TEXTO);
            snprintf(b, sizeof(b), TR("Velocidad %s · $%d/mes"), vel[m->velocidad & 3], m->coste_mes);
            ui_texto(a, a->f_xs, b, r.x + 10, r.y + 54, C_TENUE);
            ui_texto(a, a->f_xs, TR(m->nota), r.x + 10, r.y + 74, C_TENUE);
        }
        y += 112;
        seccion(a, x, y, TR("FLOTA"));
        seccion(a, x + rw / 2 + 10, y, TR("TARIFA (BILLETE DE $1, $2 O $3)"));
        y += 18;
        if (boton_v(a, (SDL_Rect){ x, y, 44, 38 }, "-", 0, TR("Vender un vehículo (se recupera la mitad)")) && L->vehiculos > 0) {
            resultado_flota(a, mp_ext_linea_vehiculos(sim, a->linea_sel, -1), TR("Vehículo vendido"));
            a->hay_cambios = 1;
        }
        snprintf(b, sizeof(b), "%d", L->vehiculos);
        ui_texto_c(a, a->f_t, b, (SDL_Rect){ x + 44, y, 50, 38 }, C_TEXTO);
        if (boton_v(a, (SDL_Rect){ x + 94, y, 44, 38 }, "+", 1, TR("Comprar un vehículo"))) {
            resultado_flota(a, mp_ext_linea_vehiculos(sim, a->linea_sel, 1), TR("Vehículo comprado"));
            a->hay_cambios = 1;
        }
        snprintf(b, sizeof(b), TR("Uno: $%s"), ui_num(b2, mo->precio));
        ui_texto(a, a->f_xs, b, x + 148, y + 2, C_TENUE);
        snprintf(b, sizeof(b), TR("Cuesta $%s al año"), ui_num(b2, L->vehiculos * mo->coste_mes * 12));
        ui_texto(a, a->f_xs, b, x + 148, y + 20, C_TENUE);
        for (i = 0; i < MPX_NTARIFAS; i++) {
            int tw = (rw / 2 - 10 - 2 * 8) / 3;
            if (boton_v(a, (SDL_Rect){ x + rw / 2 + 10 + i * (tw + 8), y, tw, 38 }, tarifa[i], L->tarifa == i ? 1 : 0,
                        i == 0 ? TR("Más viajeros, menos ingresos por billete") : (i == 2 ? TR("Más ingresos por billete, menos viajeros") : NULL))) {
                L->tarifa = (uint8_t)i;
                mp_ext_redes_transporte(sim);
                a->hay_cambios = 1;
            }
        }
        y += 52;
        seccion(a, x, y, TR("PARADAS"));
        y += 18;
        snprintf(b, sizeof(b), TR("%d paradas (%d en servicio) · sirve a %d zonas"), L->n_paradas, L->validas, L->zonas);
        ui_texto(a, a->f_n, b, x, y + 8, C_TEXTO);
        if (boton_v(a, (SDL_Rect){ x + rw - 250, y, 250, 38 }, TR("Elegir paradas en el mapa"), 1,
                    TR("Toca las paradas en orden; tocar una que ya está la quita"))) {
            a->linea_edit = a->linea_sel;
            a->ventana = VEN_NINGUNA;
            a->subsuelo = L->modo == MPX_METRO;
            a->tool = MP_TOOL_QUERY;
        }
        y += 52;
        seccion(a, x, y, TR("RESULTADOS"));
        y += 18;
        {
            int dw = (rw - 3 * 10) / 4;
            snprintf(b, sizeof(b), "%s", ui_num(b2, L->viajes_mes));
            dato(a, (SDL_Rect){ x, y, dw, 58 }, TR("Viajes el último mes"), b, C_TEXTO);
            snprintf(b, sizeof(b), "%d / 100", L->frecuencia);
            dato(a, (SDL_Rect){ x + (dw + 10), y, dw, 58 }, TR("Frecuencia"), b, L->frecuencia >= 50 ? C_ACENTO2 : (L->frecuencia >= 20 ? C_TEXTO : C_AVISO));
            snprintf(b, sizeof(b), "%d %%", L->activa ? L->reparto : 0);
            dato(a, (SDL_Rect){ x + 2 * (dw + 10), y, dw, 58 }, TR("Dejan el coche"), b, C_TEXTO);
            snprintf(b, sizeof(b), "%s", ui_num(b2, L->plazas_ciclo));
            dato(a, (SDL_Rect){ x + 3 * (dw + 10), y, dw, 58 }, TR("Plazas por ciclo"), b, C_TEXTO);
        }
        y += 70;
        snprintf(b, sizeof(b), TR("Billetes este año: $%s · la flota cuesta $%s al año"), ui_num(b2, L->ingresos_ano),
                 ui_num(b3, L->vehiculos * mo->coste_mes * 12));
        ui_texto(a, a->f_s, b, x, y, C_TENUE);
        if (boton_v(a, (SDL_Rect){ x, c.y + c.h - 34, 200, 34 }, a->linea_borrar == a->linea_sel ? TR("¿Seguro? Toca otra vez") : TR("Borrar la línea"), 0,
                    TR("Se venden sus vehículos a mitad de precio"))) {
            if (a->linea_borrar == a->linea_sel) {
                mp_ext_linea_borrar(sim, a->linea_sel);
                a->linea_sel = -1;
                a->linea_borrar = -1;
                a->hay_cambios = 1;
            } else {
                a->linea_borrar = a->linea_sel;
            }
        }
    }
pie:
    if (boton_v(a, (SDL_Rect){ c.x + c.w - 120, c.y + c.h - 34, 120, 34 }, TR("Hecho"), 1, NULL)) a->ventana = VEN_NINGUNA;
}

/* ------------------------------------------------------------------ */
/* Turismo (D666)                                                       */
/* ------------------------------------------------------------------ */

void ven_turismo(App *a)
{
    MpSim *sim = a->sim;
    MpExt *e = mp_ext(sim);
    SDL_Rect c = marco(a, 660, 600, ICO_HOTEL, TR("Turismo")), k;
    char b[128], b2[32];
    int y = c.y, i, nt, cw;
    int32_t por[MPX_NSECTORES + 1];

    if (e == NULL || !(e->modulos & MPX_TURISMO)) {
        ui_texto(a, a->f_n, TR("Esta ciudad no tiene el módulo de turismo (se elige al crear la ciudad)."), c.x, c.y, C_TENUE);
        return;
    }
    /* atractivo y de dónde sale */
    k = (SDL_Rect){ c.x, y, c.w, 150 };
    carta(a, k);
    seccion(a, k.x + 14, k.y + 12, TR("ATRACTIVO DE LA CIUDAD"));
    snprintf(b, sizeof(b), "%d", e->tur_atractivo);
    ui_texto(a, a->f_g, b, k.x + 14, k.y + 32, e->tur_atractivo >= 50 ? C_ACENTO2 : C_AVISO);
    barra_h(a, (SDL_Rect){ k.x + 70, k.y + 44, k.w - 90, 8 }, e->tur_atractivo, 100, e->tur_atractivo >= 50 ? C_ACENTO : C_AVISO);
    {
        const char *f[8];
        char t[8][48];
        snprintf(t[0], 48, TR("Parques y fuentes: %d"), e->tur_parques);
        snprintf(t[1], 48, TR("Costa urbanizada: %d"), e->tur_costa);
        snprintf(t[2], 48, TR("Estadios: %d"), e->tur_estadios);
        snprintf(t[3], 48, TR("Aeropuertos: %d   Puertos: %d"), e->tur_aeropuertos, e->tur_puertos);
        snprintf(t[4], 48, TR("Valor medio del suelo: %d"), sim->land_value_average);
        snprintf(t[5], 48, TR("Crimen medio: %d (resta)"), sim->crime_average);
        snprintf(t[6], 48, TR("Contaminación media: %d (resta)"), sim->pollution_average);
        snprintf(t[7], 48, "%s", TR("Vecinos conectados: los de los bordes"));
        for (i = 0; i < 8; i++) f[i] = t[i];
        for (i = 0; i < 7; i++) {
            ui_texto(a, a->f_s, f[i], k.x + 14 + (i & 1) * (k.w / 2), k.y + 66 + (i / 2) * 18,
                     i >= 5 ? C_TENUE : C_TEXTO);
        }
    }
    y += k.h + 10;

    /* visitantes y hoteles */
    k = (SDL_Rect){ c.x, y, c.w, 70 };
    carta(a, k);
    cw = k.w / 4;
    snprintf(b, sizeof(b), "%s", ui_num(b2, e->tur_demanda));
    cifra(a, (SDL_Rect){ k.x + 16, k.y + 12, cw, 40 }, TR("VISITANTES AL MES"), b, C_TEXTO);
    snprintf(b, sizeof(b), "%s", ui_num(b2, e->tur_plazas));
    cifra(a, (SDL_Rect){ k.x + 16 + cw, k.y + 12, cw, 40 }, TR("PLAZAS HOTELERAS"), b, C_TEXTO);
    snprintf(b, sizeof(b), "%d %%", e->tur_ocupacion);
    cifra(a, (SDL_Rect){ k.x + 16 + 2 * cw, k.y + 12, cw, 40 }, TR("OCUPACIÓN"), b, e->tur_ocupacion >= 60 ? C_ACENTO2 : C_AVISO);
    snprintf(b, sizeof(b), "%s", ui_num(b2, e->tur_visitantes_ano));
    cifra(a, (SDL_Rect){ k.x + 16 + 3 * cw, k.y + 12, cw, 40 }, TR("NOCHES ESTE AÑO"), b, C_TEXTO);
    y += k.h + 10;

    /* tasa hotelera */
    k = (SDL_Rect){ c.x, y, c.w, 84 };
    carta(a, k);
    seccion(a, k.x + 14, k.y + 12, TR("TASA HOTELERA"));
    estimar_impuestos(sim, sim->city_tax, por);
    nt = fila_impuesto(a, k, k.y + 30, TR("Por noche"), e->tasa_hotel, 31, 0x3fd0c8u, por[MPX_NSECTORES]);
    if (nt != e->tasa_hotel) {
        mp_ext_poner_tasa_hotel(sim, nt);
        mp_ext_fase(sim, 11);
    }
    snprintf(b, sizeof(b), TR("Cada punto de tasa espanta un 3 %% de los visitantes. Gastan en las tiendas unos $%s al año."),
             ui_num(b2, e->tur_gasto_ano));
    ui_texto(a, a->f_s, b, k.x + 14, k.y + 62, C_TENUE);
    y += k.h + 10;

    /* consejo */
    if (e->n_hoteles == 0) snprintf(b, sizeof(b), "%s", TR("Aún no hay hoteles: pon uno con la herramienta Hotel (grupo Turismo)."));
    else if (e->tur_demanda > e->tur_plazas) snprintf(b, sizeof(b), "%s", TR("Faltan plazas: los hoteles crecerán; con más hoteles vendrán más visitantes."));
    else if (e->tur_plazas > e->tur_demanda + e->tur_demanda / 3) snprintf(b, sizeof(b), "%s", TR("Sobran plazas: sube el atractivo (parques, estadio, costa) o baja la tasa."));
    else snprintf(b, sizeof(b), "%s", TR("Hoteles y visitantes están equilibrados."));
    ui_texto(a, a->f_b, b, c.x + 2, y, e->tur_demanda > e->tur_plazas || e->n_hoteles == 0 ? C_AVISO : C_TEXTO);
    y += 26;

    /* hoteles */
    for (i = 0; i < e->n_hoteles && y + 30 < c.y + c.h - 40; i++) {
        const MpxHotel *h = &e->hoteles[i];
        SDL_Rect r = { c.x, y, c.w, 28 };
        ui_redondo(a, r, 6, C_CARTA, 255);
        ui_icono(a, ICO_HOTEL, r.x + 8, r.y + 4, 20, 0xffffffu, 255);
        if (h->plazas > 0) snprintf(b, sizeof(b), TR("Hotel %d (%d, %d): %d de %d plazas ocupadas"), i + 1, h->x, h->y, h->ocupadas, h->plazas);
        else snprintf(b, sizeof(b), TR("Hotel %d (%d, %d): cerrado (sin crecer o sin corriente)"), i + 1, h->x, h->y);
        ui_texto(a, a->f_s, b, r.x + 36, r.y + 7, h->plazas > 0 ? C_TEXTO : C_TENUE);
        if (boton_v(a, (SDL_Rect){ r.x + r.w - 64, r.y + 2, 60, 24 }, TR("Ver"), 0, NULL)) {
            a->cam_x = a->tgt_x = h->x + 0.5f;
            a->cam_y = a->tgt_y = h->y + 0.5f;
            a->tgt_on = 0;
            a->ventana = VEN_NINGUNA;
            return;
        }
        y += 32;
    }
    if (i < e->n_hoteles) {
        snprintf(b, sizeof(b), TR("… y %d hoteles más (capa «Hoteles» del minimapa)"), e->n_hoteles - i);
        ui_texto(a, a->f_s, b, c.x + 2, y, C_TENUE);
    }
    if (boton_v(a, (SDL_Rect){ c.x + c.w - 120, c.y + c.h - 34, 120, 34 }, TR("Hecho"), 1, NULL)) {
        a->ventana = VEN_NINGUNA;
    }
}
