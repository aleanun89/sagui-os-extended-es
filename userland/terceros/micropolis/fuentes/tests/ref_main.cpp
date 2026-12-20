/* ref_main.cpp
 *
 * Micropolis C -- lado C++ del harness diferencial.
 *
 * Usa el motor original (MicropolisCore) como referencia y produce exactamente
 * la misma salida que tests/diff_test.c. Ambos binarios deben imprimir
 * exactamente las mismas lineas.
 *
 * El motor se compila con -m32 para que `long`/`Quad` midan 4 bytes, que es
 * lo que el formato de ficheros y el PRNG originales asumen.
 *
 * NOTA: `generateMap(int)`, `getRandom()` y `seedRandom()` son privados en
 * la clase `Micropolis`. Para poder invocar la referencia se usa el truco
 * habitual de reabrir el acceso con la macro `private`, que no altera el
 * layout de la clase. Es una tecnica estandar para bancos de prueba.
 */

#define private public
#include "micropolis.h"
#undef private

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --- FNV-1a de 64 bits, identico en ambos lados --- */

static uint64_t fnv_init(void)
{
    return 1469598103934665603ULL;
}

static uint64_t fnv_add_u64(uint64_t h, uint64_t v)
{
    int i;

    for (i = 0; i < 8; i++) {
        h ^= (v & 0xffu);
        h *= 1099511628211ULL;
        v >>= 8;
    }
    return h;
}

/**
 * Hash de los tiles del mapa.
 *
 * Recorre en modo columna-mayor, igual que el buffer lineal del original.
 */
static uint64_t hash_tiles(const Micropolis *sim)
{
    uint64_t h = fnv_init();
    int x, y;

    for (x = 0; x < WORLD_W; x++) {
        for (y = 0; y < WORLD_H; y++) {
            h = fnv_add_u64(h, (uint64_t)sim->map[x][y]);
        }
    }
    return h;
}

/**
 * Hash de los valores de un mapa por bloques.
 *
 * Se hashean VALORES (no bytes) porque el original usa `Byte` en algunos
 * mapas y `short` en otros, mientras que el port usa `int16_t` en todos:
 * el valor numerico es el mismo en ambos, el byte no.
 */
template <typename DATA, int BLKSIZE>
static uint64_t hash_map(const Map<DATA, BLKSIZE> &m)
{
    uint64_t h = fnv_init();
    int x, y;

    for (x = 0; x < m.MAP_W; x++) {
        for (y = 0; y < m.MAP_H; y++) {
            h = fnv_add_u64(h, (uint64_t)(uint32_t)(int32_t)m.get(x, y));
        }
    }
    return h;
}

/* ------------------------------------------------------------------ */
/* Seccion 7: evaluacion y presupuesto                                 */
/* ------------------------------------------------------------------ */

/**
 * Imprime una lista de valores cortos separados por comas.
 */
static void print_short_list(const char *prefix, const short *values, int count)
{
    int i;

    printf("%s=%d", prefix, (int32_t)values[0]);
    for (i = 1; i < count; i++) {
        printf(",%d", (int32_t)values[i]);
    }
    printf("\n");
}

/**
 * Imprime el patron de bits de un `float` (evita diferencias de formato
 * entre los dos motores).
 */
static uint32_t float_bits(float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof(bits));

    return bits;
}

/**
 * Estado inicial del simulador recien creado (seccion 7.0).
 */
static void print_init_state(const Micropolis *sim)
{
    printf("init_total_funds=%d\n", (int32_t)sim->totalFunds);
    printf("init_city_tax=%d\n", (int32_t)sim->cityTax);
    printf("init_city_tax_average=%d\n", (int32_t)sim->cityTaxAverage);
    printf("init_city_score=%d\n", (int32_t)sim->cityScore);
    printf("init_city_score_delta=%d\n", (int32_t)sim->cityScoreDelta);
    printf("init_city_pop=%d\n", (int32_t)sim->cityPop);
    printf("init_city_pop_delta=%d\n", (int32_t)sim->cityPopDelta);
    printf("init_city_class=%d\n", (int32_t)sim->cityClass);
    printf("init_city_yes=%d\n", (int32_t)sim->cityYes);
    printf("init_city_assessed_value=%d\n", (int32_t)sim->cityAssessedValue);
    printf("init_traffic_average=%d\n", (int32_t)sim->trafficAverage);
    printf("init_road_effect=%d\n", (int32_t)sim->roadEffect);
    printf("init_police_effect=%d\n", (int32_t)sim->policeEffect);
    printf("init_fire_effect=%d\n", (int32_t)sim->fireEffect);
    printf("init_road_percent=0x%08x\n",
           (uint32_t)float_bits(sim->roadPercent));
    printf("init_police_percent=0x%08x\n",
           (uint32_t)float_bits(sim->policePercent));
    printf("init_fire_percent=0x%08x\n",
           (uint32_t)float_bits(sim->firePercent));
    printf("init_road_value=%d\n", (int32_t)sim->roadValue);
    printf("init_police_value=%d\n", (int32_t)sim->policeValue);
    printf("init_fire_value=%d\n", (int32_t)sim->fireValue);
    printf("init_must_draw_budget=%d\n", (int32_t)sim->mustDrawBudget);
    printf("init_road_fund=%d\n", (int32_t)sim->roadFund);
    printf("init_police_fund=%d\n", (int32_t)sim->policeFund);
    printf("init_fire_fund=%d\n", (int32_t)sim->fireFund);
    printf("init_tax_fund=%d\n", (int32_t)sim->taxFund);
    printf("init_tax_flag=%d\n", (int32_t)sim->taxFlag);
    printf("init_valve_flag=%d\n", (int32_t)sim->valveFlag);
    printf("init_city_time=%d\n", (int32_t)sim->cityTime);
    printf("init_city_time_last=%d\n", (int32_t)sim->cityTimeLast);
    printf("init_starting_year=%d\n", (int32_t)sim->startingYear);
    printf("init_city_year=%d\n", (int32_t)sim->cityYear);
    printf("init_city_year_last=%d\n", (int32_t)sim->cityYearLast);
    printf("init_city_month=%d\n", (int32_t)sim->cityMonth);
    printf("init_city_month_last=%d\n", (int32_t)sim->cityMonthLast);
    printf("init_total_funds_last=%d\n", (int32_t)sim->totalFundsLast);
    printf("init_res_last=%d\n", (int32_t)sim->resLast);
    printf("init_com_last=%d\n", (int32_t)sim->comLast);
    printf("init_ind_last=%d\n", (int32_t)sim->indLast);
    printf("init_sim_speed=%d\n", (int32_t)sim->simSpeed);
    printf("init_sim_speed_meta=%d\n", (int32_t)sim->simSpeedMeta);
    printf("init_sim_paused=%d\n", (int32_t)sim->simPaused);
    printf("init_init_sim_load=%d\n", (int32_t)sim->initSimLoad);
    printf("init_do_initial_eval=%d\n", (int32_t)sim->doInitialEval);
    printf("init_auto_budget=%d\n", (int32_t)sim->autoBudget);
    printf("init_auto_bulldoze=%d\n", (int32_t)sim->autoBulldoze);
    printf("init_total_pop=%d\n", (int32_t)sim->totalPop);
    printf("init_res_pop=%d\n", (int32_t)sim->resPop);
    printf("init_com_pop=%d\n", (int32_t)sim->comPop);
    printf("init_ind_pop=%d\n", (int32_t)sim->indPop);
    printf("init_road_total=%d\n", (int32_t)sim->roadTotal);
    printf("init_rail_total=%d\n", (int32_t)sim->railTotal);
    printf("init_fire_pop=%d\n", (int32_t)sim->firePop);
    printf("init_hospital_pop=%d\n", (int32_t)sim->hospitalPop);
    printf("init_church_pop=%d\n", (int32_t)sim->churchPop);
    printf("init_stadium_pop=%d\n", (int32_t)sim->stadiumPop);
    printf("init_police_station_pop=%d\n", (int32_t)sim->policeStationPop);
    printf("init_fire_station_pop=%d\n", (int32_t)sim->fireStationPop);
    printf("init_coal_power_pop=%d\n", (int32_t)sim->coalPowerPop);
    printf("init_nuclear_power_pop=%d\n", (int32_t)sim->nuclearPowerPop);
    printf("init_seaport_pop=%d\n", (int32_t)sim->seaportPop);
    printf("init_airport_pop=%d\n", (int32_t)sim->airportPop);
    printf("init_res_valve=%d\n", (int32_t)sim->resValve);
    printf("init_com_valve=%d\n", (int32_t)sim->comValve);
    printf("init_ind_valve=%d\n", (int32_t)sim->indValve);
    printf("init_powered_zone_count=%d\n", (int32_t)sim->poweredZoneCount);
    printf("init_unpowered_zone_count=%d\n", (int32_t)sim->unpoweredZoneCount);
    printf("init_game_level=%d\n", (int32_t)sim->gameLevel);
    printf("init_scenario=%d\n", (int32_t)sim->scenario);
    printf("init_disaster_event=%d\n", (int32_t)sim->disasterEvent);
    printf("init_flood_count=%d\n", (int32_t)sim->floodCount);
    printf("init_need_hospital=%d\n", (int32_t)sim->needHospital);
    printf("init_need_church=%d\n", (int32_t)sim->needChurch);
}

/**
 * Prepara el estado del escenario de presupuesto.
 */
static void setup_budget(Micropolis *sim, int tax_fund, int total_funds)
{
    sim->taxFund = tax_fund;
    sim->totalFunds = total_funds;
    sim->roadFund = 3000;
    sim->policeFund = 2500;
    sim->fireFund = 2000;
    sim->roadPercent = 1.0f;
    sim->policePercent = 1.0f;
    sim->firePercent = 1.0f;
    sim->autoBudget = true;
}

/**
 * Imprime el estado resultante de un escenario de presupuesto.
 */
static void print_budget_state(const char *prefix, const Micropolis *sim)
{
    printf("%s_fire_value=%d\n", prefix, (int32_t)sim->fireValue);
    printf("%s_police_value=%d\n", prefix, (int32_t)sim->policeValue);
    printf("%s_road_value=%d\n", prefix, (int32_t)sim->roadValue);
    printf("%s_road_percent=0x%08x\n", prefix,
           (uint32_t)float_bits(sim->roadPercent));
    printf("%s_police_percent=0x%08x\n", prefix,
           (uint32_t)float_bits(sim->policePercent));
    printf("%s_fire_percent=0x%08x\n", prefix,
           (uint32_t)float_bits(sim->firePercent));
    printf("%s_fire_spend=%d\n", prefix, (int32_t)sim->fireSpend);
    printf("%s_police_spend=%d\n", prefix, (int32_t)sim->policeSpend);
    printf("%s_road_spend=%d\n", prefix, (int32_t)sim->roadSpend);
    printf("%s_total_funds=%d\n", prefix, (int32_t)sim->totalFunds);
    printf("%s_must_draw_budget=%d\n", prefix, (int32_t)sim->mustDrawBudget);
    printf("%s_auto_budget=%d\n", prefix, (int32_t)sim->autoBudget);
    printf("%s_must_update_options=%d\n", prefix,
           (int32_t)sim->mustUpdateOptions);
    printf("%s_city_year=%d\n", prefix, (int32_t)sim->cityYear);
    printf("%s_city_month=%d\n", prefix, (int32_t)sim->cityMonth);
    printf("%s_res_last=%d\n", prefix, (int32_t)sim->resLast);
    printf("%s_total_funds_last=%d\n", prefix, (int32_t)sim->totalFundsLast);
}

/**
 * Prepara el estado de la evaluacion manual (seccion 7.3).
 *
 * El orden de las operaciones es importante: el PRNG es secuencial.
 */
static void setup_evaluation(Micropolis *sim, int seed)
{
    sim->seedRandom(seed);
    sim->generateMap(seed);
    sim->pollutionTerrainLandValueScan();

    sim->resPop = 100;
    sim->comPop = 50;
    sim->indPop = 40;
    sim->totalPop = 190;
    sim->crimeAverage = 20;
    sim->pollutionAverage = 30;
    sim->landValueAverage = 40;
    sim->cityTax = 7;
    sim->roadTotal = 10;
    sim->railTotal = 5;
    sim->policeStationPop = 3;
    sim->fireStationPop = 2;
    sim->hospitalPop = 1;
    sim->stadiumPop = 0;
    sim->seaportPop = 0;
    sim->airportPop = 0;
    sim->coalPowerPop = 0;
    sim->nuclearPowerPop = 0;
    sim->resValve = 1000;
    sim->comValve = 800;
    sim->indValve = 600;
    sim->resCap = false;
    sim->comCap = false;
    sim->indCap = false;
    sim->roadEffect = MAX_ROAD_EFFECT;
    sim->policeEffect = MAX_POLICE_STATION_EFFECT;
    sim->fireEffect = MAX_FIRE_STATION_EFFECT;
    sim->poweredZoneCount = 10;
    sim->unpoweredZoneCount = 2;
}

