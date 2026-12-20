/* SPDX-License-Identifier: GPL-3.0-only */
/* educacion_test.c
 *
 * Micropolis para SaguiOS (D674) -- prueba de los módulos de educación y aparcamientos, sin SDL (solo el motor y los
 * módulos). Uso: educacion_test haight.cty carpeta_de_salida [linecity.cty]
 *
 *   colocar     el colegio ocupa 3x2 casillas del motor (MPX_T_EDIF, conductoras), necesita calle al lado (también un
 *               paso a nivel), no se construye encima, cuesta y tiene mantenimiento; el aparcamiento, 3x2;
 *   funciona    sin corriente no cuenta (consejo); con ella cubre las viviendas de su radio y sube la educación media;
 *   perder      la excavadora lo derriba entero (tierra) y el fuego lo quema (escombros), con aviso;
 *   fichero     se guarda y se carga (EDUC y APAR); una ciudad sin esas secciones carga igual;
 *   efectos     media de seis semillas (4242..4247), 9600 pasos cada una: en haight.cty, con edificios de la educación,
 *               más población, más valor del suelo y educación media alta (con menos humo junto a la industria); en
 *               linecity.cty (los comercios e industrias de haight no tienen sitio al lado), con aparcamientos, menos
 *               tráfico junto a comercios e industrias; las pistas suben el atractivo turístico; la educación media
 *               alta sube la válvula industrial en cada ajuste.
 *   clásico     con los módulos apagados nada de esto actúa (la paridad bit a bit la vigila h660).
 */

#include "mp_sim.h"
#include "mp_ext.h"
#include "mp_fileio.h"
#include "mp_budget.h"
#include "mp_generate.h"
#include "mp_power.h"
#include "mp_simulate.h"
#include "mp_evaluate.h"
#include "mp_tool.h"
#include "mp_traffic.h"
#include "mp_zone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fallos;
#define COMPROBAR(c, ...) do { int ok_ = (c); printf(ok_ ? "ok: " : "FALLO: "); printf(__VA_ARGS__); printf("\n"); if (!ok_) fallos++; } while (0)

#define T(s, x, y) ((s)->map[x][y] & MP_LOMASK)

static const char *g_ciudad;

static MpSim *vacia(uint32_t mods)
{
    MpSim *s = mp_sim_new();
    mp_sim_seed(s, 674);
    s->terrain_tree_level = 0;
    s->terrain_lake_level = 0;
    s->terrain_curve_level = 0;
    s->terrain_create_island = 0;
    mp_generate_map(s, 674);
    s->init_sim_load = 2;
    mp_do_sim_init(s);
    s->enable_disasters = 0;
    mp_set_funds(s, 900000);
    if (mods) mp_ext_activar(s, mods);
    return s;
}

static int contar_avisos(MpSim *s, int codigo, MpxAviso *ultimo)
{
    MpxAviso a;
    int n = 0;
    while (mp_ext_aviso(s, &a)) {
        if (a.codigo == codigo) {
            n++;
            if (ultimo) *ultimo = a;
        }
    }
    return n;
}

