/* SPDX-License-Identifier: GPL-3.0-only */
/* modulos_test.c - prueba de los módulos de ampliación (D664), sin SDL.
 *
 * Uso: modulos_test CIUDAD.cty DIR_TEMPORAL
 *
 * Carga una ciudad crecida, activa cada módulo y compara la simulación con y sin lo que el módulo construye:
 *   carreteras  todas las calles a avenida: menos tráfico medio que con calles;
 *   control     rotondas en todos los cruces: menos tráfico medio que con los cruces sin control;
 *   agua        red de tuberías con bombas: más población que sin agua;
 *   transporte  metro y autobús: menos tráfico, viajes en transporte público y más valor del suelo;
 *   fichero     guardar y cargar (capas, módulos, vecinos), sección desconocida saltada, ciudad clásica de 27.120 bytes.
 * Cada caso empieza de la misma ciudad y la misma semilla. Imprime las cifras y «MODULOS OK» si todo va bien.
 */
#include "mp_sim.h"
#include "mp_ext.h"
#include "mp_fileio.h"
#include "mp_evaluate.h"
#include "mp_budget.h"
#include "mp_generate.h"
#include "mp_simulate.h"
#include "mp_tool.h"
#include "mp_traffic.h"
#include "mp_zone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fallos;
#define COMPROBAR(c, ...) do { printf((c) ? "ok: " : "FALLO: "); printf(__VA_ARGS__); printf("\n"); if (!(c)) fallos++; } while (0)

static const char *g_ciudad;

/* D669: los edificios del subsuelo ocupan su casilla en la superficie (libre y con calle al lado): se buscan a r o
 * menos de (x, y) y, si `unir`, se unen a (x, y) con esa herramienta (tubería o túnel). */
static int poner_cerca(MpSim *s, int tool, int x, int y, int r, int unir, int *ox, int *oy)
{
    int d, dx, dy;
    for (d = 0; d <= r; d++)
        for (dx = -d; dx <= d; dx++)
            for (dy = -d; dy <= d; dy++) {
                if (abs(dx) != d && abs(dy) != d) continue;
                if (mp_ext_herramienta(s, tool, x + dx, y + dy) == MP_TOOLRESULT_OK) {
                    if (unir) mp_ext_arrastrar(s, unir, x + dx, y + dy, x, y);
                    if (ox) { *ox = x + dx; *oy = y + dy; }
                    return 1;
                }
            }
    return 0;
}
#define PASOS 9600            /* 600 ciclos de 16 fases: unos 12 años */

typedef struct Medida {
    long trafico;             /* media del tráfico medio a lo largo de la segunda mitad */
    long poblacion;
    long suelo;
    long contaminacion;
    int viajes;
} Medida;

static MpSim *cargar(uint32_t mods)
{
    MpSim *s = mp_sim_new();
    if (s == NULL || !mp_load_file(s, g_ciudad)) {
        printf("FALLO: no se pudo cargar %s\n", g_ciudad);
        exit(1);
    }
    mp_sim_seed(s, 4242);
    s->enable_disasters = 0;
    mp_set_funds(s, 5000000);
    mp_sim_set_speed(s, 3);
    if (mods) mp_ext_activar(s, mods);
    return s;
}

static Medida correr(MpSim *s)
{
    Medida m = { 0, 0, 0, 0, 0 };
    int i, n = 0;
    for (i = 0; i < PASOS; i++) {
        mp_sim_frame(s);
        if (i >= PASOS / 2 && (i & 255) == 0) {
            mp_get_traffic_average(s);
            m.trafico += s->traffic_average;
            m.suelo += s->land_value_average;
            m.contaminacion += s->pollution_average;
            n++;
        }
    }
    m.trafico /= n;
    m.suelo /= n;
    m.contaminacion /= n;
    m.poblacion = s->city_pop;
    if (s->ext) m.viajes = mp_ext(s)->viajes_total;
    return m;
}

static void imprimir(const char *t, Medida m)
{
    printf("    %-28s tráfico %3ld  población %7ld  suelo %3ld  contaminación %3ld  viajes %d\n", t, m.trafico,
           m.poblacion, m.suelo, m.contaminacion, m.viajes);
}

#define IDX(x, y) ((x) * MP_WORLD_H + (y))

/* D665: porcentaje de viajes de unas industrias que llegan a unas casas a 22 casillas por una calle (via 0) o por una
 * autovía de dos carriles acoplada a calles en los dos extremos (via 2). */
