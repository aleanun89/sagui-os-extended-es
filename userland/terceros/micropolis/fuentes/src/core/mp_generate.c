/* mp_generate.c
 *
 * Micropolis C -- generacion del terreno.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/generate.cpp.
 *
 * PARIDAD
 * -------
 * Este fichero es una traduccion mecanica del C++ original. Se conservan
 * deliberadamente las rarezas del upstream (fall-through, comparaciones
 * "> WOODS", orden de evaluacion de argumentos, etc.). Cada una de ellas
 * lleva un comentario que lo indica.
 *
 * Lo que NO se porta:
 *
 *   `Micropolis::generateSomeCity(int seed)`, porque depende del modulo de
 *   herramientas (doZone/doRoad), que todavia no esta portado. Ver la
 *   marca TODO mas abajo.
 */

#include "mp_generate.h"

/* ------------------------------------------------------------------ */
/* Helpers locales (no existen en la API C actual)                     */
/* ------------------------------------------------------------------ */

/**
 * Rota una direccion en pasos de 45 grados.
 *
 * Equivalente a `rotate45(Direction2 dir, int count = 1)`.
 */
static int32_t mp_rotate45(int32_t dir, int32_t count)
{
    return ((dir - MP_DIR2_NORTH + count) & 7) + MP_DIR2_NORTH;
}

/** Rota una direccion 180 grados (`rotate180`). */
static int32_t mp_rotate180(int32_t dir)
{
    return mp_rotate45(dir, 4);
}

/**
 * TILE_INVALID del original (-1) truncado a MapTile (unsigned short).
 *
 * En el original `TILE_INVALID` es -1 y se pasa a un `MapTile` (16 bits sin
 * signo), de modo que vale 0xFFFF.
 */
#define MP_TILE_INVALID ((MapTile)0xffffu)

/**
 * Lee el tile vecino en una direccion cardinal.
 *
 * Equivalente a `Micropolis::getTileFromMap(pos, dir, defaultTile)`.
 */
static MapTile mp_get_tile_from_map(const MpSim *sim, const MpPosition *pos,
                                    int32_t dir, MapTile default_tile)
{
    switch (dir) {

        case MP_DIR2_NORTH:
            if (pos->pos_y > 0) {
                return (MapTile)(mp_map_get_tile(sim, pos->pos_x,
                                                 pos->pos_y - 1) & MP_LOMASK);
            }
            return default_tile;

        case MP_DIR2_EAST:
            if (pos->pos_x < MP_WORLD_W - 1) {
                return (MapTile)(mp_map_get_tile(sim, pos->pos_x + 1,
                                                 pos->pos_y) & MP_LOMASK);
            }
            return default_tile;

        case MP_DIR2_SOUTH:
            if (pos->pos_y < MP_WORLD_H - 1) {
                return (MapTile)(mp_map_get_tile(sim, pos->pos_x,
                                                 pos->pos_y + 1) & MP_LOMASK);
            }
            return default_tile;

        case MP_DIR2_WEST:
            if (pos->pos_x > 0) {
                return (MapTile)(mp_map_get_tile(sim, pos->pos_x - 1,
                                                 pos->pos_y) & MP_LOMASK);
            }
            return default_tile;

        default:
            return default_tile;
    }
}

/* ------------------------------------------------------------------ */
/* Efectos pendientes (ToolEffects minimo)                             */
/* ------------------------------------------------------------------ */

/** Lee un valor del mapa teniendo en cuenta las modificaciones pendientes. */
static MapValue mp_effects_get_map_value(const MpSim *sim,
                                          const MpTreeEffects *effects,
                                          int32_t x, int32_t y)
{
    if (effects != NULL && effects->valid &&
        effects->x == x && effects->y == y) {
        return effects->value;
    }

    return mp_map_get_tile(sim, x, y);
}

