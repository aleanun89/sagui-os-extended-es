/* mp_tool.h
 *
 * Micropolis C -- herramientas del jugador.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/tool.cpp (1595 lineas)
 * y tool.h (244 lineas).
 *
 * PARIDAD
 * -------
 * Traduccion mecanica del C++ original. Se conservan deliberadamente las
 * rarezas del upstream (el `getRandom(4)` INCLUSIVO de `putDownPark()`, el
 * resultado del bulldozer descartado en `landTool()`, la comparacion EXACTA
 * `tile == DIRT` de `forestTool()`, los truncamientos a `short`, etc.). Cada
 * una lleva un comentario que lo indica.
 *
 * TIPOS
 * -----
 *   `short`   -> int16_t
 *   `int`     -> int32_t
 *   `bool`    -> int
 *   `MapTile` -> uint16_t
 *   `MapValue`-> uint16_t
 *
 * Los truncamientos a 16 bits que el C++ produce al asignar a un `short`
 * se reproducen con casts explicitos a int16_t.
 *
 * DEPENDENCIAS
 * ------------
 *   - `connect.cpp`  -> mp_connect.c   (este mismo port)
 *   - `generate.cpp` -> mp_generate.c  (solo `isTree()` y la tabla de
 *                        arboles; el suavizado de arboles se reimplementa
 *                        aqui porque necesita los efectos pendientes)
 *   - `update.cpp`   -> mp_update.c    (solo `updateFunds()`)
 *
 * El upstream usa `callback()` para avisar a la interfaz de que se ha usado
 * una herramienta (`didTool`) o de que hay que tocar un sonido. Esas llamadas
 * NO mutan el estado de simulacion ni consumen PRNG, asi que en el port se
 * guardan como avisos en `MpToolEffects` y se descartan al aplicar los
 * efectos (igual que hace el original con `clear()`).
 */

#ifndef MP_TOOL_H
#define MP_TOOL_H

#include "mp_sim.h"
#include "mp_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Efectos de las herramientas                                         */
/* ------------------------------------------------------------------ */

/**
 * Modificacion pendiente del mundo (par de `WorldModificationsMap`).
 *
 * El original usa un `std::map<Position, MapValue>`, de modo que una segunda
 * escritura en la MISMA posicion SOBREESCRIBE la anterior (no anade una
 * entrada nueva). Aqui el array lineal hace exactamente lo mismo: se busca
 * la posicion y se reemplaza el valor; si no existe, se anade.
 */
typedef struct MpToolModification {
    int16_t x;        /**< Coordenada X. */
    int16_t y;        /**< Coordenada Y. */
    uint16_t value;   /**< Valor del tile. */
} MpToolModification;

/**
 * Aviso para la interfaz (par de `FrontendMessages`).
 *
 * En el original cada aviso es un objeto `FrontendMessage*` que al enviarse
 * llama a `callback()`. El port solo conserva el tipo y la posicion: el
 * sonido o el texto concreto no afectan al estado de la simulacion.
 */
typedef struct MpToolMessage {
    int32_t type;     /**< Tipo de aviso (ver MpToolMessageType). */
    int16_t x;        /**< Coordenada X. */
    int16_t y;        /**< Coordenada Y. */
} MpToolMessage;

/**
 * Tipos de aviso que el port recoge.
 *
 * `MP_TOOL_MSG_DID_TOOL` corresponde a `FrontendMessageDidTool` y
 * `MP_TOOL_MSG_MAKE_SOUND` a `FrontendMessageMakeSound`.
 */
enum MpToolMessageType {
    MP_TOOL_MSG_DID_TOOL = 0,  /**< Se ha usado una herramienta. */
    MP_TOOL_MSG_MAKE_SOUND     /**< Se ha pedido un efecto de sonido. */
};

/**
 * Efectos de aplicar una herramienta al mundo.
 *
 * Traduccion de la clase `ToolEffects` del original (tool.h:114). El
 * original acumula tres cosas: el coste, el mapa de modificaciones del mundo
 * pendiente de aplicar y la lista de mensajes para la interfaz. Aqui el mapa
 * es un array lineal y los mensajes son otro array.
 */
typedef struct MpToolEffects {
    MpSim *sim;                  /**< Simulador sobre el que se aplica. */
    int32_t cost;                /**< Coste acumulado. */
    int32_t mod_count;           /**< Modificaciones pendientes. */
    int32_t mod_cap;             /**< Capacidad del array de modificaciones. */
    MpToolModification *mods;    /**< Array de modificaciones. */
    int32_t msg_count;           /**< Avisos pendientes. */
    int32_t msg_cap;             /**< Capacidad del array de avisos. */
    MpToolMessage *msgs;         /**< Array de avisos. */
} MpToolEffects;

