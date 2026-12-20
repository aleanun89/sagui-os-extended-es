/* diff_test.c
 *
 * Micropolis C -- lado C del harness diferencial.
 *
 * Imprime una serie de huellas de estado que deben coincidir EXACTAMENTE
 * con las que imprime la referencia C++ (tests/ref_main.cpp) compilada con
 * -m32. Si las dos salidas son identicas, el modulo portado es
 * bit-exacto con el original.
 *
 * Uso:
 *     ./mp_diff_test [semilla]
 */

#include "mp_sim.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(__has_include)
#  if __has_include("mp_generate.h")
#    include "mp_generate.h"
#    define MP_HAVE_GENERATE 1
#  endif
#endif

#if defined(__has_include)
#  if __has_include("mp_scan.h")
#    include "mp_scan.h"
#    define MP_HAVE_SCAN 1
#  endif
#endif

#if defined(__has_include)
#  if __has_include("mp_zone.h")
#    include "mp_zone.h"
#    define MP_HAVE_ZONE 1
#  endif
#endif

#if defined(__has_include)
#  if __has_include("mp_evaluate.h")
#    include "mp_evaluate.h"
#    define MP_HAVE_EVALUATE 1
#  endif
#endif

#if defined(__has_include)
#  if __has_include("mp_budget.h")
#    include "mp_budget.h"
#    define MP_HAVE_BUDGET 1
#  endif
#endif

#if defined(__has_include)
#  if __has_include("mp_tool.h")
#    include "mp_tool.h"
#    define MP_HAVE_TOOL 1
#  endif
#endif

#if defined(__has_include)
#  if __has_include("mp_power.h")
#    include "mp_power.h"
#    define MP_HAVE_POWER 1
#  endif
#endif

#if defined(__has_include)
#  if __has_include("mp_message.h")
#    include "mp_message.h"
#    define MP_HAVE_MESSAGE 1
#  endif
#endif

#if defined(__has_include)
#  if __has_include("mp_disaster.h")
#    include "mp_disaster.h"
#    define MP_HAVE_DISASTER 1
#  endif
#endif

#if defined(__has_include)
#  if __has_include("mp_simulate.h")
#    include "mp_simulate.h"
#    define MP_HAVE_SIMULATE 1
#  endif
#endif

#if defined(__has_include)
#  if __has_include("mp_fileio.h")
#    include "mp_fileio.h"
#    define MP_HAVE_FILEIO 1
#  endif
#endif

