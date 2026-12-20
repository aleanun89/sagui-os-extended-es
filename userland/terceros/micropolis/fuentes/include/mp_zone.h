/* mp_zone.h
 *
 * Micropolis C -- zonas (residencial, comercial, industrial, hospital, iglesia).
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/zone.cpp.
 *
 * PARIDAD
 * -------
 * Traduccion mecanica: mismo numero y orden de llamadas al PRNG, mismos
 * limites de bucle, mismas constantes y los mismos "bugs" del upstream
 * (ver los comentarios en mp_zone.c).
 *
 * DEPENDENCIAS
 * ------------
 * El C++ llama a dos funciones que viven en otros modulos:
 *
 *   - `makeTraffic()`   -> traffic.cpp   (aun no portado)
 *   - `doSpecialZone()` -> simulate.cpp  (aun no portado)
 *
 * Para que este modulo sea autocontenido y el motor siga enlazando, ambas
 * se reimplementan como helpers ESTATICOS dentro de mp_zone.c (con prefijo
 * `mp_zone_`). Son copias fidelity de sus originales: cuando traffic.cpp y
 * simulate.cpp se porten, estos helpers deberan sustituirse por las
 * versiones definitivas, con los nombres publicos sugeridos
 * `mp_make_traffic()` y `mp_do_special_zone()`.
 *
 * La pila ELECTRICA, en cambio, ya NO es local: la implementa `mp_power.c`
 * (`mp_push_power_stack()`), porque la consume `doPowerScan()` (power.cpp).
 * Este modulo la usa a traves de esa funcion publica, de modo que hay una
 * sola pila compartida, igual que en el original.
 *
 * Lo unico que no se reproduce (y que no afecta al estado del motor ni al
 * PRNG) es la creacion de sprites: el sistema de sprites todavia no esta
 * portado.
 */

#ifndef MP_ZONE_H
#define MP_ZONE_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Constantes del original que faltan en mp_types.h                   */
/* ------------------------------------------------------------------ */

/**
 * Primer tile del puerto (`PORTBASE` en micropolis.h).
 *
 * mp_scan.h ya lo define con el mismo valor; el guard evita la
 * redefinicion si ambos headers se incluyen en el mismo fichero.
 */
#ifndef MP_PORTBASE
#define MP_PORTBASE 693
#endif

/** Centro de la central de carbon (`POWERPLANT`). */
#define MP_POWERPLANT 750

/** Centro de la central nuclear (`NUCLEAR`). */
#define MP_NUCLEAR 816

/** Primer tile de la animacion de humo (`SMOKEBASE`). */
#define MP_SMOKEBASE 852

/** Iglesias extendidas: base de la iglesia 1 (`CHURCH1BASE`). */
#define MP_CHURCH1BASE 956

/** Centro de la iglesia 1 (`CHURCH1`). */
#define MP_CHURCH1 960

/** Centro de la iglesia 2 (`CHURCH2`). */
#define MP_CHURCH2 969

/** Centro de la iglesia 3 (`CHURCH3`). */
#define MP_CHURCH3 978

/** Centro de la iglesia 4 (`CHURCH4`). */
#define MP_CHURCH4 987

/** Centro de la iglesia 5 (`CHURCH5`). */
#define MP_CHURCH5 996

/** Centro de la iglesia 6 (`CHURCH6`). */
#define MP_CHURCH6 1005

/** Centro de la iglesia 7 (`CHURCH7`). */
#define MP_CHURCH7 1014

/** Ultimo tile de las iglesias extendidas (`CHURCH7LAST`). */
#define MP_CHURCH7LAST 1018

/** Centro del puerto (`PORT`). */
#define MP_PORT 698

/** Centro del aeropuerto (`AIRPORT`). */
#define MP_AIRPORT 716

/** Tile del radar del aeropuerto (`RADAR`). */
#define MP_RADAR 711

/** Primer tile de la animacion del radar (`RADAR0`). */
#define MP_RADAR0 832

/** Centro de la estacion de bomberos (`FIRESTATION`). */
#define MP_FIRESTATION 765

/** Centro de la comisaria (`POLICESTATION`). */
#define MP_POLICESTATION 774

/** Centro del estadio (`STADIUM`). */
#define MP_STADIUM 784

/** Centro del estadio con partido (`FULLSTADIUM`). */
#define MP_FULLSTADIUM 800

/** Primer tile del partido de futbol (`FOOTBALLGAME1`). */
#define MP_FOOTBALLGAME1 932

/** Segundo tile del partido de futbol (`FOOTBALLGAME2`). */
#define MP_FOOTBALLGAME2 940

/** Animaciones del humo de la central de carbon. */
#define MP_COALSMOKE1 916
#define MP_COALSMOKE2 920
#define MP_COALSMOKE3 924
#define MP_COALSMOKE4 928

/** Tiles industriales usados por `setSmoke()`. */
#define MP_IND4 649
#define MP_IND5 650
#define MP_IND6 676
#define MP_IND7 677
#define MP_IND8 686
#define MP_IND9 689

