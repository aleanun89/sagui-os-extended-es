/* mp_tool.c
 *
 * Micropolis C -- herramientas del jugador.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/tool.cpp (1595
 * lineas) y tool.h (244 lineas).
 *
 * PARIDAD
 * -------
 * Traduccion mecanica del C++ original. Se conservan deliberadamente las
 * rarezas del upstream:
 *
 *   - `getRandom(4)` es INCLUSIVO (devuelve 0..4), asi que en `putDownPark()`
 *     el valor 4 (la fuente) SI es posible (tool.cpp:246-253).
 *   - `landTool()` descarta el resultado del bulldozer (tool.cpp:1314-1316).
 *   - `forestTool()` compara el valor COMPLETO del mapa con `DIRT` en la
 *     segunda comprobacion, pero el enmascarado con `LOMASK` en la primera
 *     (tool.cpp:1343-1350).
 *   - `checkSize()` no cubre el aeropuerto (tool.cpp:540-556).
 *   - `prepareBuildingSite()` comprueba `leftX + sizeX > WORLD_W` (tool.cpp:654).
 *
 * TIPOS
 * -----
 *   `short`    -> int16_t
 *   `int`      -> int32_t
 *   `bool`     -> int
 *   `MapTile`  -> uint16_t
 *   `MapValue` -> uint16_t
 *
 * Los truncamientos a 16 bits que el C++ produce al asignar a un `short` se
 * reproducen con casts explicitos a int16_t.
 *
 * DEPENDENCIAS
 * ------------
 *   - `connect.cpp` -> mp_connect.c  (este mismo port)
 *   - `generate.cpp`-> mp_generate.c (`isTree()` y la tabla de arboles)
 *   - `budget.cpp`  -> mp_budget.c   (`spend()`)
 *   - `update.cpp`  -> mp_update.c   (`updateFunds()`)
 *
 * NOTA SOBRE EL ORDEN DE APLICACION
 * ----------------------------------
 * El original guarda las modificaciones en un `std::map<Position, MapValue>`
 * y al aplicar las escribe en el mapa real. Cada posicion se escribe UNA
 * sola vez, de modo que el orden en que se apliquen no cambia el resultado
 * final del mapa. Aqui las modificaciones se guardan en un array lineal y se
 * aplican en ese orden: el resultado es identico.
 */

#include "mp_tool.h"

#include "mp_budget.h"
#include "mp_connect.h"
#include "mp_generate.h"
#include "mp_update.h"

#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Tablas del original                                                  */
/* ------------------------------------------------------------------ */

/**
 * Coste de cada herramienta (`gCostOf`, tool.cpp:208).
 *
 * Los 20 valores originales (indices 0..19) y el 0 de relleno (indice 20)
 * son los del upstream. Los indices 21 y 22 son la EXTENSION del port
 * (iglesia y hospital), con un coste de 500 igual que la comisaria y la
 * central de bomberos, que son los edificios de servicios del upstream.
 */
static const int16_t mp_tool_g_cost_of[] = {
    100,    100,    100,    500, /* res, com, ind, fire */
    500,      0,      5,      1, /* police, query, wire, bulldozer */
    20,     10,   5000,     10, /* rail, road, stadium, park */
    3000,   3000,   5000,  10000, /* seaport, coal, nuclear, airport */
    100,      0,      0,      0, /* network, water, land, forest */
    0,                        /* relleno (indice 20, como en el original) */
    500,    500,                /* extension del port: church, hospital */
    0                           /* relleno */
};

/**
 * Tamano de cada herramienta (`gToolSize`, tool.cpp:222).
 *
 * En realidad es el tamano del EDIFICIO, no el de la herramienta. Los 20
 * valores originales (indices 0..19) y el 0 de relleno (indice 20) son los
 * del upstream; los indices 21 y 22 son la extension del port (3x3).
 */
static const int16_t mp_tool_g_tool_size[] = {
    3, 3, 3, 3,
    3, 1, 1, 1,
    1, 1, 4, 1,
    4, 4, 4, 6,
    1, 1, 1, 1,
    0,              /* relleno (indice 20, como en el original) */
    3, 3,           /* extension del port: church, hospital */
    0               /* relleno */
};

/**
 * Propiedades de los edificios (`BuildingProperties`, tool.cpp:1220-1257).
 *
 * Se portan como array de structs. El orden es el del original: residencial,
 * comercial, industrial, comisaria, bomberos, estadio, carbon, nuclear,
 * puerto y aeropuerto. La central nuclear es la UNICA animada
 * (`buildingIsAnimated`), y su tile animado es el relativo (1, 2).
 */
static const MpBuildingProperties mp_tool_buildings[MP_BLD_COUNT] = {
    /* size_x, size_y, base_tile,               tool,                   animated, name */
    { 3, 3, MP_RESBASE,      MP_TOOL_RESIDENTIAL,   0, "Res"  },
    { 3, 3, MP_COMBASE,      MP_TOOL_COMMERCIAL,    0, "Com"  },
    { 3, 3, MP_INDBASE,      MP_TOOL_INDUSTRIAL,    0, "Ind"  },
    { 3, 3, MP_POLICESTBASE, MP_TOOL_POLICESTATION, 0, "Pol"  },
    { 3, 3, MP_FIRESTBASE,   MP_TOOL_FIRESTATION,   0, "Fire" },
    { 4, 4, MP_STADIUMBASE,  MP_TOOL_STADIUM,       0, "Stad" },
    { 4, 4, MP_COALBASE,     MP_TOOL_COALPOWER,     0, "Coal" },
    { 4, 4, MP_NUCLEARBASE,  MP_TOOL_NUCLEARPOWER,  1, "Nuc"  },
    { 4, 4, MP_PORTBASE,     MP_TOOL_SEAPORT,       0, "Seap" },
    { 6, 6, MP_AIRPORTBASE,  MP_TOOL_AIRPORT,       0, "Airp" },

    /* --- Extension del port: NO existen en el upstream. ---
     *
     * El upstream no expone herramientas de iglesia ni de hospital, pero su
     * motor de zonas (zone.cpp, `doHospitalChurch()`) si procesa sus tiles.
     * Se sigue el modelo de `buildBuildingTool()`: zona de 3x3 con el tile
     * base correspondiente y el bit `ZONEBIT` en el centro.
     *
     * La iglesia usa `CHURCH1BASE` (956), cuyo centro es `CHURCH1` (960), el
     * tile que `doHospitalChurch()` reconoce. El hospital usa
     * `HOSPITALBASE` (405), cuyo centro es `HOSPITAL` (409). */
    { 3, 3, MP_CHURCH1BASE,  MP_TOOL_CHURCH,        0, "Chur" },
    { 3, 3, MP_HOSPITALBASE, MP_TOOL_HOSPITAL,      0, "Hosp" }
};

/**
 * Tabla de busqueda de la categoria de un tile (`idArray`, tool.cpp:735).
 *
 * Es una tabla ORDENADA: `doZoneStatus()` busca el primer valor MAYOR que
 * el tile y retrocede uno, de modo que el tile cae en la categoria del
 * intervalo que lo contiene.
 *
 * El ultimo valor (9999) es un `short` enorme que nunca se alcanza: sirve
 * para que el bucle termine.
 */
static const int16_t mp_tool_id_array[29] = {
    MP_DIRT, MP_RIVER, MP_TREEBASE, MP_RUBBLE,
    MP_FLOOD, MP_RADTILE, MP_FIRE, MP_ROADBASE,
    MP_POWERBASE, MP_RAILBASE, MP_RESBASE, MP_COMBASE,
    MP_INDBASE, MP_PORTBASE, MP_AIRPORTBASE, MP_COALBASE,
    MP_FIRESTBASE, MP_POLICESTBASE, MP_STADIUMBASE, MP_NUCLEARBASE,
    /* FIXME: I think HBRDG_END should be HBRDG0...? */
    MP_HBRDG0, MP_RADAR0, MP_FOUNTAIN, MP_INDBASE2,
    /* FIXME: What are tiles 952 and 956? */
    MP_FOOTBALLGAME1, MP_VBRDG0, 952, 956,
    9999, /* a huge short */
};