static int viajes_por(int via)
{
    MpSim *s = mp_sim_new();
    int x, y, i, ok = 0, tot = 0, xa = 22, xb = 44, xe = 64;
    mp_generate_map(s, 77);
    mp_do_sim_init(s);
    mp_sim_seed(s, 5);
    mp_set_funds(s, 900000);
    mp_ext_activar(s, MPX_CARRETERAS);
    for (x = 2; x < 118; x++) for (y = 20; y < 45; y++) s->map[x][y] = MP_DIRT;
    mp_tool_drag(s, MP_TOOL_ROAD, 10, 32, xa, 32);
    for (x = 10; x < xa; x++) s->map[x][31] = MP_HOUSE | MP_BULLBIT;
    mp_tool_drag(s, MP_TOOL_ROAD, xb, 32, xe, 32);
    if (via == 0) mp_tool_drag(s, MP_TOOL_ROAD, xa, 32, xb, 32);
    else mp_ext_arrastrar(s, MPX_H_AUTOVIA, xa + 1, 32, xb - 2, 32);
    for (x = xb + 4; x < xe - 1; x += 3) mp_tool_down(s, MP_TOOL_INDUSTRIAL, x, 30);
    for (x = xb + 4; x < xe - 1; x += 3) {
        MpPosition p = { x, 30 };
        for (i = 0; i < 300; i++, tot++) ok += mp_traffic_make_traffic(s, &p, MP_ZT_RESIDENTIAL) == 1;
    }
    mp_sim_free(s);
    return tot ? ok * 100 / tot : 0;
}

