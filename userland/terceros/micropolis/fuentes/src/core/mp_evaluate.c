/* mp_evaluate.c
 *
 * Micropolis C -- evaluacion de la ciudad (puntuacion y quejas).
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/evaluate.cpp.
 *
 * PARIDAD
 * -------
 * Este fichero es una traduccion mecanica del C++ original. Se conservan
 * deliberadamente las rarezas del upstream (truncamientos a `short`,
 * comparaciones con `>` en lugar de `>=`, la division entera previa en
 * `getTrafficAverage()`, la mezcla de `float` y `double` en `getScore()`,
 * etc.). Cada una de ellas lleva un comentario que lo indica.
 *
 * TIPOS
 * -----
 *   `short` -> int16_t
 *   `int`   -> int32_t
 *   `bool`  -> int
 *   `Quad`  -> int32_t
 *
 * Los truncamientos a 16 bits que el C++ produce al asignar a un `short`
 * se reproducen con casts explicitos a int16_t.
 *
 * QUIRK: LA LECTURA FUERA DE LIMITES DE `problemTable[PROBNUM]`
 * -----------------------------------------------------------
 * `voteProblems()` recorre los problemas con el comparador
 *
 *     if (problem > PROBNUM) { problem = 0; }        (evaluate.cpp:293)
 *
 * Es decir, elcomparador es `>` y NO `>=`, asi que `problem` llega a valer
 * PROBNUM (10) y se LEE `problemTable[10]` de un array de PROBNUM (10)
 * elementos. El upstream escribe tambien `problemVotes[10]`.
 *
 * En la clase C++ los dos arrays son contiguos:
 *
 *     short problemVotes[PROBNUM];      // micropolis.h:1649
 *     short problemOrder[CVP_PROBLEM_COMPLAINTS];  // micropolis.h:1657
 *
 * de modo que `&problemVotes[10] == &problemOrder[0]`: el voto extra
 * acaba en `problemOrder[0]`, que la fase posterior de ordenacion
 * (`doProblems`) sobrescribe. Verificado con `tests/eval_probe.cpp`: una
 * replicacion manual con un array de 11 elementos y el indice 10 puesto a 0
 * produce exactamente el mismo `problemVotes` y `problemOrder` que el
 * upstream (los 65536 valores posibles del indice 10 dan el mismo resultado).
 *
 * DECISION DEL PORT: se usan arrays de MP_PROBNUM + 1 (11) elementos con el
 * indice 10 inicializado a 0 de forma explicita. `problem_votes` y
 * `problem_order` son campos separados en `MpSim` (no hay solapamiento), asi
 * que el valor del indice 10 de `problem_votes` NO corrompe `problem_order`:
 * es una diferencia sin efecto observable, porque el upstream lo sobreescribe
 * despues. Lo que si importa es que la LECTURA del indice 10 de la tabla de
 * problemas se haga (y devuelva 0), porque de ella depende el bucle de votos.
 *
 * COMA FLOTANTE
 * -------------
 * La referencia C++ se compila con `-msse2 -mfpmath=sse` (ver Makefile.ref)
 * para que `float` se evalue en precision simple, igual que en el port. Por
 * eso aqui se usa `float` exactamente donde el original usa `float`, y
 * `double` donde el original mezcla literales doubles.
 */

#include "mp_evaluate.h"

/* ------------------------------------------------------------------ */
/* Constantes locales                                                  */
/* ------------------------------------------------------------------ */

/**
 * Limite de intentos de votacion (`voteProblems`).
 *
 * El bucle del upstream sale siempre por `loopCount == 600` (nunca por
 * `voteCount == 100`), porque la tabla de problemas casi nunca puntua lo
 * bastante como para alcanzar 100 votos.
 */
#define MP_VOTE_LOOP_LIMIT 600

/**
 * Numero maximo de votos por problema (`voteProblems`).
 */
#define MP_VOTE_COUNT_LIMIT 100

/**
 * Rango del PRNG usado para votar un problema (`getRandom(300)`).
 */
#define MP_VOTE_RANGE 300

/**
 * Rango del PRNG usado para votar al alcalde (`getRandom(1000)`).
 */
#define MP_MAYOR_VOTE_RANGE 1000

/**
 * Numero de votos del alcalde (`doVotes`).
 */
#define MP_MAYOR_VOTE_COUNT 100

/**
 * Valor maximo de los problemas de la tabla (`clamp` del original).
 */
#define MP_PROBLEM_MAX 256

/**
 * Puntuacion maxima de la ciudad (`clamp` del original).
 */
#define MP_SCORE_MAX 1000

