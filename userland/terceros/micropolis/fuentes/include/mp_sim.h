/* mp_sim.h
 *
 * Micropolis C -- API publica del motor de simulacion.
 *
 * Port a C puro de MicropolisCore (MicropolisEngine + CellEngine), GPL.
 *
 * Este header es la frontera estable del motor: la interfaz grafica en C
 * con SDL2 solo habla con esta API y nunca toca el estado interno.
 */

#ifndef MP_SIM_H
#define MP_SIM_H

#include "mp_types.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Mapa generico (equivalente a Map<DATA, BLKSIZE> del original)      */
/* ------------------------------------------------------------------ */

/**
 * Mapa del mundo particionado en bloques.
 *
 * Reproduce exactamente la semántica de la plantilla `Map<DATA, BLKSIZE>`
 * de map_type.h:
 *   - almacenamiento en modo columna-mayor: data[x * h + y]
 *   - `set`/`get` trabajan en coordenadas de bloque
 *   - `world_set`/`world_get` trabajan en coordenadas de mundo y dividen
 *   - las posiciones fuera del mapa devuelven el valor por defecto
 *
 * El original usa dos tipos de dato (Byte y short). Aqui se unifica en
 * int16_t: los valores son identicos y el valor por defecto de cada mapa
 * se guarda en `default_value`.
 */
typedef struct MpMap {
    int16_t *data;      /**< Datos lineales, columna-mayor. */
    int32_t block;      /**< Tamano del bloque en posiciones de mundo. */
    int32_t w;          /**< Numero de bloques en horizontal. */
    int32_t h;          /**< Numero de bloques en vertical. */
    int16_t default_value; /**< Valor devuelto fuera del mapa. */
    /**
     * 1 si el mapa original es de tipo `Byte` (8 bits) y 0 si es `short`.
     *
     * El original guarda algunos mapas en bytes y otros en cortos, y el
     * truncado a 8 bits es OBSERVABLE: por ejemplo `tempMap3.set(x, y,
     * value + 15)` con `value` ya cerca de 255 envuelve a 0 en el C++ pero
     * no en un mapa de 16 bits. `mp_map_set` reproduce el truncado.
     */
    int is_byte;
} MpMap;

/** Inicializa un mapa (reserva la memoria y lo limpia). */
int mp_map_init(MpMap *map, int32_t block, int16_t default_value, int is_byte);

/** Libera la memoria del mapa. */
void mp_map_free(MpMap *map);

/** Rellena todo el mapa con `value`. */
void mp_map_fill(MpMap *map, int16_t value);

/** Restablece todo el mapa al valor por defecto. */
void mp_map_clear(MpMap *map);

/** Escribe en coordenadas de bloque. Las posiciones fuera se ignoran. */
static inline void mp_map_set(MpMap *map, int32_t x, int32_t y, int16_t value)
{
    if (x >= 0 && x < map->w && y >= 0 && y < map->h) {
        /* Los mapas de tipo `Byte` del original truncan a 8 bits. */
        if (map->is_byte) {
            value = (int16_t)((uint16_t)value & 0x00ffu);
        }
        map->data[x * map->h + y] = value;
    }
}

/** Lee en coordenadas de bloque. Fuera del mapa devuelve el defecto. */
static inline int16_t mp_map_get(const MpMap *map, int32_t x, int32_t y)
{
    if (x < 0 || x >= map->w || y < 0 || y >= map->h) {
        return map->default_value;
    }
    return map->data[x * map->h + y];
}

/** Escribe en coordenadas de mundo (se divide por el tamano de bloque). */
static inline void mp_map_world_set(MpMap *map, int32_t x, int32_t y,
                                     int16_t value)
{
    if (x >= 0 && x < MP_WORLD_W && y >= 0 && y < MP_WORLD_H) {
        x /= map->block;
        y /= map->block;
        if (x < 0 || x >= map->w || y < 0 || y >= map->h) {
            return;
        }
        if (map->is_byte) {
            value = (int16_t)((uint16_t)value & 0x00ffu);
        }
        map->data[x * map->h + y] = value;
    }
}

/** Lee en coordenadas de mundo. Fuera del mapa devuelve el defecto. */
static inline int16_t mp_map_world_get(const MpMap *map, int32_t x, int32_t y)
{
    if (x < 0 || x >= MP_WORLD_W || y < 0 || y >= MP_WORLD_H) {
        return map->default_value;
    }
    x /= map->block;
    y /= map->block;
    if (x < 0 || x >= map->w || y < 0 || y >= map->h) {
        return map->default_value;
    }
    return map->data[x * map->h + y];
}

