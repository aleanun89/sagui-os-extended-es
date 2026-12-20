/* main.c
 *
 * Micropolis para SaguiOS (D660) -- cliente con la SDL 2: bucle principal, entrada, paneles y acciones.
 *
 * La logica de la ciudad vive en el motor (src/core), nunca aqui. Interfaz en español, hecha para 1024x768 y 1366x768.
 */

#include "ui.h"
#include "mp_idioma.h"
#include "mp_anim.h"
#include "mp_budget.h"
#include "mp_disaster.h"
#include "mp_evaluate.h"
#include "mp_fileio.h"
#include "mp_generate.h"
#include "mp_simulate.h"
#include "mp_tool.h"
#include "mp_zone.h"
#include "mp_message.h"
#include "mp_ext.h"
#ifdef __ANDROID__
#include <sys/stat.h>
#endif

#include <SDL_image.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static void conmutar_subsuelo(App *a);

#ifdef SAGUI_MICROPOLIS
#include "gui.h"
#endif

static const char *g_datos = "/apps/micropolis";

/* ------------------------------------------------------------------ */
/* Acciones                                                             */
/* ------------------------------------------------------------------ */

void app_ir_a(App *a, int tx, int ty)
{
    a->tgt_x = (float)tx;
    a->tgt_y = (float)ty;
    a->tgt_on = 1;
}

void app_velocidad(App *a, int v)
{
    if (v < 0) v = 0;
    if (v > 3) v = 3;
    a->sim->sim_paused = 0;
    mp_sim_set_speed(a->sim, v);
}

static void centrar(App *a)
{
    a->cam_x = a->tgt_x = MP_WORLD_W / 2.0f;
    a->cam_y = a->tgt_y = MP_WORLD_H / 2.0f;
    a->tgt_on = 0;
    a->consulta_x = -1;
    vista_invalidar(&a->vista);         /* D666: el mundo puede haber cambiado de tamaño */
}

void app_nueva(App *a, int semilla)
{
    app_nueva_mods(a, semilla, 0);
}

void app_nueva_mods(App *a, int semilla, uint32_t modulos)
{
    app_nueva_conf(a, semilla, modulos, TAM_CLASICO, TERRENO_ALEATORIO);
}

/* D666: tamaños del mundo (múltiplos de 8) y tipos de terreno del diálogo de ciudad nueva. */
const int k_tamanos[TAM_N][2] = { { 96, 80 }, { 120, 100 }, { 160, 128 }, { 200, 168 }, { 256, 208 } };
const char *const k_tamanos_nombre[TAM_N] = { N_("Pequeño"), N_("Clásico"), N_("Grande"), N_("Muy grande"), N_("Enorme") };
const char *const k_terrenos_nombre[TERRENO_N] = { N_("Aleatorio"), N_("Vacío"), N_("Con río"), N_("Con lagos"), N_("Con bosques"), N_("Isla") };
const char *const k_terrenos_nota[TERRENO_N] = {
    N_("Como el Micropolis original: a veces río, lagos, bosques o una isla."),
    N_("Solo tierra llana, sin agua ni árboles: un solar para construir desde cero."),
    N_("Tierra llana cruzada por un río, sin árboles."),
    N_("Tierra llana con varios lagos, sin árboles."),
    N_("Tierra llana con muchos bosques."),
    N_("Una isla rodeada de agua, con un río y bosques."),
};

void app_nueva_conf(App *a, int semilla, uint32_t modulos, int tam, int terreno)
{
    /* nivel de árboles, de lagos, curva del río, isla (-1 = al azar, como el original) */
    static const int k_terreno[TERRENO_N][4] = {
        { -1, -1, -1, -1 }, { 0, 0, 0, 0 }, { 0, 0, -1, 0 }, { 0, 10, 0, 0 }, { 80, 0, 0, 0 }, { -1, 0, -1, 1 },
    };
    mp_ext_desactivar(a->sim);          /* D664: la ciudad nueva empieza sin módulos... */
    mod_olvidar();
    if (tam < 0 || tam >= TAM_N) tam = TAM_CLASICO;
    if (terreno < 0 || terreno >= TERRENO_N) terreno = TERRENO_ALEATORIO;
    if (mp_sim_tamano(a->sim, k_tamanos[tam][0], k_tamanos[tam][1]) != 0) {
        mp_sim_tamano(a->sim, MP_WORLD_CLASICO_W, MP_WORLD_CLASICO_H);
    }
    if (semilla == 0) {
        semilla = (int)(SDL_GetTicks() * 2654435761u) & 0x7fffffff;
    }
    mp_sim_seed(a->sim, semilla);
    a->sim->terrain_tree_level = k_terreno[terreno][0];
    a->sim->terrain_lake_level = k_terreno[terreno][1];
    a->sim->terrain_curve_level = k_terreno[terreno][2];
    a->sim->terrain_create_island = k_terreno[terreno][3];
    mp_generate_map(a->sim, semilla);
    a->sim->init_sim_load = 2;      /* ciudad nueva: prepara la simulacion como el original */
    mp_do_sim_init(a->sim);
    mp_set_funds(a->sim, 20000);
    a->sim->auto_budget = 1;
    a->sim->auto_goto = 0;
    mp_sim_set_speed(a->sim, 2);
    if (modulos) mp_ext_activar(a->sim, modulos);   /* ...y lleva los que se marcaron */
    a->subsuelo = 0;
    a->ruta[0] = 0;
    centrar(a);
    a->n_toasts = 0;
    mini_actualizar(a);
}

void app_escenario(App *a, int n)
{
    char dir[200];
    snprintf(dir, sizeof(dir), "%s/escenarios", g_datos);
    mp_load_scenario(a->sim, n, dir);        /* los escenarios son clásicos: sin módulos */
    mod_olvidar();
    a->subsuelo = 0;
    mp_sim_set_speed(a->sim, 2);
    a->sim->auto_goto = 0;
    a->ruta[0] = 0;
    centrar(a);
    mini_actualizar(a);
}

static int es_nombre_cty(const char *r)
{
    size_t n = strlen(r);
    return n > 4 && strcmp(r + n - 4, ".cty") == 0;
}

void app_guardar(App *a)
{
    char ruta[256];
    int ok = 0;

    if (a->ruta[0]) {
        snprintf(ruta, sizeof(ruta), "%s", a->ruta);
        ok = 1;
    }
#ifdef SAGUI_MICROPOLIS
    if (!ok) {
        char ini[200];
        snprintf(ini, sizeof(ini), "%s/ciudad.cty", a->dir_ciudades);
        ok = dialogo_guardar(TR("Guardar la ciudad"), TR("Ciudades de Micropolis (*.cty)|*.cty|Todos|*"), ini, ruta, sizeof(ruta));
    }
#else
    if (!ok) {
#ifdef __ANDROID__
        snprintf(ruta, sizeof(ruta), "%s/Autoguardado.cty", a->dir_ciudades);   /* D665: al salir, sin nombre */
#else
        snprintf(ruta, sizeof(ruta), "%s/ciudad.cty", a->dir_ciudades);
#endif
        ok = 1;
    }
#endif
    if (!ok) {
        return;
    }
    app_guardar_ruta(a, ruta);
}

int app_guardar_ruta(App *a, const char *r0)
{
    char ruta[256];
    snprintf(ruta, sizeof(ruta), "%s", r0);
    if (!es_nombre_cty(ruta) && strlen(ruta) < sizeof(ruta) - 5) {
        strcat(ruta, ".cty");
    }
    if (mp_save_file(a->sim, ruta)) {
        snprintf(a->ruta, sizeof(a->ruta), "%s", ruta);
        a->hay_cambios = 0;
        mp_send_message(a->sim, MP_MESSAGE_LOADED_SAVED_CITY, MP_NOWHERE, MP_NOWHERE, 0, 0);
        snprintf(a->ayuda, sizeof(a->ayuda), TR("Ciudad guardada en %s"), ruta);
        printf("micropolis: ciudad guardada en %s\n", ruta);
        return 1;
    }
    snprintf(a->ayuda, sizeof(a->ayuda), TR("No se pudo guardar %s"), ruta);
    printf("micropolis: no se pudo guardar %s\n", ruta);
    return 0;
}

