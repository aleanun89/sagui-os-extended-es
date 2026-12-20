/* SPDX-License-Identifier: GPL-3.0-only */
/* economia_test.c - prueba de la D666, sin SDL: mapas de varios tamaños, impuestos por sector y turismo.
 *
 * Uso: economia_test CIUDAD.cty DIR_TEMPORAL
 *
 *   tamaños    mundos de 96x80, 160x128 y 256x208: el terreno «vacío» es todo tierra, el aleatorio tiene árboles en
 *              proporción a su superficie, una ciudad pequeña construida en el centro crece, se guarda (cabecera «MPXG»)
 *              y se vuelve a cargar igual; los módulos guardan sus capas con el tamaño del mundo; una ciudad clásica
 *              vuelve a 120x100; un tamaño que no es múltiplo de 8 se rechaza.
 *   impuestos  con los tres impuestos a 7 % la recaudación es la del impuesto único (con el redondeo por sector);
 *              viviendas al 0 % e industria al 20 % dan más residentes y menos industria que todo al 7 %; el impuesto
 *              medio de la ciudad sigue a los tres; se guardan con la ciudad.
 *   turismo    hoteles (la herramienta y zonas comerciales marcadas): atractivo, demanda, plazas, ocupación e ingresos;
 *              una tasa hotelera alta baja la demanda; el suelo alrededor de los hoteles vale más que sin turismo; los
 *              hoteles y la tasa se guardan con la ciudad.
 * Imprime las cifras y «ECONOMIA OK» si todo va bien.
 */
#include "mp_sim.h"
#include "mp_ext.h"
#include "mp_fileio.h"
#include "mp_budget.h"
#include "mp_generate.h"
#include "mp_simulate.h"
#include "mp_tool.h"
#include "mp_zone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fallos;
#define COMPROBAR(c, ...) do { printf((c) ? "ok: " : "FALLO: "); printf(__VA_ARGS__); printf("\n"); if (!(c)) fallos++; } while (0)

static const char *g_ciudad;
static char g_dir[400];
#define PASOS 9600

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

static void correr(MpSim *s, int pasos)
{
    int i;
    for (i = 0; i < pasos; i++) mp_sim_frame(s);
}

static long ftam(const char *r)
{
    FILE *f = fopen(r, "rb");
    long t;
    if (f == NULL) return -1;
    fseek(f, 0, SEEK_END);
    t = ftell(f);
    fclose(f);
    return t;
}

/* ------------------------------------------------------------------ */
/* Tamaños                                                              */
/* ------------------------------------------------------------------ */

static void terreno(MpSim *s, int arboles, int lagos, int rio, int isla, int semilla)
{
    mp_sim_seed(s, semilla);
    s->terrain_tree_level = arboles;
    s->terrain_lake_level = lagos;
    s->terrain_curve_level = rio;
    s->terrain_create_island = isla;
    mp_generate_map(s, semilla);
    s->init_sim_load = 2;
    mp_do_sim_init(s);
}

/* Una ciudad pequeña en el centro: carretera, dos filas de zonas y una central de carbón con cable. */
static void construir(MpSim *s)
{
    static const int k_tipo[10] = { MP_TOOL_RESIDENTIAL, MP_TOOL_RESIDENTIAL, MP_TOOL_COMMERCIAL, MP_TOOL_RESIDENTIAL,
                                    MP_TOOL_INDUSTRIAL, MP_TOOL_RESIDENTIAL, MP_TOOL_COMMERCIAL, MP_TOOL_RESIDENTIAL,
                                    MP_TOOL_INDUSTRIAL, MP_TOOL_RESIDENTIAL };
    int cx = MP_WORLD_W / 2, cy = MP_WORLD_H / 2, i;
    mp_set_funds(s, 900000);
    mp_tool_drag(s, MP_TOOL_ROAD, cx - 16, cy, cx + 16, cy);
    for (i = 0; i < 10; i++) {
        mp_tool_down(s, k_tipo[i], cx - 14 + 3 * i, cy - 2);
        mp_tool_down(s, k_tipo[(i + 3) % 10], cx - 14 + 3 * i, cy + 2);
    }
    mp_tool_down(s, MP_TOOL_COALPOWER, cx - 19, cy - 2);
    mp_tool_drag(s, MP_TOOL_WIRE, cx - 16, cy - 2, cx - 16, cy + 2);
    s->enable_disasters = 0;
    mp_sim_set_speed(s, 3);
}

