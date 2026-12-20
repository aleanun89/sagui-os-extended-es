/* mp_traffic.c
 *
 * Micropolis C -- trafico (traffic.cpp).
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/traffic.cpp (511 lineas).
 *
 * ANTECEDENTE
 * -----------
 * Este codigo estaba duplicado como `static` dentro de `mp_zone.c`. Aqui es
 * la UNICA implementacion y `mp_zone.c` llama a estas funciones publicas.
 *
 * PARIDAD
 * -------
 * Traduccion mecanica: mismas tablas, mismo consumo de PRNG y mismos
 * *quirks* del upstream.
 *
 * QUIRKS
 * ------
 *   1. `makeTraffic()` devuelve -1 cuando NO hay carretera en el perimetro,
 *      0 cuando hay carretera pero no se encuentra camino, y 1 cuando el
 *      trafico es correcto (traffic.cpp:122-152). El -1 lo comprueba
 *      `doResidential()` para no gastar la tirada de dados.
 *   2. `tryGo()` (traffic.cpp:344) tira `getRandom16() & 3` para elegir entre
 *      varias salidas, pero si la casilla sorteada no es valida AVANZA A LA
 *      SIGUIENTE (`directions[i] == DIR2_INVALID` -> `i = (i + 1) & 3`). Como el
 *      dado es de 4 valores y hay 4 direcciones, el bucle siempre termina.
 *   3. `tryDrive()` (traffic.cpp:297) apila la posicion cada DOS pasos
 *      (`if (dist & 1)`), de modo que la pila de trafico contiene la mitad de
 *      las posiciones recorridas.
 *   4. En un callejon sin salida, `tryDrive()` hace `dist += 3` (tres pasos
 *      de penalizacion) y retrocede en la pila. El puntero de pila NUNCA baja
 *      de cero: si lo hace, `tryDrive()` se rinde y devuelve 0.
 *   5. `addToTrafficDensityMap()` (traffic.cpp:153) suma 50 por posicion
 *      visitada y satura en 240. Cada 5 visitas con trafico saturado, el
 *      upstream lanza un helicoptero (sprite): aqui no hay sprites, asi que
 *      solo se guardan las coordenadas extremas del trafico.
 *   6. `driveDone()` (traffic.cpp:441) mira SOLO el vecino NORTE, ESTE, SUR y
 *      OESTE del tile actual, en ese orden, y no el tile actual.
 */

#include "mp_traffic.h"

#include "mp_zone.h"
#include "mp_ext.h"

/**
 * Rota una direccion 90 grados en sentido horario.
 *
 * Equivalente a `rotate90()` de position.h: `((dir - 1 + 2) & 7) + 1`.
 * No se puede usar `mp_increment90()`, que no envuelve el rango.
 */
static int32_t mp_traffic_rotate90(int32_t dir)
{
    return ((dir - MP_DIR2_NORTH + 2) & 7) + MP_DIR2_NORTH;
}

/**
 * Rota una direccion 180 grados.
 *
 * Equivalente a `rotate180()` de position.h: `((dir - 1 + 4) & 7) + 1`.
 */
static int32_t mp_traffic_rotate180(int32_t dir)
{
    return ((dir - MP_DIR2_NORTH + 4) & 7) + MP_DIR2_NORTH;
}

int mp_traffic_road_test(MapValue mv)
{
    MapTile tile = (MapTile)(mv & MP_LOMASK);

    if (tile < MP_ROADBASE || tile > MP_LASTRAIL) {
        return 0;
    }

    if (tile >= MP_POWERBASE && tile < MP_LASTPOWER) {
        return 0;
    }

    return 1;
}

int mp_traffic_find_perimeter_road(MpSim *sim, MpPosition *pos)
{
    static const int16_t perim_x[12] = { -1, 0, 1, 2, 2, 2, 1, 0, -1, -2, -2, -2 };
    static const int16_t perim_y[12] = { -2, -2, -2, -1, 0, 1, 2, 2, 2, 1, 0, -1 };
    int16_t z;

    for (z = 0; z < 12; z++) {

        int32_t tx = pos->pos_x + perim_x[z];
        int32_t ty = pos->pos_y + perim_y[z];

        if (mp_test_bounds(tx, ty)) {

            if (mp_traffic_road_test(mp_map_get_tile(sim, tx, ty)) &&
                !(sim->ext && mp_ext_sin_acceso(sim, tx, ty))) { /* D664 */

                pos->pos_x = tx;
                pos->pos_y = ty;

                return 1;
            }
        }
    }

    return 0;
}

