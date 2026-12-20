/* mp_map.c
 *
 * Micropolis C -- gestion de los mapas del mundo.
 *
 * Port de la semántica de Map<DATA, BLKSIZE> (map_type.h) a C plano.
 */

#include "mp_sim.h"

#include <stdlib.h>
#include <string.h>

int mp_map_init(MpMap *map, int32_t block, int16_t default_value, int is_byte)
{
    size_t count;

    map->block = block;
    map->default_value = default_value;
    map->is_byte = is_byte;
    map->w = (MP_WORLD_W + block - 1) / block;
    map->h = (MP_WORLD_H + block - 1) / block;

    if (is_byte) {
        default_value = (int16_t)((uint16_t)default_value & 0x00ffu);
        map->default_value = default_value;
    }

    count = (size_t)(map->w * map->h);

    map->data = (int16_t *)calloc(count, sizeof(int16_t));
    if (map->data == NULL) {
        map->w = 0;
        map->h = 0;
        return -1;
    }

    mp_map_fill(map, default_value);

    return 0;
}

void mp_map_free(MpMap *map)
{
    if (map->data != NULL) {
        free(map->data);
        map->data = NULL;
    }
    map->w = 0;
    map->h = 0;
}

void mp_map_fill(MpMap *map, int16_t value)
{
    size_t count = (size_t)(map->w * map->h);
    size_t i;

    if (map->is_byte) {
        value = (int16_t)((uint16_t)value & 0x00ffu);
    }

    for (i = 0; i < count; i++) {
        map->data[i] = value;
    }
}

void mp_map_clear(MpMap *map)
{
    mp_map_fill(map, map->default_value);
}
