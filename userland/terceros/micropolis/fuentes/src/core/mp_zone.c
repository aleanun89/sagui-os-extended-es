/* mp_zone.c
 *
 * Micropolis C -- zonas (residencial, comercial, industrial, hospital, iglesia).
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/zone.cpp.
 *
 * PARIDAD
 * -------
 * Este fichero es una traduccion mecanica del C++ original. Se conservan
 * deliberadamente las rarezas del upstream (doble escritura del mismo
 * tile, `z++` fuera del test de limites, truncamientos a `short`, llamadas
 * al PRNG condicionales por cortocircuito, etc.). Cada una de ellas lleva
 * un comentario que lo indica.
 *
 * TIPOS
 * -----
 *   `short`   -> int16_t
 *   `int`     -> int32_t
 *   `bool`    -> int
 *   `MapTile` -> uint16_t
 *
 * Los truncamientos a 16 bits que el C++ produce al asignar a un `short`
 * se reproducen con casts explicitos a int16_t.
 *
 * DEPENDENCIAS
 * ------------
 * El trafico (`traffic.cpp`) vive en `src/core/mp_traffic.c` y los efectos
 * por tile de `simulate.cpp` en `src/core/mp_simulate.c`: este modulo usa sus
 * funciones publicas, sin duplicar ninguna implementacion.
 *
 * La creacion de sprites (sprite.cpp) no se reproduce: no consume PRNG ni
 * altera el estado del motor, pero no existe todavia en el port.
 */

#include "mp_zone.h"

#include "mp_power.h"
#include "mp_simulate.h"
#include "mp_traffic.h"
#include "mp_ext.h"

#include <stdio.h>

/* ------------------------------------------------------------------ */
/* Constantes locales                                                  */
/* ------------------------------------------------------------------ */

/** Bits con los que se dibuja el humo (`ASCBIT` del original). */
#define MP_ASCBIT (MP_ANIMBIT | MP_CONDBIT | MP_BURNBIT)

/** Bits con los que se dibuja el humo sin corriente (`REGBIT`). */
#define MP_REGBIT (MP_CONDBIT | MP_BURNBIT)

/* `MP_TRAFFIC_STACK_SIZE` y `MP_POWER_STACK_SIZE` viven en
 * `include/mp_types.h` (los necesita tambien `MpSim`). */

/* ------------------------------------------------------------------ */
/* Pilas de posiciones                                                 */
/* ------------------------------------------------------------------ */

/*
 * Las dos pilas de posiciones (`curMapStackXY` y `powerStackXY`) son
 * miembros de la clase `Micropolis` en el original, asi que en el port viven
 * en `MpSim` (ver `include/mp_sim.h`). Los punteros (`cur_map_stack_pointer`
 * y `power_stack_pointer`) estan en `mp_state.inc`.
 *
 * Estaban antes como arrays de fichero (`static`), lo que hacia que todas
 * las instancias compartieran la misma pila: eso rompia el paralelismo con
 * la referencia, donde cada simulador tiene la suya.
 *
 * La pila ELECTRICA tiene una implementacion UNICA, en `src/core/mp_power.c`
 * (`mp_push_power_stack()` / `mp_pull_power_stack()`), porque la consume
 * `doPowerScan()` (power.cpp). Este modulo la usa con esa funcion publica,
 * igual que en el original, donde `doSpecialZone()` apila las centrales en la
 * misma pila que despues recorre `doPowerScan()`.
 */

/* ------------------------------------------------------------------ */
/* Mapas en coordenadas de mundo                                        */
/* ------------------------------------------------------------------ */
/*
 * Se usan las funciones publicas de la capa base (`mp_map_world_get()` y
 * `mp_map_world_set()`), que reproducen la semantica de
 * `Map::worldGet()` / `Map::worldSet()` del original.
 */

/* ------------------------------------------------------------------ */
/* zone.cpp                                                             */
/* ------------------------------------------------------------------ */

/**
 * Avisa al cliente de que se ha simulado una iglesia.
 *
 * Upstream: `callback("simulateChurch", "ddd", pos.posX, pos.posY,
 * churchNumber)`. El `callbackHook` solo lo usa el front-end (Python/GTK);
 * en la referencia headless es NULL y no hace nada, asi que aqui la
 * llamada es un no-op. No consume PRNG ni cambia el estado del motor.
 */
static void mp_zone_simulate_church(MpSim *sim, int32_t x, int32_t y,
                                    int32_t church_number)
{
    (void)sim;
    (void)x;
    (void)y;
    (void)church_number;
}

/**
 * Gestiona una zona.
 *
 * Port de `Micropolis::doZone()`.
 */