/* ------------------------------------------------------------------ */
/* Evaluacion de la ciudad                                             */
/* ------------------------------------------------------------------ */

/**
 * Inicializa las variables de evaluacion (port de `Micropolis::evalInit`).
 */
void mp_eval_init(MpSim *sim)
{
    int i;

    sim->city_yes = 0;
    sim->city_pop = 0;
    sim->city_pop_delta = 0;
    sim->city_assessed_value = 0;
    sim->city_class = MP_CC_VILLAGE;
    sim->city_score = 500;
    sim->city_score_delta = 0;

    for (i = 0; i < MP_PROBNUM; i++) {
        sim->problem_votes[i] = 0;
    }

    /* Indice 10: en el upstream esta fuera de rango (ver la cabecera del
     * fichero). Aqui se mantiene a 0 de forma explicita. */
    sim->problem_votes[MP_PROBNUM] = 0;

    for (i = 0; i < MP_CVP_PROBLEM_COMPLAINTS; i++) {
        sim->problem_order[i] = MP_CVP_NUMPROBLEMS;
    }
}

/**
 * Evalua la ciudad (port de `Micropolis::cityEvaluation`).
 */
void mp_city_evaluation(MpSim *sim)
{
    if (sim->total_pop > 0) {
        int16_t problem_table[MP_PROBNUM + 1];
        int z;

        /* Upstream: `short problemTable[PROBNUM]` (10 elementos). Aqui se
         * reservan 11 porque `voteProblems()` llega a leer el indice 10
         * (ver la cabecera del fichero). El valor de ese indice es 0. */
        for (z = 0; z < MP_PROBNUM; z++) {
            problem_table[z] = 0;
        }
        problem_table[MP_PROBNUM] = 0;

        mp_get_assessed_value(sim);
        mp_do_pop_num(sim);
        mp_do_problems(sim, problem_table);
        mp_get_score(sim, problem_table);
        mp_do_votes(sim); /* Como va el alcalde? */
        mp_change_eval(sim);
    } else {
        mp_eval_init(sim);
        sim->city_yes = 50; /* Sin poblacion no hay votos: 50/50. */
        mp_change_eval(sim);
    }
}

/**
 * Calcula el valor tasado de la ciudad
 * (port de `Micropolis::getAssessedValue`).
 */
void mp_get_assessed_value(MpSim *sim)
{
    int32_t z;

    z = sim->road_total * 5;
    z += sim->rail_total * 10;
    z += sim->police_station_pop * 1000;
    z += sim->fire_station_pop * 1000;
    z += sim->hospital_pop * 400;
    z += sim->stadium_pop * 3000;
    z += sim->seaport_pop * 5000;
    z += sim->airport_pop * 10000;
    z += sim->coal_power_pop * 3000;
    z += sim->nuclear_power_pop * 6000;

    sim->city_assessed_value = z * 1000;
}

/**
 * Calcula la poblacion de la ciudad y su clasificacion
 * (port de `Micropolis::doPopNum`).
 */
void mp_do_pop_num(MpSim *sim)
{
    int32_t old_city_pop = sim->city_pop;

    sim->city_pop = mp_get_population(sim);

    if (old_city_pop == -1) {
        old_city_pop = sim->city_pop;
    }

    sim->city_pop_delta = sim->city_pop - old_city_pop;
    sim->city_class = (int16_t)mp_get_city_class(sim->city_pop);
}

/**
 * Poblacion de la ciudad (port de `Micropolis::getPopulation`).
 *
 * Upstream: `Quad pop = (resPop + (comPop + indPop) * 8L) * 20L;`
 * Con `-m32` los literales `8L`/`20L` son `long` de 32 bits: mismo rango
 * que int32_t.
 */
int32_t mp_get_population(const MpSim *sim)
{
    int32_t pop = (int32_t)((sim->res_pop + (sim->com_pop + sim->ind_pop) * 8) * 20);

    return pop;
}

void mp_censo_guardar(MpSim *sim)
{
    sim->censo_res = sim->res_pop;
    sim->censo_com = sim->com_pop;
    sim->censo_ind = sim->ind_pop;
}

int32_t mp_poblacion_censada(const MpSim *sim)
{
    return (int32_t)((sim->censo_res + (sim->censo_com + sim->censo_ind) * 8) * 20);
}

/* La fase siguiente a ejecutar (phase_cycle) 1..8 es un trozo del recorrido del mapa: el censo aun esta a medias. */
int mp_censo_parcial(const MpSim *sim)
{
    int f = sim->phase_cycle & 15;
    return f >= 1 && f <= 8;
}