/* ------------------------------------------------------------------ */
/* Ciclo de vida de los efectos (tool.cpp:78-136)                       */
/* ------------------------------------------------------------------ */

/** Capacidad inicial del array de modificaciones. */
#define MP_TOOL_MODS_INITIAL 64

/** Capacidad inicial del array de avisos. */
#define MP_TOOL_MSGS_INITIAL 16

/**
 * Amplia un array de efectos (modificaciones o avisos).
 *
 * @param data  Puntero al array.
 * @param cap   Capacidad actual (se actualiza).
 * @param need  Capacidad que hace falta.
 * @param size  Tamano de cada elemento.
 * @return Nuevo puntero, o NULL si no hay memoria.
 */
static void *mp_tool_grow(void *data, int32_t *cap, int32_t need, size_t size)
{
    void *nuevo;
    int32_t nueva_cap;

    if (need <= *cap) {
        return data;
    }

    nueva_cap = (*cap > 0) ? *cap : 1;
    while (nueva_cap < need) {
        nueva_cap *= 2;
    }

    nuevo = realloc(data, (size_t)nueva_cap * size);
    if (nuevo == NULL) {
        return NULL;
    }

    *cap = nueva_cap;
    return nuevo;
}

/**
 * Inicializa los efectos (constructor de `ToolEffects`).
 *
 * @param effects Efectos a inicializar.
 * @param sim     Simulador sobre el que se apliquen.
 */
void mp_tool_effects_init(MpToolEffects *effects, MpSim *sim)
{
    effects->sim = sim;
    effects->cost = 0;
    effects->mod_count = 0;
    effects->mod_cap = 0;
    effects->mods = NULL;
    effects->msg_count = 0;
    effects->msg_cap = 0;
    effects->msgs = NULL;

    effects->mods = (MpToolModification *)calloc(MP_TOOL_MODS_INITIAL,
                                                 sizeof(MpToolModification));
    if (effects->mods != NULL) {
        effects->mod_cap = MP_TOOL_MODS_INITIAL;
    }

    effects->msgs = (MpToolMessage *)calloc(MP_TOOL_MSGS_INITIAL,
                                             sizeof(MpToolMessage));
    if (effects->msgs != NULL) {
        effects->msg_cap = MP_TOOL_MSGS_INITIAL;
    }
}

/**
 * Libera la memoria de los efectos (destructor de `ToolEffects`).
 *
 * @param effects Efectos a liberar.
 */
void mp_tool_effects_free(MpToolEffects *effects)
{
    free(effects->mods);
    effects->mods = NULL;
    effects->mod_cap = 0;
    effects->mod_count = 0;

    free(effects->msgs);
    effects->msgs = NULL;
    effects->msg_cap = 0;
    effects->msg_count = 0;
}

/**
 * Borra el coste, las modificaciones y los avisos (`ToolEffects::clear`).
 *
 * @param effects Efectos a limpiar.
 */
void mp_tool_effects_clear(MpToolEffects *effects)
{
    effects->cost = 0;
    effects->mod_count = 0;
    effects->msg_count = 0;
}

/**
 * Valor pendiente del mapa en una posicion, o el del mundo si no hay.
 *
 * Port de `ToolEffects::getMapValue()` (tool.cpp:161).
 *
 * @param effects Efectos pendientes.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @return Valor del tile (con bits de estado).
 */
uint16_t mp_tool_effects_get_map_value(const MpToolEffects *effects,
                                       int32_t x, int32_t y)
{
    int32_t i;

    for (i = 0; i < effects->mod_count; i++) {
        if (effects->mods[i].x == x && effects->mods[i].y == y) {
            return effects->mods[i].value;
        }
    }

    /* El original lee `sim->map[x][y]` sin comprobar los limites. Aqui se usa
     * `mp_map_get_tile()`, que devuelve 0 fuera del mapa: todas las llamadas
     * reales del upstream ya comprueban los limites antes. */
    return mp_map_get_tile(effects->sim, x, y);
}

/**
 * Caracteres del tile en una posicion, respetando las pendientes.
 *
 * Port de `ToolEffects::getMapTile()` (tool.h:164).
 *
 * @param effects Efectos pendientes.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @return Tile sin los bits de estado.
 */
uint16_t mp_tool_effects_get_map_tile(const MpToolEffects *effects,
                                      int32_t x, int32_t y)
{
    return (uint16_t)(mp_tool_effects_get_map_value(effects, x, y) &
                      MP_LOMASK);
}

/**
 * Coste acumulado (`ToolEffects::getCost`).
 *
 * @param effects Efectos pendientes.
 * @return Coste acumulado.
 */
int32_t mp_tool_effects_get_cost(const MpToolEffects *effects)
{
    return effects->cost;
}

/**
 * Suma un coste (`ToolEffects::addCost`).
 *
 * @param effects Efectos pendientes.
 * @param amount  Cantidad a sumar.
 */
void mp_tool_effects_add_cost(MpToolEffects *effects, int32_t amount)
{
    effects->cost += amount;
}

/**
 * Fija el valor de una posicion (`ToolEffects::setMapValue`).
 *
 * El original hace `this->modifications[pos] = mapVal;` sobre un
 * `std::map<Position, MapValue>`: una segunda escritura en la misma posicion
 * SOBREESCRIBE la anterior, no anade una entrada nueva. Aqui se busca la
 * posicion y se reemplaza el valor; si no existe, se anade.
 *
 * @param effects Efectos pendientes.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param value   Valor a escribir.
 */
void mp_tool_effects_set_map_value(MpToolEffects *effects, int32_t x,
                                   int32_t y, uint16_t value)
{
    int32_t i;

    for (i = 0; i < effects->mod_count; i++) {
        if (effects->mods[i].x == x && effects->mods[i].y == y) {
            effects->mods[i].value = value;
            return;
        }
    }

    if (effects->mod_count + 1 > effects->mod_cap) {
        MpToolModification *nuevo;

        nuevo = (MpToolModification *)mp_tool_grow(
            effects->mods, &effects->mod_cap, effects->mod_count + 1,
            sizeof(MpToolModification));
        if (nuevo == NULL) {
            /* Sin memoria: la modificacion se pierde. */
            return;
        }
        effects->mods = nuevo;
    }

    effects->mods[effects->mod_count].x = (int16_t)x;
    effects->mods[effects->mod_count].y = (int16_t)y;
    effects->mods[effects->mod_count].value = value;
    effects->mod_count++;
}

/**
 * Encola un aviso para la interfaz (`ToolEffects::addFrontendMessage`).
 *
 * @param effects Efectos pendientes.
 * @param type    Tipo de aviso (ver MpToolMessageType).
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 */
void mp_tool_effects_add_message(MpToolEffects *effects, int32_t type,
                                 int32_t x, int32_t y)
{
    if (effects->msg_count + 1 > effects->msg_cap) {
        MpToolMessage *nuevo;

        nuevo = (MpToolMessage *)mp_tool_grow(effects->msgs,
                                              &effects->msg_cap,
                                              effects->msg_count + 1,
                                              sizeof(MpToolMessage));
        if (nuevo == NULL) {
            return;
        }
        effects->msgs = nuevo;
    }

    effects->msgs[effects->msg_count].type = type;
    effects->msgs[effects->msg_count].x = (int16_t)x;
    effects->msgs[effects->msg_count].y = (int16_t)y;
    effects->msg_count++;
}

/**
 * Aplica los efectos al mundo (`ToolEffects::modifyWorld`).
 *
 * @param effects Efectos a aplicar.
 */