void mp_do_zone(MpSim *sim, const MpPosition *pos)
{
    int zone_power_flag;
    MapTile tile;

    /* Pone el bit de corriente en el mapa desde la red electrica. */
    zone_power_flag = mp_set_zone_power(sim, pos);

    if (zone_power_flag) {
        sim->powered_zone_count++;
    } else {
        sim->unpowered_zone_count++;
    }

    tile = (MapTile)(mp_map_get_tile(sim, pos->pos_x, pos->pos_y) & MP_LOMASK);

    /* Zonas especiales. */
    if ((tile > MP_PORTBASE) && (tile < MP_CHURCH1BASE)) {
        mp_do_special_zone(sim, pos, zone_power_flag);
        return;
    }

    /* Zonas residenciales. */
    if (tile < MP_HOSPITAL) {
        mp_do_residential(sim, pos, zone_power_flag);
        return;
    }

    /* Hospitales e iglesias. */
    if ((tile < MP_COMBASE) ||
        ((tile >= MP_CHURCH1BASE) && (tile <= MP_CHURCH7LAST))) {
        mp_do_hospital_church(sim, pos);
        return;
    }

    /* Zonas comerciales. */
    if (tile < MP_INDBASE) {
        mp_do_commercial(sim, pos, zone_power_flag);
        return;
    }

    /* Zonas industriales. */
    if (tile < MP_CHURCH1BASE) {
        mp_do_industrial(sim, pos, zone_power_flag);
        return;
    }

    printf("UNEXPOECTED ZONE: %d !!!\n", (int)tile);
}

/**
 * Gestiona la reparacion o retirada de hospitales e iglesias.
 *
 * Port de `Micropolis::doHospitalChurch()`.
 */
void mp_do_hospital_church(MpSim *sim, const MpPosition *pos)
{
    MapTile tile = (MapTile)(mp_map_get_tile(sim, pos->pos_x, pos->pos_y) &
                             MP_LOMASK);

    if (tile == MP_HOSPITAL) {

        sim->hospital_pop++;

        if (!(sim->city_time & 15)) {
            mp_repair_zone(sim, pos, MP_HOSPITAL, 3);
        }

        if (sim->need_hospital == -1) { /* demasiados hospitales */
            if (!mp_get_random(sim, 20)) {
                mp_zone_plop(sim, pos, MP_RESBASE); /* quita el hospital */
            }
        }

    } else if ((tile == MP_CHURCH0) ||
               (tile == MP_CHURCH1) ||
               (tile == MP_CHURCH2) ||
               (tile == MP_CHURCH3) ||
               (tile == MP_CHURCH4) ||
               (tile == MP_CHURCH5) ||
               (tile == MP_CHURCH6) ||
               (tile == MP_CHURCH7)) {

        sim->church_pop++;

        int simulate = 1;

        if (!(sim->city_time & 15)) {
            mp_repair_zone(sim, pos, tile, 3);
        }

        if (sim->need_church == -1) { /* demasiadas iglesias */
            if (!mp_get_random(sim, 20)) {
                mp_zone_plop(sim, pos, MP_RESBASE); /* quita la iglesia */
                simulate = 0;
            }
        }

        if (simulate) {

            int32_t church_number = 0;

            switch (tile) {
                case MP_CHURCH0:
                    church_number = 0;
                    break;
                case MP_CHURCH1:
                    church_number = 1;
                    break;
                case MP_CHURCH2:
                    church_number = 2;
                    break;
                case MP_CHURCH3:
                    church_number = 3;
                    break;
                case MP_CHURCH4:
                    church_number = 4;
                    break;
                case MP_CHURCH5:
                    church_number = 5;
                    break;
                case MP_CHURCH6:
                    church_number = 6;
                    break;
                case MP_CHURCH7:
                    church_number = 7;
                    break;
                default:
                    /* Upstream: `assert(0)` -- tile de iglesia inesperado. */
                    break;
            }

            /* Upstream: `callback("simulateChurch", "ddd", ...)`, que solo
             * avisa al cliente (front-end). En la referencia headless el
             * `callbackHook` es NULL, asi que no hace nada. */
            mp_zone_simulate_church(sim, pos->pos_x, pos->pos_y,
                                    church_number);
        }

    }

}

/**
 * Pone el humo de las zonas industriales.
 *
 * Port de `Micropolis::setSmoke()`.
 */