/* ------------------------------------------------------------------ */
/* Posicion                                                            */
/* ------------------------------------------------------------------ */

/** Posicion en coordenadas de mundo (tiles). */
typedef struct MpPosition {
    int32_t pos_x;
    int32_t pos_y;
} MpPosition;

/** Direcciones en pasos de 90 grados. */
int32_t mp_increment90(int32_t dir);

/** Devuelve la direccion de 90 grados opuesta. */
int32_t mp_increment180(int32_t dir);

/** Mueve la posicion un paso en `dir`. Devuelve 0 si no se pudo mover. */
int mp_position_move(MpPosition *pos, int32_t dir);

/** Indica si la posicion esta dentro del mapa. */
static inline int mp_position_on_map(const MpPosition *pos)
{
    return pos->pos_x >= 0 && pos->pos_x < MP_WORLD_W &&
           pos->pos_y >= 0 && pos->pos_y < MP_WORLD_H;
}

/* ------------------------------------------------------------------ */
/* Estado del motor                                                    */
/* ------------------------------------------------------------------ */

/** Niveles de dificultad. */
enum MpGameLevel {
    MP_LEVEL_EASY = 0,
    MP_LEVEL_MEDIUM,
    MP_LEVEL_HARD
};

/**
 * Tipos de escenario.
 *
 * El orden y los valores son los del enum `Scenario` del original
 * (`micropolis.h:753`): el numero de escenario se guarda en el fichero de
 * ciudad y se compara con `SC_RIO`, asi que cualquier reordenacion aqui
 * haria que el port cargara un escenario equivocado.
 */
enum MpScenario {
    MP_SC_NONE = 0,
    MP_SC_DULLSVILLE = 1,      /**< Dullsville (aburrimiento). */
    MP_SC_SAN_FRANCISCO = 2,   /**< San Francisco (terremoto). */
    MP_SC_HAMBURG = 3,         /**< Hamburgo (bombardeo). */
    MP_SC_BERN = 4,            /**< Berna (trafico). */
    MP_SC_TOKYO = 5,           /**< Tokio (monstruo). */
    MP_SC_DETROIT = 6,         /**< Detroit (delito). */
    MP_SC_BOSTON = 7,          /**< Boston (fusión nuclear). */
    MP_SC_RIO_DE_JANEIRO = 8,  /**< Rio de Janeiro (inundacion). */
    MP_SC_COUNT = 9
};

/**
 * Estado completo del simulador.
 *
 * Los campos siguen la nomenclatura del original (Micropolis) para que el
 * port sea cotejable linea a linea contra el C++.
 */
typedef struct MpSim MpSim;

struct MpSim {

    /* --- Mapas del mundo --- */
    uint16_t *map_base;            /**< WORLD_W * WORLD_H, columna-mayor. */
    uint16_t *map[MP_WORLD_MAX_W];     /**< map[x][y] -> tile. */

    MpMap population_density_map;
    MpMap traffic_density_map;
    MpMap pollution_density_map;
    MpMap land_value_map;
    MpMap crime_rate_map;
    MpMap terrain_density_map;
    MpMap temp_map1;
    MpMap temp_map2;
    MpMap temp_map3;
    MpMap power_grid_map;
    MpMap rate_of_growth_map;
    MpMap fire_station_map;
    MpMap fire_station_effect_map;
    MpMap police_station_map;
    MpMap police_station_effect_map;
    MpMap com_rate_map;

    /* --- Estado del motor ---
     *
     * Generado a partir de la clase `Micropolis` del original con
     * tools/gen_state.py. No editar a mano: para cambiarlo hay que
     * regenerar include/mp_state.inc.
     */
#include "mp_state.inc"

    /* --- Pilas de posiciones ---
     *
     * En el original `powerStackXY` y `curMapStackXY` son miembros de la
     * clase `Micropolis`. El generador de estado solo extrae campos
     * escalares y punteros, asi que estos arrays anaden a mano.
     *
     * Los punteros correspondientes (`power_stack_pointer` y
     * `cur_map_stack_pointer`) SI estan en mp_state.inc.
     */
    MpPosition power_stack_xy[MP_POWER_STACK_SIZE];
    MpPosition cur_map_stack_xy[MP_TRAFFIC_STACK_SIZE];