void mp_tool_effects_modify_world(MpToolEffects *effects)
{
    MpSim *sim = effects->sim;
    int32_t i;

    mp_spend(sim, effects->cost);   /* Spend the costs */
    mp_update_funds(sim);           /* Upstream: `updateFunds()`. */

    /* Modify the world. */
    for (i = 0; i < effects->mod_count; i++) {
        mp_map_set_tile(sim, effects->mods[i].x, effects->mods[i].y,
                        effects->mods[i].value);
    }

    /* And finally send the messages.
     *
     * Upstream: cada aviso llama a `callback()`, que en la referencia
     * headless no hace nada (el `callbackHook` es NULL) y ademas NO muta el
     * estado ni consume PRNG. En el port los avisos se guardan para que el
     * cliente pueda consultarlos, pero se DESCARTAN aqui igual que el
     * original los destruye con `clear()`. */
    effects->msg_count = 0;

    mp_tool_effects_clear(effects);
}

/**
 * Aplica los efectos si hay fondos suficientes
 * (`ToolEffects::modifyIfEnoughFunding`).
 *
 * @param effects Efectos a aplicar.
 * @return 1 si se han aplicado, 0 si no habia dinero suficiente.
 */
int mp_tool_effects_modify_if_enough_funding(MpToolEffects *effects)
{
    if (effects->sim->total_funds < effects->cost) {
        return 0; /* Not enough money */
    }

    mp_tool_effects_modify_world(effects);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Utilidades (tool.cpp:236-633)                                        */
/* ------------------------------------------------------------------ */

/**
 * Pone un parque en un tile (`Micropolis::putDownPark`).
 *
 * @param sim     Simulador.
 * @param map_h   Coordenada X.
 * @param map_v   Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_put_down_park(MpSim *sim, int32_t map_h, int32_t map_v,
                                      MpToolEffects *effects)
{
    /* Upstream: `getRandom(4)` es INCLUSIVO, asi que el 4 (la fuente) es
     * posible. No se "arregla". */
    int16_t value = mp_get_random(sim, 4);
    MapValue tile = MP_BURNBIT | MP_BULLBIT;

    if (value == 4) {
        tile |= MP_FOUNTAIN | MP_ANIMBIT;
    } else {
        /* El original asigna a un `short`: el truncamiento a 16 bits se
         * reproduce con el cast explicito. */
        tile |= (uint16_t)((int16_t)value + MP_WOODS2);
    }

    if (mp_tool_effects_get_map_value(effects, map_h, map_v) != MP_DIRT) {
        return MP_TOOLRESULT_NEED_BULLDOZE;
    }

    mp_tool_effects_add_cost(effects, mp_tool_g_cost_of[MP_TOOL_PARK]);
    mp_tool_effects_set_map_value(effects, map_h, map_v, tile);

    return MP_TOOLRESULT_OK;
}

/**
 * Pone un nodo de la red de telecommunications
 * (`Micropolis::putDownNetwork`).
 *
 * @param sim     Simulador.
 * @param map_h   Coordenada X.
 * @param map_v   Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_put_down_network(MpSim *sim, int32_t map_h,
                                         int32_t map_v, MpToolEffects *effects)
{
    MapTile tile = mp_tool_effects_get_map_tile(effects, map_h, map_v);

    if (tile != MP_DIRT && mp_tally(sim, tile)) {
        mp_tool_effects_add_cost(effects, mp_tool_g_cost_of[MP_TOOL_BULLDOZER]);
        mp_tool_effects_set_map_value(effects, map_h, map_v, MP_DIRT);
        tile = MP_DIRT;
    }

    if (tile != MP_DIRT) {
        return MP_TOOLRESULT_NEED_BULLDOZE;
    }

    mp_tool_effects_set_map_value(effects, map_h, map_v,
                                  MP_TELEBASE | MP_CONDBIT | MP_BURNBIT |
                                  MP_BULLBIT | MP_ANIMBIT);

    mp_tool_effects_add_cost(effects, mp_tool_g_cost_of[MP_TOOL_NETWORK]);

    return MP_TOOLRESULT_OK;
}

/**
 * Pone un tile de agua (`Micropolis::putDownWater`).
 *
 * @param sim     Simulador.
 * @param map_h   Coordenada X.
 * @param map_v   Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_put_down_water(MpSim *sim, int32_t map_h,
                                       int32_t map_v, MpToolEffects *effects)
{
    MapTile tile = mp_tool_effects_get_map_tile(effects, map_h, map_v);

    if (tile == MP_RIVER) {
        return MP_TOOLRESULT_FAILED;
    }

    mp_tool_effects_set_map_value(effects, map_h, map_v, MP_RIVER);

    mp_tool_effects_add_cost(effects, mp_tool_g_cost_of[MP_TOOL_WATER]);

    return MP_TOOLRESULT_OK;
}

/**
 * Pone un tile de tierra (`Micropolis::putDownLand`).
 *
 * @param sim     Simulador.
 * @param map_h   Coordenada X.
 * @param map_v   Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_put_down_land(MpSim *sim, int32_t map_h,
                                      int32_t map_v, MpToolEffects *effects)
{
    int32_t tile = mp_tool_effects_get_map_tile(effects, map_h, map_v);

    if (tile == MP_DIRT) {
        return MP_TOOLRESULT_FAILED;
    }

    mp_tool_effects_set_map_value(effects, map_h, map_v, MP_DIRT);

    mp_tool_effects_add_cost(effects, mp_tool_g_cost_of[MP_TOOL_LAND]);

    return MP_TOOLRESULT_OK;
}

/**
 * Suaviza los arboles de una posicion dejando la escritura pendiente.
 *
 * Copia de `Micropolis::smoothTreesAt(int x, int y, bool preserve,
 * ToolEffects *effects)` (generate.cpp:431) adaptada a `MpToolEffects`.
 *
 * Se reimplementa aqui (en vez de llamar a `mp_smooth_trees_at_ex()`) porque
 * esa funcion del port trabaja con un `MpTreeEffects` de UNA sola
 * modificacion, y la herramienta del bosque necesita acumular hasta ocho
 * escrituras en el mismo efecto.
 *
 * @param sim      Simulador.
 * @param x        Coordenada X.
 * @param y        Coordenada Y.
 * @param preserve 1 si no se borra el arbol cuando el patron es 0.
 * @param effects  Efectos donde dejar las modificaciones.
 */
static void mp_tool_smooth_trees_at(MpSim *sim, int32_t x, int32_t y,
                                    int32_t preserve, MpToolEffects *effects)
{
    static const int16_t dx[4] = { -1,  0,  1,  0 };
    static const int16_t dy[4] = {  0,  1,  0, -1 };
    static const int16_t tree_table[16] = {
        0,  0,  0,  34,
        0,  0,  36, 35,
        0,  32, 0,  33,
        30, 31, 29, 37
    };

    int32_t bit_index = 0;
    int32_t z;
    int32_t temp;

    if (!mp_is_tree(mp_tool_effects_get_map_value(effects, x, y))) {
        return;
    }

    for (z = 0; z < 4; z++) {
        bit_index = bit_index << 1;
        int32_t x_temp = x + dx[z];
        int32_t y_temp = y + dy[z];
        if (mp_test_bounds(x_temp, y_temp) &&
            mp_is_tree(mp_tool_effects_get_map_value(effects, x_temp,
                                                      y_temp))) {
            bit_index++;
        }
    }

    temp = tree_table[bit_index & 15];
    if (temp) {
        if (temp != MP_WOODS) {
            if ((x + y) & 1) {
                temp = temp - 8;
            }
        }
        mp_tool_effects_set_map_value(effects, x, y,
                                      (uint16_t)(temp | MP_BLBNBIT));
    } else {
        if (!preserve) {
            mp_tool_effects_set_map_value(effects, x, y, (uint16_t)temp);
        }
    }
}

