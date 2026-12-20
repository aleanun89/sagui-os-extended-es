/* mp_connect.c
 *
 * Micropolis C -- conexion de vias, carreteras y lineas electricas.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/connect.cpp (734
 * lineas).
 *
 * PARIDAD
 * -------
 * Traduccion mecanica del C++ original: mismas tablas, mismo orden de las
 * comprobaciones, mismos limites de bucle y las mismas rarezas del upstream
 * (ver la cabecera de mp_connect.h y los comentarios de cada funcion).
 *
 * TIPOS
 * -----
 *   `short`    -> int16_t
 *   `int`      -> int32_t
 *   `bool`     -> int
 *   `MapTile`  -> uint16_t
 *   `MapValue` -> uint16_t
 *
 * CLAVE DEL MODULO
 * ----------------
 * TODO el modulo lee el mapa con `mp_tool_effects_get_map_value()`, es decir
 * con las modificaciones PENDIENTES, no con el mapa real. Eso es lo que hace
 * que el arrastre de carretera funcione: al poner el primer tramo, las
 * escrituras siguientes ya ven lo que se ha puesto antes.
 *
 * Las tablas de conectores se copian EXACTAMENTE del original. El indice es
 * un numero de 4 bits con un bit por vecino (arriba, derecha, abajo,
 * izquierda).
 */

#include "mp_connect.h"

#include "mp_budget.h"

/* ------------------------------------------------------------------ */
/* Tablas de conectores (connect.cpp:76-95)                            */
/* ------------------------------------------------------------------ */

/**
 * Conectores de carretera, indexados por los 4 bits de vecinos.
 *
 * Bits: 0x0001 = arriba, 0x0002 = derecha, 0x0004 = abajo, 0x0008 = izquierda.
 */
static const uint16_t mp_connect_road_table[16] = {
    MP_ROADS, MP_ROADS2, MP_ROADS, MP_ROADS3,
    MP_ROADS2, MP_ROADS2, MP_ROADS4, MP_ROADS8,
    MP_ROADS, MP_ROADS6, MP_ROADS, MP_ROADS7,
    MP_ROADS5, MP_ROADS10, MP_ROADS9, MP_INTERSECTION
};

/**
 * Conectores de via de tren, indexados por los 4 bits de vecinos.
 */
static const uint16_t mp_connect_rail_table[16] = {
    MP_LHRAIL, MP_LVRAIL, MP_LHRAIL, MP_LVRAIL2,
    MP_LVRAIL, MP_LVRAIL, MP_LVRAIL3, MP_LVRAIL7,
    MP_LHRAIL, MP_LVRAIL5, MP_LHRAIL, MP_LVRAIL6,
    MP_LVRAIL4, MP_LVRAIL9, MP_LVRAIL8, MP_LVRAIL10
};

/**
 * Conectores de linea electrica, indexados por los 4 bits de vecinos.
 */
static const uint16_t mp_connect_wire_table[16] = {
    MP_LHPOWER, MP_LVPOWER, MP_LHPOWER, MP_LVPOWER2,
    MP_LVPOWER, MP_LVPOWER, MP_LVPOWER3, MP_LVPOWER7,
    MP_LHPOWER, MP_LVPOWER5, MP_LHPOWER, MP_LVPOWER6,
    MP_LVPOWER4, MP_LVPOWER9, MP_LVPOWER8, MP_LVPOWER10
};

/* ------------------------------------------------------------------ */
/* Utilidades                                                           */
/* ------------------------------------------------------------------ */

/**
 * Quita la parte de la carretera a un tile, dejando solo su orientacion.
 *
 * Port de `neutralizeRoad()` (connect.cpp:105).
 *
 * El original comprueba `tile >= 64 && tile <= 207` con literales; aqui se
 * usan `MP_ROADBASE` (64) y `MP_BRWXXX7` (207), que son esos mismos valores.
 */
static inline MapTile mp_connect_neutralize_road(MapTile tile)
{
    if (tile >= MP_ROADBASE && tile <= MP_BRWXXX7) {
        tile = (MapTile)((tile & 0x000F) + MP_ROADBASE);
    }
    return tile;
}

