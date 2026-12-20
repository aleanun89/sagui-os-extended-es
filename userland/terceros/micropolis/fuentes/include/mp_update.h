/* mp_update.h
 *
 * Micropolis C -- actualizacion de los "cabeceras" de la interfaz.
 *
 * Port de la parte de MicropolisCore/src/MicropolisEngine/src/update.cpp que
 * necesita el modulo de presupuesto: `doUpdateHeads()` y sus ayudantes.
 *
 * PARIDAD
 * -------
 * El original notifica a la interfaz mediante `callback("update", ...)`. En
 * el port esas notificaciones se reducen a banderas de estado
 * (`must_update_funds`, `must_update_options`), de modo que el cliente puede
 * leer el estado cuando le convenga.
 *
 * TIPOS
 * -----
 *   `short` -> int16_t
 *   `int`   -> int32_t
 *   `bool`  -> int
 *   `Quad`  -> int32_t
 */

#ifndef MP_UPDATE_H
#define MP_UPDATE_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/**
 * Marca los fondos como desactualizados (`Micropolis::updateFunds`).
 *
 * @param sim Simulador.
 */
void mp_update_funds(MpSim *sim);

/**
 * Actualiza los fondos si estaban marcados
 * (`Micropolis::reallyUpdateFunds`).
 *
 * @param sim Simulador.
 */
void mp_really_update_funds(MpSim *sim);

/**
 * Actualiza la fecha de la ciudad (`Micropolis::updateDate`).
 *
 * @param sim Simulador.
 */
void mp_update_date(MpSim *sim);

/**
 * Actualiza el reloj de la ciudad (`Micropolis::doTimeStuff`).
 *
 * @param sim Simulador.
 */
void mp_do_time_stuff(MpSim *sim);

/**
 * Dibuja las valvulas de demanda (`Micropolis::drawValve`).
 *
 * @param sim Simulador.
 */
void mp_draw_valve(MpSim *sim);

/**
 * Dibuja las valvulas si estaban marcadas (`Micropolis::showValves`).
 *
 * @param sim Simulador.
 */
void mp_show_valves(MpSim *sim);

/**
 * Actualiza las opciones mostradas al usuario
 * (`Micropolis::updateOptions`).
 *
 * @param sim Simulador.
 */
void mp_update_options(MpSim *sim);

/**
 * Actualiza todo lo que la interfaz necesita saber
 * (`Micropolis::doUpdateHeads`).
 *
 * @param sim Simulador.
 */
void mp_do_update_heads(MpSim *sim);

/**
 * Fija el ano actual de la ciudad (`Micropolis::setYear`).
 *
 * @param sim  Simulador.
 * @param year Anio deseado.
 */
void mp_set_year(MpSim *sim, int32_t year);

#ifdef __cplusplus
}
#endif

#endif /* MP_UPDATE_H */