/** Anota una modificacion pendiente. */
static void mp_effects_set_map_value(MpTreeEffects *effects, int32_t x,
                                     int32_t y, MapValue value)
{
    effects->x = x;
    effects->y = y;
    effects->value = value;
    effects->valid = 1;
}

/* ------------------------------------------------------------------ */
/* generate.cpp                                                         */
/* ------------------------------------------------------------------ */

/**
 * Genera un mapa.
 *
 * @param seed Semilla inicial del generador pseudoaleatorio.
 *
 * Port de `Micropolis::generateMap(int seed)`.
 */
void mp_generate_map(MpSim *sim, int32_t seed)
{
    /* `generatedCitySeed = seed;` */
    sim->seed = seed;

    /* `seedRandom(seed);` -- la siembra ocurre DENTRO de la funcion. */
    mp_seed_random(sim, seed);

    /* Construir la tierra. */
    if (sim->terrain_create_island < 0) {
        if (mp_get_random(sim, 100) < 10) { /* probabilidad de crear isla */
            mp_make_island(sim);
            /* Upstream: `return` temprano; se saltan rios, lagos, suavizado
             * y arboles, y el flujo del PRNG es otro. */
            return;
        }
    }

    if (sim->terrain_create_island == 1) {
        mp_make_naked_island(sim);
    } else {
        mp_clear_map(sim);
    }

    /* Trazar un rio. */
    if (sim->terrain_curve_level != 0) {
        int32_t terrain_x_start = 40 + mp_get_random(sim, MP_WORLD_W - 80);
        int32_t terrain_y_start = 33 + mp_get_random(sim, MP_WORLD_H - 67);
        MpPosition terrain_pos;

        terrain_pos.pos_x = terrain_x_start;
        terrain_pos.pos_y = terrain_y_start;

        mp_do_rivers(sim, &terrain_pos);
    }

    /* Poner unos cuantos lagos. */
    if (sim->terrain_lake_level != 0) {
        mp_make_lakes(sim);
    }

    mp_smooth_river(sim);

    /* Y anadir arboles. */
    if (sim->terrain_tree_level != 0) {
        mp_do_trees(sim);
    }
}

/* TODO(port): `Micropolis::generateSomeCity(int seed)` NO se porta todavia.
 * Depende del modulo de herramientas (doZone/doRoad, ToolEffects), que aun
 * no esta portado. Cuando exista, habra que replicar tambien:
 *   cityFileName = ""; scenario = SC_NONE; cityTime = 0; initSimLoad = 2;
 *   doInitialEval = false; initWillStuff(); resetMapState();
 *   resetEditorState(); invalidateMaps(); updateFunds(); doSimInit();
 *   simUpdate(); callback("didGenerateMap", "");
 */

/**
 * Vacia el mundo entero a tiles DIRT.
 *
 * Port de `Micropolis::clearMap()`. El orden de bucles (x exterior, y
 * interior) coincide con el almacenamiento en columnas `map[x][y]`.
 */
void mp_clear_map(MpSim *sim)
{
    int32_t x, y;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            mp_map_set_tile(sim, x, y, MP_DIRT);
        }
    }
}

/**
 * Borra todo lo que no sea madera.
 *
 * Port de `Micropolis::clearUnnatural()`. Upstream compara el valor COMPLETO
 * del tile (caracter + bits) contra WOODS con `>`, no `>=`: un arbol con
 * bits de estado (p. ej. 0x1000 | 21) tambien supera el umbral y se borra.
 */
void mp_clear_unnatural(MpSim *sim)
{
    int32_t x, y;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            if (mp_map_get_tile(sim, x, y) > MP_WOODS) {
                mp_map_set_tile(sim, x, y, MP_DIRT);
            }
        }
    }
}

/**
 * Construye una isla desnuda como mundo, rodeada por 5 tiles de rio.
 *
 * Port de `Micropolis::makeNakedIsland()`.
 */