/**
 * Clasifica la ciudad segun su poblacion
 * (port de `Micropolis::getCityClass`).
 *
 * Upstream: comparaciones `>` (no `>=`).
 */
int32_t mp_get_city_class(int32_t city_population)
{
    int32_t city_classification = MP_CC_VILLAGE;

    if (city_population > 2000) {
        city_classification = MP_CC_TOWN;
    }
    if (city_population > 10000) {
        city_classification = MP_CC_CITY;
    }
    if (city_population > 50000) {
        city_classification = MP_CC_CAPITAL;
    }
    if (city_population > 100000) {
        city_classification = MP_CC_METROPOLIS;
    }
    if (city_population > 500000) {
        city_classification = MP_CC_MEGALOPOLIS;
    }

    return city_classification;
}

/* ------------------------------------------------------------------ */
/* Problemas de la ciudad                                              */
/* ------------------------------------------------------------------ */

/**
 * Evalua los problemas de la ciudad y ordena las quejas
 * (port de `Micropolis::doProblems`).
 */
void mp_do_problems(MpSim *sim, int16_t problem_table[MP_PROBNUM + 1])
{
    int problem_taken[MP_PROBNUM];
    int z;
    int i;

    for (z = 0; z < MP_PROBNUM; z++) {
        problem_taken[z] = 0;
        problem_table[z] = 0;
    }

    problem_table[MP_CVP_CRIME] = sim->crime_average;              /* Crimen */
    problem_table[MP_CVP_POLLUTION] = sim->pollution_average;      /* Contaminacion */
    /* Upstream: `landValueAverage * 7 / 10` en aritmetica ENTERA (el
     * truncamiento a `short` ocurre al asignar). */
    problem_table[MP_CVP_HOUSING] =
        (int16_t)(sim->land_value_average * 7 / 10);                /* Vivienda */
    problem_table[MP_CVP_TAXES] = (int16_t)(sim->city_tax * 10);   /* Impuestos */
    problem_table[MP_CVP_TRAFFIC] = mp_get_traffic_average(sim);   /* Trafico */
    problem_table[MP_CVP_UNEMPLOYMENT] = mp_get_unemployment(sim); /* Desempleo */
    problem_table[MP_CVP_FIRE] = mp_get_fire_severity(sim);         /* Incendios */

    mp_vote_problems(sim, problem_table);

    for (z = 0; z < MP_CVP_PROBLEM_COMPLAINTS; z++) {

        /* Busca el problema mas grave que aun no se haya tomado. */
        int max_votes = 0;
        int best_problem = MP_CVP_NUMPROBLEMS;

        for (i = 0; i < MP_CVP_NUMPROBLEMS; i++) {
            if ((sim->problem_votes[i] > max_votes) &&
                (!problem_taken[i])) {
                best_problem = i;
                max_votes = sim->problem_votes[i];
            }
        }

        /* `best_problem == MP_CVP_NUMPROBLEMS` significa que no hay
         * ningun problema: se repite el procedimiento y sale el mismo
         * resultado. */
        sim->problem_order[z] = (int16_t)best_problem;
        if (best_problem < MP_CVP_NUMPROBLEMS) {
            problem_taken[best_problem] = 1;
        }
    }
}

/**
 * Registra los votos sobre los problemas (port de
 * `Micropolis::voteProblems`).
 *
 * QUIRK: el comparador `problem > MP_PROBNUM` (y no `>=`) hace que se lea
 * `problem_table[MP_PROBNUM]` y se escriba `problem_votes[MP_PROBNUM]`.
 * Ver la cabecera del fichero.
 */
void mp_vote_problems(MpSim *sim, const int16_t problem_table[MP_PROBNUM + 1])
{
    int problem = 0;   /* Problema al que se vota */
    int vote_count = 0; /* Numero de votos */
    int loop_count = 0; /* Numero de intentos */
    int z;

    for (z = 0; z < MP_PROBNUM; z++) {
        sim->problem_votes[z] = 0;
    }

    /* Indice 10: el upstream lo escribe (sobre `problemOrder[0]`). Aqui se
     * mantiene separado y a 0 antes de votar. */
    sim->problem_votes[MP_PROBNUM] = 0;

    while (vote_count < MP_VOTE_COUNT_LIMIT &&
           loop_count < MP_VOTE_LOOP_LIMIT) {

        if (mp_get_random(sim, MP_VOTE_RANGE) < problem_table[problem]) {
            sim->problem_votes[problem]++;
            vote_count++;
        }

        problem++;

        /* Upstream: `if (problem > PROBNUM)`. Con `>=` nunca se tocaria el
         * indice 10 y la paridad con el original se perderia. */
        if (problem > MP_PROBNUM) {
            problem = 0;
        }

        loop_count++;
    }
}