/* ------------------------------------------------------------------ */
/* Seccion 8: herramientas (tool.cpp / connect.cpp)                    */
/* ------------------------------------------------------------------ */

/**
 * Crea un simulador nuevo con el terreno determinista de la semilla.
 *
 * `generateMap(int)` siembra el PRNG por dentro, igual que
 * `mp_generate_map()`: el terreno resultante es identico en los dos motores.
 */
static Micropolis *tool_sim_new(int seed)
{
    Micropolis *s = new Micropolis();

    if (s == NULL) {
        return NULL;
    }

    s->generateMap(seed);

    return s;
}

/**
 * Limpia el solar de un edificio: pone a DIRT los tiles del rectangulo.
 *
 * El terreno generado NO es plano, asi que sin esta limpieza las
 * herramientas de edificio fallarian siempre con TOOLRESULT_NEED_BULLDOZE y
 * el camino de colocacion (`putBuilding()`, `checkBorder()`) no se
 * ejercitaria nunca.
 *
 * El rectangulo es el que usa `Micropolis::buildBuilding()` (tool.cpp:707):
 * la posicion del centro se desplaza una casilla hacia arriba y a la
 * izquierda, y a partir de ahi se escriben `size_x` por `size_y` tiles.
 */
static void tool_clear_site(Micropolis *sim, int left_x, int top_y,
                            int size_x, int size_y)
{
    int dx;
    int dy;

    for (dx = 0; dx < size_x; dx++) {
        for (dy = 0; dy < size_y; dy++) {
            sim->map[left_x + dx][top_y + dy] = DIRT;
        }
    }
}

/**
 * Imprime las huellas de estado de un caso de herramientas.
 */
static void print_tool_state(FILE *out, const char *name,
                             const Micropolis *sim)
{
    fprintf(out, "%s_funds=%d\n", name, (int32_t)sim->totalFunds);
    fprintf(out, "%s_map=%016llx\n", name,
            (unsigned long long)hash_tiles(sim));
    fprintf(out, "%s_next_random=%u\n", name, (uint32_t)sim->nextRandom);
}

/**
 * Imprime las huellas de un caso de herramientas que devuelve un resultado.
 */
static void print_tool_result(FILE *out, const char *name,
                              const Micropolis *sim, int32_t result)
{
    fprintf(out, "%s_result=%d\n", name, result);
    print_tool_state(out, name, sim);
}

/* ------------------------------------------------------------------ */
/* Seccion 9: registro de avisos (equivalente a `mp_message_log_*`)     */
/* ------------------------------------------------------------------ */
/*
 * `Micropolis::sendMessage()` (message.cpp:380) es un callback PURO: solo
 * llama a `callback("update", "sdddbb", "message", ...)`. En la referencia
 * headless el `callbackHook` es NULL, de modo que el aviso se pierde. Para
 * poder COMPARAR la secuencia de avisos con el port, aqui se instala un
 * `callbackHook` que los captura.
 *
 * El port (src/core/mp_message.c) lleva un contador simple equivalente.
 */

static int g_message_count = 0;
static int g_message_last = -1;

static void ref_reset_message_log(void)
{
    g_message_count = 0;
    g_message_last = -1;
}

/**
 * Captura los avisos que el motor envia a la interfaz.
 *
 * Solo interesan los avisos de tipo "message", que son los que produce
 * `Micropolis::sendMessage()` (message.cpp:382). El resto de callbacks
 * ("didTool", "makeSound", "update" con otros parametros, ...) se ignoran.
 */
static void ref_message_hook(Micropolis *micropolis, void *data,
                             const char *name, const char *params,
                             va_list arglist)
{
    const char *kind;
    int num;

    (void)micropolis;
    (void)data;

    if (name == NULL || params == NULL ||
        strcmp(name, "update") != 0 || strcmp(params, "sdddbb") != 0) {
        return;
    }

    kind = va_arg(arglist, const char *);
    num = va_arg(arglist, int);
    (void)va_arg(arglist, int); /* x */
    (void)va_arg(arglist, int); /* y */
    (void)va_arg(arglist, int); /* picture */
    (void)va_arg(arglist, int); /* important */

    if (kind != NULL && strcmp(kind, "message") == 0) {
        g_message_count++;
        g_message_last = num;
    }
}

/**
 * Crea un simulador con el hook de avisos instalado.
 */
static Micropolis *msg_sim_new(void)
{
    Micropolis *s = new Micropolis();

    if (s == NULL) {
        return NULL;
    }

    s->callbackHook = ref_message_hook;

    return s;
}

/**
 * Estado comun de las pruebas de avisos (`message.cpp`).
 *
 * Los valores estan chosen para que CADA rama del `switch (cityTime & 63)`
 * dispare su aviso: poblacion alta, sin estadio/puerto/aeropuerto/bomberos/
 * policia, impuestos altos y efectos de financiacion bajos.
 */
static void msg_setup_common(Micropolis *sim)
{
    sim->resPop = 600;
    sim->comPop = 200;
    sim->indPop = 100;
    sim->totalPop = 900;
    sim->stadiumPop = 0;
    sim->seaportPop = 0;
    sim->airportPop = 0;
    sim->fireStationPop = 0;
    sim->policeStationPop = 0;
    sim->coalPowerPop = 0;
    sim->nuclearPowerPop = 0;
    sim->cityTax = 13;
    sim->roadEffect = 10;
    sim->fireEffect = 100;
    sim->policeEffect = 100;
    sim->pollutionAverage = 70;
    sim->crimeAverage = 120;
    sim->trafficAverage = 70;
    sim->poweredZoneCount = 1;
    sim->unpoweredZoneCount = 9;
}

/**
 * Imprime el resultado de `sendMessages()`.
 */
static void print_message_state(const char *name, const Micropolis *sim)
{
    printf("%s_message_count=%d\n", name, (int32_t)g_message_count);
    printf("%s_message_last=%d\n", name, (int32_t)g_message_last);
    printf("%s_caps=%d,%d,%d\n", name, (int32_t)sim->resCap,
           (int32_t)sim->comCap, (int32_t)sim->indCap);
    printf("%s_city_pop_last=%d\n", name, (int32_t)sim->cityPopLast);
}

/* ------------------------------------------------------------------ */
/* Seccion 10: nucleo de la simulacion (simulate.cpp)                  */
/* ------------------------------------------------------------------ */

/**
 * Casos de las valvulas de demanda (seccion 10.1).
 *
 * Las combinaciones de poblacion cubren los tres caminos de `setValves()`:
 * sin residentes (todo a cero), ciudad pequena y ciudad grande. Los topes
 * (`caps`) son una mascara de bits: bit 0 = `resCap`, bit 1 = `comCap`,
 * bit 2 = `indCap`.
 */
static const struct {
    int32_t res_pop;
    int32_t com_pop;
    int32_t ind_pop;
    int32_t total_pop;
    int32_t res_valve;
    int32_t com_valve;
    int32_t ind_valve;
    int32_t game_level;
    int32_t city_tax;
    int32_t caps;
    float  external_market;
} sim_valve_cases[] = {
    {    0,    0,    0,     0,     0,    0,    0, 0, 7, 0, 6.75f },
    {  100,   50,   40,   190,  1000,  800,  600, 1, 7, 0, 6.0f },
    { 1000,  800,  600,  2400,  2000, 1500, 1500, 2, 7, 0, 6.0f },
    { 8000, 4000, 3000, 15000,  1000,  800,  600, 0, 0, 7, 6.0f }
};

/**
 * Casos del censo (seccion 10.2).
 *
 * El primer caso tiene mas hospitales de los que necesita la poblacion
 * (`needHospital = -1`) y mas iglesias (`needChurch = -1`); el segundo tiene
 * exactamente los justos (`needHospital = 0`, `needChurch = 0`).
 */
static const struct {
    int32_t res_pop;
    int32_t com_pop;
    int32_t ind_pop;
    int32_t total_pop;
    int32_t hospital_pop;
    int32_t church_pop;
    int32_t faith;
    int32_t crime_average;
    int32_t pollution_average;
    int32_t cash_flow;
    int32_t crime_ramp;
    int32_t pollution_ramp;
} sim_census_cases[] = {
    { 1000, 500, 300, 1800, 2, 10, 3, 50, 30, -200, 40, 20 },
    {  400, 200, 100,  700, 1,  1, 0,  0,  0, 1000,  0,  0 }
};

/**
 * Casos de los impuestos (seccion 10.3).
 *
 * El primero es una ciudad con poblacion (se reparte el presupuesto); el
 * segundo es una ciudad vacia (la rama "no vive nadie aqui", que solo
 * reinicia los efectos de financiacion).
 */
static const struct {
    int32_t total_pop;
    int32_t land_value_average;
    int32_t city_tax_average;
    int32_t road_total;
    int32_t rail_total;
    int32_t police_station_pop;
    int32_t fire_station_pop;
    int32_t total_funds;
    int32_t tax_fund;
    int32_t road_spend;
    int32_t police_spend;
    int32_t fire_spend;
} sim_tax_cases[] = {
    { 1000, 50, 336, 40, 10, 3, 2, 5000, 100, 10, 50, 100 },
    {    0, 50, 100, 10,  5, 1, 1, 2000,  50,  3,  7,  11 }
};

/**
 * Prepara los contadores del censo (seccion 10.2).
 */
static void sim_setup_census(Micropolis *sim, size_t c)
{
    sim->resPop = (short)sim_census_cases[c].res_pop;
    sim->comPop = (short)sim_census_cases[c].com_pop;
    sim->indPop = (short)sim_census_cases[c].ind_pop;
    sim->totalPop = (short)sim_census_cases[c].total_pop;
    sim->hospitalPop = (short)sim_census_cases[c].hospital_pop;
    sim->churchPop = (short)sim_census_cases[c].church_pop;
    sim->faith = (short)sim_census_cases[c].faith;
    sim->crimeAverage = (short)sim_census_cases[c].crime_average;
    sim->pollutionAverage = (short)sim_census_cases[c].pollution_average;
    sim->cashFlow = (short)sim_census_cases[c].cash_flow;
    sim->crimeRamp = (short)sim_census_cases[c].crime_ramp;
    sim->pollutionRamp = (short)sim_census_cases[c].pollution_ramp;
}

/**
 * Rellena los historiales con un patron determinista (seccion 10.2).
 *
 * OJO: los historiales se reservan con `malloc` (`Micropolis::newPtr()`,
 * stubs.cpp:186), de modo que su contenido inicial es INDETERMINADO. Para
 * que la comparacion sea reproducible hay que rellenar las 240 muestras que
 * leen `take10Census()` (indices 0..118) y `take120Census()` (120..238).
 */
static void sim_fill_history(Micropolis *sim)
{
    int x;

    for (x = 0; x < 240; x++) {
        sim->resHist[x] = (short)((x * 3) % 200);
        sim->comHist[x] = (short)((x * 5) % 150);
        sim->indHist[x] = (short)((x * 7) % 100);
        sim->crimeHist[x] = (short)((x * 11) % 90);
        sim->pollutionHist[x] = (short)((x * 13) % 80);
        sim->moneyHist[x] = (short)((x * 17) % 200);
    }

    /* Valores concretos para que los maximos de las graficas no sean
     * triviales y para que `setValves()` tenga historia que leer. */
    sim->resHist[1] = 50;
    sim->comHist[1] = 40;
    sim->indHist[1] = 30;
    sim->resHist[60] = 300;
    sim->comHist[60] = 200;
    sim->indHist[60] = 100;
    sim->resHist[150] = 500;
    sim->comHist[150] = 400;
    sim->indHist[150] = 250;
}

/**
 * Imprime el estado de las valvulas de demanda (seccion 10.1).
 */