void app_abrir(App *a)
{
    char ruta[256];
    int ok = 0;

#ifdef SAGUI_MICROPOLIS
    char ini[200];
    snprintf(ini, sizeof(ini), "%s/", a->dir_ciudades);
    ok = dialogo_abrir(TR("Abrir una ciudad"), TR("Ciudades de Micropolis (*.cty)|*.cty|Todos|*"), ini, ruta, sizeof(ruta));
#else
    snprintf(ruta, sizeof(ruta), "%s/ciudad.cty", a->dir_ciudades);
    ok = 1;
#endif
    if (ok) app_abrir_ruta(a, ruta);
}

int app_abrir_ruta(App *a, const char *ruta)
{
    if (mp_load_file(a->sim, ruta)) {      /* con el bloque de los módulos, si lo tiene (D664) */
        mod_olvidar();
        if (a->sim->ext == NULL) a->subsuelo = 0;
        snprintf(a->ruta, sizeof(a->ruta), "%s", ruta);
        a->hay_cambios = 0;
        mp_sim_set_speed(a->sim, 2);
        centrar(a);
        mini_actualizar(a);
        printf("micropolis: ciudad cargada de %s\n", ruta);
        return 1;
    }
    snprintf(a->ayuda, sizeof(a->ayuda), TR("No se pudo abrir %s"), ruta);
    return 0;
}

const char *app_dir_ejemplos(void)
{
    static char d[300];
    snprintf(d, sizeof(d), "%s/ciudades", g_datos);
    return d;
}

/* ------------------------------------------------------------------ */
/* Cámara: zoom y desplazamiento                                        */
/* ------------------------------------------------------------------ */

/* Suelta la caché de los zooms lejanos al actual: cada nivel guarda sus tiles ya escalados. */
static void soltar_zooms_lejanos(int z)
{
    int i;
    for (i = 0; i < ARTE_NZOOM; i++) {
        if (i < z - 1 || i > z + 1) arte_soltar_zoom(i);
    }
}

void app_zoom(App *a, SDL_Rect vista, int dz, int en_raton)
{
    int z = a->zoom + dz;
    float s0, s1, rx = 0, ry = 0, fx, fy;

    if (z < 0 || z >= ARTE_NZOOM) {
        return;
    }
    s0 = (float)arte_lado[a->zoom];
    s1 = (float)arte_lado[z];
    if (en_raton && ui_dentro(vista, a->mx, a->my)) {
        rx = a->mx - vista.x - vista.w / 2.0f;     /* el punto bajo el ratón se queda quieto */
        ry = a->my - vista.y - vista.h / 2.0f;
    }
    fx = a->cam_x + rx / s0;
    fy = a->cam_y + ry / s0;
    a->zoom = z;
    a->cam_x = fx - rx / s1;
    a->cam_y = fy - ry / s1;
    if (a->tgt_on) {
        a->tgt_on = 0;
    }
    vista_invalidar(&a->vista);
    soltar_zooms_lejanos(z);
}

/* Botones de zoom sobre la esquina del mapa. */
static void botones_zoom(App *a, SDL_Rect vista)
{
    SDL_Rect r = { vista.x + vista.w - 48, vista.y + vista.h - 92, 36, 76 };
    if (mp_ext_modulos(a->sim) & (MPX_AGUA | MPX_TRANSPORTE)) {     /* D664: superficie / subsuelo */
        SDL_Rect s = { r.x, r.y - 46, 36, 38 };
        ui_redondo(a, (SDL_Rect){ s.x - 1, s.y + 1, s.w + 2, s.h + 2 }, 10, 0x000000u, 90);
        ui_redondo(a, s, 10, a->subsuelo ? C_ACENTO : C_PANEL, 235);
        if (ui_boton_ico(a, (SDL_Rect){ s.x + 3, s.y + 3, 30, 32 }, a->subsuelo ? ICO_SUPERFICIE : ICO_SUBSUELO, 0,
                         a->subsuelo ? TR("Ver la superficie (F5)") : TR("Ver el subsuelo: agua y metro (F5)"))) {
            conmutar_subsuelo(a);
        }
    }
    ui_redondo(a, (SDL_Rect){ r.x - 1, r.y + 1, r.w + 2, r.h + 2 }, 10, 0x000000u, 90);
    ui_redondo(a, r, 10, C_PANEL, 235);
    if (ui_boton_ico(a, (SDL_Rect){ r.x + 3, r.y + 3, 30, 33 }, ICO_LUPA_MAS, 0, TR("Acercar (rueda o +)"))) {
        app_zoom(a, vista, 1, 0);
    }
    ui_rect_a(a, (SDL_Rect){ r.x + 8, r.y + 38, r.w - 16, 1 }, C_BORDE, 255);
    if (ui_boton_ico(a, (SDL_Rect){ r.x + 3, r.y + 40, 30, 33 }, ICO_LUPA_MENOS, 0, TR("Alejar (rueda o -)"))) {
        app_zoom(a, vista, -1, 0);
    }
}