static void prueba_tamanos(void)
{
    static const int k_t[3][2] = { { 96, 80 }, { 160, 128 }, { 256, 208 } };
    MpSim *s = mp_sim_new(), *c;
    int k, x, y, malas, arboles;
    char ruta[600];

    COMPROBAR(mp_sim_tamano(s, 100, 100) != 0 && mp_sim_tamano(s, 64, 64) != 0 && mp_sim_tamano(s, 264, 200) != 0,
              "se rechazan los tamaños que no valen (100x100, 64x64, 264x200)");
    for (k = 0; k < 3; k++) {
        int w = k_t[k][0], h = k_t[k][1];
        COMPROBAR(mp_sim_tamano(s, w, h) == 0 && MP_WORLD_W == w && MP_WORLD_H == h &&
                  s->land_value_map.w == w / 2 && s->rate_of_growth_map.h == h / 8,
                  "mundo de %dx%d (mapas auxiliares %dx%d)", w, h, s->land_value_map.w, s->land_value_map.h);
        terreno(s, 0, 0, 0, 0, 11 + k);
        for (malas = 0, x = 0; x < w; x++)
            for (y = 0; y < h; y++) malas += (s->map[x][y] & MP_LOMASK) != MP_DIRT;
        COMPROBAR(malas == 0, "%dx%d: el terreno vacío es todo tierra (%d casillas distintas)", w, h, malas);
        terreno(s, -1, -1, -1, 0, 21 + k);
        for (arboles = 0, x = 0; x < w; x++)
            for (y = 0; y < h; y++) arboles += mp_is_tree(s->map[x][y]) != 0;
        printf("    %dx%d aleatorio: %d casillas de bosque (%d %%)\n", w, h, arboles, arboles * 100 / (w * h));
        COMPROBAR(arboles > w * h / 50, "%dx%d: el terreno aleatorio tiene bosques repartidos", w, h);
        terreno(s, 0, 0, 0, 0, 31 + k);
        construir(s);
        correr(s, 4800);
        printf("    %dx%d tras 4800 pasos: población %d, residencial %d, comercio %d, industria %d\n", w, h,
               (int)s->city_pop, s->res_pop, s->com_pop, s->ind_pop);
        COMPROBAR(s->res_pop > 0 && s->city_pop > 0, "%dx%d: la ciudad del centro crece (población %d)", w, h,
                  (int)s->city_pop);
        snprintf(ruta, sizeof(ruta), "%s/mundo%d.cty", g_dir, k);
        COMPROBAR(mp_save_file(s, ruta) && ftam(ruta) == 16 + 3120 + 2L * w * h, "%dx%d: se guarda con la cabecera (%ld bytes)",
                  w, h, ftam(ruta));
        c = mp_sim_new();
        mp_sim_tamano(c, MP_WORLD_CLASICO_W, MP_WORLD_CLASICO_H);
        {
            /* el mapa del fichero (big-endian, tras la cabecera y los historiales) es el de la memoria, y dos cargas
             * dan lo mismo (al cargar, el motor rehace el tráfico animado y la corriente, como en el clásico) */
            FILE *f = fopen(ruta, "rb");
            unsigned char *buf = malloc((size_t)w * h * 2);
            int ok = 0, i, dif = 0;
            MpSim *d = mp_sim_new();
            if (f && buf && fseek(f, 16 + 3120, SEEK_SET) == 0 && fread(buf, 2, (size_t)w * h, f) == (size_t)w * h) {
                for (i = 0; i < w * h; i++) dif += ((buf[2 * i] << 8) | buf[2 * i + 1]) != s->map_base[i];
                ok = 1;
            }
            if (f) fclose(f);
            free(buf);
            COMPROBAR(ok && dif == 0, "%dx%d: el fichero lleva el mapa tal cual (%d casillas distintas)", w, h, dif);
            ok = mp_load_file(c, ruta) && MP_WORLD_W == w && MP_WORLD_H == h && c->total_funds == s->total_funds;
            ok = ok && mp_load_file(d, ruta) && !memcmp(c->map_base, d->map_base, (size_t)w * h * 2);
            COMPROBAR(ok, "%dx%d: se carga con su tamaño y sus fondos, y dos cargas dan el mismo mapa", w, h);
            mp_sim_free(d);
        }
        mp_sim_free(c);
    }
    /* los módulos en un mundo grande: la autovía en x = 200 se guarda y se carga */
    mp_sim_tamano(s, 256, 208);
    terreno(s, 0, 0, 0, 0, 5);
    mp_set_funds(s, 900000);
    mp_ext_activar(s, MPX_TODOS);
    mp_tool_drag(s, MP_TOOL_ROAD, 190, 150, 210, 150);
    COMPROBAR(mp_ext_herramienta(s, MPX_H_AVENIDA, 200, 150) == MP_TOOLRESULT_OK &&
              mp_ext_tipo_via(s, 200, 150) == MPX_AVENIDA, "256x208: avenida en (200, 150)");
    snprintf(ruta, sizeof(ruta), "%s/mundo_mod.cty", g_dir);
    mp_save_file(s, ruta);
    c = mp_sim_new();
    COMPROBAR(mp_load_file(c, ruta) && c->ext && MP_WORLD_W == 256 && mp_ext_tipo_via(c, 200, 150) == MPX_AVENIDA &&
              mp_ext_tipo_via(c, 199, 150) == MPX_CALLE, "256x208 con módulos: se carga con sus capas");
    mp_sim_free(c);
    c = mp_sim_new();
    COMPROBAR(mp_load_file(c, g_ciudad) && MP_WORLD_W == 120 && MP_WORLD_H == 100 && c->land_value_map.h == 50,
              "una ciudad clásica vuelve al mundo de 120x100");
    mp_sim_free(c);
    mp_sim_free(s);
}

