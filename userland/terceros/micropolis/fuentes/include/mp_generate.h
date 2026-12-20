/* mp_generate.h
 *
 * Micropolis C -- generacion del terreno.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/generate.cpp
 * (parte de terreno; `generateSomeCity()` NO se porta, ver mp_generate.c).
 *
 * PARIDAD
 * -------
 * El port reproduce bit a bit el original: mismo numero y orden de llamadas
 * al generador pseudoaleatorio, mismos limites de bucle, mismas constantes
 * y los mismos "bugs" del upstream (ver los comentarios en mp_generate.c).
 */

#ifndef MP_GENERATE_H
#define MP_GENERATE_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Constantes                                                          */
/* ------------------------------------------------------------------ */

/**
 * Radio por defecto de una isla.
 *
 * En el original: `static const int ISLAND_RADIUS = 18;` (generate.h).
 */
#define MP_ISLAND_RADIUS 18

/* ------------------------------------------------------------------ */
/* Modificaciones pendientes (ToolEffects minimo)                       */
/* ------------------------------------------------------------------ */

/**
 * Modificaciones del mundo pendientes de aplicar.
 *
 * Equivalente minimo de `ToolEffects`: el original acumula las escrituras
 * en un mapa de modificaciones y las aplica al final con `modifyWorld()`.
 * En la ruta del terreno (`smoothTreesAt`) solo se produce una modificacion
 * por llamada, asi que basta con guardar la ultima.
 */
typedef struct MpTreeEffects {
    int32_t x;         /**< Coordenada X de la modificacion pendiente. */
    int32_t y;         /**< Coordenada Y de la modificacion pendiente. */
    MapValue value;    /**< Valor pendiente. */
    int valid;         /**< 1 si hay una modificacion pendiente. */
} MpTreeEffects;

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/**
 * Genera un mapa nuevo para una ciudad.
 *
 * @param sim  Simulador.
 * @param seed Semilla inicial del generador pseudoaleatorio.
 *
 * Reproduce `Micropolis::generateMap(int seed)`: siembra el PRNG, construye
 * la tierra, traza el rio, pone los lagos, suaviza el rio y anade arboles.
 */
void mp_generate_map(MpSim *sim, int32_t seed);

/** Vacia todo el mundo a tiles DIRT (`Micropolis::clearMap`). */
void mp_clear_map(MpSim *sim);

/** Borra todo lo que no sea madera (`Micropolis::clearUnnatural`). */
void mp_clear_unnatural(MpSim *sim);

/** Construye una isla desnuda rodeada de 5 tiles de rio. */
void mp_make_naked_island(MpSim *sim);

/** Construye una isla nueva: isla desnuda + rio suavizado + arboles. */
void mp_make_island(MpSim *sim);

/** Crea varios lagos segun `terrain_lake_level`. */
void mp_make_lakes(MpSim *sim);

/** Crea un lago aleatorio en torno a `pos`. */
void mp_make_single_lake(MpSim *sim, const MpPosition *pos);

/** Siembra un monton de arboles cerca de (xloc, yloc). */
void mp_tree_splash(MpSim *sim, int16_t xloc, int16_t yloc);

/** Siembra arboles por todo el mundo y los suaviza dos veces. */
void mp_do_trees(MpSim *sim);

/** Suaviza el cauce de los rios. */
void mp_smooth_river(MpSim *sim);

/** Indica si un valor de mapa es un arbol. */
int mp_is_tree(MapValue cell);

/** Suaviza los arboles de todo el mapa. */
void mp_smooth_trees(MpSim *sim);

/**
 * Suaviza los arboles en una posicion (variante de 3 argumentos).
 *
 * @param preserve Si es distinto de 0, no borra el arbol cuando el
 *                 patron resultante es 0 (arbol "preservado").
 */
void mp_smooth_trees_at(MpSim *sim, int32_t x, int32_t y, int preserve);

/**
 * Suaviza los arboles en una posicion (variante con efectos pendientes).
 *
 * @param effects Modificaciones pendientes; la llamada deja la escritura
 *                en `effects` sin aplicarla al mapa. No puede ser NULL.
 */
void mp_smooth_trees_at_ex(MpSim *sim, int32_t x, int32_t y, int preserve,
                           MpTreeEffects *effects);

/** Traza los rios a partir de `terrain_pos`. */
void mp_do_rivers(MpSim *sim, const MpPosition *terrain_pos);

/**
 * Traza un rio grande.
 *
 * @return Ultima direccion local del terreno usada.
 */
int32_t mp_do_b_river(MpSim *sim, const MpPosition *river_pos,
                      int32_t river_dir, int32_t terrain_dir);

/**
 * Traza un rio pequeño.
 *
 * @return Ultima direccion local del terreno usada.
 */
int32_t mp_do_s_river(MpSim *sim, const MpPosition *river_pos,
                      int32_t river_dir, int32_t terrain_dir);

/** Pone `m_char` en el mapa si es posible. */
void mp_put_on_map(MpSim *sim, MapValue m_char, int16_t x_loc, int16_t y_loc);

/** Pone una forma de rio grande (rombo de 9x9) con esquina en `pos`. */
void mp_plop_b_river(MpSim *sim, const MpPosition *pos);

/** Pone una forma de rio pequeño (rombo de 6x6) con esquina en `pos`. */
void mp_plop_s_river(MpSim *sim, const MpPosition *pos);

/** Suaviza el agua: marca las orillas y unifica los rios. */
void mp_smooth_water(MpSim *sim);

#ifdef __cplusplus
}
#endif

#endif /* MP_GENERATE_H */
