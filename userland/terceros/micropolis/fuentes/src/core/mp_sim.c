/* mp_sim.c
 *
 * Micropolis C -- ciclo de vida del simulador.
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/micropolis.cpp (init/destroy),
 * allocate.cpp (initMapArrays/destroyMapArrays) y main.cpp (simInit).
 */

#include "mp_sim.h"
#include "mp_sprite.h"

#include "mp_budget.h"
#include "mp_disaster.h"
#include "mp_evaluate.h"
#include "mp_message.h"
#include "mp_power.h"
#include "mp_scan.h"
#include "mp_simulate.h"
#include "mp_update.h"
#include "mp_ext.h"

#include <stdlib.h>
#include <string.h>

/** Longitud del historial de 120 anos (480 muestras). */
#define MP_HISTORY_LENGTH 480

/** Longitud del historial auxiliar (240 muestras). */
#define MP_MISC_HISTORY_LENGTH 240

static void init_history(int16_t **hist, int32_t length)
{
    if (*hist != NULL) {
        free(*hist);
    }
    *hist = (int16_t *)calloc((size_t)length, sizeof(int16_t));
}

int mp_mundo_w = MP_WORLD_CLASICO_W;
int mp_mundo_h = MP_WORLD_CLASICO_H;

/* Crea (o rehace con el tamano actual del mundo) los mapas auxiliares. El ultimo parametro indica si el mapa original
 * es de tipo `Byte` (8 bits, con truncado observable) o `short` (16 bits). */
static int mp_sim_mapas_aux(MpSim *sim)
{
    MpMap *m[] = { &sim->population_density_map, &sim->traffic_density_map, &sim->pollution_density_map,
                   &sim->land_value_map, &sim->crime_rate_map, &sim->terrain_density_map, &sim->temp_map1,
                   &sim->temp_map2, &sim->temp_map3, &sim->power_grid_map, &sim->rate_of_growth_map,
                   &sim->fire_station_map, &sim->fire_station_effect_map, &sim->police_station_map,
                   &sim->police_station_effect_map, &sim->com_rate_map };
    static const int8_t bloque[] = { 2, 2, 2, 2, 2, 4, 2, 2, 4, 1, 8, 8, 8, 8, 8, 8 };
    static const int8_t byte[] = { 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0 };
    int i;

    for (i = 0; i < (int)(sizeof(m) / sizeof(m[0])); i++) {
        mp_map_free(m[i]);
        if (mp_map_init(m[i], bloque[i], 0, byte[i]) != 0) {
            return -1;
        }
    }
    return 0;
}

int mp_sim_tamano(MpSim *sim, int w, int h)
{
    int i;

    /* multiplos de 8, salvo el clasico (100 de alto) */
    if (!(w == MP_WORLD_CLASICO_W && h == MP_WORLD_CLASICO_H) && ((w & 7) || (h & 7))) {
        return -1;
    }
    if (w < MP_WORLD_MIN_W || h < MP_WORLD_MIN_H || w > MP_WORLD_MAX_W || h > MP_WORLD_MAX_H) {
        return -1;
    }
    if (w == mp_mundo_w && h == mp_mundo_h && w == sim->mundo_w && h == sim->mundo_h) {
        return 0;
    }
    mp_mundo_w = w;
    mp_mundo_h = h;
    memset(sim->map, 0, sizeof(sim->map));
    memset(sim->map_base, 0, MP_WORLD_MAX_TILES * sizeof(uint16_t));
    for (i = 0; i < w; i++) {
        sim->map[i] = sim->map_base + (i * h);
    }
    sim->mundo_w = w;
    sim->mundo_h = h;
    return mp_sim_mapas_aux(sim);
}