MapTile mp_traffic_get_tile_from_map(const MpSim *sim, const MpPosition *pos,
                                     int32_t dir, MapTile default_tile)
{
    switch (dir) {

        case MP_DIR2_NORTH:
            if (pos->pos_y > 0) {
                return (MapTile)(mp_map_get_tile(sim, pos->pos_x,
                                                 pos->pos_y - 1) & MP_LOMASK);
            }
            return default_tile;

        case MP_DIR2_EAST:
            if (pos->pos_x < MP_WORLD_W - 1) {
                return (MapTile)(mp_map_get_tile(sim, pos->pos_x + 1,
                                                 pos->pos_y) & MP_LOMASK);
            }
            return default_tile;

        case MP_DIR2_SOUTH:
            if (pos->pos_y < MP_WORLD_H - 1) {
                return (MapTile)(mp_map_get_tile(sim, pos->pos_x,
                                                 pos->pos_y + 1) & MP_LOMASK);
            }
            return default_tile;

        case MP_DIR2_WEST:
            if (pos->pos_x > 0) {
                return (MapTile)(mp_map_get_tile(sim, pos->pos_x - 1,
                                                 pos->pos_y) & MP_LOMASK);
            }
            return default_tile;

        default:
            return default_tile;
    }
}

int32_t mp_traffic_try_go(MpSim *sim, const MpPosition *pos, int32_t dir_last)
{
    int32_t directions[4];
    int32_t dir = MP_DIR2_NORTH;
    int32_t count = 0;
    int32_t i;

    for (i = 0; i < 4; i++) {
        if (dir != dir_last &&
            mp_traffic_road_test(mp_traffic_get_tile_from_map(sim, pos, dir,
                                                              MP_DIRT))) {
            directions[i] = dir;
            count++;
        } else {
            directions[i] = MP_DIR2_INVALID;
        }

        dir = mp_traffic_rotate90(dir);
    }

    if (count == 0) {
        return MP_DIR2_INVALID;
    }

    if (count == 1) {
        for (i = 0; i < 4; i++) {
            if (directions[i] != MP_DIR2_INVALID) {
                return directions[i];
            }
        }
    }

    /* D665: en la autovia de dos carriles se sigue recto por el carril (o se toma una salida), no se cambia de
     * carril al azar: si no, los viajes se pierden en la franja doble y las zonas no crecen. */
    if (sim->ext) {
        int32_t d = mp_ext_direccion(sim, pos, dir_last, directions);
        if (d != MP_DIR2_INVALID) {
            return d;
        }
    }

    /* Mas de una salida: se tira un dado. */
    i = mp_get_random16(sim) & 3;
    while (directions[i] == MP_DIR2_INVALID) {
        i = (i + 1) & 3;
    }

    return directions[i];
}

void mp_traffic_push_pos(MpSim *sim, const MpPosition *pos)
{
    sim->cur_map_stack_pointer++;

    /* Upstream: `assert(curMapStackPointer < MAX_TRAFFIC_DISTANCE + 1)`.
     * Con el bucle de `tryDrive()` el puntero nunca pasa de 30, asi que la
     * comprobacion no llega a fallar nunca. */
    if (sim->cur_map_stack_pointer < MP_TRAFFIC_STACK_SIZE) {
        sim->cur_map_stack_xy[sim->cur_map_stack_pointer] = *pos;
    }
}

MpPosition mp_traffic_pull_pos(MpSim *sim)
{
    MpPosition pos;

    sim->cur_map_stack_pointer--;
    pos = sim->cur_map_stack_xy[sim->cur_map_stack_pointer + 1];

    return pos;
}