    /* --- Estado de la evaluacion (evaluate.cpp) ---
     *
     * No estan en include/mp_state.inc porque el generador solo traduce
     * miembros escalares y punteros: `problemVotes` y `problemOrder` son
     * arrays de tamano fijo y `cityClass` es un enum.
     *
     * Los arrays tienen PROBNUM + 1 elementos: el upstream accede al indice
     * PROBNUM (fuera de rango) al votar. Ver el comentario en mp_evaluate.c.
     */
    int16_t city_class;                        /**< MpCityClass. */
    int16_t problem_votes[MP_PROBNUM + 1];     /**< Votos por problema. */
    int16_t problem_order[MP_CVP_PROBLEM_COMPLAINTS]; /**< Orden de los problemas. */

    /* --- Semilla pedida por el usuario (campo propio del port) --- */
    int32_t seed;

    /**
     * Nombre de la ciudad (campo propio del port).
     *
     * En el original es un `std::string` (`cityName`); aqui es un buffer
     * fijo para no depender de la STL en C puro.
     */
    char city_name[64];

    /** D666: tamaño del mundo con el que están hechos `map` y los mapas auxiliares de este simulador. El motor lee el
     *  tamaño global (`mp_mundo_w`, `mp_mundo_h`): solo se usa un simulador cada vez o todos del mismo tamaño. */
    int mundo_w, mundo_h;

    /**
     * Banderas de "mapa cambiado" que avisan al cliente de que debe
     * redibujar un filtro (MapType del original).
     */
    int16_t new_map_flags[MP_MAP_TYPE_COUNT];

    /**
     * Sprites del upstream que el motor usa como puerta para el PRNG.
     *
     * QUIRK (sprite.cpp:333): `getSprite(tipo)` devuelve NULL si el sprite no
     * existe o si su `frame` vale 0. El motor NUNCA actualiza los sprites
     * (eso lo hace el front-end en `moveObjects()`, sprite.cpp:548), de modo
     * que, dentro del motor, un sprite creado ya no se borra nunca.
     *
     * - Tren (sprite.cpp:1833): `getSprite(SPRITE_TRAIN) == NULL` acorta el
     *   `&&`, asi que tras crear el PRIMER tren ya no se consume PRNG en las
     *   vias siguientes.
     * - Barco (simulate.cpp:1594): si ya existe un barco, `generateShip()` no
     *   se llama y no se consume PRNG.
     * - Monstruo (sprite.cpp:1912) y tornado (sprite.cpp:1991): si el sprite
     *   ya existe, la funcion vuelve pronto SIN consumir PRNG ni avisar.
     */
    int16_t train_sprite_active;
    int16_t ship_sprite_active;
    int16_t monster_sprite_active;
    int16_t tornado_sprite_active;

    /**
     * Posicion (en tiles) del sprite del barco.
     *
     * `makeShipHere(x, y)` (sprite.cpp:1900) crea el barco en pixeles:
     * `sprite->x = (x << 4) - 47`, `sprite->y = (y << 4)`, con
     * `xHot = 48` e `yHot = 0` (sprite.cpp:163-170). De ahi que el punto
     * "caliente" del barco sea `(x * 16 + 1, y * 16)`.
     *
     * La posicion importa porque `getBoatDistance()` (simulate.cpp:1250) la usa
     * y su resultado decide si `doBridge()` consume PRNG:
     * `getBoatDistance(pos) < 300 || (!(getRandom16() & 7))`.
     */
    int32_t ship_sprite_x;
    int32_t ship_sprite_y;

    /**
     * D674b: copia del censo de poblacion de la ultima vuelta completa al mapa (fases 1..8), para el cliente: res_pop,
     * com_pop e ind_pop se ponen a cero en cada ciclo y suben mientras se recorre el mapa. No entra en el hash ni en
     * la partida guardada, y el motor no la lee.
     */
    int16_t censo_res, censo_com, censo_ind;

    /** Datos del cliente (sprites y avisos, ver mp_sprite.h). Opaco. */
    void *aux;

    /**
     * Modulos de ampliacion (D664, ver mp_ext.h): NULL en el modo clasico.
     * Todos los ganchos del motor miran este puntero antes de hacer nada.
     */
    void *ext;
};

/* ------------------------------------------------------------------ */
/* Ciclo de vida                                                       */
/* ------------------------------------------------------------------ */

/** Crea un simulador nuevo. Devuelve NULL si falta memoria. */
MpSim *mp_sim_new(void);

/** Libera el simulador y toda su memoria. */
void mp_sim_free(MpSim *sim);