/**
 * Pone un bosque (`Micropolis::putDownForest`).
 *
 * @param sim     Simulador.
 * @param map_h   Coordenada X.
 * @param map_v   Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_put_down_forest(MpSim *sim, int32_t map_h,
                                        int32_t map_v, MpToolEffects *effects)
{
    static const int16_t dx[8] = { -1,  0,  1, -1, 1, -1,  0,  1, };
    static const int16_t dy[8] = { -1, -1, -1,  0, 0,  1,  1,  1, };

    int32_t i;

    mp_tool_effects_set_map_value(effects, map_h, map_v,
                                  MP_WOODS | MP_BLBNBIT);

    for (i = 0; i < 8; i++) {
        int32_t xx = map_h + dx[i];
        int32_t yy = map_v + dy[i];
        if (mp_test_bounds(xx, yy)) {
            mp_tool_smooth_trees_at(sim, xx, yy, 1, effects);
        }
    }

    mp_tool_effects_add_cost(effects, mp_tool_g_cost_of[MP_TOOL_FOREST]);

    return MP_TOOLRESULT_OK;
}

/**
 * Calcula donde esta el CENTRO de una zona grande, segun el tile pulsado.
 *
 * Port de la funcion estatica `checkBigZone()` (tool.cpp:394).
 *
 * Solo se reconocen los tiles interiores, y posiblemente ni siquiera
 * completos (el estadio mientras la partida esta en marcha).
 *
 * @param id       Tile pulsado.
 * @param delta_h  Salida: correccion horizontal del centro.
 * @param delta_v  Salida: correccion vertical del centro.
 * @return Tamano de la zona (0 si el tile no pertenece a ninguna).
 */
static int32_t mp_tool_check_big_zone(MapTile id, int16_t *delta_h,
                                       int16_t *delta_v)
{
    switch (id) {

    case MP_POWERPLANT:      /* check coal plant */
    case MP_PORT:            /* check sea port */
    case MP_NUCLEAR:         /* check nuc plant */
    case MP_STADIUM:         /* check stadium */
        *delta_h = 0;
        *delta_v = 0;
        return 4;

    case MP_POWERPLANT + 1:  /* check coal plant */
    case MP_COALSMOKE3:      /* check coal plant, smoke */
    case MP_COALSMOKE3 + 1:  /* check coal plant, smoke */
    case MP_COALSMOKE3 + 2:  /* check coal plant, smoke */
    case MP_PORT + 1:        /* check sea port */
    case MP_NUCLEAR + 1:     /* check nuc plant */
    case MP_STADIUM + 1:     /* check stadium */
        *delta_h = -1;
        *delta_v = 0;
        return 4;

    case MP_POWERPLANT + 4:  /* check coal plant */
    case MP_PORT + 4:        /* check sea port */
    case MP_NUCLEAR + 4:     /* check nuc plant */
    case MP_STADIUM + 4:     /* check stadium */
        *delta_h = 0;
        *delta_v = -1;
        return 4;

    case MP_POWERPLANT + 5:  /* check coal plant */
    case MP_PORT + 5:        /* check sea port */
    case MP_NUCLEAR + 5:     /* check nuc plant */
    case MP_STADIUM + 5:     /* check stadium */
        *delta_h = -1;
        *delta_v = -1;
        return 4;

    case MP_AIRPORT:         /* check airport */
        *delta_h = 0;
        *delta_v = 0;
        return 6;

    case MP_AIRPORT + 1:
        *delta_h = -1;
        *delta_v = 0;
        return 6;

    case MP_AIRPORT + 2:
        *delta_h = -2;
        *delta_v = 0;
        return 6;

    case MP_AIRPORT + 3:
        *delta_h = -3;
        *delta_v = 0;
        return 6;

    case MP_AIRPORT + 6:
        *delta_h = 0;
        *delta_v = -1;
        return 6;

    case MP_AIRPORT + 7:
        *delta_h = -1;
        *delta_v = -1;
        return 6;

    case MP_AIRPORT + 8:
        *delta_h = -2;
        *delta_v = -1;
        return 6;

    case MP_AIRPORT + 9:
        *delta_h = -3;
        *delta_v = -1;
        return 6;

    case MP_AIRPORT + 12:
        *delta_h = 0;
        *delta_v = -2;
        return 6;

    case MP_AIRPORT + 13:
        *delta_h = -1;
        *delta_v = -2;
        return 6;

    case MP_AIRPORT + 14:
        *delta_h = -2;
        *delta_v = -2;
        return 6;

    case MP_AIRPORT + 15:
        *delta_h = -3;
        *delta_v = -2;
        return 6;

    case MP_AIRPORT + 18:
        *delta_h = 0;
        *delta_v = -3;
        return 6;

    case MP_AIRPORT + 19:
        *delta_h = -1;
        *delta_v = -3;
        return 6;

    case MP_AIRPORT + 20:
        *delta_h = -2;
        *delta_v = -3;
        return 6;

    case MP_AIRPORT + 21:
        *delta_h = -3;
        *delta_v = -3;
        return 6;

    default:
        *delta_h = 0;
        *delta_v = 0;
        return 0;

    }
}

/**
 * Indica si un tile se puede nivelar automaticamente
 * (`Micropolis::tally`).
 *
 * @param sim        Simulador.
 * @param tile_value Valor del tile.
 * @return 1 si se puede nivelar, 0 si no.
 */
int32_t mp_tally(MpSim *sim, int32_t tile_value)
{
    /* El original recibe un `short`: el truncamiento a 16 bits se reproduce
     * con el cast explicito. */
    int16_t value = (int16_t)tile_value;

    (void)sim;

    return (value >= MP_FIRSTRIVEDGE && value <= MP_LASTRUBBLE) ||
           (value >= MP_POWERBASE + 2 && value <= MP_POWERBASE + 12) ||
           (value >= MP_TINYEXP && value <= MP_LASTTINYEXP + 2);
}

/**
 * Tamano de la zona a la que pertenece un tile
 * (`Micropolis::checkSize`).
 *
 * Upstream: el aeropuerto (709..744) NO esta cubierto por ninguna de las dos
 * ramas, asi que `checkSize()` devuelve 0 para el. Se replica tal cual.
 *
 * @param tile_value Valor del tile.
 * @return 3, 4 o 0 si el tile no pertenece a ninguna zona.
 */
int32_t mp_check_size(int32_t tile_value)
{
    int16_t value = (int16_t)tile_value;

    /* check for the normal com, resl, ind 3x3 zones & the fireDept & PoliceDept */
    if ((value >= MP_RESBASE - 1 && value <= MP_PORTBASE - 1) ||
        (value >= MP_LASTPOWERPLANT + 1 && value <= MP_POLICESTATION + 4) ||
        (value >= MP_CHURCH1BASE && value <= MP_CHURCH7LAST)) {
        return 3;
    }

    if ((value >= MP_PORTBASE && value <= MP_LASTPORT) ||
        (value >= MP_COALBASE && value <= MP_LASTPOWERPLANT) ||
        (value >= MP_STADIUMBASE && value <= MP_LASTZONE)) {
        return 4;
    }

    return 0;
}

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
                     int32_t size_y, MpToolEffects *effects)
{
    int32_t cnt;

    /* this will do the upper bordering row */
    for (cnt = 0; cnt < size_x; cnt++) {
        mp_connect_tile(sim, x + cnt, y - 1, MP_CONNECT_TILE_FIX, effects);
    }

    /* this will do the left bordering row */
    for (cnt = 0; cnt < size_y; cnt++) {
        mp_connect_tile(sim, x - 1, y + cnt, MP_CONNECT_TILE_FIX, effects);
    }

    /* this will do the bottom bordering row */
    for (cnt = 0; cnt < size_x; cnt++) {
        mp_connect_tile(sim, x + cnt, y + size_y, MP_CONNECT_TILE_FIX,
                        effects);
    }

    /* this will do the right bordering row */
    for (cnt = 0; cnt < size_y; cnt++) {
        mp_connect_tile(sim, x + size_x, y + cnt, MP_CONNECT_TILE_FIX,
                        effects);
    }
}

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
                     MpToolEffects *effects)
{
    mp_put_building_anim(sim, left_x, top_y, size_x, size_y, base_tile, 0,
                          effects);
}