void mp_set_smoke(MpSim *sim, const MpPosition *pos, int zone_power)
{
    static const int ani_this[8] = { 1, 0, 1, 1, 0, 0, 1, 1 };
    static const int16_t dx1[8] = { -1, 0, 1, 0, 0, 0, 0, 1 };
    static const int16_t dy1[8] = { -1, 0, -1, -1, 0, 0, -1, -1 };
    static const int16_t ani_tab_a[8] = { 0, 0, 32, 40, 0, 0, 48, 56 };
    static const int16_t ani_tab_b[8] = { 0, 0, 36, 44, 0, 0, 52, 60 };
    static const int16_t ani_tab_c[8] = { MP_IND1, 0, MP_IND2, MP_IND4,
                                          0, 0, MP_IND6, MP_IND8 };
    static const int16_t ani_tab_d[8] = { MP_IND1, 0, MP_IND3, MP_IND5,
                                          0, 0, MP_IND7, MP_IND9 };

    MapTile tile = (MapTile)(mp_map_get_tile(sim, pos->pos_x, pos->pos_y) &
                             MP_LOMASK);
    int32_t z;

    if (tile < MP_IZB) {
        return;
    }

    z = (int32_t)(((int32_t)tile - MP_IZB) >> 3); /* @todo Why div 8? */
    z = z & 7;

    if (ani_this[z]) {
        int32_t xx = pos->pos_x + dx1[z];
        int32_t yy = pos->pos_y + dy1[z];

        if (mp_test_bounds(xx, yy)) {

            if (zone_power) {

                /* Upstream: se asigna DOS VECES el mismo mapa (la segunda
                 * escritura pisa la primera). Se conserva tal cual. */
                if ((mp_map_get_tile(sim, xx, yy) & MP_LOMASK) == ani_tab_c[z]) {
                    mp_map_set_tile(sim, xx, yy,
                                    (MapValue)(MP_ASCBIT |
                                               (MP_SMOKEBASE + ani_tab_a[z])));
                    mp_map_set_tile(sim, xx, yy,
                                    (MapValue)(MP_ASCBIT |
                                               (MP_SMOKEBASE + ani_tab_b[z])));
                }

            } else {

                /* Upstream: otra vez doble escritura al mismo mapa. */
                if ((mp_map_get_tile(sim, xx, yy) & MP_LOMASK) > ani_tab_c[z]) {
                    mp_map_set_tile(sim, xx, yy,
                                    (MapValue)(MP_REGBIT | ani_tab_c[z]));
                    mp_map_set_tile(sim, xx, yy,
                                    (MapValue)(MP_REGBIT | ani_tab_d[z]));
                }

            }

        }

    }

}

/**
 * Construye un hospital o una iglesia nueva si hacen falta.
 *
 * Port de `Micropolis::makeHospital()`.
 */
void mp_make_hospital(MpSim *sim, const MpPosition *pos)
{
    if (sim->need_hospital > 0) {
        mp_zone_plop(sim, pos, MP_HOSPITAL - 4);
        sim->need_hospital = 0;
        return;
    }

    if (sim->need_church > 0) {
        int32_t church_type = mp_get_random(sim, 7); /* de 0 a 7 inclusive */
        int32_t tile;

        if (church_type == 0) {
            tile = MP_CHURCH0;
        } else {
            tile = MP_CHURCH1 + ((church_type - 1) * 9);
        }

        mp_zone_plop(sim, pos, tile - 4);
        sim->need_church = 0;
        return;
    }
}

/**
 * Valor del terreno en una posicion, corregido por contaminacion.
 *
 * Port de `Micropolis::getLandPollutionValue()`.
 */
int32_t mp_get_land_pollution_value(const MpSim *sim, const MpPosition *pos)
{
    int16_t land_val;

    land_val = (int16_t)mp_map_world_get(&sim->land_value_map, pos->pos_x,
                                          pos->pos_y);
    land_val = (int16_t)(land_val - (int16_t)mp_map_world_get(
                                         &sim->pollution_density_map,
                                         pos->pos_x, pos->pos_y));

    if (land_val < 30) {
        return 0;
    }

    if (land_val < 80) {
        return 1;
    }

    if (land_val < 150) {
        return 2;
    }

    return 3;
}

/**
 * Modifica el mapa de velocidad de crecimiento en una posicion.
 *
 * Port de `Micropolis::incRateOfGrowth()`.
 */
void mp_inc_rate_of_growth(MpSim *sim, const MpPosition *pos, int32_t amount)
{
    int32_t value = (int32_t)mp_map_world_get(&sim->rate_of_growth_map,
                                               pos->pos_x, pos->pos_y);

    value = mp_clamp32(value + amount * 4, -200, 200);
    mp_map_world_set(&sim->rate_of_growth_map, pos->pos_x, pos->pos_y,
                     (int16_t)value);
}

/**
 * Coloca una zona de 3x3 alrededor del tile central.
 *
 * Port de `Micropolis::zonePlop()`.
 */