/* ------------------------------------------------------------------ */
/* connectTile                                                          */
/* ------------------------------------------------------------------ */

/**
 * Ejecuta el comando y repara las conexiones alrededor del tile.
 *
 * Port de `Micropolis::connectTile()` (connect.cpp:122).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param cmd     Comando (ver MpConnectTileCommand).
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
int32_t mp_connect_tile(MpSim *sim, int32_t x, int32_t y, int32_t cmd,
                        MpToolEffects *effects)
{
    int32_t result = MP_TOOLRESULT_OK;

    /* Make sure the array subscripts are in bounds. */
    if (!mp_test_bounds(x, y)) {
        return MP_TOOLRESULT_FAILED;
    }

    /* Perform auto-doze if appropriate. */
    switch (cmd) {

    case MP_CONNECT_TILE_ROAD:
    case MP_CONNECT_TILE_RAILROAD:
    case MP_CONNECT_TILE_WIRE:

        /* Silently skip auto-bulldoze if no money. */
        if (sim->auto_bulldoze) {

            MapValue map_val = mp_tool_effects_get_map_value(effects, x, y);

            if (map_val & MP_BULLBIT) {
                map_val &= MP_LOMASK;
                map_val = mp_connect_neutralize_road(map_val);

                /* Upstream: "Maybe this should check BULLBIT instead of
                 * checking tile values?" (connect.cpp:148). El comentario
                 * parece invertido respecto al codigo: el codigo comprueba
                 * el bit BULLBIT y despues el valor del tile. Se reproduce
                 * tal cual. */
                if ((map_val >= MP_TINYEXP && map_val <= MP_LASTTINYEXP) ||
                    (map_val < MP_HBRIDGE && map_val != MP_DIRT)) {

                    mp_tool_effects_add_cost(effects, 1);

                    mp_tool_effects_set_map_value(effects, x, y, MP_DIRT);
                }
            }
        }
        break;

    default:
        /* Do nothing. */
        break;
    }

    /* Perform the command. */
    switch (cmd) {

    case MP_CONNECT_TILE_FIX:             /* Fix zone. */
        mp_fix_zone(sim, x, y, effects);
        break;

    case MP_CONNECT_TILE_BULLDOZE:        /* Bulldoze zone. */
        result = mp_lay_doze(sim, x, y, effects);
        mp_fix_zone(sim, x, y, effects);
        break;

    case MP_CONNECT_TILE_ROAD:            /* Lay road. */
        result = mp_lay_road(sim, x, y, effects);
        mp_fix_zone(sim, x, y, effects);
        break;

    case MP_CONNECT_TILE_RAILROAD:        /* Lay railroad. */
        result = mp_lay_rail(sim, x, y, effects);
        mp_fix_zone(sim, x, y, effects);
        break;

    case MP_CONNECT_TILE_WIRE:            /* Lay wire. */
        result = mp_lay_wire(sim, x, y, effects);
        mp_fix_zone(sim, x, y, effects);
        break;

    default:
        /* Upstream: NOT_REACHED(). */
        break;
    }

    return result;
}

/* ------------------------------------------------------------------ */
/* layDoze                                                              */
/* ------------------------------------------------------------------ */

/**
 * Nivela un tile (lo convierte en `RIVER` o `DIRT`).
 *
 * Port de `Micropolis::layDoze()` (connect.cpp:211).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
int32_t mp_lay_doze(MpSim *sim, int32_t x, int32_t y,
                     MpToolEffects *effects)
{
    MapValue tile = mp_tool_effects_get_map_value(effects, x, y);

    if (!(tile & MP_BULLBIT)) {
        return MP_TOOLRESULT_FAILED;         /* Check dozeable bit. */
    }

    tile &= MP_LOMASK;
    tile = mp_connect_neutralize_road(tile);

    switch (tile) {
    case MP_HBRIDGE:
    case MP_VBRIDGE:
    case MP_BRWV:
    case MP_BRWH:
    case MP_HBRDG0:
    case MP_HBRDG1:
    case MP_HBRDG2:
    case MP_HBRDG3:
    case MP_VBRDG0:
    case MP_VBRDG1:
    case MP_VBRDG2:
    case MP_VBRDG3:
    case MP_HPOWER:
    case MP_VPOWER:
    case MP_HRAIL:
    case MP_VRAIL:           /* Dozing over water, replace with water. */
        mp_tool_effects_set_map_value(effects, x, y, MP_RIVER);
        break;

    default:              /* Dozing on land, replace with land.  Simple, eh? */
        mp_tool_effects_set_map_value(effects, x, y, MP_DIRT);
        break;
    }

    mp_tool_effects_add_cost(effects, 1);                     /* Costs $1.00.... */

    return MP_TOOLRESULT_OK;
}