/**
 * Coloca los tiles de un edificio, con la marca de animacion
 * (`Micropolis::putBuilding`).
 *
 * Los tiles se colocan en orden de FILAS (el original incrementa el tile base
 * en el bucle interior, que recorre las columnas de izquierda a derecha).
 * El centro de la zona (relativo (1, 1)) lleva el bit `ZONEBIT` y el tile
 * relativo (1, 2) lleva `ANIMBIT` si el edificio es animado (solo lo es la
 * central nuclear).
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
                          int32_t ani_flag, MpToolEffects *effects)
{
    int32_t dy;
    int32_t dx;
    uint16_t base = base_tile;

    (void)sim;

    for (dy = 0; dy < size_y; dy++) {
        int32_t pos_y = top_y + dy;

        for (dx = 0; dx < size_x; dx++) {
            int32_t pos_x = left_x + dx;

            MapValue tile_value = (MapValue)(base | MP_BNCNBIT);
            if (dx == 1) {
                if (dy == 1) {
                    tile_value |= MP_ZONEBIT;
                } else if (dy == 2 && ani_flag) {
                    tile_value |= MP_ANIMBIT;
                }
            }

            mp_tool_effects_set_map_value(effects, pos_x, pos_y, tile_value);

            base++;
        }
    }
}

/**
 * Prepara el solar donde se va a construir un edificio
 * (`Micropolis::prepareBuildingSite`).
 *
 * @param sim     Simulador.
 * @param left_x  Columna izquierda del edificio.
 * @param top_y   Fila superior del edificio.
 * @param size_x  Tamano horizontal.
 * @param size_y  Tamano vertical.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_prepare_building_site(MpSim *sim, int32_t left_x,
                                              int32_t top_y, int32_t size_x,
                                              int32_t size_y,
                                              MpToolEffects *effects)
{
    int32_t dy;
    int32_t dx;

    /* Check that the entire site is on the map */
    if (left_x < 0 || left_x + size_x > MP_WORLD_W) {
        return MP_TOOLRESULT_FAILED;
    }
    if (top_y < 0 || top_y + size_y > MP_WORLD_H) {
        return MP_TOOLRESULT_FAILED;
    }

    /* Check whether the tiles are clear */
    for (dy = 0; dy < size_y; dy++) {
        int32_t pos_y = top_y + dy;

        for (dx = 0; dx < size_x; dx++) {
            int32_t pos_x = left_x + dx;

            uint16_t tile_value = mp_tool_effects_get_map_tile(effects, pos_x,
                                                              pos_y);

            if (tile_value == MP_DIRT) { /* DIRT tile is buidable */
                continue;
            }

            if (!sim->auto_bulldoze) {
                /* No DIRT and no bull-dozer => not buildable */
                return MP_TOOLRESULT_NEED_BULLDOZE;
            }
            if (!mp_tally(sim, tile_value)) {
                /* tilevalue cannot be auto-bulldozed */
                return MP_TOOLRESULT_NEED_BULLDOZE;
            }

            mp_tool_effects_set_map_value(effects, pos_x, pos_y, MP_DIRT);
            mp_tool_effects_add_cost(effects,
                                     mp_tool_g_cost_of[MP_TOOL_BULLDOZER]);
        }
    }

    return MP_TOOLRESULT_OK;
}

/**
 * Construye un edificio (`Micropolis::buildBuilding`).
 *
 * @param sim     Simulador.
 * @param map_h   Coordenada X del tile central.
 * @param map_v   Coordenada Y del tile central.
 * @param props   Propiedades del edificio.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_build_building(MpSim *sim, int32_t map_h, int32_t map_v,
                                      const MpBuildingProperties *props,
                                      MpToolEffects *effects)
{
    int32_t prepare_result;

    map_h--; map_v--; /* Move position to top-left */

    prepare_result = mp_tool_prepare_building_site(sim, map_h, map_v,
                                                    props->size_x,
                                                    props->size_y, effects);
    if (prepare_result != MP_TOOLRESULT_OK) {
        return prepare_result;
    }

    /* Preparation was ok, put down the building. */
    mp_tool_effects_add_cost(effects, mp_tool_g_cost_of[props->tool]);

    mp_put_building_anim(sim, map_h, map_v, props->size_x, props->size_y,
                          props->base_tile, props->animated, effects);

    mp_check_border(sim, map_h, map_v, props->size_x, props->size_y, effects);

    return MP_TOOLRESULT_OK;
}

/**
 * Construye un edificio y avisa a la interfaz
 * (`Micropolis::buildBuildingTool`).
 *
 * @param sim     Simulador.
 * @param map_h   Coordenada X del tile central.
 * @param map_v   Coordenada Y del tile central.
 * @param props   Propiedades del edificio.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_build_building_tool(MpSim *sim, int32_t map_h,
                                            int32_t map_v,
                                            const MpBuildingProperties *props,
                                            MpToolEffects *effects)
{
    int32_t result = mp_tool_build_building(sim, map_h, map_v, props, effects);

    if (result == MP_TOOLRESULT_OK) {
        /* send 'didtool' message */
        mp_tool_effects_add_message(effects, MP_TOOL_MSG_DID_TOOL, map_h,
                                    map_v);
    }

    return result;
}

/* ------------------------------------------------------------------ */
/* Informe de estado (tool.cpp:780-901)                                 */
/* ------------------------------------------------------------------ */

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
                        int32_t map_v)
{
    int32_t z;

    switch (cat_no) {

    case 0:
    default:
        z = mp_map_world_get(&sim->population_density_map, map_h, map_v);
        z = z >> 6;
        z = z & 3;
        return z + MP_STR202_POPULATIONDENSITY_LOW;

    case 1:
        z = mp_map_world_get(&sim->land_value_map, map_h, map_v);
        if (z < 30) return MP_STR202_LANDVALUE_SLUM;
        if (z < 80) return MP_STR202_LANDVALUE_LOWER_CLASS;
        if (z < 150) return MP_STR202_LANDVALUE_MIDDLE_CLASS;
        return MP_STR202_LANDVALUE_HIGH_CLASS;

    case 2:
        z = mp_map_world_get(&sim->crime_rate_map, map_h, map_v);
        z = z >> 6;
        z = z & 3;
        return z + MP_STR202_CRIME_NONE;

    case 3:
        z = mp_map_world_get(&sim->pollution_density_map, map_h, map_v);
        if (z < 64 && z > 0) return 13;
        z = z >> 6;
        z = z & 3;
        return z + MP_STR202_POLLUTION_NONE;

    case 4:
        z = mp_map_world_get(&sim->rate_of_growth_map, map_h, map_v);
        if (z < 0) return MP_STR202_GROWRATE_DECLINING;
        if (z == 0) return MP_STR202_GROWRATE_STABLE;
        if (z > 100) return MP_STR202_GROWRATE_FASTGROWTH;
        return MP_STR202_GROWRATE_SLOWGROWTH;

    }
}

/**
 * Informe de estado de un tile (`Micropolis::doZoneStatus`).
 *
 * Upstream: el codigo de abajo "parece erroneo": el 0 es un valor valido
 * (el 'dirt') y el limite superior tampoco se comprueba bien ('stri.219'
 * solo tiene 27 lineas). Se replica tal cual, con el mismo `i = 28` cuando
 * el indice queda fuera de rango.
 *
 * @param sim   Simulador.
 * @param map_h Coordenada X.
 * @param map_v Coordenada Y.
 */