/* `MP_MAX_TRAFFIC_DISTANCE`, `MP_TRAFFIC_STACK_SIZE` y `MP_POWER_STACK_SIZE`
 * viven ahora en `include/mp_types.h`, porque `MpSim` los necesita para sus
 * arrays de pila y `mp_types.h` es el header base de la API. */

/* ------------------------------------------------------------------ */
/* Tipos de zona destino (`ZoneType` del original)                    */
/* ------------------------------------------------------------------ */

/** Tipos de zona a los que puede conducir el trafico. */
enum MpZoneType {
    MP_ZT_COMMERCIAL = 0,  /**< Zona comercial. */
    MP_ZT_INDUSTRIAL = 1,  /**< Zona industrial. */
    MP_ZT_RESIDENTIAL = 2, /**< Zona residencial. */

    MP_ZT_NUM_DESTINATIONS = 3 /**< Numero de tipos de zona. */
};

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/**
 * Gestiona una zona.
 *
 * @param sim  Simulador.
 * @param pos  Posicion de la zona.
 *
 * Equivalente a `Micropolis::doZone()`: reparte la zona entre residencial,
 * comercial, industrial, hospital/iglesia y zonas especiales.
 */
void mp_do_zone(MpSim *sim, const MpPosition *pos);

/**
 * Gestiona la reparacion o retirada de hospitales e iglesias.
 *
 * @param sim  Simulador.
 * @param pos  Posicion del hospital o la iglesia.
 */
void mp_do_hospital_church(MpSim *sim, const MpPosition *pos);

/**
 * Pone el humo de las zonas industriales.
 *
 * @param sim        Simulador.
 * @param pos        Posicion de la zona.
 * @param zone_power 1 si la zona tiene electricidad.
 */
void mp_set_smoke(MpSim *sim, const MpPosition *pos, int zone_power);

/**
 * Construye un hospital o una iglesia nueva si hacen falta.
 *
 * @param sim  Simulador.
 * @param pos  Posicion del centro de la nueva zona.
 */
void mp_make_hospital(MpSim *sim, const MpPosition *pos);

/**
 * Valor del terreno en una posicion, corregido por contaminacion.
 *
 * @param sim  Simulador.
 * @param pos  Posicion de interes.
 * @return 0 (bajo) .. 3 (alto).
 */
int32_t mp_get_land_pollution_value(const MpSim *sim, const MpPosition *pos);

/**
 * Modifica el mapa de velocidad de crecimiento en una posicion.
 *
 * @param sim    Simulador.
 * @param pos    Posicion a modificar.
 * @param amount Cantidad de cambio (puede ser negativa).
 */
void mp_inc_rate_of_growth(MpSim *sim, const MpPosition *pos, int32_t amount);

/**
 * Coloca una zona de 3x3 alrededor del tile central.
 *
 * @param sim  Simulador.
 * @param pos  Posicion del centro de la zona.
 * @param base Tile del extremo superior izquierdo.
 * @return 1 si la construccion se pudo hacer, 0 si no.
 */
int mp_zone_plop(MpSim *sim, const MpPosition *pos, int32_t base);

/**
 * Cuenta las casas sueltas de una zona residencial.
 *
 * @param sim  Simulador.
 * @param pos  Posicion de la zona residencial.
 * @return Numero de casas de un solo tile.
 */
int32_t mp_do_free_pop(const MpSim *sim, const MpPosition *pos);

/**
 * Copia el valor de la red electrica al mapa.
 *
 * @param sim  Simulador.
 * @param pos  Posicion a la que copiar.
 * @return 1 si el tile tiene electricidad, 0 si no.
 */
int mp_set_zone_power(MpSim *sim, const MpPosition *pos);

/**
 * Intenta construir una casa en una zona residencial.
 *
 * @param sim   Simulador.
 * @param pos   Centro de la zona.
 * @param value Valor a construir (valor del terreno).
 */
void mp_build_house(MpSim *sim, const MpPosition *pos, int32_t value);

/**
 * Evalua si un solar sirve para una casa nueva.
 *
 * @param sim  Simulador.
 * @param x    Coordenada X del solar.
 * @param y    Coordenada Y del solar.
 * @return Idoneidad del solar (-1 si no vale).
 */
int32_t mp_eval_lot(const MpSim *sim, int32_t x, int32_t y);

/**
 * Gestiona una zona residencial.
 *
 * @param sim        Simulador.
 * @param pos        Centro de la zona residencial.
 * @param zone_power 1 si la zona tiene electricidad.
 */
void mp_do_residential(MpSim *sim, const MpPosition *pos, int zone_power);

/**
 * Inmigracion a la zona residencial actual.
 *
 * @param sim   Simulador.
 * @param pos   Posicion del tile.
 * @param pop   Poblacion.
 * @param value Valor del terreno corregido por contaminacion.
 */
void mp_do_res_in(MpSim *sim, const MpPosition *pos, int32_t pop, int32_t value);