/* ------------------------------------------------------------------ */
/* layRoad                                                              */
/* ------------------------------------------------------------------ */

/**
 * Pone una carretera y actualiza las conexiones alrededor.
 *
 * Port de `Micropolis::layRoad()` (connect.cpp:260).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
int32_t mp_lay_road(MpSim *sim, int32_t x, int32_t y,
                     MpToolEffects *effects)
{
    int32_t cost = 10;

    MapTile tile = mp_tool_effects_get_map_tile(effects, x, y);

    switch (tile) {

    case MP_DIRT:
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_ROADS | MP_BULLBIT | MP_BURNBIT);
        break;

    case MP_RIVER:                   /* Road on Water */
    case MP_REDGE:
    case MP_CHANNEL:                 /* Check how to build bridges, if possible. */
        cost = 50;

        if (x < MP_WORLD_W - 1) {
            tile = mp_tool_effects_get_map_tile(effects, x + 1, y);
            tile = mp_connect_neutralize_road(tile);
            if (tile == MP_VRAILROAD || tile == MP_HBRIDGE
                || (tile >= MP_ROADS && tile <= MP_HROADPOWER)) {
                /* Upstream: sin el bit BURNBIT (connect.cpp:282). */
                mp_tool_effects_set_map_value(effects, x, y,
                                              MP_HBRIDGE | MP_BULLBIT);
                break;
            }
        }

        if (x > 0) {
            tile = mp_tool_effects_get_map_tile(effects, x - 1, y);
            tile = mp_connect_neutralize_road(tile);
            if (tile == MP_VRAILROAD || tile == MP_HBRIDGE
                || (tile >= MP_ROADS && tile <= MP_INTERSECTION)) {
                mp_tool_effects_set_map_value(effects, x, y,
                                              MP_HBRIDGE | MP_BULLBIT);
                break;
            }
        }

        if (y < MP_WORLD_H - 1) {
            tile = mp_tool_effects_get_map_tile(effects, x, y + 1);
            tile = mp_connect_neutralize_road(tile);
            if (tile == MP_HRAILROAD || tile == MP_VROADPOWER
                || (tile >= MP_VBRIDGE && tile <= MP_INTERSECTION)) {
                mp_tool_effects_set_map_value(effects, x, y,
                                              MP_VBRIDGE | MP_BULLBIT);
                break;
            }
        }

        if (y > 0) {
            tile = mp_tool_effects_get_map_tile(effects, x, y - 1);
            tile = mp_connect_neutralize_road(tile);
            if (tile == MP_HRAILROAD || tile == MP_VROADPOWER
                || (tile >= MP_VBRIDGE && tile <= MP_INTERSECTION)) {
                mp_tool_effects_set_map_value(effects, x, y,
                                              MP_VBRIDGE | MP_BULLBIT);
                break;
            }
        }

        /* Can't do road... */
        return MP_TOOLRESULT_FAILED;

    case MP_LHPOWER:         /* Road on power */
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_VROADPOWER | MP_CONDBIT | MP_BURNBIT | MP_BULLBIT);
        break;

    case MP_LVPOWER:         /* Road on power #2 */
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_HROADPOWER | MP_CONDBIT | MP_BURNBIT | MP_BULLBIT);
        break;

    case MP_LHRAIL:          /* Road on rail */
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_HRAILROAD | MP_BURNBIT | MP_BULLBIT);
        break;

    case MP_LVRAIL:          /* Road on rail #2 */
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_VRAILROAD | MP_BURNBIT | MP_BULLBIT);
        break;

    default:              /* Can't do road */
        return MP_TOOLRESULT_FAILED;

    }

    mp_tool_effects_add_cost(effects, cost);
    return MP_TOOLRESULT_OK;
}