/* ------------------------------------------------------------------ */
/* Impuestos por sector                                                 */
/* ------------------------------------------------------------------ */

static void prueba_impuestos(void)
{
    MpSim *s;
    int32_t clasico, sector, p[MPX_NSECTORES + 1];
    int res_igual, ind_igual, res_dist, ind_dist, k;
    char ruta[600];

    s = cargar(MPX_IMPUESTOS);
    COMPROBAR(mp_ext(s)->tasa[0] == s->city_tax && mp_ext(s)->tasa[2] == s->city_tax,
              "al activarlo, los tres impuestos empiezan en el de la ciudad (%d %%)", s->city_tax);
    for (k = 0; k < MPX_NSECTORES; k++) mp_ext_poner_tasa(s, k, 7);
    correr(s, 200);
    clasico = (int32_t)s->total_pop * s->land_value_average / 120 * 7;
    sector = mp_ext_recaudacion(s, clasico, p);
    printf("    recaudación con 7/7/7: clásica %d, por sectores %d (%d + %d + %d)\n", clasico, sector, p[0], p[1], p[2]);
    COMPROBAR(sector > 0 && labs((long)(sector - clasico)) * 100 <= (long)clasico * 3,
              "con los tres al 7 %% se recauda lo mismo que con el impuesto único (±3 %%)");
    correr(s, PASOS);
    res_igual = s->res_pop;
    ind_igual = s->ind_pop;
    mp_sim_free(s);

    s = cargar(MPX_IMPUESTOS);
    mp_ext_poner_tasa(s, MPX_SECTOR_RES, 0);
    mp_ext_poner_tasa(s, MPX_SECTOR_COM, 7);
    mp_ext_poner_tasa(s, MPX_SECTOR_IND, 20);
    correr(s, PASOS);
    res_dist = s->res_pop;
    ind_dist = s->ind_pop;
    printf("    7/7/7: residencial %d, industria %d | 0/7/20: residencial %d, industria %d, impuesto medio %d %%\n",
           res_igual, ind_igual, res_dist, ind_dist, s->city_tax);
    COMPROBAR(res_dist > res_igual, "viviendas al 0 %%: más residentes (%d > %d)", res_dist, res_igual);
    COMPROBAR(ind_dist < ind_igual, "industria al 20 %%: menos industria (%d < %d)", ind_dist, ind_igual);
    COMPROBAR(s->city_tax > 0 && s->city_tax < 20, "el impuesto medio de la ciudad sigue a los tres (%d %%)", s->city_tax);
    snprintf(ruta, sizeof(ruta), "%s/impuestos.cty", g_dir);
    mp_save_file(s, ruta);
    mp_sim_free(s);
    s = mp_sim_new();
    COMPROBAR(mp_load_file(s, ruta) && s->ext && mp_ext(s)->tasa[0] == 0 && mp_ext(s)->tasa[1] == 7 &&
              mp_ext(s)->tasa[2] == 20, "los impuestos por sector se guardan con la ciudad");
    mp_sim_free(s);
}