int mp_traffic_drive_done(const MpSim *sim, const MpPosition *pos,
                           int32_t dest_zone)
{
    /* Upstream: `static const MapTile targetLow[3]` y `targetHigh[3]`. */
    static const MapTile target_low[3] = { MP_COMBASE, MP_LHTHR, MP_LHTHR };
    static const MapTile target_high[3] = { MP_NUCLEAR, MP_PORT, MP_COMBASE };

    MapTile l = target_low[dest_zone];
    MapTile h = target_high[dest_zone];
    MapTile z;

    if (pos->pos_y > 0) {
        z = (MapTile)(mp_map_get_tile(sim, pos->pos_x, pos->pos_y - 1) &
                      MP_LOMASK);
        if (z >= l && z <= h) {
            return 1;
        }
    }

    if (pos->pos_x < (MP_WORLD_W - 1)) {
        z = (MapTile)(mp_map_get_tile(sim, pos->pos_x + 1, pos->pos_y) &
                      MP_LOMASK);
        if (z >= l && z <= h) {
            return 1;
        }
    }

    if (pos->pos_y < (MP_WORLD_H - 1)) {
        z = (MapTile)(mp_map_get_tile(sim, pos->pos_x, pos->pos_y + 1) &
                      MP_LOMASK);
        if (z >= l && z <= h) {
            return 1;
        }
    }

    if (pos->pos_x > 0) {
        z = (MapTile)(mp_map_get_tile(sim, pos->pos_x - 1, pos->pos_y) &
                      MP_LOMASK);
        if (z >= l && z <= h) {
            return 1;
        }
    }

    return 0;
}

int mp_traffic_try_drive(MpSim *sim, const MpPosition *start_pos,
                         int32_t dest_zone)
{
    int32_t dir_last = MP_DIR2_INVALID;
    MpPosition drive_pos = *start_pos;
    int16_t dist;

    for (dist = 0; dist < MP_MAX_TRAFFIC_DISTANCE; dist++) {

        int32_t dir = mp_traffic_try_go(sim, &drive_pos, dir_last);

        if (dir != MP_DIR2_INVALID) {
            mp_position_move(&drive_pos, dir);
            dir_last = mp_traffic_rotate180(dir);

            /* D664: las vias rapidas (avenida, autovia) dejan llegar mas lejos. */
            if (sim->ext && mp_ext_paso(sim, &drive_pos)) {
                dist--;
            }

            /* Se guarda la posicion cada dos pasos. */
            if (dist & 1) {
                mp_traffic_push_pos(sim, &drive_pos);
            }

            if (mp_traffic_drive_done(sim, &drive_pos, dest_zone)) {
                return 1;
            }

        } else {

            if (sim->cur_map_stack_pointer > 0) { /* callejon sin salida */
                sim->cur_map_stack_pointer--;
                dist += 3;
            } else {
                return 0; /* se rinde en el punto de partida */
            }

        }
    }

    return 0; /* se agotó MAX_TRAFFIC_DISTANCE */
}

void mp_traffic_add_to_traffic_density_map(MpSim *sim)
{
    while (sim->cur_map_stack_pointer > 0) {

        MpPosition pos = mp_traffic_pull_pos(sim);

        if (mp_position_on_map(&pos)) {

            MapTile tile = (MapTile)(mp_map_get_tile(sim, pos.pos_x,
                                                      pos.pos_y) & MP_LOMASK);

            if (tile >= MP_ROADBASE && tile < MP_POWERBASE) {

                int32_t traffic = (int32_t)mp_map_world_get(
                    &sim->traffic_density_map, pos.pos_x, pos.pos_y);
                /* D664: la capacidad de la via y el control de los cruces cambian lo que suma cada coche. */
                traffic += sim->ext ? mp_ext_incremento_trafico(sim, &pos) : 50;
                traffic = MP_MIN(traffic, 240);
                mp_map_world_set(&sim->traffic_density_map, pos.pos_x, pos.pos_y,
                                 (int16_t)traffic);

                if (traffic >= 240 && mp_get_random(sim, 5) == 0) {

                    sim->traf_max_x = (int16_t)pos.pos_x;
                    sim->traf_max_y = (int16_t)pos.pos_y;

                    /* Upstream: aqui se manda un helicoptero hacia el
                     * trafico denso (sprite.cpp). El sistema de sprites no
                     * esta portado: no consume PRNG ni cambia el estado. */
                }
            }
        }
    }
}

int32_t mp_traffic_make_traffic(MpSim *sim, const MpPosition *start_pos,
                                 int32_t dest)
{
    MpPosition pos = *start_pos;

    sim->cur_map_stack_pointer = 0; /* vacia la pila de posiciones */

    if (mp_traffic_find_perimeter_road(sim, &pos)) {

        /* D664: parte de los viajes van en transporte publico y no pasan por las calles. */
        if (sim->ext && mp_ext_viaje_publico(sim, start_pos, dest)) {
            return 1;
        }

        if (mp_traffic_try_drive(sim, &pos, dest)) {
            mp_traffic_add_to_traffic_density_map(sim);
            return 1; /* trafico correcto */
        }

        return 0; /* trafico fallido */
    }

    return -1; /* no hay carretera */
}