void mp_do_zone_status(MpSim *sim, int32_t map_h, int32_t map_v)
{
    int32_t tile_category;
    int32_t status[5];
    int16_t tile_num;
    int16_t i;

    tile_num = (int16_t)(mp_map_get_tile(sim, map_h, map_v) & MP_LOMASK);

    if (tile_num >= MP_COALSMOKE1 && tile_num < MP_FOOTBALLGAME1) {
        tile_num = MP_COALBASE;
    }

    /* Find the category where the tile belongs to
     * Note: If 'tileNum < idArray[i]', it belongs to category i-1 */
    for (i = 1; i < 29; i++) {
        if (tile_num < mp_tool_id_array[i]) {
            break;
        }
    }

    i--;
    /* i contains the category that the tile belongs to (in theory 0..27).
     * However, it is 0..26, since 956 is the first unused tile */

    /* FIXME: This needs to be fixed to support plug-in churches. */

    /* Code below looks buggy, 0 is a valid value (namely 'dirt'), and upper
     * limit is not correctly checked either ('stri.219' has only 27 lines). */

    /* FIXME: This is strange... Normalize to zero based index. */
    if (i < 1 || i > 28) {
        i = 28;  /* This breaks the program (when you click 'dirt') */
    }

    /* Obtain the string index of the tile category.
     * 'stri.219' has only 27 lines, so 0 <= i <= 26 is acceptable. */
    tile_category = i + 1;

    for (i = 0; i < 5; i++) {
        int32_t id = mp_clamp32(mp_get_density(sim, i, map_h, map_v) + 1, 1,
                                20);
        status[i] = id;
    }

    /* Upstream: `doShowZoneStatus(tileCategory, status[0..4], mapH, mapV)`,
     * que es un `callback()` a la interfaz: no muta el estado. */
    (void)tile_category;
    (void)status;
}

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
                   MpToolEffects *effects)
{
    int32_t xx;
    int32_t yy;

    for (xx = x; xx < x + size; xx++) {
        for (yy = y; yy < y + size; yy++) {

            if (mp_test_bounds(xx, yy)) {
                int32_t tile = mp_tool_effects_get_map_tile(effects, xx, yy);

                if (tile != MP_RADTILE && tile != MP_DIRT) {
                    tile = sim->do_animation
                        ? (MP_TINYEXP + mp_get_random(sim, 2))
                        : MP_SOMETINYEXP;
                    mp_tool_effects_set_map_value(effects, xx, yy,
                                                  (uint16_t)(tile | MP_ANIMBIT |
                                                             MP_BULLBIT));
                }
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Herramientas (tool.cpp:944-1365)                                     */
/* ------------------------------------------------------------------ */

/**
 * Herramienta de consulta (`Micropolis::queryTool`).
 *
 * @param sim Simulador.
 * @param x   Coordenada X.
 * @param y   Coordenada Y.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_query_tool(MpSim *sim, int32_t x, int32_t y)
{
    if (!mp_test_bounds(x, y)) {
        return MP_TOOLRESULT_FAILED;
    }

    mp_do_zone_status(sim, x, y);
    /* Upstream: `didTool("Qry", x, y)` -> callback a la interfaz. */

    return MP_TOOLRESULT_OK;
}

/**
 * Herramienta de nivelado (`Micropolis::bulldozerTool`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_bulldozer_tool(MpSim *sim, int32_t x, int32_t y,
                                       MpToolEffects *effects)
{
    int32_t result = MP_TOOLRESULT_OK;

    if (!mp_test_bounds(x, y)) {
        return MP_TOOLRESULT_FAILED;
    }

    MapValue map_val = mp_tool_effects_get_map_value(effects, x, y);
    MapTile tile = (MapTile)(map_val & MP_LOMASK);

    int32_t zone_size = 0; /* size of the zone, 0 means invalid. */
    int16_t delta_h = 0;   /* Amount of horizontal shift to the center tile. */
    int16_t delta_v = 0;   /* Amount of vertical shift to the center tile. */

    if (map_val & MP_ZONEBIT) { /* zone center bit is set */
        zone_size = mp_check_size(tile);
        delta_h = 0;
        delta_v = 0;
    } else {
        zone_size = mp_tool_check_big_zone(tile, &delta_h, &delta_v);
    }

    if (zone_size > 0) {
        mp_tool_effects_add_cost(effects,
                                 mp_tool_g_cost_of[MP_TOOL_BULLDOZER]);

        int32_t doze_x = x;
        int32_t doze_y = y;
        int32_t center_x = x + delta_h;
        int32_t center_y = y + delta_v;

        switch (zone_size) {

        case 3:
            /* Upstream: sonido "Explosion-High". */
            mp_tool_effects_add_message(effects, MP_TOOL_MSG_MAKE_SOUND,
                                        doze_x, doze_y);

            mp_put_rubble(sim, center_x - 1, center_y - 1, 3, effects);
            break;

        case 4:
            /* Upstream: sonido "Explosion-Low". */
            mp_tool_effects_add_message(effects, MP_TOOL_MSG_MAKE_SOUND,
                                        doze_x, doze_y);

            mp_put_rubble(sim, center_x - 1, center_y - 1, 4, effects);
            break;

        case 6:
            /* Upstream: sonidos "Explosion-High" y "Explosion-Low". */
            mp_tool_effects_add_message(effects, MP_TOOL_MSG_MAKE_SOUND,
                                        doze_x, doze_y);

            mp_tool_effects_add_message(effects, MP_TOOL_MSG_MAKE_SOUND,
                                        doze_x, doze_y);

            mp_put_rubble(sim, center_x - 1, center_y - 1, 6, effects);
            break;

        default:
            /* Upstream: NOT_REACHED(). */
            break;

        }

        if (result == MP_TOOLRESULT_OK) {
            /* send 'didtool' message */
            mp_tool_effects_add_message(effects, MP_TOOL_MSG_DID_TOOL, x, y);
        }

        return result;

    }

    if (tile == MP_RIVER || tile == MP_REDGE || tile == MP_CHANNEL) {

        result = mp_connect_tile(sim, x, y, MP_CONNECT_TILE_BULLDOZE, effects);

        if (tile != mp_tool_effects_get_map_tile(effects, x, y)) {
            mp_tool_effects_add_cost(effects, 5);
        }
    } else {
        result = mp_connect_tile(sim, x, y, MP_CONNECT_TILE_BULLDOZE, effects);
    }

    if (result == MP_TOOLRESULT_OK) {
        /* send 'didtool' message */
        /* Upstream: ademas de encolar el aviso, llama a `didTool()` directamente
         * (un `callback()` que no muta el estado). */
        mp_tool_effects_add_message(effects, MP_TOOL_MSG_DID_TOOL, x, y);
    }

    return result;
}

/**
 * Herramienta de carretera (`Micropolis::roadTool`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_road_tool(MpSim *sim, int32_t x, int32_t y,
                                  MpToolEffects *effects)
{
    if (!mp_test_bounds(x, y)) {
        return MP_TOOLRESULT_FAILED;
    }

    int32_t result = mp_connect_tile(sim, x, y, MP_CONNECT_TILE_ROAD,
                                      effects);

    if (result == MP_TOOLRESULT_OK) {
        /* send 'didtool' message */
        mp_tool_effects_add_message(effects, MP_TOOL_MSG_DID_TOOL, x, y);
    }

    return result;
}

/**
 * Herramienta de via de tren (`Micropolis::railroadTool`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_railroad_tool(MpSim *sim, int32_t x, int32_t y,
                                      MpToolEffects *effects)
{
    if (!mp_test_bounds(x, y)) {
        return MP_TOOLRESULT_FAILED;
    }

    int32_t result = mp_connect_tile(sim, x, y, MP_CONNECT_TILE_RAILROAD,
                                      effects);

    if (result == MP_TOOLRESULT_OK) {
        /* send 'didtool' message */
        mp_tool_effects_add_message(effects, MP_TOOL_MSG_DID_TOOL, x, y);
    }

    return result;
}

/**
 * Herramienta de linea electrica (`Micropolis::wireTool`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_wire_tool(MpSim *sim, int32_t x, int32_t y,
                                 MpToolEffects *effects)
{
    if (!mp_test_bounds(x, y)) {
        return MP_TOOLRESULT_FAILED;
    }

    int32_t result = mp_connect_tile(sim, x, y, MP_CONNECT_TILE_WIRE,
                                      effects);

    if (result == MP_TOOLRESULT_OK) {
        /* send 'didtool' message */
        mp_tool_effects_add_message(effects, MP_TOOL_MSG_DID_TOOL, x, y);
    }

    return result;
}