/**
 * Trafico medio de la ciudad (port de `Micropolis::getTrafficAverage`).
 *
 * El `MAP_BLOCKSIZE` de `landValueMap` es 2, igual que el bloque de los
 * mapas del port.
 */
int16_t mp_get_traffic_average(MpSim *sim)
{
    int32_t traffic_total;
    int16_t x;
    int16_t y;
    int16_t count;

    traffic_total = 0;
    count = 1;

    for (x = 0; x < MP_WORLD_W; x += 2) {
        for (y = 0; y < MP_WORLD_H; y += 2) {
            if (mp_map_world_get(&sim->land_value_map, x, y) > 0) {
                traffic_total += mp_map_world_get(&sim->traffic_density_map,
                                                 x, y);
                count++;
            }
        }
    }

    /* Upstream: `(short)((trafficTotal / count) * 2.4)`: la division es
     * entera y solo despues se multiplica por 2.4 (double). */
    sim->traffic_average = (int16_t)((double)(traffic_total / count) * 2.4);

    return sim->traffic_average;
}

/**
 * Gravedad del desempleo (port de `Micropolis::getUnemployment`).
 */
int16_t mp_get_unemployment(const MpSim *sim)
{
    /* Upstream: `short b = (comPop + indPop) * 8;` (trunca a 16 bits). */
    int16_t b = (int16_t)((sim->com_pop + sim->ind_pop) * 8);

    if (b == 0) {
        return 0;
    }

    /* Ratio de poblacion total / workforce. Al menos 1. */
    float r = ((float)sim->res_pop) / b;

    /* (r - 1) es la fraccion de ciudadanos sin empleo. */
    b = (int16_t)((r - 1) * 255);

    /* Upstream: `min(b, (short)255)`. */
    return (int16_t)MP_MIN(b, (int16_t)255);
}

/**
 * Gravedad de los incendios (port de `Micropolis::getFireSeverity`).
 */
int16_t mp_get_fire_severity(const MpSim *sim)
{
    /* Upstream: `min(firePop * 5, 255)` (ambos `int`). */
    return (int16_t)MP_MIN((int32_t)sim->fire_pop * 5, 255);
}

/* ------------------------------------------------------------------ */
/* Puntuacion                                                          */
/* ------------------------------------------------------------------ */

/**
 * Calcula la puntuacion total de la ciudad
 * (port de `Micropolis::getScore`).
 */
void mp_get_score(MpSim *sim, const int16_t problem_table[MP_PROBNUM + 1])
{
    int32_t x;
    int32_t z;
    int16_t city_score_last;

    city_score_last = sim->city_score;
    x = 0;

    for (z = 0; z < MP_CVP_NUMPROBLEMS; z++) {
        x += problem_table[z]; /* suma los 7 problemas */
    }

    x = x / 3;                 /* 7 + 2 de media */
    x = MP_MIN(x, MP_PROBLEM_MAX);

    z = mp_clamp32((256 - x) * 4, 0, MP_SCORE_MAX);

    if (sim->res_cap) {
        z = (int32_t)(z * 0.85);
    }

    if (sim->com_cap) {
        z = (int32_t)(z * 0.85);
    }

    if (sim->ind_cap) {
        z = (int32_t)(z * 0.85);
    }

    if (sim->road_effect < MP_MAX_ROAD_EFFECT) {
        z -= MP_MAX_ROAD_EFFECT - sim->road_effect;
    }

    if (sim->police_effect < MP_MAX_POLICE_STATION_EFFECT) {
        /* 10.0001 = 10000.1 / 1000, 1/10.0001 es aproximadamente 0.1.
         * Upstream: `policeEffect / (10.0001 * MAX_POLICE_STATION_EFFECT)`
         * es una division en `double` (el literal 10.0001 es double). */
        z = (int32_t)(z * (0.9 + ((double)sim->police_effect /
                                  (10.0001 * MP_MAX_POLICE_STATION_EFFECT))));
    }

    if (sim->fire_effect < MP_MAX_FIRE_STATION_EFFECT) {
        z = (int32_t)(z * (0.9 + ((double)sim->fire_effect /
                                  (10.0001 * MP_MAX_FIRE_STATION_EFFECT))));
    }

    if (sim->res_valve < -1000) {
        z = (int32_t)(z * 0.85);
    }

    if (sim->com_valve < -1000) {
        z = (int32_t)(z * 0.85);
    }

    if (sim->ind_valve < -1000) {
        z = (int32_t)(z * 0.85);
    }

    /* `SM` es `float` en el original: se declara con `1.0f` para que la
     * aritmetica sea en precision simple en los dos motores. */
    float sm = 1.0f;

    if (sim->city_pop == 0 || sim->city_pop_delta == 0) {
        sm = 1.0f; /* no hay nadie o no hubo migracion */
    } else if (sim->city_pop_delta == sim->city_pop) {
        sm = 1.0f; /* la ciudad aparecio de golpe o se duplico */
    } else if (sim->city_pop_delta > 0) {
        sm = ((float)sim->city_pop_delta / (float)sim->city_pop) + 1.0f;
    } else if (sim->city_pop_delta < 0) {
        sm = 0.95f + ((float)sim->city_pop_delta /
                      (float)(sim->city_pop - sim->city_pop_delta));
    }

    z = (int32_t)(z * sm);
    z = z - mp_get_fire_severity(sim) - sim->city_tax;

    /* Penaliza las zonas sin electricidad. Upstream declara `TM` como
     * `float` pero la suma `unpoweredZoneCount + poweredZoneCount` es
     * `int` (ambos son `short`): se calcula en int y se convierte a float. */
    float tm = (float)(sim->unpowered_zone_count + sim->powered_zone_count);

    if (tm > 0.0f) {
        z = (int32_t)(z * (float)(sim->powered_zone_count / tm));
    } else {
        /* Upstream: rama vacia. */
    }

    z = mp_clamp32(z, 0, MP_SCORE_MAX);

    /* Upstream: `cityScore = (cityScore + z) / 2;` (division entera y
     * truncamiento a `short`). */
    sim->city_score = (int16_t)((sim->city_score + z) / 2);
    sim->city_score_delta = (int16_t)(sim->city_score - city_score_last);
}

