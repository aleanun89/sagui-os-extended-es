/* mp_scan.c
 *
 * Micropolis C -- escaneres del motor (densidad, contaminacion, crimen).
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/scan.cpp.
 *
 * PARIDAD
 * -------
 * Este fichero es una traduccion mecanica del C++ original. Se conservan
 * deliberadamente las rarezas del upstream (truncamientos a Byte, clamps
 * en orden distinto, llamadas al PRNG condicionales, etc.). Cada una de
 * ellas lleva un comentario que lo indica.
 *
 * MAPAS
 * -----
 * En el original `MapByte2` / `MapByte4` / `MapShort8` guardan datos de
 * 8 bits (Byte) o de 16 bits (short). En el port todos los mapas son
 * `MpMap` con datos `int16_t`, asi que donde el original escribe en un
 * mapa de Byte se recorta explicitamente a 8 bits (`(uint8_t)`) para
 * reproducir el truncamiento del upstream.
 */

#include "mp_scan.h"
#include "mp_ext.h"

#include <string.h>

/* ------------------------------------------------------------------ */
/* `newMapFlags`                                                       */
/* ------------------------------------------------------------------ */

/*
 * El original declara `short newMapFlags[MAP_TYPE_COUNT]` dentro de
 * `Micropolis` y lo limpia en el constructor (`memset` en init()). En el
 * port el array vive en `MpSim` (`sim->new_map_flags`).
 *
 * Upstream: los flags solo se ponen a 1 en los escaneres (scan.cpp) y en
 * la fase de trafico (simulate.cpp); nunca se borran durante la partida.
 */
void mp_scan_set_map_flag(MpSim *sim, int type, int value)
{
    if (type >= 0 && type < MP_MAP_TYPE_COUNT) {
        sim->new_map_flags[type] = (int16_t)value;
    }
}

int mp_scan_get_map_flag(const MpSim *sim, int type)
{
    if (type >= 0 && type < MP_MAP_TYPE_COUNT) {
        return sim->new_map_flags[type];
    }

    return 0;
}

/* ------------------------------------------------------------------ */
/* Helpers locales                                                     */
/* ------------------------------------------------------------------ */

/**
 * Copia el contenido de `src` en `dst`.
 *
 * Equivalente a la asignacion de mapas del original
 * (`fireStationEffectMap = fireStationMap;`), que copia `MAP_W * MAP_H`
 * valores en modo columna-mayor. Los dos mapas son del mismo tipo
 * (MapShort8), asi que las dimensiones coinciden.
 */
static void mp_map_copy(MpMap *dst, const MpMap *src)
{
    int32_t i;
    int32_t count = src->w * src->h;

    for (i = 0; i < count; i++) {
        dst->data[i] = src->data[i];
    }
}

/**
 * Suaviza un mapa de estaciones (bomberos o policia).
 *
 * Port de `smoothStationMap()` (scan.cpp).
 *
 * El original copia el mapa en `tempMap` y lee SIEMPRE de la copia,
 * escribiendo sobre el mapa original: es decir, el suavizado no ve los
 * valores que va escribiendo. Se reproduce con un buffer local.
 */
static void mp_smooth_station_map(MpMap *map)
{
    int16_t temp[MP_MAP_SHORT8_CELLS];
    int32_t x, y;
    int32_t w = map->w;
    int32_t h = map->h;

    /* El original solo usa esta funcion con mapas MapShort8 (15 x 13). */
    if ((w * h) > MP_MAP_SHORT8_CELLS) {
        return;
    }

    /* MapShort8 tempMap(*map); */
    memcpy(temp, map->data, (size_t)(w * h) * sizeof(int16_t));

    for (x = 0; x < w; x++) {
        for (y = 0; y < h; y++) {
            /* Upstream: `edge` es `short`, asi que cada operacion se
             * recorta a 16 bits con signo. */
            int16_t edge = 0;

            if (x > 0) {
                edge = (int16_t)(edge + temp[(x - 1) * h + y]);
            }
            if (x < w - 1) {
                edge = (int16_t)(edge + temp[(x + 1) * h + y]);
            }
            if (y > 0) {
                edge = (int16_t)(edge + temp[x * h + (y - 1)]);
            }
            if (y < h - 1) {
                edge = (int16_t)(edge + temp[x * h + (y + 1)]);
            }
            edge = (int16_t)(temp[x * h + y] + edge / 4);
            map->data[x * h + y] = (int16_t)(edge / 2);
        }
    }
}