/**
 * Herramienta de parque (`Micropolis::parkTool`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_park_tool(MpSim *sim, int32_t x, int32_t y,
                                 MpToolEffects *effects)
{
    if (!mp_test_bounds(x, y)) {
        return MP_TOOLRESULT_FAILED;
    }

    int32_t result = mp_tool_put_down_park(sim, x, y, effects);

    if (result == MP_TOOLRESULT_OK) {
        /* send 'didtool' message */
        mp_tool_effects_add_message(effects, MP_TOOL_MSG_DID_TOOL, x, y);
    }

    return result;
}

/**
 * Herramienta de red de telecommunications (`Micropolis::networkTool`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_network_tool(MpSim *sim, int32_t x, int32_t y,
                                     MpToolEffects *effects)
{
    if (!mp_test_bounds(x, y)) {
        return MP_TOOLRESULT_FAILED;
    }

    int32_t result = mp_tool_put_down_network(sim, x, y, effects);

    if (result == MP_TOOLRESULT_OK) {
        /* send 'didtool' message */
        mp_tool_effects_add_message(effects, MP_TOOL_MSG_DID_TOOL, x, y);
    }

    return result;
}

/**
 * Herramienta de agua (`Micropolis::waterTool`).
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_water_tool(MpSim *sim, int32_t x, int32_t y,
                                  MpToolEffects *effects)
{
    int32_t result;

    if (!mp_test_bounds(x, y)) {
        return MP_TOOLRESULT_FAILED;
    }

    result = mp_tool_bulldozer_tool(sim, x, y, effects);

    if (result == MP_TOOLRESULT_OK) {
        result = mp_tool_put_down_water(sim, x, y, effects);
    }

    if (result == MP_TOOLRESULT_OK) {
        /* send 'didtool' message */
        mp_tool_effects_add_message(effects, MP_TOOL_MSG_DID_TOOL, x, y);
    }

    return result;
}

/**
 * Herramienta de tierra (`Micropolis::landTool`).
 *
 * Upstream: el resultado del bulldozer se DESCARTA (la asignacion lo
 * sobrescribe). Se replica tal cual.
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_land_tool(MpSim *sim, int32_t x, int32_t y,
                                 MpToolEffects *effects)
{
    int32_t result;

    if (!mp_test_bounds(x, y)) {
        return MP_TOOLRESULT_FAILED;
    }

    /// Upstream: Is this good? It is not auto-bulldoze!!
    /// Upstream: Handle result value (probably)
    result = mp_tool_bulldozer_tool(sim, x, y, effects);

    result = mp_tool_put_down_land(sim, x, y, effects);

    if (result == MP_TOOLRESULT_OK) {
        /* send 'didtool' message */
        mp_tool_effects_add_message(effects, MP_TOOL_MSG_DID_TOOL, x, y);
    }

    return result;
}

/**
 * Herramienta de bosque (`Micropolis::forestTool`).
 *
 * Upstream: la primera comprobacion usa el valor enmascarado
 * (`(tile & LOMASK) != DIRT`) y la segunda el valor COMPLETO
 * (`tile == DIRT`), de modo que un tile de tierra con bits de estado NO
 * cuenta como tierra. Se replica tal cual.
 *
 * @param sim     Simulador.
 * @param x       Coordenada X.
 * @param y       Coordenada Y.
 * @param effects Efectos donde dejar las modificaciones.
 * @return Resultado de la herramienta (ver MpToolResult).
 */
static int32_t mp_tool_forest_tool(MpSim *sim, int32_t x, int32_t y,
                                   MpToolEffects *effects)
{
    int32_t result = MP_TOOLRESULT_OK;

    if (!mp_test_bounds(x, y)) {
        return MP_TOOLRESULT_FAILED;
    }

    MapValue tile = mp_tool_effects_get_map_value(effects, x, y);

    if (mp_is_tree(tile)) {
        return MP_TOOLRESULT_OK;
    }

    if ((tile & MP_LOMASK) != MP_DIRT) {
        /// Upstream: bulldozer should be free in terrain mode or from a free tool.
        result = mp_tool_bulldozer_tool(sim, x, y, effects);
    }

    tile = mp_tool_effects_get_map_value(effects, x, y);

    if (tile == MP_DIRT) {
        result = mp_tool_put_down_forest(sim, x, y, effects);

        if (result == MP_TOOLRESULT_OK) {
            /* send 'didtool' message */
            mp_tool_effects_add_message(effects, MP_TOOL_MSG_DID_TOOL, x, y);
        }

    } else {
        result = MP_TOOLRESULT_FAILED;
    }

    return result;
}

/* ------------------------------------------------------------------ */
/* Despachador (tool.cpp:1375-1592)                                     */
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
int32_t mp_do_tool(MpSim *sim, int32_t tool, int32_t tile_x, int32_t tile_y)
{
    MpToolEffects effects;
    int32_t result;

    mp_tool_effects_init(&effects, sim);

    switch (tool) {

    case MP_TOOL_RESIDENTIAL:
        result = mp_tool_build_building_tool(sim, tile_x, tile_y,
                                              &mp_tool_buildings[MP_BLD_RES],
                                              &effects);
        break;

    case MP_TOOL_COMMERCIAL:
        result = mp_tool_build_building_tool(sim, tile_x, tile_y,
                                              &mp_tool_buildings[MP_BLD_COM],
                                              &effects);
        break;

    case MP_TOOL_INDUSTRIAL:
        result = mp_tool_build_building_tool(sim, tile_x, tile_y,
                                              &mp_tool_buildings[MP_BLD_IND],
                                              &effects);
        break;

    case MP_TOOL_FIRESTATION:
        result = mp_tool_build_building_tool(sim, tile_x, tile_y,
                                              &mp_tool_buildings[MP_BLD_FIRE],
                                              &effects);
        break;

    case MP_TOOL_POLICESTATION:
        result = mp_tool_build_building_tool(sim, tile_x, tile_y,
                                              &mp_tool_buildings[MP_BLD_POLICE],
                                              &effects);
        break;

    case MP_TOOL_QUERY:
        /* Upstream: `return queryTool(tileX, tileY);` sin tocar los efectos
         * (no gasta dinero). */
        mp_tool_effects_free(&effects);
        return mp_tool_query_tool(sim, tile_x, tile_y);

    case MP_TOOL_WIRE:
        result = mp_tool_wire_tool(sim, tile_x, tile_y, &effects);
        break;

    case MP_TOOL_BULLDOZER:
        result = mp_tool_bulldozer_tool(sim, tile_x, tile_y, &effects);
        break;

    case MP_TOOL_RAILROAD:
        result = mp_tool_railroad_tool(sim, tile_x, tile_y, &effects);
        break;

    case MP_TOOL_ROAD:
        result = mp_tool_road_tool(sim, tile_x, tile_y, &effects);
        break;

    case MP_TOOL_STADIUM:
        result = mp_tool_build_building_tool(sim, tile_x, tile_y,
                                              &mp_tool_buildings[MP_BLD_STADIUM],
                                              &effects);
        break;

    case MP_TOOL_PARK:
        result = mp_tool_park_tool(sim, tile_x, tile_y, &effects);
        break;

    case MP_TOOL_SEAPORT:
        result = mp_tool_build_building_tool(sim, tile_x, tile_y,
                                              &mp_tool_buildings[MP_BLD_SEAPORT],
                                              &effects);
        break;

    case MP_TOOL_COALPOWER:
        result = mp_tool_build_building_tool(sim, tile_x, tile_y,
                                              &mp_tool_buildings[MP_BLD_COAL],
                                              &effects);
        break;

    case MP_TOOL_NUCLEARPOWER:
        result = mp_tool_build_building_tool(sim, tile_x, tile_y,
                                              &mp_tool_buildings[MP_BLD_NUCLEAR],
                                              &effects);
        break;

    case MP_TOOL_AIRPORT:
        result = mp_tool_build_building_tool(sim, tile_x, tile_y,
                                              &mp_tool_buildings[MP_BLD_AIRPORT],
                                              &effects);
        break;

    case MP_TOOL_NETWORK:
        result = mp_tool_network_tool(sim, tile_x, tile_y, &effects);
        break;

    case MP_TOOL_WATER:
        result = mp_tool_water_tool(sim, tile_x, tile_y, &effects);
        break;

    case MP_TOOL_LAND:
        result = mp_tool_land_tool(sim, tile_x, tile_y, &effects);
        break;

    case MP_TOOL_FOREST:
        result = mp_tool_forest_tool(sim, tile_x, tile_y, &effects);
        break;

    /* --- Extension del port: iglesia y hospital. ---
     *
     * El upstream no tiene estas herramientas, asi que no hay referencia con
     * la que comparar. Se implementan con el mismo modelo que el resto de
     * los edificios (`buildBuildingTool`): zona de 3x3 con el tile base
     * correspondiente, sobre terreno limpio. */
    case MP_TOOL_CHURCH:
        result = mp_tool_build_building_tool(sim, tile_x, tile_y,
                                              &mp_tool_buildings[MP_BLD_CHURCH],
                                              &effects);
        break;

    case MP_TOOL_HOSPITAL:
        result = mp_tool_build_building_tool(sim, tile_x, tile_y,
                                              &mp_tool_buildings[MP_BLD_HOSPITAL],
                                              &effects);
        break;

    default:
        mp_tool_effects_free(&effects);
        return MP_TOOLRESULT_FAILED;

    }

    /* Perform the effects of applying the tool if enough funds. */
    if (result == MP_TOOLRESULT_OK) {
        if (!mp_tool_effects_modify_if_enough_funding(&effects)) {
            mp_tool_effects_free(&effects);
            return MP_TOOLRESULT_NO_MONEY;
        }
    }

    mp_tool_effects_free(&effects);

    return result;
}

