/* scen_cols.c
 *
 * Sonda de diagnostico (lado C): replica la cadena de `mp_load_scenario()`
 * paso a paso y ejecuta el barrido del mapa FILA A FILA, imprimiendo el
 * estado del PRNG y el vecindario 3x3 de cada tile tras procesarlo.
 *
 * El barrido usa las funciones REALES del motor (`mp_do_road`, `mp_do_zone`,
 * `mp_do_rail`, `mp_do_fire`...), replicando solo el reparto de
 * `mp_map_scan()`, que ya se verifico linea a linea. Una segunda pasada usa
 * `mp_map_scan()` original y sirve de autocomprobacion.
 *
 * Se compara con tests/scen_cols.cpp (referencia C++) para localizar la FILA
 * exacta en la que divergen los dos motores.
 *
 * Uso: ./mp_scen_cols_c <numero_de_escenario>
 */

#include "mp_sim.h"
#include "mp_budget.h"
#include "mp_disaster.h"
#include "mp_fileio.h"
#include "mp_power.h"
#include "mp_scan.h"
#include "mp_simulate.h"
#include "mp_tool.h"
#include "mp_update.h"
#include "mp_util.h"
#include "mp_zone.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t fnv_init(void)
{
    return 1469598103934665603ULL;
}

static uint64_t fnv_add_u64(uint64_t h, uint64_t v)
{
    int i;

    for (i = 0; i < 8; i++) {
        h ^= (v & 0xffu);
        h *= 1099511628211ULL;
        v >>= 8;
    }
    return h;
}

static uint64_t hash_tiles(const MpSim *sim)
{
    uint64_t h = fnv_init();
    int32_t x, y;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            h = fnv_add_u64(h, (uint64_t)sim->map[x][y]);
        }
    }
    return h;
}

static uint64_t hash_map(const MpMap *m)
{
    uint64_t h = fnv_init();
    int32_t x, y;

    for (x = 0; x < m->w; x++) {
        for (y = 0; y < m->h; y++) {
            h = fnv_add_u64(h, (uint64_t)(uint32_t)(int32_t)m->data[x * m->h + y]);
        }
    }
    return h;
}

/**
 * Procesa UN tile del mapa, igual que hace `mp_map_scan()`.
 *
 * Reproduce el reparto de `Micropolis::mapScan()` (simulate.cpp:929) usando
 * las funciones reales del motor.
 */
static void scan_row(MpSim *sim, int32_t x, int32_t y)
{
    MapValue map_val = mp_map_get_tile(sim, x, y);

    if (map_val == MP_DIRT) {
        return;
    }

    MapTile tile = (MapTile)(map_val & MP_LOMASK); /* Mask off status bits */

    if (tile < MP_FLOOD) {
        return;
    }

    MpPosition pos = { x, y };

    if (tile < MP_ROADBASE) {

        if (tile >= MP_FIREBASE) {
            sim->fire_pop++;
            if (!(mp_get_random16(sim) & 3)) {
                mp_do_fire(sim, &pos);    /* 1 in 4 times */
            }
            return;
        }

        if (tile < MP_RADTILE) {
            mp_do_flood(sim, &pos);
        } else {
            mp_do_rad_tile(sim, &pos);
        }

        return;
    }

    if (sim->new_power && (map_val & MP_CONDBIT)) {
        mp_set_zone_power(sim, &pos);
    }

    if (tile >= MP_ROADBASE && tile < MP_POWERBASE) {
        mp_do_road(sim, &pos);
        return;
    }

    if (map_val & MP_ZONEBIT) { /* process Zones */
        mp_do_zone(sim, &pos);
        return;
    }

    if (tile >= MP_RAILBASE && tile < MP_RESBASE) {
        mp_do_rail(sim, &pos);
        return;
    }

    if (tile >= MP_SOMETINYEXP && tile <= MP_LASTTINYEXP) {
        /* clear AniRubble */
        mp_map_set_tile(sim, x, y, mp_random_rubble(sim));
    }
}