/**
 * Suaviza un mapa de bytes de un bloque a otro, con o sin dithering.
 *
 * Port de `smoothDitherMap()` (scan.cpp).
 */
static void mp_smooth_dither_map(const MpMap *src_map, MpMap *dest_map,
                                  int dither_flag)
{
    int32_t w = src_map->w;
    int32_t h = src_map->h;

    if (dither_flag) {
        int32_t x;
        int32_t y = 0;
        int32_t z = 0;
        int32_t dir = 1;

        for (x = 0; x < w; x++) {
            for (; y != h && y != -1; y += dir) {
                z +=
                    mp_map_get(src_map, (x == 0) ? x : (x - 1), y) +
                    mp_map_get(src_map, (x == w - 1) ? x : (x + 1), y) +
                    mp_map_get(src_map, x, (y == 0) ? (0) : (y - 1)) +
                    mp_map_get(src_map, x, (y == (h - 1)) ? y : (y + 1)) +
                    mp_map_get(src_map, x, y);
                {
                    /* Upstream: `Byte val = (Byte)(z / 4);` -- el cast a Byte
                     * recorta a 8 bits (z puede llegar a 319). */
                    uint8_t val = (uint8_t)(z / 4);
                    mp_map_set(dest_map, x, y, (int16_t)val);
                }
                z &= 3;
            }
            dir = -dir;
            y += dir;
        }
    } else {
        int32_t x, y;

        for (x = 0; x < w; x++) {
            for (y = 0; y < h; y++) {
                /* Upstream: `short z` -- los valores se recortan a 16 bits. */
                int16_t z = 0;

                if (x > 0) {
                    z = (int16_t)(z + mp_map_get(src_map, x - 1, y));
                }
                if (x < w - 1) {
                    z = (int16_t)(z + mp_map_get(src_map, x + 1, y));
                }
                if (y > 0) {
                    z = (int16_t)(z + mp_map_get(src_map, x, y - 1));
                }
                if (y < (h - 1)) {
                    z = (int16_t)(z + mp_map_get(src_map, x, y + 1));
                }
                z = (int16_t)((z + mp_map_get(src_map, x, y)) >> 2);
                if (z > 255) {
                    z = 255;
                }
                mp_map_set(dest_map, x, y, (int16_t)(uint8_t)z);
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Helpers de zonas (viven en zone.cpp en el original)                 */
/* ------------------------------------------------------------------ */

/*
 * `getPopulationDensity()` llama a cuatro funciones que estan definidas en
 * zone.cpp (`doFreePop`, `getResZonePop`, `getComZonePop`, `getIndZonePop`).
 * Ese modulo lo porta otro worker, asi que aqui se replican como helpers
 * estaticos para que este fichero sea autocontenido. Son funciones puras
 * (salvo `doFreePop`, que solo lee el mapa), asi que el resultado es
 * identico al que daria zone.cpp.
 */

/**
 * Cuenta las casas sueltas de una zona residencial.
 *
 * Port de `Micropolis::doFreePop()` (zone.cpp).
 */
static int32_t mp_scan_do_free_pop(const MpSim *sim, const MpPosition *pos)
{
    int16_t count = 0;
    int16_t x, y;

    for (x = (int16_t)(pos->pos_x - 1); x <= (int16_t)(pos->pos_x + 1); x++) {
        for (y = (int16_t)(pos->pos_y - 1); y <= (int16_t)(pos->pos_y + 1);
             y++) {
            if (x >= 0 && x < MP_WORLD_W && y >= 0 && y < MP_WORLD_H) {
                MapTile tile = (MapTile)(mp_map_get_tile(sim, x, y) & MP_LOMASK);
                if (tile >= MP_LHTHR && tile <= MP_HHTHR) {
                    count++;
                }
            }
        }
    }

    return count;
}

/**
 * Poblacion de una zona residencial.
 *
 * Port de `Micropolis::getResZonePop()` (zone.cpp).
 */
static int32_t mp_scan_get_res_zone_pop(MapTile map_tile)
{
    /* Upstream: `short CzDen = ((mapTile - RZB) / 9) % 4;` -- la division
     * entera trunca hacia cero, tambien para valores negativos. */
    int16_t cz_den = (int16_t)(((int32_t)map_tile - MP_RZB) / 9) % 4;

    return (int32_t)(cz_den * 8 + 16);
}

/**
 * Poblacion de una zona comercial.
 *
 * Port de `Micropolis::getComZonePop()` (zone.cpp).
 */
static int32_t mp_scan_get_com_zone_pop(MapTile tile)
{
    int16_t cz_den;

    if (tile == MP_COMCLR) {
        return 0;
    }

    cz_den = (int16_t)((((int32_t)tile - MP_CZB) / 9) % 5 + 1);

    return cz_den;
}

/**
 * Poblacion de una zona industrial.
 *
 * Port de `Micropolis::getIndZonePop()` (zone.cpp).
 */
static int32_t mp_scan_get_ind_zone_pop(MapTile tile)
{
    int16_t cz_den;

    if (tile == MP_INDCLR) {
        return 0;
    }

    cz_den = (int16_t)((((int32_t)tile - MP_IZB) / 9) % 4 + 1);

    return cz_den;
}

/* ------------------------------------------------------------------ */
/* scan.cpp                                                            */
/* ------------------------------------------------------------------ */

/**
 * Suaviza el mapa de bomberos y genera el mapa de efecto.
 *
 * Port de `Micropolis::fireAnalysis()`.
 */
void mp_fire_analysis(MpSim *sim)
{
    mp_smooth_station_map(&sim->fire_station_map);
    mp_smooth_station_map(&sim->fire_station_map);
    mp_smooth_station_map(&sim->fire_station_map);

    /* fireStationEffectMap = fireStationMap; */
    mp_map_copy(&sim->fire_station_effect_map, &sim->fire_station_map);

    sim->new_map_flags[MP_MAP_TYPE_FIRE_RADIUS] = 1;
    sim->new_map_flags[MP_MAP_TYPE_DYNAMIC] = 1;
}

/**
 * Calcula la densidad de poblacion, el centro de ciudad y el comRateMap.
 *
 * Port de `Micropolis::populationDensityScan()`.
 *
 * Upstream: `tempMap1` es un MapByte2 (60 x 50) y `populationDensityMap`
 * tambien, de modo que la copia final es 1:1 celda a celda.
 */
void mp_population_density_scan(MpSim *sim)
{
    MpQuad xtot = 0;
    MpQuad ytot = 0;
    MpQuad ztot = 0;
    int32_t x, y, i;
    int32_t count;

    /* sets: populationDensityMap, comRateMap */
    mp_map_clear(&sim->temp_map1);

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            MapValue map_value = mp_map_get_tile(sim, x, y);

            if (map_value & MP_ZONEBIT) {
                MapTile map_tile = (MapTile)(map_value & MP_LOMASK);
                MpPosition pos;
                int32_t pop;

                pos.pos_x = x;
                pos.pos_y = y;

                pop = mp_get_population_density(sim, &pos, map_tile) * 8;
                pop = MP_MIN(pop, 254);

                mp_map_world_set(&sim->temp_map1, x, y, (int16_t)(uint8_t)pop);
                xtot += x;
                ytot += y;
                ztot++;
            }
        }
    }

    mp_do_smooth1(sim); /* temp_map1 -> temp_map2 */
    mp_do_smooth2(sim); /* temp_map2 -> temp_map1 */
    mp_do_smooth1(sim); /* temp_map1 -> temp_map2 */

    /* Copia tempMap2 a populationDensityMap, multiplicando por 2.
     * Upstream: `destMap[i] = srcMap[i] * 2;` sobre Byte -> el resultado
     * se recorta a 8 bits (p. ej. 200 * 2 = 400 -> 144). */
    count = sim->temp_map2.w * sim->temp_map2.h;
    for (i = 0; i < count; i++) {
        sim->population_density_map.data[i] =
            (int16_t)(uint8_t)(sim->temp_map2.data[i] * 2);
    }

    mp_compute_com_rate_map(sim); /* Compute the comRateMap */

    /* Compute new city center */
    if (ztot > 0) { /* Find Center of Mass for City */
        sim->city_center_x = (int16_t)(xtot / ztot);
        sim->city_center_y = (int16_t)(ytot / ztot);
    } else {
        /* if pop==0 center of map is city center */
        sim->city_center_x = (int16_t)(MP_WORLD_W / 2);
        sim->city_center_y = (int16_t)(MP_WORLD_H / 2);
    }

    /* Set flags for updated maps */
    sim->new_map_flags[MP_MAP_TYPE_POPULATION_DENSITY] = 1;
    sim->new_map_flags[MP_MAP_TYPE_RATE_OF_GROWTH] = 1;
    sim->new_map_flags[MP_MAP_TYPE_DYNAMIC] = 1;
}

/**
 * Poblacion de una zona.
 *
 * Port de `Micropolis::getPopulationDensity()`.
 */
int32_t mp_get_population_density(const MpSim *sim, const MpPosition *pos,
                                  MapTile tile)
{
    int32_t pop;

    if (tile == MP_FREEZ) {
        pop = mp_scan_do_free_pop(sim, pos);
        return pop;
    }

    if (tile < MP_COMBASE) {
        pop = mp_scan_get_res_zone_pop(tile);
        return pop;
    }

    if (tile < MP_INDBASE) {
        pop = mp_scan_get_com_zone_pop(tile) * 8;
        return pop;
    }

    if (tile < MP_PORTBASE) {
        pop = mp_scan_get_ind_zone_pop(tile) * 8;
        return pop;
    }

    return 0;
}

/**
 * Contaminacion, valor del terreno y suavizado del terreno.
 *
 * Port de `Micropolis::pollutionTerrainLandValueScan()`.
 */
void mp_pollution_terrain_land_value_scan(MpSim *sim)
{
    MpQuad ptot, lv_tot;
    int32_t x, y, z, dis;
    int32_t pollution_level, loc, world_x, world_y, mx, my;
    int32_t pnum, lv_num, pmax;
    int32_t lv_map_w = sim->land_value_map.w;
    int32_t lv_map_h = sim->land_value_map.h;

    /* tempMap3 es un mapa de densidad de desarrollo, suavizado hacia
     * terrainMap. */
    mp_map_clear(&sim->temp_map3);

    lv_tot = 0;
    lv_num = 0;

    for (x = 0; x < lv_map_w; x++) {
        for (y = 0; y < lv_map_h; y++) {
            int land_value_flag = 0;

            pollution_level = 0;
            land_value_flag = 0;
            world_x = x * 2;
            world_y = y * 2;

            for (mx = world_x; mx <= world_x + 1; mx++) {
                for (my = world_y; my <= world_y + 1; my++) {
                    loc = (int32_t)(mp_map_get_tile(sim, mx, my) & MP_LOMASK);
                    if (loc) {
                        if (loc < MP_RUBBLE) {
                            /* Increment terrain memory.
                             * Upstream: `Byte value = tempMap3.get(...);
                             * tempMap3.set(..., value + 15);` -> el +15 se
                             * recorta a 8 bits. */
                            uint8_t value = (uint8_t)mp_map_get(&sim->temp_map3,
                                                                 x >> 1, y >> 1);
                            mp_map_set(&sim->temp_map3, x >> 1, y >> 1,
                                       (int16_t)(uint8_t)(value + 15));
                            continue;
                        }
                        pollution_level += mp_get_pollution_value(loc);
                        if (loc >= MP_ROADBASE) {
                            land_value_flag = 1;
                        }
                    }
                }
            }

            /* XXX ??? This might have to do with the radiation tile returning
             * -40. (bloque comentado en el original, no se porta) */

            pollution_level = MP_MIN(pollution_level, 255);
            mp_map_set(&sim->temp_map1, x, y,
                       (int16_t)(uint8_t)pollution_level);

            if (land_value_flag) { /* LandValue Equation */
                dis = 34 - mp_get_city_center_distance(sim, world_x, world_y) / 2;
                dis = dis << 2;
                dis += mp_map_get(&sim->terrain_density_map, x >> 1, y >> 1);
                dis -= mp_map_get(&sim->pollution_density_map, x, y);
                if (mp_map_get(&sim->crime_rate_map, x, y) > 190) {
                    dis -= 20;
                }
                dis = mp_clamp32(dis, 1, 250);
                mp_map_set(&sim->land_value_map, x, y, (int16_t)(uint8_t)dis);
                lv_tot += dis;
                lv_num++;
            } else {
                mp_map_set(&sim->land_value_map, x, y, 0);
            }
        }
    }

    if (lv_num > 0) {
        sim->land_value_average = (int16_t)(lv_tot / lv_num);
    } else {
        sim->land_value_average = 0;
    }

    mp_do_smooth1(sim); /* temp_map1 -> temp_map2 */
    mp_do_smooth2(sim); /* temp_map2 -> temp_map1 */

    pmax = 0;
    pnum = 0;
    ptot = 0;

    for (x = 0; x < MP_WORLD_W; x += sim->pollution_density_map.block) {
        for (y = 0; y < MP_WORLD_H; y += sim->pollution_density_map.block) {
            z = mp_map_world_get(&sim->temp_map1, x, y);
            mp_map_world_set(&sim->pollution_density_map, x, y,
                             (int16_t)(uint8_t)z);

            if (z) { /* get pollute average */
                pnum++;
                ptot += z;
                /* find max pol for monster
                 * Upstream: el sorteo solo ocurre cuando `z == pmax`
                 * (cortocircuito del `||`). */
                if (z > pmax ||
                    (z == pmax && (mp_get_random16(sim) & 3) == 0)) {
                    pmax = z;
                    sim->pollution_max_x = (int16_t)x;
                    sim->pollution_max_y = (int16_t)y;
                }
            }
        }
    }

    if (pnum) {
        sim->pollution_average = (int16_t)(ptot / pnum);
    } else {
        sim->pollution_average = 0;
    }

    mp_smooth_terrain(sim);

    sim->new_map_flags[MP_MAP_TYPE_POLLUTION] = 1;
    sim->new_map_flags[MP_MAP_TYPE_LAND_VALUE] = 1;
    sim->new_map_flags[MP_MAP_TYPE_DYNAMIC] = 1;

    /* D664: valor del suelo del transporte publico y contaminacion de las vias. */
    if (sim->ext) {
        mp_ext_tras_suelo(sim);
    }
}

/**
 * Contaminacion de un tile.
 *
 * Port de `Micropolis::getPollutionValue()`.
 */
int32_t mp_get_pollution_value(int32_t loc)
{
    if (loc < MP_POWERBASE) {

        if (loc >= MP_HTRFBASE) {
            return /* 25 */ 75; /* heavy traf */
        }

        if (loc >= MP_LTRFBASE) {
            return /* 10 */ 50; /* light traf */
        }

        if (loc < MP_ROADBASE) {

            if (loc > MP_FIREBASE) {
                return /* 60 */ 90;
            }

            /* XXX: Why negative pollution from radiation? */
            if (loc >= MP_RADTILE) {
                return /* -40 */ 255; /* radioactivity */
            }

        }
        return 0;
    }

    if (loc <= MP_LASTIND) {
        return 0;
    }

    if (loc < MP_PORTBASE) {
        return 50; /* Ind */
    }

    if (loc <= MP_LASTPOWERPLANT) {
        return /* 60 */ 100; /* prt, aprt, cpp */
    }

    return 0;
}

/**
 * Distancia Manhattan al centro de la ciudad.
 *
 * Port de `Micropolis::getCityCenterDistance()`.
 */
int32_t mp_get_city_center_distance(const MpSim *sim, int32_t x, int32_t y)
{
    int32_t x_dis, y_dis;

    if (x > sim->city_center_x) {
        x_dis = x - sim->city_center_x;
    } else {
        x_dis = sim->city_center_x - x;
    }

    if (y > sim->city_center_y) {
        y_dis = y - sim->city_center_y;
    } else {
        y_dis = sim->city_center_y - y;
    }

    return MP_MIN(x_dis + y_dis, 64);
}

/**
 * Suaviza el mapa de policia y calcula la tasa de crimen.
 *
 * Port de `Micropolis::crimeScan()`.
 */
void mp_crime_scan(MpSim *sim)
{
    MpQuad totz = 0;
    int32_t numz = 0;
    int32_t cmax = 0;
    int32_t x, y;

    mp_smooth_station_map(&sim->police_station_map);
    mp_smooth_station_map(&sim->police_station_map);
    mp_smooth_station_map(&sim->police_station_map);

    for (x = 0; x < MP_WORLD_W; x += sim->crime_rate_map.block) {
        for (y = 0; y < MP_WORLD_H; y += sim->crime_rate_map.block) {
            int32_t z = mp_map_world_get(&sim->land_value_map, x, y);

            if (z > 0) {
                ++numz;
                z = 128 - z;
                z += mp_map_world_get(&sim->population_density_map, x, y);
                z = MP_MIN(z, 300);
                z -= mp_map_world_get(&sim->police_station_map, x, y);
                z = mp_clamp32(z, 0, 250);
                mp_map_world_set(&sim->crime_rate_map, x, y,
                                 (int16_t)(uint8_t)z);
                totz += z;

                /* Update new crime hot-spot
                 * Upstream: el sorteo solo ocurre cuando `z == cmax`
                 * (cortocircuito del `||`). */
                if (z > cmax ||
                    (z == cmax && (mp_get_random16(sim) & 3) == 0)) {
                    cmax = z;
                    sim->crime_max_x = (int16_t)x;
                    sim->crime_max_y = (int16_t)y;
                }

            } else {
                mp_map_world_set(&sim->crime_rate_map, x, y, 0);
            }
        }
    }

    if (numz > 0) {
        sim->crime_average = (int16_t)(totz / numz);
    } else {
        sim->crime_average = 0;
    }

    /* policeStationEffectMap = policeStationMap; */
    mp_map_copy(&sim->police_station_effect_map, &sim->police_station_map);

    sim->new_map_flags[MP_MAP_TYPE_CRIME] = 1;
    sim->new_map_flags[MP_MAP_TYPE_POLICE_RADIUS] = 1;
    sim->new_map_flags[MP_MAP_TYPE_DYNAMIC] = 1;
}

/**
 * Suaviza la densidad del terreno.
 *
 * Port de `Micropolis::smoothTerrain()`.
 */
void mp_smooth_terrain(MpSim *sim)
{
    int32_t w = sim->terrain_density_map.w;
    int32_t h = sim->terrain_density_map.h;

    if (sim->don_dither & 1) {
        int32_t x;
        int32_t y = 0;
        int32_t dir = 1;
        uint32_t z = 0;

        for (x = 0; x < w; x++) {
            for (; y != h && y != -1; y += dir) {
                z += (uint32_t)(
                    mp_map_get(&sim->temp_map3, (x == 0) ? x : (x - 1), y) +
                    mp_map_get(&sim->temp_map3, (x == (w - 1)) ? x : (x + 1), y) +
                    mp_map_get(&sim->temp_map3, x, (y == 0) ? (0) : (y - 1)) +
                    mp_map_get(&sim->temp_map3, x, (y == (h - 1)) ? y : (y + 1)) +
                    (mp_map_get(&sim->temp_map3, x, y) << 2));
                {
                    /* Upstream: `Byte val = (Byte)(z / 8);` -- recorte a
                     * 8 bits (z / 8 puede pasar de 255). */
                    uint8_t val = (uint8_t)(z / 8);
                    mp_map_set(&sim->terrain_density_map, x, y, (int16_t)val);
                }
                z &= 0x7u;
            }
            dir = -dir;
            y += dir;
        }
    } else {
        int32_t x, y;

        for (x = 0; x < w; x++) {
            for (y = 0; y < h; y++) {
                uint32_t z = 0;

                if (x > 0) {
                    z += (uint32_t)mp_map_get(&sim->temp_map3, x - 1, y);
                }
                if (x < (w - 1)) {
                    z += (uint32_t)mp_map_get(&sim->temp_map3, x + 1, y);
                }
                if (y > 0) {
                    z += (uint32_t)mp_map_get(&sim->temp_map3, x, y - 1);
                }
                if (y < (h - 1)) {
                    z += (uint32_t)mp_map_get(&sim->temp_map3, x, y + 1);
                }
                {
                    /* Upstream: `Byte val = (Byte)(z / 4 + tempMap3.get(x, y)) / 2;`
                     * El cast a Byte se aplica ANTES de dividir entre 2, asi
                     * que el recorte a 8 bits ocurre antes de la division. */
                    uint8_t tmp = (uint8_t)(z / 4 +
                                            mp_map_get(&sim->temp_map3, x, y));
                    uint8_t val = (uint8_t)(tmp / 2);
                    mp_map_set(&sim->terrain_density_map, x, y, (int16_t)val);
                }
            }
        }
    }
}

/**
 * Suaviza tempMap1 hacia tempMap2.
 *
 * Port de `Micropolis::doSmooth1()`.
 */
void mp_do_smooth1(MpSim *sim)
{
    mp_smooth_dither_map(&sim->temp_map1, &sim->temp_map2, sim->don_dither & 2);
}

/**
 * Suaviza tempMap2 hacia tempMap1.
 *
 * Port de `Micropolis::doSmooth2()`.
 */
void mp_do_smooth2(MpSim *sim)
{
    mp_smooth_dither_map(&sim->temp_map2, &sim->temp_map1, sim->don_dither & 4);
}

/**
 * Calcula la distancia al centro de ciudad en todo el mapa.
 *
 * Port de `Micropolis::computeComRateMap()`.
 */
void mp_compute_com_rate_map(MpSim *sim)
{
    int32_t x, y;
    int32_t w = sim->com_rate_map.w;
    int32_t h = sim->com_rate_map.h;

    for (x = 0; x < w; x++) {
        for (y = 0; y < h; y++) {
            int16_t z = (int16_t)(mp_get_city_center_distance(sim, x * 8, y * 8) / 2); /* 0..32 */
            z = (int16_t)(z * 4); /* 0..128 */
            z = (int16_t)(64 - z); /* 64..-64 */
            mp_map_set(&sim->com_rate_map, x, y, z);
        }
    }
}