MpSim *mp_sim_new(void)
{
    MpSim *sim;
    int32_t i;

    sim = (MpSim *)calloc(1, sizeof(MpSim));
    if (sim == NULL) {
        return NULL;
    }

    /* --- Mapa de tiles --- */
    /* D666: el mapa se reserva con el tamano maximo; `mp_sim_tamano` solo cambia como se recorre. */
    sim->map_base = (uint16_t *)calloc(MP_WORLD_MAX_TILES, sizeof(uint16_t));
    if (sim->map_base == NULL) {
        free(sim);
        return NULL;
    }
    for (i = 0; i < MP_WORLD_W; i++) {
        sim->map[i] = sim->map_base + (i * MP_WORLD_H);
    }
    sim->mundo_w = MP_WORLD_W;
    sim->mundo_h = MP_WORLD_H;

    if (mp_sim_mapas_aux(sim) != 0) {
        mp_sim_free(sim);
        return NULL;
    }

    /* --- Historiales --- */
    init_history(&sim->res_hist, MP_HISTORY_LENGTH);
    init_history(&sim->com_hist, MP_HISTORY_LENGTH);
    init_history(&sim->ind_hist, MP_HISTORY_LENGTH);
    init_history(&sim->money_hist, MP_HISTORY_LENGTH);
    init_history(&sim->pollution_hist, MP_HISTORY_LENGTH);
    init_history(&sim->crime_hist, MP_HISTORY_LENGTH);
    init_history(&sim->misc_hist, MP_MISC_HISTORY_LENGTH);

    mp_sim_init(sim);

    return sim;
}

void mp_sim_free(MpSim *sim)
{
    if (sim == NULL) {
        return;
    }

    if (sim->map_base != NULL) {
        free(sim->map_base);
        sim->map_base = NULL;
    }
    memset(sim->map, 0, sizeof(sim->map));

    mp_map_free(&sim->population_density_map);
    mp_map_free(&sim->traffic_density_map);
    mp_map_free(&sim->pollution_density_map);
    mp_map_free(&sim->land_value_map);
    mp_map_free(&sim->crime_rate_map);
    mp_map_free(&sim->terrain_density_map);
    mp_map_free(&sim->temp_map1);
    mp_map_free(&sim->temp_map2);
    mp_map_free(&sim->temp_map3);
    mp_map_free(&sim->power_grid_map);
    mp_map_free(&sim->rate_of_growth_map);
    mp_map_free(&sim->fire_station_map);
    mp_map_free(&sim->fire_station_effect_map);
    mp_map_free(&sim->police_station_map);
    mp_map_free(&sim->police_station_effect_map);
    mp_map_free(&sim->com_rate_map);

    mp_aux_free(sim);
    mp_ext_desactivar(sim);    /* D664: modulos de ampliacion */

    free(sim->res_hist);
    free(sim->com_hist);
    free(sim->ind_hist);
    free(sim->money_hist);
    free(sim->pollution_hist);
    free(sim->crime_hist);
    free(sim->misc_hist);

    free(sim);
}

/**
 * Calcula los maximos de los histogramas (port de
 * `Micropolis::initGraphMax`, graph.cpp).
 *
 * `initWillStuff()` la llama justo despues de `randomlySeedRandom()`. Los
 * histogramas del port se reservan con `calloc`, asi que aqui todos los
 * maximos valen 0; aun asi se replica el algoritmo para que el estado sea
 * el mismo que en el original (que ademas pone a cero los valores
 * negativos).
 *
 * @param sim Simulador.
 */
static void mp_sim_init_graph_max(MpSim *sim)
{
    int32_t x;

    sim->res_hist10_max = 0;
    sim->com_hist10_max = 0;
    sim->ind_hist10_max = 0;

    for (x = 118; x >= 0; x--) {

        if (sim->res_hist[x] < 0) {
            sim->res_hist[x] = 0;
        }
        if (sim->com_hist[x] < 0) {
            sim->com_hist[x] = 0;
        }
        if (sim->ind_hist[x] < 0) {
            sim->ind_hist[x] = 0;
        }

        sim->res_hist10_max = MP_MAX(sim->res_hist10_max, sim->res_hist[x]);
        sim->com_hist10_max = MP_MAX(sim->com_hist10_max, sim->com_hist[x]);
        sim->ind_hist10_max = MP_MAX(sim->ind_hist10_max, sim->ind_hist[x]);
    }

    sim->graph10_max = MP_MAX(sim->res_hist10_max,
                              MP_MAX(sim->com_hist10_max,
                                     sim->ind_hist10_max));

    sim->res_hist120_max = 0;
    sim->com_hist120_max = 0;
    sim->ind_hist120_max = 0;

    for (x = 238; x >= 120; x--) {

        if (sim->res_hist[x] < 0) {
            sim->res_hist[x] = 0;
        }
        if (sim->com_hist[x] < 0) {
            sim->com_hist[x] = 0;
        }
        if (sim->ind_hist[x] < 0) {
            sim->ind_hist[x] = 0;
        }

        sim->res_hist120_max = MP_MAX(sim->res_hist120_max,
                                      sim->res_hist[x]);
        sim->com_hist120_max = MP_MAX(sim->com_hist120_max,
                                      sim->com_hist[x]);
        sim->ind_hist120_max = MP_MAX(sim->ind_hist120_max,
                                      sim->ind_hist[x]);
    }

    sim->graph120_max = MP_MAX(sim->res_hist120_max,
                               MP_MAX(sim->com_hist120_max,
                                      sim->ind_hist120_max));
}