int mp_zone_plop(MpSim *sim, const MpPosition *pos, int32_t base)
{
    static const int16_t zx[9] = { -1, 0, 1, -1, 0, 1, -1, 0, 1 };
    static const int16_t zy[9] = { -1, -1, -1, 0, 0, 0, 1, 1, 1 };
    int16_t z;

    for (z = 0; z < 9; z++) { /* busca fuego */
        int32_t xx = pos->pos_x + zx[z];
        int32_t yy = pos->pos_y + zy[z];

        if (mp_test_bounds(xx, yy)) {
            MapTile x = (MapTile)(mp_map_get_tile(sim, xx, yy) & MP_LOMASK);

            if ((x >= MP_FLOOD) && (x < MP_ROADBASE)) {
                return 0;
            }

        }

    }

    for (z = 0; z < 9; z++) {
        int32_t xx = pos->pos_x + zx[z];
        int32_t yy = pos->pos_y + zy[z];

        if (mp_test_bounds(xx, yy)) {
            mp_map_set_tile(sim, xx, yy, (MapValue)(base + MP_BNCNBIT));
        }

        base++;
    }

    /* Upstream: el resultado de `setZonePower()` se descarta. */
    (void)mp_set_zone_power(sim, pos);

    mp_map_set_tile(sim, pos->pos_x, pos->pos_y,
                    (MapValue)(mp_map_get_tile(sim, pos->pos_x, pos->pos_y) |
                               (MP_ZONEBIT + MP_BULLBIT)));

    return 1;
}

/**
 * Cuenta las casas sueltas de una zona residencial.
 *
 * Port de `Micropolis::doFreePop()`.
 */
int32_t mp_do_free_pop(const MpSim *sim, const MpPosition *pos)
{
    int16_t count = 0;
    int16_t x, y;

    for (x = (int16_t)(pos->pos_x - 1); x <= (int16_t)(pos->pos_x + 1); x++) {
        for (y = (int16_t)(pos->pos_y - 1); y <= (int16_t)(pos->pos_y + 1);
             y++) {
            if (x >= 0 && x < MP_WORLD_W && y >= 0 && y < MP_WORLD_H) {
                MapTile tile = (MapTile)(mp_map_get_tile(sim, x, y) &
                                         MP_LOMASK);
                if (tile >= MP_LHTHR && tile <= MP_HHTHR) {
                    count++;
                }
            }
        }
    }

    return count;
}

/**
 * Copia el valor de la red electrica al mapa.
 *
 * Port de `Micropolis::setZonePower()`.
 */
int mp_set_zone_power(MpSim *sim, const MpPosition *pos)
{
    MapValue map_value = mp_map_get_tile(sim, pos->pos_x, pos->pos_y);
    MapTile tile = (MapTile)(map_value & MP_LOMASK);

    if (tile == MP_NUCLEAR || tile == MP_POWERPLANT) {
        mp_map_set_tile(sim, pos->pos_x, pos->pos_y,
                        (MapValue)(map_value | MP_PWRBIT));
        return 1;
    }

    if (mp_map_world_get(&sim->power_grid_map, pos->pos_x, pos->pos_y)) {
        mp_map_set_tile(sim, pos->pos_x, pos->pos_y,
                        (MapValue)(map_value | MP_PWRBIT));
        return 1;
    }

    mp_map_set_tile(sim, pos->pos_x, pos->pos_y,
                    (MapValue)(map_value & (~MP_PWRBIT)));
    return 0;
}

/**
 * Intenta construir una casa en una zona residencial.
 *
 * Port de `Micropolis::buildHouse()`.
 */
void mp_build_house(MpSim *sim, const MpPosition *pos, int32_t value)
{
    static const int16_t ze_x[9] = { 0, -1, 0, 1, -1, 1, -1, 0, 1 };
    static const int16_t ze_y[9] = { 0, -1, -1, -1, 0, 0, 1, 1, 1 };
    int16_t z;
    int16_t score;
    int16_t hscore;
    int16_t best_loc;

    best_loc = 0;
    hscore = 0;

    for (z = 1; z < 9; z++) {
        int32_t xx = pos->pos_x + ze_x[z];
        int32_t yy = pos->pos_y + ze_y[z];

        if (mp_test_bounds(xx, yy)) {

            score = (int16_t)mp_eval_lot(sim, xx, yy);

            /* Upstream: `score` nunca vale 0 (bug anotado en el original). */
            if (score != 0) {

                if (score > hscore) {
                    hscore = score;
                    best_loc = z;
                }

                /* Upstream: si se acaba de actualizar `hscore`, este codigo
                 * tambien podria dispararse (tal cual). */
                if (score == hscore && !(mp_get_random16(sim) & 7)) {
                    best_loc = z;
                }

            }

        }

    }

    if (best_loc) {
        int32_t xx = pos->pos_x + ze_x[best_loc];
        int32_t yy = pos->pos_y + ze_y[best_loc];

        if (mp_test_bounds(xx, yy)) {
            mp_map_set_tile(sim, xx, yy,
                            (MapValue)(MP_HOUSE + MP_BLBNCNBIT +
                                       mp_get_random(sim, 2) + value * 3));
        }

    }
}