void mp_make_naked_island(MpSim *sim)
{
    const int32_t terrain_island_radius = MP_ISLAND_RADIUS;
    int32_t x, y;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            if ((x < 5) || (x >= MP_WORLD_W - 5) ||
                (y < 5) || (y >= MP_WORLD_H - 5)) {
                mp_map_set_tile(sim, x, y, MP_RIVER);
            } else {
                mp_map_set_tile(sim, x, y, MP_DIRT);
            }
        }
    }

    for (x = 0; x < MP_WORLD_W - 5; x += 2) {

        int32_t map_y = mp_get_e_random(sim, (int16_t)terrain_island_radius);
        MpPosition pos;

        pos.pos_x = x;
        pos.pos_y = map_y;
        mp_plop_b_river(sim, &pos);

        map_y = (MP_WORLD_H - 10) -
                mp_get_e_random(sim, (int16_t)terrain_island_radius);
        pos.pos_y = map_y;
        mp_plop_b_river(sim, &pos);

        pos.pos_y = 0;
        mp_plop_s_river(sim, &pos);

        pos.pos_y = MP_WORLD_H - 6;
        mp_plop_s_river(sim, &pos);
    }

    for (y = 0; y < MP_WORLD_H - 5; y += 2) {

        int32_t map_x = mp_get_e_random(sim, (int16_t)terrain_island_radius);
        MpPosition pos;

        pos.pos_x = map_x;
        pos.pos_y = y;
        mp_plop_b_river(sim, &pos);

        map_x = (MP_WORLD_W - 10) -
                mp_get_e_random(sim, (int16_t)terrain_island_radius);
        pos.pos_x = map_x;
        mp_plop_b_river(sim, &pos);

        pos.pos_x = 0;
        mp_plop_s_river(sim, &pos);

        pos.pos_x = MP_WORLD_W - 6;
        mp_plop_s_river(sim, &pos);
    }
}

/**
 * Construye un mundo nuevo como isla.
 *
 * Port de `Micropolis::makeIsland()`.
 */
void mp_make_island(MpSim *sim)
{
    mp_make_naked_island(sim);
    mp_smooth_river(sim);
    mp_do_trees(sim);
}

/**
 * Crea varios lagos, segun `terrain_lake_level`.
 *
 * Port de `Micropolis::makeLakes()`.
 */
void mp_make_lakes(MpSim *sim)
{
    int16_t num_lakes;

    if (sim->terrain_lake_level < 0) {
        num_lakes = mp_get_random(sim, 10);
    } else {
        num_lakes = (int16_t)(sim->terrain_lake_level / 2);
    }

    /* D666: en un mundo que no es el clasico, la cantidad va en proporcion a su superficie (en el clasico no cambia:
     * paridad bit a bit). */
    if (MP_WORLD_W != MP_WORLD_CLASICO_W || MP_WORLD_H != MP_WORLD_CLASICO_H) {
        num_lakes = (int16_t)((int32_t)num_lakes * MP_WORLD_W * MP_WORLD_H / (MP_WORLD_CLASICO_W * MP_WORLD_CLASICO_H));
    }

    while (num_lakes > 0) {
        int32_t x = mp_get_random(sim, MP_WORLD_W - 21) + 10;
        int32_t y = mp_get_random(sim, MP_WORLD_H - 20) + 10;
        MpPosition pos;

        pos.pos_x = x;
        pos.pos_y = y;

        mp_make_single_lake(sim, &pos);

        num_lakes--;
    }
}

/**
 * Crea un lago aleatorio en `pos`.
 *
 * Port de `Micropolis::makeSingleLake(const Position &pos)`.
 *
 * Upstream escribe `Position plopPos(pos, getRandom(12) - 6,
 * getRandom(12) - 6);`. El orden de evaluacion de los argumentos no esta
 * definido por el lenguaje, pero GCC (y por tanto la referencia compilada
 * con -m32) los evalua de derecha a izquierda: el PRIMER sorteo del PRNG
 * corresponde a `dy` y el segundo a `dx`. Se reproduce en ese orden.
 */