/**
 * Emigracion de la zona residencial actual.
 *
 * @param sim   Simulador.
 * @param pos   Posicion del tile.
 * @param pop   Poblacion.
 * @param value Valor del terreno corregido por contaminacion.
 */
void mp_do_res_out(MpSim *sim, const MpPosition *pos, int32_t pop, int32_t value);

/**
 * Poblacion de una zona residencial segun su tile central.
 *
 * @param map_tile Tile central de la zona residencial.
 * @return Poblacion de la zona (16, 24, 32, 40, ...).
 */
int32_t mp_get_res_zone_pop(MapTile map_tile);

/**
 * Coloca una zona residencial.
 *
 * @param sim   Simulador.
 * @param pos   Centro de la zona.
 * @param den   Densidad de poblacion (0..3).
 * @param value Valor del terreno (0..3); mayor es mejor.
 */
void mp_res_plop(MpSim *sim, const MpPosition *pos, int32_t den, int32_t value);

/**
 * Evalua una zona residencial.
 *
 * @param sim   Simulador.
 * @param pos   Posicion de la zona.
 * @param traf  Resultado del intento de trafico.
 * @return Valoracion de la zona.
 */
int32_t mp_eval_res(const MpSim *sim, const MpPosition *pos, int32_t traf);

/**
 * Gestiona una zona comercial.
 *
 * @param sim        Simulador.
 * @param pos        Posicion de la zona comercial.
 * @param zone_power 1 si la zona tiene electricidad.
 */
void mp_do_commercial(MpSim *sim, const MpPosition *pos, int zone_power);

/**
 * Inmigracion a la zona comercial actual.
 *
 * @param sim   Simulador.
 * @param pos   Posicion del tile.
 * @param pop   Poblacion.
 * @param value Valor del terreno corregido por contaminacion.
 */
void mp_do_com_in(MpSim *sim, const MpPosition *pos, int32_t pop, int32_t value);

/**
 * Emigracion de la zona comercial actual.
 *
 * @param sim   Simulador.
 * @param pos   Posicion del tile.
 * @param pop   Poblacion.
 * @param value Valor del terreno corregido por contaminacion.
 */
void mp_do_com_out(MpSim *sim, const MpPosition *pos, int32_t pop, int32_t value);

/**
 * Poblacion de una zona comercial segun su tile central.
 *
 * @param tile Tile central de la zona comercial.
 * @return Poblacion de la zona.
 */
int32_t mp_get_com_zone_pop(MapTile tile);

/**
 * Construye una zona comercial.
 *
 * @param sim   Simulador.
 * @param pos   Centro de la zona.
 * @param den   Densidad.
 * @param value Valor del terreno corregido por contaminacion.
 */
void mp_com_plop(MpSim *sim, const MpPosition *pos, int32_t den, int32_t value);

/**
 * Evalua una zona comercial.
 *
 * @param sim   Simulador.
 * @param pos   Posicion de la zona.
 * @param traf  Resultado del intento de trafico.
 * @return Valoracion de la zona.
 */
int32_t mp_eval_com(const MpSim *sim, const MpPosition *pos, int32_t traf);

/**
 * Gestiona una zona industrial.
 *
 * @param sim        Simulador.
 * @param pos        Posicion de la zona industrial.
 * @param zone_power 1 si la zona tiene electricidad.
 */
void mp_do_industrial(MpSim *sim, const MpPosition *pos, int zone_power);

/**
 * Inmigracion a la zona industrial actual.
 *
 * @param sim   Simulador.
 * @param pos   Centro de la zona industrial.
 * @param pop   Poblacion de la zona.
 * @param value Valor del terreno (parece aleatorio).
 */
void mp_do_ind_in(MpSim *sim, const MpPosition *pos, int32_t pop, int32_t value);

/**
 * Emigracion de la zona industrial actual.
 *
 * @param sim   Simulador.
 * @param pos   Centro de la zona industrial.
 * @param pop   Poblacion de la zona.
 * @param value Valor del terreno (parece aleatorio).
 */
void mp_do_ind_out(MpSim *sim, const MpPosition *pos, int32_t pop, int32_t value);

/**
 * Poblacion de una zona industrial segun su tile central.
 *
 * @param tile Tile central de la zona industrial.
 * @return Poblacion de la zona.
 */
int32_t mp_get_ind_zone_pop(MapTile tile);

/**
 * Coloca una zona industrial alrededor del centro.
 *
 * @param sim   Simulador.
 * @param pos   Centro de la zona industrial.
 * @param den   Densidad de poblacion (0, 1, 2 o 3).
 * @param value Valor del terreno (0 o 1).
 */
void mp_ind_plop(MpSim *sim, const MpPosition *pos, int32_t den, int32_t value);

/**
 * Evalua una zona industrial.
 *
 * @param traf Resultado del intento de trafico.
 * @return Valoracion de la zona.
 */
int32_t mp_eval_ind(int32_t traf);

#ifdef __cplusplus
}
#endif

#endif /* MP_ZONE_H */