#if defined(__has_include)
#  if __has_include("mp_util.h")
#    include "mp_util.h"
#    define MP_HAVE_UTIL 1
#  endif
#endif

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
static uint64_t hash_tiles(const MpSim *sim)
{
    uint64_t h = fnv_init();
    int32_t x, y;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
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
 * el valor numerico es el mismo en ambos, el byte no. El orden de recorrido
 * es el mismo: clusters en modo columna-mayor.
 */
static uint64_t hash_map(const MpMap *m)
{
    uint64_t h = fnv_init();
    int32_t x, y;

    for (x = 0; x < m->w; x++) {
        for (y = 0; y < m->h; y++) {
            h = fnv_add_u64(h, (uint64_t)(uint32_t)(int32_t)m->data[x * m->h + y]);
        }
    }
    return h;
}

/**
 * Hash de un fichero (para comparar el resultado de `mp_save_file()`).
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

#if defined(MP_HAVE_EVALUATE) && defined(MP_HAVE_BUDGET) && \
    defined(MP_HAVE_GENERATE) && defined(MP_HAVE_SCAN)

/* ------------------------------------------------------------------ */
/* Seccion 7: evaluacion y presupuesto                                 */
/* ------------------------------------------------------------------ */

/**
 * Imprime una lista de valores cortos separados por comas.
 *
 * @param prefix Prefijo de la linea (incluye el "=").
 * @param values Valores a imprimir.
 * @param count  Numero de valores.
 */
static void print_short_list(const char *prefix, const int16_t *values,
                             int count)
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
static void print_init_state(const MpSim *sim)
{
    printf("init_total_funds=%d\n", (int32_t)sim->total_funds);
    printf("init_city_tax=%d\n", (int32_t)sim->city_tax);
    printf("init_city_tax_average=%d\n", (int32_t)sim->city_tax_average);
    printf("init_city_score=%d\n", (int32_t)sim->city_score);
    printf("init_city_score_delta=%d\n", (int32_t)sim->city_score_delta);
    printf("init_city_pop=%d\n", (int32_t)sim->city_pop);
    printf("init_city_pop_delta=%d\n", (int32_t)sim->city_pop_delta);
    printf("init_city_class=%d\n", (int32_t)sim->city_class);
    printf("init_city_yes=%d\n", (int32_t)sim->city_yes);
    printf("init_city_assessed_value=%d\n",
           (int32_t)sim->city_assessed_value);
    printf("init_traffic_average=%d\n", (int32_t)sim->traffic_average);
    printf("init_road_effect=%d\n", (int32_t)sim->road_effect);
    printf("init_police_effect=%d\n", (int32_t)sim->police_effect);
    printf("init_fire_effect=%d\n", (int32_t)sim->fire_effect);
    printf("init_road_percent=0x%08x\n",
           (uint32_t)float_bits(sim->road_percent));
    printf("init_police_percent=0x%08x\n",
           (uint32_t)float_bits(sim->police_percent));
    printf("init_fire_percent=0x%08x\n",
           (uint32_t)float_bits(sim->fire_percent));
    printf("init_road_value=%d\n", (int32_t)sim->road_value);
    printf("init_police_value=%d\n", (int32_t)sim->police_value);
    printf("init_fire_value=%d\n", (int32_t)sim->fire_value);
    printf("init_must_draw_budget=%d\n", (int32_t)sim->must_draw_budget);
    printf("init_road_fund=%d\n", (int32_t)sim->road_fund);
    printf("init_police_fund=%d\n", (int32_t)sim->police_fund);
    printf("init_fire_fund=%d\n", (int32_t)sim->fire_fund);
    printf("init_tax_fund=%d\n", (int32_t)sim->tax_fund);
    printf("init_tax_flag=%d\n", (int32_t)sim->tax_flag);
    printf("init_valve_flag=%d\n", (int32_t)sim->valve_flag);
    printf("init_city_time=%d\n", (int32_t)sim->city_time);
    printf("init_city_time_last=%d\n", (int32_t)sim->city_time_last);
    printf("init_starting_year=%d\n", (int32_t)sim->starting_year);
    printf("init_city_year=%d\n", (int32_t)sim->city_year);
    printf("init_city_year_last=%d\n", (int32_t)sim->city_year_last);
    printf("init_city_month=%d\n", (int32_t)sim->city_month);
    printf("init_city_month_last=%d\n", (int32_t)sim->city_month_last);
    printf("init_total_funds_last=%d\n", (int32_t)sim->total_funds_last);
    printf("init_res_last=%d\n", (int32_t)sim->res_last);
    printf("init_com_last=%d\n", (int32_t)sim->com_last);
    printf("init_ind_last=%d\n", (int32_t)sim->ind_last);
    printf("init_sim_speed=%d\n", (int32_t)sim->sim_speed);
    printf("init_sim_speed_meta=%d\n", (int32_t)sim->sim_speed_meta);
    printf("init_sim_paused=%d\n", (int32_t)sim->sim_paused);
    printf("init_init_sim_load=%d\n", (int32_t)sim->init_sim_load);
    printf("init_do_initial_eval=%d\n", (int32_t)sim->do_initial_eval);
    printf("init_auto_budget=%d\n", (int32_t)sim->auto_budget);
    printf("init_auto_bulldoze=%d\n", (int32_t)sim->auto_bulldoze);
    printf("init_total_pop=%d\n", (int32_t)sim->total_pop);
    printf("init_res_pop=%d\n", (int32_t)sim->res_pop);
    printf("init_com_pop=%d\n", (int32_t)sim->com_pop);
    printf("init_ind_pop=%d\n", (int32_t)sim->ind_pop);
    printf("init_road_total=%d\n", (int32_t)sim->road_total);
    printf("init_rail_total=%d\n", (int32_t)sim->rail_total);
    printf("init_fire_pop=%d\n", (int32_t)sim->fire_pop);
    printf("init_hospital_pop=%d\n", (int32_t)sim->hospital_pop);
    printf("init_church_pop=%d\n", (int32_t)sim->church_pop);
    printf("init_stadium_pop=%d\n", (int32_t)sim->stadium_pop);
    printf("init_police_station_pop=%d\n", (int32_t)sim->police_station_pop);
    printf("init_fire_station_pop=%d\n", (int32_t)sim->fire_station_pop);
    printf("init_coal_power_pop=%d\n", (int32_t)sim->coal_power_pop);
    printf("init_nuclear_power_pop=%d\n", (int32_t)sim->nuclear_power_pop);
    printf("init_seaport_pop=%d\n", (int32_t)sim->seaport_pop);
    printf("init_airport_pop=%d\n", (int32_t)sim->airport_pop);
    printf("init_res_valve=%d\n", (int32_t)sim->res_valve);
    printf("init_com_valve=%d\n", (int32_t)sim->com_valve);
    printf("init_ind_valve=%d\n", (int32_t)sim->ind_valve);
    printf("init_powered_zone_count=%d\n", (int32_t)sim->powered_zone_count);
    printf("init_unpowered_zone_count=%d\n",
           (int32_t)sim->unpowered_zone_count);
    printf("init_game_level=%d\n", (int32_t)sim->game_level);
    printf("init_scenario=%d\n", (int32_t)sim->scenario);
    printf("init_disaster_event=%d\n", (int32_t)sim->disaster_event);
    printf("init_flood_count=%d\n", (int32_t)sim->flood_count);
    printf("init_need_hospital=%d\n", (int32_t)sim->need_hospital);
    printf("init_need_church=%d\n", (int32_t)sim->need_church);
}

/**
 * Prepara el estado del escenario de presupuesto.
 */
static void setup_budget(MpSim *sim, int32_t tax_fund, int32_t total_funds)
{
    sim->tax_fund = tax_fund;
    sim->total_funds = total_funds;
    sim->road_fund = 3000;
    sim->police_fund = 2500;
    sim->fire_fund = 2000;
    sim->road_percent = 1.0f;
    sim->police_percent = 1.0f;
    sim->fire_percent = 1.0f;
    sim->auto_budget = 1;
}

/**
 * Imprime el estado resultante de un escenario de presupuesto.
 */
static void print_budget_state(const char *prefix, const MpSim *sim)
{
    printf("%s_fire_value=%d\n", prefix, (int32_t)sim->fire_value);
    printf("%s_police_value=%d\n", prefix, (int32_t)sim->police_value);
    printf("%s_road_value=%d\n", prefix, (int32_t)sim->road_value);
    printf("%s_road_percent=0x%08x\n", prefix,
           (uint32_t)float_bits(sim->road_percent));
    printf("%s_police_percent=0x%08x\n", prefix,
           (uint32_t)float_bits(sim->police_percent));
    printf("%s_fire_percent=0x%08x\n", prefix,
           (uint32_t)float_bits(sim->fire_percent));
    printf("%s_fire_spend=%d\n", prefix, (int32_t)sim->fire_spend);
    printf("%s_police_spend=%d\n", prefix, (int32_t)sim->police_spend);
    printf("%s_road_spend=%d\n", prefix, (int32_t)sim->road_spend);
    printf("%s_total_funds=%d\n", prefix, (int32_t)sim->total_funds);
    printf("%s_must_draw_budget=%d\n", prefix, (int32_t)sim->must_draw_budget);
    printf("%s_auto_budget=%d\n", prefix, (int32_t)sim->auto_budget);
    printf("%s_must_update_options=%d\n", prefix,
           (int32_t)sim->must_update_options);
    printf("%s_city_year=%d\n", prefix, (int32_t)sim->city_year);
    printf("%s_city_month=%d\n", prefix, (int32_t)sim->city_month);
    printf("%s_res_last=%d\n", prefix, (int32_t)sim->res_last);
    printf("%s_total_funds_last=%d\n", prefix, (int32_t)sim->total_funds_last);
}

/**
 * Prepara el estado de la evaluacion manual (seccion 7.3).
 *
 * El orden de las operaciones es importante: el PRNG es secuencial.
 */
static void setup_evaluation(MpSim *sim, int32_t seed)
{
    mp_sim_seed(sim, seed);
    mp_generate_map(sim, seed);
    mp_pollution_terrain_land_value_scan(sim);

    sim->res_pop = 100;
    sim->com_pop = 50;
    sim->ind_pop = 40;
    sim->total_pop = 190;
    sim->crime_average = 20;
    sim->pollution_average = 30;
    sim->land_value_average = 40;
    sim->city_tax = 7;
    sim->road_total = 10;
    sim->rail_total = 5;
    sim->police_station_pop = 3;
    sim->fire_station_pop = 2;
    sim->hospital_pop = 1;
    sim->stadium_pop = 0;
    sim->seaport_pop = 0;
    sim->airport_pop = 0;
    sim->coal_power_pop = 0;
    sim->nuclear_power_pop = 0;
    sim->res_valve = 1000;
    sim->com_valve = 800;
    sim->ind_valve = 600;
    sim->res_cap = 0;
    sim->com_cap = 0;
    sim->ind_cap = 0;
    sim->road_effect = MP_MAX_ROAD_EFFECT;
    sim->police_effect = MP_MAX_POLICE_STATION_EFFECT;
    sim->fire_effect = MP_MAX_FIRE_STATION_EFFECT;
    sim->powered_zone_count = 10;
    sim->unpowered_zone_count = 2;
}

#endif /* MP_HAVE_EVALUATE && MP_HAVE_BUDGET && MP_HAVE_GENERATE &&
          MP_HAVE_SCAN */

/* ------------------------------------------------------------------ */
/* Seccion 8: herramientas (tool.cpp / connect.cpp)                    */
/* ------------------------------------------------------------------ */

#if defined(MP_HAVE_TOOL) && defined(MP_HAVE_GENERATE) && defined(MP_HAVE_ZONE)

/**
 * Crea un simulador nuevo con el terreno determinista de la semilla.
 *
 * `mp_generate_map()` siembra el PRNG por dentro, igual que
 * `Micropolis::generateMap(int)`: el terreno resultante es identico en los
 * dos motores.
 *
 * @param seed Semilla del terreno.
 * @return Simulador nuevo, o NULL si no hay memoria.
 */
static MpSim *tool_sim_new(int32_t seed)
{
    MpSim *s = mp_sim_new();

    if (s == NULL) {
        return NULL;
    }

    mp_generate_map(s, seed);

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
 *
 * @param sim     Simulador.
 * @param left_x  Columna izquierda del solar.
 * @param top_y   Fila superior del solar.
 * @param size_x  Tamano horizontal.
 * @param size_y  Tamano vertical.
 */
static void tool_clear_site(MpSim *sim, int32_t left_x, int32_t top_y,
                            int32_t size_x, int32_t size_y)
{
    int32_t dx;
    int32_t dy;

    for (dx = 0; dx < size_x; dx++) {
        for (dy = 0; dy < size_y; dy++) {
            mp_map_set_tile(sim, left_x + dx, top_y + dy, MP_DIRT);
        }
    }
}

/**
 * Imprime las huellas de estado de un caso de herramientas.
 *
 * @param out  Flujo de salida.
 * @param name Nombre del caso (prefijo de las lineas).
 * @param sim  Simulador.
 */
static void print_tool_state(FILE *out, const char *name, const MpSim *sim)
{
    fprintf(out, "%s_funds=%d\n", name, (int32_t)sim->total_funds);
    fprintf(out, "%s_map=%016llx\n", name,
            (unsigned long long)hash_tiles(sim));
    fprintf(out, "%s_next_random=%u\n", name, (uint32_t)sim->next_random);
}

/**
 * Imprime las huellas de un caso de herramientas que devuelve un resultado.
 *
 * @param out    Flujo de salida.
 * @param name   Nombre del caso (prefijo de las lineas).
 * @param sim    Simulador.
 * @param result Resultado de la herramienta.
 */
static void print_tool_result(FILE *out, const char *name, const MpSim *sim,
                              int32_t result)
{
    fprintf(out, "%s_result=%d\n", name, result);
    print_tool_state(out, name, sim);
}

#endif /* MP_HAVE_TOOL && MP_HAVE_GENERATE && MP_HAVE_ZONE */

/* ------------------------------------------------------------------ */
/* Seccion 9: red electrica, avisos, escenarios e inundacion            */
/* ------------------------------------------------------------------ */

#if defined(MP_HAVE_POWER) && defined(MP_HAVE_MESSAGE) && \
    defined(MP_HAVE_DISASTER) && defined(MP_HAVE_TOOL) && \
    defined(MP_HAVE_GENERATE) && defined(MP_HAVE_ZONE)

/**
 * Estado comun de las pruebas de avisos (`message.cpp`).
 *
 * Los valores estan elegidos para que CADA rama del `switch (cityTime & 63)`
 * dispare su aviso: poblacion alta, sin estadio/puerto/aeropuerto/bomberos/
 * policia, impuestos altos y efectos de financiacion bajos.
 *
 * @param sim Simulador.
 */
static void msg_setup_common(MpSim *sim)
{
    sim->res_pop = 600;
    sim->com_pop = 200;
    sim->ind_pop = 100;
    sim->total_pop = 900;
    sim->stadium_pop = 0;
    sim->seaport_pop = 0;
    sim->airport_pop = 0;
    sim->fire_station_pop = 0;
    sim->police_station_pop = 0;
    sim->coal_power_pop = 0;
    sim->nuclear_power_pop = 0;
    sim->city_tax = 13;
    sim->road_effect = 10;
    sim->fire_effect = 100;
    sim->police_effect = 100;
    sim->pollution_average = 70;
    sim->crime_average = 120;
    sim->traffic_average = 70;
    sim->powered_zone_count = 1;
    sim->unpowered_zone_count = 9;
}

/**
 * Imprime el resultado de `mp_send_messages()`.
 *
 * @param name Prefijo de las lineas.
 * @param sim  Simulador.
 */
static void print_message_state(const char *name, const MpSim *sim)
{
    printf("%s_message_count=%d\n", name, (int32_t)mp_message_log_count());
    printf("%s_message_last=%d\n", name, (int32_t)mp_message_log_last());
    printf("%s_caps=%d,%d,%d\n", name, (int32_t)sim->res_cap,
           (int32_t)sim->com_cap, (int32_t)sim->ind_cap);
    printf("%s_city_pop_last=%d\n", name, (int32_t)sim->city_pop_last);
}

#endif /* MP_HAVE_POWER && MP_HAVE_MESSAGE && MP_HAVE_DISASTER &&
          MP_HAVE_TOOL && MP_HAVE_GENERATE && MP_HAVE_ZONE */

/* ------------------------------------------------------------------ */
/* Seccion 10: nucleo de la simulacion (simulate.cpp)                  */
/* ------------------------------------------------------------------ */

#if defined(MP_HAVE_SIMULATE)

/**
 * Patron de bits de un `float` (evita diferencias de formato entre los dos
 * motores).
 *
 * @param value Valor en coma flotante.
 * @return El patron de bits de 32 bits del valor.
 */
static uint32_t sim_float_bits(float value)
{
    uint32_t bits;

    memcpy(&bits, &value, sizeof(bits));

    return bits;
}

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
 *
 * @param sim              Simulador.
 * @param c                Caso de la tabla.
 */
static void sim_setup_census(MpSim *sim, size_t c)
{
    sim->res_pop = (int16_t)sim_census_cases[c].res_pop;
    sim->com_pop = (int16_t)sim_census_cases[c].com_pop;
    sim->ind_pop = (int16_t)sim_census_cases[c].ind_pop;
    sim->total_pop = (int16_t)sim_census_cases[c].total_pop;
    sim->hospital_pop = (int16_t)sim_census_cases[c].hospital_pop;
    sim->church_pop = (int16_t)sim_census_cases[c].church_pop;
    sim->faith = (int16_t)sim_census_cases[c].faith;
    sim->crime_average = (int16_t)sim_census_cases[c].crime_average;
    sim->pollution_average = (int16_t)sim_census_cases[c].pollution_average;
    sim->cash_flow = (int16_t)sim_census_cases[c].cash_flow;
    sim->crime_ramp = (int16_t)sim_census_cases[c].crime_ramp;
    sim->pollution_ramp = (int16_t)sim_census_cases[c].pollution_ramp;
}

/**
 * Rellena los historiales con un patron determinista (seccion 10.2).
 *
 * OJO: en la referencia C++ los historiales se reservan con `malloc`
 * (`Micropolis::newPtr()`, stubs.cpp:186), de modo que su contenido inicial
 * es INDETERMINADO. Para que la comparacion sea reproducible hay que
 * rellenar las 240 muestras que leen `take10Census()` (indices 0..118) y
 * `take120Census()` (indices 120..238).
 *
 * @param sim Simulador.
 */
static void sim_fill_history(MpSim *sim)
{
    int32_t x;

    for (x = 0; x < 240; x++) {
        sim->res_hist[x] = (int16_t)((x * 3) % 200);
        sim->com_hist[x] = (int16_t)((x * 5) % 150);
        sim->ind_hist[x] = (int16_t)((x * 7) % 100);
        sim->crime_hist[x] = (int16_t)((x * 11) % 90);
        sim->pollution_hist[x] = (int16_t)((x * 13) % 80);
        sim->money_hist[x] = (int16_t)((x * 17) % 200);
    }

    /* Valores concretos para que los maximos de las graficas no sean
     * triviales y para que `setValves()` tenga historia que leer. */
    sim->res_hist[1] = 50;
    sim->com_hist[1] = 40;
    sim->ind_hist[1] = 30;
    sim->res_hist[60] = 300;
    sim->com_hist[60] = 200;
    sim->ind_hist[60] = 100;
    sim->res_hist[150] = 500;
    sim->com_hist[150] = 400;
    sim->ind_hist[150] = 250;
}

/**
 * Imprime el estado de las valvulas de demanda (seccion 10.1).
 *
 * @param name Prefijo de las lineas.
 * @param sim  Simulador.
 */
static void print_valve_state(const char *name, const MpSim *sim)
{
    printf("%s_res_valve=%d\n", name, (int32_t)sim->res_valve);
    printf("%s_com_valve=%d\n", name, (int32_t)sim->com_valve);
    printf("%s_ind_valve=%d\n", name, (int32_t)sim->ind_valve);
    printf("%s_total_pop=%d\n", name, (int32_t)sim->total_pop);
    printf("%s_total_pop_last=%d\n", name, (int32_t)sim->total_pop_last);
    printf("%s_res_cap=%d\n", name, (int32_t)sim->res_cap);
    printf("%s_com_cap=%d\n", name, (int32_t)sim->com_cap);
    printf("%s_ind_cap=%d\n", name, (int32_t)sim->ind_cap);
    printf("%s_valve_flag=%d\n", name, (int32_t)sim->valve_flag);
    printf("%s_external_market=0x%08x\n", name,
           (uint32_t)sim_float_bits(sim->external_market));
    printf("%s_misc1=%d\n", name, (int32_t)sim->misc_hist[1]);
    printf("%s_misc2=%d\n", name, (int32_t)sim->misc_hist[2]);
    printf("%s_misc3=%d\n", name, (int32_t)sim->misc_hist[3]);
    printf("%s_misc4=%d\n", name, (int32_t)sim->misc_hist[4]);
    printf("%s_misc5=%d\n", name, (int32_t)sim->misc_hist[5]);
    printf("%s_misc6=%d\n", name, (int32_t)sim->misc_hist[6]);
    printf("%s_misc7=%d\n", name, (int32_t)sim->misc_hist[7]);
    printf("%s_misc12=%d\n", name, (int32_t)sim->misc_hist[12]);
    printf("%s_misc13=%d\n", name, (int32_t)sim->misc_hist[13]);
    printf("%s_misc14=%d\n", name, (int32_t)sim->misc_hist[14]);
    printf("%s_misc15=%d\n", name, (int32_t)sim->misc_hist[15]);
    printf("%s_misc16=%d\n", name, (int32_t)sim->misc_hist[16]);
    printf("%s_misc17=%d\n", name, (int32_t)sim->misc_hist[17]);
}

/**
 * Imprime el estado del censo (seccion 10.2).
 *
 * @param name Prefijo de las lineas.
 * @param sim  Simulador.
 */
static void print_census_state(const char *name, const MpSim *sim)
{
    printf("%s_res_pop=%d\n", name, (int32_t)sim->res_pop);
    printf("%s_com_pop=%d\n", name, (int32_t)sim->com_pop);
    printf("%s_ind_pop=%d\n", name, (int32_t)sim->ind_pop);
    printf("%s_total_pop=%d\n", name, (int32_t)sim->total_pop);
    printf("%s_road_total=%d\n", name, (int32_t)sim->road_total);
    printf("%s_rail_total=%d\n", name, (int32_t)sim->rail_total);
    printf("%s_fire_pop=%d\n", name, (int32_t)sim->fire_pop);
    printf("%s_hospital_pop=%d\n", name, (int32_t)sim->hospital_pop);
    printf("%s_church_pop=%d\n", name, (int32_t)sim->church_pop);
    printf("%s_police_station_pop=%d\n", name,
           (int32_t)sim->police_station_pop);
    printf("%s_fire_station_pop=%d\n", name, (int32_t)sim->fire_station_pop);
    printf("%s_stadium_pop=%d\n", name, (int32_t)sim->stadium_pop);
    printf("%s_coal_power_pop=%d\n", name, (int32_t)sim->coal_power_pop);
    printf("%s_nuclear_power_pop=%d\n", name, (int32_t)sim->nuclear_power_pop);
    printf("%s_seaport_pop=%d\n", name, (int32_t)sim->seaport_pop);
    printf("%s_airport_pop=%d\n", name, (int32_t)sim->airport_pop);
    printf("%s_powered_zone_count=%d\n", name,
           (int32_t)sim->powered_zone_count);
    printf("%s_unpowered_zone_count=%d\n", name,
           (int32_t)sim->unpowered_zone_count);
    printf("%s_power_stack_pointer=%d\n", name,
           (int32_t)sim->power_stack_pointer);
    printf("%s_fire_station_map=%016llx\n", name,
           (unsigned long long)hash_map(&sim->fire_station_map));
    printf("%s_police_station_map=%016llx\n", name,
           (unsigned long long)hash_map(&sim->police_station_map));
    /* Los mapas de efecto NO se limpian (simulate.cpp:699 y 701). */
    printf("%s_fire_station_effect_map=%016llx\n", name,
           (unsigned long long)hash_map(&sim->fire_station_effect_map));
    printf("%s_police_station_effect_map=%016llx\n", name,
           (unsigned long long)hash_map(&sim->police_station_effect_map));
}

/**
 * Imprime el estado de los histogramos tras el censo (seccion 10.2).
 *
 * @param name Prefijo de las lineas.
 * @param sim  Simulador.
 */
static void print_census_graphs(const char *name, const MpSim *sim)
{
    printf("%s_res_hist0=%d\n", name, (int32_t)sim->res_hist[0]);
    printf("%s_com_hist0=%d\n", name, (int32_t)sim->com_hist[0]);
    printf("%s_ind_hist0=%d\n", name, (int32_t)sim->ind_hist[0]);
    printf("%s_crime_hist0=%d\n", name, (int32_t)sim->crime_hist[0]);
    printf("%s_pollution_hist0=%d\n", name, (int32_t)sim->pollution_hist[0]);
    printf("%s_money_hist0=%d\n", name, (int32_t)sim->money_hist[0]);
    printf("%s_graph10_max=%d\n", name, (int32_t)sim->graph10_max);
    printf("%s_need_hospital=%d\n", name, (int32_t)sim->need_hospital);
    printf("%s_need_church=%d\n", name, (int32_t)sim->need_church);
    printf("%s_crime_ramp=%d\n", name, (int32_t)sim->crime_ramp);
    printf("%s_pollution_ramp=%d\n", name, (int32_t)sim->pollution_ramp);
    printf("%s_res_hist120=%d\n", name, (int32_t)sim->res_hist[120]);
    printf("%s_com_hist120=%d\n", name, (int32_t)sim->com_hist[120]);
    printf("%s_ind_hist120=%d\n", name, (int32_t)sim->ind_hist[120]);
    printf("%s_graph120_max=%d\n", name, (int32_t)sim->graph120_max);
}

/**
 * Imprime el estado de los impuestos (seccion 10.3).
 *
 * @param name Prefijo de las lineas.
 * @param sim  Simulador.
 */
static void print_tax_state(const char *name, const MpSim *sim)
{
    printf("%s_tax_fund=%d\n", name, (int32_t)sim->tax_fund);
    printf("%s_road_fund=%d\n", name, (int32_t)sim->road_fund);
    printf("%s_police_fund=%d\n", name, (int32_t)sim->police_fund);
    printf("%s_fire_fund=%d\n", name, (int32_t)sim->fire_fund);
    printf("%s_cash_flow=%d\n", name, (int32_t)sim->cash_flow);
    printf("%s_city_tax_average=%d\n", name, (int32_t)sim->city_tax_average);
    printf("%s_total_funds=%d\n", name, (int32_t)sim->total_funds);
    printf("%s_road_value=%d\n", name, (int32_t)sim->road_value);
    printf("%s_police_value=%d\n", name, (int32_t)sim->police_value);
    printf("%s_fire_value=%d\n", name, (int32_t)sim->fire_value);
    printf("%s_must_draw_budget=%d\n", name, (int32_t)sim->must_draw_budget);
}

#endif /* MP_HAVE_SIMULATE */

int main(int argc, char **argv)
{
    MpSim *sim;
    int32_t seed = 12345;
    uint64_t h;
    int32_t i;
    int32_t x, y;

    if (argc > 1) {
        seed = (int32_t)atoi(argv[1]);
    }

    sim = mp_sim_new();
    if (sim == NULL) {
        fprintf(stderr, "No se pudo crear el simulador\n");
        return 2;
    }

    /* --- 1. Paridad del generador pseudoaleatorio --- */
    mp_sim_seed(sim, seed);
    h = fnv_init();
    for (i = 0; i < 1000; i++) {
        h = fnv_add_u64(h, (uint64_t)(uint32_t)mp_get_random16(sim));
    }
    printf("rng=%016llx\n", (unsigned long long)h);

    /* --- 2. Paridad de get_random en varios rangos --- */
    mp_sim_seed(sim, seed);
    h = fnv_init();
    for (i = 0; i < 500; i++) {
        h = fnv_add_u64(h, (uint64_t)(uint16_t)mp_get_random(sim, 119));
    }
    printf("rng_range=%016llx\n", (unsigned long long)h);

    /* --- 3. Paridad de la generacion del terreno --- */
    mp_sim_seed(sim, seed);
#ifdef MP_HAVE_GENERATE
    mp_generate_map(sim, seed);
#else
    mp_sim_init(sim);
#endif
    h = fnv_init();
    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            h = fnv_add_u64(h, (uint64_t)sim->map[x][y]);
        }
    }
    printf("map=%016llx\n", (unsigned long long)h);

    /* --- 4. Paridad de otros contadores de estado ---
     *
     * Se imprimen campo a campo (no un hash) para que una divergencia
     * apunte directamente al contador responsable.
     *
     * Los valores se normalizan a 32 bits: en el C++ estos campos son
     * `short`/`int`/`UQuad` y en el port son `int32_t`/`uint32_t`, asi que
     * sus tamanos en memoria no coinciden; lo que debe coincidir es el valor. */
    printf("phase_cycle=%d\n", (int32_t)sim->phase_cycle);
    printf("sim_cycle=%d\n", (int32_t)sim->sim_cycle);
    printf("speed_cycle=%d\n", (int32_t)sim->speed_cycle);
    printf("city_time=%d\n", (int32_t)sim->city_time);
    printf("next_random=%u\n", (uint32_t)sim->next_random);
    printf("total_funds=%d\n", (int32_t)sim->total_funds);
    printf("city_tax=%d\n", (int32_t)sim->city_tax);
    printf("city_tax_average=%d\n", (int32_t)sim->city_tax_average);
    printf("res_pop=%d\n", (int32_t)sim->res_pop);
    printf("com_pop=%d\n", (int32_t)sim->com_pop);
    printf("ind_pop=%d\n", (int32_t)sim->ind_pop);
    printf("total_pop=%d\n", (int32_t)sim->total_pop);
    printf("game_level=%d\n", (int32_t)sim->game_level);
    printf("scenario=%d\n", (int32_t)sim->scenario);
    printf("sim_speed=%d\n", (int32_t)sim->sim_speed);
    printf("init_sim_load=%d\n", (int32_t)sim->init_sim_load);
    printf("do_initial_eval=%d\n", (int32_t)sim->do_initial_eval);

    /* --- 5. Paridad de los modulos de escaneo ---
     *
     * Se llaman los escaneres directamente (no el ciclo de 16 fases) para
     * aislar el modulo portado. El orden de llamada debe ser identico al de
     * la referencia. */
#ifdef MP_HAVE_SCAN
    mp_generate_map(sim, seed);
    mp_population_density_scan(sim);
    mp_crime_scan(sim);
    mp_pollution_terrain_land_value_scan(sim);
    mp_fire_analysis(sim);

    printf("map_population=%016llx\n",
           (unsigned long long)hash_map(&sim->population_density_map));
    printf("map_traffic=%016llx\n",
           (unsigned long long)hash_map(&sim->traffic_density_map));
    printf("map_pollution=%016llx\n",
           (unsigned long long)hash_map(&sim->pollution_density_map));
    printf("map_landvalue=%016llx\n",
           (unsigned long long)hash_map(&sim->land_value_map));
    printf("map_crime=%016llx\n",
           (unsigned long long)hash_map(&sim->crime_rate_map));
    printf("map_terrain=%016llx\n",
           (unsigned long long)hash_map(&sim->terrain_density_map));
#endif

    /* --- 6. Paridad del desarrollo de zonas ---
     *
     * Se coloca una zona residencial 3x3 sobre un mapa limpio y se desarrolla
     * con `mp_do_zone()`. Las valvulas de demanda se fijan a mano para que el
     * resultado no dependa del ciclo de 16 fases (que aun no esta portado). */
#ifdef MP_HAVE_ZONE
    mp_clear_map(sim);
    {
        MpPosition zp;
        int placed;
        int32_t i, j;

        zp.pos_x = 60;
        zp.pos_y = 50;

        placed = mp_zone_plop(sim, &zp, MP_RESBASE);

        /* Valor del terreno en la zona: sin el, `mp_do_zone()` no desarrolla
         * nada y la comparacion no ejercitaria el crecimiento. */
        for (i = -1; i <= 1; i++) {
            for (j = -1; j <= 1; j++) {
                mp_map_world_set(&sim->land_value_map, 60 + i, 50 + j, 100);
                /* Una zona sin electricidad NO crece (`zscore = -500`), asi
                 * que hay que conectarla para ejercitar el crecimiento. */
                mp_map_world_set(&sim->power_grid_map, 60 + i, 50 + j, 1);
            }
        }

        sim->res_valve = 1000;
        printf("zone_pwr_before=%d\n",
               (int32_t)mp_map_world_get(&sim->power_grid_map, 60, 50));
        mp_do_zone(sim, &zp);

        printf("zone_placed=%d\n", placed ? 1 : 0);
        printf("map_zones=%016llx\n", (unsigned long long)hash_tiles(sim));
        printf("zone_res_pop=%d\n", (int32_t)sim->res_pop);
        printf("zone_total_pop=%d\n", (int32_t)sim->total_pop);

        /* Volcado del vecindario para localizar divergencias concretas. */
        printf("zone_neigh=");
        for (i = -1; i <= 1; i++) {
            for (j = -1; j <= 1; j++) {
                printf("%04x,", sim->map[60 + i][50 + j]);
            }
        }
        printf("\n");
    }
#endif

    /* --- 7. Evaluacion y presupuesto ---
     *
     * Cada bloque usa un simulador NUEVO: la evaluacion depende de valores
     * de estado que `cityEvaluation()`/`evalInit()` modifican (por ejemplo
     * `city_pop`, que `doPopNum()` usa como "poblacion anterior"), asi que
     * reutilizar el simulador de las secciones 1..6 contaminaria la
     * comparacion. */
#if defined(MP_HAVE_EVALUATE) && defined(MP_HAVE_BUDGET) && \
    defined(MP_HAVE_GENERATE) && defined(MP_HAVE_SCAN)

    /* --- 7.0 Estado inicial (simulador recien creado, sin sembrar) --- */
    {
        MpSim *s = mp_sim_new();

        print_init_state(s);

        mp_sim_free(s);
    }

    /* --- 7.1 evalInit() --- */
    {
        MpSim *s = mp_sim_new();

        mp_eval_init(s);

        printf("evalinit_class=%d\n", (int32_t)s->city_class);
        printf("evalinit_score=%d\n", (int32_t)s->city_score);
        printf("evalinit_scoredelta=%d\n", (int32_t)s->city_score_delta);
        printf("evalinit_yes=%d\n", (int32_t)s->city_yes);
        printf("evalinit_pop=%d\n", (int32_t)s->city_pop);
        printf("evalinit_popdelta=%d\n", (int32_t)s->city_pop_delta);
        printf("evalinit_value=%d\n", (int32_t)s->city_assessed_value);
        print_short_list("evalinit_votes", s->problem_votes, MP_PROBNUM);
        print_short_list("evalinit_order", s->problem_order,
                         MP_CVP_PROBLEM_COMPLAINTS);

        mp_sim_free(s);
    }

    /* --- 7.2 cityEvaluation() sin poblacion (rama determinista) --- */
    {
        MpSim *s = mp_sim_new();

        s->total_pop = 0;
        mp_city_evaluation(s);

        printf("evalempty_class=%d\n", (int32_t)s->city_class);
        printf("evalempty_score=%d\n", (int32_t)s->city_score);
        printf("evalempty_yes=%d\n", (int32_t)s->city_yes);
        printf("evalempty_pop=%d\n", (int32_t)s->city_pop);
        printf("evalempty_popdelta=%d\n", (int32_t)s->city_pop_delta);
        printf("evalempty_value=%d\n", (int32_t)s->city_assessed_value);
        print_short_list("evalempty_votes", s->problem_votes, MP_PROBNUM);
        print_short_list("evalempty_order", s->problem_order,
                         MP_CVP_PROBLEM_COMPLAINTS);

        mp_sim_free(s);
    }

    /* --- 7.3 Ruta manual de evaluacion --- */
    {
        MpSim *s = mp_sim_new();
        int16_t table[MP_PROBNUM + 1];
        int z;

        setup_evaluation(s, seed);

        /* Tabla local de 11 elementos a cero: el indice 10 es el que el
         * upstream lee "fuera de rango" y aqui vale 0. */
        memset(table, 0, sizeof(table));

        mp_get_assessed_value(s);
        mp_do_pop_num(s);
        mp_do_problems(s, table);
        mp_get_score(s, table);
        mp_do_votes(s);

        printf("eval_class=%d\n", (int32_t)s->city_class);
        printf("eval_pop=%d\n", (int32_t)s->city_pop);
        printf("eval_popdelta=%d\n", (int32_t)s->city_pop_delta);
        printf("eval_value=%d\n", (int32_t)s->city_assessed_value);
        printf("eval_score=%d\n", (int32_t)s->city_score);
        printf("eval_scoredelta=%d\n", (int32_t)s->city_score_delta);
        printf("eval_yes=%d\n", (int32_t)s->city_yes);
        printf("eval_traffic=%d\n", (int32_t)s->traffic_average);
        print_short_list("eval_votes", s->problem_votes, MP_PROBNUM);
        print_short_list("eval_order", s->problem_order,
                         MP_CVP_PROBLEM_COMPLAINTS);
        printf("eval_next_random=%u\n", (uint32_t)s->next_random);

        /* --- 7.4 Presupuesto: tres escenarios --- */

        /* Escenario A: financiacion completa. */
        {
            MpSim *b = mp_sim_new();

            setup_budget(b, 5000, 12000);
            mp_do_budget_now(b, 0);
            print_budget_state("budget_a", b);

            mp_sim_free(b);
        }

        /* Escenario B: fondos insuficientes (rama `goto no_money` y
         * re-escalado de porcentajes). */
        {
            MpSim *b = mp_sim_new();

            setup_budget(b, 100, 1000);
            mp_do_budget_now(b, 0);
            print_budget_state("budget_b", b);

            mp_sim_free(b);
        }

        /* Escenario C: peticion desde el menu (no se gastan fondos). */
        {
            MpSim *b = mp_sim_new();

            setup_budget(b, 5000, 12000);
            mp_do_budget_now(b, 1);
            print_budget_state("budget_c", b);

            mp_sim_free(b);
        }

        /* --- 7.5 Consulta de los problemas --- */
        printf("eval_count_problems=%d\n", mp_count_problems(s));
        for (z = 0; z < MP_CVP_PROBLEM_COMPLAINTS; z++) {
            printf("eval_problem_number_%d=%d\n", z,
                   mp_get_problem_number(s, z));
            printf("eval_problem_votes_%d=%d\n", z,
                   mp_get_problem_votes(s, z));
        }

        mp_sim_free(s);
    }
#endif

    /* --- 8. Herramientas del jugador (tool.cpp / connect.cpp) ---
     *
     * Cada bloque usa un simulador NUEVO: las herramientas modifican el
     * mapa, los fondos y el PRNG, asi que reutilizar un simulador
     * contaminaria la comparacion.
     *
     * El lado C++ (tests/ref_main.cpp) imprime EXACTAMENTE las mismas
     * lineas, en el mismo orden y con el mismo formato. */
#if defined(MP_HAVE_TOOL) && defined(MP_HAVE_GENERATE) && defined(MP_HAVE_ZONE)

    /* --- 8.1 Una prueba por herramienta ---
     *
     * Se usa `total_funds = 50000` para que el camino "sin dinero" no
     * interrumpa la prueba: `doTool()` llama a `modifyIfEnoughFunding()`,
     * que gasta el coste solo si hay fondos. */
    {
        static const struct {
            const char *name;
            int32_t tool;
        } tools[] = {
            { "residential",  MP_TOOL_RESIDENTIAL  },
            { "commercial",   MP_TOOL_COMMERCIAL   },
            { "industrial",   MP_TOOL_INDUSTRIAL   },
            { "firestation",  MP_TOOL_FIRESTATION  },
            { "policestation", MP_TOOL_POLICESTATION },
            { "query",        MP_TOOL_QUERY        },
            { "wire",         MP_TOOL_WIRE         },
            { "bulldozer",    MP_TOOL_BULLDOZER    },
            { "railroad",     MP_TOOL_RAILROAD     },
            { "road",         MP_TOOL_ROAD         },
            { "stadium",      MP_TOOL_STADIUM      },
            { "park",         MP_TOOL_PARK         },
            { "seaport",      MP_TOOL_SEAPORT      },
            { "coalpower",    MP_TOOL_COALPOWER    },
            { "nuclearpower", MP_TOOL_NUCLEARPOWER },
            { "airport",      MP_TOOL_AIRPORT      },
            { "network",      MP_TOOL_NETWORK      },
            { "water",        MP_TOOL_WATER        },
            { "land",         MP_TOOL_LAND         },
            { "forest",       MP_TOOL_FOREST       }
        };
        size_t t;

        for (t = 0; t < sizeof(tools) / sizeof(tools[0]); t++) {
            MpSim *s = tool_sim_new(seed);
            char name[64];
            int32_t result;

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->total_funds = 50000;

            result = mp_do_tool(s, tools[t].tool, 60, 50);

            sprintf(name, "tool_%s", tools[t].name);
            print_tool_result(stdout, name, s, result);

            mp_sim_free(s);
        }
    }

    /* --- 8.2 Arrastre de carretera (camino general con sub-pasos) --- */
    {
        MpSim *s = tool_sim_new(seed);

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        mp_tool_drag(s, MP_TOOL_ROAD, 40, 40, 60, 50);

        print_tool_state(stdout, "drag_road", s);

        mp_sim_free(s);
    }

    /* --- 8.3 Arrastre horizontal de via --- */
    {
        MpSim *s = tool_sim_new(seed);

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        mp_tool_drag(s, MP_TOOL_RAILROAD, 40, 55, 60, 55);

        print_tool_state(stdout, "drag_rail", s);

        mp_sim_free(s);
    }

    /* --- 8.4 Arrastre vertical de linea electrica --- */
    {
        MpSim *s = tool_sim_new(seed);

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        mp_tool_drag(s, MP_TOOL_WIRE, 50, 40, 50, 55);

        print_tool_state(stdout, "drag_wire", s);

        mp_sim_free(s);
    }

    /* --- 8.5 Bulldozer sobre una zona colocada a mano --- */
    {
        MpSim *s = tool_sim_new(seed);
        MpPosition zp;
        int placed;
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        zp.pos_x = 60;
        zp.pos_y = 50;
        placed = mp_zone_plop(s, &zp, MP_RESBASE);

        result = mp_do_tool(s, MP_TOOL_BULLDOZER, 60, 50);

        printf("bulldozer_zone_placed=%d\n", placed ? 1 : 0);
        print_tool_result(stdout, "bulldozer_zone", s, result);

        mp_sim_free(s);
    }

    /* --- 8.6 Bulldozer sobre una carretera ---
     *
     * El tile es el que escribe `layRoad()` (connect.cpp:269): `layDoze()`
     * (connect.cpp:211) lo convierte en DIRT y cuesta 1. */
    {
        MpSim *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        mp_map_set_tile(s, 60, 50, MP_ROADS | MP_BULLBIT | MP_BURNBIT);

        result = mp_do_tool(s, MP_TOOL_BULLDOZER, 60, 50);

        print_tool_result(stdout, "bulldozer_road", s, result);

        mp_sim_free(s);
    }

    /* --- 8.7 Bulldozer sobre un puente (rama del agua) ---
     *
     * `layDoze()` (connect.cpp:222) convierte los puentes en RIVER: es la
     * unica rama que devuelve agua en vez de tierra. */
    {
        MpSim *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        mp_map_set_tile(s, 60, 50, MP_HBRIDGE | MP_BULLBIT);

        result = mp_do_tool(s, MP_TOOL_BULLDOZER, 60, 50);

        print_tool_result(stdout, "bulldozer_bridge", s, result);

        mp_sim_free(s);
    }

    /* --- 8.8 Carretera sobre el agua con una carretera al lado ---
     *
     * `layRoad()` (connect.cpp:272) busca una carretera o un rail en los
     * cuatro vecinos y, si la hay, construye un puente vertical (VBRIDGE) con
     * coste 50 en vez de 10. */
    {
        MpSim *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        mp_map_set_tile(s, 60, 49, MP_ROADS | MP_BULLBIT | MP_BURNBIT);
        mp_map_set_tile(s, 60, 50, MP_RIVER);

        result = mp_do_tool(s, MP_TOOL_ROAD, 60, 50);

        print_tool_result(stdout, "road_bridge", s, result);

        mp_sim_free(s);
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
            int32_t tool;
            int32_t size_x;
            int32_t size_y;
        } buildings[] = {
            { "residential",  MP_TOOL_RESIDENTIAL,  3, 3 },
            { "commercial",   MP_TOOL_COMMERCIAL,   3, 3 },
            { "industrial",   MP_TOOL_INDUSTRIAL,   3, 3 },
            { "firestation",  MP_TOOL_FIRESTATION,  3, 3 },
            { "policestation", MP_TOOL_POLICESTATION, 3, 3 },
            { "stadium",      MP_TOOL_STADIUM,      4, 4 },
            { "seaport",      MP_TOOL_SEAPORT,      4, 4 },
            { "coalpower",    MP_TOOL_COALPOWER,    4, 4 },
            { "nuclearpower", MP_TOOL_NUCLEARPOWER, 4, 4 },
            { "airport",      MP_TOOL_AIRPORT,      6, 6 }
        };
        size_t t;

        for (t = 0; t < sizeof(buildings) / sizeof(buildings[0]); t++) {
            MpSim *s = tool_sim_new(seed);
            char name[64];
            int32_t result;

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->total_funds = 50000;

            tool_clear_site(s, 59, 49, buildings[t].size_x,
                            buildings[t].size_y);

            result = mp_do_tool(s, buildings[t].tool, 60, 50);

            sprintf(name, "clean_%s", buildings[t].name);
            print_tool_result(stdout, name, s, result);

            mp_sim_free(s);
        }
    }

    /* --- 8.10 Caso "need bulldoze" sobre una zona ---
     *
     * Se ensucia la esquina del solar con un tile de carretera (64): no es
     * DIRT y `tally()` (tool.cpp:527) no lo puede nivelar, asi que
     * `prepareBuildingSite()` (tool.cpp:649) devuelve TOOLRESULT_NEED_BULLDOZE
     * y el mapa NO se modifica. */
    {
        MpSim *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        mp_map_set_tile(s, 59, 49, MP_ROADS);

        result = mp_do_tool(s, MP_TOOL_RESIDENTIAL, 60, 50);

        print_tool_result(stdout, "needbulldoze_zone", s, result);

        mp_sim_free(s);
    }

    /* --- 8.11 Caso "need bulldoze" sobre un edificio grande --- */
    {
        MpSim *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        mp_map_set_tile(s, 59, 49, MP_ROADS);

        result = mp_do_tool(s, MP_TOOL_AIRPORT, 60, 50);

        print_tool_result(stdout, "needbulldoze_airport", s, result);

        mp_sim_free(s);
    }

    /* --- 8.12 Caso "sin dinero" ---
     *
     * `doTool()` (tool.cpp:1477) solo aplica los efectos si hay fondos
     * suficientes; si no, devuelve TOOLRESULT_NO_MONEY (-2) y el mapa no
     * cambia. */
    {
        MpSim *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 0;

        result = mp_do_tool(s, MP_TOOL_ROAD, 60, 50);

        print_tool_result(stdout, "nomoney_road", s, result);

        mp_sim_free(s);
    }

    /* --- 8.13 Extension del port: iglesia y hospital ---
     *
     * `MP_TOOL_CHURCH` y `MP_TOOL_HOSPITAL` NO existen en el upstream: no
     * hay referencia con la que comparar, asi que se prueban SOLO en el
     * lado C.
     *
     * Su salida va a la STDERR a proposito: el harness diferencial compara
     * la STDOUT byte a byte entre los dos motores, y anadir estas lineas
     * a la salida comparada haria fallar la paridad aunque el motor
     * portado fuera identico al original.
     *
     * Se prueban los dos caminos: sobre terreno limpio (el edificio se
     * coloca) y sobre el terreno generado (que puede pedir nivelado). */
    {
        MpSim *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        result = mp_do_tool(s, MP_TOOL_CHURCH, 60, 50);
        print_tool_result(stderr, "toolext_church_dirty", s, result);

        mp_sim_free(s);
    }

    {
        MpSim *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        tool_clear_site(s, 59, 49, 3, 3);

        result = mp_do_tool(s, MP_TOOL_CHURCH, 60, 50);
        print_tool_result(stderr, "toolext_church", s, result);

        mp_sim_free(s);
    }

    {
        MpSim *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        result = mp_do_tool(s, MP_TOOL_HOSPITAL, 60, 50);
        print_tool_result(stderr, "toolext_hospital_dirty", s, result);

        mp_sim_free(s);
    }

    {
        MpSim *s = tool_sim_new(seed);
        int32_t result;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;

        tool_clear_site(s, 59, 49, 3, 3);

        result = mp_do_tool(s, MP_TOOL_HOSPITAL, 60, 50);
        print_tool_result(stderr, "toolext_hospital", s, result);

        mp_sim_free(s);
    }