/**
 * Evalua si un solar sirve para una casa nueva.
 *
 * Port de `Micropolis::evalLot()`.
 */
int32_t mp_eval_lot(const MpSim *sim, int32_t x, int32_t y)
{
    static const int16_t dx[4] = { 0, 1, 0, -1 };
    static const int16_t dy[4] = { -1, 0, 1, 0 };
    int16_t z;
    int16_t score;

    /* Test de solar libre. */
    z = (int16_t)(mp_map_get_tile(sim, x, y) & MP_LOMASK);

    if (z && (z < MP_RESBASE || z > MP_RESBASE + 8)) {
        return -1;
    }

    score = 1;

    for (z = 0; z < 4; z++) {
        int32_t xx = x + dx[z];
        int32_t yy = y + dy[z];

        if (mp_test_bounds(xx, yy) &&
            mp_map_get_tile(sim, xx, yy) != MP_DIRT &&
            (mp_map_get_tile(sim, xx, yy) & MP_LOMASK) <= MP_LASTROAD) {
            score++;          /* busca carretera */
        }

    }

    return score;
}

/**
 * Gestiona una zona residencial.
 *
 * Port de `Micropolis::doResidential()`.
 */
void mp_do_residential(MpSim *sim, const MpPosition *pos, int zone_power)
{
    int16_t tpop;
    int16_t zscore;
    int16_t locvalve;
    int16_t value;
    int16_t trf_good;
    MapTile tile;

    sim->res_zone_pop++;

    tile = (MapTile)(mp_map_get_tile(sim, pos->pos_x, pos->pos_y) & MP_LOMASK);

    if (tile == MP_FREEZ) {
        tpop = (int16_t)mp_do_free_pop(sim, pos);
    } else {
        tpop = (int16_t)mp_get_res_zone_pop(tile);
    }

    sim->res_pop = (int16_t)(sim->res_pop + tpop);

    if (tpop > mp_get_random(sim, 35)) {
        /* Intenta conducir de residencial a comercial */
        trf_good = (int16_t)mp_traffic_make_traffic(sim, pos, MP_ZT_COMMERCIAL);
    } else {
        trf_good = 1;
    }

    if (trf_good == -1) {
        value = (int16_t)mp_get_land_pollution_value(sim, pos);
        mp_do_res_out(sim, pos, tpop, value);
        return;
    }

    /* Upstream: cortocircuito: si el tile es FREEZ no se tira el dado. */
    if (tile == MP_FREEZ || !(mp_get_random16(sim) & 7)) {

        locvalve = (int16_t)mp_eval_res(sim, pos, trf_good);
        zscore = (int16_t)(sim->res_valve + locvalve);

        if (!zone_power) {
            zscore = -500;
        }

        if (sim->ext) { /* D664: agua y atascos (modulos de ampliacion) */
            zscore = mp_ext_ajuste_zona(sim, pos, zscore, MP_ZT_RESIDENTIAL);
        }

        /* Upstream: los casts a `short` son parte del comportamiento (el
         * `short` de 16 bits con signo es lo que se compara). */
        if (zscore > -350 &&
            ((int16_t)(zscore - 26380) >
             (int16_t)mp_get_random16_signed(sim))) {

            if (!tpop && !(mp_get_random16(sim) & 3)) {
                mp_make_hospital(sim, pos);
                return;
            }

            value = (int16_t)mp_get_land_pollution_value(sim, pos);
            mp_do_res_in(sim, pos, tpop, value);
            return;
        }

        if (zscore < 350 &&
            ((int16_t)(zscore + 26380) <
             (int16_t)mp_get_random16_signed(sim))) {
            value = (int16_t)mp_get_land_pollution_value(sim, pos);
            mp_do_res_out(sim, pos, tpop, value);
        }
    }
}

/**
 * Inmigracion a la zona residencial actual.
 *
 * Port de `Micropolis::doResIn()`.
 */