void mp_make_single_lake(MpSim *sim, const MpPosition *pos)
{
    int32_t num_plops = mp_get_random(sim, 12) + 2;

    while (num_plops > 0) {
        int32_t dy = mp_get_random(sim, 12) - 6; /* primer sorteo */
        int32_t dx = mp_get_random(sim, 12) - 6; /* segundo sorteo */
        MpPosition plop_pos;

        plop_pos.pos_x = pos->pos_x + dx;
        plop_pos.pos_y = pos->pos_y + dy;

        if (mp_get_random(sim, 4)) {
            mp_plop_s_river(sim, &plop_pos);
        } else {
            mp_plop_b_river(sim, &plop_pos);
        }

        num_plops--;
    }
}

/**
 * Siembra un monton de arboles cerca de (xloc, yloc).
 *
 * Port de `Micropolis::treeSplash(short xloc, short yloc)`.
 *
 * Upstream: la cantidad de arboles depende de `terrain_tree_level`, pero
 * solo cuando es NEGATIVO; con `terrain_tree_level == 0` tambien se siembran
 * arboles (bug documentado del original, se conserva).
 *
 * Nota: `Position::move()` repara en silencio la posicion cuando el
 * movimiento no es posible, de modo que `testBounds()` siempre es cierto
 * despues de `move()`: la comprobacion `if (!treePos.testBounds()) return;`
 * es codigo muerto en el original. Se conserva tal cual.
 */
void mp_tree_splash(MpSim *sim, int16_t xloc, int16_t yloc)
{
    int16_t num_trees;
    MpPosition tree_pos;

    if (sim->terrain_tree_level < 0) {
        num_trees = (int16_t)(mp_get_random(sim, 150) + 50);
    } else {
        num_trees = (int16_t)(mp_get_random(
                                  sim,
                                  (int16_t)(100 + (sim->terrain_tree_level * 2))) +
                              50);
    }

    tree_pos.pos_x = xloc;
    tree_pos.pos_y = yloc;

    while (num_trees > 0) {
        int32_t dir = MP_DIR2_NORTH + mp_get_random(sim, 7);

        mp_position_move(&tree_pos, dir);

        if (!mp_position_on_map(&tree_pos)) {
            return;
        }

        if ((mp_map_get_tile(sim, tree_pos.pos_x, tree_pos.pos_y) & MP_LOMASK) ==
            MP_DIRT) {
            mp_map_set_tile(sim, tree_pos.pos_x, tree_pos.pos_y,
                            (MapValue)(MP_WOODS | MP_BLBNBIT));
        }

        num_trees--;
    }
}

/**
 * Siembra arboles por todo el mundo.
 *
 * Port de `Micropolis::doTrees()`.
 */
void mp_do_trees(MpSim *sim)
{
    int16_t amount, x, xloc, yloc;

    if (sim->terrain_tree_level < 0) {
        amount = (int16_t)(mp_get_random(sim, 100) + 50);
    } else {
        amount = (int16_t)(sim->terrain_tree_level + 3);
    }

    /* D666: en un mundo que no es el clasico, la cantidad va en proporcion a su superficie (en el clasico no cambia:
     * paridad bit a bit). */
    if (MP_WORLD_W != MP_WORLD_CLASICO_W || MP_WORLD_H != MP_WORLD_CLASICO_H) {
        amount = (int16_t)((int32_t)amount * MP_WORLD_W * MP_WORLD_H / (MP_WORLD_CLASICO_W * MP_WORLD_CLASICO_H));
    }

    for (x = 0; x < amount; x++) {
        xloc = mp_get_random(sim, MP_WORLD_W - 1);
        yloc = mp_get_random(sim, MP_WORLD_H - 1);
        mp_tree_splash(sim, xloc, yloc);
    }

    mp_smooth_trees(sim);
    mp_smooth_trees(sim);
}