int main(int argc, char **argv)
{
    MpSim *sim;
    int32_t scenario = 1;
    const char *fname = "snro.111";
    const char *name = "Dullsville";
    int32_t city_time = 2;
    int32_t funds = 5000;
    int32_t x, y;

    static uint16_t copia[MP_WORLD_TILES];

    if (argc > 1) {
        scenario = (int32_t)atoi(argv[1]);
    }

    switch (scenario) {
        case 1: fname = "snro.111"; name = "Dullsville"; city_time = 2; funds = 5000; break;
        case 2: fname = "snro.222"; name = "San Francisco"; city_time = 290; funds = 20000; break;
        case 3: fname = "snro.333"; name = "Hamburg"; city_time = 2114; funds = 20000; break;
        case 4: fname = "snro.444"; name = "Bern"; city_time = 3122; funds = 20000; break;
        case 5: fname = "snro.555"; name = "Tokyo"; city_time = 2738; funds = 20000; break;
        case 6: fname = "snro.666"; name = "Detroit"; city_time = 3458; funds = 20000; break;
        case 7: fname = "snro.777"; name = "Boston"; city_time = 5282; funds = 20000; break;
        case 8: fname = "snro.888"; name = "Rio de Janeiro"; city_time = 7058; funds = 20000; break;
        default: break;
    }

    sim = mp_sim_new();

    if (sim == NULL) {
        fprintf(stderr, "No se pudo crear el simulador\n");
        return 2;
    }

    /* --- Cadena de `mp_load_scenario()` --- */
    mp_set_clean_city_name(sim, name);
    mp_set_game_level(sim, MP_LEVEL_EASY);
    sim->scenario = scenario;
    sim->city_time = city_time;
    mp_set_funds(sim, funds);
    mp_sim_set_speed(sim, 3);
    mp_set_city_tax(sim, 7);

    mp_load_file_dir(sim, fname, "../MicropolisCore/res");

    mp_init_will_stuff(sim);
    mp_init_funding_level(sim);
    mp_update_funds(sim);
    mp_invalidate_maps(sim);
    sim->init_sim_load = 1;
    sim->do_initial_eval = 0;

    /* --- `mp_do_sim_init()` desglosado --- */
    sim->phase_cycle = 0;
    sim->sim_cycle = 0;
    mp_sim_load_init(sim);
    mp_set_valves(sim);
    mp_clear_census(sim);

    memcpy(copia, sim->map_base, sizeof(copia));
    uint32_t rand_inicial = sim->next_random;

    printf("PRE %u\n", (uint32_t)sim->next_random);
    printf("STATE totalPop=%d resPop=%d comPop=%d indPop=%d\n",
           (int32_t)sim->total_pop, (int32_t)sim->res_pop,
           (int32_t)sim->com_pop, (int32_t)sim->ind_pop);
    printf("STATE resValve=%d comValve=%d indValve=%d\n",
           (int32_t)sim->res_valve, (int32_t)sim->com_valve,
           (int32_t)sim->ind_valve);
    printf("STATE crimeRamp=%d pollutionRamp=%d landValueAverage=%d\n",
           (int32_t)sim->crime_ramp, (int32_t)sim->pollution_ramp,
           (int32_t)sim->land_value_average);
    printf("STATE crimeAverage=%d pollutionAverage=%d gameLevel=%d\n",
           (int32_t)sim->crime_average, (int32_t)sim->pollution_average,
           (int32_t)sim->game_level);
    printf("STATE cityClass=%d cityScore=%d externalMarket=%f newPower=%d\n",
           (int32_t)sim->city_class, (int32_t)sim->city_score,
           (double)sim->external_market, (int32_t)sim->new_power);
    printf("STATE resPop=%d cityTime=%d simCycle=%d phaseCycle=%d\n",
           (int32_t)sim->res_pop, (int32_t)sim->city_time,
           (int32_t)sim->sim_cycle, (int32_t)sim->phase_cycle);

    /* --- Pasada 1: barrido fila a fila con las funciones reales --- */
    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            int32_t dx, dy;

            scan_row(sim, x, y);

            printf("R %d %d %u |", (int)x, (int)y,
                   (uint32_t)sim->next_random);
            for (dy = -1; dy <= 1; dy++) {
                for (dx = -1; dx <= 1; dx++) {
                    int32_t xx = x + dx;
                    int32_t yy = y + dy;
                    unsigned v = 0;

                    if (xx >= 0 && xx < MP_WORLD_W &&
                        yy >= 0 && yy < MP_WORLD_H) {
                        v = (unsigned)mp_map_get_tile(sim, xx, yy);
                    }
                    printf(" %u", v);
                }
                printf(" |");
            }
            printf("\n");
        }
        printf("COL %d %u %016llx %016llx\n", (int)x,
               (uint32_t)sim->next_random,
               (unsigned long long)hash_tiles(sim),
               (unsigned long long)hash_map(&sim->traffic_density_map));
    }

    /* --- Pasada 2: `mp_map_scan()` original (autocomprobacion) --- */
    memcpy(sim->map_base, copia, sizeof(copia));
    sim->next_random = rand_inicial;

    for (x = 0; x < MP_WORLD_W; x++) {
        mp_map_scan(sim, x, x + 1);
        printf("COL2 %d %u %016llx %016llx\n", (int)x,
               (uint32_t)sim->next_random,
               (unsigned long long)hash_tiles(sim),
               (unsigned long long)hash_map(&sim->traffic_density_map));
    }

    mp_do_power_scan(sim);
    sim->new_power = 1;
    mp_pollution_terrain_land_value_scan(sim);
    mp_crime_scan(sim);
    mp_population_density_scan(sim);
    mp_fire_analysis(sim);

    printf("POST %u\n", (uint32_t)sim->next_random);

    mp_sim_free(sim);

    return 0;
}