#endif /* MP_HAVE_TOOL && MP_HAVE_GENERATE && MP_HAVE_ZONE */

    /* --- 9. Red electrica, avisos, escenarios e inundacion ---
     *
     * Esta seccion compara los tres modulos portados en este lote:
     * `power.cpp` (escaneo de la red electrica), `message.cpp` (avisos,
     * crecimiento y puntuacion de escenarios) y `doFlood()` de
     * `disasters.cpp`.
     *
     * El lado C++ (tests/ref_main.cpp) imprime EXACTAMENTE las mismas lineas,
     * en el mismo orden y con el mismo formato. */
#if defined(MP_HAVE_POWER) && defined(MP_HAVE_MESSAGE) && \
    defined(MP_HAVE_DISASTER) && defined(MP_HAVE_TOOL) && \
    defined(MP_HAVE_GENERATE) && defined(MP_HAVE_ZONE)

/* --- 9.1 Escaneo de la red electrica (power.cpp) --- */
{
    MpSim *s = mp_sim_new();
    MpPosition zp;

    if (s == NULL) {
        fprintf(stderr, "No se pudo crear el simulador\n");
        return 2;
    }

    mp_generate_map(s, seed);
    s->total_funds = 50000;

    /* El fundido de la central nuclear (`doMeltdown()`, simulate.cpp) todavia
     * no esta portado: se desactivan los desastres para que el caso sea
     * reproducible y comparable. */
    s->enable_disasters = 0;

    /* El terreno generado no es plano: se limpian los solares de las dos
     * centrales (4x4 cada una). */
    tool_clear_site(s, 59, 49, 4, 4);
    tool_clear_site(s, 39, 49, 4, 4);

    mp_do_tool(s, MP_TOOL_COALPOWER, 60, 50);
    mp_do_tool(s, MP_TOOL_NUCLEARPOWER, 40, 50);

    /* El ciclo de simulacion pasa las centrales por `doZone()`: es lo que
     * incrementa `coalPowerPop`/`nuclearPowerPop` y las apila en la pila
     * electrica (igual que `doSpecialZone()` en el original). */
    zp.pos_x = 60;
    zp.pos_y = 50;
    mp_do_zone(s, &zp);

    zp.pos_x = 40;
    zp.pos_y = 50;
    mp_do_zone(s, &zp);

    mp_reset_message_log();
    mp_do_power_scan(s);

    printf("power_grid_map=%016llx\n",
           (unsigned long long)hash_map(&s->power_grid_map));
    printf("power_coal_pop=%d\n", (int32_t)s->coal_power_pop);
    printf("power_nuclear_pop=%d\n", (int32_t)s->nuclear_power_pop);
    printf("power_stack_pointer=%d\n", (int32_t)s->power_stack_pointer);
    printf("power_total_funds=%d\n", (int32_t)s->total_funds);
    printf("power_next_random=%u\n", (uint32_t)s->next_random);
    printf("power_message_count=%d\n", (int32_t)mp_message_log_count());
    printf("power_message_last=%d\n", (int32_t)mp_message_log_last());

    mp_sim_free(s);
}

