/* mp_scan.h
 *
 * Micropolis C -- escaneres del motor (densidad, contaminacion, crimen).
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/scan.cpp.
 *
 * PARIDAD
 * -------
 * Traduccion mecanica: mismo numero y orden de llamadas al PRNG, mismos
 * limites de bucle, mismas constantes y los mismos "bugs" del upstream
 * (ver los comentarios en mp_scan.c).
 *
 * NOTA
 * ----
 * El original guarda en `Micropolis` el array `short newMapFlags[]`. En el
 * port ese array vive en `MpSim` (`sim->new_map_flags[]`), asi que los
 * escaneres escriben directamente en el, igual que el original.
 */

#ifndef MP_SCAN_H
#define MP_SCAN_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Constantes del original que faltan en mp_types.h                   */
/* ------------------------------------------------------------------ */

/** Primer tile del puerto (`PORTBASE` en micropolis.h). */
#define MP_PORTBASE 693

/** Ultimo tile de la central de carbon (`LASTPOWERPLANT`). */
#define MP_LASTPOWERPLANT 760

/**
 * Numero de celdas de un mapa `MapShort8` (15 x 13).
 *
 * Es el tamano del buffer local que usa `smoothStationMap()` para la copia
 * del mapa (`MapShort8 tempMap(*map)`).
 */
#define MP_MAP_SHORT8_CELLS (15 * 13)

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/** Suaviza el mapa de bomberos y calcula el radio de cobertura. */
void mp_fire_analysis(MpSim *sim);

/** Calcula la densidad de poblacion, el centro de ciudad y el comRateMap. */
void mp_population_density_scan(MpSim *sim);

/**
 * Poblacion de una zona.
 *
 * @param sim  Simulador.
 * @param pos  Posicion de la zona.
 * @param tile Tile (caracter) de la zona.
 * @return Poblacion de la zona.
 */
int32_t mp_get_population_density(const MpSim *sim, const MpPosition *pos,
                                  MapTile tile);

/** Calcula contaminacion, valor del terreno y suaviza el terreno. */
void mp_pollution_terrain_land_value_scan(MpSim *sim);

/**
 * Contaminacion de un tile.
 *
 * @param loc Caracter del tile.
 * @return Valor de la contaminacion (0..255; mayor es peor).
 */
int32_t mp_get_pollution_value(int32_t loc);

/**
 * Distancia Manhattan entre unas coordenadas de mundo y el centro de la
 * ciudad.
 *
 * @param sim Simulador.
 * @param x   Coordenada X de mundo.
 * @param y   Coordenada Y de mundo.
 * @return Distancia Manhattan (|dx| + |dy|), como maximo 64.
 */
int32_t mp_get_city_center_distance(const MpSim *sim, int32_t x, int32_t y);

/** Suaviza el mapa de policia y calcula la tasa de crimen. */
void mp_crime_scan(MpSim *sim);

/** Suaviza la densidad del terreno (con o sin dithering). */
void mp_smooth_terrain(MpSim *sim);

/** Suaviza `temp_map1` hacia `temp_map2`. */
void mp_do_smooth1(MpSim *sim);

/** Suaviza `temp_map2` hacia `temp_map1`. */
void mp_do_smooth2(MpSim *sim);

/** Calcula la distancia al centro de ciudad en todo el mapa (`comRateMap`). */
void mp_compute_com_rate_map(MpSim *sim);

/* ------------------------------------------------------------------ */
/* Banderas de mapas invalidados (`newMapFlags`)                      */
/* ------------------------------------------------------------------ */

/**
 * Marca un tipo de mapa como invalitado.
 *
 * @param sim   Simulador.
 * @param type  Tipo de mapa (enum MpMapType).
 * @param value Valor a guardar (0 o 1).
 */
void mp_scan_set_map_flag(MpSim *sim, int type, int value);

/** Devuelve la bandera de invalidacion de un tipo de mapa. */
int mp_scan_get_map_flag(const MpSim *sim, int type);

#ifdef __cplusplus
}
#endif

#endif /* MP_SCAN_H */
