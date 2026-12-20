/* mp_traffic.h
 *
 * Micropolis C -- trafico (traffic.cpp).
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/traffic.cpp: la busqueda de
 * caminos por carretera entre zonas y el reparto de la densidad de trafico.
 *
 * ANTECEDENTE
 * -----------
 * Estas funciones estaban duplicadas como `static` dentro de `mp_zone.c`,
 * porque `traffic.cpp` no se habia portado todavia. Este modulo es la UNICA
 * implementacion: `mp_zone.c` llama a estas funciones publicas.
 *
 * PARIDAD
 * -------
 * Traduccion mecanica: mismas tablas, mismo consumo de PRNG y mismos
 * *quirks* del upstream, cada uno documentado con su numero de linea en el
 * original (ver la cabecera de `src/core/mp_traffic.c`).
 */

#ifndef MP_TRAFFIC_H
#define MP_TRAFFIC_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/**
 * Indica si un tile se puede usar como carretera.
 *
 * @param mv Valor del mapa (con bits de estado).
 * @return 1 si el tile sirve como carretera.
 *
 * Equivalente a `Micropolis::roadTest()` (traffic.cpp:491).
 */
int mp_traffic_road_test(MapValue mv);

/**
 * Busca una carretera en el perimetro de una zona.
 *
 * @param sim Simulador.
 * @param pos Posicion de partida; se actualiza si se encuentra carretera.
 * @return 1 si se ha encontrado una carretera.
 *
 * Equivalente a `Micropolis::findPerimeterRoad()` (traffic.cpp:227).
 */
int mp_traffic_find_perimeter_road(MpSim *sim, MpPosition *pos);

/**
 * Tile vecino en direccion cardinal.
 *
 * @param sim          Simulador.
 * @param pos          Posicion actual.
 * @param dir          Direccion (MP_DIR2_NORTH..MP_DIR2_WEST).
 * @param default_tile Valor devuelto si el vecino esta fuera del mapa.
 * @return Tile del vecino (con los bits de estado puestos a cero).
 *
 * Equivalente a `Micropolis::getTileFromMap()` (traffic.cpp:395).
 */
MapTile mp_traffic_get_tile_from_map(const MpSim *sim, const MpPosition *pos,
                                     int32_t dir, MapTile default_tile);

/**
 * Intenta conducir un tile en una direccion.
 *
 * @param sim      Simulador.
 * @param pos      Posicion actual.
 * @param dir_last Direccion prohibida (para no dar la vuelta).
 * @return Direccion elegida, o MP_DIR2_INVALID si no hay salida.
 *
 * Equivalente a `Micropolis::tryGo()` (traffic.cpp:344).
 */
int32_t mp_traffic_try_go(MpSim *sim, const MpPosition *pos, int32_t dir_last);

/**
 * Empuja una posicion a la pila de trafico.
 *
 * @param sim Simulador.
 * @param pos Posicion a apilar.
 *
 * Equivalente a `Micropolis::pushPos()` (traffic.cpp:198).
 */
void mp_traffic_push_pos(MpSim *sim, const MpPosition *pos);

/**
 * Saca una posicion de la pila de trafico.
 *
 * @param sim Simulador.
 * @return Posicion desapilada.
 *
 * Equivalente a `Micropolis::pullPos()` (traffic.cpp:211).
 */
MpPosition mp_traffic_pull_pos(MpSim *sim);

/**
 * Indica si el viaje ha llegado a su destino.
 *
 * @param sim       Simulador.
 * @param pos       Posicion actual.
 * @param dest_zone Tipo de zona de destino.
 * @return 1 si ha llegado.
 *
 * Equivalente a `Micropolis::driveDone()` (traffic.cpp:441).
 */
int mp_traffic_drive_done(const MpSim *sim, const MpPosition *pos,
                           int32_t dest_zone);

/**
 * Intenta conducir hasta un tipo de zona.
 *
 * @param sim       Simulador.
 * @param start_pos Posicion de partida.
 * @param dest_zone Tipo de zona de destino.
 * @return 1 si se ha llegado, 0 si no.
 *
 * Equivalente a `Micropolis::tryDrive()` (traffic.cpp:297).
 */
int mp_traffic_try_drive(MpSim *sim, const MpPosition *start_pos,
                         int32_t dest_zone);

/**
 * Actualiza el mapa de densidad de trafico con las posiciones del viaje.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::addToTrafficDensityMap()` (traffic.cpp:153).
 */
void mp_traffic_add_to_traffic_density_map(MpSim *sim);

/**
 * Busca una conexion por carretera desde una posicion.
 *
 * @param sim       Simulador.
 * @param start_pos Posicion de partida.
 * @param dest      Tipo de zona de destino (MP_ZT_*).
 * @return 1 si hay conexion, 0 si no se encuentra, -1 si no hay carretera.
 *
 * Equivalente a `Micropolis::makeTraffic(const Position &, ZoneType)`
 * (traffic.cpp:122).
 */
int32_t mp_traffic_make_traffic(MpSim *sim, const MpPosition *start_pos,
                                 int32_t dest);

#ifdef __cplusplus
}
#endif

#endif /* MP_TRAFFIC_H */
