/* mp_simulate.c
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
 * Traduccion mecanica del C++ original. Se conservan deliberadamente las
 * rarezas del upstream, cada una con su numero de linea:
 *
 *   1. BUG DE `setValves()` (simulate.cpp:644). El recorte de la tercera
 *      razon es
 *
 *          resRatio = min(resRatio, resRatioMax);   // 642
 *          comRatio = min(comRatio, comRatioMax);   // 643
 *          resRatio = min(indRatio, indRatioMax);   // 644  <-- BUG
 *
 *      de modo que `resRatio` recibe el recorte de `indRatio` y `indRatio`
 *      NO se recorta nunca. El port replica el BUG: si se "arregla", el port
 *      deja de ser bit-exacto con el original.
 *
 *   2. `setValves()` escribe en `miscHist` los indices 1..7 y 10..17 (NO el 8
 *      ni el 9), con `miscHist[1] = (short)externalMarket` (truncado a 16
 *      bits) y `miscHist[16] = (short)cityClass`.
 *
 *   3. `setValves()` hace `totalPopLast = totalPop` ANTES de recalcular, y
 *      `totalPop = (short)(normalizedResPop + comPop + indPop)` (truncado a
 *      16 bits).
 *
 *   4. `setValves()` usa dos tablas estaticas: `taxTable[21]` y
 *      `extMarketParamTable[3] = {1.2f, 1.1f, 0.98f}`. El indice
 *      `z = min((short)(cityTax + gameLevel), taxMax)` puede salirse del array
 *      si `cityTax + gameLevel` desborda a negativo: el upstream lo permite
 *      (lectura fuera de limites). Aqui el indice se acota y se documenta.
 *
 *   5. Los rangos de las valvulas NO son todos 2000: `RES_VALVE_RANGE` = 2000,
 *      `COM_VALVE_RANGE` = 1500 e `IND_VALVE_RANGE` = 1500
 *      (micropolis.h:259-261).
 *
 *   6. `collectTax()` (simulate.cpp:838) mezcla `Quad` y `float`: el producto
 *      `((totalPop * landValueAverage) / 120) * cityTax` es aritmetica
 *      ENTERA de 32 bits y solo la multiplicacion final por
 *      `FLevels[gameLevel]` es en coma flotante, con truncado al convertir a
 *      entero. El orden de las operaciones importa.
 *
 *   7. `clearCensus()` (simulate.cpp:674) limpia `fireStationMap` y
 *      `policeStationMap`, pero NO sus mapas de efecto: los dos `clear()`
 *      estan comentados en el upstream ("Added in rev293"). Ademas pone
 *      `powerStackPointer = 0` con el comentario "Reset before Mapscan".
 *      OJO: `totalPop` y `totalZonePop` NO se ponen a cero.
 *
 *   8. `take10Census()` (simulate.cpp:712) desplaza los historiales con
 *      `for (x = 118; x >= 0; x--)` y calcula `resHist10Max`/`comHist10Max`/
 *      `indHist10Max` DURANTE el desplazamiento (antes de desplazar).
 *      `take120Census()` usa `for (x = 238; x >= 120; x--)`. Los historiales
 *      tienen 480 entradas, pero `initSimMemory()` solo limpia las 240
 *      primeras.
 *
 *   9. `take10Census()`: `crimeRamp += (crimeAverage - crimeRamp) / 4` es
 *      division ENTERA, `crimeHist[0] = min(crimeRamp, (short)255)` y
 *      `x = (cashFlow / 20) + 128` con `moneyHist[0] = clamp(x, 0, 255)`.
 *
 *  10. `initSimMemory()` (simulate.cpp:389) llama a `setCommonInits()`, pone
 *      los historiales a cero EXCEPTO `moneyHist[x] = 128`, y al final
 *      `powerStackPointer = 0; doPowerScan(); newPower = true;
 *      initSimLoad = 0;`. Tambien `externalMarket = 6.0` y
 *      `disasterEvent = SC_NONE; scoreType = SC_NONE;`.
 *
 *  11. `simLoadInit()` (simulate.cpp:426) tiene dos tablas de 9 entradas
 *      (`disasterWaitTable`, `scoreWaitTable`) indexadas por escenario, y hace
 *      `externalMarket = (float)miscHist[1]` (truncado a 16 bits, luego a
 *      float).
 *
 *  12. `decRateOfGrowthMap()` usa `clamp(z, (short)-200, (short)200)` sobre
 *      valores `short`: el truncamento a 16 bits importa.
 *
 *  13. `updateFundEffects()` (simulate.cpp:894) calcula
 *      `roadEffect = (short)((float)roadEffect * (float)roadSpend /
 *      (float)roadFund)` (float) y solo si el fondo es > 0. Al final
 *      `mustDrawBudget = 1;`.
 *
 * TIPOS
 * -----
 *   `short`   -> int16_t
 *   `int`     -> int32_t
 *   `bool`    -> int
 *   `Quad`    -> int32_t
 *   `MapValue`-> uint16_t
 *
 * COMA FLOTANTE
 * -------------
 * La referencia C++ se compila con `-msse2 -mfpmath=sse` (ver Makefile.ref)
 * para que `float` se evalue en precision simple, igual que en el port. Por
 * eso aqui se usa `float` exactamente donde el original usa `float`, y los
 * literalesdbl se escriben con sufijo `f` para que la conversion a `float`
 * sea la misma que en el original.
 */

#include "mp_simulate.h"

#include "mp_budget.h"
#include "mp_disaster.h"
#include "mp_evaluate.h"
#include "mp_message.h"
#include "mp_power.h"
#include "mp_scan.h"
#include "mp_sprite.h"
#include "mp_traffic.h"
#include "mp_zone.h"
#include "mp_ext.h"

/* ------------------------------------------------------------------ */
/* Constantes locales                                                  */
/* ------------------------------------------------------------------ */

/**
 * Numero de muestras que limpia `initSimMemory()` (simulate.cpp:393).
 *
 * Los historiales tienen 480 entradas (`HISTORY_LENGTH`), pero el upstream
 * solo pone a cero las 240 primeras.
 */
#define MP_HISTORY_SAMPLES 240

/**
 * Indice maximo de la tabla de impuestos (`taxTable`, simulate.cpp:549).
 */
#define MP_TAX_TABLE_SIZE 21

/**
 * Indice maximo del impuesto (`taxMax`, simulate.cpp:568).
 */
#define MP_TAX_MAX 20

/* ------------------------------------------------------------------ */
/* Ayudantes                                                            */
/* ------------------------------------------------------------------ */

/**
 * Limita un `float` al rango [lo, hi] (equivalente de `clamp` con `float`).
 *
 * @param value Valor a limitar.
 * @param lo    Limite inferior (inclusivo).
 * @param hi    Limite superior (inclusivo).
 * @return El valor limitado.
 */
static float mp_simulate_clamp_float(float value, float lo, float hi)
{
    if (value < lo) {
        return lo;
    }
    if (value > hi) {
        return hi;
    }
    return value;
}

/**
 * Multiplicacion de 32 bits con desbordamiento definido.
 *
 * El original calcula estos productos en `Quad` (que son 32 bits con -m32),
 * asi que el producto desborda y da la vuelta. En C la multiplicacion con
 * signo desbordada es comportamiento indefinido, de modo que aqui se hace
 * en `uint32_t` (mismos 32 bits) y se reinterpreta el resultado.
 *
 * @param a Primer operando.
 * @param b Segundo operando.
 * @return El producto de 32 bits, con el mismo patron de bits que el
 *         original.
 */
static int32_t mp_simulate_mul32(int32_t a, int32_t b)
{
    return (int32_t)((uint32_t)a * (uint32_t)b);
}

/* ------------------------------------------------------------------ */
/* Red electrica y mapas                                                */
/* ------------------------------------------------------------------ */

/**
 * Copia el mapa de la red electrica al bit `PWRBIT` de todas las zonas.
 *
 * Port de `Micropolis::doNilPower()` (simulate.cpp:311).
 */
void mp_do_nil_power(MpSim *sim)
{
    int32_t x;
    int32_t y;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {

            MapValue z = sim->map[x][y];

            if (z & MP_ZONEBIT) {
                MpPosition pos;

                pos.pos_x = x;
                pos.pos_y = y;

                mp_set_zone_power(sim, &pos);
            }
        }
    }
}

/**
 * Decaece el mapa de densidad de trafico.
 *
 * Port de `Micropolis::decTrafficMap()` (simulate.cpp:327).
 *
 * OJO: el mapa de trafico tiene BLOQUE 2, asi que el recorrido es en
 * COORDENADAS DE MUNDO (`worldGet`/`worldSet`), dando un salto de 2 en 2.
 */