/**
 * Prepara el simulador para una partida nueva (o para cargar una ciudad).
 *
 * Port de `Micropolis::initWillStuff()` (initialize.cpp:76).
 *
 * La cadena del original es:
 *
 *     Micropolis::Micropolis() -> init() -> simInit() -> initWillStuff()
 *
 * `initWillStuff()` es la UNICA implementacion de esta secuencia: la usan
 * `mp_sim_init()` (ciudad nueva) y `fileio.cpp` (cargar una ciudad o un
 * escenario).
 */
void mp_init_will_stuff(MpSim *sim)
{
    /* La semilla es aleatoria por diseno: el original hace lo mismo
     * (`randomlySeedRandom()`), asi que el estado tras `mp_sim_new()` no
     * es reproducible. El harness siempre re-siembra con `mp_sim_seed()`. */
    mp_randomly_seed_random(sim);

    mp_sim_init_graph_max(sim);

    /* `destroyAllSprites()`. */
    mp_sprite_destroy_all(sim);

    sim->road_effect = MP_MAX_ROAD_EFFECT;
    sim->police_effect = MP_MAX_POLICE_STATION_EFFECT;
    sim->fire_effect = MP_MAX_FIRE_STATION_EFFECT;
    sim->city_score = 500;
    sim->city_pop = -1;
    sim->city_time_last = -1;
    sim->city_year_last = -1;
    sim->city_month_last = -1;
    sim->total_funds_last = -1;
    sim->res_last = -999999;
    sim->com_last = -999999;
    sim->ind_last = -999999;
    sim->road_fund = 0;
    sim->police_fund = 0;
    sim->fire_fund = 0;
    sim->valve_flag = 1;
    sim->disaster_event = MP_SC_NONE;
    sim->tax_flag = 0;

    /* initWillStuff() limpia 12 mapas: TODOS menos powerGridMap (que limpia
     * init()) y menos tempMap1/2/3 (que el upstream no toca). */
    mp_map_clear(&sim->population_density_map);
    mp_map_clear(&sim->traffic_density_map);
    mp_map_clear(&sim->pollution_density_map);
    mp_map_clear(&sim->land_value_map);
    mp_map_clear(&sim->crime_rate_map);
    mp_map_clear(&sim->terrain_density_map);
    mp_map_clear(&sim->rate_of_growth_map);
    mp_map_clear(&sim->com_rate_map);
    mp_map_clear(&sim->police_station_map);
    mp_map_clear(&sim->police_station_effect_map);
    mp_map_clear(&sim->fire_station_map);
    mp_map_clear(&sim->fire_station_effect_map);

    /* `doNewGame()`: solo un callback al cliente. */

    /* --- doUpdateHeads() (update.cpp) ---
     * Al final de initWillStuff(). Con esto:
     *   - showValves() consume valveFlag y deja resLast/comLast/indLast a 0
     *   - updateDate() deja cityTimeLast = 12, cityYear = 1901,
     *     cityMonth = 0, cityYearLast = 1901 y cityMonthLast = 0
     *   - reallyUpdateFunds() no hace nada (mustUpdateFunds sigue a false)
     *   - updateOptions() consume mustUpdateOptions */
    mp_do_update_heads(sim);
}

