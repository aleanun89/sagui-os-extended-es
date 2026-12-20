/* mp_power.c
 *
 * Micropolis C -- red electrica.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/power.cpp (185 lineas).
 *
 * PARIDAD
 * -------
 * Traduccion mecanica del C++ original: mismo recorrido de la pila electrica,
 * mismo orden de las direcciones, mismos limites y mismos calculos de
 * potencia. Se replican los *quirks* del upstream, cada uno con su numero de
 * linea en el original:
 *
 *   1. `pushPowerStack()` (power.cpp:163-169) DESCARTA EN SILENCIO el
 *      elemento si la pila esta llena: el `if` no tiene `else` ni aviso. Es un
 *      bug conocido del upstream (zonas que se quedan sin luz cuando la pila
 *      se llena) y se replica tal cual.
 *   2. `pullPowerStack()` (power.cpp:177-182) decrementa el puntero y
 *      devuelve `powerStackXY[powerStackPointer + 1]`: el indice lleva un
 *      `+1` que parece un error pero es el comportamiento del original (el
 *      puntero apunta al elemento de CIMA, asi que tras decrementarlo el
 *      elemento popped es el siguiente).
 *   3. `doPowerScan()` (power.cpp:134-137) ABORTA el escaneo (return) en
 *      cuanto la corriente consumida supera la disponible, avisando antes con
 *      MESSAGE_NOT_ENOUGH_POWER. El mapa de la red electrica queda a medias.
 *
 * TIPOS
 * -----
 *   `short`  -> int16_t
 *   `int`    -> int32_t
 *   `bool`   -> int
 *   `Quad`   -> int32_t
 *   `MapValue` -> uint16_t
 */

#include "mp_power.h"

#include "mp_message.h"
#include "mp_ext.h"

/* ------------------------------------------------------------------ */
/* Pila electrica                                                       */
/* ------------------------------------------------------------------ */
/*
 * `powerStackXY` y `powerStackPointer` son miembros de la clase `Micropolis`
 * en el original, asi que en el port viven en `MpSim` (ver `include/mp_sim.h`).
 *
 * Esta es la UNICA implementacion de la pila electrica: `zone.cpp` la usa a
 * traves de `mp_push_power_stack()`, igual que en el original, donde
 * `doSpecialZone()` (simulate.cpp) apila las centrales en la misma pila que
 * consume `doPowerScan()`.
 */

/**
 * Apila una posicion en la pila electrica.
 *
 * Port de `Micropolis::pushPowerStack()` (power.cpp:163).
 *
 * QUIRK (power.cpp:165): si la pila esta llena, el elemento se DESCARTA EN
 * SILENCIO. No hay aviso ni cambio de estado: es un bug conocido del upstream
 * y se replica a proposito, porque el port debe ser bit-exacto con el
 * original.
 */
void mp_push_power_stack(MpSim *sim, const MpPosition *pos)
{
    if (sim->power_stack_pointer < (MP_POWER_STACK_SIZE - 2)) {
        sim->power_stack_pointer++;
        sim->power_stack_xy[sim->power_stack_pointer] = *pos;
    }
}

/**
 * Extrae una posicion de la pila electrica.
 *
 * Port de `Micropolis::pullPowerStack()` (power.cpp:177).
 *
 * QUIRK (power.cpp:181): el elemento devuelto es
 * `powerStackXY[powerStackPointer + 1]`, es decir, el indice lleva un `+1`
 * DESPUES de decrementar el puntero. Se replica tal cual.
 *
 * Precondicion: la pila no debe estar vacia (`power_stack_pointer > 0`).
 */
void mp_pull_power_stack(MpSim *sim, MpPosition *pos)
{
    sim->power_stack_pointer--;
    *pos = sim->power_stack_xy[sim->power_stack_pointer + 1];
}

/* ------------------------------------------------------------------ */
/* Escaneo de la red electrica                                          */
/* ------------------------------------------------------------------ */

/**
 * Busca un tile conductor sin corriente en la direccion indicada.
 *
 * Port de `Micropolis::testForConductive()` (power.cpp:94).
 *
 * Un tile sirve si tiene el bit `CONDBIT` puesto y si el mapa de la red
 * electrica todavia no lo marca como alimentado.
 */
int mp_test_for_conductive(MpSim *sim, const MpPosition *pos, int32_t test_dir)
{
    MpPosition moved_pos = *pos;

    if (mp_position_move(&moved_pos, test_dir)) {
        if ((mp_map_get_tile(sim, moved_pos.pos_x, moved_pos.pos_y) &
             MP_CONDBIT) == MP_CONDBIT) {
            if (!mp_map_world_get(&sim->power_grid_map, moved_pos.pos_x,
                                  moved_pos.pos_y)) {
                return 1;
            }
        }
    }

    return 0;
}

/**
 * Recorre el mapa buscando los tiles con corriente.
 *
 * Port de `Micropolis::doPowerScan()` (power.cpp:115).
 *
 * El recorrido es en profundidad sobre la pila electrica: se extrae una
 * posicion, se marca como alimentada y se busca la direccion por la que se ha
 * llegado; si el tile tiene DOS vecinos conductores sin alimentar, la posicion
 * se vuelve a apilar para seguir propagando la corriente en esa direccion.
 */
void mp_do_power_scan(MpSim *sim)
{
    int32_t any_dir;
    int32_t dir;
    int32_t con_num;
    int32_t max_power;
    int32_t num_power;

    /* Limpia el mapa de la red electrica. */
    mp_map_clear(&sim->power_grid_map);

    /* Potencia que pueden dar las centrales de carbon y nuclear. */
    max_power = ((int32_t)sim->coal_power_pop * MP_COAL_POWER_STRENGTH) +
                ((int32_t)sim->nuclear_power_pop * MP_NUCLEAR_POWER_STRENGTH);

    /* D669: las centrales solares de los modulos entran en la pila y suman su potencia (nada en el modo clasico). */
    if (sim->ext) {
        max_power += mp_ext_energia(sim);
    }

    num_power = 0; /* corriente consumida */

    while (sim->power_stack_pointer > 0) {

        MpPosition pos;

        mp_pull_power_stack(sim, &pos);

        any_dir = MP_DIR2_INVALID;

        do {
            num_power++;

            /* QUIRK (power.cpp:134-137): si se supera la potencia disponible
             * se avisa y se ABORTA el escaneo, dejando el mapa de la red
             * electrica a medias. */
            if (num_power > max_power) {
                mp_send_message(sim, MP_MESSAGE_NOT_ENOUGH_POWER, MP_NOWHERE,
                                MP_NOWHERE, 0, 0);
                return;
            }

            if (any_dir != MP_DIR2_INVALID) {
                mp_position_move(&pos, any_dir);
            }

            mp_map_world_set(&sim->power_grid_map, pos.pos_x, pos.pos_y, 1);

            con_num = 0;
            dir = MP_DIR2_BEGIN;

            while (dir < MP_DIR2_END && con_num < 2) {
                if (mp_test_for_conductive(sim, &pos, dir)) {
                    con_num++;
                    any_dir = dir;
                }
                dir = mp_increment90(dir);
            }

            if (con_num > 1) {
                mp_push_power_stack(sim, &pos);
            }

        } while (con_num);
    }
}