/* Carga un PNG en ARGB de w x h exactos (NULL si falta o no mide eso). */
static uint32_t *cargar_argb(const char *ruta, int w, int h)
{
    SDL_Surface *su = IMG_Load(ruta), *cv;
    uint32_t *px = NULL;
    int y;

    if (su == NULL) {
        fprintf(stderr, "micropolis: no se pudo cargar %s: %s\n", ruta, IMG_GetError());
        return NULL;
    }
    cv = SDL_ConvertSurfaceFormat(su, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(su);
    if (cv == NULL) {
        return NULL;
    }
    if (cv->w == w && cv->h == h) {
        px = malloc((size_t)w * h * 4);
        if (px != NULL) {
            SDL_LockSurface(cv);
            for (y = 0; y < h; y++) {
                memcpy(px + (size_t)y * w, (const uint8_t *)cv->pixels + (size_t)y * cv->pitch, (size_t)w * 4);
            }
            SDL_UnlockSurface(cv);
        }
    } else {
        fprintf(stderr, "micropolis: %s mide %dx%d (se esperaba %dx%d)\n", ruta, cv->w, cv->h, w, h);
    }
    SDL_FreeSurface(cv);
    return px;
}

static int herr_de_tecla(App *a, int k)
{
    HerrDef l[48];
    int i, n = herr_lista(a, l, 48);
    for (i = 0; i < n; i++) {
        if (l[i].tecla == k) return l[i].tool;
    }
    return -1;
}

static int herramienta_arrastrable(int t)
{
    return t == MP_TOOL_ROAD || t == MP_TOOL_RAILROAD || t == MP_TOOL_WIRE || t == MP_TOOL_BULLDOZER ||
           t == MP_TOOL_PARK || t == MP_TOOL_FOREST || mp_ext_arrastrable(t);
}

/* D664: cambia entre la superficie y el subsuelo (si la ciudad tiene agua o metro). */
static void conmutar_subsuelo(App *a)
{
    HerrDef l[48];
    int i, n, esta = 0;
    if (!(mp_ext_modulos(a->sim) & (MPX_AGUA | MPX_TRANSPORTE))) {
        a->subsuelo = 0;
        snprintf(a->ayuda, sizeof(a->ayuda), "%s", TR("Esta ciudad no tiene subsuelo: créala con el módulo de agua o de transporte"));
        return;
    }
    a->subsuelo = !a->subsuelo;
    n = herr_lista(a, l, 48);
    for (i = 0; i < n; i++) esta |= l[i].tool == a->tool;
    if (!esta) a->tool = a->subsuelo ? MPX_H_TUBERIA : MP_TOOL_ROAD;
    if (!(mp_ext_modulos(a->sim) & MPX_AGUA) && a->tool == MPX_H_TUBERIA) a->tool = MPX_H_TUNEL;
}

static void usar_herramienta(App *a, int tool, int tx, int ty)
{
    if (!mp_test_bounds(tx, ty)) {
        return;
    }
    if (tool == MP_TOOL_QUERY) {
        a->consulta_x = tx;
        a->consulta_y = ty;
        return;
    }
    if (tool >= MPX_H_PRIMERA) {
        int r = mp_ext_herramienta(a->sim, tool, tx, ty);
        if (r == MP_TOOLRESULT_NO_MONEY) snprintf(a->ayuda, sizeof(a->ayuda), "%s", TR("No hay fondos suficientes"));
        else if (r != MP_TOOLRESULT_OK) snprintf(a->ayuda, sizeof(a->ayuda), TR("%s: aquí no se puede"), es_herramienta(tool));
        a->hay_cambios = 1;
        return;
    }
    mp_tool_down(a->sim, tool, tx, ty);
    if (a->sim->ext && tool == MP_TOOL_BULLDOZER) mp_ext_fase(a->sim, 11);   /* D669: lo derribado arriba se ve ya abajo */
    a->hay_cambios = 1;
}

/* Crea una ciudad de ejemplo con las propias herramientas del jugador (para --autoprueba). */
static void autoprueba(App *a)
{
    MpSim *s = a->sim;
    int cx = MP_WORLD_W / 2, cy = MP_WORLD_H / 2, x, y, bx = -1, by = -1, i;

    mp_set_funds(s, 200000);
    s->enable_disasters = 0;
    /* busca un cuadrado de 20x12 de tierra libre cerca del centro */
    for (y = 8; y < MP_WORLD_H - 20 && bx < 0; y += 2) {
        for (x = 8; x < MP_WORLD_W - 30; x += 2) {
            int ok = 1, i2, j2;
            for (j2 = 0; j2 < 12 && ok; j2++)
                for (i2 = 0; i2 < 24 && ok; i2++) {
                    int t = s->map[x + i2][y + j2] & MP_LOMASK;
                    if (t != MP_DIRT && !(t >= MP_TREEBASE && t < 44)) ok = 0;
                }
            if (ok) { bx = x; by = y; break; }
        }
    }
    if (bx < 0) { bx = cx; by = cy; }
    mp_tool_down(s, MP_TOOL_COALPOWER, bx + 2, by + 2);
    mp_tool_drag(s, MP_TOOL_WIRE, bx + 4, by + 2, bx + 8, by + 2);
    mp_tool_drag(s, MP_TOOL_ROAD, bx + 8, by + 6, bx + 22, by + 6);
    mp_tool_drag(s, MP_TOOL_WIRE, bx + 8, by + 2, bx + 8, by + 5);
    for (i = 0; i < 3; i++) {
        mp_tool_down(s, MP_TOOL_RESIDENTIAL, bx + 10 + i * 4, by + 4);
        mp_tool_down(s, MP_TOOL_COMMERCIAL, bx + 10 + i * 4, by + 8);
    }
    mp_tool_down(s, MP_TOOL_INDUSTRIAL, bx + 20, by + 4);
    mp_tool_drag(s, MP_TOOL_WIRE, bx + 9, by + 5, bx + 21, by + 5);
    mp_tool_drag(s, MP_TOOL_ROAD, bx + 10, by + 6, bx + 10, by + 10);
    mp_tool_down(s, MP_TOOL_POLICESTATION, bx + 3, by + 8);
    a->cam_x = a->tgt_x = (float)(bx + 12);
    a->cam_y = a->tgt_y = (float)(by + 6);
    printf("micropolis: autoprueba: ciudad de ejemplo en (%d,%d)\n", bx, by);
}

/* Tamaño de la interfaz: el lógico si lo hay (Android, D665) o el de salida del renderizador. */
static void tam_logico(App *a)
{
    SDL_RenderGetLogicalSize(a->ren, &a->W, &a->H);
    if (a->W <= 0 || a->H <= 0) SDL_GetRendererOutputSize(a->ren, &a->W, &a->H);
}

/* D674c: recalcula la escala de la interfaz si cambió el tamaño del lienzo, el modo (pantalla completa) o el ajuste. Con escala
 * mayor que 100 % el renderizador trabaja en un tamaño lógico (pantalla / k); las fuentes, los iconos, la casilla del mapa y los
 * sprites se rehacen al tamaño real, así que todo sale nítido y el espacio sobrante va a la vista del mapa. En Android no
 * se usa: tiene su propio tamaño lógico (D665). */
void ui_escala_aplicar(App *a)
{
#ifndef __ANDROID__
    static int cfg_ant = -1;
    int pw = 0, ph = 0, k4, lw, lh;

    SDL_GetRendererOutputSize(a->ren, &pw, &ph);
    if (pw <= 0 || ph <= 0) return;
    if (a->k4 < 4) a->k4 = 4;
    k4 = layout_escala(pw, ph, a->escala_cfg);
    if (pw == a->fis_w && ph == a->fis_h && k4 == a->k4 && cfg_ant == a->escala_cfg) return;
    cfg_ant = a->escala_cfg;
    layout_logico(pw, ph, k4, &lw, &lh);
    a->fis_w = pw;
    a->fis_h = ph;
    if (k4 != a->k4) {
        a->k4 = k4;
        arte_escala(k4);
        ui_limpiar_cache(a);
        if (ui_fuentes(a) != 0 || ui_iconos(a) != 0) fprintf(stderr, "micropolis: no se pudieron abrir las fuentes o los iconos a %d%%\n", k4 * 25);
        mod_soltar_texturas(a);
    }
    SDL_RenderSetLogicalSize(a->ren, k4 > 4 ? lw : 0, k4 > 4 ? lh : 0);
    a->W = k4 > 4 ? lw : pw;
    a->H = k4 > 4 ? lh : ph;
    vista_invalidar(&a->vista);
    printf("micropolis: pantalla %dx%d, interfaz %d%% (logica %dx%d)\n", pw, ph, k4 * 25, a->W, a->H);
#else
    (void)a;
#endif
}

/* D674c: entra o sale de la pantalla completa. En la SDL del SaguiOS el lienzo no cambia solo de tamaño: se pasa al de la
 * pantalla (sin bandas negras ni estirado) y al salir se vuelve al de la ventana. */
void app_pantalla_completa(App *a, int on)
{
    int cw = 0, ch = 0;
    int ya = (SDL_GetWindowFlags(a->win) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;

    if (on == ya) { a->completa = ya; return; }
#ifdef SAGUI_MICROPOLIS
    SDL_GetWindowSize(a->win, &cw, &ch);
#endif
    if (on) {
        if (cw > 0) { a->vent_w = cw; a->vent_h = ch; }
        SDL_SetWindowFullscreen(a->win, SDL_WINDOW_FULLSCREEN_DESKTOP);
#ifdef SAGUI_MICROPOLIS
        {
            SDL_DisplayMode dm;
            if (SDL_GetWindowDisplayMode(a->win, &dm) == 0 && dm.w > 0 && dm.h > 0 && (dm.w != cw || dm.h != ch))
                SDL_SetWindowSize(a->win, dm.w, dm.h);
        }
#endif
    } else {
#ifdef SAGUI_MICROPOLIS
        if (a->vent_w > 0 && (a->vent_w != cw || a->vent_h != ch)) SDL_SetWindowSize(a->win, a->vent_w, a->vent_h);
#endif
        SDL_SetWindowFullscreen(a->win, 0);
    }
    a->completa = (SDL_GetWindowFlags(a->win) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
    vista_invalidar(&a->vista);
}

/* D674c: botón de pantalla completa en la esquina inferior izquierda del mapa. */
static SDL_Rect boton_pantalla_rect(SDL_Rect vista)
{
    return (SDL_Rect){ vista.x + 12, vista.y + vista.h - 48, 36, 36 };
}

static void boton_pantalla(App *a, SDL_Rect vista)
{
    SDL_Rect r = boton_pantalla_rect(vista);
    ui_redondo(a, (SDL_Rect){ r.x - 1, r.y + 1, r.w + 2, r.h + 2 }, 10, 0x000000u, 90);
    ui_redondo(a, r, 10, a->completa ? C_ACENTO : C_PANEL, 235);
    if (ui_boton_ico(a, (SDL_Rect){ r.x + 3, r.y + 3, 30, 30 }, ICO_PANTALLA, 0,
                     a->completa ? TR("Salir de la pantalla completa (F11)") : TR("Pantalla completa (F11)"))) {
        app_pantalla_completa(a, !a->completa);
        a->completa_cfg = a->completa;
        ajustes_guardar(a);
    }
}

int main(int argc, char **argv)
{
    App A;
    App *a = &A;
    int i, semilla = 0, esc = 0, auto_p = 0, pasos_auto = 0, frames = 0, capa0 = 0, ven0 = 0, vel0 = -1, zoom0 = -1, clasico = 0, mapa_moderno = 0;
    const char *ciudad = NULL, *desastre = NULL, *guardar = NULL;
    uint32_t modulos = 0;
    int demo_mod = 0, demo_tur = 0, demo_edu = 0, subsuelo0 = 0, tam0 = TAM_CLASICO, terreno0 = TERRENO_ALEATORIO;
    SDL_Rect vista, izq, der, inf;
    SDL_Rect disp;
    int W = 1180, H = 740, running = 1, acc = 0, n_fps = 0, completa = 0, escala0 = -1;
    Uint32 ultimo, ultimo_ui = 0, t_fps = 0, borde_desde = 0;
    char ruta[256];
    uint32_t *atlas, *spr;

    memset(a, 0, sizeof(*a));
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--seed") && i + 1 < argc) semilla = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--scenario") && i + 1 < argc) esc = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--city") && i + 1 < argc) ciudad = argv[++i];
        else if (!strcmp(argv[i], "--datos") && i + 1 < argc) g_datos = argv[++i];
        else if (!strcmp(argv[i], "--size") && i + 1 < argc) { sscanf(argv[++i], "%dx%d", &W, &H); }
        else if (!strcmp(argv[i], "--autoprueba")) auto_p = 1;
        else if (!strcmp(argv[i], "--pasos") && i + 1 < argc) pasos_auto = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--frames") && i + 1 < argc) frames = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--capa") && i + 1 < argc) capa0 = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--ventana") && i + 1 < argc) ven0 = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--pantalla-completa") || !strcmp(argv[i], "--fullscreen")) completa = 1;
        else if (!strcmp(argv[i], "--escala") && i + 1 < argc) escala0 = atoi(argv[++i]);      /* D674c: 0, 100, 125, 150, 200 */
        else if (!strcmp(argv[i], "--velocidad") && i + 1 < argc) vel0 = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--zoom") && i + 1 < argc) zoom0 = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--desastre") && i + 1 < argc) desastre = argv[++i];
        else if (!strcmp(argv[i], "--guardar") && i + 1 < argc) guardar = argv[++i];
        else if (!strcmp(argv[i], "--modulos") && i + 1 < argc) modulos = mp_ext_de_texto(argv[++i]);
        else if (!strcmp(argv[i], "--demo-modulos")) demo_mod = 1;
        else if (!strcmp(argv[i], "--demo-turismo")) demo_tur = 1;      /* D666 */
        else if (!strcmp(argv[i], "--demo-educacion")) demo_edu = 1;    /* D674 */
        else if (!strcmp(argv[i], "--subsuelo")) subsuelo0 = 1;
        else if (!strcmp(argv[i], "--sin-musica")) a->sin_musica = 1;     /* D669 */
        else if (!strcmp(argv[i], "--idioma") && i + 1 < argc) a->idioma_cli = mp_idioma_de_codigo(argv[++i]) + 1;   /* D670 */
        else if (!strcmp(argv[i], "--clasico")) clasico = 1;
        else if (!strcmp(argv[i], "--mapa-moderno")) mapa_moderno = 1;
        else if (!strcmp(argv[i], "--mundo") && i + 1 < argc) tam0 = atoi(argv[++i]);        /* D666: 0..4 */
        else if (!strcmp(argv[i], "--terreno") && i + 1 < argc) terreno0 = atoi(argv[++i]);  /* D666: 0..5 */
        else {
            fprintf(stderr, "Uso: micropolis [--seed N] [--scenario 1-8] [--city fichero.cty] [--size AxB] [--zoom 0-4]\n"
                            "       [--autoprueba [--pasos N]] [--desastre monstruo|tornado|fuego|terremoto|inundacion]\n"
                            "       [--capa 0-9] [--ventana 1-5] [--velocidad 0-3] [--frames N] [--guardar F.cty] [--datos DIR]\n"
                            "       [--pantalla-completa]   (F11 o Alt+Intro la cambian durante la partida)\n"
                            "       [--escala 0|100|125|150|200]   (tamaño de la interfaz: 0 = automático)\n"
                            "       [--mundo 0-4 (pequeño, clásico, grande, muy grande, enorme)] [--terreno 0-5]\n"
                            "       [--modulos carreteras,control,agua,transporte|todos] [--demo-modulos] [--subsuelo] [--clasico] [--mapa-moderno]\n"
                            "       [--sin-musica] [--idioma es|en|pt|fr|it]\n"
                            "  --zoom: 0..4 = 16, 24, 32, 48 o 64 px por casilla\n");
            return 1;
        }
    }

    if (SDL_Init(SDL_INIT_VIDEO) != 0 || IMG_Init(IMG_INIT_PNG) == 0 || TTF_Init() != 0) {
        fprintf(stderr, "micropolis: no se pudo iniciar SDL: %s\n", SDL_GetError());
        return 1;
    }
    if (SDL_GetDisplayBounds(0, &disp) == 0 && disp.w > 0) {
        if (W > disp.w - 12) W = disp.w - 12;
        if (H > disp.h - 64) H = disp.h - 64;
    }
    if (W < 900) W = 900;
    if (H < 600) H = 600;