/* ------------------------------------------------------------------ */
/* layRail                                                              */
/* ------------------------------------------------------------------ */

/**
 * Pone una via de tren y actualiza las conexiones alrededor.
 *
 * Port de `Micropolis::layRail()` (connect.cpp:353).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
int32_t mp_lay_rail(MpSim *sim, int32_t x, int32_t y,
                     MpToolEffects *effects)
{
    int32_t cost = 20;

    MapTile tile = mp_tool_effects_get_map_tile(effects, x, y);

    /* Upstream: aqui si se normaliza el tile ANTES del switch (connect.cpp:359),
     * al contrario que en `layRoad()`. */
    tile = mp_connect_neutralize_road(tile);

    switch (tile) {
    case MP_DIRT:                   /* Rail on Dirt */

        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_LHRAIL | MP_BULLBIT | MP_BURNBIT);

        break;

    case MP_RIVER:      /* Rail on Water */
    case MP_REDGE:
    case MP_CHANNEL:    /* Check how to build underwater tunnel, if possible. */

        cost = 100;

        if (x < MP_WORLD_W - 1) {
            tile = mp_tool_effects_get_map_tile(effects, x + 1, y);
            tile = mp_connect_neutralize_road(tile);
            if (tile == MP_RAILHPOWERV || tile == MP_HRAIL
                || (tile >= MP_LHRAIL && tile <= MP_HRAILROAD)) {
                mp_tool_effects_set_map_value(effects, x, y,
                                              MP_HRAIL | MP_BULLBIT);
                break;
            }
        }

        if (x > 0) {
            tile = mp_tool_effects_get_map_tile(effects, x - 1, y);
            tile = mp_connect_neutralize_road(tile);
            if (tile == MP_RAILHPOWERV || tile == MP_HRAIL
                || (tile > MP_VRAIL && tile < MP_VRAILROAD)) {
                mp_tool_effects_set_map_value(effects, x, y,
                                              MP_HRAIL | MP_BULLBIT);
                break;
            }
        }

        if (y < MP_WORLD_H - 1) {
            tile = mp_tool_effects_get_map_tile(effects, x, y + 1);
            tile = mp_connect_neutralize_road(tile);
            if (tile == MP_RAILVPOWERH || tile == MP_VRAILROAD
                || (tile > MP_HRAIL && tile < MP_HRAILROAD)) {
                mp_tool_effects_set_map_value(effects, x, y,
                                              MP_VRAIL | MP_BULLBIT);
                break;
            }
        }

        if (y > 0) {
            tile = mp_tool_effects_get_map_tile(effects, x, y - 1);
            tile = mp_connect_neutralize_road(tile);
            if (tile == MP_RAILVPOWERH || tile == MP_VRAILROAD
                || (tile > MP_HRAIL && tile < MP_HRAILROAD)) {
                mp_tool_effects_set_map_value(effects, x, y,
                                              MP_VRAIL | MP_BULLBIT);
                break;
            }
        }

        /* Can't do rail... */
        return MP_TOOLRESULT_FAILED;

    case MP_LHPOWER:             /* Rail on power */
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_RAILVPOWERH | MP_CONDBIT | MP_BURNBIT | MP_BULLBIT);
        break;

    case MP_LVPOWER:             /* Rail on power #2 */
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_RAILHPOWERV | MP_CONDBIT | MP_BURNBIT | MP_BULLBIT);
        break;

    case MP_ROADS:              /* Rail on road */
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_VRAILROAD | MP_BURNBIT | MP_BULLBIT);
        break;

    case MP_ROADS2:              /* Rail on road #2 */
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_HRAILROAD | MP_BURNBIT | MP_BULLBIT);
        break;

    default:              /* Can't do rail */
        return MP_TOOLRESULT_FAILED;
    }

    mp_tool_effects_add_cost(effects, cost);
    return MP_TOOLRESULT_OK;
}