void mp_sim_init(MpSim *sim)
{
    int32_t i;

    /* ================================================================
     * init() (micropolis.cpp:108)
     *
     * Valores por defecto de la clase `Micropolis`. Al final de `init()`
     * el original llama a `simInit()`, de modo que la cadena de llamadas
     * que hay que reproducir es:
     *
     *     Micropolis::Micropolis() -> init() -> simInit() -> initWillStuff()
     *
     * ================================================================ */

    /* --- Ciclos y tiempos (simInit) --- */
    sim->phase_cycle = 0;
    sim->sim_cycle = 0;
    sim->speed_cycle = 0;
    sim->city_time = 50;
    sim->starting_year = 1900;
    /* simInit() pone simSpeed = 3 pero termina con setSpeed(0). */
    sim->sim_speed = 0;
    sim->sim_speed_meta = 0;
    sim->sim_paused = 0;
    /* init() deja simPausedSpeed = 3 y simInit() no lo cambia. */
    sim->sim_paused_speed = 3;
    sim->init_sim_load = 2;
    /* init() deja doInitialEval = false; solo doSimInit() lo pone a true. */
    sim->do_initial_eval = 0;
    sim->sim_loops = 0;
    sim->sim_passes = 1;
    sim->sim_pass = 0;
    /* simInit() hace blinkFlag = 1. */
    sim->blink_flag = 1;

    /* --- Dinero y presupuesto ---
     * simInit() hace setFunds(5000) y despues setGameLevelFunds(LEVEL_EASY),
     * que deja los fondos en 20000. */
    sim->total_funds = 20000;
    sim->city_tax = 7;
    sim->city_tax_average = 0;
    sim->tax_fund = 0;
    sim->tax_flag = 0;
    sim->road_fund = 0;
    sim->police_fund = 0;
    sim->fire_fund = 0;
    sim->road_spend = 0;
    sim->police_spend = 0;
    sim->fire_spend = 0;
    /* `totalFundsLast = -1` lo deja initWillStuff() (que se llama mas abajo). */

    /* --- Poblacion --- */
    sim->res_pop = 0;
    sim->com_pop = 0;
    sim->ind_pop = 0;
    sim->total_pop = 0;
    sim->total_pop_last = 0;
    sim->res_zone_pop = 0;
    sim->com_zone_pop = 0;
    sim->ind_zone_pop = 0;
    sim->total_zone_pop = 0;

    /* --- Partida --- */
    sim->game_level = MP_LEVEL_EASY;
    sim->scenario = MP_SC_NONE;
    /* `disasterEvent = SC_NONE` lo deja initWillStuff() (mas abajo). */

    /* --- Evaluacion (init) --- */
    sim->city_score_delta = 0;
    sim->city_pop_delta = 0;
    sim->city_assessed_value = 0;
    sim->city_yes = 0;
    sim->city_class = MP_CC_VILLAGE;
    sim->traffic_average = 0;
    /* simInit() llama a changeEval(). */
    sim->eval_changed = 1;

    /* --- Efectos y valvulas (init) --- */
    sim->res_valve = 0;
    sim->com_valve = 0;
    sim->ind_valve = 0;
    /* `roadEffect`, `policeEffect`, `fireEffect`, `valveFlag`,
     * `resLast`/`comLast`/`indLast` y `cityTimeLast`/`cityYearLast`/
     * `cityMonthLast` los deja initWillStuff() (mas abajo). */
    sim->city_year = 0;
    sim->city_month = 0;

    /* --- Opciones --- */
    sim->enable_disasters = 1;
    sim->enable_sound = 1;
    sim->auto_budget = 1;
    sim->auto_bulldoze = 1;
    sim->auto_goto = 1;
    sim->do_animation = 1;
    sim->do_messages = 1;
    sim->do_notices = 1;
    /* init() los deja a false; simInit() y los setAutoXXX() los ponen a
     * true; initWillStuff() -> doUpdateHeads() -> updateOptions() vuelve a
     * dejar mustUpdateOptions a false (ver mas abajo). */
    sim->must_update_funds = 0;
    sim->must_update_options = 1;

    /* --- Generador pseudoaleatorio --- */
    sim->seed = 0;

    /* --- Niveles de generacion del terreno (defaults del original) --- */
    sim->terrain_tree_level = -1;
    sim->terrain_lake_level = -1;
    sim->terrain_curve_level = -1;
    sim->terrain_create_island = -1;

    /* --- Mapas limpios ---
     * init() limpia 13 mapas (los que no son tempMap1/2/3) e
     * initWillStuff() limpia 12 de ellos (sin powerGridMap). El resultado
     * neto es que quedan limpios todos menos tempMap1, tempMap2 y
     * tempMap3, que el upstream NO toca. Los 12 de initWillStuff() los
     * limpia mp_init_will_stuff(), mas abajo. */
    mp_map_clear(&sim->power_grid_map);

    /* --- Mapa de tiles: clearMap() (todo a DIRT, que es el tile 0) --- */
    for (i = 0; i < MP_WORLD_TILES; i++) {
        sim->map_base[i] = 0;
    }

    /* ================================================================
     * Cola de simInit(): initGraphs(), initFundingLevel(),
     * resetMapState(), resetEditorState(), clearMap(), initWillStuff(),
     * setFunds(5000), setGameLevelFunds(LEVEL_EASY), setSpeed(0) y
     * setPasses(1).
     * ================================================================ */

    /* --- initFundingLevel() (budget.cpp) --- */
    mp_init_funding_level(sim);

    /* --- initWillStuff() (initialize.cpp:76) --- */
    mp_init_will_stuff(sim);

    /* ================================================================
     * Cola de simInit(): setFunds(5000), setGameLevelFunds(LEVEL_EASY),
     * setSpeed(0) y setPasses(1).
     * ================================================================ */

    sim->total_funds = 20000;
    /* setFunds() llama a updateFunds(). */
    sim->must_update_funds = 1;
    sim->game_level = MP_LEVEL_EASY;
    sim->sim_speed = 0;
    sim->sim_speed_meta = 0;
    sim->sim_passes = 1;
    sim->sim_pass = 0;
}