#ifdef __ANDROID__
    /* D665: pantalla completa inmersiva (sin barra de estado ni de navegación) */
    a->win = SDL_CreateWindow("Micropolis", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W, H,
                              SDL_WINDOW_SHOWN | SDL_WINDOW_FULLSCREEN);
#else
    a->win = SDL_CreateWindow("Micropolis", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W, H, SDL_WINDOW_SHOWN);
#endif
    if (a->win == NULL) {
        fprintf(stderr, "micropolis: SDL_CreateWindow: %s\n", SDL_GetError());
        return 1;
    }
    a->ren = SDL_CreateRenderer(a->win, -1, SDL_RENDERER_ACCELERATED);
    if (a->ren == NULL) a->ren = SDL_CreateRenderer(a->win, -1, SDL_RENDERER_SOFTWARE);
    if (a->ren == NULL) {
        fprintf(stderr, "micropolis: SDL_CreateRenderer: %s\n", SDL_GetError());
        return 1;
    }
    a->k4 = 4;
    SDL_GetWindowSize(a->win, &a->vent_w, &a->vent_h);      /* D674c: el tamaño real de la ventana (el sistema puede recortarlo) */
#ifdef __ANDROID__
    /* D665: la interfaz está hecha para unos 1024x768; en el móvil se dibuja a unos 720 px de alto y SDL la escala
     * (también las coordenadas del toque). Los datos, copiados del APK al almacenamiento interno. */
    {
        int ow, oh;
        float k;
        const char *d = android_datos();
        if (d != NULL) g_datos = d;
        SDL_GetRendererOutputSize(a->ren, &ow, &oh);
        k = oh / 720.0f;
        if (k < 1) k = 1;
        SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
        SDL_RenderSetLogicalSize(a->ren, (int)(ow / k), (int)(oh / k));
    }