/* ------------------------------------------------------------------ */
/* layWire                                                              */
/* ------------------------------------------------------------------ */

/**
 * Pone una linea electrica y actualiza las conexiones alrededor.
 *
 * Port de `Micropolis::layWire()` (connect.cpp:449).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
int32_t mp_lay_wire(MpSim *sim, int32_t x, int32_t y,
                     MpToolEffects *effects)
{
    int32_t cost = 5;

    MapTile tile = mp_tool_effects_get_map_tile(effects, x, y);

    /* Upstream: se normaliza el tile ANTES del switch (connect.cpp:455). */
    tile = mp_connect_neutralize_road(tile);

    switch (tile) {

    case MP_DIRT:            /* Wire on Dirt */

        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_LHPOWER | MP_CONDBIT | MP_BURNBIT | MP_BULLBIT);

        break;

    case MP_RIVER:           /* Wire on Water */
    case MP_REDGE:
    case MP_CHANNEL:         /* Check how to lay underwater wire, if possible. */

        cost = 25;

        if (x < MP_WORLD_W - 1) {
            tile = mp_tool_effects_get_map_value(effects, x + 1, y);
            if (tile & MP_CONDBIT) {
                tile &= MP_LOMASK;
                tile = mp_connect_neutralize_road(tile);
                if (tile != MP_HROADPOWER && tile != MP_RAILHPOWERV
                    && tile != MP_HPOWER) {
                    mp_tool_effects_set_map_value(effects, x, y,
                                                  MP_VPOWER | MP_CONDBIT | MP_BULLBIT);
                    break;
                }
            }
        }

        if (x > 0) {
            tile = mp_tool_effects_get_map_value(effects, x - 1, y);
            if (tile & MP_CONDBIT) {
                tile &= MP_LOMASK;
                tile = mp_connect_neutralize_road(tile);
                if (tile != MP_HROADPOWER && tile != MP_RAILHPOWERV
                    && tile != MP_HPOWER) {
                    mp_tool_effects_set_map_value(effects, x, y,
                                                  MP_VPOWER | MP_CONDBIT | MP_BULLBIT);
                    break;
                }
            }
        }

        if (y < MP_WORLD_H - 1) {
            tile = mp_tool_effects_get_map_value(effects, x, y + 1);
            if (tile & MP_CONDBIT) {
                tile &= MP_LOMASK;
                tile = mp_connect_neutralize_road(tile);
                if (tile != MP_VROADPOWER && tile != MP_RAILVPOWERH
                    && tile != MP_VPOWER) {
                    mp_tool_effects_set_map_value(effects, x, y,
                                                  MP_HPOWER | MP_CONDBIT | MP_BULLBIT);
                    break;
                }
            }
        }

        if (y > 0) {
            tile = mp_tool_effects_get_map_value(effects, x, y - 1);
            if (tile & MP_CONDBIT) {
                tile &= MP_LOMASK;
                tile = mp_connect_neutralize_road(tile);
                if (tile != MP_VROADPOWER && tile != MP_RAILVPOWERH
                    && tile != MP_VPOWER) {
                    mp_tool_effects_set_map_value(effects, x, y,
                                                  MP_HPOWER | MP_CONDBIT | MP_BULLBIT);
                    break;
                }
            }
        }

        /* Can't do wire... */
        return MP_TOOLRESULT_FAILED;

    case MP_ROADS:              /* Wire on Road */
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_HROADPOWER | MP_CONDBIT | MP_BURNBIT | MP_BULLBIT);
        break;

    case MP_ROADS2:              /* Wire on Road #2 */
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_VROADPOWER | MP_CONDBIT | MP_BURNBIT | MP_BULLBIT);
        break;

    case MP_LHRAIL:             /* Wire on rail */
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_RAILHPOWERV | MP_CONDBIT | MP_BURNBIT | MP_BULLBIT);
        break;

    case MP_LVRAIL:             /* Wire on rail #2 */
        mp_tool_effects_set_map_value(effects, x, y,
                                      MP_RAILVPOWERH | MP_CONDBIT | MP_BURNBIT | MP_BULLBIT);
        break;

    default:              /* Can't do wire */
        return MP_TOOLRESULT_FAILED;

    }

    mp_tool_effects_add_cost(effects, cost);
    return MP_TOOLRESULT_OK;
}