/* --- 9.2a Avisos: los cuatro valores de `cityTime` del enunciado ---
 *
 * Ninguno de los cuatro cae en una rama del `switch (cityTime & 63)`: sirven
 * para comprobar que el resto del modulo (el calculo de `totalZonePop`, el
 * bloque de escenario y `checkGrowth()`) se comporta igual. */
{
    static const int32_t times[] = { 3, 17, 33, 49 };
    size_t t;

    for (t = 0; t < sizeof(times) / sizeof(times[0]); t++) {
        MpSim *s = mp_sim_new();
        char name[64];

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        msg_setup_common(s);
        s->res_zone_pop = 30;
        s->com_zone_pop = 20;
        s->ind_zone_pop = 10;
        s->road_total = 40;
        s->rail_total = 10;
        s->res_cap = 1;
        s->com_cap = 1;
        s->ind_cap = 1;
        s->city_time = times[t];

        mp_sim_seed(s, seed);
        mp_reset_message_log();
        mp_send_messages(s);

        sprintf(name, "msg_t%d", times[t]);
        printf("%s_next_random=%u\n", name, (uint32_t)s->next_random);
        printf("%s_total_zone_pop=%d\n", name, (int32_t)s->total_zone_pop);
        printf("%s_need_hospital=%d\n", name, (int32_t)s->need_hospital);
        printf("%s_need_church=%d\n", name, (int32_t)s->need_church);
        printf("%s_category_last=%d\n", name, (int32_t)s->category_last);
        print_message_state(name, s);

        mp_sim_free(s);
    }
}