void mp_do_res_in(MpSim *sim, const MpPosition *pos, int32_t pop, int32_t value)
{
    int16_t pollution = (int16_t)mp_map_world_get(&sim->pollution_density_map,
                                                   pos->pos_x, pos->pos_y);

    if (pollution > 128) {
        return;
    }

    MapTile tile = (MapTile)(mp_map_get_tile(sim, pos->pos_x, pos->pos_y) &
                             MP_LOMASK);

    if (tile == MP_FREEZ) {

        if (pop < 8) {
            mp_build_house(sim, pos, value);
            mp_inc_rate_of_growth(sim, pos, 1);
            return;
        }

        if (mp_map_world_get(&sim->population_density_map, pos->pos_x,
                             pos->pos_y) > 64) {
            mp_res_plop(sim, pos, 0, value);
            mp_inc_rate_of_growth(sim, pos, 8);
            return;
        }

        return;
    }

    if (pop < 40) {
        mp_res_plop(sim, pos, (pop / 8) - 1, value);
        mp_inc_rate_of_growth(sim, pos, 8);
    }

}

/**
 * Emigracion de la zona residencial actual.
 *
 * Port de `Micropolis::doResOut()`.
 */
void mp_do_res_out(MpSim *sim, const MpPosition *pos, int32_t pop, int32_t value)
{
    static const int16_t brdr[9] = { 0, 3, 6, 1, 4, 7, 2, 5, 8 };
    int16_t x, y, loc, z;

    if (!pop) {
        return;
    }

    if (pop > 16) {
        mp_res_plop(sim, pos, (pop - 24) / 8, value);
        mp_inc_rate_of_growth(sim, pos, -8);
        return;
    }

    if (pop == 16) {
        mp_inc_rate_of_growth(sim, pos, -8);
        mp_map_set_tile(sim, pos->pos_x, pos->pos_y,
                        (MapValue)(MP_FREEZ | MP_BLBNCNBIT | MP_ZONEBIT));
        for (x = (int16_t)(pos->pos_x - 1); x <= (int16_t)(pos->pos_x + 1);
             x++) {
            for (y = (int16_t)(pos->pos_y - 1); y <= (int16_t)(pos->pos_y + 1);
                 y++) {
                if (mp_test_bounds(x, y)) {
                    if ((mp_map_get_tile(sim, x, y) & MP_LOMASK) != MP_FREEZ) {
                        mp_map_set_tile(sim, x, y,
                                        (MapValue)(MP_LHTHR + value +
                                                   mp_get_random(sim, 2) +
                                                   MP_BLBNCNBIT));
                    }
                }
            }
        }
    }

    if (pop < 16) {
        mp_inc_rate_of_growth(sim, pos, -1);
        z = 0;
        for (x = (int16_t)(pos->pos_x - 1); x <= (int16_t)(pos->pos_x + 1);
             x++) {
            for (y = (int16_t)(pos->pos_y - 1); y <= (int16_t)(pos->pos_y + 1);
                 y++) {
                if (mp_test_bounds(x, y)) {
                    loc = (int16_t)(mp_map_get_tile(sim, x, y) & MP_LOMASK);
                    if ((loc >= MP_LHTHR) && (loc <= MP_HHTHR)) {
                        mp_map_set_tile(sim, x, y,
                                        (MapValue)(brdr[z] + MP_BLBNCNBIT +
                                                   MP_FREEZ - 4));
                        return;
                    }
                }
                /* Upstream: el `z++` esta FUERA del test de limites, asi
                 * que cuenta tambien los pares fuera del mapa. */
                z++;
            }
        }
    }
}

/**
 * Poblacion de una zona residencial segun su tile central.
 *
 * Port de `Micropolis::getResZonePop()`.
 */
int32_t mp_get_res_zone_pop(MapTile map_tile)
{
    /* Upstream: `short CzDen = ((mapTile - RZB) / 9) % 4;` -- la division
     * entera trunca hacia cero, tambien para valores negativos. */
    int16_t cz_den = (int16_t)(((int32_t)map_tile - MP_RZB) / 9) % 4;

    return (int32_t)(cz_den * 8 + 16);
}

/**
 * Coloca una zona residencial.
 *
 * Port de `Micropolis::resPlop()`.
 */
void mp_res_plop(MpSim *sim, const MpPosition *pos, int32_t den, int32_t value)
{
    int16_t base;

    base = (int16_t)(((value * 4 + den) * 9) + MP_RZB - 4);
    mp_zone_plop(sim, pos, base);
}

/**
 * Evalua una zona residencial.
 *
 * Port de `Micropolis::evalRes()`.
 */