static void print_valve_state(const char *name, const Micropolis *sim)
{
    printf("%s_res_valve=%d\n", name, (int32_t)sim->resValve);
    printf("%s_com_valve=%d\n", name, (int32_t)sim->comValve);
    printf("%s_ind_valve=%d\n", name, (int32_t)sim->indValve);
    printf("%s_total_pop=%d\n", name, (int32_t)sim->totalPop);
    printf("%s_total_pop_last=%d\n", name, (int32_t)sim->totalPopLast);
    printf("%s_res_cap=%d\n", name, (int32_t)sim->resCap);
    printf("%s_com_cap=%d\n", name, (int32_t)sim->comCap);
    printf("%s_ind_cap=%d\n", name, (int32_t)sim->indCap);
    printf("%s_valve_flag=%d\n", name, (int32_t)sim->valveFlag);
    printf("%s_external_market=0x%08x\n", name,
           (uint32_t)float_bits(sim->externalMarket));
    printf("%s_misc1=%d\n", name, (int32_t)sim->miscHist[1]);
    printf("%s_misc2=%d\n", name, (int32_t)sim->miscHist[2]);
    printf("%s_misc3=%d\n", name, (int32_t)sim->miscHist[3]);
    printf("%s_misc4=%d\n", name, (int32_t)sim->miscHist[4]);
    printf("%s_misc5=%d\n", name, (int32_t)sim->miscHist[5]);
    printf("%s_misc6=%d\n", name, (int32_t)sim->miscHist[6]);
    printf("%s_misc7=%d\n", name, (int32_t)sim->miscHist[7]);
    printf("%s_misc12=%d\n", name, (int32_t)sim->miscHist[12]);
    printf("%s_misc13=%d\n", name, (int32_t)sim->miscHist[13]);
    printf("%s_misc14=%d\n", name, (int32_t)sim->miscHist[14]);
    printf("%s_misc15=%d\n", name, (int32_t)sim->miscHist[15]);
    printf("%s_misc16=%d\n", name, (int32_t)sim->miscHist[16]);
    printf("%s_misc17=%d\n", name, (int32_t)sim->miscHist[17]);
}

/**
 * Imprime el estado del censo (seccion 10.2).
 */
static void print_census_state(const char *name, const Micropolis *sim)
{
    printf("%s_res_pop=%d\n", name, (int32_t)sim->resPop);
    printf("%s_com_pop=%d\n", name, (int32_t)sim->comPop);
    printf("%s_ind_pop=%d\n", name, (int32_t)sim->indPop);
    printf("%s_total_pop=%d\n", name, (int32_t)sim->totalPop);
    printf("%s_road_total=%d\n", name, (int32_t)sim->roadTotal);
    printf("%s_rail_total=%d\n", name, (int32_t)sim->railTotal);
    printf("%s_fire_pop=%d\n", name, (int32_t)sim->firePop);
    printf("%s_hospital_pop=%d\n", name, (int32_t)sim->hospitalPop);
    printf("%s_church_pop=%d\n", name, (int32_t)sim->churchPop);
    printf("%s_police_station_pop=%d\n", name,
           (int32_t)sim->policeStationPop);
    printf("%s_fire_station_pop=%d\n", name, (int32_t)sim->fireStationPop);
    printf("%s_stadium_pop=%d\n", name, (int32_t)sim->stadiumPop);
    printf("%s_coal_power_pop=%d\n", name, (int32_t)sim->coalPowerPop);
    printf("%s_nuclear_power_pop=%d\n", name, (int32_t)sim->nuclearPowerPop);
    printf("%s_seaport_pop=%d\n", name, (int32_t)sim->seaportPop);
    printf("%s_airport_pop=%d\n", name, (int32_t)sim->airportPop);
    printf("%s_powered_zone_count=%d\n", name,
           (int32_t)sim->poweredZoneCount);
    printf("%s_unpowered_zone_count=%d\n", name,
           (int32_t)sim->unpoweredZoneCount);
    printf("%s_power_stack_pointer=%d\n", name,
           (int32_t)sim->powerStackPointer);
    printf("%s_fire_station_map=%016llx\n", name,
           (unsigned long long)hash_map(sim->fireStationMap));
    printf("%s_police_station_map=%016llx\n", name,
           (unsigned long long)hash_map(sim->policeStationMap));
    /* Los mapas de efecto NO se limpian (simulate.cpp:699 y 701). */
    printf("%s_fire_station_effect_map=%016llx\n", name,
           (unsigned long long)hash_map(sim->fireStationEffectMap));
    printf("%s_police_station_effect_map=%016llx\n", name,
           (unsigned long long)hash_map(sim->policeStationEffectMap));
}

/**
 * Imprime el estado de los histogramas tras el censo (seccion 10.2).
 */
static void print_census_graphs(const char *name, const Micropolis *sim)
{
    printf("%s_res_hist0=%d\n", name, (int32_t)sim->resHist[0]);
    printf("%s_com_hist0=%d\n", name, (int32_t)sim->comHist[0]);
    printf("%s_ind_hist0=%d\n", name, (int32_t)sim->indHist[0]);
    printf("%s_crime_hist0=%d\n", name, (int32_t)sim->crimeHist[0]);
    printf("%s_pollution_hist0=%d\n", name, (int32_t)sim->pollutionHist[0]);
    printf("%s_money_hist0=%d\n", name, (int32_t)sim->moneyHist[0]);
    printf("%s_graph10_max=%d\n", name, (int32_t)sim->graph10Max);
    printf("%s_need_hospital=%d\n", name, (int32_t)sim->needHospital);
    printf("%s_need_church=%d\n", name, (int32_t)sim->needChurch);
    printf("%s_crime_ramp=%d\n", name, (int32_t)sim->crimeRamp);
    printf("%s_pollution_ramp=%d\n", name, (int32_t)sim->pollutionRamp);
    printf("%s_res_hist120=%d\n", name, (int32_t)sim->resHist[120]);
    printf("%s_com_hist120=%d\n", name, (int32_t)sim->comHist[120]);
    printf("%s_ind_hist120=%d\n", name, (int32_t)sim->indHist[120]);
    printf("%s_graph120_max=%d\n", name, (int32_t)sim->graph120Max);
}

/**
 * Imprime el estado de los impuestos (seccion 10.3).
 */
static void print_tax_state(const char *name, const Micropolis *sim)
{
    printf("%s_tax_fund=%d\n", name, (int32_t)sim->taxFund);
    printf("%s_road_fund=%d\n", name, (int32_t)sim->roadFund);
    printf("%s_police_fund=%d\n", name, (int32_t)sim->policeFund);
    printf("%s_fire_fund=%d\n", name, (int32_t)sim->fireFund);
    printf("%s_cash_flow=%d\n", name, (int32_t)sim->cashFlow);
    printf("%s_city_tax_average=%d\n", name, (int32_t)sim->cityTaxAverage);
    printf("%s_total_funds=%d\n", name, (int32_t)sim->totalFunds);
    printf("%s_road_value=%d\n", name, (int32_t)sim->roadValue);
    printf("%s_police_value=%d\n", name, (int32_t)sim->policeValue);
    printf("%s_fire_value=%d\n", name, (int32_t)sim->fireValue);
    printf("%s_must_draw_budget=%d\n", name, (int32_t)sim->mustDrawBudget);
}

/**
 * Hash de un fichero (para comparar el resultado de `saveFile()`).
 *
 * @param path Ruta del fichero.
 * @return Hash FNV-1a de 64 bits, o 0 si no se pudo abrir.
 */
static uint64_t hash_file(const char *path)
{
    uint64_t h = fnv_init();
    unsigned char buf[4096];
    size_t n;
    FILE *f = fopen(path, "rb");

    if (f == NULL) {
        return 0;
    }

    while ((n = fread(buf, 1, sizeof(buf), f)) > 0) {
        size_t i;
        for (i = 0; i < n; i++) {
            h = fnv_add_u64(h, (uint64_t)buf[i]);
        }
    }

    fclose(f);
    return h;
}

/**
 * Pone a cero el estado que el upstream deja SIN INICIALIZAR.
 *
 * QUIRK DEL UPSTREAM: `initMapArrays()` (allocate.cpp:89-95) reserva los
 * historiales con `newPtr(HISTORY_LENGTH)`, y `newPtr()` (stubs.cpp:186) es
 * `malloc(size)` en BYTES: cada historial ocupa 480 bytes = 240 `short`, no
 * 480 elementos. Como `initSimMemory()` pone a cero los indices 0..239, el
 * historial queda COMPLETAMENTE inicializado y no hay basura.
 *
 * Lo que SI queda sin inicializar son `tempMap1`, `tempMap2` y `tempMap3`:
 * `init()` limpia 13 mapas pero no esos tres, y sus arrays son POD dentro
 * del objeto, asi que su contenido es basura de heap. Eso hace que la
 * REFERENCIA sea NO DETERMINISTA (10 de cada 25 ejecuciones dan una salida
 * distinta), mientras que el port (que usa `calloc`) siempre da la misma.
 *
 * Para que la comparacion sea significativa, el harness limpia esos tres
 * mapas en el lado C++ antes de simular. No afecta al motor: solo fija el
 * punto de partida, que en el upstream es indefinido.
 */
static void ref_zero_uninitialized(Micropolis *s)
{
    s->tempMap1.clear();
    s->tempMap2.clear();
    s->tempMap3.clear();
}

/**
 * Pone a cero los historiales de la ciudad.
 *
 * QUIRK DEL UPSTREAM: `initMapArrays()` (allocate.cpp:75-96) reserva los
 * historiales con `newPtr()`, que es `malloc()` (stubs.cpp:186): su contenido
 * es BASURA DE HEAP hasta que `initSimMemory()` (simulate.cpp:389-422) los
 * pone a cero. `initSimMemory()` solo se llama desde `doSimInit()` cuando
 * `initSimLoad == 2` (ciudad NUEVA), y el harness llama a `generateMap(int)`
 * a secas, que NO esa ruta: los historiales se quedan sin inicializar.
 *
 * En una partida real nunca pasa: `generateSomeCity()` deja `initSimLoad = 2`
 * y `doSimInit()` los inicializa (`resHist`/`comHist`/`indHist`/`crimeHist`/
 * `pollutionHist` a 0 y `moneyHist` a 128).
 *
 * El port reserva los historiales con `calloc()`, asi que siempre estan a
 * cero. Para que la comparacion sea significativa, el harness los pone a
 * cero tambien en el lado C++. No afecta al motor: solo fija el punto de
 * partida, que en el upstream es indefinido.
 */
static void ref_zero_histories(Micropolis *s)
{
    memset(s->resHist, 0, sizeof(short) * (HISTORY_LENGTH / sizeof(short)));
    memset(s->comHist, 0, sizeof(short) * (HISTORY_LENGTH / sizeof(short)));
    memset(s->indHist, 0, sizeof(short) * (HISTORY_LENGTH / sizeof(short)));
    memset(s->crimeHist, 0, sizeof(short) * (HISTORY_LENGTH / sizeof(short)));
    memset(s->pollutionHist, 0,
           sizeof(short) * (HISTORY_LENGTH / sizeof(short)));
    memset(s->moneyHist, 0, sizeof(short) * (HISTORY_LENGTH / sizeof(short)));
    memset(s->miscHist, 0,
           sizeof(short) * (MISC_HISTORY_LENGTH / sizeof(short)));
}

