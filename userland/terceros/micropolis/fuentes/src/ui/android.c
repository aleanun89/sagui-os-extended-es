/* SPDX-License-Identifier: GPL-3.0-only */
/* android.c
 *
 * Micropolis en Android (D665): lo que solo hace falta en el móvil. Se compila solo con __ANDROID__.
 *
 *  - Datos: el APK lleva en assets/datos/ los PNG, la fuente, los escenarios y las ciudades, con su lista en
 *    assets/datos/lista.txt (una ruta por línea, la primera es la versión). El motor abre los escenarios y las
 *    ciudades con fopen, que no ve los assets: la primera vez (y cuando cambia la versión) se copian al
 *    almacenamiento interno de la aplicación, y todo se lee de allí.
 *  - Dos dedos: arrastrar mueve el mapa y pellizcar cambia el zoom (un paso cada vez que la distancia entre los
 *    dedos crece o mengua un 30 %). Con un dedo, SDL convierte el toque en el ratón de siempre (clic y arrastre
 *    con el botón izquierdo), así que construir y pintar carreteras no cambia. Al poner el segundo dedo se deja
 *    de pintar, y los eventos de ratón que SDL fabrica con el toque se ignoran hasta levantar todos los dedos.
 */
#ifdef __ANDROID__

#include "ui.h"

#include <SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

/* ------------------------------------------------------------------ */
/* Datos                                                                */
/* ------------------------------------------------------------------ */

static char g_dir[512];

static void crear_dirs(const char *ruta)          /* las carpetas de ruta (sin el último componente) */
{
    char t[512];
    char *p;
    snprintf(t, sizeof(t), "%s", ruta);
    for (p = t + 1; *p; p++) {
        if (*p == '/') {
            *p = 0;
            mkdir(t, 0700);
            *p = '/';
        }
    }
}

static char *leer_asset(const char *nombre, size_t *n)
{
    SDL_RWops *rw = SDL_RWFromFile(nombre, "rb");
    Sint64 t;
    char *buf;
    if (rw == NULL) return NULL;
    t = SDL_RWsize(rw);
    if (t < 0) { SDL_RWclose(rw); return NULL; }
    buf = (char *)malloc((size_t)t + 1);
    if (buf != NULL) {
        if (SDL_RWread(rw, buf, 1, (size_t)t) != (size_t)t) { free(buf); buf = NULL; }
        else { buf[t] = 0; if (n) *n = (size_t)t; }
    }
    SDL_RWclose(rw);
    return buf;
}

static int copiar_asset(const char *rel)
{
    char origen[512], destino[700];
    size_t n = 0;
    char *d;
    FILE *f;
    snprintf(origen, sizeof(origen), "datos/%s", rel);
    snprintf(destino, sizeof(destino), "%s/%s", g_dir, rel);
    d = leer_asset(origen, &n);
    if (d == NULL) {
        SDL_Log("micropolis: falta el asset %s", origen);
        return -1;
    }
    crear_dirs(destino);
    f = fopen(destino, "wb");
    if (f == NULL || fwrite(d, 1, n, f) != n) {
        SDL_Log("micropolis: no se pudo escribir %s", destino);
        if (f) fclose(f);
        free(d);
        return -1;
    }
    fclose(f);
    free(d);
    return 0;
}

const char *android_datos(void)
{
    const char *base = SDL_AndroidGetInternalStoragePath();
    char marca[600], hecho[128] = "";
    char *lista, *linea, *sig;
    FILE *f;
    int fallos = 0;

    if (base == NULL) return NULL;
    snprintf(g_dir, sizeof(g_dir), "%s/datos", base);
    lista = leer_asset("datos/lista.txt", NULL);
    if (lista == NULL) {
        SDL_Log("micropolis: el APK no lleva datos/lista.txt");
        return NULL;
    }
    /* la primera línea es la versión de los datos: si ya están copiados, no se repite */
    sig = strchr(lista, '\n');
    if (sig) *sig = 0;
    snprintf(marca, sizeof(marca), "%s/.version", g_dir);
    f = fopen(marca, "r");
    if (f != NULL) {
        if (fgets(hecho, sizeof(hecho), f) == NULL) hecho[0] = 0;
        fclose(f);
        hecho[strcspn(hecho, "\r\n")] = 0;
    }
    if (strcmp(hecho, lista) != 0) {
        for (linea = sig ? sig + 1 : NULL; linea && *linea; linea = sig) {
            sig = strchr(linea, '\n');
            if (sig) *sig++ = 0;
            linea[strcspn(linea, "\r")] = 0;
            if (*linea && copiar_asset(linea) != 0) fallos++;
        }
        if (fallos == 0) {
            crear_dirs(marca);
            f = fopen(marca, "w");
            if (f) { fprintf(f, "%s\n", lista); fclose(f); }
        }
        SDL_Log("micropolis: datos copiados a %s (%d fallos)", g_dir, fallos);
    }
    free(lista);
    return g_dir;
}

