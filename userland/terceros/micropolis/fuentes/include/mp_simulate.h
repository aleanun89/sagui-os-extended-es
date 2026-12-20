/* mp_simulate.h
 *
 * Micropolis C -- nucleo de la simulacion (simulate.cpp).
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/simulate.cpp: el NUCLEO de
 * la simulacion mas los EFECTOS POR TILE.
 *
 * Nucleo: `doNilPower()`, `decTrafficMap()`, `decRateOfGrowthMap()`,
 * `initSimMemory()`, `simLoadInit()`, `setCommonInits()`, `setValves()`,
 * `clearCensus()`, `take10Census()`, `take120Census()`, `collectTax()`,
 * `updateFundEffects()` y `randomRubble()`.
 *
 * Efectos por tile: `mapScan()`, `doRoad()`, `doRail()`, `doRadTile()`,
 * `doBridge()`, `getBoatDistance()`, `doFire()`, `fireZone()`,
 * `doSpecialZone()`, `drawStadium()`, `doAirport()`, `coalSmoke()`,
 * `doMeltdown()` y `generateShip()`.
 *
 * Barrido: `doSimInit()`.
 *
 * PARIDAD
 * -------
 * Traduccion mecanica: mismas tablas, mismos truncamientos a `short` y
 * mismos *quirks* del upstream, cada uno documentado con su numero de linea
 * en el original (ver la cabecera de `src/core/mp_simulate.c`).
 *
 * TIPOS
 * -----
 *   `short`   -> int16_t
 *   `int`     -> int32_t
 *   `bool`    -> int
 *   `Quad`    -> int32_t
 *   `MapValue`-> uint16_t
 */

#ifndef MP_SIMULATE_H
#define MP_SIMULATE_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/**
 * Copia el mapa de la red electrica al bit `PWRBIT` de todas las zonas.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::doNilPower()` (simulate.cpp:311).
 */
void mp_do_nil_power(MpSim *sim);

/**
 * Decaece el mapa de densidad de trafico.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::decTrafficMap()` (simulate.cpp:327).
 */
void mp_dec_traffic_map(MpSim *sim);

/**
 * Decaece el mapa de velocidad de crecimiento.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::decRateOfGrowthMap()` (simulate.cpp:359).
 */
void mp_dec_rate_of_growth_map(MpSim *sim);

/**
 * Inicializa la memoria de la simulacion (ciudad nueva).
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::initSimMemory()` (simulate.cpp:389).
 */
void mp_init_sim_memory(MpSim *sim);

/**
 * Restaura el estado de la simulacion desde el historial auxiliar.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::simLoadInit()` (simulate.cpp:426).
 */
void mp_sim_load_init(MpSim *sim);

/**
 * Inicializaciones comunes a `initSimMemory()` y `simLoadInit()`.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::setCommonInits()` (simulate.cpp:534).
 */
void mp_set_common_inits(MpSim *sim);

/**
 * Calcula las valvulas de demanda (residencial, comercial e industrial).
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::setValves()` (simulate.cpp:546).
 */
void mp_set_valves(MpSim *sim);

/**
 * Pone a cero los contadores del censo.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::clearCensus()` (simulate.cpp:674).
 */
void mp_clear_census(MpSim *sim);

/**
 * Toma la muestra mensual del censo (graficas de 10 anos).
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::take10Census()` (simulate.cpp:712).
 */
void mp_take_10_census(MpSim *sim);

/**
 * Toma la muestra del censo de 120 anos (graficas largas).
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::take120Census()` (simulate.cpp:789).
 */
void mp_take_120_census(MpSim *sim);

/**
 * Recauda los impuestos y reparte el presupuesto.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::collectTax()` (simulate.cpp:838).
 */
void mp_collect_tax(MpSim *sim);

/**
 * Recalcula los efectos de la financiacion (carreteras, policia, bomberos).
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::updateFundEffects()` (simulate.cpp:894).
 */
void mp_update_fund_effects(MpSim *sim);

/**
 * Genera un tile de escombros aleatorio.
 *
 * @param sim Simulador.
 * @return Tile de escombros con el bit `BULLBIT`.
 *
 * Equivalente a `Micropolis::randomRubble()` (micropolis.h:2327).
 */
uint16_t mp_random_rubble(MpSim *sim);

/**
 * Genera un tile de fuego aleatorio.
 *
 * @param sim Simulador.
 * @return Tile de fuego con el bit `ANIMBIT`.
 *
 * Equivalente a `Micropolis::randomFire()` (micropolis.h:2321).
 */
uint16_t mp_random_fire(MpSim *sim);

/* ------------------------------------------------------------------ */
/* Efectos por tile                                                    */
/* ------------------------------------------------------------------ */