void mp_sim_seed(MpSim *sim, int32_t seed)
{
    sim->seed = seed;
    mp_seed_random(sim, seed);
}

/* ------------------------------------------------------------------ */
/* Ciclo de simulacion                                                  */
/* ------------------------------------------------------------------ */

/**
 * Ciclos de 16 fases del simulador (simulate() del original).
 *
 * La estructura, el control de velocidad y el orden de las fases se
 * reproducen exactamente. Las fases cuyo modulo aun no esta portado
 * aparecen marcadas con PENDIENTE y son no-ops hasta que se porten.
 */
static void mp_simulate(MpSim *sim)
{
    static const int16_t speed_power_scan[3] = { 2, 4, 5 };
    static const int16_t speed_pollution_scan[3] = { 2, 7, 17 };
    static const int16_t speed_crime_scan[3] = { 1, 8, 18 };
    static const int16_t speed_population_scan[3] = { 1, 9, 19 };
    static const int16_t speed_fire_analysis[3] = { 1, 10, 20 };

    int32_t speed_index = mp_clamp32(sim->sim_speed - 1, 0, 2);

    if (sim->init_sim_load) {
        sim->phase_cycle = 0;
    } else {
        sim->phase_cycle &= 15;
    }

    switch (sim->phase_cycle) {

        case 0:
            if (++sim->sim_cycle > 1023) {
                sim->sim_cycle = 0;
            }

            if (sim->do_initial_eval) {
                sim->do_initial_eval = 0;
                mp_city_evaluation(sim);
            }

            sim->city_time++;
            sim->city_tax_average += sim->city_tax;

            if (!(sim->sim_cycle & 1)) {
                mp_set_valves(sim);
            }

            mp_clear_census(sim);

            break;

        case 1:
        case 2:
        case 3:
        case 4:
        case 5:
        case 6:
        case 7:
        case 8:

            /* Scan 1/8 of the map for each of the 8 phases 1..8 */
            mp_map_scan(sim, (sim->phase_cycle - 1) * MP_WORLD_W / 8,
                        sim->phase_cycle * MP_WORLD_W / 8);

            break;

        case 9:
            mp_censo_guardar(sim);          /* D674b: el recorrido del mapa ha terminado */
            if (sim->city_time % MP_CENSUS_FREQUENCY_10 == 0) {
                mp_take_10_census(sim);
            }

            if (sim->city_time % MP_CENSUS_FREQUENCY_120 == 0) {
                mp_take_120_census(sim);
            }

            if (sim->city_time % MP_TAX_FREQUENCY == 0) {
                mp_collect_tax(sim);
                mp_city_evaluation(sim);
            }

            break;

        case 10:

            if (!(sim->sim_cycle % 5)) {
                mp_dec_rate_of_growth_map(sim);
            }

            mp_dec_traffic_map(sim);

            mp_scan_set_map_flag(sim, MP_MAP_TYPE_TRAFFIC_DENSITY, 1);
            mp_scan_set_map_flag(sim, MP_MAP_TYPE_ROAD, 1);
            mp_scan_set_map_flag(sim, MP_MAP_TYPE_ALL, 1);
            mp_scan_set_map_flag(sim, MP_MAP_TYPE_RES, 1);
            mp_scan_set_map_flag(sim, MP_MAP_TYPE_COM, 1);
            mp_scan_set_map_flag(sim, MP_MAP_TYPE_IND, 1);
            mp_scan_set_map_flag(sim, MP_MAP_TYPE_DYNAMIC, 1);

            mp_send_messages(sim);

            break;

        case 11:

            if ((sim->sim_cycle % speed_power_scan[speed_index]) == 0) {
                mp_do_power_scan(sim);
                mp_scan_set_map_flag(sim, MP_MAP_TYPE_POWER, 1);
                sim->new_power = 1; /* post-release change */
            }

            break;

        case 12:

            if ((sim->sim_cycle % speed_pollution_scan[speed_index]) == 0) {
                mp_pollution_terrain_land_value_scan(sim);
            }

            break;

        case 13:

            if ((sim->sim_cycle % speed_crime_scan[speed_index]) == 0) {
                mp_crime_scan(sim);
            }

            break;

        case 14:

            if ((sim->sim_cycle % speed_population_scan[speed_index]) == 0) {
                mp_population_density_scan(sim);
            }

            break;

        case 15:
            if ((sim->sim_cycle % speed_fire_analysis[speed_index]) == 0) {
                mp_fire_analysis(sim);
            }
            mp_do_disasters(sim);
            break;

        default:
            break;
    }

    /* D664: modulos de ampliacion (no hace nada en el modo clasico). */
    if (sim->ext) {
        mp_ext_fase(sim, sim->phase_cycle);
    }

    sim->phase_cycle = (sim->phase_cycle + 1) & 15;
}