/* --- 9.2b Avisos: barrido por las 19 ramas del `switch (cityTime & 63)` ---
 *
 * Cada rama se dispara con su propio montaje:
 *   - `setup` 0: las zonas valen cero (dispara las ramas 1, 5 y 10, que
 *     comparan con `totalZonePop / 4` y `totalZonePop / 8`).
 *   - `setup` 1: 60 residentes en zonas (dispara las ramas 14, 18 y 22, que
 *     exigen `totalZonePop > 10` o `> 50`). */
{
    static const struct {
        int32_t city_time;
        int32_t setup;
    } cases[] = {
        {  1, 0 }, {  5, 0 }, { 10, 0 },
        { 14, 1 }, { 18, 1 }, { 22, 1 },
        { 26, 0 }, { 28, 0 }, { 30, 0 }, { 32, 0 }, { 35, 0 }, { 42, 0 },
        { 45, 0 }, { 48, 0 }, { 51, 0 }, { 54, 0 }, { 57, 0 }, { 60, 0 },
        { 63, 0 }
    };
    size_t t;

    for (t = 0; t < sizeof(cases) / sizeof(cases[0]); t++) {
        MpSim *s = mp_sim_new();
        char name[64];

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        msg_setup_common(s);

        if (cases[t].setup == 1) {
            s->res_zone_pop = 60;
            s->com_zone_pop = 0;
            s->ind_zone_pop = 0;
            s->road_total = 5;
            s->rail_total = 10;
        } else {
            s->res_zone_pop = 0;
            s->com_zone_pop = 0;
            s->ind_zone_pop = 0;
            s->road_total = 40;
            s->rail_total = 10;
        }

        s->res_cap = 0;
        s->com_cap = 0;
        s->ind_cap = 0;
        s->city_time = cases[t].city_time;

        mp_sim_seed(s, seed);
        mp_reset_message_log();
        mp_send_messages(s);

        sprintf(name, "msg_case%d", cases[t].city_time);
        print_message_state(name, s);

        mp_sim_free(s);
    }
}

/* --- 9.2c Avisos: `checkGrowth()` (message.cpp:240) ---
 *
 * Con `(cityTime & 3) == 0` y un cambio de clase de ciudad, el motor avisa
 * UNA vez: la segunda llamada ya no avisa porque `categoryLast` coincide. */
{
    static const int32_t times[] = { 4, 32, 48 };
    size_t t;

    for (t = 0; t < sizeof(times) / sizeof(times[0]); t++) {
        MpSim *s = mp_sim_new();
        char name[64];

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        /* Poblacion 20.000 (clase CITY) contra una poblacion anterior de 100
         * (clase VILLAGE): el motor avisa de que la ciudad ha alcanzado la
         * clase CITY. */
        s->res_pop = 1000;
        s->com_pop = 0;
        s->ind_pop = 0;
        s->total_pop = 1000;
        s->city_pop_last = 100;
        s->city_time = times[t];

        mp_sim_seed(s, seed);
        mp_reset_message_log();
        mp_send_messages(s);

        sprintf(name, "msg_growth%d", times[t]);
        printf("%s_message_count=%d\n", name, (int32_t)mp_message_log_count());
        printf("%s_message_last=%d\n", name, (int32_t)mp_message_log_last());
        printf("%s_category_last=%d\n", name, (int32_t)s->category_last);
        printf("%s_city_pop_last=%d\n", name, (int32_t)s->city_pop_last);

        /* La segunda llamada no debe avisar otra vez. */
        mp_send_messages(s);
        printf("%s_message_count2=%d\n", name,
               (int32_t)mp_message_log_count());

        mp_sim_free(s);
    }
}

/* --- 9.2d Avisos: las ramas `else` de los topes de crecimiento ---
 *
 * Las ramas 26, 28 y 30 tienen un `else` que pone el tope a 0. Aqui las
 * condiciones NO se cumplen, asi que los topes se ponen a 0 y no hay aviso. */
{
    static const int32_t times[] = { 26, 28, 30 };
    size_t t;

    for (t = 0; t < sizeof(times) / sizeof(times[0]); t++) {
        MpSim *s = mp_sim_new();
        char name[64];

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        msg_setup_common(s);
        s->res_pop = 0;
        s->com_pop = 0;
        s->ind_pop = 0;
        s->total_pop = 0;
        s->res_zone_pop = 0;
        s->com_zone_pop = 0;
        s->ind_zone_pop = 0;
        s->road_total = 40;
        s->rail_total = 10;
        s->res_cap = 1;
        s->com_cap = 1;
        s->ind_cap = 1;
        s->city_time = times[t];

        mp_sim_seed(s, seed);
        mp_reset_message_log();
        mp_send_messages(s);

        sprintf(name, "msg_else%d", times[t]);
        print_message_state(name, s);

        mp_sim_free(s);
    }
}

