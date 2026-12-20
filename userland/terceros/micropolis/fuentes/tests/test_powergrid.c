/* test_powergrid.c
 *
 * Micropolis C -- prueba de los mapas por bloques.
 *
 * Comprueba la semantica de `MpMap` frente a la plantilla `Map<DATA,
 * BLKSIZE>` del original:
 *   - `map_get`/`map_set` trabajan en coordenadas de bloque.
 *   - `map_world_get`/`map_world_set` trabajan en coordenadas de mundo y
 *     dividen por el tamano de bloque.
 *   - las posiciones fuera del mapa devuelven el valor por defecto.
 *   - los mapas de tipo `Byte` truncan a 8 bits.
 */

#include "mp_sim.h"

#include <stdio.h>

static int failures;

static void check(int condition, const char *what)
{
    if (!condition) {
        printf("FALLO: %s\n", what);
        failures++;
    }
}

int main(void)
{
    MpSim *sim = mp_sim_new();

    if (sim == NULL) {
        printf("No se pudo crear el simulador\n");
        return 2;
    }

    /* --- Geometria de los mapas --- */
    check(sim->power_grid_map.w == 120 && sim->power_grid_map.h == 100,
          "power_grid_map (bloque 1) debe ser 120x100");
    check(sim->land_value_map.w == 60 && sim->land_value_map.h == 50,
          "land_value_map (bloque 2) debe ser 60x50");
    check(sim->terrain_density_map.w == 30 && sim->terrain_density_map.h == 25,
          "terrain_density_map (bloque 4) debe ser 30x25");
    check(sim->rate_of_growth_map.w == 15 && sim->rate_of_growth_map.h == 13,
          "rate_of_growth_map (bloque 8) debe ser 15x13");

    /* --- Escritura y lectura en coordenadas de mundo --- */
    mp_map_world_set(&sim->power_grid_map, 60, 50, 1);
    check(mp_map_world_get(&sim->power_grid_map, 60, 50) == 1,
          "world_get debe leer lo que escribio world_set (bloque 1)");
    check(mp_map_get(&sim->power_grid_map, 60, 50) == 1,
          "map_get en coords de bloque debe ver el mismo valor");

    mp_map_world_set(&sim->land_value_map, 60, 50, 100);
    check(mp_map_world_get(&sim->land_value_map, 60, 50) == 100,
          "world_get debe leer lo que escribio world_set (bloque 2)");
    check(mp_map_get(&sim->land_value_map, 30, 25) == 100,
          "el bloque 2 debe mapear (60,50) a (30,25)");

    /* --- Fuera del mapa: valor por defecto --- */
    check(mp_map_world_get(&sim->power_grid_map, -1, 50) == 0,
          "x negativa fuera del mapa");
    check(mp_map_world_get(&sim->power_grid_map, 60, -1) == 0,
          "y negativa fuera del mapa");
    check(mp_map_world_get(&sim->power_grid_map, 120, 50) == 0,
          "x mayor que WORLD_W fuera del mapa");
    check(mp_map_world_get(&sim->power_grid_map, 60, 100) == 0,
          "y mayor que WORLD_H fuera del mapa");
    check(mp_map_world_get(&sim->power_grid_map, 120, 100) == 0,
          "esquina fuera del mapa");

    /* --- Truncado a 8 bits en los mapas de tipo Byte --- */
    mp_map_world_set(&sim->power_grid_map, 10, 10, 300);
    check(mp_map_world_get(&sim->power_grid_map, 10, 10) == 44,
          "un mapa Byte debe truncar 300 a 44");

    /* --- Los mapas short NO truncan --- */
    mp_map_world_set(&sim->rate_of_growth_map, 10, 10, 300);
    check(mp_map_world_get(&sim->rate_of_growth_map, 10, 10) == 300,
          "un mapa short no debe truncar 300");

    mp_sim_free(sim);

    if (failures == 0) {
        printf("test_powergrid: OK\n");
        return 0;
    }

    printf("test_powergrid: %d comprobaciones fallidas\n", failures);
    return 1;
}
