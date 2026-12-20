/* sim11_probe.c
 *
 * Sonda de diagnostico: reproduce la seccion 11 del harness e imprime
 * informacion ADICIONAL (que no se compara con la referencia) sobre la red
 * electrica y las zonas.
 *
 * Uso: ./build/sim11_probe [semilla]
 */

#include "mp_sim.h"

#include "mp_generate.h"
#include "mp_message.h"
#include "mp_simulate.h"
#include "mp_tool.h"

#include <stdio.h>
#include <stdlib.h>

static void clear_site(MpSim *sim, int32_t left_x, int32_t top_y,
                       int32_t size_x, int32_t size_y)
{
    int32_t dx, dy;

    for (dx = 0; dx < size_x; dx++) {
        for (dy = 0; dy < size_y; dy++) {
            mp_map_set_tile(sim, left_x + dx, top_y + dy, MP_DIRT);
        }
    }
}

static int32_t count_power_grid(MpSim *sim)
{
    int32_t x, y, n = 0;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            if (mp_map_world_get(&sim->power_grid_map, x, y)) {
                n++;
            }
        }
    }

    return n;
}

static int32_t count_tiles_with_bit(MpSim *sim, MapValue bit)
{
    int32_t x, y, n = 0;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            if (sim->map[x][y] & bit) {
                n++;
            }
        }
    }

    return n;
}

int main(int argc, char **argv)
{
    MpSim *s;
    int32_t seed = 12345;
    int32_t i;

    if (argc > 1) {
        seed = atoi(argv[1]);
    }

    s = mp_sim_new();
    if (s == NULL) {
        return 2;
    }

    mp_generate_map(s, seed);
    s->total_funds = 50000;
    s->enable_disasters = 0;
    mp_sim_set_speed(s, 3);

    s->init_sim_load = 2;
    mp_do_sim_init(s);

    clear_site(s, 20, 20, 40, 30);

    mp_tool_drag(s, MP_TOOL_ROAD, 22, 45, 58, 45);
    mp_tool_drag(s, MP_TOOL_ROAD, 24, 25, 24, 55);
    mp_tool_drag(s, MP_TOOL_WIRE, 31, 26, 31, 44);
    mp_tool_drag(s, MP_TOOL_WIRE, 26, 45, 55, 45);

    mp_do_tool(s, MP_TOOL_RESIDENTIAL, 26, 43);
    mp_do_tool(s, MP_TOOL_RESIDENTIAL, 30, 43);
    mp_do_tool(s, MP_TOOL_RESIDENTIAL, 34, 43);
    mp_do_tool(s, MP_TOOL_RESIDENTIAL, 38, 43);
    mp_do_tool(s, MP_TOOL_RESIDENTIAL, 42, 43);
    mp_do_tool(s, MP_TOOL_COMMERCIAL, 46, 43);
    mp_do_tool(s, MP_TOOL_COMMERCIAL, 50, 43);
    mp_do_tool(s, MP_TOOL_INDUSTRIAL, 54, 43);

    mp_do_tool(s, MP_TOOL_COALPOWER, 28, 31);
    mp_do_tool(s, MP_TOOL_FIRESTATION, 33, 37);
    mp_do_tool(s, MP_TOOL_POLICESTATION, 33, 41);
    mp_do_tool(s, MP_TOOL_STADIUM, 50, 30);

    printf("antes: power_grid=%d zonebit=%d condbit=%d pwrbit=%d\n",
           count_power_grid(s), count_tiles_with_bit(s, MP_ZONEBIT),
           count_tiles_with_bit(s, MP_CONDBIT), count_tiles_with_bit(s, MP_PWRBIT));

    for (i = 0; i < 8000; i++) {
        mp_sim_frame(s);
    }

    printf("despues: power_grid=%d zonebit=%d condbit=%d pwrbit=%d\n",
           count_power_grid(s), count_tiles_with_bit(s, MP_ZONEBIT),
           count_tiles_with_bit(s, MP_CONDBIT), count_tiles_with_bit(s, MP_PWRBIT));
    printf("powered_zone_count=%d unpowered_zone_count=%d\n",
           s->powered_zone_count, s->unpowered_zone_count);
    printf("coal_power_pop=%d total_pop=%d city_time=%d\n",
           s->coal_power_pop, s->total_pop, s->city_time);
    printf("power_stack_pointer=%d\n", s->power_stack_pointer);

    /* Mapa de tiles alrededor de la planta y de una zona. */
    printf("tiles planta (26..29, 30..33):\n");
    for (i = 30; i <= 33; i++) {
        int32_t j;
        for (j = 26; j <= 29; j++) {
            printf("%04x ", s->map[j][i]);
        }
        printf("\n");
    }

    printf("tiles zona (33..35, 42..45):\n");
    for (i = 42; i <= 45; i++) {
        int32_t j;
        for (j = 33; j <= 35; j++) {
            printf("%04x ", s->map[j][i]);
        }
        printf("\n");
    }

    printf("tiles carretera (30..32, 43..47):\n");
    for (i = 43; i <= 47; i++) {
        int32_t j;
        for (j = 30; j <= 32; j++) {
            printf("%04x ", s->map[j][i]);
        }
        printf("\n");
    }

    /* Volcado de la region: 'P' = con corriente, 'z' = centro de zona,
     * '.' = sin corriente. */
    printf("region (x=25..50, y=28..48):\n");
    for (i = 28; i <= 48; i++) {
        int32_t j;
        for (j = 25; j <= 50; j++) {
            char ch = '.';
            if (s->map[j][i] & MP_PWRBIT) {
                ch = 'P';
            }
            if (s->map[j][i] & MP_ZONEBIT) {
                ch = 'z';
            }
            printf("%c", ch);
        }
        printf("\n");
    }

    printf("tiles con corriente por fila (x=25..50):\n");
    for (i = 28; i <= 48; i++) {
        int32_t j, n = 0;
        for (j = 25; j <= 50; j++) {
            if (s->map[j][i] & MP_PWRBIT) {
                n++;
            }
        }
        printf("y=%02d -> %d tiles, valor x30=%04x x33=%04x x46=%04x\n", i, n,
               s->map[30][i], s->map[33][i], s->map[46][i]);
    }

    mp_sim_free(s);
    return 0;
}