/* --- 9.3 Puntuacion de escenarios (message.cpp:303) --- */
{
    static const struct {
        const char *name;
        int32_t scenario;
        int32_t city_class;
        int32_t city_score;
        int32_t city_yes;
        int32_t traffic_average;
        int32_t crime_average;
    } cases[] = {
        { "dullsville_won",    MP_SC_DULLSVILLE,     MP_CC_METROPOLIS, 600, 60,  0,  0 },
        { "dullsville_lost",   MP_SC_DULLSVILLE,     MP_CC_VILLAGE,    100, 10,  0,  0 },
        { "sanfrancisco_won",  MP_SC_SAN_FRANCISCO,  MP_CC_METROPOLIS, 600, 60,  0,  0 },
        { "sanfrancisco_lost", MP_SC_SAN_FRANCISCO,  MP_CC_CITY,       100, 10,  0,  0 },
        { "hamburg_won",       MP_SC_HAMBURG,        MP_CC_METROPOLIS, 600, 60,  0,  0 },
        { "bern_won",          MP_SC_BERN,           MP_CC_CITY,       600, 60, 70,  0 },
        { "tokyo_won",         MP_SC_TOKYO,          MP_CC_CITY,       600, 60,  0,  0 },
        { "detroit_won",       MP_SC_DETROIT,        MP_CC_CITY,       600, 60,  0, 50 },
        { "boston_won",        MP_SC_BOSTON,         MP_CC_CITY,       600, 60,  0,  0 },
        { "rio_won",           MP_SC_RIO_DE_JANEIRO, MP_CC_CITY,       600, 60,  0,  0 }
    };
    size_t t;

    for (t = 0; t < sizeof(cases) / sizeof(cases[0]); t++) {
        MpSim *s = mp_sim_new();
        char name[64];

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->city_yes = cases[t].city_yes;
        s->city_score = cases[t].city_score;
        s->city_pop = 30000;
        s->city_class = (int16_t)cases[t].city_class;
        s->scenario = cases[t].scenario;
        s->traffic_average = (int16_t)cases[t].traffic_average;
        s->crime_average = (int16_t)cases[t].crime_average;

        mp_sim_seed(s, seed);
        mp_reset_message_log();
        mp_do_scenario_score(s, cases[t].scenario);

        sprintf(name, "score_%s", cases[t].name);
        printf("%s_message_count=%d\n", name, (int32_t)mp_message_log_count());
        printf("%s_message_last=%d\n", name, (int32_t)mp_message_log_last());
        printf("%s_city_score=%d\n", name, (int32_t)s->city_score);
        printf("%s_city_yes=%d\n", name, (int32_t)s->city_yes);
        printf("%s_city_class=%d\n", name, (int32_t)s->city_class);

        mp_sim_free(s);
    }
}

