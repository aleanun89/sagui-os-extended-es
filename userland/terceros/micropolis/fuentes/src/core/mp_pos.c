/* mp_pos.c
 *
 * Micropolis C -- posiciones y movimientos.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/position.cpp.
 *
 * NOTA DE PARIDAD
 * ---------------
 * La implementación original contiene dos comportamientos que parecen
 * errores pero que se reproducen aqui a proposito, porque cambiarlos
 * haria divergir el port de la referencia:
 *
 *  1. El caso DIR2_NORTH_EAST no tiene `break`: si el movimiento diagonal
 *     no es posible, la ejecucion continua en el caso DIR2_EAST y mueve
 *     solo en X.
 *
 *  2. El caso DIR2_SOUTH_WEST ejecuta `posX--; posY++;` antes de su
 *     `break`, de modo que muta la posicion y aun asi devuelve false
 *     (el `break` deberia ir despues de la comprobacion de limites).
 *
 * El harness diferencial (tests/diff_test) verifica esta paridad.
 */

#include "mp_sim.h"

int32_t mp_increment90(int32_t dir)
{
    return dir + 2;
}

int32_t mp_increment180(int32_t dir)
{
    return dir + 4;
}

int mp_position_move(MpPosition *pos, int32_t dir)
{
    switch (dir) {

        case MP_DIR2_INVALID:
            return 1;

        case MP_DIR2_NORTH:
            if (pos->pos_y > 0) {
                pos->pos_y--;
                return 1;
            }
            break;

        case MP_DIR2_NORTH_EAST:
            if (pos->pos_x < MP_WORLD_W - 1 && pos->pos_y > 0) {
                pos->pos_x++;
                pos->pos_y--;
                return 1;
            }
            /* Sin break: cae en el caso DIR2_EAST (comportamiento original). */
            /* FALLTHROUGH */
        case MP_DIR2_EAST:
            if (pos->pos_x < MP_WORLD_W - 1) {
                pos->pos_x++;
                return 1;
            }
            break;

        case MP_DIR2_SOUTH_EAST:
            if (pos->pos_x < MP_WORLD_W - 1 && pos->pos_y < MP_WORLD_H - 1) {
                pos->pos_x++;
                pos->pos_y++;
                return 1;
            }
            break;

        case MP_DIR2_SOUTH:
            if (pos->pos_y < MP_WORLD_H - 1) {
                pos->pos_y++;
                return 1;
            }
            break;

        case MP_DIR2_SOUTH_WEST:
            /* Mutacion antes de comprobar los limites (comportamiento
             * original): se conserva a proposito. */
            pos->pos_x--;
            pos->pos_y++;
            break;

        case MP_DIR2_WEST:
            if (pos->pos_x > 0) {
                pos->pos_x--;
                return 1;
            }
            break;

        case MP_DIR2_NORTH_WEST:
            if (pos->pos_x > 0 && pos->pos_y > 0) {
                pos->pos_x--;
                pos->pos_y--;
                return 1;
            }
            break;

        default:
            break;
    }

    /* El movimiento no fue posible: se repara la posicion en silencio. */
    if (pos->pos_x < 0) {
        pos->pos_x = 0;
    }
    if (pos->pos_x >= MP_WORLD_W) {
        pos->pos_x = MP_WORLD_W - 1;
    }
    if (pos->pos_y < 0) {
        pos->pos_y = 0;
    }
    if (pos->pos_y >= MP_WORLD_H) {
        pos->pos_y = MP_WORLD_H - 1;
    }

    return 0;
}
