/* mp_anim.c
 *
 * Micropolis C -- animacion de tiles.
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/animate.cpp.
 *
 * PARIDAD
 * -------
 * La tabla `mp_animated_tiles` se genera con tools/gen_anim_table.py a partir
 * de la del original, para que ambos motores avancen la animacion igual.
 * Se conserva el defecto conocido del upstream (la entrada del tile 621 vale
 * 852 en lugar de 621); el generador lo documenta.
 */

#include "mp_anim.h"

#include "mp_anim_table.inc"

void mp_animate_tiles(MpSim *sim)
{
    uint16_t tilevalue;
    uint16_t tileflags;
    uint16_t *t_map_ptr;
    int i;

    /* El mapa esta en modo columna-mayor: `&map[0][0]` recorre la memoria
     * lineal, que es lo que hace el original. */
    t_map_ptr = sim->map_base;

    for (i = MP_WORLD_TILES; i > 0; i--) {
        tilevalue = *t_map_ptr;
        if (tilevalue & MP_ANIMBIT) {
            tileflags = (uint16_t)(tilevalue & MP_ALLBITS);
            tilevalue = (uint16_t)(tilevalue & MP_LOMASK);
            tilevalue = (uint16_t)mp_animated_tiles[tilevalue];
            tilevalue = (uint16_t)(tilevalue | tileflags);
            *t_map_ptr = tilevalue;
        }
        t_map_ptr++;
    }
}

int mp_get_next_animated_tile(int index)
{
    if (index < 0 || index >= MP_TILE_COUNT) {
        return -1;
    }

    return mp_animated_tiles[index];
}