int main(int argc, char **argv)
{
    Micropolis *sim;
    int seed = 12345;
    uint64_t h;
    int i;
    int x, y;

    if (argc > 1) {
        seed = atoi(argv[1]);
    }

    sim = new Micropolis();
    if (sim == NULL) {
        fprintf(stderr, "No se pudo crear el simulador\n");
        return 2;
    }

    /* --- 1. Paridad del generador pseudoaleatorio --- */
    sim->seedRandom(seed);
    h = fnv_init();
    for (i = 0; i < 1000; i++) {
        h = fnv_add_u64(h, (uint64_t)(uint32_t)sim->getRandom16());
    }
    printf("rng=%016llx\n", (unsigned long long)h);

    /* --- 2. Paridad de get_random en varios rangos --- */
    sim->seedRandom(seed);
    h = fnv_init();
    for (i = 0; i < 500; i++) {
        h = fnv_add_u64(h, (uint64_t)(uint16_t)sim->getRandom((short)119));
    }
    printf("rng_range=%016llx\n", (unsigned long long)h);

    /* --- 3. Paridad de la generacion del terreno --- */
    sim->generateMap(seed);
    h = fnv_init();
    for (x = 0; x < WORLD_W; x++) {
        for (y = 0; y < WORLD_H; y++) {
            h = fnv_add_u64(h, (uint64_t)sim->map[x][y]);
        }
    }
    printf("map=%016llx\n", (unsigned long long)h);

    /* --- 4. Paridad de otros contadores de estado ---
     *
     * Se imprimen campo a campo (no un hash) para que una divergencia
     * apunte directamente al contador responsable. */
    printf("phase_cycle=%d\n", (int32_t)sim->phaseCycle);
    printf("sim_cycle=%d\n", (int32_t)sim->simCycle);
    printf("speed_cycle=%d\n", (int32_t)sim->speedCycle);
    printf("city_time=%d\n", (int32_t)sim->cityTime);
    printf("next_random=%u\n", (uint32_t)sim->nextRandom);
    printf("total_funds=%d\n", (int32_t)sim->totalFunds);
    printf("city_tax=%d\n", (int32_t)sim->cityTax);
    printf("city_tax_average=%d\n", (int32_t)sim->cityTaxAverage);
    printf("res_pop=%d\n", (int32_t)sim->resPop);
    printf("com_pop=%d\n", (int32_t)sim->comPop);
    printf("ind_pop=%d\n", (int32_t)sim->indPop);
    printf("total_pop=%d\n", (int32_t)sim->totalPop);
    printf("game_level=%d\n", (int32_t)sim->gameLevel);
    printf("scenario=%d\n", (int32_t)sim->scenario);
    printf("sim_speed=%d\n", (int32_t)sim->simSpeed);
    printf("init_sim_load=%d\n", (int32_t)sim->initSimLoad);
    printf("do_initial_eval=%d\n", (int32_t)sim->doInitialEval);

    /* --- 5. Paridad de los modulos de escaneo ---
     *
     * Se llaman los escaneres directamente (no el ciclo de 16 fases) para
     * aislar el modulo portado. */
    sim->generateMap(seed);
    sim->populationDensityScan();
    sim->crimeScan();
    sim->pollutionTerrainLandValueScan();
    sim->fireAnalysis();

    printf("map_population=%016llx\n",
           (unsigned long long)hash_map(sim->populationDensityMap));
    printf("map_traffic=%016llx\n",
           (unsigned long long)hash_map(sim->trafficDensityMap));
    printf("map_pollution=%016llx\n",
           (unsigned long long)hash_map(sim->pollutionDensityMap));
    printf("map_landvalue=%016llx\n",
           (unsigned long long)hash_map(sim->landValueMap));
    printf("map_crime=%016llx\n",
           (unsigned long long)hash_map(sim->crimeRateMap));
    printf("map_terrain=%016llx\n",
           (unsigned long long)hash_map(sim->terrainDensityMap));

    /* --- 6. Paridad del desarrollo de zonas ---
     *
     * Se coloca una zona residencial 3x3 sobre un mapa limpio y se desarrolla
     * con `doZone()`. Las valvulas de demanda se fijan a mano para que el
     * resultado no dependa del ciclo de 16 fases (que aun no esta portado). */
    sim->clearMap();
    {
        Position zp(60, 50);
        bool placed = sim->zonePlop(zp, RESBASE);
        int i, j;

        /* Valor del terreno en la zona: sin el, `doZone()` no desarrolla nada
         * y la comparacion no ejercitaria el crecimiento. */
        for (i = -1; i <= 1; i++) {
            for (j = -1; j <= 1; j++) {
                sim->landValueMap.worldSet(60 + i, 50 + j, 100);
                /* Una zona sin electricidad NO crece (`zscore = -500`), asi
                 * que hay que conectarla para ejercitar el crecimiento. */
                sim->powerGridMap.worldSet(60 + i, 50 + j, 1);
            }
        }

        sim->resValve = 1000;
        printf("zone_pwr_before=%d\n",
               (int32_t)sim->powerGridMap.worldGet(60, 50));
        sim->doZone(zp);

        printf("zone_placed=%d\n", placed ? 1 : 0);
        printf("map_zones=%016llx\n", (unsigned long long)hash_tiles(sim));
        printf("zone_res_pop=%d\n", (int32_t)sim->resPop);
        printf("zone_total_pop=%d\n", (int32_t)sim->totalPop);

        /* Volcado del vecindario para localizar divergencias concretas. */
        printf("zone_neigh=");
        for (i = -1; i <= 1; i++) {
            for (j = -1; j <= 1; j++) {
                printf("%04x,", sim->map[60 + i][50 + j]);
            }
        }
        printf("\n");
    }

    /* --- 7. Evaluacion y presupuesto ---
     *
     * Cada bloque usa un simulador NUEVO: la evaluacion depende de valores
     * de estado que `cityEvaluation()`/`evalInit()` modifican (por ejemplo
     * `cityPop`, que `doPopNum()` usa como "poblacion anterior"), asi que
     * reutilizar el simulador de las secciones 1..6 contaminaria la
     * comparacion. */

    /* --- 7.0 Estado inicial (simulador recien creado, sin sembrar) --- */
    {
        Micropolis *s = new Micropolis();

        print_init_state(s);

        delete s;
    }

    /* --- 7.1 evalInit() --- */
    {
        Micropolis *s = new Micropolis();

        s->evalInit();

        printf("evalinit_class=%d\n", (int32_t)s->cityClass);
        printf("evalinit_score=%d\n", (int32_t)s->cityScore);
        printf("evalinit_scoredelta=%d\n", (int32_t)s->cityScoreDelta);
        printf("evalinit_yes=%d\n", (int32_t)s->cityYes);
        printf("evalinit_pop=%d\n", (int32_t)s->cityPop);
        printf("evalinit_popdelta=%d\n", (int32_t)s->cityPopDelta);
        printf("evalinit_value=%d\n", (int32_t)s->cityAssessedValue);
        print_short_list("evalinit_votes", s->problemVotes, PROBNUM);
        print_short_list("evalinit_order", s->problemOrder,
                         CVP_PROBLEM_COMPLAINTS);

        delete s;
    }

    /* --- 7.2 cityEvaluation() sin poblacion (rama determinista) --- */
    {
        Micropolis *s = new Micropolis();

        s->totalPop = 0;
        s->cityEvaluation();

        printf("evalempty_class=%d\n", (int32_t)s->cityClass);
        printf("evalempty_score=%d\n", (int32_t)s->cityScore);
        printf("evalempty_yes=%d\n", (int32_t)s->cityYes);
        printf("evalempty_pop=%d\n", (int32_t)s->cityPop);
        printf("evalempty_popdelta=%d\n", (int32_t)s->cityPopDelta);
        printf("evalempty_value=%d\n", (int32_t)s->cityAssessedValue);
        print_short_list("evalempty_votes", s->problemVotes, PROBNUM);
        print_short_list("evalempty_order", s->problemOrder,
                         CVP_PROBLEM_COMPLAINTS);

        delete s;
    }

    /* --- 7.3 Ruta manual de evaluacion --- */
    {
        Micropolis *s = new Micropolis();
        short problemTable[PROBNUM + 1];
        int z;

        setup_evaluation(s, seed);

        /* Tabla local de 11 elementos a cero: el indice 10 es el que el
         * upstream lee "fuera de rango" y aqui vale 0. */
        memset(problemTable, 0, sizeof(problemTable));

        s->getAssessedValue();
        s->doPopNum();
        s->doProblems(problemTable);
        s->getScore(problemTable);
        s->doVotes();

        printf("eval_class=%d\n", (int32_t)s->cityClass);
        printf("eval_pop=%d\n", (int32_t)s->cityPop);
        printf("eval_popdelta=%d\n", (int32_t)s->cityPopDelta);
        printf("eval_value=%d\n", (int32_t)s->cityAssessedValue);
        printf("eval_score=%d\n", (int32_t)s->cityScore);
        printf("eval_scoredelta=%d\n", (int32_t)s->cityScoreDelta);
        printf("eval_yes=%d\n", (int32_t)s->cityYes);
        printf("eval_traffic=%d\n", (int32_t)s->trafficAverage);
        print_short_list("eval_votes", s->problemVotes, PROBNUM);
        print_short_list("eval_order", s->problemOrder, CVP_PROBLEM_COMPLAINTS);
        printf("eval_next_random=%u\n", (uint32_t)s->nextRandom);

        /* --- 7.4 Presupuesto: tres escenarios --- */

        /* Escenario A: financiacion completa. */
        {
            Micropolis *b = new Micropolis();

            setup_budget(b, 5000, 12000);
            b->doBudgetNow(false);
            print_budget_state("budget_a", b);

            delete b;
        }

        /* Escenario B: fondos insuficientes (rama `goto noMoney` y
         * re-escalado de porcentajes). */
        {
            Micropolis *b = new Micropolis();

            setup_budget(b, 100, 1000);
            b->doBudgetNow(false);
            print_budget_state("budget_b", b);

            delete b;
        }

        /* Escenario C: peticion desde el menu (no se gastan fondos). */
        {
            Micropolis *b = new Micropolis();

            setup_budget(b, 5000, 12000);
            b->doBudgetNow(true);
            print_budget_state("budget_c", b);

            delete b;
        }

        /* --- 7.5 Consulta de los problemas --- */
        printf("eval_count_problems=%d\n", s->countProblems());
        for (z = 0; z < CVP_PROBLEM_COMPLAINTS; z++) {
            printf("eval_problem_number_%d=%d\n", z,
                   s->getProblemNumber(z));
            printf("eval_problem_votes_%d=%d\n", z,
                   s->getProblemVotes(z));
        }

        delete s;
    }

    /* --- 8. Herramientas del jugador (tool.cpp / connect.cpp) ---
     *
     * Cada bloque usa un simulador NUEVO: las herramientas modifican el
     * mapa, los fondos y el PRNG, asi que reutilizar un simulador
     * contaminaria la comparacion.
     *
     * El lado C (tests/diff_test.c) imprime EXACTAMENTE las mismas lineas,
     * en el mismo orden y con el mismo formato. */

    /* --- 8.1 Una prueba por herramienta ---
     *
     * Se usa `totalFunds = 50000` para que el camino "sin dinero" no
     * interrumpa la prueba: `doTool()` llama a `modifyIfEnoughFunding()`,
     * que gasta el coste solo si hay fondos. */
    {
        static const struct {
            const char *name;
            EditingTool tool;
        } tools[] = {
            { "residential",  TOOL_RESIDENTIAL  },
            { "commercial",   TOOL_COMMERCIAL   },
            { "industrial",   TOOL_INDUSTRIAL   },
            { "firestation",  TOOL_FIRESTATION  },
            { "policestation", TOOL_POLICESTATION },
            { "query",        TOOL_QUERY        },
            { "wire",         TOOL_WIRE         },
            { "bulldozer",    TOOL_BULLDOZER    },
            { "railroad",     TOOL_RAILROAD     },
            { "road",         TOOL_ROAD         },
            { "stadium",      TOOL_STADIUM      },
            { "park",         TOOL_PARK         },
            { "seaport",      TOOL_SEAPORT      },
            { "coalpower",    TOOL_COALPOWER    },
            { "nuclearpower", TOOL_NUCLEARPOWER },
            { "airport",      TOOL_AIRPORT      },
            { "network",      TOOL_NETWORK      },
            { "water",        TOOL_WATER        },
            { "land",         TOOL_LAND         },
            { "forest",       TOOL_FOREST       }
        };
        size_t t;

        for (t = 0; t < sizeof(tools) / sizeof(tools[0]); t++) {
            Micropolis *s = tool_sim_new(seed);
            char name[64];
            int32_t result;

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->totalFunds = 50000;

            result = (int32_t)s->doTool(tools[t].tool, 60, 50);

            sprintf(name, "tool_%s", tools[t].name);
            print_tool_result(stdout, name, s, result);

            delete s;
        }
    }

    /* --- 8.2 Arrastre de carretera (camino general con sub-pasos) --- */
    {
        Micropolis *s = tool_sim_new(seed);

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->totalFunds = 50000;

        s->toolDrag(TOOL_ROAD, 40, 40, 60, 50);

        print_tool_state(stdout, "drag_road", s);

        delete s;
    }

    /* --- 8.3 Arrastre horizontal de via --- */
    {
        Micropolis *s = tool_sim_new(seed);

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->totalFunds = 50000;

        s->toolDrag(TOOL_RAILROAD, 40, 55, 60, 55);

        print_tool_state(stdout, "drag_rail", s);

        delete s;
    }

    /* --- 8.4 Arrastre vertical de linea electrica --- */
    {
        Micropolis *s = tool_sim_new(seed);

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->totalFunds = 50000;

        s->toolDrag(TOOL_WIRE, 50, 40, 50, 55);

        print_tool_state(stdout, "drag_wire", s);

        delete s;
    }

    /* --- 8.5 Bulldozer sobre una zona colocada a mano --- */
    {
        Micropolis *s = tool_sim_new(seed);
        Position zp(60, 50);
        bool placed;
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->totalFunds = 50000;

        placed = s->zonePlop(zp, RESBASE);

        result = (int32_t)s->doTool(TOOL_BULLDOZER, 60, 50);

        printf("bulldozer_zone_placed=%d\n", placed ? 1 : 0);
        print_tool_result(stdout, "bulldozer_zone", s, result);

        delete s;
    }

    /* --- 8.6 Bulldozer sobre una carretera ---
     *
     * El tile es el que escribe `layRoad()` (connect.cpp:269): `layDoze()`
     * (connect.cpp:211) lo convierte en DIRT y cuesta 1. */
    {
        Micropolis *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->totalFunds = 50000;

        s->map[60][50] = ROADS | BULLBIT | BURNBIT;

        result = (int32_t)s->doTool(TOOL_BULLDOZER, 60, 50);

        print_tool_result(stdout, "bulldozer_road", s, result);

        delete s;
    }

    /* --- 8.7 Bulldozer sobre un puente (rama del agua) ---
     *
     * `layDoze()` (connect.cpp:222) convierte los puentes en RIVER: es la
     * unica rama que devuelve agua en vez de tierra. */
    {
        Micropolis *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->totalFunds = 50000;

        s->map[60][50] = HBRIDGE | BULLBIT;

        result = (int32_t)s->doTool(TOOL_BULLDOZER, 60, 50);

        print_tool_result(stdout, "bulldozer_bridge", s, result);

        delete s;
    }

    /* --- 8.8 Carretera sobre el agua con una carretera al lado ---
     *
     * `layRoad()` (connect.cpp:272) busca una carretera o un rail en los
     * cuatro vecinos y, si la hay, construye un puente vertical (VBRIDGE) con
     * coste 50 en vez de 10. */
    {
        Micropolis *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->totalFunds = 50000;

        s->map[60][49] = ROADS | BULLBIT | BURNBIT;
        s->map[60][50] = RIVER;

        result = (int32_t)s->doTool(TOOL_ROAD, 60, 50);

        print_tool_result(stdout, "road_bridge", s, result);

        delete s;
    }

    /* --- 8.9 Edificios sobre terreno limpio ---
     *
     * El terreno generado no es plano, asi que aqui se limpia el solar antes
     * de construir. Asi se ejercita de verdad `putBuilding()`
     * (tool.cpp:609), el bit `ZONEBIT` del centro, el bit `ANIMBIT` de la
     * central nuclear (tool.cpp:1249) y `checkBorder()` (tool.cpp:567).
     *
     * Cubre el edificio grande de 6x6 (aeropuerto) y el de 4x4 (estadio)
     * que pide el enunciado, y ademas las zonas de 3x3 y el resto de
     * edificios de 4x4. */
    {
        static const struct {
            const char *name;
            EditingTool tool;
            int size_x;
            int size_y;
        } buildings[] = {
            { "residential",  TOOL_RESIDENTIAL,  3, 3 },
            { "commercial",   TOOL_COMMERCIAL,   3, 3 },
            { "industrial",   TOOL_INDUSTRIAL,   3, 3 },
            { "firestation",  TOOL_FIRESTATION,  3, 3 },
            { "policestation", TOOL_POLICESTATION, 3, 3 },
            { "stadium",      TOOL_STADIUM,      4, 4 },
            { "seaport",      TOOL_SEAPORT,      4, 4 },
            { "coalpower",    TOOL_COALPOWER,    4, 4 },
            { "nuclearpower", TOOL_NUCLEARPOWER, 4, 4 },
            { "airport",      TOOL_AIRPORT,      6, 6 }
        };
        size_t t;

        for (t = 0; t < sizeof(buildings) / sizeof(buildings[0]); t++) {
            Micropolis *s = tool_sim_new(seed);
            char name[64];
            int32_t result;

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->totalFunds = 50000;

            tool_clear_site(s, 59, 49, buildings[t].size_x,
                            buildings[t].size_y);

            result = (int32_t)s->doTool(buildings[t].tool, 60, 50);

            sprintf(name, "clean_%s", buildings[t].name);
            print_tool_result(stdout, name, s, result);

            delete s;
        }
    }

    /* --- 8.10 Caso "need bulldoze" sobre una zona ---
     *
     * Se ensucia la esquina del solar con un tile de carretera (66): no es
     * DIRT y `tally()` (tool.cpp:527) no lo puede nivelar, asi que
     * `prepareBuildingSite()` (tool.cpp:649) devuelve TOOLRESULT_NEED_BULLDOZE
     * y el mapa NO se modifica. */
    {
        Micropolis *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->totalFunds = 50000;

        s->map[59][49] = ROADS;

        result = (int32_t)s->doTool(TOOL_RESIDENTIAL, 60, 50);

        print_tool_result(stdout, "needbulldoze_zone", s, result);

        delete s;
    }

    /* --- 8.11 Caso "need bulldoze" sobre un edificio grande --- */
    {
        Micropolis *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->totalFunds = 50000;

        s->map[59][49] = ROADS;

        result = (int32_t)s->doTool(TOOL_AIRPORT, 60, 50);

        print_tool_result(stdout, "needbulldoze_airport", s, result);

        delete s;
    }

    /* --- 8.12 Caso "sin dinero" ---
     *
     * `doTool()` (tool.cpp:1477) solo aplica los efectos si hay fondos
     * suficientes; si no, devuelve TOOLRESULT_NO_MONEY (-2) y el mapa no
     * cambia. */
    {
        Micropolis *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->totalFunds = 0;

        result = (int32_t)s->doTool(TOOL_ROAD, 60, 50);

        print_tool_result(stdout, "nomoney_road", s, result);

        delete s;
    }

    /* --- 8.13 Extension del port: iglesia y hospital ---
     *
     * `MP_TOOL_CHURCH` y `MP_TOOL_HOSPITAL` NO existen en el upstream, asi
     * que el lado C++ no imprime ninguna linea `toolext_`: son una
     * extension del port y no se pueden comparar con la referencia. El
     * lado C las prueba sobre terreno limpio y sobre el terreno generado,
     * y las escribe en la STDERR para no romper la comparacion byte a byte
     * de la STDOUT. */

    /* --- 9. Red electrica, avisos, escenarios e inundacion ---
     *
     * Esta seccion compara los tres modulos portados en este lote:
     * `power.cpp` (escaneo de la red electrica), `message.cpp` (avisos,
     * crecimiento y puntuacion de escenarios) y `doFlood()` de
     * `disasters.cpp`.
     *
     * El lado C (tests/diff_test.c) imprime EXACTAMENTE las mismas lineas,
     * en el mismo orden y con el mismo formato. */

    /* --- 9.1 Escaneo de la red electrica (power.cpp) --- */
    {
        Micropolis *s = msg_sim_new();
        Position zp;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->generateMap(seed);
        s->totalFunds = 50000;

        /* El fundido de la central nuclear (`doMeltdown()`, simulate.cpp)
         * todavia no esta portado: se desactivan los desastres para que el
         * caso sea reproducible y comparable. */
        s->enableDisasters = false;

        /* El terreno generado no es plano: se limpian los solares de las dos
         * centrales (4x4 cada una). */
        tool_clear_site(s, 59, 49, 4, 4);
        tool_clear_site(s, 39, 49, 4, 4);

        (void)s->doTool(TOOL_COALPOWER, 60, 50);
        (void)s->doTool(TOOL_NUCLEARPOWER, 40, 50);

        /* El ciclo de simulacion pasa las centrales por `doZone()`: es lo
         * que incrementa `coalPowerPop`/`nuclearPowerPop` y las apila en la
         * pila electrica (igual que `doSpecialZone()` en el original). */
        zp = Position(60, 50);
        s->doZone(zp);

        zp = Position(40, 50);
        s->doZone(zp);

        ref_reset_message_log();
        s->doPowerScan();

        printf("power_grid_map=%016llx\n",
               (unsigned long long)hash_map(s->powerGridMap));
        printf("power_coal_pop=%d\n", (int32_t)s->coalPowerPop);
        printf("power_nuclear_pop=%d\n", (int32_t)s->nuclearPowerPop);
        printf("power_stack_pointer=%d\n", (int32_t)s->powerStackPointer);
        printf("power_total_funds=%d\n", (int32_t)s->totalFunds);
        printf("power_next_random=%u\n", (uint32_t)s->nextRandom);
        printf("power_message_count=%d\n", (int32_t)g_message_count);
        printf("power_message_last=%d\n", (int32_t)g_message_last);

        delete s;
    }

    /* --- 9.2a Avisos: los cuatro valores de `cityTime` del enunciado ---
     *
     * Ninguno de los cuatro cae en una rama del `switch (cityTime & 63)`:
     * sirven para comprobar que el resto del modulo (el calculo de
     * `totalZonePop`, el bloque de escenario y `checkGrowth()`) se comporta
     * igual. */
    {
        static const int times[] = { 3, 17, 33, 49 };
        size_t t;

        for (t = 0; t < sizeof(times) / sizeof(times[0]); t++) {
            Micropolis *s = msg_sim_new();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            msg_setup_common(s);
            s->resZonePop = 30;
            s->comZonePop = 20;
            s->indZonePop = 10;
            s->roadTotal = 40;
            s->railTotal = 10;
            s->resCap = true;
            s->comCap = true;
            s->indCap = true;
            s->cityTime = times[t];

            s->seedRandom(seed);
            ref_reset_message_log();
            s->sendMessages();

            sprintf(name, "msg_t%d", times[t]);
            printf("%s_next_random=%u\n", name, (uint32_t)s->nextRandom);
            printf("%s_total_zone_pop=%d\n", name, (int32_t)s->totalZonePop);
            printf("%s_need_hospital=%d\n", name, (int32_t)s->needHospital);
            printf("%s_need_church=%d\n", name, (int32_t)s->needChurch);
            printf("%s_category_last=%d\n", name, (int32_t)s->categoryLast);
            print_message_state(name, s);

            delete s;
        }
    }

    /* --- 9.2b Avisos: barrido por las 19 ramas del `switch (cityTime & 63)`
     *
     * Cada rama se dispara con su propio montaje:
     *   - `setup` 0: las zonas valen cero (dispara las ramas 1, 5 y 10, que
     *     comparan con `totalZonePop / 4` y `totalZonePop / 8`).
     *   - `setup` 1: 60 residentes en zonas (dispara las ramas 14, 18 y 22, que
     *     exigen `totalZonePop > 10` o `> 50`). */
    {
        static const struct {
            int city_time;
            int setup;
        } cases[] = {
            {  1, 0 }, {  5, 0 }, { 10, 0 },
            { 14, 1 }, { 18, 1 }, { 22, 1 },
            { 26, 0 }, { 28, 0 }, { 30, 0 }, { 32, 0 }, { 35, 0 }, { 42, 0 },
            { 45, 0 }, { 48, 0 }, { 51, 0 }, { 54, 0 }, { 57, 0 }, { 60, 0 },
            { 63, 0 }
        };
        size_t t;

        for (t = 0; t < sizeof(cases) / sizeof(cases[0]); t++) {
            Micropolis *s = msg_sim_new();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            msg_setup_common(s);

            if (cases[t].setup == 1) {
                s->resZonePop = 60;
                s->comZonePop = 0;
                s->indZonePop = 0;
                s->roadTotal = 5;
                s->railTotal = 10;
            } else {
                s->resZonePop = 0;
                s->comZonePop = 0;
                s->indZonePop = 0;
                s->roadTotal = 40;
                s->railTotal = 10;
            }

            s->resCap = false;
            s->comCap = false;
            s->indCap = false;
            s->cityTime = cases[t].city_time;

            s->seedRandom(seed);
            ref_reset_message_log();
            s->sendMessages();

            sprintf(name, "msg_case%d", cases[t].city_time);
            print_message_state(name, s);

            delete s;
        }
    }

    /* --- 9.2c Avisos: `checkGrowth()` (message.cpp:240) ---
     *
     * Con `(cityTime & 3) == 0` y un cambio de clase de ciudad, el motor
     * avisa UNA vez: la segunda llamada ya no avisa porque `categoryLast`
     * coincide. */
    {
        static const int times[] = { 4, 32, 48 };
        size_t t;

        for (t = 0; t < sizeof(times) / sizeof(times[0]); t++) {
            Micropolis *s = msg_sim_new();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            /* Poblacion 20.000 (clase CITY) contra una poblacion anterior de
             * 100 (clase VILLAGE): el motor avisa de que la ciudad ha
             * alcanzado la clase CITY. */
            s->resPop = 1000;
            s->comPop = 0;
            s->indPop = 0;
            s->totalPop = 1000;
            s->cityPopLast = 100;
            s->cityTime = times[t];

            s->seedRandom(seed);
            ref_reset_message_log();
            s->sendMessages();

            sprintf(name, "msg_growth%d", times[t]);
            printf("%s_message_count=%d\n", name, (int32_t)g_message_count);
            printf("%s_message_last=%d\n", name, (int32_t)g_message_last);
            printf("%s_category_last=%d\n", name, (int32_t)s->categoryLast);
            printf("%s_city_pop_last=%d\n", name, (int32_t)s->cityPopLast);

            /* La segunda llamada no debe avisar otra vez. */
            s->sendMessages();
            printf("%s_message_count2=%d\n", name, (int32_t)g_message_count);

            delete s;
        }
    }

    /* --- 9.2d Avisos: las ramas `else` de los topes de crecimiento ---
     *
     * Las ramas 26, 28 y 30 tienen un `else` que pone el tope a 0. Aqui las
     * condiciones NO se cumplen, asi que los topes se ponen a 0 y no hay
     * aviso. */
    {
        static const int times[] = { 26, 28, 30 };
        size_t t;

        for (t = 0; t < sizeof(times) / sizeof(times[0]); t++) {
            Micropolis *s = msg_sim_new();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            msg_setup_common(s);
            s->resPop = 0;
            s->comPop = 0;
            s->indPop = 0;
            s->totalPop = 0;
            s->resZonePop = 0;
            s->comZonePop = 0;
            s->indZonePop = 0;
            s->roadTotal = 40;
            s->railTotal = 10;
            s->resCap = true;
            s->comCap = true;
            s->indCap = true;
            s->cityTime = times[t];

            s->seedRandom(seed);
            ref_reset_message_log();
            s->sendMessages();

            sprintf(name, "msg_else%d", times[t]);
            print_message_state(name, s);

            delete s;
        }
    }

    /* --- 9.3 Puntuacion de escenarios (message.cpp:303) --- */
    {
        static const struct {
            const char *name;
            Scenario scenario;
            CityClass city_class;
            short city_score;
            short city_yes;
            short traffic_average;
            short crime_average;
        } cases[] = {
            { "dullsville_won",    SC_DULLSVILLE,    CC_METROPOLIS, 600, 60,  0,  0 },
            { "dullsville_lost",   SC_DULLSVILLE,    CC_VILLAGE,    100, 10,  0,  0 },
            { "sanfrancisco_won",  SC_SAN_FRANCISCO, CC_METROPOLIS, 600, 60,  0,  0 },
            { "sanfrancisco_lost", SC_SAN_FRANCISCO, CC_CITY,       100, 10,  0,  0 },
            { "hamburg_won",       SC_HAMBURG,       CC_METROPOLIS, 600, 60,  0,  0 },
            { "bern_won",          SC_BERN,          CC_CITY,       600, 60, 70,  0 },
            { "tokyo_won",         SC_TOKYO,         CC_CITY,       600, 60,  0,  0 },
            { "detroit_won",       SC_DETROIT,       CC_CITY,       600, 60,  0, 50 },
            { "boston_won",        SC_BOSTON,        CC_CITY,       600, 60,  0,  0 },
            { "rio_won",           SC_RIO,           CC_CITY,       600, 60,  0,  0 }
        };
        size_t t;

        for (t = 0; t < sizeof(cases) / sizeof(cases[0]); t++) {
            Micropolis *s = msg_sim_new();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->cityYes = cases[t].city_yes;
            s->cityScore = cases[t].city_score;
            s->cityPop = 30000;
            s->cityClass = cases[t].city_class;
            s->scenario = cases[t].scenario;
            s->trafficAverage = cases[t].traffic_average;
            s->crimeAverage = cases[t].crime_average;

            s->seedRandom(seed);
            ref_reset_message_log();
            s->doScenarioScore(cases[t].scenario);

            sprintf(name, "score_%s", cases[t].name);
            printf("%s_message_count=%d\n", name, (int32_t)g_message_count);
            printf("%s_message_last=%d\n", name, (int32_t)g_message_last);
            printf("%s_city_score=%d\n", name, (int32_t)s->cityScore);
            printf("%s_city_yes=%d\n", name, (int32_t)s->cityYes);
            printf("%s_city_class=%d\n", name, (int32_t)s->cityClass);

            delete s;
        }
    }

    /* --- 9.4 Inundacion (disasters.cpp:375) --- */
    {
        static const struct {
            const char *name;
            int flood_count;
            int calls;
            int mixed;
        } cases[] = {
            /* Una sola llamada: la inundacion esta en curso y puede que no
             * alcance a inundar a ningun vecino. */
            { "flood3",  3,  1, 0 },
            /* La inundacion ha terminado: cada llamada convierte el tile
             * central en tierra con un 1/16 de probabilidad. */
            { "flood0",  0, 16, 0 },
            /* Varias llamadas con un vecino de cada tipo inundable (tierra,
             * quemable y bosque): asi se ejercitan las tres ramas. */
            { "flood3x", 3,  8, 1 }
        };
        size_t t;

        for (t = 0; t < sizeof(cases) / sizeof(cases[0]); t++) {

            Micropolis *s = msg_sim_new();
            char name[64];
            Position pos(60, 50);
            int i;

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->clearMap();
            s->map[60][50] = RIVER;

            if (cases[t].mixed) {
                /* (60,51) es quemable y (59,50) es bosque: las otras dos
                 * posiciones vecinas quedan como tierra. */
                s->map[60][51] = ROADS | BURNBIT;
                s->map[59][50] = WOODS5;
            }

            s->floodCount = cases[t].flood_count;

            s->seedRandom(seed);
            ref_reset_message_log();

            for (i = 0; i < cases[t].calls; i++) {
                s->doFlood(pos);
            }

            sprintf(name, "%s", cases[t].name);
            printf("%s_map=%016llx\n", name, (unsigned long long)hash_tiles(s));
            printf("%s_next_random=%u\n", name, (uint32_t)s->nextRandom);
            printf("%s_tiles=%04x,%04x,%04x,%04x,%04x\n", name,
                   s->map[60][50], s->map[60][49], s->map[61][50], s->map[60][51],
                   s->map[59][50]);

            delete s;
        }
    }

    /* --- 10. Nucleo de la simulacion (simulate.cpp) ---
     *
     * Compara las trece funciones portadas de `simulate.cpp`. Cada bloque
     * usa un simulador NUEVO, porque estas funciones mutan el estado (y
     * `setValves()` lee el historial del mes anterior, que `take10Census()`
     * desplaza).
     *
     * El lado C (tests/diff_test.c) imprime EXACTAMENTE las mismas lineas,
     * en el mismo orden y con el mismo formato. */

    /* --- 10.1 Valvulas de demanda (`setValves`, simulate.cpp:546) --- */
    {
        size_t t;

        for (t = 0; t < sizeof(sim_valve_cases) /
                        sizeof(sim_valve_cases[0]); t++) {
            Micropolis *s = new Micropolis();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->resPop = (short)sim_valve_cases[t].res_pop;
            s->comPop = (short)sim_valve_cases[t].com_pop;
            s->indPop = (short)sim_valve_cases[t].ind_pop;
            s->totalPop = (short)sim_valve_cases[t].total_pop;
            s->resValve = (short)sim_valve_cases[t].res_valve;
            s->comValve = (short)sim_valve_cases[t].com_valve;
            s->indValve = (short)sim_valve_cases[t].ind_valve;
            s->gameLevel = (GameLevel)sim_valve_cases[t].game_level;
            s->cityTax = (short)sim_valve_cases[t].city_tax;
            s->resCap = (sim_valve_cases[t].caps & 1) != 0;
            s->comCap = ((sim_valve_cases[t].caps >> 1) & 1) != 0;
            s->indCap = ((sim_valve_cases[t].caps >> 2) & 1) != 0;
            s->externalMarket = sim_valve_cases[t].external_market;
            s->cityClass = CC_CITY;
            s->cityScore = 600;
            s->crimeRamp = 40;
            s->pollutionRamp = 20;
            s->landValueAverage = 50;
            s->crimeAverage = 60;
            s->pollutionAverage = 30;

            /* `setValves()` lee el historial del mes anterior. */
            s->resHist[1] = 50;
            s->comHist[1] = 40;
            s->indHist[1] = 30;

            s->setValves();

            sprintf(name, "valve%d", (int)t);
            print_valve_state(name, s);

            delete s;
        }
    }

    /* --- 10.2 Censo (`clearCensus`, `take10Census`, `take120Census`) --- */
    {
        size_t t;

        for (t = 0; t < sizeof(sim_census_cases) /
                        sizeof(sim_census_cases[0]); t++) {
            Micropolis *s = new Micropolis();
            char name[64];
            int x, y;

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            sim_setup_census(s, t);
            sim_fill_history(s);

            s->roadTotal = 40;
            s->railTotal = 10;
            s->firePop = 5;
            s->policeStationPop = 3;
            s->fireStationPop = 2;
            s->stadiumPop = 1;
            s->coalPowerPop = 1;
            s->nuclearPowerPop = 0;
            s->seaportPop = 0;
            s->airportPop = 1;
            s->poweredZoneCount = 10;
            s->unpoweredZoneCount = 2;
            s->powerStackPointer = 7;

            /* Mapas de bomberos y policia (y sus mapas de efecto, que
             * `clearCensus()` NO limpia). */
            for (x = 0; x < s->fireStationMap.MAP_W; x++) {
                for (y = 0; y < s->fireStationMap.MAP_H; y++) {
                    s->fireStationMap.set(x, y, (short)(x * 10 + y));
                    s->policeStationMap.set(x, y, (short)(x + y * 10));
                    s->fireStationEffectMap.set(x, y, (short)(x * 3 + y));
                    s->policeStationEffectMap.set(x, y, (short)(x + y * 3));
                }
            }

            sprintf(name, "census%d", (int)t);

            printf("%s_fire_station_map_before=%016llx\n", name,
                   (unsigned long long)hash_map(s->fireStationMap));
            printf("%s_police_station_map_before=%016llx\n", name,
                   (unsigned long long)hash_map(s->policeStationMap));

            s->clearCensus();

            print_census_state(name, s);

            /* El censo se repone para que `take10Census()` tenga datos. */
            sim_setup_census(s, t);

            s->take10Census();
            s->take120Census();

            print_census_graphs(name, s);

            delete s;
        }
    }

    /* --- 10.3 Impuestos y efectos de financiacion ---
     *
     * `collectTax()` llama a `doBudget()` cuando hay poblacion, que a su vez
     * mueve el dinero: se hace igual en los dos lados. */
    {
        size_t t;

        for (t = 0; t < sizeof(sim_tax_cases) /
                        sizeof(sim_tax_cases[0]); t++) {
            Micropolis *s = new Micropolis();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->totalPop = (short)sim_tax_cases[t].total_pop;
            s->landValueAverage = (short)sim_tax_cases[t].land_value_average;
            s->cityTaxAverage = (short)sim_tax_cases[t].city_tax_average;
            s->roadTotal = (short)sim_tax_cases[t].road_total;
            s->railTotal = (short)sim_tax_cases[t].rail_total;
            s->policeStationPop = (short)sim_tax_cases[t].police_station_pop;
            s->fireStationPop = (short)sim_tax_cases[t].fire_station_pop;
            s->totalFunds = sim_tax_cases[t].total_funds;
            s->taxFund = sim_tax_cases[t].tax_fund;

            sprintf(name, "tax%d", (int)t);

            s->collectTax();

            print_tax_state(name, s);

            /* Gastos distintos de los fondos: se recalculan los efectos. */
            s->roadSpend = sim_tax_cases[t].road_spend;
            s->policeSpend = sim_tax_cases[t].police_spend;
            s->fireSpend = sim_tax_cases[t].fire_spend;

            s->updateFundEffects();

            printf("%s_road_effect=%d\n", name, (int32_t)s->roadEffect);
            printf("%s_police_effect=%d\n", name, (int32_t)s->policeEffect);
            printf("%s_fire_effect=%d\n", name, (int32_t)s->fireEffect);
            printf("%s_must_draw_budget_after=%d\n", name,
                   (int32_t)s->mustDrawBudget);

            delete s;
        }
    }

    /* --- 10.4 Decaimiento de trafico y de crecimiento ---
     *
     * OJO: `trafficDensityMap` tiene BLOQUE 2 (coordenadas de MUNDO) y
     * `rateOfGrowthMap` tiene BLOQUE 8 (coordenadas de BLOQUE). */
    {
        /* Valores que ejercitan todas las ramas de `decTrafficMap()`:
         * cero, <= 24, > 200 y el resto. */
        static const short traffic_values[8] = {
            0, 10, 24, 25, 100, 200, 201, 250
        };

        /* Valores que ejercitan todas las ramas de
         * `decRateOfGrowthMap()`, incluido el recorte a +-200. */
        static const short growth_values[10] = {
            0, 1, 5, 200, 201, -1, -5, -200, -201, 100
        };

        Micropolis *s = new Micropolis();
        int x, y;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        for (x = 0; x < WORLD_W; x += 2) {
            for (y = 0; y < WORLD_H; y += 2) {
                int bx = x / 2;
                int by = y / 2;

                s->trafficDensityMap.worldSet(x, y,
                                             (Byte)traffic_values[(bx + by) % 8]);
            }
        }

        for (x = 0; x < s->rateOfGrowthMap.MAP_W; x++) {
            for (y = 0; y < s->rateOfGrowthMap.MAP_H; y++) {
                s->rateOfGrowthMap.set(x, y, growth_values[(x + y) % 10]);
            }
        }

        s->decTrafficMap();
        s->decRateOfGrowthMap();

        printf("decay_traffic_map=%016llx\n",
               (unsigned long long)hash_map(s->trafficDensityMap));
        printf("decay_rate_map=%016llx\n",
               (unsigned long long)hash_map(s->rateOfGrowthMap));

        delete s;
    }

    /* --- 10.5 Memoria e inicializacion (`initSimMemory`) --- */
    {
        Micropolis *s = new Micropolis();

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->resPop = 500;
        s->comPop = 200;
        s->indPop = 100;
        s->totalPop = 800;
        s->resValve = 1000;
        s->comValve = 800;
        s->indValve = 600;
        s->crimeRamp = 40;
        s->pollutionRamp = 20;
        s->externalMarket = 6.0f;
        s->resCap = true;
        s->comCap = true;
        s->indCap = true;
        s->resHist[0] = 5;
        s->moneyHist[0] = 7;
        s->crimeHist[0] = 9;
        s->pollutionHist[0] = 11;

        s->initSimMemory();

        printf("initsim_res_hist0=%d\n", (int32_t)s->resHist[0]);
        printf("initsim_com_hist0=%d\n", (int32_t)s->comHist[0]);
        printf("initsim_ind_hist0=%d\n", (int32_t)s->indHist[0]);
        printf("initsim_money_hist0=%d\n", (int32_t)s->moneyHist[0]);
        printf("initsim_money_hist239=%d\n", (int32_t)s->moneyHist[239]);
        printf("initsim_crime_hist0=%d\n", (int32_t)s->crimeHist[0]);
        printf("initsim_pollution_hist0=%d\n", (int32_t)s->pollutionHist[0]);
        printf("initsim_crime_ramp=%d\n", (int32_t)s->crimeRamp);
        printf("initsim_pollution_ramp=%d\n", (int32_t)s->pollutionRamp);
        printf("initsim_total_pop=%d\n", (int32_t)s->totalPop);
        printf("initsim_res_valve=%d\n", (int32_t)s->resValve);
        printf("initsim_com_valve=%d\n", (int32_t)s->comValve);
        printf("initsim_ind_valve=%d\n", (int32_t)s->indValve);
        printf("initsim_res_cap=%d\n", (int32_t)s->resCap);
        printf("initsim_external_market=0x%08x\n",
               (uint32_t)float_bits(s->externalMarket));
        printf("initsim_disaster_event=%d\n", (int32_t)s->disasterEvent);
        printf("initsim_score_type=%d\n", (int32_t)s->scoreType);
        printf("initsim_power_stack_pointer=%d\n",
               (int32_t)s->powerStackPointer);
        printf("initsim_init_sim_load=%d\n", (int32_t)s->initSimLoad);
        printf("initsim_new_power=%d\n", (int32_t)s->newPower);
        printf("initsim_city_class=%d\n", (int32_t)s->cityClass);
        printf("initsim_city_score=%d\n", (int32_t)s->cityScore);
        printf("initsim_tax_fund=%d\n", (int32_t)s->taxFund);

        delete s;
    }

    /* --- 10.6 Carga de ciudad (`simLoadInit`) ---
     *
     * El historial auxiliar se rellena a mano porque en la referencia C++ se
     * reserva con `malloc` y su contenido inicial es indeterminado. */
    {
        Micropolis *s = new Micropolis();

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->miscHist[1] = 6;    /* Mercado exterior. */
        s->miscHist[2] = 1000; /* Poblacion residencial. */
        s->miscHist[3] = 500;  /* Poblacion comercial. */
        s->miscHist[4] = 300;  /* Poblacion industrial. */
        s->miscHist[5] = 100;  /* Valvula residencial. */
        s->miscHist[6] = 50;   /* Valvula comercial. */
        s->miscHist[7] = -50;  /* Valvula industrial. */
        s->miscHist[10] = 40;  /* Rampa de crimen. */
        s->miscHist[11] = 20;  /* Rampa de contaminacion. */
        s->miscHist[12] = 60;  /* Valor medio del terreno. */
        s->miscHist[13] = 30;  /* Crimen medio. */
        s->miscHist[14] = 25;  /* Contaminacion media. */
        s->miscHist[15] = 1;   /* Nivel de juego. */
        s->miscHist[16] = 3;   /* Clase de ciudad (CC_CAPITAL). */
        s->miscHist[17] = 700; /* Puntuacion de la ciudad. */

        s->cityTime = 100;
        s->scenario = SC_TOKYO;

        s->simLoadInit();

        printf("load_external_market=0x%08x\n",
               (uint32_t)float_bits(s->externalMarket));
        printf("load_res_pop=%d\n", (int32_t)s->resPop);
        printf("load_com_pop=%d\n", (int32_t)s->comPop);
        printf("load_ind_pop=%d\n", (int32_t)s->indPop);
        printf("load_res_valve=%d\n", (int32_t)s->resValve);
        printf("load_com_valve=%d\n", (int32_t)s->comValve);
        printf("load_ind_valve=%d\n", (int32_t)s->indValve);
        printf("load_crime_ramp=%d\n", (int32_t)s->crimeRamp);
        printf("load_pollution_ramp=%d\n", (int32_t)s->pollutionRamp);
        printf("load_land_value_average=%d\n", (int32_t)s->landValueAverage);
        printf("load_crime_average=%d\n", (int32_t)s->crimeAverage);
        printf("load_pollution_average=%d\n", (int32_t)s->pollutionAverage);
        printf("load_game_level=%d\n", (int32_t)s->gameLevel);
        printf("load_city_time=%d\n", (int32_t)s->cityTime);
        printf("load_city_class=%d\n", (int32_t)s->cityClass);
        printf("load_city_score=%d\n", (int32_t)s->cityScore);
        printf("load_city_tax_average=%d\n", (int32_t)s->cityTaxAverage);
        printf("load_road_effect=%d\n", (int32_t)s->roadEffect);
        printf("load_police_effect=%d\n", (int32_t)s->policeEffect);
        printf("load_fire_effect=%d\n", (int32_t)s->fireEffect);
        printf("load_tax_flag=%d\n", (int32_t)s->taxFlag);
        printf("load_tax_fund=%d\n", (int32_t)s->taxFund);
        printf("load_disaster_event=%d\n", (int32_t)s->disasterEvent);
        printf("load_disaster_wait=%d\n", (int32_t)s->disasterWait);
        printf("load_score_type=%d\n", (int32_t)s->scoreType);
        printf("load_score_wait=%d\n", (int32_t)s->scoreWait);
        printf("load_init_sim_load=%d\n", (int32_t)s->initSimLoad);
        printf("load_power_grid_map=%016llx\n",
               (unsigned long long)hash_map(s->powerGridMap));

        delete s;
    }

    /* --- 10.7 Escombros aleatorios (`randomRubble`) --- */
    {
        Micropolis *s = new Micropolis();
        int i;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->seedRandom(seed);

        for (i = 0; i < 8; i++) {
            printf("rubble%d_tile=%04x\n", i, (uint32_t)s->randomRubble());
        }

        printf("rubble_next_random=%u\n", (uint32_t)s->nextRandom);

        delete s;
    }

    /* --- 11. Ciclo COMPLETO de simulacion (mapScan + 16 fases) --- */
    /*
     * Esta seccion es la prueba de fuego del port: se construye una ciudad
     * pequena y se ejecuta el ciclo real de 16 fases (`simFrame()` ->
     * `simulate()`) durante 2000 frames, es decir 125 meses de tiempo de
     * juego. Se comparan el mapa de tiles, los 13 mapas de la simulacion, los
     * contadores de estado, el estado del PRNG y la secuencia de avisos.
     *
     * Con esto se ejercitan de golpe: `mapScan()`, `doRoad()`, `doRail()`,
     * `doRadTile()`, `doBridge()`, `doFire()`, `fireZone()`, `doZone()`,
     * `doSpecialZone()`, `setValves()`, `clearCensus()`, `take10Census()`,
     * `take120Census()`, `collectTax()`, `cityEvaluation()`,
     * `decTrafficMap()`, `decRateOfGrowthMap()`, `sendMessages()`,
     * `doPowerScan()`, `pollutionTerrainLandValueScan()`, `crimeScan()`,
     * `populationDensityScan()` y `fireAnalysis()`.
     *
     * `enableDisasters = false`: `doDisasters()` (disasters.cpp:82) todavia
     * NO esta portado y consume PRNG, de modo que con desastres activados las
     * dos ramas divergen. Se activa cuando se porte `disasters.cpp`.
     */
    {
        Micropolis *s = msg_sim_new();
        int32_t sim11_tools[12];
        int trace = (getenv("MP_SIM_TRACE") != NULL);
        int i;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->generateMap(seed);
        s->totalFunds = 50000;
        s->enableDisasters = true;
        s->setSpeed(3);

        ref_zero_uninitialized(s);

        /* Arranque de ciudad nueva: `doSimInit()` deja `initSimLoad = 0`
         * (dentro de `initSimMemory()`), que es lo que permite que el ciclo
         * de 16 fases avance. */
        s->initSimLoad = 2;
        s->doSimInit();

        /* Solar plano: el terreno generado no es plano y las herramientas de
         * zona y edificio necesarian terreno despejado. */
        tool_clear_site(s, 20, 20, 40, 30);

        /* Carreteras: una horizontal y otra vertical. */
        s->toolDrag(TOOL_ROAD, 22, 45, 58, 45);
        s->toolDrag(TOOL_ROAD, 24, 25, 24, 55);

        /* Lineas electricas.
         *
         * Las CARRETERAS NO CONDUCEN electricidad: el upstream solo pone
         * `CONDBIT` en las lineas de alta tension (connect.cpp:321-535), de
         * modo que sin lineas la red electrica no llega a ninguna zona y
         * `doResidential()` no desarrolla nada (`zscore = -500` sin
         * corriente, zone.cpp:568).
         *
         * El trazado evita la INTERSECCION de carreteras (tile 76): ahi el
         * cable no se puede colocar (`connect.cpp` no tiene caso para ese
         * tile) y la red quedaria partida en dos. */
        s->toolDrag(TOOL_WIRE, 31, 26, 31, 44);
        s->toolDrag(TOOL_WIRE, 26, 45, 55, 45);

        /* Zonas a lo largo de la carretera. */
        sim11_tools[0] = s->doTool(TOOL_RESIDENTIAL, 26, 43);
        sim11_tools[1] = s->doTool(TOOL_RESIDENTIAL, 30, 43);
        sim11_tools[2] = s->doTool(TOOL_RESIDENTIAL, 34, 43);
        sim11_tools[3] = s->doTool(TOOL_RESIDENTIAL, 38, 43);
        sim11_tools[4] = s->doTool(TOOL_RESIDENTIAL, 42, 43);
        sim11_tools[5] = s->doTool(TOOL_COMMERCIAL, 46, 43);
        sim11_tools[6] = s->doTool(TOOL_COMMERCIAL, 50, 43);
        sim11_tools[7] = s->doTool(TOOL_INDUSTRIAL, 54, 43);

        /* Edificios. */
        sim11_tools[8] = s->doTool(TOOL_COALPOWER, 28, 31);
        sim11_tools[9] = s->doTool(TOOL_FIRESTATION, 33, 37);
        sim11_tools[10] = s->doTool(TOOL_POLICESTATION, 33, 41);
        sim11_tools[11] = s->doTool(TOOL_STADIUM, 50, 30);

        for (i = 0; i < 12; i++) {
            printf("sim11_tool%d=%d\n", i, (int32_t)sim11_tools[i]);
        }

        ref_reset_message_log();

        for (i = 0; i < 8000; i++) {
            s->simFrame();

            if (trace) {
                printf("trace=%d map=%016llx pop=%d res=%d com=%d ind=%d "
                       "rand=%u\n",
                       (int32_t)i,
                       (unsigned long long)hash_tiles(s),
                       (int32_t)s->totalPop, (int32_t)s->resPop,
                       (int32_t)s->comPop, (int32_t)s->indPop,
                       (uint32_t)s->nextRandom);
                printf("tracem=%d pop=%016llx traf=%016llx poll=%016llx "
                       "land=%016llx crime=%016llx terr=%016llx "
                       "fire=%016llx firee=%016llx pol=%016llx pole=%016llx "
                       "pwr=%016llx rog=%016llx comr=%016llx "
                       "t1=%016llx t2=%016llx t3=%016llx\n",
                       (int32_t)i,
                       (unsigned long long)hash_map(s->populationDensityMap),
                       (unsigned long long)hash_map(s->trafficDensityMap),
                       (unsigned long long)hash_map(s->pollutionDensityMap),
                       (unsigned long long)hash_map(s->landValueMap),
                       (unsigned long long)hash_map(s->crimeRateMap),
                       (unsigned long long)hash_map(s->terrainDensityMap),
                       (unsigned long long)hash_map(s->fireStationMap),
                       (unsigned long long)hash_map(s->fireStationEffectMap),
                       (unsigned long long)hash_map(s->policeStationMap),
                       (unsigned long long)hash_map(s->policeStationEffectMap),
                       (unsigned long long)hash_map(s->powerGridMap),
                       (unsigned long long)hash_map(s->rateOfGrowthMap),
                       (unsigned long long)hash_map(s->comRateMap),
                       (unsigned long long)hash_map(s->tempMap1),
                       (unsigned long long)hash_map(s->tempMap2),
                       (unsigned long long)hash_map(s->tempMap3));
            }
        }

        printf("sim11_map=%016llx\n",
               (unsigned long long)hash_tiles(s));
        printf("sim11_population=%016llx\n",
               (unsigned long long)hash_map(s->populationDensityMap));
        printf("sim11_traffic=%016llx\n",
               (unsigned long long)hash_map(s->trafficDensityMap));
        printf("sim11_pollution=%016llx\n",
               (unsigned long long)hash_map(s->pollutionDensityMap));
        printf("sim11_landvalue=%016llx\n",
               (unsigned long long)hash_map(s->landValueMap));
        printf("sim11_crime=%016llx\n",
               (unsigned long long)hash_map(s->crimeRateMap));
        printf("sim11_terrain=%016llx\n",
               (unsigned long long)hash_map(s->terrainDensityMap));
        printf("sim11_firestation=%016llx\n",
               (unsigned long long)hash_map(s->fireStationMap));
        printf("sim11_firestation_effect=%016llx\n",
               (unsigned long long)hash_map(s->fireStationEffectMap));
        printf("sim11_policestation=%016llx\n",
               (unsigned long long)hash_map(s->policeStationMap));
        printf("sim11_policestation_effect=%016llx\n",
               (unsigned long long)hash_map(s->policeStationEffectMap));
        printf("sim11_power_grid=%016llx\n",
               (unsigned long long)hash_map(s->powerGridMap));
        printf("sim11_rate_of_growth=%016llx\n",
               (unsigned long long)hash_map(s->rateOfGrowthMap));
        printf("sim11_com_rate=%016llx\n",
               (unsigned long long)hash_map(s->comRateMap));
        printf("sim11_total_pop=%d\n", (int32_t)s->totalPop);
        printf("sim11_res_pop=%d\n", (int32_t)s->resPop);
        printf("sim11_com_pop=%d\n", (int32_t)s->comPop);
        printf("sim11_ind_pop=%d\n", (int32_t)s->indPop);
        printf("sim11_res_valve=%d\n", (int32_t)s->resValve);
        printf("sim11_com_valve=%d\n", (int32_t)s->comValve);
        printf("sim11_ind_valve=%d\n", (int32_t)s->indValve);
        printf("sim11_total_funds=%d\n", (int32_t)s->totalFunds);
        printf("sim11_city_score=%d\n", (int32_t)s->cityScore);
        printf("sim11_city_class=%d\n", (int32_t)s->cityClass);
        printf("sim11_city_time=%d\n", (int32_t)s->cityTime);
        printf("sim11_road_total=%d\n", (int32_t)s->roadTotal);
        printf("sim11_rail_total=%d\n", (int32_t)s->railTotal);
        printf("sim11_fire_pop=%d\n", (int32_t)s->firePop);
        printf("sim11_hospital_pop=%d\n", (int32_t)s->hospitalPop);
        printf("sim11_church_pop=%d\n", (int32_t)s->churchPop);
        printf("sim11_stadium_pop=%d\n", (int32_t)s->stadiumPop);
        printf("sim11_police_station_pop=%d\n", (int32_t)s->policeStationPop);
        printf("sim11_fire_station_pop=%d\n", (int32_t)s->fireStationPop);
        printf("sim11_coal_power_pop=%d\n", (int32_t)s->coalPowerPop);
        printf("sim11_nuclear_power_pop=%d\n", (int32_t)s->nuclearPowerPop);
        printf("sim11_seaport_pop=%d\n", (int32_t)s->seaportPop);
        printf("sim11_airport_pop=%d\n", (int32_t)s->airportPop);
        printf("sim11_powered_zone_count=%d\n",
               (int32_t)s->poweredZoneCount);
        printf("sim11_unpowered_zone_count=%d\n",
               (int32_t)s->unpoweredZoneCount);
        printf("sim11_next_random=%u\n", (uint32_t)s->nextRandom);
        printf("sim11_message_count=%d\n", g_message_count);
        printf("sim11_message_last=%d\n", g_message_last);

        delete s;
    }

    /* --- 12. Desastres (disasters.cpp) --- */
    /*
     * Cada desastre se dispara sobre un simulador NUEVO (los desastres
     * modifican el mapa, el PRNG y el estado de la inundacion), con el
     * terreno determinista de la semilla y el PRNG reiniciado a la misma
     * semilla. Se imprime el hash del mapa, el estado del PRNG, el numero de
     * avisos y el contador de inundacion.
     */
    {
        static const struct {
            const char *name;
            int kind;
        } disasters[] = {
            { "setfire",    0 },
            { "makefire",   1 },
            { "earthquake", 2 },
            { "flood",      3 },
            { "firebombs",  4 },
            { "monster",    5 },
            { "tornado",    6 },
            { "disasters",  7 }
        };
        size_t t;

        for (t = 0; t < sizeof(disasters) / sizeof(disasters[0]); t++) {
            Micropolis *s = msg_sim_new();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->generateMap(seed);
            s->seedRandom(seed);
            s->pollutionAverage = 70;   /* habilita el monstruo */
            s->enableDisasters = true;

            /* Zona "vulnerable" (residencial) para que el terremoto y los
             * incendios tengan tiles que destruir: el terreno generado no
             * tiene ninguna zona. */
            {
                int vx, vy;
                for (vx = 20; vx < 60; vx++) {
                    for (vy = 20; vy < 60; vy++) {
                        s->map[vx][vy] = (MapValue)(RESBASE + 1);
                    }
                }
            }

            switch (disasters[t].kind) {
                case 0: s->setFire(); break;
                case 1: s->makeFire(); break;
                case 2: s->makeEarthquake(); break;
                case 3: s->makeFlood(); break;
                case 4: s->makeFireBombs(); break;
                case 5: s->makeMonster(); break;
                case 6: s->makeTornado(); break;
                case 7: s->doDisasters(); break;
                default: break;
            }

            sprintf(name, "dis_%s", disasters[t].name);
            printf("%s_map=%016llx\n", name,
                   (unsigned long long)hash_tiles(s));
            printf("%s_rand=%u\n", name, (uint32_t)s->nextRandom);
            printf("%s_flood=%d\n", name, (int32_t)s->floodCount);
            printf("%s_messages=%d\n", name, g_message_count);
            printf("%s_last=%d\n", name, g_message_last);

            delete s;
        }
    }

    /* --- 12.2 Desastres de escenario (`scenarioDisaster`) --- */
    {
        static const int scenarios[] = {
            SC_DULLSVILLE, SC_SAN_FRANCISCO, SC_HAMBURG, SC_BERN,
            SC_TOKYO, SC_DETROIT, SC_BOSTON, SC_RIO
        };
        size_t t;

        for (t = 0; t < sizeof(scenarios) / sizeof(scenarios[0]); t++) {
            Micropolis *s = msg_sim_new();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->generateMap(seed);
            s->seedRandom(seed);
            s->pollutionAverage = 70;
            s->enableDisasters = true;
            s->disasterEvent = (Scenario)scenarios[t];
            s->disasterWait = 1;

            s->scenarioDisaster();

            sprintf(name, "disc_%d", (int32_t)scenarios[t]);
            printf("%s_map=%016llx\n", name,
                   (unsigned long long)hash_tiles(s));
            printf("%s_rand=%u\n", name, (uint32_t)s->nextRandom);
            printf("%s_flood=%d\n", name, (int32_t)s->floodCount);
            printf("%s_event=%d\n", name, (int32_t)s->disasterEvent);
            printf("%s_wait=%d\n", name, (int32_t)s->disasterWait);
            printf("%s_messages=%d\n", name, g_message_count);
            printf("%s_last=%d\n", name, g_message_last);

            delete s;
        }
    }

    /* --- 13. Ficheros de ciudad y escenarios (fileio.cpp) --- */
    /*
     * 13.1 Ida y vuelta: se construye una ciudad, se guarda en disco y se
     * vuelve a cargar. Se compara el HASH DEL FICHERO (los bytes deben ser
     * identicos: el formato es el del original) y el estado tras cargar.
     *
     * 13.2 Los ocho escenarios: se cargan los ficheros `snro.NNN` originales
     * y se compara el estado resultante.
     */
    {
        /* --- 13.1 Ida y vuelta --- */
        Micropolis *s = msg_sim_new();
        const char *path = "/tmp/mp_test_city";

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->generateMap(seed);
        ref_zero_histories(s);
        s->totalFunds = 12345;
        s->cityTax = 9;
        s->setSpeed(2);
        s->setAutoBulldoze(false);
        s->setAutoBudget(false);
        s->setAutoGoto(false);
        s->setEnableSound(false);
        s->policePercent = 0.25f;
        s->firePercent = 0.5f;
        s->roadPercent = 0.75f;
        s->cityTime = 137;
        s->resHist[0] = 11;
        s->comHist[0] = 22;
        s->indHist[0] = 33;
        s->moneyHist[0] = 44;
        s->crimeHist[0] = 55;
        s->pollutionHist[0] = 66;

        s->saveFile(path);

        printf("save_hash=%016llx\n",
               (unsigned long long)hash_file(path));

        {
            FILE *f = fopen(path, "rb");
            long size = 0;
            if (f != NULL) {
                fseek(f, 0L, SEEK_END);
                size = ftell(f);
                fclose(f);
            }
            printf("save_size=%d\n", (int32_t)size);
        }

        delete s;

        /* Cargar de nuevo y comprobar el estado. */
        s = msg_sim_new();

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        printf("load_ok=%d\n", (int32_t)(s->loadFile(path) ? 1 : 0));
        printf("load_map=%016llx\n",
               (unsigned long long)hash_tiles(s));
        printf("load_funds=%d\n", (int32_t)s->totalFunds);
        printf("load_city_time=%d\n", (int32_t)s->cityTime);
        printf("load_tax=%d\n", (int32_t)s->cityTax);
        printf("load_speed=%d\n", (int32_t)s->simSpeed);
        printf("load_police_pct=0x%08x\n",
               (uint32_t)float_bits(s->policePercent));
        printf("load_fire_pct=0x%08x\n",
               (uint32_t)float_bits(s->firePercent));
        printf("load_road_pct=0x%08x\n",
               (uint32_t)float_bits(s->roadPercent));
        printf("load_auto_bulldoze=%d\n", (int32_t)s->autoBulldoze);
        printf("load_auto_budget=%d\n", (int32_t)s->autoBudget);
        printf("load_auto_goto=%d\n", (int32_t)s->autoGoto);
        printf("load_enable_sound=%d\n", (int32_t)s->enableSound);
        printf("load_scenario=%d\n", (int32_t)s->scenario);
        printf("load_init_sim_load=%d\n", (int32_t)s->initSimLoad);
        printf("load_res_hist0=%d\n", (int32_t)s->resHist[0]);
        printf("load_com_hist0=%d\n", (int32_t)s->comHist[0]);
        printf("load_ind_hist0=%d\n", (int32_t)s->indHist[0]);
        printf("load_money_hist0=%d\n", (int32_t)s->moneyHist[0]);
        printf("load_crime_hist0=%d\n", (int32_t)s->crimeHist[0]);
        printf("load_pollution_hist0=%d\n", (int32_t)s->pollutionHist[0]);

        delete s;
    }

    /* --- 13.2 Los ocho escenarios --- */
    {
        static const int scenarios[] = {
            SC_DULLSVILLE, SC_SAN_FRANCISCO, SC_HAMBURG, SC_BERN,
            SC_TOKYO, SC_DETROIT, SC_BOSTON, SC_RIO
        };
        size_t t;

        for (t = 0; t < sizeof(scenarios) / sizeof(scenarios[0]); t++) {
            Micropolis *s = msg_sim_new();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->resourceDir = "../MicropolisCore/res";
            s->loadScenario((Scenario)scenarios[t]);

            sprintf(name, "scen_%d", (int32_t)scenarios[t]);
            printf("%s_map=%016llx\n", name,
                   (unsigned long long)hash_tiles(s));
            printf("%s_rand=%u\n", name, (uint32_t)s->nextRandom);
            printf("%s_funds=%d\n", name, (int32_t)s->totalFunds);
            printf("%s_city_time=%d\n", name, (int32_t)s->cityTime);
            printf("%s_scenario=%d\n", name, (int32_t)s->scenario);
            printf("%s_tax=%d\n", name, (int32_t)s->cityTax);
            printf("%s_level=%d\n", name, (int32_t)s->gameLevel);
            printf("%s_speed=%d\n", name, (int32_t)s->simSpeed);
            printf("%s_init_sim_load=%d\n", name, (int32_t)s->initSimLoad);

            delete s;
        }
    }

    delete sim;

    return 0;
}