void mp_dec_traffic_map(MpSim *sim)
{
    int32_t x;
    int32_t y;
    int32_t block = sim->traffic_density_map.block;

    for (x = 0; x < MP_WORLD_W; x += block) {
        for (y = 0; y < MP_WORLD_H; y += block) {

            int16_t z = mp_map_world_get(&sim->traffic_density_map, x, y);

            if (z == 0) {
                continue;
            }

            if (z <= 24) {
                mp_map_world_set(&sim->traffic_density_map, x, y, 0);
                continue;
            }

            if (z > 200) {
                mp_map_world_set(&sim->traffic_density_map, x, y,
                                 (int16_t)(z - 34));
            } else {
                mp_map_world_set(&sim->traffic_density_map, x, y,
                                 (int16_t)(z - 24));
            }
        }
    }
}

/**
 * Decaece el mapa de velocidad de crecimiento.
 *
 * Port de `Micropolis::decRateOfGrowthMap()` (simulate.cpp:359).
 *
 * OJO: el mapa de crecimiento tiene BLOQUE 8, asi que el recorrido es en
 * COORDENADAS DE BLOQUE (`get`/`set`), no de mundo.
 */
void mp_dec_rate_of_growth_map(MpSim *sim)
{
    int32_t x;
    int32_t y;

    for (x = 0; x < sim->rate_of_growth_map.w; x++) {
        for (y = 0; y < sim->rate_of_growth_map.h; y++) {

            int16_t z = mp_map_get(&sim->rate_of_growth_map, x, y);

            if (z == 0) {
                continue;
            }

            if (z > 0) {
                z--;
                z = (int16_t)mp_clamp32(z, -200, 200);
                mp_map_set(&sim->rate_of_growth_map, x, y, z);
                continue;
            }

            if (z < 0) {
                z++;
                z = (int16_t)mp_clamp32(z, -200, 200);
                mp_map_set(&sim->rate_of_growth_map, x, y, z);
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Inicializacion                                                       */
/* ------------------------------------------------------------------ */

/**
 * Inicializaciones comunes a `initSimMemory()` y `simLoadInit()`.
 *
 * Port de `Micropolis::setCommonInits()` (simulate.cpp:534).
 */
void mp_set_common_inits(MpSim *sim)
{
    mp_eval_init(sim);

    sim->road_effect = MP_MAX_ROAD_EFFECT;
    sim->police_effect = MP_MAX_POLICE_STATION_EFFECT;
    sim->fire_effect = MP_MAX_FIRE_STATION_EFFECT;
    sim->tax_flag = 0;
    sim->tax_fund = 0;
}

/**
 * Inicializa la memoria de la simulacion (ciudad nueva).
 *
 * Port de `Micropolis::initSimMemory()` (simulate.cpp:389).
 */
void mp_init_sim_memory(MpSim *sim)
{
    int32_t x;

    mp_set_common_inits(sim);

    /* QUIRK (simulate.cpp:393): solo se limpian las 240 primeras muestras de
     * los historiales (que tienen 480), y `moneyHist` se llena con 128. */
    for (x = 0; x < MP_HISTORY_SAMPLES; x++) {
        sim->res_hist[x] = 0;
        sim->com_hist[x] = 0;
        sim->ind_hist[x] = 0;
        sim->money_hist[x] = 128;
        sim->crime_hist[x] = 0;
        sim->pollution_hist[x] = 0;
    }

    sim->crime_ramp = 0;
    sim->pollution_ramp = 0;
    sim->total_pop = 0;
    sim->res_valve = 0;
    sim->com_valve = 0;
    sim->ind_valve = 0;
    sim->res_cap = 0; /* No bloquear el crecimiento residencial. */
    sim->com_cap = 0; /* No bloquear el crecimiento comercial. */
    sim->ind_cap = 0; /* No bloquear el crecimiento industrial. */

    sim->external_market = 6.0f;
    sim->disaster_event = MP_SC_NONE;
    sim->score_type = MP_SC_NONE;

    /* Esto limpia la memoria de potencia. */
    sim->power_stack_pointer = 0;
    mp_do_power_scan(sim);
    sim->new_power = 1; /* post rel */

    sim->init_sim_load = 0;
}

/**
 * Restaura el estado de la simulacion desde el historial auxiliar.
 *
 * Port de `Micropolis::simLoadInit()` (simulate.cpp:426).
 */
void mp_sim_load_init(MpSim *sim)
{
    /* Tabla de espera de cada desastre. */
    static const int16_t disaster_wait_table[MP_SC_COUNT] = {
        0,          /* Sin escenario (juego libre). */
        2,          /* Dullsville (aburrimiento). */
        10,         /* San Francisco (terremoto). */
        4 * 10,     /* Hamburgo (bombardeo). */
        20,         /* Berna (trafico). */
        3,          /* Tokio (monstruo). */
        5,          /* Detroit (delito). */
        5,          /* Boston (fusion nuclear). */
        2 * 48      /* Rio (inundacion). */
    };

    /* Espera antes de calcular la puntuacion de cada escenario. */
    static const int16_t score_wait_table[MP_SC_COUNT] = {
        0,          /* Sin escenario (juego libre). */
        30 * 48,    /* Dullsville (aburrimiento). */
        5 * 48,     /* San Francisco (terremoto). */
        5 * 48,     /* Hamburgo (bombardeo). */
        10 * 48,    /* Berna (trafico). */
        5 * 48,     /* Tokio (monstruo). */
        10 * 48,    /* Detroit (delito). */
        5 * 48,     /* Boston (fusion nuclear). */
        10 * 48     /* Rio (inundacion). */
    };

    sim->external_market = (float)sim->misc_hist[1];
    sim->res_pop = sim->misc_hist[2];
    sim->com_pop = sim->misc_hist[3];
    sim->ind_pop = sim->misc_hist[4];
    sim->res_valve = sim->misc_hist[5];
    sim->com_valve = sim->misc_hist[6];
    sim->ind_valve = sim->misc_hist[7];
    sim->crime_ramp = sim->misc_hist[10];
    sim->pollution_ramp = sim->misc_hist[11];
    sim->land_value_average = sim->misc_hist[12];
    sim->crime_average = sim->misc_hist[13];
    sim->pollution_average = sim->misc_hist[14];
    sim->game_level = (int32_t)sim->misc_hist[15];

    if (sim->city_time < 0) {
        sim->city_time = 0;
    }

    if (!sim->external_market) {
        sim->external_market = 4.0f;
    }

    /* Fija el nivel de juego. */
    if (sim->game_level > MP_LEVEL_HARD || sim->game_level < MP_LEVEL_EASY) {
        sim->game_level = MP_LEVEL_EASY;
    }

    /* Upstream: `setGameLevel(gameLevel)` (utilities.cpp:227) solo guarda el
     * nivel y avisa a la interfaz (`updateGameLevel()`), que en el port no
     * hace nada observable. El nivel ya esta acotado arriba. */

    mp_set_common_inits(sim);

    /* Carga la clase de ciudad. */
    sim->city_class = (int16_t)sim->misc_hist[16];
    if (sim->city_class > MP_CC_MEGALOPOLIS || sim->city_class < MP_CC_VILLAGE) {
        sim->city_class = MP_CC_VILLAGE;
    }

    sim->city_score = sim->misc_hist[17];
    if (sim->city_score > 999 || sim->city_score < 1) {
        sim->city_score = 500;
    }

    sim->res_cap = 0;
    sim->com_cap = 0;
    sim->ind_cap = 0;

    sim->city_tax_average = (int16_t)((sim->city_time % 48) * 7); /* post */

    /* Fija el mapa de la red electrica. */
    mp_map_fill(&sim->power_grid_map, 1);

    mp_do_nil_power(sim);

    if (sim->scenario >= MP_SC_COUNT) {
        sim->scenario = MP_SC_NONE;
    }

    if (sim->scenario != MP_SC_NONE) {

        sim->disaster_event = sim->scenario;
        sim->disaster_wait = disaster_wait_table[sim->disaster_event];
        sim->score_type = sim->disaster_event;
        sim->score_wait = score_wait_table[sim->disaster_event];

    } else {

        sim->disaster_event = MP_SC_NONE;
        sim->disaster_wait = 0;
        sim->score_type = MP_SC_NONE;
        sim->score_wait = 0;
    }

    sim->road_effect = MP_MAX_ROAD_EFFECT;
    sim->police_effect = MP_MAX_POLICE_STATION_EFFECT;
    sim->fire_effect = MP_MAX_FIRE_STATION_EFFECT;
    sim->init_sim_load = 0;
}

/* ------------------------------------------------------------------ */
/* Valvulas de demanda                                                  */
/* ------------------------------------------------------------------ */

/**
 * Calcula las valvulas de demanda (residencial, comercial e industrial).
 *
 * Port de `Micropolis::setValves()` (simulate.cpp:546).
 */
void mp_set_valves(MpSim *sim)
{
    /* Tabla de impuestos: el valor que se suma al efecto de cada razon. */
    static const int16_t tax_table[MP_TAX_TABLE_SIZE] = {
        200, 150, 120, 100, 80, 50, 30, 0, -10, -40, -100,
        -150, -200, -250, -300, -350, -400, -450, -500, -550, -600
    };

    /* Parametro del mercado exterior segun el nivel de juego. */
    static const float ext_market_param_table[3] = {
        1.2f, 1.1f, 0.98f
    };

    int16_t res_pop_denom = 8;
    float birth_rate = 0.02f;
    float labor_base_max = 1.3f;
    float internal_market_denom = 3.7f;
    float projected_ind_pop_min = 5.0f;
    float res_ratio_default = 1.3f;
    float res_ratio_max = 2.0f;
    float com_ratio_max = 2.0f;
    float ind_ratio_max = 2.0f;
    int16_t tax_max = MP_TAX_MAX;
    float tax_table_scale = 600.0f;

    float employment;
    float migration;
    float births;
    float labor_base;
    float internal_market;
    float res_ratio;
    float com_ratio;
    float ind_ratio;
    float normalized_res_pop;
    float projected_res_pop;
    float projected_com_pop;
    float projected_ind_pop;

    int16_t z;
    int16_t tax_value;
    int32_t level;

    /* El nivel de juego indexa `ext_market_param_table` y las tablas de
     * `collectTax()`. El upstream lo da por bueno (`assert`). Aqui se acota
     * para no leer fuera de rango: el invariante del motor es 0..2. */
    level = mp_clamp32(sim->game_level, MP_LEVEL_EASY, MP_LEVEL_HARD);

    /* QUIRK (simulate.cpp:577-591): se escriben los indices 1..7 y 10..17
     * (NO el 8 ni el 9), con truncamiento a 16 bits. */
    sim->misc_hist[1] = (int16_t)sim->external_market;
    sim->misc_hist[2] = sim->res_pop;
    sim->misc_hist[3] = sim->com_pop;
    sim->misc_hist[4] = sim->ind_pop;
    sim->misc_hist[5] = sim->res_valve;
    sim->misc_hist[6] = sim->com_valve;
    sim->misc_hist[7] = sim->ind_valve;
    sim->misc_hist[10] = sim->crime_ramp;
    sim->misc_hist[11] = sim->pollution_ramp;
    sim->misc_hist[12] = sim->land_value_average;
    sim->misc_hist[13] = sim->crime_average;
    sim->misc_hist[14] = sim->pollution_average;
    sim->misc_hist[15] = (int16_t)sim->game_level;
    sim->misc_hist[16] = (int16_t)sim->city_class;
    sim->misc_hist[17] = sim->city_score;

    normalized_res_pop = (float)sim->res_pop / (float)res_pop_denom;

    /* QUIRK (simulate.cpp:594): `totalPopLast` se guarda ANTES de recalcular
     * `totalPop`, que ademas se trunca a 16 bits. */
    sim->total_pop_last = sim->total_pop;
    sim->total_pop = (int16_t)(normalized_res_pop + sim->com_pop +
                               sim->ind_pop);

    if (sim->res_pop > 0) {
        /* La suma de los dos historiales es ENTERA y luego se divide en
         * coma flotante. */
        employment = (float)(sim->com_hist[1] + sim->ind_hist[1]) /
                     normalized_res_pop;
    } else {
        employment = 1.0f;
    }

    migration = normalized_res_pop * (employment - 1.0f);
    births = normalized_res_pop * birth_rate;
    projected_res_pop = normalized_res_pop + migration + births;

    /* Calcula `laborBase`. */
    {
        float temp = (float)(sim->com_hist[1] + sim->ind_hist[1]);

        if (temp > 0.0f) {
            labor_base = (float)sim->res_hist[1] / temp;
        } else {
            labor_base = 1.0f;
        }
    }
    labor_base = mp_simulate_clamp_float(labor_base, 0.0f, labor_base_max);

    internal_market = (float)(normalized_res_pop + sim->com_pop +
                              sim->ind_pop) / internal_market_denom;

    projected_com_pop = internal_market * labor_base;

    projected_ind_pop = (float)sim->ind_pop * labor_base *
                        ext_market_param_table[level];
    if (projected_ind_pop < projected_ind_pop_min) {
        projected_ind_pop = projected_ind_pop_min;
    }

    if (normalized_res_pop > 0.0f) {
        /* Proyectado frente a actual. */
        res_ratio = projected_res_pop / normalized_res_pop;
    } else {
        res_ratio = res_ratio_default;
    }

    if (sim->com_pop > 0) {
        com_ratio = projected_com_pop / (float)sim->com_pop;
    } else {
        com_ratio = projected_com_pop;
    }

    if (sim->ind_pop > 0) {
        ind_ratio = projected_ind_pop / (float)sim->ind_pop;
    } else {
        ind_ratio = projected_ind_pop;
    }

    res_ratio = MP_MIN(res_ratio, res_ratio_max);
    com_ratio = MP_MIN(com_ratio, com_ratio_max);

    /* QUIRK (simulate.cpp:644): BUG DEL UPSTREAM. La tercera razon se
     * recorta sobre `resRatio` en vez de sobre `indRatio`, de modo que
     * `indRatio` NO se recorta nunca y `resRatio` recibe el recorte de la
     * razon industrial. Se replica EXACTAMENTE: si se "arregla", el port
     * deja de ser bit-exacto con el original. */
    res_ratio = MP_MIN(ind_ratio, ind_ratio_max);

    /* Efectos globales del impuesto y del nivel de juego. */
    z = (int16_t)MP_MIN((int16_t)(sim->city_tax + sim->game_level), tax_max);

    /* QUIRK (simulate.cpp:647-648): el upstream indexa `taxTable[z]` sin
     * comprobar el rango. `z` solo puede salirse si `cityTax + gameLevel`
     * desborda a negativo, caso en el que el upstream lee fuera de limites
     * (comportamiento indefinido). Aqui el indice se acota al rango valido
     * de la tabla: con los valores que produce la interfaz (cityTax entre 0
     * y 20) la diferencia no se produce nunca. */
    tax_value = (z >= 0 && z < MP_TAX_TABLE_SIZE) ? tax_table[z]
                                                  : tax_table[0];

    /* D666: con el modulo de impuestos por sector, cada valvula usa el impuesto de su sector (sin modulos, el original). */
    int por_sector = 0;
    if (sim->ext) {
        int16_t tasas[MPX_NSECTORES];
        if (mp_ext_tasas(sim, tasas)) {
            int16_t tv[MPX_NSECTORES];
            int k;
            for (k = 0; k < MPX_NSECTORES; k++) {
                int16_t zk = (int16_t)MP_MIN((int16_t)(tasas[k] + sim->game_level), tax_max);
                tv[k] = (zk >= 0 && zk < MP_TAX_TABLE_SIZE) ? tax_table[zk] : tax_table[0];
            }
            res_ratio = (res_ratio - 1.0f) * tax_table_scale + (float)tv[MPX_SECTOR_RES];
            com_ratio = (com_ratio - 1.0f) * tax_table_scale + (float)tv[MPX_SECTOR_COM];
            ind_ratio = (ind_ratio - 1.0f) * tax_table_scale + (float)tv[MPX_SECTOR_IND];
            por_sector = 1;
        }
    }
    if (!por_sector) {
        res_ratio = (res_ratio - 1.0f) * tax_table_scale + (float)tax_value;
        com_ratio = (com_ratio - 1.0f) * tax_table_scale + (float)tax_value;
        ind_ratio = (ind_ratio - 1.0f) * tax_table_scale + (float)tax_value;
    }

    /* D674: con educacion media alta llega industria limpia (mas demanda industrial). */
    if (sim->ext) {
        ind_ratio += (float)mp_ext_demanda_industria(sim);
    }

    /* Las razones son cambios de velocidad de las valvulas. */
    sim->res_valve = (int16_t)mp_clamp32((int32_t)sim->res_valve +
                                         (int16_t)res_ratio,
                                         -MP_RES_VALVE_RANGE,
                                         MP_RES_VALVE_RANGE);
    sim->com_valve = (int16_t)mp_clamp32((int32_t)sim->com_valve +
                                         (int16_t)com_ratio,
                                         -MP_COM_VALVE_RANGE,
                                         MP_COM_VALVE_RANGE);
    sim->ind_valve = (int16_t)mp_clamp32((int32_t)sim->ind_valve +
                                         (int16_t)ind_ratio,
                                         -MP_IND_VALVE_RANGE,
                                         MP_IND_VALVE_RANGE);

    if (sim->res_cap && sim->res_valve > 0) {
        sim->res_valve = 0; /* Hace falta un estadio: tope de resValve. */
    }

    if (sim->com_cap && sim->com_valve > 0) {
        sim->com_valve = 0; /* Hace falta un aeropuerto: tope de comValve. */
    }

    if (sim->ind_cap && sim->ind_valve > 0) {
        sim->ind_valve = 0; /* Hace falta un puerto: tope de indValve. */
    }

    sim->valve_flag = 1;
}

/* ------------------------------------------------------------------ */
/* Censo                                                                */
/* ------------------------------------------------------------------ */

/**
 * Pone a cero los contadores del censo.
 *
 * Port de `Micropolis::clearCensus()` (simulate.cpp:674).
 */
void mp_clear_census(MpSim *sim)
{
    sim->powered_zone_count = 0;
    sim->unpowered_zone_count = 0;
    sim->fire_pop = 0;
    sim->road_total = 0;
    sim->rail_total = 0;
    sim->res_pop = 0;
    sim->com_pop = 0;
    sim->ind_pop = 0;
    sim->res_zone_pop = 0;
    sim->com_zone_pop = 0;
    sim->ind_zone_pop = 0;
    sim->hospital_pop = 0;
    sim->church_pop = 0;
    sim->police_station_pop = 0;
    sim->fire_station_pop = 0;
    sim->stadium_pop = 0;
    sim->coal_power_pop = 0;
    sim->nuclear_power_pop = 0;
    sim->seaport_pop = 0;
    sim->airport_pop = 0;
    sim->power_stack_pointer = 0; /* Reset antes del Mapscan. */

    mp_map_clear(&sim->fire_station_map);

    /* QUIRK (simulate.cpp:699): los mapas de efecto NO se limpian; el
     * upstream los tiene comentados ("Added in rev293"). */

    mp_map_clear(&sim->police_station_map);

    /* QUIRK (simulate.cpp:701): igual que arriba, el mapa de efecto de la
     * policia NO se limpia. */
}

/**
 * Toma la muestra mensual del censo (graficas de 10 anos).
 *
 * Port de `Micropolis::take10Census()` (simulate.cpp:712).
 */
void mp_take_10_census(MpSim *sim)
{
    int32_t res_pop_denom = 8;
    int16_t x;

    /* Pone los numeros del censo en las graficas historicas y desplaza los
     * datos. */
    sim->res_hist10_max = 0;
    sim->com_hist10_max = 0;
    sim->ind_hist10_max = 0;

    for (x = 118; x >= 0; x--) {

        /* Los maximos se calculan DURANTE el desplazamiento, antes de
         * desplazar (simulate.cpp:726-728). */
        sim->res_hist10_max = (int16_t)MP_MAX(sim->res_hist10_max,
                                              sim->res_hist[x]);
        sim->com_hist10_max = (int16_t)MP_MAX(sim->com_hist10_max,
                                              sim->com_hist[x]);
        sim->ind_hist10_max = (int16_t)MP_MAX(sim->ind_hist10_max,
                                              sim->ind_hist[x]);

        sim->res_hist[x + 1] = sim->res_hist[x];
        sim->com_hist[x + 1] = sim->com_hist[x];
        sim->ind_hist[x + 1] = sim->ind_hist[x];
        sim->crime_hist[x + 1] = sim->crime_hist[x];
        sim->pollution_hist[x + 1] = sim->pollution_hist[x];
        sim->money_hist[x + 1] = sim->money_hist[x];
    }

    sim->graph10_max = sim->res_hist10_max;
    sim->graph10_max = (int16_t)MP_MAX(sim->graph10_max, sim->com_hist10_max);
    sim->graph10_max = (int16_t)MP_MAX(sim->graph10_max, sim->ind_hist10_max);

    sim->res_hist[0] = (int16_t)(sim->res_pop / res_pop_denom);
    sim->com_hist[0] = sim->com_pop;
    sim->ind_hist[0] = sim->ind_pop;

    /* QUIRK (simulate.cpp:747): la division por 4 es ENTERA. */
    sim->crime_ramp = (int16_t)(sim->crime_ramp +
                                (sim->crime_average - sim->crime_ramp) / 4);
    sim->crime_hist[0] = (int16_t)MP_MIN(sim->crime_ramp, (int16_t)255);

    sim->pollution_ramp = (int16_t)(sim->pollution_ramp +
                                    (sim->pollution_average -
                                     sim->pollution_ramp) / 4);
    sim->pollution_hist[0] = (int16_t)MP_MIN(sim->pollution_ramp, (int16_t)255);

    /* Escala a 0..255. */
    x = (int16_t)((sim->cash_flow / 20) + 128);
    sim->money_hist[0] = (int16_t)mp_clamp32(x, 0, 255);

    /* `changeCensus()` (graph.cpp:111) solo marca que las graficas han
     * cambiado. */
    sim->census_changed = 1;

    {
        int16_t res_pop_scaled = (int16_t)(sim->res_pop >> 8);

        if (sim->hospital_pop < res_pop_scaled) {
            sim->need_hospital = 1;
        } else if (sim->hospital_pop > res_pop_scaled) {
            sim->need_hospital = -1;
        } else {
            sim->need_hospital = 0;
        }

        {
            int32_t faithful_pop = (int32_t)res_pop_scaled + sim->faith;

            if (sim->church_pop < faithful_pop) {
                sim->need_church = 1;
            } else if (sim->church_pop > faithful_pop) {
                sim->need_church = -1;
            } else {
                sim->need_church = 0;
            }
        }
    }
}

/**
 * Toma la muestra del censo de 120 anos (graficas largas).
 *
 * Port de `Micropolis::take120Census()` (simulate.cpp:789).
 */
void mp_take_120_census(MpSim *sim)
{
    int32_t res_pop_denom = 8;
    int16_t x;

    /* Graficas de largo plazo. */
    sim->res_hist120_max = 0;
    sim->com_hist120_max = 0;
    sim->ind_hist120_max = 0;

    for (x = 238; x >= 120; x--) {

        sim->res_hist120_max = (int16_t)MP_MAX(sim->res_hist120_max,
                                               sim->res_hist[x]);
        sim->com_hist120_max = (int16_t)MP_MAX(sim->com_hist120_max,
                                               sim->com_hist[x]);
        sim->ind_hist120_max = (int16_t)MP_MAX(sim->ind_hist120_max,
                                               sim->ind_hist[x]);

        sim->res_hist[x + 1] = sim->res_hist[x];
        sim->com_hist[x + 1] = sim->com_hist[x];
        sim->ind_hist[x + 1] = sim->ind_hist[x];
        sim->crime_hist[x + 1] = sim->crime_hist[x];
        sim->pollution_hist[x + 1] = sim->pollution_hist[x];
        sim->money_hist[x + 1] = sim->money_hist[x];
    }

    sim->graph120_max = sim->res_hist120_max;
    sim->graph120_max = (int16_t)MP_MAX(sim->graph120_max,
                                        sim->com_hist120_max);
    sim->graph120_max = (int16_t)MP_MAX(sim->graph120_max,
                                        sim->ind_hist120_max);

    sim->res_hist[120] = (int16_t)(sim->res_pop / res_pop_denom);
    sim->com_hist[120] = sim->com_pop;
    sim->ind_hist[120] = sim->ind_pop;
    sim->crime_hist[120] = sim->crime_hist[0];
    sim->pollution_hist[120] = sim->pollution_hist[0];
    sim->money_hist[120] = sim->money_hist[0];

    sim->census_changed = 1;
}

/* ------------------------------------------------------------------ */
/* Impuestos y financiacion                                             */
/* ------------------------------------------------------------------ */

/**
 * Recauda los impuestos y reparte el presupuesto.
 *
 * Port de `Micropolis::collectTax()` (simulate.cpp:838).
 */
void mp_collect_tax(MpSim *sim)
{
    /* Multiplicadores de carretera y de impuestos segun el nivel de juego. */
    static const float r_levels[3] = { 0.7f, 0.9f, 1.2f };
    static const float f_levels[3] = { 1.4f, 1.2f, 0.8f };

    int16_t z;
    int32_t level;
    int32_t t;

    /* El nivel de juego indexa las tablas. El upstream lo da por bueno
     * (`assert`): aqui se acota para no leer fuera de rango. */
    level = mp_clamp32(sim->game_level, MP_LEVEL_EASY, MP_LEVEL_HARD);

    sim->cash_flow = 0;

    /* Si el puerto de impuestos esta libre. */
    if (!sim->tax_flag) {

        /* Upstream: `z = cityTaxAverage / 48;` (post release). El valor no
         * se usa (el propio upstream lo admite con un `@todo`), pero se
         * calcula igual. */
        z = (int16_t)(sim->city_tax_average / 48);
        (void)z;

        sim->city_tax_average = 0;

        sim->police_fund = (int32_t)sim->police_station_pop * 100;
        sim->fire_fund = (int32_t)sim->fire_station_pop * 100;

        /* QUIRK (simulate.cpp:868): la suma es ENTERA y se convierte a
         * `float` ANTES de multiplicar por `RLevels[gameLevel]`. */
        sim->road_fund = (int32_t)((float)(sim->road_total +
                                           sim->rail_total * 2) *
                                   r_levels[level]);

        /* QUIRK (simulate.cpp:869): `((totalPop * landValueAverage) / 120)`
         * y `* cityTax` son aritmetica ENTERA de 32 bits; solo la
         * multiplicacion final por `FLevels[gameLevel]` es en coma
         * flotante, con truncado al convertir a entero. */
        t = mp_simulate_mul32((int32_t)sim->total_pop,
                               (int32_t)sim->land_value_average);
        t = t / 120;
        t = mp_simulate_mul32(t, (int32_t)sim->city_tax);
        if (sim->ext) { /* D666: impuestos por sector y tasa hotelera */
            t = mp_ext_recaudacion(sim, t, NULL);
        }
        sim->tax_fund = (int32_t)((float)t * f_levels[level]);

        if (sim->total_pop > 0) {
            /* Hay gente a la que taxed. */
            sim->cash_flow = (int16_t)(sim->tax_fund -
                                       (sim->police_fund + sim->fire_fund +
                                        sim->road_fund));
            mp_do_budget_now(sim, 0);
        } else {
            /* No vive nadie aqui. */
            sim->road_effect = MP_MAX_ROAD_EFFECT;
            sim->police_effect = MP_MAX_POLICE_STATION_EFFECT;
            sim->fire_effect = MP_MAX_FIRE_STATION_EFFECT;
        }
    }
}

/**
 * Recalcula los efectos de la financiacion (carreteras, policia, bomberos).
 *
 * Port de `Micropolis::updateFundEffects()` (simulate.cpp:894).
 */
void mp_update_fund_effects(MpSim *sim)
{
    /* Efecto de las carreteras. */
    sim->road_effect = MP_MAX_ROAD_EFFECT;
    if (sim->road_fund > 0) {
        /* Multiplica por la fraccion de financiacion. */
        sim->road_effect = (int32_t)(int16_t)((float)sim->road_effect *
                                               (float)sim->road_spend /
                                               (float)sim->road_fund);
    }

    /* Efecto de las comisarías. */
    sim->police_effect = MP_MAX_POLICE_STATION_EFFECT;
    if (sim->police_fund > 0) {
        sim->police_effect = (int32_t)(int16_t)((float)sim->police_effect *
                                                 (float)sim->police_spend /
                                                 (float)sim->police_fund);
    }

    /* Efecto de los bomberos. */
    sim->fire_effect = MP_MAX_FIRE_STATION_EFFECT;
    if (sim->fire_fund > 0) {
        sim->fire_effect = (int32_t)(int16_t)((float)sim->fire_effect *
                                               (float)sim->fire_spend /
                                               (float)sim->fire_fund);
    }

    sim->must_draw_budget = 1;
}

/* ------------------------------------------------------------------ */
/* Escombros                                                            */
/* ------------------------------------------------------------------ */

/**
 * Genera un tile de escombros aleatorio.
 *
 * Port de `Micropolis::randomRubble()` (micropolis.h:2327).
 */
uint16_t mp_random_rubble(MpSim *sim)
{
    return (uint16_t)((MP_RUBBLE + (mp_get_random16(sim) & 3)) |
                      MP_BULLBIT);
}

/* ------------------------------------------------------------------ */
/* Efectos por tile                                                    */
/* ------------------------------------------------------------------ */

/**
 * Genera un tile de fuego aleatorio.
 *
 * Port de `Micropolis::randomFire()` (micropolis.h:2321):
 * `(FIRE + (getRandom16() & 7)) | ANIMBIT`.
 */
uint16_t mp_random_fire(MpSim *sim)
{
    return (uint16_t)((MP_FIRE + (mp_get_random16(sim) & 7)) | MP_ANIMBIT);
}

/**
 * Genera un tren si procede.
 *
 * Port de `Micropolis::generateTrain()` (sprite.cpp:1831).
 *
 * El upstream escribe `totalPop > 20 && getSprite(SPRITE_TRAIN) == NULL &&
 * getRandom(25) == 0`.
 *
 * QUIRK: el sistema de sprites no esta portado, pero su EXISTENCIA si es
 * observable, porque acorta el `&&` y con ello el consumo de PRNG:
 *
 * - `initSprite()` pone `frame = 1` al tren recien creado (sprite.cpp:159),
 *   asi que `getSprite(SPRITE_TRAIN)` deja de devolver NULL para siempre.
 * - El motor nunca actualiza los sprites (eso lo hace el front-end en
 *   `moveObjects()`, sprite.cpp:548), de modo que el tren no llega a morir y
 *   `globalSprites[SPRITE_TRAIN]` no vuelve a NULL.
 *
 * Por tanto: hasta que se crea el primer tren se consume `getRandom(25)` en
 * cada via (si `totalPop > 20`); despues ya no se consume nunca mas.
 */
static void mp_simulate_generate_train(MpSim *sim, int32_t x, int32_t y)
{
    if (sim->total_pop > 20 && !sim->train_sprite_active) {
        if (mp_get_random(sim, 25) == 0) {
            /* makeSprite(SPRITE_TRAIN, ...): crea el sprite, que a partir de
             * aqui bloquea el consumo de PRNG. */
            mp_sprite_make_train(sim, x, y);
        }
    }
}

/**
 * Dibuja el humo de la central de carbon.
 *
 * Port de `Micropolis::coalSmoke()` (simulate.cpp:1648).
 *
 * Upstream escribe en `map[]` sin comprobar los limites; aqui se comprueban
 * (mismo resultado dentro del mapa, sin escribir fuera).
 */
void mp_coal_smoke(MpSim *sim, const MpPosition *pos)
{
    static const int16_t sm_tb[4] = {
        MP_COALSMOKE1, MP_COALSMOKE2,
        MP_COALSMOKE3, MP_COALSMOKE4
    };
    static const int16_t dx[4] = { 1, 2, 1, 2 };
    static const int16_t dy[4] = { -1, -1, 0, 0 };
    int16_t x;

    for (x = 0; x < 4; x++) {
        mp_map_set_tile(sim, pos->pos_x + dx[x], pos->pos_y + dy[x],
                        (MapValue)(sm_tb[x] | MP_ANIMBIT | MP_CONDBIT |
                                   MP_PWRBIT | MP_BURNBIT));
    }
}

/**
 * Dibuja un estadio (lleno o vacio).
 *
 * Port de `Micropolis::drawStadium()` (simulate.cpp:1610).
 */
void mp_draw_stadium(MpSim *sim, const MpPosition *center, MapTile z)
{
    int32_t x, y;

    z = (MapTile)(z - 5);

    for (y = center->pos_y - 1; y < center->pos_y + 3; y++) {
        for (x = center->pos_x - 1; x < center->pos_x + 3; x++) {
            mp_map_set_tile(sim, x, y, (MapValue)(z | MP_BNCNBIT));
            z++;
        }
    }

    mp_map_set_tile(sim, center->pos_x, center->pos_y,
                    (MapValue)(mp_map_get_tile(sim, center->pos_x,
                                               center->pos_y) |
                               MP_ZONEBIT | MP_PWRBIT));
}

/**
 * Genera un barco si no hay ninguno.
 *
 * Port de `Micropolis::generateShip()` (sprite.cpp:1853).
 *
 * Se conserva el consumo de PRNG y el recorrido del mapa; solo se omite la
 * creacion del sprite en si (`makeShipHere()` no consume PRNG).
 *
 * QUIRK (simulate.cpp:1594): la llamada esta tras la puerta
 * `powerOn && getSprite(SPRITE_SHIP) == NULL`. `initSprite()` da `frame != 0`
 * al barco recien creado (sprite.cpp:172-178) y el motor nunca actualiza los
 * sprites, asi que en cuanto existe un barco `generateShip()` deja de
 * llamarse y ya no se consume PRNG. Aqui se marca `ship_sprite_active` en el
 * momento en que se encuentra un canal (que es cuando el upstream crea el
 * sprite).
 */
void mp_generate_ship(MpSim *sim)
{
    int32_t x, y;

    if (!(mp_get_random16(sim) & 3)) {
        for (x = 4; x < MP_WORLD_W - 2; x++) {
            if (mp_map_get_tile(sim, x, 0) == MP_CHANNEL) {
                mp_sprite_make_ship_here(sim, x, 0);
                sim->ship_sprite_x = x;
                sim->ship_sprite_y = 0;
                return;
            }
        }
    }

    if (!(mp_get_random16(sim) & 3)) {
        for (y = 1; y < MP_WORLD_H - 2; y++) {
            if (mp_map_get_tile(sim, 0, y) == MP_CHANNEL) {
                mp_sprite_make_ship_here(sim, 0, y);
                sim->ship_sprite_x = 0;
                sim->ship_sprite_y = y;
                return;
            }
        }
    }

    if (!(mp_get_random16(sim) & 3)) {
        for (x = 4; x < MP_WORLD_W - 2; x++) {
            if (mp_map_get_tile(sim, x, MP_WORLD_H - 1) == MP_CHANNEL) {
                mp_sprite_make_ship_here(sim, x, MP_WORLD_H - 1);
                sim->ship_sprite_x = x;
                sim->ship_sprite_y = MP_WORLD_H - 1;
                return;
            }
        }
    }

    if (!(mp_get_random16(sim) & 3)) {
        for (y = 1; y < MP_WORLD_H - 2; y++) {
            if (mp_map_get_tile(sim, MP_WORLD_W - 1, y) == MP_CHANNEL) {
                mp_sprite_make_ship_here(sim, MP_WORLD_W - 1, y);
                sim->ship_sprite_x = MP_WORLD_W - 1;
                sim->ship_sprite_y = y;
                return;
            }
        }
    }
}

/**
 * Provoca un fundido de la central nuclear.
 *
 * Port de `Micropolis::doMeltdown()` (simulate.cpp:1668).
 *
 * Se conservan el consumo de PRNG y las escrituras en el mapa. Se omiten las
 * cuatro explosiones (`makeExplosion()` crea sprites: sin estado ni PRNG).
 */
void mp_do_meltdown(MpSim *sim, const MpPosition *pos)
{
    int32_t x, y, z;

    /* makeExplosion() x4: solo crean sprites. */

    /* Toda la central en llamas. */
    for (x = pos->pos_x - 1; x < pos->pos_x + 3; x++) {
        for (y = pos->pos_y - 1; y < pos->pos_y + 3; y++) {
            mp_map_set_tile(sim, x, y, mp_random_fire(sim));
        }
    }

    /* Muchos tiles radioactivos alrededor de la central. */
    for (z = 0; z < 200; z++) {

        int32_t rx = pos->pos_x - 20 + mp_get_random(sim, 40);
        int32_t ry = pos->pos_y - 15 + mp_get_random(sim, 30);

        if (!mp_test_bounds(rx, ry)) {
            continue;
        }

        MapValue t = mp_map_get_tile(sim, rx, ry);

        if (t & MP_ZONEBIT) {
            continue; /* ignora las zonas */
        }

        if ((t & MP_BURNBIT) || t == MP_DIRT) {
            mp_map_set_tile(sim, rx, ry, MP_RADTILE);
        }

    }

    /* Upstream: sendMessage(MESSAGE_NUCLEAR_MELTDOWN, ...). */
    mp_send_message(sim, MP_MESSAGE_NUCLEAR_MELTDOWN, pos->pos_x, pos->pos_y,
                    1, 1);
}

/**
 * Genera un avion o un helicoptero de vez en cuando.
 *
 * Port de `Micropolis::doAirport()` (simulate.cpp:1631).
 */
static void mp_simulate_do_airport(MpSim *sim, const MpPosition *pos)
{
    if (mp_get_random(sim, 5) == 0) {
        mp_sprite_make_plane(sim, pos);
        return;
    }

    if (mp_get_random(sim, 12) == 0) {
        mp_sprite_make_copter(sim, pos);
    }
}

/**
 * Actualiza las zonas especiales (centrales, bomberos, policia, ...).
 *
 * Port de `Micropolis::doSpecialZone()` (simulate.cpp:1431).
 *
 * @param sim       Simulador.
 * @param pos       Posicion de la zona.
 * @param power_on  1 si la zona tiene electricidad.
 */
void mp_do_special_zone(MpSim *sim, const MpPosition *pos, int power_on)
{
    /* Bigger numbers reduce chance of nuclear melt down */
    static const int16_t meltdown_table[3] = { 30000, 20000, 10000 };

    MapTile tile = (MapTile)(mp_map_get_tile(sim, pos->pos_x, pos->pos_y) &
                             MP_LOMASK);

    /* Upstream: `meltdownTable[gameLevel]` sin comprobar el rango. Aqui se
     * acota el indice para no leer fuera de la tabla (para los niveles
     * validos 0..2 el valor es el mismo). */
    int32_t level = sim->game_level;

    if (level < 0 || level > 2) {
        level = 0;
    }

    switch (tile) {

        case MP_POWERPLANT:

            sim->coal_power_pop++;

            if ((sim->city_time & 7) == 0) {
                mp_repair_zone(sim, pos, MP_POWERPLANT, 4);
            }

            mp_push_power_stack(sim, pos);
            mp_coal_smoke(sim, pos);

            return;

        case MP_NUCLEAR:

            if (sim->enable_disasters &&
                !mp_get_random(sim, meltdown_table[level])) {
                mp_do_meltdown(sim, pos);
                return;
            }

            sim->nuclear_power_pop++;

            if ((sim->city_time & 7) == 0) {
                mp_repair_zone(sim, pos, MP_NUCLEAR, 4);
            }

            mp_push_power_stack(sim, pos);

            return;

        case MP_FIRESTATION: {

            int32_t z;

            sim->fire_station_pop++;

            if (!(sim->city_time & 7)) {
                mp_repair_zone(sim, pos, MP_FIRESTATION, 3);
            }

            if (power_on) {
                z = sim->fire_effect;              /* con corriente */
            } else {
                z = sim->fire_effect / 2;          /* segun la financiacion */
            }

            MpPosition pos2 = *pos;
            int found_road = mp_traffic_find_perimeter_road(sim, &pos2);

            if (!found_road) {
                z = z / 2; /* los bomberos necesitan carreteras */
            }

            int32_t value = (int32_t)mp_map_world_get(&sim->fire_station_map,
                                                       pos2.pos_x, pos2.pos_y);
            value += z;
            mp_map_world_set(&sim->fire_station_map, pos2.pos_x, pos2.pos_y,
                             (int16_t)value);

            return;
        }

        case MP_POLICESTATION: {

            int32_t z;

            sim->police_station_pop++;

            if (!(sim->city_time & 7)) {
                mp_repair_zone(sim, pos, MP_POLICESTATION, 3);
            }

            if (power_on) {
                z = sim->police_effect;
            } else {
                z = sim->police_effect / 2;
            }

            MpPosition pos2 = *pos;
            int found_road = mp_traffic_find_perimeter_road(sim, &pos2);

            if (!found_road) {
                z = z / 2; /* la policia necesita carreteras */
            }

            int32_t value = (int32_t)mp_map_world_get(
                &sim->police_station_map, pos2.pos_x, pos2.pos_y);
            value += z;
            mp_map_world_set(&sim->police_station_map, pos2.pos_x, pos2.pos_y,
                             (int16_t)value);

            return;
        }

        case MP_STADIUM:  /* Empty stadium */

            sim->stadium_pop++;

            if (!(sim->city_time & 15)) {
                mp_repair_zone(sim, pos, MP_STADIUM, 4);
            }

            if (power_on) {
                /* Every now and then, display a match */
                if (((sim->city_time + pos->pos_x + pos->pos_y) & 31) == 0) {
                    mp_draw_stadium(sim, pos, MP_FULLSTADIUM);
                    mp_map_set_tile(sim, pos->pos_x + 1, pos->pos_y,
                                    (MapValue)(MP_FOOTBALLGAME1 + MP_ANIMBIT));
                    mp_map_set_tile(sim, pos->pos_x + 1, pos->pos_y + 1,
                                    (MapValue)(MP_FOOTBALLGAME2 + MP_ANIMBIT));
                }
            }

            return;

        case MP_FULLSTADIUM:  /* Full stadium */

            sim->stadium_pop++;

            if (((sim->city_time + pos->pos_x + pos->pos_y) & 7) == 0) {
                /* Stop the match */
                mp_draw_stadium(sim, pos, MP_STADIUM);
            }

            return;

        case MP_AIRPORT:

            sim->airport_pop++;

            if ((sim->city_time & 7) == 0) {
                mp_repair_zone(sim, pos, MP_AIRPORT, 6);
            }

            /* If powered, display a rotating radar */
            if (power_on) {
                if ((mp_map_get_tile(sim, pos->pos_x + 1, pos->pos_y - 1) &
                     MP_LOMASK) == MP_RADAR) {
                    mp_map_set_tile(sim, pos->pos_x + 1, pos->pos_y - 1,
                                    (MapValue)(MP_RADAR0 + MP_ANIMBIT +
                                               MP_CONDBIT + MP_BURNBIT));
                }
            } else {
                mp_map_set_tile(sim, pos->pos_x + 1, pos->pos_y - 1,
                                (MapValue)(MP_RADAR + MP_CONDBIT + MP_BURNBIT));
            }

            if (power_on) { /* Handle the airport only if there is power */
                mp_simulate_do_airport(sim, pos);
            }

            return;

        case MP_PORT:

            sim->seaport_pop++;

            if ((sim->city_time & 15) == 0) {
                mp_repair_zone(sim, pos, MP_PORT, 4);
            }

            /* If port has power and there is no ship, generate one */
            if (power_on && !sim->ship_sprite_active) {
                mp_generate_ship(sim);
            }

            return;
    }
}

/**
 * Distancia al barco mas cercano (para decidir si un puente se cierra).
 *
 * Port de `Micropolis::getBoatDistance()` (simulate.cpp:1250).
 *
 * QUIRK: el upstream recorre la lista de sprites en busca de un barco y
 * calcula la distancia Manhattan entre el punto "caliente" del barco y el
 * centro del tile. El port no tiene sprites, pero modela la EXISTENCIA y la
 * POSICION del barco porque el resultado es observable: en `doBridge()` la
 * comparacion `getBoatDistance(pos) < 300` cortocircuita el
 * `getRandom16() & 7`, es decir, decide si se consume PRNG.
 *
 * El punto caliente del barco es `(x * 16 + 1, y * 16)`: `makeShipHere()`
 * crea el sprite en `(x << 4) - 47` y el sprite tiene `xHot = 48`, `yHot = 0`.
 */
int32_t mp_get_boat_distance(const MpSim *sim, const MpPosition *pos)
{
    int32_t mx, my, spr_dist;

    if (!sim->ship_sprite_active) {
        return 99999; /* No hay barco en la lista de sprites. */
    }

    mx = pos->pos_x * 16 + 8;
    my = pos->pos_y * 16 + 8;

    spr_dist = mp_abs32(sim->ship_sprite_x * 16 + 1 - mx) +
               mp_abs32(sim->ship_sprite_y * 16 - my);

    return spr_dist;
}

/**
 * Gestiona un puente.
 *
 * Port de `Micropolis::doBridge()` (simulate.cpp:1125).
 *
 * @return 1 si el puente se ha abierto o cerrado, 0 si no ha pasado nada.
 */
int mp_do_bridge(MpSim *sim, const MpPosition *pos, MapTile tile)
{
    static const int16_t hdx[7] = { -2, 2, -2, -1, 0, 1, 2 };
    static const int16_t hdy[7] = { -1, -1, 0, 0, 0, 0, 0 };
    static const int16_t hbrtab[7] = {
        MP_HBRDG1 | MP_BULLBIT, MP_HBRDG3 | MP_BULLBIT, MP_HBRDG0 | MP_BULLBIT,
        MP_RIVER, MP_BRWH | MP_BULLBIT, MP_RIVER, MP_HBRDG2 | MP_BULLBIT,
    };
    static const int16_t hbrtab2[7] = {
        MP_RIVER, MP_RIVER, MP_HBRIDGE | MP_BULLBIT, MP_HBRIDGE | MP_BULLBIT,
        MP_HBRIDGE | MP_BULLBIT, MP_HBRIDGE | MP_BULLBIT, MP_HBRIDGE | MP_BULLBIT,
    };
    static const int16_t vdx[7] = { 0, 1, 0, 0, 0, 0, 1 };
    static const int16_t vdy[7] = { -2, -2, -1, 0, 1, 2, 2 };
    static const int16_t vbrtab[7] = {
        MP_VBRDG0 | MP_BULLBIT, MP_VBRDG1 | MP_BULLBIT, MP_RIVER,
        MP_BRWV | MP_BULLBIT, MP_RIVER, MP_VBRDG2 | MP_BULLBIT,
        MP_VBRDG3 | MP_BULLBIT,
    };
    static const int16_t vbrtab2[7] = {
        MP_VBRIDGE | MP_BULLBIT, MP_RIVER, MP_VBRIDGE | MP_BULLBIT,
        MP_VBRIDGE | MP_BULLBIT, MP_VBRIDGE | MP_BULLBIT, MP_VBRIDGE | MP_BULLBIT,
        MP_RIVER,
    };
    int32_t z, x, y, mp_tem;

    if (tile == MP_BRWV) { /*  Vertical bridge close */

        if ((!(mp_get_random16(sim) & 3)) &&
            mp_get_boat_distance(sim, pos) > 340) {

            for (z = 0; z < 7; z++) { /* Close */

                x = pos->pos_x + vdx[z];
                y = pos->pos_y + vdy[z];

                if (mp_test_bounds(x, y)) {

                    if ((mp_map_get_tile(sim, x, y) & MP_LOMASK) ==
                        (vbrtab[z] & MP_LOMASK)) {
                        mp_map_set_tile(sim, x, y, (MapValue)vbrtab2[z]);
                    }

                }
            }
        }
        return 1;
    }

    if (tile == MP_BRWH) { /*  Horizontal bridge close  */

        if ((!(mp_get_random16(sim) & 3)) &&
            mp_get_boat_distance(sim, pos) > 340) {

            for (z = 0; z < 7; z++) { /* Close */

                x = pos->pos_x + hdx[z];
                y = pos->pos_y + hdy[z];

                if (mp_test_bounds(x, y)) {

                    if ((mp_map_get_tile(sim, x, y) & MP_LOMASK) ==
                        (hbrtab[z] & MP_LOMASK)) {

                        mp_map_set_tile(sim, x, y, (MapValue)hbrtab2[z]);

                    }
                }
            }
        }
        return 1;
    }

    if (mp_get_boat_distance(sim, pos) < 300 || (!(mp_get_random16(sim) & 7))) {
        if (tile & 1) {
            if (pos->pos_x < MP_WORLD_W - 1) {
                if (mp_map_get_tile(sim, pos->pos_x + 1, pos->pos_y) ==
                    MP_CHANNEL) { /* Vertical open */

                    for (z = 0; z < 7; z++) {

                        x = pos->pos_x + vdx[z];
                        y = pos->pos_y + vdy[z];

                        if (mp_test_bounds(x, y)) {

                            mp_tem = mp_map_get_tile(sim, x, y);
                            if (mp_tem == MP_CHANNEL ||
                                ((mp_tem & 15) == (vbrtab2[z] & 15))) {
                                mp_map_set_tile(sim, x, y, (MapValue)vbrtab[z]);
                            }
                        }
                    }
                    return 1;
                }
            }
            return 0;

        } else {

            if (pos->pos_y > 0) {
                if (mp_map_get_tile(sim, pos->pos_x, pos->pos_y - 1) ==
                    MP_CHANNEL) {

                    /* Horizontal open  */
                    for (z = 0; z < 7; z++) {

                        x = pos->pos_x + hdx[z];
                        y = pos->pos_y + hdy[z];

                        if (mp_test_bounds(x, y)) {

                            mp_tem = mp_map_get_tile(sim, x, y);
                            if (((mp_tem & 15) == (hbrtab2[z] & 15)) ||
                                mp_tem == MP_CHANNEL) {
                                mp_map_set_tile(sim, x, y, (MapValue)hbrtab[z]);
                            }
                        }
                    }
                    return 1;
                }
            }
            return 0;
        }

    }
    return 0;
}

/**
 * Gestiona un tile de carretera.
 *
 * Port de `Micropolis::doRoad()` (simulate.cpp:1052).
 */
void mp_do_road(MpSim *sim, const MpPosition *pos)
{
    int16_t tden, z;
    static const int16_t density_table[3] = { MP_ROADBASE, MP_LTRFBASE,
                                              MP_HTRFBASE };

    sim->road_total++;

    MapValue map_value = mp_map_get_tile(sim, pos->pos_x, pos->pos_y);
    MapTile tile = (MapTile)(map_value & MP_LOMASK);

    /* generateBus(pos.posX, pos.posY): commented out en el upstream. */

    if (sim->road_effect < (15 * MP_MAX_ROAD_EFFECT / 16)) {
        /* roadEffect < 15/16 of max road, enable deteriorating road */
        if ((mp_get_random16(sim) & 511) == 0) {
            if (!(map_value & MP_CONDBIT)) {
                if (sim->road_effect < (mp_get_random16(sim) & 31)) {
                    if ((tile & 15) < 2 || (tile & 15) == 15) {
                        mp_map_set_tile(sim, pos->pos_x, pos->pos_y,
                                        MP_RIVER);
                    } else {
                        mp_map_set_tile(sim, pos->pos_x, pos->pos_y,
                                        mp_random_rubble(sim));
                    }
                    return;
                }
            }
        }
    }

    if ((map_value & MP_BURNBIT) == 0) { /* If Bridge */
        sim->road_total += 4; /* Bridge counts as 4 road tiles */
        if (mp_do_bridge(sim, pos, tile)) {
            return;
        }
    }

    if (tile < MP_LTRFBASE) {
        tden = 0;
    } else if (tile < MP_HTRFBASE) {
        tden = 1;
    } else {
        sim->road_total++; /* Heavy traffic counts as 2 roads. */
        tden = 2;
    }

    int16_t traffic_density = (int16_t)(mp_map_world_get(
        &sim->traffic_density_map, pos->pos_x, pos->pos_y) >> 6);

    if (traffic_density > 1) {
        traffic_density--;
    }

    if (tden != traffic_density) { /* tden 0..2   */
        z = (int16_t)(((tile - MP_ROADBASE) & 15) +
                      density_table[traffic_density]);
        z = (int16_t)(z | (map_value & (MP_ALLBITS - MP_ANIMBIT)));

        if (traffic_density > 0) {
            z = (int16_t)(z | MP_ANIMBIT);
        }

        mp_map_set_tile(sim, pos->pos_x, pos->pos_y, (MapValue)z);
    }
}

/**
 * Gestiona un tile de via de tren.
 *
 * Port de `Micropolis::doRail()` (simulate.cpp:1005).
 */
void mp_do_rail(MpSim *sim, const MpPosition *pos)
{
    sim->rail_total++;

    mp_simulate_generate_train(sim, pos->pos_x, pos->pos_y);

    if (sim->road_effect < (15 * MP_MAX_ROAD_EFFECT / 16)) {

        /* roadEffect < 15/16 of max road, enable deteriorating rail */
        if (!(mp_get_random16(sim) & 511)) {

            MapValue cur_value = mp_map_get_tile(sim, pos->pos_x, pos->pos_y);
            if (!(cur_value & MP_CONDBIT)) {

                if (sim->road_effect < (mp_get_random16(sim) & 31)) {
                    MapTile tile = (MapTile)(cur_value & MP_LOMASK);
                    if (tile < MP_RAILBASE + 2) {
                        mp_map_set_tile(sim, pos->pos_x, pos->pos_y, MP_RIVER);
                    } else {
                        mp_map_set_tile(sim, pos->pos_x, pos->pos_y,
                                        mp_random_rubble(sim));
                    }
                    return;
                }
            }
        }
    }
}

/**
 * Gestiona el decaimiento de un tile radioactivo.
 *
 * Port de `Micropolis::doRadTile()` (simulate.cpp:1040).
 */
void mp_do_rad_tile(MpSim *sim, const MpPosition *pos)
{
    if ((mp_get_random16(sim) & 4095) == 0) {
        mp_map_set_tile(sim, pos->pos_x, pos->pos_y,
                        MP_DIRT); /* Radioactive decay */
    }
}

/**
 * Pone una zona en fuego: reduce su crecimiento y la deja aplastable.
 *
 * Port de `Micropolis::fireZone()` (simulate.cpp:1343).
 */
void mp_fire_zone(MpSim *sim, const MpPosition *pos, MapValue ch)
{
    int16_t xy_max;

    int32_t value = mp_map_world_get(&sim->rate_of_growth_map, pos->pos_x,
                                     pos->pos_y);
    value = mp_clamp32(value - 20, -200, 200);
    mp_map_world_set(&sim->rate_of_growth_map, pos->pos_x, pos->pos_y,
                     (int16_t)value);

    ch = (MapValue)(ch & MP_LOMASK);

    if (ch < MP_PORTBASE) {
        xy_max = 2;
    } else {
        if (ch == MP_AIRPORT) {
            xy_max = 5;
        } else {
            xy_max = 4;
        }
    }

    /* Make remaining tiles of the zone bulldozable */
    for (int16_t x = -1; x < xy_max; x++) {
        for (int16_t y = -1; y < xy_max; y++) {

            int32_t x_tem = pos->pos_x + x;
            int32_t y_tem = pos->pos_y + y;

            if (!mp_test_bounds(x_tem, y_tem)) {
                continue;
            }

            if ((MapTile)(mp_map_get_tile(sim, x_tem, y_tem) & MP_LOMASK) >=
                MP_ROADBASE) {
                /* post release */
                mp_map_set_tile(sim, x_tem, y_tem,
                                (MapValue)(mp_map_get_tile(sim, x_tem, y_tem) |
                                           MP_BULLBIT));
            }

        }
    }
}

/**
 * Gestiona un tile en llamas.
 *
 * Port de `Micropolis::doFire()` (simulate.cpp:1280).
 */
void mp_do_fire(MpSim *sim, const MpPosition *pos)
{
    static const int16_t dx[4] = { -1, 0, 1, 0 };
    static const int16_t dy[4] = { 0, -1, 0, 1 };

    /* Try to set neighbouring tiles on fire as well */
    for (int16_t z = 0; z < 4; z++) {

        if ((mp_get_random16(sim) & 7) == 0) {

            int32_t x_tem = pos->pos_x + dx[z];
            int32_t y_tem = pos->pos_y + dy[z];

            if (mp_test_bounds(x_tem, y_tem)) {

                MapValue c = mp_map_get_tile(sim, x_tem, y_tem);
                if (!(c & MP_BURNBIT)) {
                    continue;
                }

                if (c & MP_ZONEBIT) {
                    /* Neighbour is a zone and burnable */
                    mp_fire_zone(sim, &(MpPosition){ x_tem, y_tem }, c);

                    if ((c & MP_LOMASK) > MP_IZB) { /* Explode */
                        /* makeExplosionAt(xTem * 16 + 8, yTem * 16 + 8):
                         * solo crea un sprite. */
                    }
                }

                mp_map_set_tile(sim, x_tem, y_tem,
                                mp_random_fire(sim));
            }
        }
    }

    /* Compute likelyhood of fire running out of fuel */
    int16_t rate = 10; /* Likelyhood of extinguishing (bigger means less chance) */
    int16_t z = (int16_t)mp_map_world_get(&sim->fire_station_effect_map,
                                          pos->pos_x, pos->pos_y);

    if (z > 0) {
        rate = 3;
        if (z > 20) {
            rate = 2;
        }
        if (z > 100) {
            rate = 1;
        }
    }

    /* Decide whether to put out the fire. */
    if (mp_get_random(sim, rate) == 0) {
        mp_map_set_tile(sim, pos->pos_x, pos->pos_y, mp_random_rubble(sim));
    }
}

/* ------------------------------------------------------------------ */
/* Barrido del mapa                                                     */
/* ------------------------------------------------------------------ */

/**
 * Recorre una franja del mapa aplicando los efectos de cada tile.
 *
 * Port de `Micropolis::mapScan()` (simulate.cpp:929).
 *
 * @param sim Simulador.
 * @param x1  Columna inicial (inclusive).
 * @param x2  Columna final (exclusive).
 */
void mp_map_scan(MpSim *sim, int32_t x1, int32_t x2)
{
    int32_t x, y;

    for (x = x1; x < x2; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {

            MapValue map_val = mp_map_get_tile(sim, x, y);
            if (map_val == MP_DIRT) {
                continue;
            }

            MapTile tile = (MapTile)(map_val & MP_LOMASK); /* Mask off status bits */

            if (tile < MP_FLOOD) {
                continue;
            }

            /* tile >= FLOOD */

            MpPosition pos = { x, y };

            if (tile < MP_ROADBASE) {

                if (tile >= MP_FIREBASE) {
                    sim->fire_pop++;
                    if (!(mp_get_random16(sim) & 3)) {
                        mp_do_fire(sim, &pos);    /* 1 in 4 times */
                    }
                    continue;
                }

                if (tile < MP_RADTILE) {
                    mp_do_flood(sim, &pos);
                } else {
                    mp_do_rad_tile(sim, &pos);
                }

                continue;
            }

            if (sim->new_power && (map_val & MP_CONDBIT)) {
                /* Copy PWRBIT from powerGridMap */
                mp_set_zone_power(sim, &pos);
            }

            if (tile >= MP_ROADBASE && tile < MP_POWERBASE) {
                mp_do_road(sim, &pos);
                continue;
            }

            if (map_val & MP_ZONEBIT) { /* process Zones */
                mp_do_zone(sim, &pos);
                continue;
            }

            if (tile >= MP_RAILBASE && tile < MP_RESBASE) {
                mp_do_rail(sim, &pos);
                continue;
            }

            if (tile >= MP_SOMETINYEXP && tile <= MP_LASTTINYEXP) {
                /* clear AniRubble */
                mp_map_set_tile(sim, x, y, mp_random_rubble(sim));
            }
        }
    }
}

/**
 * Inicializa la simulacion.
 *
 * Port de `Micropolis::doSimInit()` (simulate.cpp:276).
 */
void mp_do_sim_init(MpSim *sim)
{
    sim->phase_cycle = 0;
    sim->sim_cycle = 0;

    if (sim->init_sim_load == 2) {
        /* if new city */
        mp_init_sim_memory(sim);
    }

    if (sim->init_sim_load == 1) {
        /* if city just loaded */
        mp_sim_load_init(sim);
    }

    mp_set_valves(sim);
    mp_clear_census(sim);
    mp_map_scan(sim, 0, MP_WORLD_W);
    mp_censo_guardar(sim);          /* D674b */
    mp_do_power_scan(sim);
    sim->new_power = 1;         /* post rel */
    mp_pollution_terrain_land_value_scan(sim);
    mp_crime_scan(sim);
    mp_population_density_scan(sim);
    mp_fire_analysis(sim);
    sim->new_map = 1;
    sim->census_changed = 1;
    sim->total_pop = 1;
    sim->do_initial_eval = 1;
}