int main(int argc, char **argv)
{
    MpSim *s;
    Medida base, a, b;
    int x, y, n;
    char ruta[512], ruta2[512];

    if (argc < 3) {
        fprintf(stderr, "uso: modulos_test CIUDAD.cty DIR\n");
        return 2;
    }
    g_ciudad = argv[1];

    s = cargar(0);
    base = correr(s);
    imprimir("clásico", base);
    mp_sim_free(s);

    /* 1. tipos de vía */
    s = cargar(MPX_CARRETERAS);
    a = correr(s);
    imprimir("carreteras: calles", a);
    mp_sim_free(s);
    s = cargar(MPX_CARRETERAS);
    for (n = 0, x = 0; x < MP_WORLD_W; x++)
        for (y = 0; y < MP_WORLD_H; y++)
            if (mp_ext_es_carretera(s, x, y) && mp_ext_herramienta(s, MPX_H_AVENIDA, x, y) == MP_TOOLRESULT_OK) n++;
    COMPROBAR(n > 100, "se convierten %d calles en avenida", n);
    for (x = 0; x < MP_WORLD_W && mp_ext_es_carretera(s, x, 0); x++) {}
    COMPROBAR(mp_ext_tipo_via(s, x, 0) == MPX_CALLE, "fuera de una carretera el tipo es calle");
    b = correr(s);
    imprimir("carreteras: avenidas", b);
    COMPROBAR(b.trafico < a.trafico, "las avenidas bajan el tráfico medio (%ld < %ld)", b.trafico, a.trafico);
    COMPROBAR(mp_ext(s)->mantenimiento > 0, "las avenidas tienen mantenimiento (%d al año)", mp_ext(s)->mantenimiento);
    mp_sim_free(s);

    /* 1b. la autovía de dos carriles conecta (D665: antes los coches cambiaban de carril al azar y se perdían) */
    {
        int vc = viajes_por(0), va = viajes_por(2);
        COMPROBAR(va >= vc && va >= 30, "por la autovía doble llegan más viajes que por una calle (%d%% >= %d%%)", va, vc);
    }

    /* 2. control de tráfico */
    s = cargar(MPX_CONTROL);
    a = correr(s);
    imprimir("control: cruces sin control", a);
    mp_sim_free(s);
    s = cargar(MPX_CONTROL);
    for (n = 0, x = 0; x < MP_WORLD_W; x++)
        for (y = 0; y < MP_WORLD_H; y++)
            if (mp_ext_es_carretera(s, x, y) && mp_ext_vecinas(s, x, y, NULL) >= 3 &&
                mp_ext_herramienta(s, MPX_H_ROTONDA, x, y) == MP_TOOLRESULT_OK) n++;
    COMPROBAR(n > 10, "%d rotondas en los cruces", n);
    b = correr(s);
    imprimir("control: rotondas", b);
    COMPROBAR(b.trafico < a.trafico, "las rotondas bajan el tráfico medio (%ld < %ld)", b.trafico, a.trafico);
    COMPROBAR(b.contaminacion <= a.contaminacion, "y la contaminación (%ld <= %ld)", b.contaminacion, a.contaminacion);
    mp_sim_free(s);

    /* 3. agua */
    s = cargar(MPX_AGUA);
    a = correr(s);
    imprimir("agua: sin red", a);
    COMPROBAR(a.poblacion < base.poblacion, "sin agua la ciudad crece menos que la clásica (%ld < %ld)", a.poblacion,
              base.poblacion);
    mp_sim_free(s);
    s = cargar(MPX_AGUA);
    {
        int bombas = 0, depos = 0, dx0 = 5, dy0 = 1;
        for (x = 0; x < MP_WORLD_W; x++)
            for (y = 0; y < MP_WORLD_H; y++) {
                /* tuberías en filas cada 3 casillas y una columna cada 10, y bombas sobre la red eléctrica */
                if (y % 3 == 1 || x % 10 == 5) mp_ext_herramienta(s, MPX_H_TUBERIA, x, y);
                if (y % 3 == 1 && x % 6 == 0 && mp_map_world_get(&s->power_grid_map, x, y) &&
                    poner_cerca(s, MPX_H_BOMBA, x, y, 1, 0, NULL, NULL)) bombas++;
            }
        if (poner_cerca(s, MPX_H_DEPOSITO, 5, 1, 4, MPX_H_TUBERIA, &dx0, &dy0)) depos++;
        poner_cerca(s, MPX_H_DEPURADORA, 15, 1, 4, MPX_H_TUBERIA, NULL, NULL);
        poner_cerca(s, MPX_H_DEPURADORA, 25, 1, 4, MPX_H_TUBERIA, NULL, NULL);
        mp_ext_fase(s, 11);
        COMPROBAR(bombas >= 10, "%d bombas con corriente cerca", bombas);
        COMPROBAR(mp_ext(s)->agua_produccion > 0, "la red produce %d unidades", mp_ext(s)->agua_produccion);
        COMPROBAR(mp_ext(s)->zonas_con_agua > 0, "%d zonas con agua, %d sin", mp_ext(s)->zonas_con_agua,
                  mp_ext(s)->zonas_sin_agua);
        COMPROBAR(depos == 1 && mp_ext_herramienta(s, MPX_H_BOMBA, dx0, dy0) == MP_TOOLRESULT_NEED_BULLDOZE, "no se apilan edificios");
    }
    b = correr(s);
    imprimir("agua: con red", b);
    COMPROBAR(b.poblacion > a.poblacion, "con agua crece más que sin ella (%ld > %ld)", b.poblacion, a.poblacion);
    COMPROBAR(mp_ext(s)->deposito_cap > 0, "el depósito guarda agua (%d de %d)", mp_ext(s)->deposito_nivel,
              mp_ext(s)->deposito_cap);
    mp_sim_free(s);

    /* 4. transporte público */
    s = cargar(MPX_TRANSPORTE);
    a = correr(s);
    imprimir("transporte: sin líneas", a);
    COMPROBAR(a.viajes == 0, "sin líneas no hay viajes");
    mp_sim_free(s);
    s = cargar(MPX_TRANSPORTE);
    {
        int est = 0, bus = 0;
        /* metro: túneles en filas cada 12 casillas unidos por una columna, con estación cada 8 casillas */
        for (x = 0; x < MP_WORLD_W; x++)
            for (y = 0; y < MP_WORLD_H; y++) {
                if (y % 12 == 6 || x == 60) mp_ext_herramienta(s, MPX_H_TUNEL, x, y);
                if (y % 12 == 6 && x % 8 == 4 && poner_cerca(s, MPX_H_ESTACION, x, y, 2, MPX_H_TUNEL, NULL, NULL)) est++;
            }
        /* autobús: una parada en una de cada 9 carreteras */
        for (n = 0, x = 0; x < MP_WORLD_W; x++)
            for (y = 0; y < MP_WORLD_H; y++)
                if (mp_ext_es_carretera(s, x, y) && (n++ % 9) == 0 &&
                    mp_ext_herramienta(s, MPX_H_PARADA_BUS, x, y) == MP_TOOLRESULT_OK) bus++;
        mp_ext_fase(s, 11);
        COMPROBAR(mp_ext(s)->n_lineas[MPX_BUS] == 0, "las paradas solas no hacen líneas (D665: las crea el jugador)");
        n = mp_ext_lineas_automaticas(s);
        COMPROBAR(n >= 2, "líneas automáticas de las paradas: %d", n);
        {   /* D665: flota y tarifa de una línea */
            MpExt *e = mp_ext(s);
            int l, lb = -1;
            long antes;
            for (l = 0; l < MPX_MAX_LINEAS; l++) if (e->lineas[l].usada && e->lineas[l].modo == MPX_BUS && e->lineas[l].activa) { lb = l; break; }
            COMPROBAR(lb >= 0, "hay una línea de autobús que funciona");
            if (lb >= 0) {
                int pl = e->lineas[lb].plazas_ciclo, fr = e->lineas[lb].frecuencia, rep = e->lineas[lb].reparto;
                int r1, r2;
                antes = s->total_funds;
                r1 = mp_ext_linea_vehiculos(s, lb, 4);          /* COMPROBAR evalúa la condición dos veces */
                COMPROBAR(r1 == MP_TOOLRESULT_OK && s->total_funds == antes - 4 * mp_ext_modelo(MPX_BUS, 0)->precio,
                          "comprar 4 autobuses cuesta su precio");
                COMPROBAR(e->lineas[lb].plazas_ciclo > pl && e->lineas[lb].frecuencia > fr,
                          "más autobuses: más plazas (%d > %d) y más frecuencia (%d > %d)", e->lineas[lb].plazas_ciclo, pl,
                          e->lineas[lb].frecuencia, fr);
                e->lineas[lb].tarifa = MPX_TARIFA_BARATA;
                mp_ext_fase(s, 11);
                COMPROBAR(e->lineas[lb].reparto > rep, "la tarifa barata atrae más viajeros (%d%% > %d%%)", e->lineas[lb].reparto, rep);
                r2 = mp_ext_linea_modelo(s, lb, 1);
                COMPROBAR(r2 == MP_TOOLRESULT_OK && e->lineas[lb].plazas_ciclo > pl,
                          "cambiar a articulados (%d plazas por ciclo)", e->lineas[lb].plazas_ciclo);
                COMPROBAR(e->transporte_coste_ano > 0, "la flota cuesta %d al año", e->transporte_coste_ano);
            }
        }
        {   /* D665: estación de tren sobre una vía del tren */
            int hecho = 0, r = MP_TOOLRESULT_FAILED;
            for (x = 0; x < MP_WORLD_W && !hecho; x++)
                for (y = 0; y < MP_WORLD_H && !hecho; y++) {
                    int t = s->map[x][y] & MP_LOMASK;
                    if (t == MP_HRAIL || t == MP_VRAIL) { r = mp_ext_herramienta(s, MPX_H_EST_TREN, x, y); hecho = 1; }
                }
            if (hecho) COMPROBAR(r == MP_TOOLRESULT_OK && mp_ext_es_parada(s, MPX_TREN, x - 1, y - 1), "estación de tren en la vía");
            r = mp_ext_herramienta(s, MPX_H_EST_TREN, 0, 0);
            COMPROBAR(r != MP_TOOLRESULT_OK || (s->map[0][0] & MP_LOMASK) >= MP_RAILBASE,
                      "fuera de la vía no hay estación de tren");
        }
        COMPROBAR(est > 20 && mp_ext(s)->n_lineas[MPX_METRO] >= 1, "%d estaciones de metro en %d líneas", est,
                  mp_ext(s)->n_lineas[MPX_METRO]);
        COMPROBAR(bus > 20 && mp_ext(s)->n_lineas[MPX_BUS] >= 1, "%d paradas de autobús en %d líneas", bus,
                  mp_ext(s)->n_lineas[MPX_BUS]);
    }
    b = correr(s);
    imprimir("transporte: metro y autobús", b);
    COMPROBAR(b.viajes > 0, "viajes en transporte público: %d", b.viajes);
    COMPROBAR(b.trafico < a.trafico, "el transporte público baja el tráfico (%ld < %ld)", b.trafico, a.trafico);
    COMPROBAR(b.suelo > a.suelo, "y sube el valor del suelo (%ld > %ld)", b.suelo, a.suelo);

    /* 5. fichero */
    snprintf(ruta, sizeof(ruta), "%s/modulos.cty", argv[2]);
    snprintf(ruta2, sizeof(ruta2), "%s/modulos2.cty", argv[2]);
    COMPROBAR(mp_save_file(s, ruta), "se guarda la ciudad con módulos");
    {
        FILE *f = fopen(ruta, "rb");
        long tam;
        MpSim *c = mp_sim_new();
        MpExt *e0 = mp_ext(s), *e1;
        fseek(f, 0, SEEK_END);
        tam = ftell(f);
        fclose(f);
        COMPROBAR(tam > 27120 + 24000, "el fichero lleva el bloque detrás (%ld bytes)", tam);
        COMPROBAR(mp_load_file(c, ruta) && c->ext != NULL, "se vuelve a cargar con los módulos");
        e1 = mp_ext(c);
        COMPROBAR(e1 && e1->modulos == e0->modulos && !memcmp(e1->via, e0->via, (size_t)(MP_WORLD_W * MP_WORLD_H)) &&
                  !memcmp(e1->sub, e0->sub, (size_t)(MP_WORLD_W * MP_WORLD_H)) && e1->viajes_total >= e0->viajes_total &&
                  !strcmp(e1->vecinos[2].nombre, e0->vecinos[2].nombre),
                  "capas, módulos, viajes (más los de la carga) y vecinos iguales tras cargar (vecino del sur: %s)", e0->vecinos[2].nombre);
        COMPROBAR(e1 && e1->n_lineas[MPX_METRO] == e0->n_lineas[MPX_METRO], "las líneas se recalculan al cargar");
        if (e1) {
            int l, iguales = 1;
            mp_ext_fase(c, 11);
            for (l = 0; l < MPX_MAX_LINEAS; l++)
                iguales &= e1->lineas[l].usada == e0->lineas[l].usada && e1->lineas[l].vehiculos == e0->lineas[l].vehiculos &&
                           e1->lineas[l].modelo == e0->lineas[l].modelo && e1->lineas[l].tarifa == e0->lineas[l].tarifa &&
                           e1->lineas[l].n_paradas == e0->lineas[l].n_paradas && !memcmp(e1->lineas[l].px, e0->lineas[l].px, sizeof(e0->lineas[l].px));
            COMPROBAR(iguales, "las líneas (flota, tarifa y paradas) se guardan con la ciudad");
        }
        /* una sección desconocida (de un módulo futuro) se salta */
        {
            unsigned char buf[65536 * 2];
            size_t l;
            f = fopen(ruta, "rb");
            l = fread(buf, 1, sizeof(buf), f);
            fclose(f);
            buf[27120 + 12]++;                                         /* una sección más */
            memcpy(buf + l, "TURI\x01\x00\x00\x00\x03\x00\x00\x00xyz", 15);
            f = fopen(ruta2, "wb");
            fwrite(buf, 1, l + 15, f);
            fclose(f);
            mp_ext_desactivar(c);
            COMPROBAR(mp_load_file(c, ruta2) && c->ext && !memcmp(mp_ext(c)->sub, e0->sub, (size_t)(MP_WORLD_W * MP_WORLD_H)),
                      "una sección desconocida se salta");
        }
        /* una ciudad clásica: 27.120 bytes y sin módulos al cargarla */
        mp_ext_desactivar(c);
        COMPROBAR(mp_save_file(c, ruta2), "se guarda en modo clásico");
        f = fopen(ruta2, "rb");
        fseek(f, 0, SEEK_END);
        tam = ftell(f);
        fclose(f);
        COMPROBAR(tam == 27120, "la ciudad clásica mide 27.120 bytes (%ld)", tam);
        mp_ext_activar(c, MPX_TODOS);
        COMPROBAR(mp_load_file(c, ruta2) && c->ext == NULL, "al cargar una ciudad clásica se quitan los módulos");
        mp_sim_free(c);
    }
    mp_sim_free(s);

    /* 6. registro */
    COMPROBAR(mp_ext_de_texto("agua,transporte") == (MPX_AGUA | MPX_TRANSPORTE) && mp_ext_de_texto("todos") == MPX_TODOS,
              "--modulos se lee por la tabla");
    s = cargar(MPX_TODOS);
    for (n = 0; mp_ext_capa(s, n); n++) {}
    COMPROBAR(n == 7, "%d capas del minimapa de los módulos", n);   /* D666: más la de los hoteles; D669: y la solar;
                                                                    * D674: educación y aparcamientos */
    COMPROBAR(mp_ext(s)->vecinos[0].nombre[0] && strcmp(mp_ext(s)->vecinos[0].nombre, mp_ext(s)->vecinos[1].nombre),
              "vecinos por borde: %s, %s, %s, %s", mp_ext(s)->vecinos[0].nombre, mp_ext(s)->vecinos[1].nombre,
              mp_ext(s)->vecinos[2].nombre, mp_ext(s)->vecinos[3].nombre);
    mp_sim_free(s);

    printf(fallos ? "MODULOS: %d fallos\n" : "MODULOS OK\n", fallos);
    return fallos ? 1 : 0;
}
