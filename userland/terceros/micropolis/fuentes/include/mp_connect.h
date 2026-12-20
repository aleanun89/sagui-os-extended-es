/* mp_connect.h
 *
 * Micropolis C -- conexion de vias, carreteras y lineas electricas.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/connect.cpp (734
 * lineas).
 *
 * PARIDAD
 * -------
 * Traduccion mecanica del C++ original. Se conservan las rarezas del upstream:
 *
 *   - El auto-nivelado de `connectTile()` solo mira el bit `BULLBIT` del tile
 *     pendiente, no el valor del tile ("Maybe this should check BULLBIT
 *     instead of checking tile values?", connect.cpp:148).
 *   - `layRoad()` escribe `HBRIDGE | BULLBIT` SIN el bit `BURNBIT`, al
 *     contrario que el resto de los casos (connect.cpp:282).
 *   - `layRail()` y `layWire()` normalizan el tile ANTES del `switch`, pero
 *     `layRoad()` no (connect.cpp:264 frente a connect.cpp:359).
 *   - La comprobacion de los vecinos usa rangos disjuntos: `VRAIL` en un caso
 *     y `> VRAIL` en el siguiente (connect.cpp:388 frente a connect.cpp:378).
 *
 * TIPOS
 * -----
 *   `short`    -> int16_t
 *   `int`      -> int32_t
 *   `bool`     -> int
 *   `MapTile`  -> uint16_t
 *   `MapValue` -> uint16_t
 *
 * DEPENDENCIAS
 * ------------
 *   - `tool.cpp` -> mp_tool.c (los efectos pendientes: `ToolEffects`).
 *
 * `connect.cpp` y `tool.cpp` son mutuosamente dependientes: `connectTile()`
 * usa los efectos que acumulan las herramientas y `checkBorder()` llama a
 * `connectTile()`. En el port los dos modulos se declaran mutuamente en sus
 * cabeceras (guardas de inclusion).
 */

#ifndef MP_CONNECT_H
#define MP_CONNECT_H

#include "mp_sim.h"
#include "mp_types.h"
#include "mp_tool.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/**
 * Ejecuta un comando y repara las conexiones alrededor del tile
 * (`Micropolis::connectTile`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param cmd     Comando (ver MpConnectTileCommand).
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
int32_t mp_connect_tile(MpSim *sim, int32_t x, int32_t y, int32_t cmd,
                        MpToolEffects *effects);

/**
 * Nivela un tile (lo convierte en `RIVER` o `DIRT`)
 * (`Micropolis::layDoze`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
int32_t mp_lay_doze(MpSim *sim, int32_t x, int32_t y,
                     MpToolEffects *effects);

/**
 * Pone una carretera (`Micropolis::layRoad`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
int32_t mp_lay_road(MpSim *sim, int32_t x, int32_t y,
                     MpToolEffects *effects);

/**
 * Pone una via de tren (`Micropolis::layRail`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
int32_t mp_lay_rail(MpSim *sim, int32_t x, int32_t y,
                     MpToolEffects *effects);

/**
 * Pone una linea electrica (`Micropolis::layWire`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
int32_t mp_lay_wire(MpSim *sim, int32_t x, int32_t y,
                     MpToolEffects *effects);

/**
 * Actualiza las conexiones de una zona (`Micropolis::fixZone`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 */
void mp_fix_zone(MpSim *sim, int32_t x, int32_t y, MpToolEffects *effects);

/**
 * Actualiza las conexiones de carretera, tren y electricidad de un tile
 * (`Micropolis::fixSingle`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 */
void mp_fix_single(MpSim *sim, int32_t x, int32_t y, MpToolEffects *effects);

#ifdef __cplusplus
}
#endif

#endif /* MP_CONNECT_H */