/** D666: cambia el tamaño del mundo (múltiplos de 8, entre MP_WORLD_MIN y MP_WORLD_MAX; 120 x 100 es el clásico).
 *  Vacía el mapa y rehace los mapas auxiliares; los módulos (sim->ext) deben limpiarse aparte. 0 = bien. */
int mp_sim_tamano(MpSim *sim, int w, int h);

/** Reinicia el simulador a un estado limpio (como `init()` del original). */
void mp_sim_init(MpSim *sim);

/**
 * Prepara el simulador para una partida nueva o para cargar una ciudad.
 *
 * Reproduce `Micropolis::initWillStuff()` (initialize.cpp:76), que es la
 * ultima parte de la cadena `init() -> simInit() -> initWillStuff()`.
 */
void mp_init_will_stuff(MpSim *sim);

/** Fija la semilla del generador pseudoaleatorio. */
void mp_sim_seed(MpSim *sim, int32_t seed);

/**
 * Avanza la simulacion un frame.
 *
 * Reproduce la estructura de `simFrame()`/`simulate()` del original: el
 * control de velocidad por frames y el ciclo de 16 fases.
 */
void mp_sim_frame(MpSim *sim);

/**
 * Fija la velocidad de simulacion (0 = parado, 3 = maxima).
 *
 * Reproduce `Micropolis::setSpeed()`: se guarda la velocidad pedida y, si la
 * simulacion esta en pausa, la velocidad efectiva queda a 0.
 */
void mp_sim_set_speed(MpSim *sim, int32_t speed);

/** Indica si unas coordenadas de mundo estan dentro del mapa. */
static inline int mp_test_bounds(int32_t x, int32_t y)
{
    return (x >= 0 && x < MP_WORLD_W && y >= 0 && y < MP_WORLD_H);
}

/**
 * Repara una zona (port de `Micropolis::repairZone`).
 *
 * Rehace los tiles de una zona (hospital, iglesia, central...) dejando
 * intactos los que ya son de zona o estan animados.
 */
void mp_repair_zone(MpSim *sim, const MpPosition *pos, uint16_t z_cent,
                    int16_t z_size);

/* ------------------------------------------------------------------ */
/* Acceso al mapa                                                      */
/* ------------------------------------------------------------------ */

/** Devuelve el tile del mapa en coordenadas de mundo. */
static inline MapValue mp_map_get_tile(const MpSim *sim, int32_t x, int32_t y)
{
    if (x < 0 || x >= MP_WORLD_W || y < 0 || y >= MP_WORLD_H) {
        return 0;
    }
    return sim->map[x][y];
}

/** Escribe un tile en el mapa en coordenadas de mundo. */
static inline void mp_map_set_tile(MpSim *sim, int32_t x, int32_t y,
                                   MapValue value)
{
    if (x < 0 || x >= MP_WORLD_W || y < 0 || y >= MP_WORLD_H) {
        return;
    }
    sim->map[x][y] = value;
}

/** Caracteres del tile, sin los bits de estado. */
static inline MapTile mp_tile_char(MapValue value)
{
    return (MapTile)(value & MP_LOMASK);
}

/** Bits de estado del tile. */
static inline uint16_t mp_tile_bits(MapValue value)
{
    return (uint16_t)(value & MP_ALLBITS);
}

/* ------------------------------------------------------------------ */
/* Generacion de pseudoaleatorios (mp_rand.c)                         */
/* ------------------------------------------------------------------ */

uint32_t mp_sim_random(MpSim *sim);
int32_t mp_get_random16(MpSim *sim);
int32_t mp_get_random16_signed(MpSim *sim);
int16_t mp_get_random(MpSim *sim, int16_t range);
int16_t mp_get_e_random(MpSim *sim, int16_t limit);
void mp_seed_random(MpSim *sim, int32_t seed);
void mp_randomly_seed_random(MpSim *sim);

/* ------------------------------------------------------------------ */
/* Hash de estado (para el harness diferencial)                        */
/* ------------------------------------------------------------------ */

/**
 * Calcula un hash FNV-1a de 64 bits sobre el estado observable del motor.
 *
 * Dos motores con el mismo hash tras las mismas operaciones se consideran
 * equivalentes. Es la primitiva que usa `tests/diff_test` para validar el
 * port modulo a modulo contra la referencia en C++.
 */
uint64_t mp_state_hash(const MpSim *sim);

#ifdef __cplusplus
}
#endif

#endif /* MP_SIM_H */