/**
 * Propiedades de construccion de un edificio (par de `BuildingProperties`).
 *
 * El campo `tool_name` es el `toolName` del original: solo se usa para el
 * aviso `didTool`, asi que no afecta al estado de la simulacion.
 */
typedef struct MpBuildingProperties {
    int32_t size_x;        /**< Numero de tiles en horizontal. */
    int32_t size_y;        /**< Numero de tiles en vertical. */
    uint16_t base_tile;    /**< Tile del extremo superior izquierdo. */
    int32_t tool;          /**< Herramienta que hace el edificio. */
    int32_t animated;      /**< 1 si el edificio es animado. */
    const char *tool_name; /**< Nombre de la herramienta (para el aviso). */
} MpBuildingProperties;

/* ------------------------------------------------------------------ */
/* Indices de la tabla de edificios (tool.cpp:1220-1257)              */
/* ------------------------------------------------------------------ */

enum MpBuildingIndex {
    MP_BLD_RES = 0,        /**< Zona residencial. */
    MP_BLD_COM,           /**< Zona comercial. */
    MP_BLD_IND,           /**< Zona industrial. */
    MP_BLD_POLICE,        /**< Comisaria. */
    MP_BLD_FIRE,          /**< Central de bomberos. */
    MP_BLD_STADIUM,       /**< Estadio. */
    MP_BLD_COAL,          /**< Central de carbon. */
    MP_BLD_NUCLEAR,       /**< Central nuclear. */
    MP_BLD_SEAPORT,       /**< Puerto. */
    MP_BLD_AIRPORT,       /**< Aeropuerto. */
    MP_BLD_CHURCH,        /**< Iglesia (extension del port). */
    MP_BLD_HOSPITAL,      /**< Hospital (extension del port). */
    MP_BLD_COUNT
};

/* ------------------------------------------------------------------ */
/* Indices de texto del informe de estado (text.h:69-92)              */
/* ------------------------------------------------------------------ */

/**
 * Indices de texto del informe de estado de un tile (`STR202_*`).
 *
 * Los valores son los del original (text.h:69-92); solo se usan para el
 * aviso a la interfaz, asi que no afectan al estado de la simulacion.
 */
enum MpToolStatusText {
    MP_STR202_POPULATIONDENSITY_LOW = 0,   /**< Densidad baja. */
    MP_STR202_POPULATIONDENSITY_MEDIUM = 1,/**< Densidad media. */
    MP_STR202_POPULATIONDENSITY_HIGH = 2,  /**< Densidad alta. */
    MP_STR202_POPULATIONDENSITY_VERYHIGH = 3, /**< Densidad muy alta. */

    MP_STR202_LANDVALUE_SLUM = 4,          /**< Valor: chabola. */
    MP_STR202_LANDVALUE_LOWER_CLASS = 5,   /**< Valor: clase baja. */
    MP_STR202_LANDVALUE_MIDDLE_CLASS = 6,  /**< Valor: clase media. */
    MP_STR202_LANDVALUE_HIGH_CLASS = 7,    /**< Valor: clase alta. */

    MP_STR202_CRIME_NONE = 8,              /**< Crimen: ninguno. */
    MP_STR202_CRIME_LIGHT = 9,             /**< Crimen: leve. */
    MP_STR202_CRIME_MODERATE = 10,         /**< Crimen: moderado. */
    MP_STR202_CRIME_DANGEROUS = 11,        /**< Crimen: peligroso. */

    MP_STR202_POLLUTION_NONE = 12,         /**< Contaminacion: ninguna. */
    MP_STR202_POLLUTION_MODERATE = 13,     /**< Contaminacion: moderada. */
    MP_STR202_POLLUTION_HEAVY = 14,        /**< Contaminacion: fuerte. */
    MP_STR202_POLLUTION_VERY_HEAVY = 15,   /**< Contaminacion: muy fuerte. */

    MP_STR202_GROWRATE_DECLINING = 16,     /**< Crecimiento: en decline. */
    MP_STR202_GROWRATE_STABLE = 17,        /**< Crecimiento: estable. */
    MP_STR202_GROWRATE_SLOWGROWTH = 18,    /**< Crecimiento: lento. */
    MP_STR202_GROWRATE_FASTGROWTH = 19     /**< Crecimiento: rapido. */
};

/* ------------------------------------------------------------------ */
/* Ciclo de vida de los efectos                                         */
/* ------------------------------------------------------------------ */

/**
 * Inicializa los efectos (constructor de `ToolEffects` en el original).
 *
 * @param effects Efectos a inicializar.
 * @param sim     Simulador sobre el que se apliquen.
 */
void mp_tool_effects_init(MpToolEffects *effects, MpSim *sim);