int32_t mp_eval_res(const MpSim *sim, const MpPosition *pos, int32_t traf)
{
    int16_t value;

    if (traf < 0) {
        return -3000;
    }

    value = (int16_t)mp_map_world_get(&sim->land_value_map, pos->pos_x,
                                       pos->pos_y);
    value = (int16_t)(value - (int16_t)mp_map_world_get(
                                  &sim->pollution_density_map, pos->pos_x,
                                  pos->pos_y));

    if (value < 0) {
        value = 0;             /* limita a 0 */
    } else {
        value = (int16_t)MP_MIN(value * 32, 6000); /* limita a 6000 */
    }

    value = (int16_t)(value - 3000);

    return value;
}

/**
 * Gestiona una zona comercial.
 *
 * Port de `Micropolis::doCommercial()`.
 */
void mp_do_commercial(MpSim *sim, const MpPosition *pos, int zone_power)
{
    int16_t tpop;
    int16_t trf_good;
    int16_t zscore;
    int16_t locvalve;
    int16_t value;
    MapTile tile;

    tile = (MapTile)(mp_map_get_tile(sim, pos->pos_x, pos->pos_y) & MP_LOMASK);

    sim->com_zone_pop++;
    tpop = (int16_t)mp_get_com_zone_pop(tile);
    sim->com_pop = (int16_t)(sim->com_pop + tpop);

    if (tpop > mp_get_random(sim, 5)) {
        /* Intenta conducir de comercial a industrial */
        trf_good = (int16_t)mp_traffic_make_traffic(sim, pos, MP_ZT_INDUSTRIAL);
    } else {
        trf_good = 1;
    }

    if (trf_good == -1) {
        value = (int16_t)mp_get_land_pollution_value(sim, pos);
        mp_do_com_out(sim, pos, tpop, value);
        return;
    }

    if (!(mp_get_random16(sim) & 7)) {

        locvalve = (int16_t)mp_eval_com(sim, pos, trf_good);
        zscore = (int16_t)(sim->com_valve + locvalve);

        if (!zone_power) {
            zscore = -500;
        }

        if (sim->ext) { /* D664 */
            zscore = mp_ext_ajuste_zona(sim, pos, zscore, MP_ZT_COMMERCIAL);
        }

        /* Upstream: `TrfGood &&` va PRIMERO: si no hay trafico no se tira
         * el dado, y el cast a `short` es parte del comportamiento. */
        if (trf_good &&
            (zscore > -350) &&
            ((int16_t)(zscore - 26380) >
             (int16_t)mp_get_random16_signed(sim))) {
            value = (int16_t)mp_get_land_pollution_value(sim, pos);
            mp_do_com_in(sim, pos, tpop, value);
            return;
        }

        if ((zscore < 350) &&
            ((int16_t)(zscore + 26380) <
             (int16_t)mp_get_random16_signed(sim))) {
            value = (int16_t)mp_get_land_pollution_value(sim, pos);
            mp_do_com_out(sim, pos, tpop, value);
        }

    }

}

/**
 * Inmigracion a la zona comercial actual.
 *
 * Port de `Micropolis::doComIn()`.
 */
void mp_do_com_in(MpSim *sim, const MpPosition *pos, int32_t pop, int32_t value)
{
    int16_t z;

    z = (int16_t)mp_map_world_get(&sim->land_value_map, pos->pos_x,
                                   pos->pos_y);
    z = (int16_t)(z >> 5);

    if (pop > z) {
        return;
    }

    if (pop < 5) {
        mp_com_plop(sim, pos, pop, value);
        mp_inc_rate_of_growth(sim, pos, 8);
    }
}

/**
 * Emigracion de la zona comercial actual.
 *
 * Port de `Micropolis::doComOut()`.
 */
void mp_do_com_out(MpSim *sim, const MpPosition *pos, int32_t pop, int32_t value)
{
    if (pop > 1) {
        mp_com_plop(sim, pos, pop - 2, value);
        mp_inc_rate_of_growth(sim, pos, -8);
        return;
    }

    if (pop == 1) {
        mp_zone_plop(sim, pos, MP_COMBASE);
        mp_inc_rate_of_growth(sim, pos, -8);
    }
}

/**
 * Poblacion de una zona comercial segun su tile central.
 *
 * Port de `Micropolis::getComZonePop()`.
 */
int32_t mp_get_com_zone_pop(MapTile tile)
{
    int16_t cz_den;

    if (tile == MP_COMCLR) {
        return 0;
    }

    cz_den = (int16_t)((((int32_t)tile - MP_CZB) / 9) % 5 + 1);

    return cz_den;
}

/**
 * Construye una zona comercial.
 *
 * Port de `Micropolis::comPlop()`.
 */
