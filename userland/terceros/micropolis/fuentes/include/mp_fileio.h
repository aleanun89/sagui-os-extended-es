/* mp_fileio.h
 *
 * Micropolis C -- lectura y escritura de ciudades y escenarios (fileio.cpp).
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/fileio.cpp (523 lineas):
 * `loadFileDir()`, `loadFile()`, `saveFile()`, `loadScenario()` y
 * `didLoadScenario()`.
 *
 * FORMATO DE FICHERO
 * ------------------
 * El formato es el del original y NO se puede cambiar (los ficheros de
 * ciudad y los 8 escenarios originales tienen que cargarse tal cual):
 *
 *     offset  tamano   contenido
 *     ------  -------  ---------------------------------------------
 *        0      480    resHist        (240 shorts)
 *      480      480    comHist        (240 shorts)
 *      960      480    indHist        (240 shorts)
 *     1440      480    crimeHist      (240 shorts)
 *     1920      480    pollutionHist  (240 shorts)
 *     2400      480    moneyHist      (240 shorts)
 *     2880      240    miscHist       (120 shorts)
 *     3120    24000    mapa de tiles  (12000 shorts, columna-mayor)
 *     ------  -------  ---------------------------------------------
 *     total  27120    bytes
 *
 * El tamano del fichero se comprueba: si no es exactamente 27120 bytes, la
 * carga falla.
 *
 * NOTA SOBRE LOS HISTORIALES
 * --------------------------
 * El original reserva cada historial con `newPtr(HISTORY_LENGTH)`, es decir
 * `malloc(480)` BYTES = 240 `short`, aunque los trata como si tuvieran 480
 * posiciones. El port reserva 480 (el doble) y usa los mismos indices, asi
 * que el resultado es identico.
 */

#ifndef MP_FILEIO_H
#define MP_FILEIO_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/**
 * Carga los datos crudos de una ciudad desde un fichero.
 *
 * @param sim      Simulador.
 * @param filename Nombre del fichero.
 * @param dir      Directorio donde esta el fichero, o NULL.
 * @return 1 si la carga fue correcta, 0 si no.
 *
 * Equivalente a `Micropolis::loadFileDir()` (fileio.cpp:203).
 */
int mp_load_file_dir(MpSim *sim, const char *filename, const char *dir);

/**
 * Carga una ciudad y deja el simulador listo para jugar.
 *
 * @param sim      Simulador.
 * @param filename Nombre del fichero.
 * @return 1 si la carga fue correcta, 0 si no.
 *
 * Equivalente a `Micropolis::loadFile()` (fileio.cpp:254).
 */
int mp_load_file(MpSim *sim, const char *filename);

/**
 * Guarda la ciudad en un fichero.
 *
 * @param sim      Simulador.
 * @param filename Nombre del fichero.
 * @return 1 si se guardo correctamente, 0 si no.
 *
 * Equivalente a `Micropolis::saveFile()` (fileio.cpp:340).
 */
int mp_save_file(MpSim *sim, const char *filename);

/**
 * Carga uno de los ocho escenarios.
 *
 * @param sim          Simulador.
 * @param scenario     Escenario (MP_SC_DULLSVILLE..MP_SC_RIO_DE_JANEIRO).
 * @param resource_dir Directorio donde estan los ficheros `snro.NNN`.
 *
 * Equivalente a `Micropolis::loadScenario()` (fileio.cpp:404).
 */
void mp_load_scenario(MpSim *sim, int32_t scenario, const char *resource_dir);

/**
 * Avisa al cliente de que se ha cargado un escenario.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::didLoadScenario()` (fileio.cpp:499).
 */
void mp_did_load_scenario(MpSim *sim);

#ifdef __cplusplus
}
#endif

#endif /* MP_FILEIO_H */