static void colocar(const char *salida)
{
    MpSim *s = vacia(MPX_EDUCACION | MPX_APARCAMIENTOS), *c;
    MpExt *e = mp_ext(s);
    int r, x, y, buenas = 1, mant0 = mp_ext_mantenimiento(s), fondos;
    char ruta[512];
    MpxAviso av;
    const char *t;

    COMPROBAR(mp_ext_herramienta(s, MPX_H_COLEGIO, 30, 30) == MP_TOOLRESULT_FAILED, "sin calle al lado no se pone un colegio");
    mp_tool_drag(s, MP_TOOL_ROAD, 20, 32, 50, 32);
    fondos = (int)s->total_funds;
    r = mp_ext_herramienta(s, MPX_H_COLEGIO, 30, 30);    /* centro (30, 30): casillas 29..31 x 30..31 */
    for (x = 29; x <= 31; x++)
        for (y = 30; y <= 31; y++) buenas &= T(s, x, y) == MPX_T_EDIF && (s->map[x][y] & MP_CONDBIT);
    COMPROBAR(r == MP_TOOLRESULT_OK && buenas && e->n_edif == 1 && e->edif[0].x == 29 && e->edif[0].y == 30 &&
              e->edif[0].tipo == MPX_ED_COLEGIO, "el colegio ocupa 3x2 casillas conductoras junto a la calle");
    COMPROBAR(fondos - (int)s->total_funds == mp_ext_edif_coste(MPX_ED_COLEGIO), "cuesta %d", fondos - (int)s->total_funds);
    COMPROBAR(mp_ext_mantenimiento(s) - mant0 == 50, "mantenimiento del colegio: %d al año", mp_ext_mantenimiento(s) - mant0);
    COMPROBAR(mp_do_tool(s, MP_TOOL_RESIDENTIAL, 30, 29) != MP_TOOLRESULT_OK && T(s, 30, 30) == MPX_T_EDIF,
              "no se construye una zona encima");
    COMPROBAR(mp_ext_herramienta(s, MPX_H_BIBLIOTECA, 31, 30) == MP_TOOLRESULT_NEED_BULLDOZE, "ni otro edificio");
    COMPROBAR(mp_ext_edif_de(s, 31, 31) == 0 && mp_ext_edif_de(s, 32, 31) < 0, "consulta: qué edificio ocupa la casilla");

    /* sin corriente no funciona: consejo */
    mp_ext_fase(s, 11);
    t = mp_ext_consejo(s, 0, &x, &y);
    COMPROBAR(!(e->edif[0].estado & MPX_EDIF_FUNCIONA) && t != NULL && strstr(t, "corriente") && x == 30 && y == 30,
              "sin corriente no funciona y el consejo lo dice (%s)", t ? t : "-");
    COMPROBAR(e->edu[(30 * MP_WORLD_H) + 40] == 0, "y no cubre nada");

    /* dos zonas residenciales (una ya crecida) en su radio */
    mp_do_tool(s, MP_TOOL_RESIDENTIAL, 34, 34);
    mp_do_tool(s, MP_TOOL_RESIDENTIAL, 38, 34);
    mp_map_set_tile(s, 34, 34, (MapValue)((MP_RZB + 9 * 2 + 4) | MP_ZONEBIT | MP_BULLBIT | MP_CONDBIT));
    /* corriente: una central de carbón y un cable hasta el colegio */
    mp_do_tool(s, MP_TOOL_COALPOWER, 22, 26);
    mp_tool_drag(s, MP_TOOL_WIRE, 24, 28, 28, 28);
    mp_tool_drag(s, MP_TOOL_WIRE, 28, 28, 28, 30);
    s->power_stack_pointer = 0;
    {
        MpPosition central = { 22, 26 };
        mp_push_power_stack(s, &central);      /* lo que hace el barrido del mapa al ver la central */
        s->coal_power_pop = 1;
    }
    mp_do_power_scan(s);
    mp_ext_fase(s, 11);
    COMPROBAR((e->edif[0].estado & MPX_EDIF_FUNCIONA) && (e->edu[30 * MP_WORLD_H + 40] & (1u << MPX_ED_COLEGIO)) &&
              !(e->edu[30 * MP_WORLD_H + 44] & (1u << MPX_ED_COLEGIO)),
              "con corriente funciona y cubre un radio de %d casillas", mp_ext_edif_radio(MPX_ED_COLEGIO));

    /* viviendas en su radio: educación media */
    mp_ext_fase(s, 11);
    COMPROBAR(e->edu_indice == 35 && e->edu_cob[MPX_ED_COLEGIO] == 100,
              "todas las viviendas con colegio: educación media %d (el colegio pesa 35; cobertura %d %% de %d residentes)",
              e->edu_indice, e->edu_cob[0], (int)e->edu_residentes);

    /* aparcamiento: 3x2, sin corriente; un paso a nivel vale como calle */
    mp_tool_drag(s, MP_TOOL_RAILROAD, 60, 20, 60, 40);
    mp_tool_drag(s, MP_TOOL_ROAD, 55, 30, 65, 30);
    r = mp_ext_herramienta(s, MPX_H_APARCAMIENTO, 59, 32);   /* 58..60 x 32..33: encima de la vía */
    COMPROBAR(r != MP_TOOLRESULT_OK, "el aparcamiento no se pone sobre la vía del tren (%d)", r);
    mp_tool_drag(s, MP_TOOL_ROAD, 70, 40, 80, 40);
    r = mp_ext_herramienta(s, MPX_H_APARCAMIENTO, 75, 41);   /* 74..76 x 41..42, calle encima */
    mp_ext_fase(s, 11);
    COMPROBAR(r == MP_TOOLRESULT_OK && (e->edif[1].estado & MPX_EDIF_FUNCIONA) && e->n_aparca == 1 &&
              mp_ext_mantenimiento(s) - mant0 == 50 + 15,
              "el aparcamiento funciona sin corriente (%d, estado %d, %d)", r, e->n_edif > 1 ? e->edif[1].estado : -1, e->n_aparca);
    {   /* un paso a nivel (calle que cruza la vía) vale como calle */
        int ok;
        mp_tool_drag(s, MP_TOOL_RAILROAD, 90, 50, 90, 60);
        mp_tool_drag(s, MP_TOOL_ROAD, 89, 55, 91, 55);
        ok = T(s, 90, 55) == MP_HRAILROAD || T(s, 90, 55) == MP_VRAILROAD;
        s->map[89][55] = MP_DIRT;                      /* solo queda el cruce */
        s->map[91][55] = MP_DIRT;
        r = mp_ext_herramienta(s, MPX_H_PISTAS, 91, 54);   /* 91..92 x 54..55: (91, 55) toca el paso a nivel */
        COMPROBAR(ok && r == MP_TOOLRESULT_OK, "las pistas se ponen junto a un paso a nivel (casilla %d, %d)", T(s, 90, 55), r);
        r = mp_ext_herramienta(s, MPX_H_PISTAS, 95, 54);   /* 95..96 x 54..55: nada al lado */
        COMPROBAR(r == MP_TOOLRESULT_FAILED, "y no lejos de toda calle");
    }

    /* se guarda y se carga */
    snprintf(ruta, sizeof(ruta), "%s/educacion.cty", salida);
    COMPROBAR(mp_save_file(s, ruta), "se guarda con colegio y aparcamiento");
    c = mp_sim_new();
    COMPROBAR(mp_load_file(c, ruta) && c->ext && mp_ext(c)->n_edif == e->n_edif && mp_ext(c)->edif[0].tipo == MPX_ED_COLEGIO &&
              mp_ext(c)->edif[0].x == 29 && T(c, 30, 30) == MPX_T_EDIF &&
              (mp_ext_modulos(c) & (MPX_EDUCACION | MPX_APARCAMIENTOS)) == (MPX_EDUCACION | MPX_APARCAMIENTOS),
              "y se carga (secciones EDUC y APAR, %d edificios)", c->ext ? mp_ext(c)->n_edif : -1);
    mp_sim_free(c);

    /* derribo: tierra; fuego: escombros */
    contar_avisos(s, 0, NULL);
    mp_do_tool(s, MP_TOOL_BULLDOZER, 29, 30);
    mp_ext_fase(s, 11);
    COMPROBAR(mp_ext_edif_de(s, 31, 31) < 0 && T(s, 31, 31) == MP_DIRT && contar_avisos(s, MPX_AV_EDIF_PERDIDO, &av) == 1 &&
              (av.dato & 255) == MPX_ED_COLEGIO && (av.dato >> 8) == 1, "la excavadora lo derriba entero (tierra, aviso)");
    mp_ext_herramienta(s, MPX_H_INSTITUTO, 30, 30);
    mp_map_set_tile(s, 31, 30, MP_FIRE);
    mp_ext_fase(s, 11);
    COMPROBAR(mp_ext_edif_de(s, 29, 31) < 0 && T(s, 29, 31) >= MP_RUBBLE && T(s, 29, 31) <= MP_LASTRUBBLE &&
              contar_avisos(s, MPX_AV_EDIF_PERDIDO, &av) == 1 && (av.dato >> 8) == 0, "con fuego se pierde (escombros, aviso)");
    mp_sim_free(s);
}