/**
 * Libera la memoria de los efectos (destructor de `ToolEffects`).
 *
 * @param effects Efectos a liberar.
 */
void mp_tool_effects_free(MpToolEffects *effects);

/**
 * Borra el coste, las modificaciones y los avisos (`ToolEffects::clear`).
 *
 * @param effects Efectos a limpiar.
 */
void mp_tool_effects_clear(MpToolEffects *effects);

/* ------------------------------------------------------------------ */
/* Consulta y modificacion                                              */
/* ------------------------------------------------------------------ */

/**
 * Valor pendiente del mapa en una posicion, o el del mundo si no hay.
 *
 * @param effects Efectos pendientes.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @return Valor del tile (con bits de estado).
 */
uint16_t mp_tool_effects_get_map_value(const MpToolEffects *effects,
                                       int32_t x, int32_t y);

/**
 * Caracteres del tile en una posicion, respetando las pendientes.
 *
 * @param effects Efectos pendientes.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @return Tile sin los bits de estado.
 */
uint16_t mp_tool_effects_get_map_tile(const MpToolEffects *effects,
                                      int32_t x, int32_t y);

/**
 * Coste acumulado (`ToolEffects::getCost`).
 *
 * @param effects Efectos pendientes.
 * @return Coste acumulado.
 */
int32_t mp_tool_effects_get_cost(const MpToolEffects *effects);

/**
 * Suma un coste (`ToolEffects::addCost`).
 *
 * @param effects Efectos pendientes.
 * @param amount  Cantidad a sumar.
 */
void mp_tool_effects_add_cost(MpToolEffects *effects, int32_t amount);

/**
 * Fija el valor de una posicion (`ToolEffects::setMapValue`).
 *
 * Si ya habia una modificacion pendiente en esa posicion, se SOBREESCRIBE
 * (igual que hace el `std::map` del original); si no, se anade.
 *
 * @param effects Efectos pendientes.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param value   Valor a escribir.
 */
void mp_tool_effects_set_map_value(MpToolEffects *effects, int32_t x,
                                   int32_t y, uint16_t value);

/**
 * Encola un aviso para la interfaz (`ToolEffects::addFrontendMessage`).
 *
 * @param effects Efectos pendientes.
 * @param type    Tipo de aviso (ver MpToolMessageType).
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 */
void mp_tool_effects_add_message(MpToolEffects *effects, int32_t type,
                                 int32_t x, int32_t y);

/* ------------------------------------------------------------------ */
/* Aplicacion                                                           */
/* ------------------------------------------------------------------ */

/**
 * Aplica los efectos al mundo (`ToolEffects::modifyWorld`).
 *
 * Gasta el coste, avisa a la interfaz de que han cambiado los fondos,
 * escribe las modificaciones en el mapa y BORRA los avisos (en el original
 * los mensajes se envian y luego `clear()` los destruye; aqui se descartan
 * porque solo informaban a la interfaz).
 *
 * @param effects Efectos a aplicar.
 */
void mp_tool_effects_modify_world(MpToolEffects *effects);

/**
 * Aplica los efectos si hay fondos suficientes
 * (`ToolEffects::modifyIfEnoughFunding`).
 *
 * @param effects Efectos a aplicar.
 * @return 1 si se han aplicado, 0 si no habia dinero suficiente.
 */
int mp_tool_effects_modify_if_enough_funding(MpToolEffects *effects);

/* ------------------------------------------------------------------ */
/* Herramientas (tool.cpp)                                              */
/* ------------------------------------------------------------------ */

/**
 * Aplica una herramienta (`Micropolis::doTool`).
 *
 * @param sim    Simulador.
 * @param tool   Herramienta (ver MpEditingTool).
 * @param tile_x Coordenada X.
 * @param tile_y Coordenada Y.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
int32_t mp_do_tool(MpSim *sim, int32_t tool, int32_t tile_x, int32_t tile_y);

/**
 * Pulsacion del raton (`Micropolis::toolDown`).
 *
 * @param sim    Simulador.
 * @param tool   Herramienta (ver MpEditingTool).
 * @param tile_x Coordenada X.
 * @param tile_y Coordenada Y.
 */
void mp_tool_down(MpSim *sim, int32_t tool, int32_t tile_x, int32_t tile_y);

/**
 * Arrastre de una herramienta (`Micropolis::toolDrag`).
 *
 * @param sim     Simulador.
 * @param tool    Herramienta (ver MpEditingTool).
 * @param from_x  Coordenada X inicial.
 * @param from_y  Coordenada Y inicial.
 * @param to_x    Coordenada X final.
 * @param to_y    Coordenada Y final.
 */
void mp_tool_drag(MpSim *sim, int32_t tool, int32_t from_x, int32_t from_y,
                  int32_t to_x, int32_t to_y);