#endif
    tam_logico(a);

    /* el arte: el atlas original (y los sprites) se remasterizan en arte.c, perezosamente */
    /* D664 (prototipo): el atlas redibujado por el mantenedor, reducido al formato del clásico; si falta, el clásico */
    atlas = NULL;
    if (mapa_moderno) {
        snprintf(ruta, sizeof(ruta), "%s/micropolis_tiles_moderno.png", g_datos);
        atlas = cargar_argb(ruta, 512, 512);
    }
    if (atlas == NULL) {
        snprintf(ruta, sizeof(ruta), "%s/micropolis_tiles.png", g_datos);
        atlas = cargar_argb(ruta, 512, 512);
    }
    snprintf(ruta, sizeof(ruta), "%s/sprites.png", g_datos);
    spr = cargar_argb(ruta, 768, 384);
    if (atlas == NULL || arte_iniciar(atlas, spr) != 0) {
        fprintf(stderr, "micropolis: falta el atlas de tiles\n");
        return 1;
    }
    free(atlas);
    free(spr);
    mod_iniciar(a, g_datos);
    ui_tema();
    a->mini = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, MINI_W, MINI_H);
    if (ui_fuentes(a) != 0 || ui_iconos(a) != 0) {
        fprintf(stderr, "micropolis: falta la fuente o los iconos (%s)\n", SDL_GetError());
        return 1;
    }
    {
        char *p = SDL_GetPrefPath("SaguiOS", "micropolis");
        snprintf(a->dir_ciudades, sizeof(a->dir_ciudades), "%s", p ? p : "/home/micropolis/");
        free(p);
        i = (int)strlen(a->dir_ciudades);
        if (i > 1 && a->dir_ciudades[i - 1] == '/') a->dir_ciudades[i - 1] = 0;
        snprintf(a->dir_conf, sizeof(a->dir_conf), "%s", a->dir_ciudades);   /* D665: ajustes.txt */
        a->herr_tam = 1;
        a->linea_sel = a->linea_edit = -1;
        a->mus_on = 1;                                                   /* D669: música encendida, volumen 6 */
        a->mus_vol = 6;
        ajustes_cargar(a);
        if (escala0 >= 0) a->escala_cfg = escala0;                      /* D674c: --escala manda sobre los Ajustes */
        if (a->completa_cfg) completa = 1;
        if (completa) app_pantalla_completa(a, 1);
        ui_escala_aplicar(a);                                            /* fuentes, iconos y mapa al tamaño de la pantalla */
        idioma_aplicar(a);                                               /* D670 */
        printf("micropolis: idioma %s\n", mp_idioma_codigo(mp_idioma_actual()));
        snprintf(a->dir_datos, sizeof(a->dir_datos), "%s", g_datos);
        musica_iniciar(a);                                               /* D669 */
#ifdef __ANDROID__
        /* D665: en la carpeta externa de la app (Android/data/org.saguios.micropolis/files/ciudades), que se ve desde
         * el PC por USB y desde el gestor de archivos: así se pueden copiar ciudades entre el móvil y el PC */
        {
            const char *ext = SDL_AndroidGetExternalStoragePath();
            if (ext != NULL) {
                snprintf(a->dir_ciudades, sizeof(a->dir_ciudades), "%s/ciudades", ext);
                mkdir(a->dir_ciudades, 0755);
            }
        }
#endif
    }

    a->sim = mp_sim_new();
    if (a->sim == NULL) {
        fprintf(stderr, "micropolis: sin memoria para el simulador\n");
        return 1;
    }
    a->zoom = 2;                                        /* 32 px por casilla */
    if (zoom0 >= 0 && zoom0 < ARTE_NZOOM) a->zoom = zoom0;
    a->tool = MP_TOOL_ROAD;
    a->consulta_x = -1;
    a->capa = capa0 >= 0 ? capa0 : 0;          /* las de los módulos van detrás de las diez clásicas */
    a->raton_dentro = 1;
    a->moderno = !clasico;

    if (ciudad != NULL) {
        if (mp_load_file(a->sim, ciudad)) {
            snprintf(a->ruta, sizeof(a->ruta), "%s", ciudad);
            mp_sim_set_speed(a->sim, 2);
            centrar(a);
        } else {
            fprintf(stderr, "micropolis: no se pudo cargar %s\n", ciudad);
            return 1;
        }
    } else if (esc >= 1 && esc <= 8) {
        app_escenario(a, esc);
    } else {
        app_nueva_conf(a, semilla ? semilla : 12345, 0, tam0, terreno0);
    }
    a->nueva_tam = tam0 >= 0 && tam0 < TAM_N ? tam0 : TAM_CLASICO;     /* D666: lo que propone el diálogo */
    a->nueva_terreno = terreno0 >= 0 && terreno0 < TERRENO_N ? terreno0 : TERRENO_ALEATORIO;
    if (modulos) mp_ext_activar(a->sim, modulos);   /* D664: también sobre una ciudad cargada o un escenario */
    if (auto_p) autoprueba(a);
    if (demo_mod && a->sim->ext) mod_demo(a, (int)a->cam_x, (int)a->cam_y);
    if (demo_tur && a->sim->ext) mod_demo_turismo(a);
    if (demo_edu && a->sim->ext) mod_demo_educacion(a);
    if (subsuelo0 && (mp_ext_modulos(a->sim) & (MPX_AGUA | MPX_TRANSPORTE))) a->subsuelo = 1;
    if (desastre != NULL) {
        if (!strcmp(desastre, "monstruo")) mp_make_monster(a->sim);
        else if (!strcmp(desastre, "tornado")) mp_make_tornado(a->sim);
        else if (!strcmp(desastre, "fuego")) mp_set_fire(a->sim);
        else if (!strcmp(desastre, "terremoto")) mp_make_earthquake(a->sim);
        else if (!strcmp(desastre, "inundacion")) mp_make_flood(a->sim);
        {
            const MpSprite *sp = mp_sprites_first(a->sim);
            if (sp != NULL) {      /* la cámara va al sprite recién creado (coordenadas en píxeles de 16) */
                a->cam_x = a->tgt_x = (sp->x + sp->x_hot) / 16.0f;
                a->cam_y = a->tgt_y = (sp->y + sp->y_hot) / 16.0f;
            }
        }
    }
    if (vel0 >= 0) app_velocidad(a, vel0);
    a->ventana = ven0 >= 1 && ven0 <= VEN_TURISMO ? ven0 : VEN_NINGUNA;   /* D666: hasta Turismo (9) */
    if (a->ventana == VEN_EVALUACION) evaluar_ciudad(a);
    for (i = 0; i < pasos_auto; i++) {      /* avanza la ciudad sin dibujar (pruebas) */
        mp_sim_frame(a->sim);
        mp_sprites_move(a->sim);
        if (a->sim->do_animation) mp_animate_tiles(a->sim);
    }
    for (i = 0; i < 400 && mp_censo_parcial(a->sim); i++) mp_sim_frame(a->sim);   /* D674b: hasta que acabe el recorrido del mapa */
    mp_city_evaluation(a->sim);
    printf("micropolis: mundo %dx%d\n", MP_WORLD_W, MP_WORLD_H);
    printf("micropolis: tras %d pasos: poblacion %d, fondos %d, anio %d\n", pasos_auto, (int)a->sim->city_pop,
           (int)a->sim->total_funds, a->sim->starting_year + a->sim->city_time / 48);
    if (guardar != NULL) {
        printf("micropolis: guardar %s: %s\n", guardar, mp_save_file(a->sim, guardar) ? "bien" : "fallo");
    }
    printf("micropolis: puntuacion %d, clase %d, res=%d com=%d ind=%d\n", a->sim->city_score, a->sim->city_class,
           a->sim->res_pop, a->sim->com_pop, a->sim->ind_pop);
    if (a->sim->ext) {
        MpExt *e = mp_ext(a->sim);
        mp_get_traffic_average(a->sim);
        printf("micropolis: modulos %u: trafico %d, agua %d/%d zonas, lineas bus %d tranvia %d metro %d, viajes %d, "
               "mantenimiento %d\n", e->modulos, a->sim->traffic_average, e->zonas_con_agua,
               e->zonas_con_agua + e->zonas_sin_agua, e->n_lineas[0], e->n_lineas[1], e->n_lineas[2], e->viajes_total,
               e->mantenimiento);
        if (e->modulos & MPX_SOLAR) {           /* D669 */
            printf("micropolis: solar: centrales %d, produccion %d\n", e->n_solares, (int)e->solar_produccion);
        }
        if (e->modulos & (MPX_EDUCACION | MPX_APARCAMIENTOS)) {     /* D674 */
            printf("micropolis: educacion: edificios %d, funcionan %d, indice %d, cobertura %d/%d/%d/%d, "
                   "aparcamientos %d, mantenimiento %d\n", e->n_edif, e->edu_funcionan, e->edu_indice, e->edu_cob[0],
                   e->edu_cob[1], e->edu_cob[2], e->edu_cob[3], e->n_aparca, mp_ext_edif_mantenimiento(a->sim));
        }
        if (e->modulos & MPX_IMPUESTOS) {       /* D666 */
            printf("micropolis: impuestos residencial %d comercial %d industrial %d, medio %d\n", e->tasa[0], e->tasa[1],
                   e->tasa[2], a->sim->city_tax);
        }
        if (e->modulos & MPX_TURISMO) {
            printf("micropolis: turismo: atractivo %d, demanda %d, plazas %d, ocupadas %d, hoteles %d, tasa %d, "
                   "ingreso %d\n", e->tur_atractivo, (int)e->tur_demanda, (int)e->tur_plazas, (int)e->tur_ocupadas,
                   e->n_hoteles, e->tasa_hotel, (int)e->tur_ingreso_ano);
        }
    }
    mini_actualizar(a);
    ultimo = SDL_GetTicks();
    a->ultimo_mini = ultimo;
    t_fps = ultimo;

    while (running) {
        SDL_Event e;
        Uint32 ahora = SDL_GetTicks();
        float dt;
        int n_pasos = 0, s;

#ifndef __ANDROID__
        {   /* D674c: el modo (pantalla completa) también puede cambiar desde fuera (F11 del sistema) */
            int cheia = (SDL_GetWindowFlags(a->win) & SDL_WINDOW_FULLSCREEN_DESKTOP) != 0;
            if (cheia != a->completa) {
                a->completa = a->completa_cfg = cheia;
                ajustes_guardar(a);
                vista_invalidar(&a->vista);
            }
        }
#endif
        ui_escala_aplicar(a);                              /* cambia con la pantalla completa, el tamaño o los Ajustes */
        tam_logico(a);
        {   /* D665: el panel de herramientas se ensancha si no caben; el derecho se puede plegar (F7) */
            LayoutRect li, ld, lv, lf;
            int alto = a->H - TOP_H - BOT_H;
            int iw = panel_herramientas_ancho(a, alto), dw = a->der_plegado ? RIGHT_MIN : RIGHT_W;
            /* D674c: la vista del mapa se queda con todo el ancho que sobra (sin bandas); los paneles, anclados a los bordes */
            layout_zonas(a->W, a->H, TOP_H, BOT_H, iw, dw, &li, &ld, &lv, &lf);
            izq = (SDL_Rect){ li.x, li.y, li.w, li.h };
            der = (SDL_Rect){ ld.x, ld.y, ld.w, ld.h };
            vista = (SDL_Rect){ lv.x, lv.y, lv.w, lv.h };
            inf = (SDL_Rect){ lf.x, lf.y, lf.w, lf.h };
        }
        s = mapa_lado(a);

        while (SDL_PollEvent(&e)) {
#ifdef __ANDROID__
            if (android_tactil(a, &e, vista)) continue;
#endif
            if (e.type == SDL_MOUSEMOTION) ui_raton(a, &e.motion.x, &e.motion.y);          /* D674c: a coordenadas lógicas */
            else if (e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) ui_raton(a, &e.button.x, &e.button.y);
            switch (e.type) {
                case SDL_QUIT:
                    running = 0;
                    break;
#ifdef __ANDROID__
                case SDL_APP_WILLENTERBACKGROUND:      /* el sistema puede cerrarla sin avisar: se guarda */
                    if (a->hay_cambios || a->ruta[0]) app_guardar(a);
                    break;
#endif
                case SDL_WINDOWEVENT:
                    if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e.window.event == SDL_WINDOWEVENT_RESIZED) {
#ifdef SAGUI_MICROPOLIS
                        /* D674c: el sistema cambió la ventana (maximizar, F11): el lienzo toma su tamaño nuevo */
                        int cw = 0, ch = 0;
                        SDL_GetWindowSize(a->win, &cw, &ch);
                        if (e.window.data1 > 0 && e.window.data2 > 0 && (e.window.data1 != cw || e.window.data2 != ch))
                            SDL_SetWindowSize(a->win, e.window.data1, e.window.data2);
#endif
                        vista_invalidar(&a->vista);
                    } else if (e.window.event == SDL_WINDOWEVENT_LEAVE) a->raton_dentro = 0;
                    else if (e.window.event == SDL_WINDOWEVENT_ENTER) a->raton_dentro = 1;
                    break;
                case SDL_KEYDOWN: {
                    int k = e.key.keysym.sym, tool;
                    int ctrl = (e.key.keysym.mod & KMOD_CTRL) != 0;
                    int alt = (e.key.keysym.mod & KMOD_ALT) != 0;
                    /* D674c: en el SaguiOS, F11 lo trata el gestor de ventanas (JAN_TELA_CHEIA_OK) y la tecla llega también al
                     * programa: si la atendiera aquí, la pantalla completa se encendería y se apagaría a la vez. El cambio lo
                     * detecta el bucle (modo de la ventana) y se guarda. Alt+Intro sí es del programa. */
#ifdef SAGUI_MICROPOLIS
                    if (alt && (k == SDLK_RETURN || k == SDLK_KP_ENTER)) {
#else
                    if (k == SDLK_F11 || (alt && (k == SDLK_RETURN || k == SDLK_KP_ENTER))) {
#endif
                        app_pantalla_completa(a, !a->completa);
                        a->completa_cfg = a->completa;
                        ajustes_guardar(a);
                    } else if (k == SDLK_ESCAPE) {
                        if (a->linea_edit >= 0) { a->linea_edit = -1; a->ventana = VEN_TRANSPORTE; }
                        else if (a->ventana != VEN_NINGUNA) a->ventana = VEN_NINGUNA;
                        else running = 0;
#ifdef __ANDROID__
                    } else if (k == SDLK_AC_BACK) {     /* Atrás cierra la ventana; sin ventana, nada */
                        if (a->linea_edit >= 0) { a->linea_edit = -1; a->ventana = VEN_TRANSPORTE; }
                        else if (a->ventana != VEN_NINGUNA) a->ventana = VEN_NINGUNA;
#endif
                    } else if (ctrl && k == SDLK_s) app_guardar(a);
                    else if (ctrl && k == SDLK_o) app_abrir(a);
                    else if (ctrl && k == SDLK_n) a->ventana = VEN_NUEVA;
                    else if (k == SDLK_F5) conmutar_subsuelo(a);
                    else if (k == SDLK_F6) a->moderno = !a->moderno;
                    else if (k == SDLK_F7) { a->der_plegado = !a->der_plegado; ajustes_guardar(a); }
                    else if (k == SDLK_F1) a->ventana = a->ventana == VEN_AYUDA ? VEN_NINGUNA : VEN_AYUDA;
                    else if (k == SDLK_F2) a->ventana = a->ventana == VEN_PRESUPUESTO ? VEN_NINGUNA : VEN_PRESUPUESTO;
                    else if (k == SDLK_F3) {
                        a->ventana = a->ventana == VEN_EVALUACION ? VEN_NINGUNA : VEN_EVALUACION;
                        if (a->ventana == VEN_EVALUACION) evaluar_ciudad(a);
                    } else if (k == SDLK_F4) { a->capa = (a->capa + 1) % capas_total(a); mini_actualizar(a); }
                    else if (k == SDLK_LEFT) a->llave[0] = 1;
                    else if (k == SDLK_RIGHT) a->llave[1] = 1;
                    else if (k == SDLK_UP) a->llave[2] = 1;
                    else if (k == SDLK_DOWN) a->llave[3] = 1;
                    else if (a->ventana == VEN_NINGUNA) {
                        if (k == SDLK_SPACE) {
                            if (a->sim->sim_speed == 0) app_velocidad(a, a->pausada_antes ? a->pausada_antes : 2);
                            else { a->pausada_antes = a->sim->sim_speed; app_velocidad(a, 0); }
                        } else if (k >= SDLK_1 && k <= SDLK_4) app_velocidad(a, k - SDLK_1);
                        else if (k == SDLK_PLUS || k == SDLK_EQUALS || k == SDLK_KP_PLUS) app_zoom(a, vista, 1, 0);
                        else if (k == SDLK_MINUS || k == SDLK_KP_MINUS) app_zoom(a, vista, -1, 0);
                        else if ((tool = herr_de_tecla(a, k)) >= 0 && !ctrl) a->tool = tool;
                    }
                    break;
                }
                case SDL_KEYUP: {
                    int k = e.key.keysym.sym;
                    if (k == SDLK_LEFT) a->llave[0] = 0;
                    else if (k == SDLK_RIGHT) a->llave[1] = 0;
                    else if (k == SDLK_UP) a->llave[2] = 0;
                    else if (k == SDLK_DOWN) a->llave[3] = 0;
                    break;
                }
                case SDL_MOUSEWHEEL:
                    if (a->ventana == VEN_NINGUNA && ui_dentro(vista, a->mx, a->my) && e.wheel.y != 0) {
                        app_zoom(a, vista, e.wheel.y > 0 ? 1 : -1, 1);
                        s = mapa_lado(a);
                    }
                    break;
                case SDL_MOUSEMOTION:
                    a->mx = e.motion.x;
                    a->my = e.motion.y;
                    a->raton_dentro = 1;
                    if (a->arrastra == 1 && herramienta_arrastrable(a->tool)) {
                        int tx, ty;
                        mapa_de_pantalla(a, vista, a->mx, a->my, &tx, &ty);
                        if (mp_test_bounds(tx, ty) && (tx != a->pinta_x || ty != a->pinta_y)) {
                            if (a->tool >= MPX_H_PRIMERA) mp_ext_arrastrar(a->sim, a->tool, a->pinta_x, a->pinta_y, tx, ty);
                            else mp_tool_drag(a->sim, a->tool, a->pinta_x, a->pinta_y, tx, ty);
                            if (a->sim->ext && a->tool == MP_TOOL_BULLDOZER) mp_ext_fase(a->sim, 11);   /* D669 */
                            a->pinta_x = tx; a->pinta_y = ty;
                            a->hay_cambios = 1;
                        }
                    } else if (a->arrastra == 2 || a->arrastra == 3 || a->arrastra == 6) {
                        int dx = a->mx - a->drag_ox, dy = a->my - a->drag_oy;
                        a->mover = abs(dx) + abs(dy);
                        if (a->arrastra == 2 || a->mover > 5) {   /* el derecho, solo pasado un umbral */
                            a->arrastra = 2;
                            a->cam_x = a->drag_cx - (float)dx / s;
                            a->cam_y = a->drag_cy - (float)dy / s;
                            a->tgt_on = 0;
                        }
                    }
                    break;
                case SDL_MOUSEBUTTONDOWN: {
                    int px = e.button.x, py = e.button.y, b = e.button.button, hit = 0;
                    a->mx = px; a->my = py;
                    if (b == SDL_BUTTON_LEFT) a->boton_izq = 1;
                    for (i = 0; i < a->n_toasts; i++) {
                        if (ui_dentro(a->toast_r[i], px, py)) hit = 1;
                    }
                    /* zoom en la esquina del mapa */
                    if (ui_dentro((SDL_Rect){ vista.x + vista.w - 48, vista.y + vista.h - 138, 36, 122 }, px, py)) hit = 1;
                    if (ui_dentro(boton_pantalla_rect(vista), px, py)) hit = 1;      /* D674c */
                    if (a->linea_edit >= 0 && ui_dentro(mod_aviso_rect(a, vista), px, py)) hit = 1;
                    if (a->ventana != VEN_NINGUNA || !ui_dentro(vista, px, py) || (hit && b == SDL_BUTTON_LEFT)) {
                        a->click = 1; a->click_x = px; a->click_y = py; a->click_btn = b;
                        break;
                    }
                    /* D665: eligiendo las paradas de una línea, tocar el mapa añade o quita la parada más cercana */
                    if (b == SDL_BUTTON_LEFT && a->linea_edit >= 0) {
                        int tx, ty, sx, sy, r;
                        MpExt *ex = mp_ext(a->sim);
                        mapa_de_pantalla(a, vista, px, py, &tx, &ty);
                        if (ex != NULL && mod_parada_cerca(a, ex->lineas[a->linea_edit].modo, tx, ty, &sx, &sy)) {
                            r = mp_ext_linea_parada(a->sim, a->linea_edit, sx, sy);
                            snprintf(a->ayuda, sizeof(a->ayuda), "%s", r == 1 ? TR("Parada añadida a la línea") :
                                     (r == 0 ? TR("Parada quitada de la línea") : TR("La línea ya tiene 16 paradas")));
                            a->hay_cambios = 1;
                        } else if (ex != NULL) {
                            snprintf(a->ayuda, sizeof(a->ayuda), TR("Ahí no hay una parada de %s: ponla con su herramienta"),
                                     mp_ext_nombre_modo(ex->lineas[a->linea_edit].modo));
                        }
                        break;
                    }
#ifdef __ANDROID__
                    /* D665: con la lupa, arrastrar un dedo mueve el mapa (como el botón derecho); tocar sin moverlo consulta */
                    if (b == SDL_BUTTON_LEFT && a->tool == MP_TOOL_QUERY && e.button.which == SDL_TOUCH_MOUSEID) {
                        a->arrastra = 6;
                        a->drag_ox = px; a->drag_oy = py;
                        a->drag_cx = a->cam_x; a->drag_cy = a->cam_y;
                        a->mover = 0;
                        break;
                    }
                    /* D665: los edificios (lo que no se traza arrastrando) se colocan al soltar el dedo, como en AoEN:
                     * mientras tanto la silueta sigue al dedo; si se suelta fuera del mapa, no se construye */
                    if (b == SDL_BUTTON_LEFT && e.button.which == SDL_TOUCH_MOUSEID && a->tool != MP_TOOL_QUERY &&
                        !herramienta_arrastrable(a->tool)) {
                        a->arrastra = 7;
                        break;
                    }
#endif
                    if (b == SDL_BUTTON_LEFT) {
                        int tx, ty;
                        mapa_de_pantalla(a, vista, px, py, &tx, &ty);
                        usar_herramienta(a, a->tool, tx, ty);
                        a->arrastra = 1; a->pinta_x = tx; a->pinta_y = ty;
                    } else if (b == SDL_BUTTON_MIDDLE || b == SDL_BUTTON_RIGHT) {
                        a->arrastra = (b == SDL_BUTTON_MIDDLE) ? 2 : 3;
                        a->drag_ox = px; a->drag_oy = py;
                        a->drag_cx = a->cam_x; a->drag_cy = a->cam_y;
                        a->mover = 0;
                    }
                    break;
                }
                case SDL_MOUSEBUTTONUP: {
                    if (e.button.button == SDL_BUTTON_LEFT) a->boton_izq = 0;
                    if (a->arrastra == 3 && e.button.button == SDL_BUTTON_RIGHT) {
                        int tx, ty;      /* clic derecho sin arrastrar: bulldozer */
                        mapa_de_pantalla(a, vista, e.button.x, e.button.y, &tx, &ty);
                        usar_herramienta(a, a->subsuelo ? MPX_H_EXCAVAR : MP_TOOL_BULLDOZER, tx, ty);
                    }
#ifdef __ANDROID__
                    if (a->arrastra == 7 && e.button.button == SDL_BUTTON_LEFT && ui_dentro(vista, e.button.x, e.button.y)) {
                        int tx, ty;      /* edificio: se construye donde se suelta */
                        mapa_de_pantalla(a, vista, e.button.x, e.button.y, &tx, &ty);
                        usar_herramienta(a, a->tool, tx, ty);
                    }
                    if (a->arrastra == 6 && e.button.button == SDL_BUTTON_LEFT) {   /* lupa sin arrastrar: consultar */
                        int tx, ty;
                        mapa_de_pantalla(a, vista, e.button.x, e.button.y, &tx, &ty);
                        usar_herramienta(a, MP_TOOL_QUERY, tx, ty);
                    }
#endif
                    a->arrastra = 0;
                    break;
                }
                default:
                    break;
            }
        }

        /* reloj de la simulación: pasos de 16 ms, como mucho 4 por fotograma */
        dt = (ahora - ultimo) / 1000.0f;
        acc += (int)(ahora - ultimo);
        ultimo = ahora;
        if (acc > 160) acc = 160;
        while (acc >= 16 && n_pasos < 4) {
            acc -= 16;
            n_pasos++;
            if (a->sim->sim_speed > 0) {
                mp_sim_frame(a->sim);
                mp_sprites_move(a->sim);
                if (a->sim->do_animation) mp_animate_tiles(a->sim);
            }
        }
        {
            MpMsg m;
            MpxAviso av;
            while (mp_msg_pop(a->sim, &m)) ven_nuevo_aviso(a, &m);
            while (mp_ext_aviso(a->sim, &av)) ven_aviso_modulo(a, &av);     /* D669 */
        }
        if (ahora - a->ultimo_mini > 600) mini_actualizar(a);
        mod_mover(a, dt);                  /* D664: vehículos del transporte público */
        musica_tic(a);                     /* D669: la siguiente pieza cuando acaba una */

        /* desplazamiento: flechas, bordes del mapa (tras una pausa breve) y el suave hacia un destino */
        {
            float v = 640.0f / s * dt;              /* unos 640 px por segundo, sea cual sea el zoom */
            int bx = 0, by = 0;
            if (a->llave[0]) { a->cam_x -= v; a->tgt_on = 0; }
            if (a->llave[1]) { a->cam_x += v; a->tgt_on = 0; }
            if (a->llave[2]) { a->cam_y -= v; a->tgt_on = 0; }
            if (a->llave[3]) { a->cam_y += v; a->tgt_on = 0; }
            if (a->ventana == VEN_NINGUNA && a->raton_dentro && a->arrastra == 0 && ui_dentro(vista, a->mx, a->my)) {
                if (a->mx < vista.x + 10) bx = -1;
                else if (a->mx >= vista.x + vista.w - 10) bx = 1;
                if (a->my < vista.y + 10) by = -1;
                else if (a->my >= vista.y + vista.h - 10) by = 1;
            }
            if (bx || by) {
                if (borde_desde == 0) borde_desde = ahora;
                if (ahora - borde_desde > 350) {
                    a->cam_x += bx * v;
                    a->cam_y += by * v;
                    a->tgt_on = 0;
                }
            } else {
                borde_desde = 0;
            }
            if (a->tgt_on) {
                float k = dt * 8.0f > 1.0f ? 1.0f : dt * 8.0f;
                a->cam_x += (a->tgt_x - a->cam_x) * k;
                a->cam_y += (a->tgt_y - a->cam_y) * k;
                if (fabsf(a->tgt_x - a->cam_x) < 0.05f && fabsf(a->tgt_y - a->cam_y) < 0.05f) a->tgt_on = 0;
            }
            if (a->cam_x < 0) a->cam_x = 0;
            if (a->cam_y < 0) a->cam_y = 0;
            if (a->cam_x > MP_WORLD_W) a->cam_x = (float)MP_WORLD_W;
            if (a->cam_y > MP_WORLD_H) a->cam_y = (float)MP_WORLD_H;
        }

        /* dibujo (a unos 30 fotogramas por segundo) */
        if (ahora - ultimo_ui >= 30 || frames > 0) {
            ultimo_ui = ahora;
            a->bloquea = a->ventana != VEN_NINGUNA;
            a->ayuda[0] = 0;
            a->tip_on = 0;
            SDL_SetRenderDrawColor(a->ren, 15, 19, 24, 255);
            SDL_RenderClear(a->ren);
            mapa_dibujar(a, vista);
            mod_editar_linea(a, vista);        /* D665: eligiendo paradas */
            ven_toasts(a, vista);
            botones_zoom(a, vista);
            boton_pantalla(a, vista);
            panel_herramientas(a, izq);
            panel_derecho(a, der, vista);
            panel_superior(a);
            panel_inferior(a, inf, vista);
            switch (a->ventana) {
                case VEN_PRESUPUESTO: ven_presupuesto(a); break;
                case VEN_EVALUACION: ven_evaluacion(a); break;
                case VEN_AYUDA: ven_ayuda(a); break;
                case VEN_ESCENARIOS: ven_escenarios(a); break;
                case VEN_NUEVA: ven_nueva(a); break;
#ifdef __ANDROID__
                case VEN_ARCHIVO: ven_archivo(a); break;
#endif
                case VEN_AJUSTES: ven_ajustes(a); break;
                case VEN_TRANSPORTE: ven_transporte(a); break;
                case VEN_TURISMO: ven_turismo(a); break;
                default: break;
            }
            ui_globo_dibujar(a);
            SDL_RenderPresent(a->ren);
            a->click = 0;          /* el clic se consume en el fotograma que se dibuja */
            n_fps++;
            if (ahora - t_fps >= 1000) {
                a->fps = n_fps * 1000 / (int)(ahora - t_fps);
                n_fps = 0;
                t_fps = ahora;
            }
            if (frames > 0 && --frames == 0) {
                running = 0;
            }
        } else {
            SDL_Delay(4);
        }
    }

    printf("micropolis: %d fotogramas por segundo al salir (zoom %d px)\n", a->fps, arte_lado[a->zoom]);
    musica_cerrar();
    mp_sim_free(a->sim);
    vista_liberar(&a->vista);
    arte_fin();
    ui_limpiar_cache(a);
    SDL_Quit();
    return 0;
}