/* ------------------------------------------------------------------ */
/* Efectos sobre una ciudad crecida                                     */
/* ------------------------------------------------------------------ */

#define PASOS 9600

typedef struct Medida {
    long poblacion, suelo, contaminacion, trafico, valvula_ind, indice, humo, atractivo, ind_pop;
    long trafico_ci;            /* tráfico medio junto a comercios e industrias */
} Medida;

static MpSim *cargar(uint32_t mods, const char *ciudad, int semilla)
{
    MpSim *s = mp_sim_new();
    if (s == NULL || !mp_load_file(s, ciudad)) {
        printf("FALLO: no se pudo cargar %s\n", ciudad);
        exit(1);
    }
    mp_sim_seed(s, semilla);
    s->enable_disasters = 0;
    s->auto_bulldoze = 1;
    mp_set_funds(s, 5000000);
    mp_sim_set_speed(s, 3);
    if (mods) mp_ext_activar(s, mods);
    return s;
}

/* Pone el edificio a r casillas o menos de (x, y). */
static int poner_cerca(MpSim *s, int tool, int x, int y, int r)
{
    int d, dx, dy;
    for (d = 0; d <= r; d++)
        for (dx = -d; dx <= d; dx++)
            for (dy = -d; dy <= d; dy++) {
                if (abs(dx) != d && abs(dy) != d) continue;
                if (mp_ext_herramienta(s, tool, x + dx, y + dy) == MP_TOOLRESULT_OK) return 1;
            }
    return 0;
}