/* --- 9.4 Inundacion (disasters.cpp:375) --- */
{
    static const struct {
        const char *name;
        int32_t flood_count;
        int32_t calls;
        int32_t mixed;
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

    MpPosition pos;

    pos.pos_x = 60;
    pos.pos_y = 50;

    for (t = 0; t < sizeof(cases) / sizeof(cases[0]); t++) {

        MpSim *s = mp_sim_new();
        char name[64];
        int32_t i;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        mp_clear_map(s);
        mp_map_set_tile(s, 60, 50, MP_RIVER);

        if (cases[t].mixed) {
            /* (60,51) es quemable y (59,50) es bosque: las otras dos
             * posiciones vecinas quedan como tierra. */
            mp_map_set_tile(s, 60, 51, MP_ROADS | MP_BURNBIT);
            mp_map_set_tile(s, 59, 50, MP_WOODS5);
        }

        s->flood_count = (int16_t)cases[t].flood_count;

        mp_sim_seed(s, seed);
        mp_reset_message_log();

        for (i = 0; i < cases[t].calls; i++) {
            mp_do_flood(s, &pos);
        }

        sprintf(name, "%s", cases[t].name);
        printf("%s_map=%016llx\n", name, (unsigned long long)hash_tiles(s));
        printf("%s_next_random=%u\n", name, (uint32_t)s->next_random);
        printf("%s_tiles=%04x,%04x,%04x,%04x,%04x\n", name,
               s->map[60][50], s->map[60][49], s->map[61][50], s->map[60][51],
               s->map[59][50]);

        mp_sim_free(s);
    }
}

#endif /* MP_HAVE_POWER && MP_HAVE_MESSAGE && MP_HAVE_DISASTER &&
          MP_HAVE_TOOL && MP_HAVE_GENERATE && MP_HAVE_ZONE */

    /* --- 10. Nucleo de la simulacion (simulate.cpp) ---
     *
     * Compara las trece funciones portadas de `simulate.cpp`. Cada bloque
     * usa un simulador NUEVO, porque estas funciones mutan el estado (y
     * `setValves()` lee el historial del mes anterior, que `take10Census()`
     * desplaza).
     *
     * El lado C++ (tests/ref_main.cpp) imprime EXACTAMENTE las mismas
     * lineas, en el mismo orden y con el mismo formato. */
#if defined(MP_HAVE_SIMULATE)

    /* --- 10.1 Valvulas de demanda (`setValves`, simulate.cpp:546) --- */
    {
        size_t t;

        for (t = 0; t < sizeof(sim_valve_cases) /
                        sizeof(sim_valve_cases[0]); t++) {
            MpSim *s = mp_sim_new();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->res_pop = (int16_t)sim_valve_cases[t].res_pop;
            s->com_pop = (int16_t)sim_valve_cases[t].com_pop;
            s->ind_pop = (int16_t)sim_valve_cases[t].ind_pop;
            s->total_pop = (int16_t)sim_valve_cases[t].total_pop;
            s->res_valve = (int16_t)sim_valve_cases[t].res_valve;
            s->com_valve = (int16_t)sim_valve_cases[t].com_valve;
            s->ind_valve = (int16_t)sim_valve_cases[t].ind_valve;
            s->game_level = sim_valve_cases[t].game_level;
            s->city_tax = (int16_t)sim_valve_cases[t].city_tax;
            s->res_cap = sim_valve_cases[t].caps & 1;
            s->com_cap = (sim_valve_cases[t].caps >> 1) & 1;
            s->ind_cap = (sim_valve_cases[t].caps >> 2) & 1;
            s->external_market = sim_valve_cases[t].external_market;
            s->city_class = MP_CC_CITY;
            s->city_score = 600;
            s->crime_ramp = 40;
            s->pollution_ramp = 20;
            s->land_value_average = 50;
            s->crime_average = 60;
            s->pollution_average = 30;

            /* `setValves()` lee el historial del mes anterior. */
            s->res_hist[1] = 50;
            s->com_hist[1] = 40;
            s->ind_hist[1] = 30;

            mp_set_valves(s);

            sprintf(name, "valve%d", (int)t);
            print_valve_state(name, s);

            mp_sim_free(s);
        }
    }

    /* --- 10.2 Censo (`clearCensus`, `take10Census`, `take120Census`) --- */
    {
        size_t t;

        for (t = 0; t < sizeof(sim_census_cases) /
                        sizeof(sim_census_cases[0]); t++) {
            MpSim *s = mp_sim_new();
            char name[64];
            int32_t x;
            int32_t y;

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            sim_setup_census(s, t);
            sim_fill_history(s);

            s->road_total = 40;
            s->rail_total = 10;
            s->fire_pop = 5;
            s->police_station_pop = 3;
            s->fire_station_pop = 2;
            s->stadium_pop = 1;
            s->coal_power_pop = 1;
            s->nuclear_power_pop = 0;
            s->seaport_pop = 0;
            s->airport_pop = 1;
            s->powered_zone_count = 10;
            s->unpowered_zone_count = 2;
            s->power_stack_pointer = 7;

            /* Mapas de bomberos y policia (y sus mapas de efecto, que
             * `clearCensus()` NO limpia). */
            for (x = 0; x < s->fire_station_map.w; x++) {
                for (y = 0; y < s->fire_station_map.h; y++) {
                    mp_map_set(&s->fire_station_map, x, y, (int16_t)(x * 10 + y));
                    mp_map_set(&s->police_station_map, x, y,
                               (int16_t)(x + y * 10));
                    mp_map_set(&s->fire_station_effect_map, x, y,
                               (int16_t)(x * 3 + y));
                    mp_map_set(&s->police_station_effect_map, x, y,
                               (int16_t)(x + y * 3));
                }
            }

            sprintf(name, "census%d", (int)t);

            printf("%s_fire_station_map_before=%016llx\n", name,
                   (unsigned long long)hash_map(&s->fire_station_map));
            printf("%s_police_station_map_before=%016llx\n", name,
                   (unsigned long long)hash_map(&s->police_station_map));

            mp_clear_census(s);

            print_census_state(name, s);

            /* El censo se repone para que `take10Census()` tenga datos. */
            sim_setup_census(s, t);

            mp_take_10_census(s);
            mp_take_120_census(s);

            print_census_graphs(name, s);

            mp_sim_free(s);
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
            MpSim *s = mp_sim_new();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            s->total_pop = (int16_t)sim_tax_cases[t].total_pop;
            s->land_value_average =
                (int16_t)sim_tax_cases[t].land_value_average;
            s->city_tax_average =
                (int16_t)sim_tax_cases[t].city_tax_average;
            s->road_total = (int16_t)sim_tax_cases[t].road_total;
            s->rail_total = (int16_t)sim_tax_cases[t].rail_total;
            s->police_station_pop =
                (int16_t)sim_tax_cases[t].police_station_pop;
            s->fire_station_pop = (int16_t)sim_tax_cases[t].fire_station_pop;
            s->total_funds = sim_tax_cases[t].total_funds;
            s->tax_fund = sim_tax_cases[t].tax_fund;

            sprintf(name, "tax%d", (int)t);

            mp_collect_tax(s);

            print_tax_state(name, s);

            /* Gastos distintos de los fondos: se recalculan los efectos. */
            s->road_spend = sim_tax_cases[t].road_spend;
            s->police_spend = sim_tax_cases[t].police_spend;
            s->fire_spend = sim_tax_cases[t].fire_spend;

            mp_update_fund_effects(s);

            printf("%s_road_effect=%d\n", name, (int32_t)s->road_effect);
            printf("%s_police_effect=%d\n", name, (int32_t)s->police_effect);
            printf("%s_fire_effect=%d\n", name, (int32_t)s->fire_effect);
            printf("%s_must_draw_budget_after=%d\n", name,
                   (int32_t)s->must_draw_budget);

            mp_sim_free(s);
        }
    }

    /* --- 10.4 Decaimiento de trafico y de crecimiento ---
     *
     * OJO: `trafficDensityMap` tiene BLOQUE 2 (coordenadas de MUNDO) y
     * `rateOfGrowthMap` tiene BLOQUE 8 (coordenadas de BLOQUE). */
    {
        /* Valores que ejercitan todas las ramas de `decTrafficMap()`:
         * cero, <= 24, > 200 y el resto. */
        static const int16_t traffic_values[8] = {
            0, 10, 24, 25, 100, 200, 201, 250
        };

        /* Valores que ejercitan todas las ramas de
         * `decRateOfGrowthMap()`, incluido el recorte a +-200. */
        static const int16_t growth_values[10] = {
            0, 1, 5, 200, 201, -1, -5, -200, -201, 100
        };

        MpSim *s = mp_sim_new();
        int32_t x;
        int32_t y;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        for (x = 0; x < MP_WORLD_W; x += 2) {
            for (y = 0; y < MP_WORLD_H; y += 2) {
                int32_t bx = x / 2;
                int32_t by = y / 2;

                mp_map_world_set(&s->traffic_density_map, x, y,
                                 traffic_values[(bx + by) % 8]);
            }
        }

        for (x = 0; x < s->rate_of_growth_map.w; x++) {
            for (y = 0; y < s->rate_of_growth_map.h; y++) {
                mp_map_set(&s->rate_of_growth_map, x, y,
                           growth_values[(x + y) % 10]);
            }
        }

        mp_dec_traffic_map(s);
        mp_dec_rate_of_growth_map(s);

        printf("decay_traffic_map=%016llx\n",
               (unsigned long long)hash_map(&s->traffic_density_map));
        printf("decay_rate_map=%016llx\n",
               (unsigned long long)hash_map(&s->rate_of_growth_map));

        mp_sim_free(s);
    }

    /* --- 10.5 Memoria e inicializacion (`initSimMemory`) --- */
    {
        MpSim *s = mp_sim_new();

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->res_pop = 500;
        s->com_pop = 200;
        s->ind_pop = 100;
        s->total_pop = 800;
        s->res_valve = 1000;
        s->com_valve = 800;
        s->ind_valve = 600;
        s->crime_ramp = 40;
        s->pollution_ramp = 20;
        s->external_market = 6.0f;
        s->res_cap = 1;
        s->com_cap = 1;
        s->ind_cap = 1;
        s->res_hist[0] = 5;
        s->money_hist[0] = 7;
        s->crime_hist[0] = 9;
        s->pollution_hist[0] = 11;

        mp_init_sim_memory(s);

        printf("initsim_res_hist0=%d\n", (int32_t)s->res_hist[0]);
        printf("initsim_com_hist0=%d\n", (int32_t)s->com_hist[0]);
        printf("initsim_ind_hist0=%d\n", (int32_t)s->ind_hist[0]);
        printf("initsim_money_hist0=%d\n", (int32_t)s->money_hist[0]);
        printf("initsim_money_hist239=%d\n", (int32_t)s->money_hist[239]);
        printf("initsim_crime_hist0=%d\n", (int32_t)s->crime_hist[0]);
        printf("initsim_pollution_hist0=%d\n", (int32_t)s->pollution_hist[0]);
        printf("initsim_crime_ramp=%d\n", (int32_t)s->crime_ramp);
        printf("initsim_pollution_ramp=%d\n", (int32_t)s->pollution_ramp);
        printf("initsim_total_pop=%d\n", (int32_t)s->total_pop);
        printf("initsim_res_valve=%d\n", (int32_t)s->res_valve);
        printf("initsim_com_valve=%d\n", (int32_t)s->com_valve);
        printf("initsim_ind_valve=%d\n", (int32_t)s->ind_valve);
        printf("initsim_res_cap=%d\n", (int32_t)s->res_cap);
        printf("initsim_external_market=0x%08x\n",
               (uint32_t)sim_float_bits(s->external_market));
        printf("initsim_disaster_event=%d\n", (int32_t)s->disaster_event);
        printf("initsim_score_type=%d\n", (int32_t)s->score_type);
        printf("initsim_power_stack_pointer=%d\n",
               (int32_t)s->power_stack_pointer);
        printf("initsim_init_sim_load=%d\n", (int32_t)s->init_sim_load);
        printf("initsim_new_power=%d\n", (int32_t)s->new_power);
        printf("initsim_city_class=%d\n", (int32_t)s->city_class);
        printf("initsim_city_score=%d\n", (int32_t)s->city_score);
        printf("initsim_tax_fund=%d\n", (int32_t)s->tax_fund);

        mp_sim_free(s);
    }

    /* --- 10.6 Carga de ciudad (`simLoadInit`) ---
     *
     * El historial auxiliar se rellena a mano porque en la referencia C++ se
     * reserva con `malloc` y su contenido inicial es indeterminado. */
    {
        MpSim *s = mp_sim_new();

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->misc_hist[1] = 6;    /* Mercado exterior. */
        s->misc_hist[2] = 1000; /* Poblacion residencial. */
        s->misc_hist[3] = 500;  /* Poblacion comercial. */
        s->misc_hist[4] = 300;  /* Poblacion industrial. */
        s->misc_hist[5] = 100;  /* Valvula residencial. */
        s->misc_hist[6] = 50;   /* Valvula comercial. */
        s->misc_hist[7] = -50;  /* Valvula industrial. */
        s->misc_hist[10] = 40;  /* Rampa de crimen. */
        s->misc_hist[11] = 20;  /* Rampa de contaminacion. */
        s->misc_hist[12] = 60;  /* Valor medio del terreno. */
        s->misc_hist[13] = 30;  /* Crimen medio. */
        s->misc_hist[14] = 25;  /* Contaminacion media. */
        s->misc_hist[15] = 1;   /* Nivel de juego. */
        s->misc_hist[16] = 3;   /* Clase de ciudad (CC_CAPITAL). */
        s->misc_hist[17] = 700; /* Puntuacion de la ciudad. */

        s->city_time = 100;
        s->scenario = MP_SC_TOKYO;

        mp_sim_load_init(s);

        printf("load_external_market=0x%08x\n",
               (uint32_t)sim_float_bits(s->external_market));
        printf("load_res_pop=%d\n", (int32_t)s->res_pop);
        printf("load_com_pop=%d\n", (int32_t)s->com_pop);
        printf("load_ind_pop=%d\n", (int32_t)s->ind_pop);
        printf("load_res_valve=%d\n", (int32_t)s->res_valve);
        printf("load_com_valve=%d\n", (int32_t)s->com_valve);
        printf("load_ind_valve=%d\n", (int32_t)s->ind_valve);
        printf("load_crime_ramp=%d\n", (int32_t)s->crime_ramp);
        printf("load_pollution_ramp=%d\n", (int32_t)s->pollution_ramp);
        printf("load_land_value_average=%d\n",
               (int32_t)s->land_value_average);
        printf("load_crime_average=%d\n", (int32_t)s->crime_average);
        printf("load_pollution_average=%d\n", (int32_t)s->pollution_average);
        printf("load_game_level=%d\n", (int32_t)s->game_level);
        printf("load_city_time=%d\n", (int32_t)s->city_time);
        printf("load_city_class=%d\n", (int32_t)s->city_class);
        printf("load_city_score=%d\n", (int32_t)s->city_score);
        printf("load_city_tax_average=%d\n", (int32_t)s->city_tax_average);
        printf("load_road_effect=%d\n", (int32_t)s->road_effect);
        printf("load_police_effect=%d\n", (int32_t)s->police_effect);
        printf("load_fire_effect=%d\n", (int32_t)s->fire_effect);
        printf("load_tax_flag=%d\n", (int32_t)s->tax_flag);
        printf("load_tax_fund=%d\n", (int32_t)s->tax_fund);
        printf("load_disaster_event=%d\n", (int32_t)s->disaster_event);
        printf("load_disaster_wait=%d\n", (int32_t)s->disaster_wait);
        printf("load_score_type=%d\n", (int32_t)s->score_type);
        printf("load_score_wait=%d\n", (int32_t)s->score_wait);
        printf("load_init_sim_load=%d\n", (int32_t)s->init_sim_load);
        printf("load_power_grid_map=%016llx\n",
               (unsigned long long)hash_map(&s->power_grid_map));

        mp_sim_free(s);
    }

    /* --- 10.7 Escombros aleatorios (`randomRubble`) --- */
    {
        MpSim *s = mp_sim_new();
        int32_t i;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        mp_sim_seed(s, seed);

        for (i = 0; i < 8; i++) {
            printf("rubble%d_tile=%04x\n", (int)i,
                   (uint32_t)mp_random_rubble(s));
        }

        printf("rubble_next_random=%u\n", (uint32_t)s->next_random);

        mp_sim_free(s);
    }

    /* --- 11. Ciclo COMPLETO de simulacion (mapScan + 16 fases) --- */
    /*
     * Ciudad pequena + 2000 frames del ciclo real de 16 fases (125 meses de
     * tiempo de juego). Se comparan el mapa de tiles, los 13 mapas de la
     * simulacion, los contadores de estado, el estado del PRNG y la secuencia
     * de avisos.
     *
     * `enable_disasters = 0`: `doDisasters()` (disasters.cpp:82) todavia NO
     * esta portado y consume PRNG, de modo que con desastres activados las dos
     * ramas divergen. Se activa cuando se porte `disasters.cpp`.
     */
    {
        MpSim *s = tool_sim_new(seed);
        int32_t sim11_tools[12];
        int trace = (getenv("MP_SIM_TRACE") != NULL);
        int32_t i;

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        s->total_funds = 50000;
        s->enable_disasters = 1;
        mp_sim_set_speed(s, 3);

        /* Arranque de ciudad nueva: `doSimInit()` deja `init_sim_load = 0`
         * (dentro de `initSimMemory()`), que es lo que permite que el ciclo
         * de 16 fases avance. */
        s->init_sim_load = 2;
        mp_do_sim_init(s);

        /* Solar plano: el terreno generado no es plano y las herramientas de
         * zona y edificio necesitarian terreno despejado. */
        tool_clear_site(s, 20, 20, 40, 30);

        /* Carreteras: una horizontal y otra vertical. */
        mp_tool_drag(s, MP_TOOL_ROAD, 22, 45, 58, 45);
        mp_tool_drag(s, MP_TOOL_ROAD, 24, 25, 24, 55);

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
        mp_tool_drag(s, MP_TOOL_WIRE, 31, 26, 31, 44);
        mp_tool_drag(s, MP_TOOL_WIRE, 26, 45, 55, 45);

        /* Zonas a lo largo de la carretera. */
        sim11_tools[0] = mp_do_tool(s, MP_TOOL_RESIDENTIAL, 26, 43);
        sim11_tools[1] = mp_do_tool(s, MP_TOOL_RESIDENTIAL, 30, 43);
        sim11_tools[2] = mp_do_tool(s, MP_TOOL_RESIDENTIAL, 34, 43);
        sim11_tools[3] = mp_do_tool(s, MP_TOOL_RESIDENTIAL, 38, 43);
        sim11_tools[4] = mp_do_tool(s, MP_TOOL_RESIDENTIAL, 42, 43);
        sim11_tools[5] = mp_do_tool(s, MP_TOOL_COMMERCIAL, 46, 43);
        sim11_tools[6] = mp_do_tool(s, MP_TOOL_COMMERCIAL, 50, 43);
        sim11_tools[7] = mp_do_tool(s, MP_TOOL_INDUSTRIAL, 54, 43);

        /* Edificios. */
        sim11_tools[8] = mp_do_tool(s, MP_TOOL_COALPOWER, 28, 31);
        sim11_tools[9] = mp_do_tool(s, MP_TOOL_FIRESTATION, 33, 37);
        sim11_tools[10] = mp_do_tool(s, MP_TOOL_POLICESTATION, 33, 41);
        sim11_tools[11] = mp_do_tool(s, MP_TOOL_STADIUM, 50, 30);

        for (i = 0; i < 12; i++) {
            printf("sim11_tool%d=%d\n", (int)i, (int32_t)sim11_tools[i]);
        }

        mp_reset_message_log();

        for (i = 0; i < 8000; i++) {
            mp_sim_frame(s);

            if (trace) {
                printf("trace=%d map=%016llx pop=%d res=%d com=%d ind=%d "
                       "rand=%u\n",
                       (int32_t)i,
                       (unsigned long long)hash_tiles(s),
                       (int32_t)s->total_pop, (int32_t)s->res_pop,
                       (int32_t)s->com_pop, (int32_t)s->ind_pop,
                       (uint32_t)s->next_random);
                printf("tracem=%d pop=%016llx traf=%016llx poll=%016llx "
                       "land=%016llx crime=%016llx terr=%016llx "
                       "fire=%016llx firee=%016llx pol=%016llx pole=%016llx "
                       "pwr=%016llx rog=%016llx comr=%016llx\n",
                       (int32_t)i,
                       (unsigned long long)hash_map(&s->population_density_map),
                       (unsigned long long)hash_map(&s->traffic_density_map),
                       (unsigned long long)hash_map(&s->pollution_density_map),
                       (unsigned long long)hash_map(&s->land_value_map),
                       (unsigned long long)hash_map(&s->crime_rate_map),
                       (unsigned long long)hash_map(&s->terrain_density_map),
                       (unsigned long long)hash_map(&s->fire_station_map),
                       (unsigned long long)hash_map(&s->fire_station_effect_map),
                       (unsigned long long)hash_map(&s->police_station_map),
                       (unsigned long long)hash_map(&s->police_station_effect_map),
                       (unsigned long long)hash_map(&s->power_grid_map),
                       (unsigned long long)hash_map(&s->rate_of_growth_map),
                       (unsigned long long)hash_map(&s->com_rate_map));
            }
        }

        printf("sim11_map=%016llx\n", (unsigned long long)hash_tiles(s));
        printf("sim11_population=%016llx\n",
               (unsigned long long)hash_map(&s->population_density_map));
        printf("sim11_traffic=%016llx\n",
               (unsigned long long)hash_map(&s->traffic_density_map));
        printf("sim11_pollution=%016llx\n",
               (unsigned long long)hash_map(&s->pollution_density_map));
        printf("sim11_landvalue=%016llx\n",
               (unsigned long long)hash_map(&s->land_value_map));
        printf("sim11_crime=%016llx\n",
               (unsigned long long)hash_map(&s->crime_rate_map));
        printf("sim11_terrain=%016llx\n",
               (unsigned long long)hash_map(&s->terrain_density_map));
        printf("sim11_firestation=%016llx\n",
               (unsigned long long)hash_map(&s->fire_station_map));
        printf("sim11_firestation_effect=%016llx\n",
               (unsigned long long)hash_map(&s->fire_station_effect_map));
        printf("sim11_policestation=%016llx\n",
               (unsigned long long)hash_map(&s->police_station_map));
        printf("sim11_policestation_effect=%016llx\n",
               (unsigned long long)hash_map(&s->police_station_effect_map));
        printf("sim11_power_grid=%016llx\n",
               (unsigned long long)hash_map(&s->power_grid_map));
        printf("sim11_rate_of_growth=%016llx\n",
               (unsigned long long)hash_map(&s->rate_of_growth_map));
        printf("sim11_com_rate=%016llx\n",
               (unsigned long long)hash_map(&s->com_rate_map));
        printf("sim11_total_pop=%d\n", (int32_t)s->total_pop);
        printf("sim11_res_pop=%d\n", (int32_t)s->res_pop);
        printf("sim11_com_pop=%d\n", (int32_t)s->com_pop);
        printf("sim11_ind_pop=%d\n", (int32_t)s->ind_pop);
        printf("sim11_res_valve=%d\n", (int32_t)s->res_valve);
        printf("sim11_com_valve=%d\n", (int32_t)s->com_valve);
        printf("sim11_ind_valve=%d\n", (int32_t)s->ind_valve);
        printf("sim11_total_funds=%d\n", (int32_t)s->total_funds);
        printf("sim11_city_score=%d\n", (int32_t)s->city_score);
        printf("sim11_city_class=%d\n", (int32_t)s->city_class);
        printf("sim11_city_time=%d\n", (int32_t)s->city_time);
        printf("sim11_road_total=%d\n", (int32_t)s->road_total);
        printf("sim11_rail_total=%d\n", (int32_t)s->rail_total);
        printf("sim11_fire_pop=%d\n", (int32_t)s->fire_pop);
        printf("sim11_hospital_pop=%d\n", (int32_t)s->hospital_pop);
        printf("sim11_church_pop=%d\n", (int32_t)s->church_pop);
        printf("sim11_stadium_pop=%d\n", (int32_t)s->stadium_pop);
        printf("sim11_police_station_pop=%d\n",
               (int32_t)s->police_station_pop);
        printf("sim11_fire_station_pop=%d\n", (int32_t)s->fire_station_pop);
        printf("sim11_coal_power_pop=%d\n", (int32_t)s->coal_power_pop);
        printf("sim11_nuclear_power_pop=%d\n",
               (int32_t)s->nuclear_power_pop);
        printf("sim11_seaport_pop=%d\n", (int32_t)s->seaport_pop);
        printf("sim11_airport_pop=%d\n", (int32_t)s->airport_pop);
        printf("sim11_powered_zone_count=%d\n",
               (int32_t)s->powered_zone_count);
        printf("sim11_unpowered_zone_count=%d\n",
               (int32_t)s->unpowered_zone_count);
        printf("sim11_next_random=%u\n", (uint32_t)s->next_random);
        printf("sim11_message_count=%d\n", (int32_t)mp_message_log_count());
        printf("sim11_message_last=%d\n", (int32_t)mp_message_log_last());

        mp_sim_free(s);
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
            MpSim *s = tool_sim_new(seed);
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            mp_sim_seed(s, seed);
            s->pollution_average = 70;   /* habilita el monstruo */
            s->enable_disasters = 1;

            /* Zona "vulnerable" (residencial) para que el terremoto y los
             * incendios tengan tiles que destruir: el terreno generado no
             * tiene ninguna zona. */
            {
                int32_t vx, vy;
                for (vx = 20; vx < 60; vx++) {
                    for (vy = 20; vy < 60; vy++) {
                        s->map[vx][vy] = (MapValue)(MP_RESBASE + 1);
                    }
                }
            }

            switch (disasters[t].kind) {
                case 0: mp_set_fire(s); break;
                case 1: mp_make_fire(s); break;
                case 2: mp_make_earthquake(s); break;
                case 3: mp_make_flood(s); break;
                case 4: mp_make_fire_bombs(s); break;
                case 5: mp_make_monster(s); break;
                case 6: mp_make_tornado(s); break;
                case 7: mp_do_disasters(s); break;
                default: break;
            }

            sprintf(name, "dis_%s", disasters[t].name);
            printf("%s_map=%016llx\n", name,
                   (unsigned long long)hash_tiles(s));
            printf("%s_rand=%u\n", name, (uint32_t)s->next_random);
            printf("%s_flood=%d\n", name, (int32_t)s->flood_count);
            printf("%s_messages=%d\n", name, (int32_t)mp_message_log_count());
            printf("%s_last=%d\n", name, (int32_t)mp_message_log_last());

            mp_sim_free(s);
        }
    }

    /* --- 12.2 Desastres de escenario (`scenarioDisaster`) --- */
    {
        static const int32_t scenarios[] = {
            MP_SC_DULLSVILLE, MP_SC_SAN_FRANCISCO, MP_SC_HAMBURG, MP_SC_BERN,
            MP_SC_TOKYO, MP_SC_DETROIT, MP_SC_BOSTON, MP_SC_RIO_DE_JANEIRO
        };
        size_t t;

        for (t = 0; t < sizeof(scenarios) / sizeof(scenarios[0]); t++) {
            MpSim *s = tool_sim_new(seed);
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            mp_sim_seed(s, seed);
            s->pollution_average = 70;
            s->enable_disasters = 1;
            s->disaster_event = scenarios[t];
            s->disaster_wait = 1;

            mp_scenario_disaster(s);

            sprintf(name, "disc_%d", scenarios[t]);
            printf("%s_map=%016llx\n", name,
                   (unsigned long long)hash_tiles(s));
            printf("%s_rand=%u\n", name, (uint32_t)s->next_random);
            printf("%s_flood=%d\n", name, (int32_t)s->flood_count);
            printf("%s_event=%d\n", name, (int32_t)s->disaster_event);
            printf("%s_wait=%d\n", name, (int32_t)s->disaster_wait);
            printf("%s_messages=%d\n", name, (int32_t)mp_message_log_count());
            printf("%s_last=%d\n", name, (int32_t)mp_message_log_last());

            mp_sim_free(s);
        }
    }