/**
 * Recorre una franja del mapa aplicando los efectos de cada tile.
 *
 * @param sim Simulador.
 * @param x1  Columna inicial (inclusive).
 * @param x2  Columna final (exclusive).
 *
 * Equivalente a `Micropolis::mapScan()` (simulate.cpp:929).
 */
void mp_map_scan(MpSim *sim, int32_t x1, int32_t x2);

/**
 * Gestiona un tile de carretera.
 *
 * @param sim Simulador.
 * @param pos Posicion de la carretera.
 *
 * Equivalente a `Micropolis::doRoad()` (simulate.cpp:1052).
 */
void mp_do_road(MpSim *sim, const MpPosition *pos);

/**
 * Gestiona un tile de via de tren.
 *
 * @param sim Simulador.
 * @param pos Posicion de la via.
 *
 * Equivalente a `Micropolis::doRail()` (simulate.cpp:1005).
 */
void mp_do_rail(MpSim *sim, const MpPosition *pos);

/**
 * Gestiona el decaimiento de un tile radioactivo.
 *
 * @param sim Simulador.
 * @param pos Posicion del tile.
 *
 * Equivalente a `Micropolis::doRadTile()` (simulate.cpp:1040).
 */
void mp_do_rad_tile(MpSim *sim, const MpPosition *pos);

/**
 * Gestiona un puente.
 *
 * @param sim  Simulador.
 * @param pos  Posicion del puente.
 * @param tile Tile del puente.
 * @return 1 si el puente se ha abierto o cerrado, 0 si no ha pasado nada.
 *
 * Equivalente a `Micropolis::doBridge()` (simulate.cpp:1125).
 */
int mp_do_bridge(MpSim *sim, const MpPosition *pos, MapTile tile);

/**
 * Distancia al barco mas cercano.
 *
 * Sin sprites, la distancia es siempre 99999 (lo mismo que el upstream sin
 * barcos en la lista de sprites).
 *
 * @param sim Simulador.
 * @param pos Posicion del puente.
 * @return Distancia al barco mas cercano.
 *
 * Equivalente a `Micropolis::getBoatDistance()` (simulate.cpp:1250).
 */
int32_t mp_get_boat_distance(const MpSim *sim, const MpPosition *pos);

/**
 * Gestiona un tile en llamas.
 *
 * @param sim Simulador.
 * @param pos Posicion del fuego.
 *
 * Equivalente a `Micropolis::doFire()` (simulate.cpp:1280).
 */
void mp_do_fire(MpSim *sim, const MpPosition *pos);

/**
 * Pone una zona en fuego: reduce su crecimiento y la deja aplastable.
 *
 * @param sim Simulador.
 * @param pos Posicion de la zona.
 * @param ch  Valor del mapa de la zona.
 *
 * Equivalente a `Micropolis::fireZone()` (simulate.cpp:1343).
 */
void mp_fire_zone(MpSim *sim, const MpPosition *pos, MapValue ch);

/**
 * Actualiza las zonas especiales (centrales, bomberos, policia, ...).
 *
 * @param sim      Simulador.
 * @param pos      Posicion de la zona.
 * @param power_on 1 si la zona tiene electricidad.
 *
 * Equivalente a `Micropolis::doSpecialZone()` (simulate.cpp:1431).
 */
void mp_do_special_zone(MpSim *sim, const MpPosition *pos, int power_on);

/**
 * Dibuja un estadio (lleno o vacio).
 *
 * @param sim   Simulador.
 * @param center Centro del estadio.
 * @param z     Tile base (MP_STADIUM o MP_FULLSTADIUM).
 *
 * Equivalente a `Micropolis::drawStadium()` (simulate.cpp:1610).
 */
void mp_draw_stadium(MpSim *sim, const MpPosition *center, MapTile z);

/**
 * Dibuja el humo de la central de carbon.
 *
 * @param sim Simulador.
 * @param pos Centro de la central.
 *
 * Equivalente a `Micropolis::coalSmoke()` (simulate.cpp:1648).
 */
void mp_coal_smoke(MpSim *sim, const MpPosition *pos);

/**
 * Genera un barco si no hay ninguno.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::generateShip()` (sprite.cpp:1853).
 */
void mp_generate_ship(MpSim *sim);

/**
 * Provoca un fundido de la central nuclear.
 *
 * @param sim Simulador.
 * @param pos Centro de la central.
 *
 * Equivalente a `Micropolis::doMeltdown()` (simulate.cpp:1668).
 */
void mp_do_meltdown(MpSim *sim, const MpPosition *pos);

/**
 * Inicializa la simulacion (ciudad nueva o recien cargada).
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::doSimInit()` (simulate.cpp:276).
 */
void mp_do_sim_init(MpSim *sim);

#ifdef __cplusplus
}
#endif

#endif /* MP_SIMULATE_H */