void mp_com_plop(MpSim *sim, const MpPosition *pos, int32_t den, int32_t value)
{
    int16_t base;

    base = (int16_t)(((value * 5) + den) * 9 + MP_CZB - 4);
    mp_zone_plop(sim, pos, base);
}

/**
 * Evalua una zona comercial.
 *
 * Port de `Micropolis::evalCom()`.
 */
int32_t mp_eval_com(const MpSim *sim, const MpPosition *pos, int32_t traf)
{
    int16_t value;

    if (traf < 0) {
        return -3000;
    }

    value = (int16_t)mp_map_world_get(&sim->com_rate_map, pos->pos_x,
                                       pos->pos_y);

    return value;
}

/**
 * Gestiona una zona industrial.
 *
 * Port de `Micropolis::doIndustrial()`.
 */
void mp_do_industrial(MpSim *sim, const MpPosition *pos, int zone_power)
{
    int16_t tpop;
    int16_t zscore;
    int16_t trf_good;
    MapTile tile;

    tile = (MapTile)(mp_map_get_tile(sim, pos->pos_x, pos->pos_y) & MP_LOMASK);

    sim->ind_zone_pop++;
    mp_set_smoke(sim, pos, zone_power);
    tpop = (int16_t)mp_get_ind_zone_pop(tile);
    sim->ind_pop = (int16_t)(sim->ind_pop + tpop);

    if (tpop > mp_get_random(sim, 5)) {
        /* Intenta conducir de industrial a residencial */
        trf_good = (int16_t)mp_traffic_make_traffic(sim, pos, MP_ZT_RESIDENTIAL);
    } else {
        trf_good = 1;
    }

    if (trf_good == -1) {
        mp_do_ind_out(sim, pos, tpop, mp_get_random16(sim) & 1);
        return;
    }

    if (!(mp_get_random16(sim) & 7)) {
        zscore = (int16_t)(sim->ind_valve + mp_eval_ind(trf_good));

        if (!zone_power) {
            zscore = -500;
        }

        if (sim->ext) { /* D664 */
            zscore = mp_ext_ajuste_zona(sim, pos, zscore, MP_ZT_INDUSTRIAL);
        }

        if (zscore > -350 &&
            ((int16_t)(zscore - 26380) >
             (int16_t)mp_get_random16_signed(sim))) {
            mp_do_ind_in(sim, pos, tpop, mp_get_random16(sim) & 1);
            return;
        }

        if (zscore < 350 &&
            ((int16_t)(zscore + 26380) <
             (int16_t)mp_get_random16_signed(sim))) {
            mp_do_ind_out(sim, pos, tpop, mp_get_random16(sim) & 1);
        }
    }
}

/**
 * Inmigracion a la zona industrial actual.
 *
 * Port de `Micropolis::doIndIn()`.
 */
void mp_do_ind_in(MpSim *sim, const MpPosition *pos, int32_t pop, int32_t value)
{
    if (pop < 4) {
        mp_ind_plop(sim, pos, pop, value);
        mp_inc_rate_of_growth(sim, pos, 8);
    }
}

/**
 * Emigracion de la zona industrial actual.
 *
 * Port de `Micropolis::doIndOut()`.
 */
void mp_do_ind_out(MpSim *sim, const MpPosition *pos, int32_t pop, int32_t value)
{
    if (pop > 1) {
        mp_ind_plop(sim, pos, pop - 2, value);
        mp_inc_rate_of_growth(sim, pos, -8);
        return;
    }

    if (pop == 1) {
        mp_zone_plop(sim, pos, MP_INDBASE); /* zona industrial vacia */
        mp_inc_rate_of_growth(sim, pos, -8);
    }
}

/**
 * Poblacion de una zona industrial segun su tile central.
 *
 * Port de `Micropolis::getIndZonePop()`.
 */
int32_t mp_get_ind_zone_pop(MapTile tile)
{
    int16_t cz_den;

    if (tile == MP_INDCLR) {
        return 0;
    }

    cz_den = (int16_t)((((int32_t)tile - MP_IZB) / 9) % 4 + 1);

    return cz_den;
}

/**
 * Coloca una zona industrial alrededor del centro.
 *
 * Port de `Micropolis::indPlop()`.
 */
void mp_ind_plop(MpSim *sim, const MpPosition *pos, int32_t den, int32_t value)
{
    int16_t base = (int16_t)(((value * 4) + den) * 9 + MP_IND1);

    mp_zone_plop(sim, pos, base);
}

/**
 * Evalua una zona industrial.
 *
 * Port de `Micropolis::evalInd()`.
 */
int32_t mp_eval_ind(int32_t traf)
{
    if (traf < 0) {
        return -1000;
    }

    return 0;
}