#endif /* MP_HAVE_SIMULATE */

    /* --- 13. Ficheros de ciudad y escenarios (fileio.cpp) --- */
#if defined(MP_HAVE_FILEIO) && defined(MP_HAVE_UTIL) && \
    defined(MP_HAVE_SIMULATE) && defined(MP_HAVE_GENERATE)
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
        MpSim *s = mp_sim_new();
        const char *path = "/tmp/mp_test_city";

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        mp_generate_map(s, seed);
        s->total_funds = 12345;
        s->city_tax = 9;
        mp_sim_set_speed(s, 2);
        mp_set_auto_bulldoze(s, 0);
        mp_set_auto_budget(s, 0);
        mp_set_auto_goto(s, 0);
        mp_set_enable_sound(s, 0);
        s->police_percent = 0.25f;
        s->fire_percent = 0.5f;
        s->road_percent = 0.75f;
        s->city_time = 137;
        s->res_hist[0] = 11;
        s->com_hist[0] = 22;
        s->ind_hist[0] = 33;
        s->money_hist[0] = 44;
        s->crime_hist[0] = 55;
        s->pollution_hist[0] = 66;

        mp_save_file(s, path);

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

        mp_sim_free(s);

        /* Cargar de nuevo y comprobar el estado. */
        s = mp_sim_new();

        if (s == NULL) {
            fprintf(stderr, "No se pudo crear el simulador\n");
            return 2;
        }

        printf("load_ok=%d\n", (int32_t)(mp_load_file(s, path) ? 1 : 0));
        printf("load_map=%016llx\n",
               (unsigned long long)hash_tiles(s));
        printf("load_funds=%d\n", (int32_t)s->total_funds);
        printf("load_city_time=%d\n", (int32_t)s->city_time);
        printf("load_tax=%d\n", (int32_t)s->city_tax);
        printf("load_speed=%d\n", (int32_t)s->sim_speed);
        printf("load_police_pct=0x%08x\n",
               (uint32_t)float_bits(s->police_percent));
        printf("load_fire_pct=0x%08x\n",
               (uint32_t)float_bits(s->fire_percent));
        printf("load_road_pct=0x%08x\n",
               (uint32_t)float_bits(s->road_percent));
        printf("load_auto_bulldoze=%d\n", (int32_t)s->auto_bulldoze);
        printf("load_auto_budget=%d\n", (int32_t)s->auto_budget);
        printf("load_auto_goto=%d\n", (int32_t)s->auto_goto);
        printf("load_enable_sound=%d\n", (int32_t)s->enable_sound);
        printf("load_scenario=%d\n", (int32_t)s->scenario);
        printf("load_init_sim_load=%d\n", (int32_t)s->init_sim_load);
        printf("load_res_hist0=%d\n", (int32_t)s->res_hist[0]);
        printf("load_com_hist0=%d\n", (int32_t)s->com_hist[0]);
        printf("load_ind_hist0=%d\n", (int32_t)s->ind_hist[0]);
        printf("load_money_hist0=%d\n", (int32_t)s->money_hist[0]);
        printf("load_crime_hist0=%d\n", (int32_t)s->crime_hist[0]);
        printf("load_pollution_hist0=%d\n", (int32_t)s->pollution_hist[0]);

        mp_sim_free(s);
    }

    /* --- 13.2 Los ocho escenarios --- */
    {
        static const int32_t scenarios[] = {
            MP_SC_DULLSVILLE, MP_SC_SAN_FRANCISCO, MP_SC_HAMBURG, MP_SC_BERN,
            MP_SC_TOKYO, MP_SC_DETROIT, MP_SC_BOSTON, MP_SC_RIO_DE_JANEIRO
        };
        size_t t;

        for (t = 0; t < sizeof(scenarios) / sizeof(scenarios[0]); t++) {
            MpSim *s = mp_sim_new();
            char name[64];

            if (s == NULL) {
                fprintf(stderr, "No se pudo crear el simulador\n");
                return 2;
            }

            mp_load_scenario(s, scenarios[t], "../MicropolisCore/res");

            sprintf(name, "scen_%d", (int32_t)scenarios[t]);
            printf("%s_map=%016llx\n", name,
                   (unsigned long long)hash_tiles(s));
            printf("%s_rand=%u\n", name, (uint32_t)s->next_random);
            printf("%s_funds=%d\n", name, (int32_t)s->total_funds);
            printf("%s_city_time=%d\n", name, (int32_t)s->city_time);
            printf("%s_scenario=%d\n", name, (int32_t)s->scenario);
            printf("%s_tax=%d\n", name, (int32_t)s->city_tax);
            printf("%s_level=%d\n", name, (int32_t)s->game_level);
            printf("%s_speed=%d\n", name, (int32_t)s->sim_speed);
            printf("%s_init_sim_load=%d\n", name, (int32_t)s->init_sim_load);

            mp_sim_free(s);
        }
    }
#endif /* MP_HAVE_FILEIO && MP_HAVE_UTIL && MP_HAVE_SIMULATE &&
          MP_HAVE_GENERATE */

    mp_sim_free(sim);

    return 0;
}