/* ------------------------------------------------------------------ */
/* fixZone / fixSingle                                                  */
/* ------------------------------------------------------------------ */

/**
 * Actualiza las conexiones (vias, carretera y electricidad) de una zona.
 *
 * Port de `Micropolis::fixZone()` (connect.cpp:554).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 */
void mp_fix_zone(MpSim *sim, int32_t x, int32_t y, MpToolEffects *effects)
{
    mp_fix_single(sim, x, y, effects);

    if (y > 0) {
        mp_fix_single(sim, x, y - 1, effects);
    }

    if (x < MP_WORLD_W - 1) {
        mp_fix_single(sim, x + 1, y, effects);
    }

    if (y < MP_WORLD_H - 1) {
        mp_fix_single(sim, x, y + 1, effects);
    }

    if (x > 0) {
        mp_fix_single(sim, x - 1, y, effects);
    }
}

/**
 * Modifica las conexiones de carretera, tren y electricidad de un tile.
 *
 * Port de `Micropolis::fixSingle()` (connect.cpp:582).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 */
void mp_fix_single(MpSim *sim, int32_t x, int32_t y, MpToolEffects *effects)
{
    uint16_t adj_tile = 0;

    MapTile tile = mp_tool_effects_get_map_tile(effects, x, y);

    tile = mp_connect_neutralize_road(tile);

    if (tile >= MP_ROADS && tile <= MP_INTERSECTION) {           /* Cleanup Road */

        if (y > 0) {
            tile = mp_tool_effects_get_map_tile(effects, x, y - 1);
            tile = mp_connect_neutralize_road(tile);
            if ((tile == MP_HRAILROAD || (tile >= MP_ROADBASE && tile <= MP_VROADPOWER))
                && tile != MP_HROADPOWER && tile != MP_VRAILROAD
                && tile != MP_ROADBASE) {
                adj_tile |= 0x0001;
            }
        }

        if (x < MP_WORLD_W - 1) {
            tile = mp_tool_effects_get_map_tile(effects, x + 1, y);
            tile = mp_connect_neutralize_road(tile);
            if ((tile == MP_VRAILROAD || (tile >= MP_ROADBASE && tile <= MP_VROADPOWER))
                && tile != MP_VROADPOWER && tile != MP_HRAILROAD
                && tile != MP_VBRIDGE) {
                adj_tile |= 0x0002;
            }
        }

        if (y < MP_WORLD_H - 1) {
            tile = mp_tool_effects_get_map_tile(effects, x, y + 1);
            tile = mp_connect_neutralize_road(tile);
            if ((tile == MP_HRAILROAD || (tile >= MP_ROADBASE && tile <= MP_VROADPOWER))
                && tile != MP_HROADPOWER && tile != MP_VRAILROAD
                && tile != MP_ROADBASE) {
                adj_tile |= 0x0004;
            }
        }

        if (x > 0) {
            tile = mp_tool_effects_get_map_tile(effects, x - 1, y);
            tile = mp_connect_neutralize_road(tile);
            if ((tile == MP_VRAILROAD || (tile >= MP_ROADBASE && tile <= MP_VROADPOWER))
                && tile != MP_VROADPOWER && tile != MP_HRAILROAD
                && tile != MP_VBRIDGE) {
                adj_tile |= 0x0008;
            }
        }

        mp_tool_effects_set_map_value(effects, x, y,
                                      (uint16_t)(mp_connect_road_table[adj_tile] |
                                                 MP_BULLBIT | MP_BURNBIT));
        return;
    }

    if (tile >= MP_LHRAIL && tile <= MP_LVRAIL10) {         /* Cleanup Rail */

        if (y > 0) {
            tile = mp_tool_effects_get_map_tile(effects, x, y - 1);
            tile = mp_connect_neutralize_road(tile);
            if (tile >= MP_RAILHPOWERV && tile <= MP_VRAILROAD
                && tile != MP_RAILHPOWERV && tile != MP_HRAILROAD
                && tile != MP_HRAIL) {
                adj_tile |= 0x0001;
            }
        }

        if (x < MP_WORLD_W - 1) {
            tile = mp_tool_effects_get_map_tile(effects, x + 1, y);
            tile = mp_connect_neutralize_road(tile);
            if (tile >= MP_RAILHPOWERV && tile <= MP_VRAILROAD
                && tile != MP_RAILVPOWERH && tile != MP_VRAILROAD
                && tile != MP_VRAIL) {
                adj_tile |= 0x0002;
            }
        }

        if (y < MP_WORLD_H - 1) {
            tile = mp_tool_effects_get_map_tile(effects, x, y + 1);
            tile = mp_connect_neutralize_road(tile);
            if (tile >= MP_RAILHPOWERV && tile <= MP_VRAILROAD
                && tile != MP_RAILHPOWERV && tile != MP_HRAILROAD
                && tile != MP_HRAIL) {
                adj_tile |= 0x0004;
            }
        }

        if (x > 0) {
            tile = mp_tool_effects_get_map_tile(effects, x - 1, y);
            tile = mp_connect_neutralize_road(tile);
            if (tile >= MP_RAILHPOWERV && tile <= MP_VRAILROAD
                && tile != MP_RAILVPOWERH && tile != MP_VRAILROAD
                && tile != MP_VRAIL) {
                adj_tile |= 0x0008;
            }
        }

        mp_tool_effects_set_map_value(effects, x, y,
                                      (uint16_t)(mp_connect_rail_table[adj_tile] |
                                                 MP_BULLBIT | MP_BURNBIT));
        return;
    }

    if (tile >= MP_LHPOWER && tile <= MP_LVPOWER10) {         /* Cleanup Wire */

        if (y > 0) {
            tile = mp_tool_effects_get_map_value(effects, x, y - 1);
            if (tile & MP_CONDBIT) {
                tile &= MP_LOMASK;
                tile = mp_connect_neutralize_road(tile);
                if (tile != MP_VPOWER && tile != MP_VROADPOWER
                    && tile != MP_RAILVPOWERH) {
                    adj_tile |= 0x0001;
                }
            }
        }

        if (x < MP_WORLD_W - 1) {
            tile = mp_tool_effects_get_map_value(effects, x + 1, y);
            if (tile & MP_CONDBIT) {
                tile &= MP_LOMASK;
                tile = mp_connect_neutralize_road(tile);
                if (tile != MP_HPOWER && tile != MP_HROADPOWER
                    && tile != MP_RAILHPOWERV) {
                    adj_tile |= 0x0002;
                }
            }
        }

        if (y < MP_WORLD_H - 1) {
            tile = mp_tool_effects_get_map_value(effects, x, y + 1);
            if (tile & MP_CONDBIT) {
                tile &= MP_LOMASK;
                tile = mp_connect_neutralize_road(tile);
                if (tile != MP_VPOWER && tile != MP_VROADPOWER
                    && tile != MP_RAILVPOWERH) {
                    adj_tile |= 0x0004;
                }
            }
        }

        if (x > 0) {
            tile = mp_tool_effects_get_map_value(effects, x - 1, y);
            if (tile & MP_CONDBIT) {
                tile &= MP_LOMASK;
                tile = mp_connect_neutralize_road(tile);
                if (tile != MP_HPOWER && tile != MP_HROADPOWER
                    && tile != MP_RAILHPOWERV) {
                    adj_tile |= 0x0008;
                }
            }
        }

        mp_tool_effects_set_map_value(effects, x, y,
                                      (uint16_t)(mp_connect_wire_table[adj_tile] |
                                                 MP_BLBNCNBIT));
        return;
    }
}