/* ------------------------------------------------------------------ */
/* Turismo                                                              */
/* ------------------------------------------------------------------ */

static int centro_com(const MpSim *s, int x, int y)
{
    MapValue v = s->map[x][y];
    int t = v & MP_LOMASK;
    return (v & MP_ZONEBIT) && t >= MP_COMBASE && t <= MP_COMLAST;
}

/* Valor medio del suelo alrededor (radio 6) de los puntos dados. */
static int suelo_cerca(const MpSim *s, const int (*pt)[2], int n)
{
    long t = 0, c = 0;
    int i, dx, dy;
    for (i = 0; i < n; i++) {
        for (dx = -6; dx <= 6; dx += 2) {
            for (dy = -6; dy <= 6; dy += 2) {
                t += mp_map_world_get(&s->land_value_map, pt[i][0] + dx, pt[i][1] + dy);
                c++;
            }
        }
    }
    return c ? (int)(t / c) : 0;
}

static void prueba_turismo(void)
{
    MpSim *s, *b;
    MpExt *e;
    int pt[8][2], n = 0, x, y, suelo_tur, suelo_sin, dem_baja, dem_alta, fondos, colocado = 0;
    char ruta[600];

    s = cargar(MPX_TURISMO | MPX_IMPUESTOS);
    e = mp_ext(s);
    /* seis zonas comerciales repartidas se marcan como hotel */
    for (x = 2; x < MP_WORLD_W - 2 && n < 6; x += 7) {
        for (y = 2; y < MP_WORLD_H - 2 && n < 6; y++) {
            if (centro_com(s, x, y)) {
                pt[n][0] = x; pt[n][1] = y;
                e->hoteles[e->n_hoteles].x = (int16_t)x;
                e->hoteles[e->n_hoteles].y = (int16_t)y;
                e->n_hoteles++;
                n++;
                break;
            }
        }
    }
    COMPROBAR(n >= 3, "%d zonas comerciales marcadas como hotel", n);
    /* y uno con la herramienta, en un hueco de tierra */
    fondos = s->total_funds;
    for (x = 3; x < MP_WORLD_W - 3 && !colocado; x++) {
        for (y = 3; y < MP_WORLD_H - 3 && !colocado; y++) {
            int dx, dy, libre = 1;
            for (dx = -1; dx <= 1; dx++)
                for (dy = -1; dy <= 1; dy++) {
                    MapValue v = s->map[x + dx][y + dy];
                    libre &= (v & MP_LOMASK) == MP_DIRT || mp_is_tree(v);
                }
            if (!libre) continue;
            for (dx = -1; dx <= 1; dx++)                       /* se despeja el bosque */
                for (dy = -1; dy <= 1; dy++) s->map[x + dx][y + dy] = MP_DIRT;
            fondos = s->total_funds;
            if (mp_ext_herramienta(s, MPX_H_HOTEL, x, y) == MP_TOOLRESULT_OK) colocado = 1;
        }
    }
    COMPROBAR(colocado && e->n_hoteles == n + 1 && centro_com(s, e->hoteles[n].x, e->hoteles[n].y) &&
              fondos - s->total_funds == 800, "la herramienta pone el hotel (zona comercial y 800 $: costó %d)",
              (int)(fondos - s->total_funds));
    mp_ext_poner_tasa_hotel(s, 5);
    correr(s, PASOS);
    printf("    turismo: atractivo %d (parques %d, costa %d, estadios %d, aeropuertos %d), demanda %d, plazas %d, "
           "ocupadas %d (%d %%), tasa hotelera %d %% -> %d $/año, hoteles %d\n", e->tur_atractivo, e->tur_parques,
           e->tur_costa, e->tur_estadios, e->tur_aeropuertos, e->tur_demanda, e->tur_plazas, e->tur_ocupadas,
           e->tur_ocupacion, e->tasa_hotel, e->tur_ingreso_ano, e->n_hoteles);
    COMPROBAR(e->tur_atractivo > 0 && e->tur_demanda > 0, "la ciudad atrae visitantes");
    COMPROBAR(e->tur_plazas > 0 && e->tur_ocupadas > 0 && e->tur_ingreso_ano > 0,
              "los hoteles tienen plazas, clientes e ingresos");
    {
        int32_t p[MPX_NSECTORES + 1];
        mp_ext_recaudacion(s, 0, p);
        COMPROBAR(p[MPX_NSECTORES] == e->tur_ingreso_ano, "la tasa hotelera entra en la recaudación");
    }
    suelo_tur = suelo_cerca(s, (const int (*)[2])pt, n);
    dem_baja = e->tur_demanda;
    mp_ext_poner_tasa_hotel(s, 20);
    mp_ext_fase(s, 11);
    dem_alta = e->tur_demanda;
    COMPROBAR(dem_alta < dem_baja, "una tasa hotelera alta espanta visitantes (%d < %d)", dem_alta, dem_baja);

    snprintf(ruta, sizeof(ruta), "%s/turismo.cty", g_dir);
    mp_save_file(s, ruta);
    b = mp_sim_new();
    COMPROBAR(mp_load_file(b, ruta) && b->ext && mp_ext(b)->n_hoteles == e->n_hoteles && mp_ext(b)->tasa_hotel == 20 &&
              mp_ext(b)->hoteles[0].x == e->hoteles[0].x, "los hoteles y la tasa se guardan con la ciudad");
    mp_sim_free(b);
    mp_sim_free(s);

    s = cargar(0);
    correr(s, PASOS);
    suelo_sin = suelo_cerca(s, (const int (*)[2])pt, n);
    printf("    valor del suelo alrededor de los hoteles: con turismo %d, sin turismo %d\n", suelo_tur, suelo_sin);
    COMPROBAR(suelo_tur > suelo_sin, "el suelo alrededor de los hoteles vale más con turismo");
    mp_sim_free(s);
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "uso: economia_test CIUDAD.cty DIR\n");
        return 2;
    }
    g_ciudad = argv[1];
    snprintf(g_dir, sizeof(g_dir), "%s", argv[2]);
    prueba_tamanos();
    prueba_impuestos();
    prueba_turismo();
    printf(fallos ? "ECONOMIA: %d fallos\n" : "ECONOMIA OK\n", fallos);
    return fallos ? 1 : 0;
}