/**
 * Suaviza el cauce de los rios.
 *
 * Port de `Micropolis::smoothRiver()`.
 *
 * Upstream: la tabla REdTab guarda valores con BULLBIT puesto; el `getRandom(1)`
 * que sigue solo puede devolver 0 o 1 y, cuando devuelve 1, el valor se
 * incrementa en 1. Se conserva exactamente.
 */
void mp_smooth_river(MpSim *sim)
{
    static const int16_t dx[4] = { -1,  0,  1,  0 };
    static const int16_t dy[4] = {  0,  1,  0, -1 };
    static const int16_t red_tab[16] = {
        13 | MP_BULLBIT,   13 | MP_BULLBIT,     17 | MP_BULLBIT,     15 | MP_BULLBIT,
        5 | MP_BULLBIT,    2,                19 | MP_BULLBIT,     17 | MP_BULLBIT,
        9 | MP_BULLBIT,    11 | MP_BULLBIT,     2,                13 | MP_BULLBIT,
        7 | MP_BULLBIT,    9 | MP_BULLBIT,      5 | MP_BULLBIT,      2
    };

    int32_t bit_index, z, x_temp, y_temp;
    int16_t temp, x, y;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {

            if (mp_map_get_tile(sim, x, y) == MP_REDGE) {
                bit_index = 0;

                for (z = 0; z < 4; z++) {
                    bit_index = bit_index << 1;
                    x_temp = x + dx[z];
                    y_temp = y + dy[z];
                    if (mp_test_bounds(x_temp, y_temp) &&
                        ((mp_map_get_tile(sim, x_temp, y_temp) & MP_LOMASK) != MP_DIRT) &&
                        (((mp_map_get_tile(sim, x_temp, y_temp) & MP_LOMASK) < MP_WOODS_LOW) ||
                         ((mp_map_get_tile(sim, x_temp, y_temp) & MP_LOMASK) > MP_WOODS_HIGH))) {
                        bit_index++;
                    }
                }

                temp = red_tab[bit_index & 15];

                if ((temp != MP_RIVER) &&
                    mp_get_random(sim, 1)) {
                    temp++;
                }

                mp_map_set_tile(sim, x, y, (MapValue)temp);
            }
        }
    }
}

/**
 * Indica si un valor de mapa es un arbol.
 *
 * Port de `Micropolis::isTree(MapValue cell)`.
 */
int mp_is_tree(MapValue cell)
{
    if ((cell & MP_LOMASK) >= MP_WOODS_LOW && (cell & MP_LOMASK) <= MP_WOODS_HIGH) {
        return 1;
    }

    return 0;
}

/**
 * Suaviza los arboles de todo el mapa.
 *
 * Port de `Micropolis::smoothTrees()`.
 */
void mp_smooth_trees(MpSim *sim)
{
    int32_t x, y;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            if (mp_is_tree(mp_map_get_tile(sim, x, y))) {
                mp_smooth_trees_at(sim, x, y, 0);
            }
        }
    }
}

/**
 * Suaviza los arboles en una posicion, dejando la escritura pendiente.
 *
 * Port de `Micropolis::smoothTreesAt(int x, int y, bool preserve,
 * ToolEffects *effects)`.
 *
 * El `ToolEffects` original acumula las escrituras y las aplica al final
 * con `modifyWorld()`. Aqui la modificacion queda en `effects`; el coste
 * acumulado es 0, por lo que los efectos economicos de `modifyWorld()`
 * (`spend(0)` / `updateFunds()`) no alteran nada y no se portan.
 */
void mp_smooth_trees_at_ex(MpSim *sim, int32_t x, int32_t y, int preserve,
                           MpTreeEffects *effects)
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

    if (!mp_is_tree(mp_effects_get_map_value(sim, effects, x, y))) {
        return;
    }

    for (z = 0; z < 4; z++) {
        bit_index = bit_index << 1;
        int32_t x_temp = x + dx[z];
        int32_t y_temp = y + dy[z];
        if (mp_test_bounds(x_temp, y_temp) &&
            mp_is_tree(mp_effects_get_map_value(sim, effects, x_temp, y_temp))) {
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
        mp_effects_set_map_value(effects, x, y, (MapValue)(temp | MP_BLBNBIT));
    } else {
        if (!preserve) {
            mp_effects_set_map_value(effects, x, y, (MapValue)temp);
        }
    }
}