void mp_sim_set_speed(MpSim *sim, int32_t speed)
{
    if (speed < 0) {
        speed = 0;
    } else if (speed > 3) {
        speed = 3;
    }

    sim->sim_speed_meta = speed;

    if (sim->sim_paused) {
        sim->sim_paused_speed = sim->sim_speed_meta;
        speed = 0;
    }

    sim->sim_speed = speed;
}

/**
 * Repara una zona (port de `Micropolis::repairZone`).
 *
 * Los bucles van desplazados una posicion para compensar el tile central de
 * la zona.
 */
void mp_repair_zone(MpSim *sim, const MpPosition *pos, uint16_t z_cent,
                    int16_t z_size)
{
    uint16_t tile = (uint16_t)(z_cent - 2 - z_size);
    int16_t x, y;

    for (y = -1; y < z_size - 1; y++) {
        for (x = -1; x < z_size - 1; x++) {

            int32_t xx = pos->pos_x + x;
            int32_t yy = pos->pos_y + y;

            tile++;

            if (mp_test_bounds(xx, yy)) {

                MapValue map_value = sim->map[xx][yy];

                if (map_value & MP_ZONEBIT) {
                    continue;
                }

                if (map_value & MP_ANIMBIT) {
                    continue;
                }

                uint16_t map_tile = (uint16_t)(map_value & MP_LOMASK);

                if (map_tile < MP_RUBBLE || map_tile >= MP_ROADBASE) {
                    sim->map[xx][yy] = (MapValue)(tile | MP_CONDBIT |
                                                  MP_BURNBIT);
                }
            }
        }
    }
}

void mp_sim_frame(MpSim *sim)
{
    if (sim->sim_speed == 0) {
        return;
    }

    if (++sim->speed_cycle > 1023) {
        sim->speed_cycle = 0;
    }

    if (sim->sim_speed == 1 && (sim->speed_cycle % 5) != 0) {
        return;
    }

    if (sim->sim_speed == 2 && (sim->speed_cycle % 3) != 0) {
        return;
    }

    mp_simulate(sim);
}