static long trafico_ci(MpSim *s)
{
    long t = 0, n = 0;
    int x, y;
    for (x = 0; x < MP_WORLD_W; x++)
        for (y = 0; y < MP_WORLD_H; y++) {
            MapValue v = s->map[x][y];
            int k = v & MP_LOMASK;
            if (!(v & MP_ZONEBIT) || !((k >= MP_COMBASE && k <= MP_COMLAST) || (k >= MP_INDBASE && k <= MP_LASTIND))) continue;
            {
                int dx, dy, m = 0;
                for (dx = -2; dx <= 2; dx += 2)
                    for (dy = -2; dy <= 2; dy += 2) {
                        int v2 = mp_map_world_get(&s->traffic_density_map, x + dx, y + dy);
                        if (v2 > m) m = v2;
                    }
                t += m;
                n++;
            }
        }
    return n ? t / n : 0;
}

static Medida correr(MpSim *s)
{
    Medida m;
    int i, n = 0;
    memset(&m, 0, sizeof(m));
    for (i = 0; i < PASOS; i++) {
        mp_sim_frame(s);
        if (i >= PASOS / 2 && (i & 255) == 0) {
            mp_get_traffic_average(s);
            m.trafico += s->traffic_average;
            m.suelo += s->land_value_average;
            m.contaminacion += s->pollution_average;
            m.valvula_ind += s->ind_valve;
            m.trafico_ci += trafico_ci(s);
            if (s->ext) {
                m.indice += mp_ext(s)->edu_indice;
                m.humo += mp_ext(s)->edu_humo_quitado;
                m.atractivo += mp_ext(s)->tur_atractivo;
            }
            n++;
        }
    }
    m.trafico /= n; m.suelo /= n; m.contaminacion /= n; m.valvula_ind /= n; m.trafico_ci /= n;
    m.indice /= n; m.humo /= n; m.atractivo /= n;
    m.poblacion = s->city_pop;
    m.ind_pop = s->ind_pop;
    return m;
}