/* ------------------------------------------------------------------ */
/* Utilidades de tool.cpp                                               */
/* ------------------------------------------------------------------ */

/**
 * Indica si un tile se puede nivelar automaticamente
 * (`Micropolis::tally`).
 *
 * @param sim        Simulador.
 * @param tile_value Valor del tile.
 * @return 1 si se puede nivelar, 0 si no.
 */
int32_t mp_tally(MpSim *sim, int32_t tile_value);

/**
 * Tamano de la zona a la que pertenece un tile
 * (`Micropolis::checkSize`).
 *
 * @param tile_value Valor del tile.
 * @return 3, 4 o 0 si el tile no pertenece a ninguna zona.
 */
int32_t mp_check_size(int32_t tile_value);

/**
 * Conecta y repara el borde de una zona nueva
 * (`Micropolis::checkBorder`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X del extremo superior izquierdo.
 * @param y       Coordenada Y del extremo superior izquierdo.
 * @param size_x  Tamano horizontal.
 * @param size_y  Tamano vertical.
 * @param effects Efectos donde dejar las modificaciones.
 */
void mp_check_border(MpSim *sim, int32_t x, int32_t y, int32_t size_x,
                     int32_t size_y, MpToolEffects *effects);

/**
 * Coloca los tiles de un edificio (`Micropolis::putBuilding`).
 *
 * @param sim       Simulador.
 * @param left_x    Columna izquierda del edificio.
 * @param top_y     Fila superior del edificio.
 * @param size_x    Tamano horizontal.
 * @param size_y    Tamano vertical.
 * @param base_tile Tile del extremo superior izquierdo.
 * @param effects   Efectos donde dejar las modificaciones.
 */
void mp_put_building(MpSim *sim, int32_t left_x, int32_t top_y,
                     int32_t size_x, int32_t size_y, uint16_t base_tile,
                     MpToolEffects *effects);

/**
 * Coloca los tiles de un edificio, con la marca de animacion
 * (`Micropolis::putBuilding`).
 *
 * La unica variante usada por el upstream con `ani_flag` a 1 es la central
 * nuclear: el tile relativo (1, 2) lleva `ANIMBIT`.
 *
 * @param sim       Simulador.
 * @param left_x    Columna izquierda del edificio.
 * @param top_y     Fila superior del edificio.
 * @param size_x    Tamano horizontal.
 * @param size_y    Tamano vertical.
 * @param base_tile Tile del extremo superior izquierdo.
 * @param ani_flag  1 si el edificio tiene tiles animados.
 * @param effects   Efectos donde dejar las modificaciones.
 */
void mp_put_building_anim(MpSim *sim, int32_t left_x, int32_t top_y,
                          int32_t size_x, int32_t size_y, uint16_t base_tile,
                          int32_t ani_flag, MpToolEffects *effects);

/**
 * Densidad de un tile en una categoria (`Micropolis::getDensity`).
 *
 * @param sim    Simulador.
 * @param cat_no Categoria: 0 poblacion, 1 valor del terreno, 2 crimen,
 *              3 contaminacion, 4 velocidad de crecimiento.
 * @param map_h  Coordenada X.
 * @param map_v  Coordenada Y.
 * @return Indice de texto (ver MpToolStatusText).
 */
int32_t mp_get_density(MpSim *sim, int32_t cat_no, int32_t map_h,
                        int32_t map_v);

/**
 * Informe de estado de un tile (`Micropolis::doZoneStatus`).
 *
 * @param sim   Simulador.
 * @param map_h Coordenada X.
 * @param map_v Coordenada Y.
 */
void mp_do_zone_status(MpSim *sim, int32_t map_h, int32_t map_v);

/**
 * Pone un cuadrado de escombros (`Micropolis::putRubble`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X del extremo superior izquierdo.
 * @param y       Coordenada Y del extremo superior izquierdo.
 * @param size    Tamano del cuadrado.
 * @param effects Efectos donde dejar las modificaciones.
 */
void mp_put_rubble(MpSim *sim, int32_t x, int32_t y, int32_t size,
                   MpToolEffects *effects);

/**
 * Coste de una herramienta (`gCostOf` del original, tool.cpp:208).
 *
 * @param tool Herramienta (ver MpEditingTool).
 * @return Coste de la herramienta.
 */
int32_t mp_tool_cost(int32_t tool);

/**
 * Tamano del edificio de una herramienta (`gToolSize`, tool.cpp:222).
 *
 * @param tool Herramienta (ver MpEditingTool).
 * @return Tamano del edificio.
 */
int32_t mp_tool_size(int32_t tool);

#ifdef __cplusplus
}
#endif

#endif /* MP_TOOL_H */
