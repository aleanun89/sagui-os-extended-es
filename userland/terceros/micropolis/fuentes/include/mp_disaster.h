/* mp_disaster.h
 *
 * Micropolis C -- desastres.
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/disasters.cpp (339 lineas).
 *
 * ALCANCE
 * -------
 * Se portan las diez funciones de `disasters.cpp` mas las piezas de
 * `sprite.cpp` que dependen de ellas (`makeTornado()`, `makeMonster()`,
 * `makeMonsterAt()` y `makeExplosion()`), porque su CONSUMO DE PRNG y sus
 * avisos son observables.
 *
 * Lo que NO se replica es la creacion de sprites (no existen en el port): se
 * conserva el consumo de azar y los `sendMessage()`, que si son observables.
 *
 * PARIDAD
 * -------
 * Traduccion mecanica: mismo numero y orden de llamadas al PRNG, mismas
 * probabilidades y mismos valores escritos en el mapa. Cada *quirk* del
 * upstream lleva su numero de linea en el original.
 */

#ifndef MP_DISASTER_H
#define MP_DISASTER_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/**
 * Ejecuta el turno de desastres.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::doDisasters()` (disasters.cpp:82).
 */
void mp_do_disasters(MpSim *sim);

/**
 * Ejecuta el desastre del escenario en curso, si lo hay.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::scenarioDisaster()` (disasters.cpp:148).
 */
void mp_scenario_disaster(MpSim *sim);

/**
 * Provoca el fundido de la primera central nuclear que encuentra.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::makeMeltdown()` (disasters.cpp:207).
 */
void mp_make_meltdown(MpSim *sim);

/**
 * Explota una bomba de fuego en una posicion aleatoria.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::fireBomb()` (disasters.cpp:223).
 */
void mp_fire_bomb(MpSim *sim);

/**
 * Lanza varias bombas de fuego sobre la ciudad.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::makeFireBombs()` (disasters.cpp:233).
 */
void mp_make_fire_bombs(MpSim *sim);

/**
 * Provoca un terremoto.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::makeEarthquake()` (disasters.cpp:247).
 */
void mp_make_earthquake(MpSim *sim);

/**
 * Enciende un fuego aleatorio (desastre o escenario).
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::setFire()` (disasters.cpp:275).
 */
void mp_set_fire(MpSim *sim);

/**
 * Enciende un fuego aleatorio (peticion del usuario).
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::makeFire()` (disasters.cpp:294).
 */
void mp_make_fire(MpSim *sim);

/**
 * Indica si un tile es vulnerable ante un terremoto.
 *
 * @param tem Valor del mapa.
 * @return 1 si el tile es vulnerable.
 *
 * Equivalente a `Micropolis::vulnerable()` (disasters.cpp:320).
 */
int mp_vulnerable(int32_t tem);

/**
 * Inunda muchos tiles de golpe.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::makeFlood()` (disasters.cpp:336).
 */
void mp_make_flood(MpSim *sim);

/**
 * Crea un monstruo (sprite y aviso).
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::makeMonster()` (sprite.cpp:1912).
 */
void mp_make_monster(MpSim *sim);

/**
 * Crea un monstruo en una posicion concreta.
 *
 * @param sim Simulador.
 * @param x   Columna del monstruo.
 * @param y   Fila del monstruo.
 *
 * Equivalente a `Micropolis::makeMonsterAt()` (sprite.cpp:1951).
 */
void mp_make_monster_at(MpSim *sim, int32_t x, int32_t y);

/**
 * Crea un tornado (sprite y aviso).
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::makeTornado()` (sprite.cpp:1991).
 */
void mp_make_tornado(MpSim *sim);

/**
 * Inunda el terreno alrededor de una posicion.
 *
 * @param sim Simulador.
 * @param pos Posicion alrededor de la que inunda.
 *
 * Equivalente a `Micropolis::doFlood()` (disasters.cpp:375).
 */
void mp_do_flood(MpSim *sim, const MpPosition *pos);

#ifdef __cplusplus
}
#endif

#endif /* MP_DISASTER_H */