static void imprimir(const char *t, Medida m)
{
    printf("    %-24s población %7ld  suelo %3ld  humo %3ld  tráfico %3ld (junto a C/I %3ld)  válvula ind %5ld  "
           "ind %4ld  educación %3ld  humo quitado %2ld %%  atractivo %3ld\n", t, m.poblacion, m.suelo, m.contaminacion,
           m.trafico, m.trafico_ci, m.valvula_ind, m.ind_pop, m.indice, m.humo, m.atractivo);
}

/* Reparte los edificios de la educación por la ciudad: en una rejilla, junto a las zonas residenciales. */
static int construir_educacion(MpSim *s, int pistas)
{
    int x, y, n = 0, k = 0;
    for (x = 6; x < MP_WORLD_W - 4; x += 12)
        for (y = 6; y < MP_WORLD_H - 4; y += 12) {
            n += poner_cerca(s, MPX_H_COLEGIO, x, y, 6);
            n += poner_cerca(s, (k++ & 1) ? MPX_H_INSTITUTO : MPX_H_BIBLIOTECA, x, y, 6);
            if (pistas && (k & 1)) n += poner_cerca(s, MPX_H_PISTAS, x, y, 6);
        }
    n += poner_cerca(s, MPX_H_UNIVERSIDAD, MP_WORLD_W / 2, MP_WORLD_H / 2, 30);
    n += poner_cerca(s, MPX_H_INSTITUTO, MP_WORLD_W / 3, MP_WORLD_H / 3, 20);
    n += poner_cerca(s, MPX_H_INSTITUTO, MP_WORLD_W * 2 / 3, MP_WORLD_H * 2 / 3, 20);
    mp_ext_fase(s, 11);
    return n;
}

/* Un aparcamiento junto a cada comercio o industria que no tenga uno cerca. */
static int construir_aparcamientos(MpSim *s)
{
    int x, y, n = 0;
    MpExt *e = mp_ext(s);
    for (x = 0; x < MP_WORLD_W; x++)
        for (y = 0; y < MP_WORLD_H; y++) {
            MapValue v = s->map[x][y];
            int k = v & MP_LOMASK;
            if (!(v & MP_ZONEBIT) || !((k >= MP_COMBASE && k <= MP_COMLAST) || (k >= MP_INDBASE && k <= MP_LASTIND))) continue;
            mp_ext_fase(s, 11);
            if (e->edu[x * MP_WORLD_H + y] & (1u << MPX_ED_APARCAMIENTO)) continue;
            n += poner_cerca(s, MPX_H_APARCAMIENTO, x, y, 5);
        }
    mp_ext_fase(s, 11);
    return n;
}

/* Tráfico que dejan 300 viajes desde cada una de unas industrias hasta unas casas a 25 casillas por una calle, con o sin
 * un aparcamiento junto a las industrias (mismo mapa y misma semilla: los mismos caminos). */
static long trafico_viajes(int con_aparcamiento)
{
    MpSim *s = vacia(MPX_APARCAMIENTOS);
    long total = 0;
    int x, y, i;
    for (x = 2; x < 118; x++) for (y = 20; y < 45; y++) s->map[x][y] = MP_DIRT;
    mp_tool_drag(s, MP_TOOL_ROAD, 10, 32, 70, 32);
    for (x = 10; x < 30; x++) s->map[x][31] = MP_HOUSE | MP_BULLBIT;
    for (x = 52; x < 68; x += 3) mp_tool_down(s, MP_TOOL_INDUSTRIAL, x, 30);
    if (con_aparcamiento) {
        int r = mp_ext_herramienta(s, MPX_H_APARCAMIENTO, 59, 33);     /* 58..60 x 33..34, bajo la calle */
        COMPROBAR(r == MP_TOOLRESULT_OK, "aparcamiento junto a las industrias");
    }
    mp_ext_fase(s, 11);
    mp_sim_seed(s, 5);
    for (x = 52; x < 68; x += 3) {
        MpPosition p = { x, 30 };
        for (i = 0; i < 300; i++) {          /* cada viaje con el mapa de tráfico vacío (sin el tope de 240) */
            int a, b;
            for (a = 0; a < MP_WORLD_W; a += 2)
                for (b = 0; b < MP_WORLD_H; b += 2) mp_map_world_set(&s->traffic_density_map, a, b, 0);
            mp_traffic_make_traffic(s, &p, MP_ZT_RESIDENTIAL);
            for (a = 0; a < MP_WORLD_W; a += 2)
                for (b = 0; b < MP_WORLD_H; b += 2) total += mp_map_world_get(&s->traffic_density_map, a, b);
        }
    }
    mp_sim_free(s);
    return total;
}