/**
 * Suaviza los arboles en una posicion y aplica el cambio al mapa.
 *
 * Port de `Micropolis::smoothTreesAt(int x, int y, bool preserve)`, que crea
 * un `ToolEffects`, delega en la variante de 4 argumentos y llama despues a
 * `modifyWorld()` (que aplica las modificaciones al mundo).
 */
void mp_smooth_trees_at(MpSim *sim, int32_t x, int32_t y, int preserve)
{
    MpTreeEffects effects;

    effects.x = 0;
    effects.y = 0;
    effects.value = 0;
    effects.valid = 0;

    mp_smooth_trees_at_ex(sim, x, y, preserve, &effects);

    if (effects.valid) {
        mp_map_set_tile(sim, effects.x, effects.y, effects.value);
    }
}

/**
 * Construye los rios.
 *
 * Port de `Micropolis::doRivers(const Position &terrainPos)`.
 */
void mp_do_rivers(MpSim *sim, const MpPosition *terrain_pos)
{
    int32_t river_dir;   /* direccion global del rio */
    int32_t terrain_dir; /* direccion local del rio */

    river_dir = MP_DIR2_NORTH + (mp_get_random(sim, 3) * 2);
    mp_do_b_river(sim, terrain_pos, river_dir, river_dir);

    river_dir = mp_rotate180(river_dir);
    terrain_dir = mp_do_b_river(sim, terrain_pos, river_dir, river_dir);

    river_dir = MP_DIR2_NORTH + (mp_get_random(sim, 3) * 2);
    mp_do_s_river(sim, terrain_pos, river_dir, terrain_dir);
}

/**
 * Traza un rio grande.
 *
 * Port de `Micropolis::doBRiver(const Position &riverPos, Direction2 riverDir,
 * Direction2 terrainDir)`.
 *
 * @return Ultima direccion local del terreno usada.
 */
int32_t mp_do_b_river(MpSim *sim, const MpPosition *river_pos, int32_t river_dir,
                      int32_t terrain_dir)
{
    int32_t rate1, rate2;
    MpPosition pos;

    if (sim->terrain_curve_level < 0) {
        rate1 = 100;
        rate2 = 200;
    } else {
        rate1 = sim->terrain_curve_level + 10;
        rate2 = sim->terrain_curve_level + 100;
    }

    pos.pos_x = river_pos->pos_x;
    pos.pos_y = river_pos->pos_y;

    while (mp_test_bounds(pos.pos_x + 4, pos.pos_y + 4)) {
        mp_plop_b_river(sim, &pos);
        if (mp_get_random(sim, (int16_t)rate1) < 10) {
            terrain_dir = river_dir;
        } else {
            if (mp_get_random(sim, (int16_t)rate2) > 90) {
                terrain_dir = mp_rotate45(terrain_dir, 1);
            }
            if (mp_get_random(sim, (int16_t)rate2) > 90) {
                terrain_dir = mp_rotate45(terrain_dir, 7);
            }
        }
        mp_position_move(&pos, terrain_dir);
    }

    return terrain_dir;
}

/**
 * Traza un rio pequeño.
 *
 * Port de `Micropolis::doSRiver(const Position &riverPos, Direction2 riverDir,
 * Direction2 terrainDir)`.
 *
 * @return Ultima direccion local del terreno usada.
 */
