/* mp_util.h
 *
 * Micropolis C -- utilidades (utilities.cpp / stubs.cpp).
 *
 * Port de las pequeñas funciones de ajuste que usan `fileio.cpp` y que el
 * port aun no tenia: `setAutoBulldoze()`, `setAutoBudget()`, `setAutoGoto()`,
 * `setEnableSound()`, `setPasses()`, `changeCensus()`, `invalidateMaps()`,
 * `setGameLevel()` y `setCleanCityName()`.
 *
 * Todas hacen ademas un `callback()` al cliente (el aviso de que la interfaz
 * tiene que redibujar algo). En el port esos callbacks no existen todavia:
 * la parte que SI cambia el estado del motor se replica, el aviso se
 * documenta y se deja para el cliente.
 */

#ifndef MP_UTIL_H
#define MP_UTIL_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Activa o desactiva el bulldozer automatico.
 *
 * @param sim   Simulador.
 * @param value 1 para activarlo, 0 para desactivarlo.
 *
 * Equivalente a `Micropolis::setAutoBulldoze()` (utilities.cpp:334).
 */
void mp_set_auto_bulldoze(MpSim *sim, int value);

/**
 * Activa o desactiva el presupuesto automatico.
 *
 * @param sim   Simulador.
 * @param value 1 para activarlo, 0 para desactivarlo.
 *
 * Equivalente a `Micropolis::setAutoBudget()` (utilities.cpp:320).
 */
void mp_set_auto_budget(MpSim *sim, int value);

/**
 * Activa o desactiva el "auto goto".
 *
 * @param sim   Simulador.
 * @param value 1 para activarlo, 0 para desactivarlo.
 *
 * Equivalente a `Micropolis::setAutoGoto()` (utilities.cpp:348).
 */
void mp_set_auto_goto(MpSim *sim, int value);

/**
 * Activa o desactiva el sonido.
 *
 * @param sim   Simulador.
 * @param value 1 para activarlo, 0 para desactivarlo.
 *
 * Equivalente a `Micropolis::setEnableSound()` (utilities.cpp:362).
 */
void mp_set_enable_sound(MpSim *sim, int value);

/**
 * Fija el numero de pasadas de simulacion por ciclo.
 *
 * @param sim    Simulador.
 * @param passes Numero de pasadas.
 *
 * Equivalente a `Micropolis::setPasses()` (utilities.cpp:189).
 */
void mp_set_passes(MpSim *sim, int32_t passes);

/**
 * Marca el censo como cambiado.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::changeCensus()` (graph.cpp:111).
 */
void mp_change_census(MpSim *sim);

/**
 * Avisa de que los mapas ya no son validos.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::invalidateMaps()` (stubs.cpp:303).
 */
void mp_invalidate_maps(MpSim *sim);

/**
 * Fija el nivel de dificultad.
 *
 * @param sim  Simulador.
 * @param level Nivel (MP_LEVEL_EASY, MP_LEVEL_MEDIUM o MP_LEVEL_HARD).
 *
 * Equivalente a `Micropolis::setGameLevel()` (utilities.cpp:227).
 */
void mp_set_game_level(MpSim *sim, int32_t level);

/**
 * Fija el nombre de la ciudad.
 *
 * @param sim  Simulador.
 * @param name Nombre (se copia; como maximo 63 caracteres).
 *
 * Equivalente a `Micropolis::setCleanCityName()` (utilities.cpp:264).
 */
void mp_set_clean_city_name(MpSim *sim, const char *name);

#ifdef __cplusplus
}
#endif

#endif /* MP_UTIL_H */