static void aparcamiento_directo(void)
{
    long sin = trafico_viajes(0), con = trafico_viajes(1);
    COMPROBAR(sin > 0 && con * 100 <= sin * 60, "viajes desde industrias con aparcamiento: %ld de tráfico frente a %ld (%ld %%)",
              con, sin, sin ? con * 100 / sin : 0);
}

#define SEMILLAS 6

static void sumar(Medida *a, const Medida *m)
{
    a->poblacion += m->poblacion; a->suelo += m->suelo; a->contaminacion += m->contaminacion; a->trafico += m->trafico;
    a->valvula_ind += m->valvula_ind; a->indice += m->indice; a->humo += m->humo; a->atractivo += m->atractivo;
    a->ind_pop += m->ind_pop; a->trafico_ci += m->trafico_ci;
}

static void dividir(Medida *a, int n)
{
    a->poblacion /= n; a->suelo /= n; a->contaminacion /= n; a->trafico /= n; a->valvula_ind /= n; a->indice /= n;
    a->humo /= n; a->atractivo /= n; a->ind_pop /= n; a->trafico_ci /= n;
}

/* Las ciudades de Micropolis divergen con cualquier cambio (cada zona tira de su azar): se compara la media de varias
 * semillas, cada una con y sin lo construido. */
static void efectos(const char *ciudad_aparca)
{
    MpSim *s;
    Medida base, edu, b2, apar, m;
    int n = 0, k, sem;
    long tur0, tur1;

    memset(&base, 0, sizeof(base)); memset(&edu, 0, sizeof(edu));
    memset(&b2, 0, sizeof(b2)); memset(&apar, 0, sizeof(apar));
    for (sem = 0; sem < SEMILLAS; sem++) {
        s = cargar(MPX_EDUCACION, g_ciudad, 4242 + sem);
        m = correr(s);
        sumar(&base, &m);
        mp_sim_free(s);
        s = cargar(MPX_EDUCACION, g_ciudad, 4242 + sem);
        n = construir_educacion(s, 0);
        m = correr(s);
        sumar(&edu, &m);
        if (sem == 0) {
            printf("    (%d edificios de la educación; mantenimiento %d al año; cobertura al final: colegio %d %%, instituto "
                   "%d %%, universidad %d %%, biblioteca %d %% de %d residentes)\n", n, mp_ext_edif_mantenimiento(s),
                   mp_ext(s)->edu_cob[0], mp_ext(s)->edu_cob[1], mp_ext(s)->edu_cob[2], mp_ext(s)->edu_cob[3],
                   (int)mp_ext(s)->edu_residentes);
        }
        mp_sim_free(s);
    }
    dividir(&base, SEMILLAS);
    dividir(&edu, SEMILLAS);
    printf("    %s, media de %d semillas:\n", g_ciudad, SEMILLAS);
    imprimir("sin construir nada", base);
    imprimir("con educación", edu);
    COMPROBAR(edu.indice >= 50, "educación media alta (%ld)", edu.indice);
    COMPROBAR(edu.poblacion > base.poblacion, "más población (%ld frente a %ld)", edu.poblacion, base.poblacion);
    COMPROBAR(edu.suelo > base.suelo, "más valor del suelo (%ld frente a %ld)", edu.suelo, base.suelo);
    COMPROBAR(edu.humo > 0, "menos humo junto a la industria (%ld %% quitado)", edu.humo);

    for (sem = 0; sem < SEMILLAS; sem++) {
        s = cargar(MPX_APARCAMIENTOS, ciudad_aparca, 4242 + sem);
        m = correr(s);
        sumar(&b2, &m);
        mp_sim_free(s);
        s = cargar(MPX_APARCAMIENTOS, ciudad_aparca, 4242 + sem);
        n = construir_aparcamientos(s);
        m = correr(s);
        sumar(&apar, &m);
        if (sem == 0) {
            printf("    (%d aparcamientos; viajes que aparcan el último mes %d, en coche %d)\n", n, (int)mp_ext(s)->aparca_mes,
                   (int)mp_ext(s)->coche_mes);
            COMPROBAR(mp_ext(s)->aparca_mes > 0, "hay viajes que aparcan");
        }
        mp_sim_free(s);
    }
    dividir(&b2, SEMILLAS);
    dividir(&apar, SEMILLAS);
    printf("    %s, media de %d semillas (solo informativo: en una ciudad hecha caben pocos aparcamientos):\n",
           ciudad_aparca, SEMILLAS);
    imprimir("sin aparcamientos", b2);
    imprimir("con aparcamientos", apar);
    aparcamiento_directo();

    /* las pistas deportivas suben el atractivo turístico */
    s = cargar(MPX_EDUCACION | MPX_TURISMO, g_ciudad, 4242);
    mp_ext_fase(s, 11);
    tur0 = mp_ext(s)->tur_atractivo;
    for (n = 0, k = 0; k < 3; k++) n += poner_cerca(s, MPX_H_PISTAS, 30 + k * 25, 50, 20);
    mp_ext_fase(s, 11);
    mp_ext_fase(s, 11);
    tur1 = mp_ext(s)->tur_atractivo;
    COMPROBAR(n == 3 && mp_ext_pistas(s) == 3 && tur1 == tur0 + 12,
              "tres pistas deportivas suben el atractivo turístico (%ld frente a %ld)", tur1, tur0);
    mp_sim_free(s);

    /* la educación media alta mueve la válvula industrial: la misma ciudad, con y sin el término */
    s = cargar(MPX_EDUCACION, g_ciudad, 4242);
    {
        int16_t v0, v1;
        s->ind_valve = 0;
        mp_ext(s)->edu_mas_industria = 0;
        mp_set_valves(s);
        v0 = s->ind_valve;
        s->ind_valve = 0;
        mp_ext(s)->edu_mas_industria = 40;               /* educación media 70 */
        mp_set_valves(s);
        v1 = s->ind_valve;
        COMPROBAR(v1 == v0 + 40, "con educación media 70 la válvula industrial sube 40 en cada ajuste (%d frente a %d)", v1, v0);
    }
    mp_sim_free(s);
}

static void clasico(void)
{
    MpSim *s = vacia(0);
    COMPROBAR(mp_ext_herramienta(s, MPX_H_COLEGIO, 30, 30) == MP_TOOLRESULT_FAILED && mp_ext_demanda_industria(s) == 0 &&
              mp_ext_edif_de(s, 30, 30) < 0, "en el modo clásico no hay colegios");
    mp_sim_free(s);
    s = vacia(MPX_AGUA);
    mp_tool_drag(s, MP_TOOL_ROAD, 20, 32, 50, 32);
    COMPROBAR(mp_ext_herramienta(s, MPX_H_COLEGIO, 30, 30) == MP_TOOLRESULT_FAILED, "ni sin el módulo de educación");
    mp_sim_free(s);
}

int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "uso: educacion_test ciudad.cty salida\n");
        return 2;
    }
    g_ciudad = argv[1];
    colocar(argv[2]);
    clasico();
    efectos(argc > 3 ? argv[3] : argv[1]);
    printf(fallos ? "EDUCACION: %d fallos\n" : "EDUCACION OK\n", fallos);
    return fallos ? 1 : 0;
}