int32_t mp_do_s_river(MpSim *sim, const MpPosition *river_pos, int32_t river_dir,
                      int32_t terrain_dir)
{
    int32_t rate1, rate2;
    MpPosition pos;

    if (sim->terrain_curve_level < 0) {
        rate1 = 100;
        rate2 = 200;
    } else {
        rate1 = sim->terrain_curve_level + 10;
        rate2 = sim->terrain_curve_level + 100;
    }

    pos.pos_x = river_pos->pos_x;
    pos.pos_y = river_pos->pos_y;

    while (mp_test_bounds(pos.pos_x + 3, pos.pos_y + 3)) {
        mp_plop_s_river(sim, &pos);
        if (mp_get_random(sim, (int16_t)rate1) < 10) {
            terrain_dir = river_dir;
        } else {
            if (mp_get_random(sim, (int16_t)rate2) > 90) {
                terrain_dir = mp_rotate45(terrain_dir, 1);
            }
            if (mp_get_random(sim, (int16_t)rate2) > 90) {
                terrain_dir = mp_rotate45(terrain_dir, 7);
            }
        }
        mp_position_move(&pos, terrain_dir);
    }

    return terrain_dir;
}

/**
 * Pone `m_char` en el mapa en (x_loc, y_loc) si es posible.
 *
 * Port de `Micropolis::putOnMap(MapValue mChar, short xLoc, short yLoc)`.
 */
void mp_put_on_map(MpSim *sim, MapValue m_char, int16_t x_loc, int16_t y_loc)
{
    MapValue temp;

    if (m_char == 0) {
        return;
    }

    if (!mp_test_bounds(x_loc, y_loc)) {
        return;
    }

    temp = mp_map_get_tile(sim, x_loc, y_loc);

    if (temp != MP_DIRT) {
        temp = (MapValue)(temp & MP_LOMASK);
        if (temp == MP_RIVER) {
            if (m_char != MP_CHANNEL) {
                return;
            }
        }
        if (temp == MP_CHANNEL) {
            return;
        }
    }
    mp_map_set_tile(sim, x_loc, y_loc, m_char);
}

/**
 * Pone una forma de rio grande, en rombo.
 *
 * Port de `Micropolis::plopBRiver(const Position &pos)`.
 *
 * Upstream escribe `BRMatrix[y][x]` en (posX + x, posY + y): la matriz se
 * recorre por filas pero se escribe por columnas. Se conserva tal cual.
 */
void mp_plop_b_river(MpSim *sim, const MpPosition *pos)
{
    static const MapValue br_matrix[9][9] = {
        {     0,       0,       0,   MP_REDGE,   MP_REDGE,   MP_REDGE,       0,       0,       0 },
        {     0,       0,   MP_REDGE,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_REDGE,       0,       0 },
        {     0,   MP_REDGE,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_REDGE,       0 },
        { MP_REDGE,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_REDGE },
        { MP_REDGE,   MP_RIVER,   MP_RIVER,   MP_RIVER, MP_CHANNEL,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_REDGE },
        { MP_REDGE,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_REDGE },
        {     0,   MP_REDGE,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_REDGE,       0 },
        {     0,       0,   MP_REDGE,   MP_RIVER,   MP_RIVER,   MP_RIVER,   MP_REDGE,       0,       0 },
        {     0,       0,       0,   MP_REDGE,   MP_REDGE,   MP_REDGE,       0,       0,       0 }
    };

    int32_t x, y;

    for (x = 0; x < 9; x++) {
        for (y = 0; y < 9; y++) {
            mp_put_on_map(sim, br_matrix[y][x],
                          (int16_t)(pos->pos_x + x), (int16_t)(pos->pos_y + y));
        }
    }
}

/**
 * Pone una forma de rio pequeña, en rombo.
 *
 * Port de `Micropolis::plopSRiver(const Position &pos)`.
 */
