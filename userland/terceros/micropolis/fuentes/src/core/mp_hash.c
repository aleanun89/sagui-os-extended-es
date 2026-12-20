/* mp_hash.c
 *
 * Micropolis C -- huella del estado del simulador.
 *
 * Se usa en el harness diferencial: si dos motores producen la misma
 * huella tras las mismas operaciones, se consideran equivalentes.
 */

#include "mp_sim.h"

#include <string.h>

#define MP_FNV_OFFSET 1469598103934665603ULL
#define MP_FNV_PRIME  1099511628211ULL

static uint64_t fnv_u64(uint64_t h, uint64_t v)
{
    int i;

    for (i = 0; i < 8; i++) {
        h ^= (v & 0xffu);
        h *= MP_FNV_PRIME;
        v >>= 8;
    }
    return h;
}

uint64_t mp_state_hash(const MpSim *sim)
{
    uint64_t h = MP_FNV_OFFSET;
    int32_t x, y;

    if (sim == NULL) {
        return 0;
    }

    /* El mapa de tiles: es la parte del estado mas reveladora. */
    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            h = fnv_u64(h, (uint64_t)sim->map[x][y]);
        }
    }

    /* Contadores y economia. */
    h = fnv_u64(h, (uint64_t)(uint32_t)sim->phase_cycle);
    h = fnv_u64(h, (uint64_t)(uint32_t)sim->sim_cycle);
    h = fnv_u64(h, (uint64_t)(uint32_t)sim->speed_cycle);
    h = fnv_u64(h, (uint64_t)(uint32_t)sim->city_time);
    h = fnv_u64(h, (uint64_t)(uint32_t)sim->next_random);
    h = fnv_u64(h, (uint64_t)(uint32_t)sim->total_funds);
    h = fnv_u64(h, (uint64_t)(uint32_t)sim->city_tax);
    h = fnv_u64(h, (uint64_t)(uint32_t)sim->res_pop);
    h = fnv_u64(h, (uint64_t)(uint32_t)sim->com_pop);
    h = fnv_u64(h, (uint64_t)(uint32_t)sim->ind_pop);
    h = fnv_u64(h, (uint64_t)(uint32_t)sim->total_pop);

    /* Mapas de densidad (bloques de 2 y 4 celdas). */
    {
        const MpMap *maps[6];
        size_t i;

        maps[0] = &sim->population_density_map;
        maps[1] = &sim->traffic_density_map;
        maps[2] = &sim->pollution_density_map;
        maps[3] = &sim->land_value_map;
        maps[4] = &sim->crime_rate_map;
        maps[5] = &sim->terrain_density_map;

        for (i = 0; i < sizeof(maps) / sizeof(maps[0]); i++) {
            int32_t count = maps[i]->w * maps[i]->h;
            int32_t j;

            for (j = 0; j < count; j++) {
                h = fnv_u64(h, (uint64_t)(uint16_t)maps[i]->data[j]);
            }
        }
    }

    return h;
}