/**
 * Invalida los mapas (`Micropolis::invalidateMaps`).
 *
 * Upstream (stubs.cpp:303): `mapSerial++; callback("update", "s", "map");`
 * El `callback()` no llega a la referencia headless (su `callbackHook` es
 * NULL), asi que el UNICO efecto observable es el increment del numero de
 * serie, que aqui es `sim->map_serial`.
 *
 * El array `new_map_flags` del port NO se toca: en el original esos flags los
 * ponen los escaneres (`scan.cpp`), no `invalidateMaps()`.
 *
 * @param sim Simulador.
 */
static void mp_tool_invalidate_maps(MpSim *sim)
{
    sim->map_serial++;
}

/**
 * Pulsacion del raton (`Micropolis::toolDown`).
 *
 * @param sim    Simulador.
 * @param tool   Herramienta (ver MpEditingTool).
 * @param tile_x Coordenada X.
 * @param tile_y Coordenada Y.
 */
void mp_tool_down(MpSim *sim, int32_t tool, int32_t tile_x, int32_t tile_y)
{
    int32_t result = mp_do_tool(sim, tool, tile_x, tile_y);

    if (result == MP_TOOLRESULT_NEED_BULLDOZE) {
        /* Upstream: `sendMessage(MESSAGE_BULLDOZE_AREA_FIRST, ...)` y
         * `makeSound("interface", "UhUh", tileX << 4, tileY << 4)`.
         * Son avisos a la interfaz: no mutan el estado ni el PRNG. */
    } else if (result == MP_TOOLRESULT_NO_MONEY) {
        /* Upstream: `sendMessage(MESSAGE_NOT_ENOUGH_FUNDS, ...)` y
         * `makeSound("interface", "Sorry", tileX << 4, tileY << 4)`. */
    }

    sim->sim_pass = 0;
    mp_tool_invalidate_maps(sim);
}

/**
 * Valor absoluto (`absoluteValue` del original, micropolis.h:886).
 *
 * @param value Valor.
 * @return Valor absoluto.
 */
static int32_t mp_tool_absolute_value(int32_t value)
{
    if (value < 0) {
        return -value;
    }
    return value;
}

/**
 * Arrastre de una herramienta (`Micropolis::toolDrag`).
 *
 * El algoritmo tiene tres casos: linea vertical, linea horizontal y caso
 * general (diagonal) con sub-pasos. Se replica EXACTO, incluido
 * `numSubsteps = min(dx, dy)` y el reparto de `subX`/`subY`.
 *
 * @param sim     Simulador.
 * @param tool    Herramienta (ver MpEditingTool).
 * @param from_x  Coordenada X inicial.
 * @param from_y  Coordenada Y inicial.
 * @param to_x    Coordenada X final.
 * @param to_y    Coordenada Y final.
 */
void mp_tool_drag(MpSim *sim, int32_t tool, int32_t from_x, int32_t from_y,
                  int32_t to_x, int32_t to_y)
{
    /* Do not drag big tools. */
    int32_t tool_size = mp_tool_g_tool_size[tool];
    if (tool_size > 1) {
        mp_do_tool(sim, tool, to_x, to_y);

        sim->sim_pass = 0; /* update editors overlapping this one */
        mp_tool_invalidate_maps(sim);
        return;
    }

    int16_t dir_x = (to_x > from_x) ? 1 : -1; /* Horizontal step direction. */
    int16_t dir_y = (to_y > from_y) ? 1 : -1; /* Vertical step direction. */

    if (from_x == to_x && from_y == to_y) {
        return;
    }

    mp_do_tool(sim, tool, from_x, from_y); /* Ensure the start position is done. */

    /* Vertical line up or down */
    if (from_x == to_x && from_y != to_y) {

        while (from_y != to_y) {
            from_y += dir_y;
            mp_do_tool(sim, tool, from_x, from_y);
        }

        sim->sim_pass = 0; /* update editors overlapping this one */
        mp_tool_invalidate_maps(sim);
        return;
    }

    /* Horizontal line left/right */
    if (from_x != to_x && from_y == to_y) {

        while (from_x != to_x) {
            from_x += dir_x;
            mp_do_tool(sim, tool, from_x, from_y);
        }

        sim->sim_pass = 0; /* update editors overlapping this one */
        mp_tool_invalidate_maps(sim);
        return;
    }

    /* General case: both X and Y change. */

    int16_t dx = (int16_t)mp_tool_absolute_value(from_x - to_x);
    int16_t dy = (int16_t)mp_tool_absolute_value(from_y - to_y);

    int16_t sub_x = 0; /* Each X step is dy sub-steps. */
    int16_t sub_y = 0; /* Each Y step is dx sub-steps. */
    int16_t num_substeps = (dx < dy) ? dx : dy; /* Number of sub-steps we can do. */

    while (from_x != to_x || from_y != to_y) {
        sub_x += num_substeps;
        if (sub_x >= dy) {
            sub_x -= dy;
            from_x += dir_x;
            mp_do_tool(sim, tool, from_x, from_y);
        }

        sub_y += num_substeps;
        if (sub_y >= dx) {
            sub_y -= dx;
            from_y += dir_y;
            mp_do_tool(sim, tool, from_x, from_y);
        }
    }

    sim->sim_pass = 0;
    mp_tool_invalidate_maps(sim);
}

/* ------------------------------------------------------------------ */
/* Tablas publicas (tool.cpp:208-229)                                   */
/* ------------------------------------------------------------------ */

/**
 * Coste de una herramienta (`gCostOf` del original, tool.cpp:208).
 *
 * @param tool Herramienta (ver MpEditingTool).
 * @return Coste de la herramienta.
 */
int32_t mp_tool_cost(int32_t tool)
{
    return mp_tool_g_cost_of[tool];
}

/**
 * Tamano del edificio de una herramienta (`gToolSize`, tool.cpp:222).
 *
 * @param tool Herramienta (ver MpEditingTool).
 * @return Tamano del edificio.
 */
int32_t mp_tool_size(int32_t tool)
{
    return mp_tool_g_tool_size[tool];
}