/**
 * Vota si el alcalde esta haciendo bien su trabajo
 * (port de `Micropolis::doVotes`).
 */
void mp_do_votes(MpSim *sim)
{
    int z;

    sim->city_yes = 0;

    for (z = 0; z < MP_MAYOR_VOTE_COUNT; z++) {
        if (mp_get_random(sim, MP_MAYOR_VOTE_RANGE) < sim->city_score) {
            sim->city_yes++;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Notificacion a la interfaz                                         */
/* ------------------------------------------------------------------ */

/**
 * Prepara la tarjeta de puntuacion (port de `Micropolis::doScoreCard`).
 *
 * Upstream: `callback("update", "s", "evaluation")`. En el port no hay
 * callback: el estado (puntuacion, votos, orden de problemas) ya esta
 * disponible para que el cliente lo lea cuando quiera.
 */
void mp_do_score_card(MpSim *sim)
{
    (void)sim;
}

/**
 * Pide que se muestre la nueva evaluacion
 * (port de `Micropolis::changeEval`).
 */
void mp_change_eval(MpSim *sim)
{
    sim->eval_changed = 1;
}

/**
 * Actualiza la puntuacion si estaba pendiente
 * (port de `Micropolis::scoreDoer`).
 */
void mp_score_doer(MpSim *sim)
{
    if (sim->eval_changed) {
        mp_do_score_card(sim);
        sim->eval_changed = 0;
    }
}

/* ------------------------------------------------------------------ */
/* Consulta de los problemas                                           */
/* ------------------------------------------------------------------ */

/**
 * Numero de problemas de los que se queja el ciudadano
 * (port de `Micropolis::countProblems`).
 */
int mp_count_problems(const MpSim *sim)
{
    int i;

    for (i = 0; i < MP_CVP_PROBLEM_COMPLAINTS; i++) {
        if (sim->problem_order[i] == MP_CVP_NUMPROBLEMS) {
            break;
        }
    }

    return i;
}

/**
 * Indice del i-esimo problema mas grave
 * (port de `Micropolis::getProblemNumber`).
 */
int mp_get_problem_number(const MpSim *sim, int i)
{
    if (i < 0 || i >= MP_CVP_PROBLEM_COMPLAINTS ||
        sim->problem_order[i] == MP_CVP_NUMPROBLEMS) {
        return -1;
    }

    return sim->problem_order[i];
}

/**
 * Votos del i-esimo problema mas grave
 * (port de `Micropolis::getProblemVotes`).
 */
int mp_get_problem_votes(const MpSim *sim, int i)
{
    if (i < 0 || i >= MP_CVP_PROBLEM_COMPLAINTS ||
        sim->problem_order[i] == MP_CVP_NUMPROBLEMS) {
        return -1;
    }

    return sim->problem_votes[sim->problem_order[i]];
}