void mp_plop_s_river(MpSim *sim, const MpPosition *pos)
{
    static const MapValue sr_matrix[6][6] = {
        {     0,     0, MP_REDGE, MP_REDGE,     0,     0 },
        {     0, MP_REDGE, MP_RIVER, MP_RIVER, MP_REDGE,     0 },
        { MP_REDGE, MP_RIVER, MP_RIVER, MP_RIVER, MP_RIVER, MP_REDGE },
        { MP_REDGE, MP_RIVER, MP_RIVER, MP_RIVER, MP_RIVER, MP_REDGE },
        {     0, MP_REDGE, MP_RIVER, MP_RIVER, MP_REDGE,     0 },
        {     0,     0, MP_REDGE, MP_REDGE,     0,     0 }
    };

    int32_t x, y;

    for (x = 0; x < 6; x++) {
        for (y = 0; y < 6; y++) {
            mp_put_on_map(sim, sr_matrix[y][x],
                          (int16_t)(pos->pos_x + x), (int16_t)(pos->pos_y + y));
        }
    }
}

/**
 * Suaviza el agua.
 *
 * Port de `Micropolis::smoothWater()`.
 *
 * Upstream: el valor por defecto de `getTileFromMap` es WATER_LOW (2) en las
 * dos primeras pasadas, de modo que un vecino fuera del mapa cuenta como
 * agua; en la tercera pasada el defecto es TILE_INVALID (0xFFFF tras el
 * truncado a MapTile), que no es ni RIVER ni CHANNEL. Se conserva.
 */
void mp_smooth_water(MpSim *sim)
{
    int32_t x, y;
    MapTile tile;
    int32_t dir;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {

            tile = (MapTile)(mp_map_get_tile(sim, x, y) & MP_LOMASK);

            /* Si (x, y) es agua: */
            if (tile >= MP_WATER_LOW && tile <= MP_WATER_HIGH) {

                MpPosition pos;

                pos.pos_x = x;
                pos.pos_y = y;

                for (dir = MP_DIR2_BEGIN; dir < MP_DIR2_END;
                     dir = mp_increment90(dir)) {

                    /* Si el vecino se sale del mapa, la condicion falla. */
                    tile = mp_get_tile_from_map(sim, &pos, dir, MP_WATER_LOW);

                    /* Si el objeto mas cercano no es agua: */
                    if (tile < MP_WATER_LOW || tile > MP_WATER_HIGH) {
                        mp_map_set_tile(sim, x, y, MP_REDGE); /* borde del rio */
                        break; /* sigue con el siguiente tile */
                    }
                }
            }
        }
    }

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {

            tile = (MapTile)(mp_map_get_tile(sim, x, y) & MP_LOMASK);

            /* Si es agua que no es un canal: */
            if (tile != MP_CHANNEL && tile >= MP_WATER_LOW &&
                tile <= MP_WATER_HIGH) {

                int make_river = 1; /* convierte (x, y) en rio */
                MpPosition pos;

                pos.pos_x = x;
                pos.pos_y = y;

                for (dir = MP_DIR2_BEGIN; dir < MP_DIR2_END;
                     dir = mp_increment90(dir)) {

                    tile = mp_get_tile_from_map(sim, &pos, dir, MP_WATER_LOW);

                    if (tile < MP_WATER_LOW || tile > MP_WATER_HIGH) {
                        make_river = 0;
                        break;
                    }
                }

                if (make_river) {
                    mp_map_set_tile(sim, x, y, MP_RIVER); /* lo hace un rio */
                }
            }
        }
    }

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {

            tile = (MapTile)(mp_map_get_tile(sim, x, y) & MP_LOMASK);

            /* Si es bosque: */
            if (tile >= MP_WOODS_LOW && tile <= MP_WOODS_HIGH) {

                MpPosition pos;

                pos.pos_x = x;
                pos.pos_y = y;

                for (dir = MP_DIR2_BEGIN; dir < MP_DIR2_END;
                     dir = mp_increment90(dir)) {

                    tile = mp_get_tile_from_map(sim, &pos, dir,
                                                MP_TILE_INVALID);

                    if (tile == MP_RIVER || tile == MP_CHANNEL) {
                        mp_map_set_tile(sim, x, y, MP_REDGE); /* borde del agua */
                        break;
                    }
                }
            }
        }
    }
}
