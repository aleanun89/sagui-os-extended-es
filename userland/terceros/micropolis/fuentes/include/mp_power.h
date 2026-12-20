/* mp_power.h
 *
 * Micropolis C -- red electrica.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/power.cpp (185 lineas).
 *
 * PARIDAD
 * -------
 * Traduccion mecanica del C++ original: mismo recorrido de la pila electrica,
 * mismo orden de las direcciones y mismos limites. Se replican los *quirks*
 * del upstream (ver los comentarios en mp_power.c), que estan documentados con
 * su numero de linea en el original.
 *
 * La pila electrica (`powerStackXY` y `powerStackPointer`) es un miembro de la
 * clase `Micropolis` en el original, asi que en el port vive en `MpSim` (ver
 * `include/mp_sim.h`). La implementacion de la pila es UNICA y esta en
 * `src/core/mp_power.c`: `zone.cpp` la usa a traves de `mp_push_power_stack()`.
 */

#ifndef MP_POWER_H
#define MP_POWER_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/**
 * Busca un tile conductor sin corriente en la direccion indicada.
 *
 * @param sim      Simulador.
 * @param pos      Posicion de partida.
 * @param test_dir Direccion a investigar (ver MpDirection2).
 * @return 1 si hay un tile conductor sin corriente en esa direccion, 0 si no.
 *
 * Equivalente a `Micropolis::testForConductive()` (power.cpp:94).
 */
int mp_test_for_conductive(MpSim *sim, const MpPosition *pos, int32_t test_dir);

/**
 * Recorre el mapa buscando los tiles con corriente y los copia al mapa de la
 * red electrica (`powerGridMap`).
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::doPowerScan()` (power.cpp:115).
 */
void mp_do_power_scan(MpSim *sim);

/**
 * Apila una posicion en la pila electrica.
 *
 * @param sim Simulador.
 * @param pos Posicion a apilar.
 *
 * Equivalente a `Micropolis::pushPowerStack()` (power.cpp:163).
 */
void mp_push_power_stack(MpSim *sim, const MpPosition *pos);

/**
 * Extrae una posicion de la pila electrica.
 *
 * @param sim Simulador.
 * @param pos Destino de la posicion extraida.
 *
 * Equivalente a `Micropolis::pullPowerStack()` (power.cpp:177).
 */
void mp_pull_power_stack(MpSim *sim, MpPosition *pos);

#ifdef __cplusplus
}
#endif

#endif /* MP_POWER_H */