/* ------------------------------------------------------------------ */
/* Dos dedos                                                            */
/* ------------------------------------------------------------------ */

#define MAX_DEDOS 4

static struct { SDL_FingerID id; float x, y; } g_dedo[MAX_DEDOS];
static int g_n;                       /* dedos en la pantalla */
static int g_gesto;                   /* 1 desde que hay dos dedos hasta que se levantan todos */
static float g_cx0, g_cy0, g_d0;      /* centro y distancia al empezar (o tras el último paso de zoom) */
static float g_cam_x0, g_cam_y0;

static int buscar(SDL_FingerID id)
{
    int i;
    for (i = 0; i < g_n; i++) if (g_dedo[i].id == id) return i;
    return -1;
}

static void medir(float *cx, float *cy, float *d)
{
    float dx = g_dedo[1].x - g_dedo[0].x, dy = g_dedo[1].y - g_dedo[0].y;
    *cx = (g_dedo[0].x + g_dedo[1].x) / 2;
    *cy = (g_dedo[0].y + g_dedo[1].y) / 2;
    *d = SDL_sqrtf(dx * dx + dy * dy);
}

static void empezar(App *a)
{
    medir(&g_cx0, &g_cy0, &g_d0);
    g_cam_x0 = a->cam_x;
    g_cam_y0 = a->cam_y;
}

int android_tactil(App *a, const SDL_Event *e, SDL_Rect vista)
{
    int i;
    switch (e->type) {
        case SDL_FINGERDOWN:
            if (g_n < MAX_DEDOS && buscar(e->tfinger.fingerId) < 0) {
                g_dedo[g_n].id = e->tfinger.fingerId;
                g_dedo[g_n].x = e->tfinger.x * a->W;       /* en coordenadas lógicas */
                g_dedo[g_n].y = e->tfinger.y * a->H;
                g_n++;
            }
            if (g_n == 2 && a->ventana == VEN_NINGUNA) {
                g_gesto = 1;
                a->arrastra = 0;                            /* el primer dedo deja de pintar */
                a->boton_izq = 0;
                a->tgt_on = 0;
                empezar(a);
            }
            return g_gesto;
        case SDL_FINGERMOTION:
            i = buscar(e->tfinger.fingerId);
            if (i >= 0) {
                g_dedo[i].x = e->tfinger.x * a->W;
                g_dedo[i].y = e->tfinger.y * a->H;
            }
            if (g_gesto && g_n >= 2) {
                float cx, cy, d, s = (float)mapa_lado(a);
                medir(&cx, &cy, &d);
                a->cam_x = g_cam_x0 - (cx - g_cx0) / s;
                a->cam_y = g_cam_y0 - (cy - g_cy0) / s;
                if (g_d0 > 1 && (d > g_d0 * 1.3f || d < g_d0 / 1.3f)) {
                    a->mx = (int)cx;                        /* el zoom se queda quieto bajo los dedos */
                    a->my = (int)cy;
                    app_zoom(a, vista, d > g_d0 ? 1 : -1, 1);
                    empezar(a);
                }
                vista_invalidar(&a->vista);
            }
            return g_gesto;
        case SDL_FINGERUP:
            i = buscar(e->tfinger.fingerId);
            if (i >= 0) {
                g_dedo[i] = g_dedo[g_n - 1];
                g_n--;
            }
            if (g_n >= 2 && g_gesto) empezar(a);             /* de tres a dos dedos: se sigue desde aquí */
            if (g_n == 0) g_gesto = 0;
            return 1;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            return g_gesto && e->button.which == SDL_TOUCH_MOUSEID;
        case SDL_MOUSEMOTION:
            return g_gesto && e->motion.which == SDL_TOUCH_MOUSEID;
        default:
            return 0;
    }
}

#endif /* __ANDROID__ */
