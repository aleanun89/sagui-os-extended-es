/* eval_probe.cpp
 *
 * Micropolis C -- sonda para caracterizar el comportamiento de
 * `Micropolis::cityEvaluation()` antes de portar evaluate.cpp.
 *
 * MOTIVACION
 * ----------
 * En `voteProblems()` el bucle recorre `problem` de 0 a PROBNUM-1 y, por el
 * comparador `if (problem > PROBNUM) problem = 0;`, llega a tocar el indice
 * PROBNUM (10) de un array de PROBNUM (10) elementos: es decir, lee
 * `problemTable[10]` FUERA DE LOS LIMITES, y escribe `problemVotes[10]`, que
 * en la clase C++ esta pegado a `problemOrder[0]`.
 *
 * Esta sonda responde a tres preguntas:
 *   1. ¿Es determinista el resultado de cityEvaluation()?
 *   2. ¿Coincide cityEvaluation() con una replicacion manual que usa un
 *      array de 11 elementos (indice 10 = 0)?
 *   3. ¿Cual es el valor que realmente se lee en problemTable[10]?
 *
 * Compilacion (dentro del contenedor de build):
 *     g++ -m32 -O2 -w -fpermissive -I<ref> -o /tmp/eval_probe \
 *         tests/eval_probe.cpp <ref>/*.cpp
 */

#define private public
#include "micropolis.h"
#undef private

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/** Prepara un estado determinista y comible por el port en C. */
static void setup_state(Micropolis *sim, int seed)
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

    sim->resCap = 0;
    sim->comCap = 0;
    sim->indCap = 0;

    sim->roadEffect = 32;
    sim->policeEffect = 1000;
    sim->fireEffect = 1000;

    sim->poweredZoneCount = 10;
    sim->unpoweredZoneCount = 2;
}

static void dump_state(const char *tag, Micropolis *sim)
{
    int i;

    printf("[%s]\n", tag);
    printf("  next_random=%u\n", (unsigned)sim->nextRandom);
    printf("  city_pop=%ld\n", (long)sim->cityPop);
    printf("  city_pop_delta=%ld\n", (long)sim->cityPopDelta);
    printf("  city_class=%d\n", (int)sim->cityClass);
    printf("  city_assessed_value=%ld\n", (long)sim->cityAssessedValue);
    printf("  city_score=%d\n", (int)sim->cityScore);
    printf("  city_score_delta=%d\n", (int)sim->cityScoreDelta);
    printf("  city_yes=%d\n", (int)sim->cityYes);
    printf("  traffic_average=%d\n", (int)sim->trafficAverage);
    printf("  problem_votes=");
    for (i = 0; i < PROBNUM; i++) {
        printf("%d,", (int)sim->problemVotes[i]);
    }
    printf("\n  problem_order=");
    for (i = 0; i < CVP_PROBLEM_COMPLAINTS; i++) {
        printf("%d,", (int)sim->problemOrder[i]);
    }
    printf("\n");
}

/**
 * Replicacion manual de cityEvaluation() con un array de 11 elementos.
 *
 * Es la version "limpia" del upstream: el indice 10 (el que el upstream lee
 * fuera de limites) vale 0 aqui.
 */
static void manual_evaluation(Micropolis *sim)
{
    short problemTable[PROBNUM + 1];

    memset(problemTable, 0, sizeof(problemTable));

    sim->getAssessedValue();
    sim->doPopNum();
    sim->doProblems(problemTable);
    sim->getScore(problemTable);
    sim->doVotes();
    sim->changeEval();
}

/**
 * Restablece el estado que `doProblems()` modifica, para poder repetirlo.
 *
 * `problemVotes[10]` (fuera de limites) esta pegado a `problemOrder[0]` en la
 * clase, asi que hay que reiniciar tambien `problemOrder` para no arrastrar
 * incrementos de la vuelta anterior.
 */
static void reset_for_do_problems(Micropolis *sim, unsigned int next_random)
{
    int i;

    sim->nextRandom = next_random;
    for (i = 0; i < CVP_PROBLEM_COMPLAINTS; i++) {
        sim->problemOrder[i] = CVP_NUMPROBLEMS;
    }
}

int main(int argc, char **argv)
{
    Micropolis *sim;
    int seed = 12345;
    short reference[PROBNUM];
    unsigned int next_random_antes;

    if (argc > 1) {
        seed = atoi(argv[1]);
    }

    sim = new Micropolis();

    printf("=== 0: comprobacion del solapamiento de arrays ===\n");
    printf("  &problemVotes[10] == &problemOrder[0] : %s\n",
           ((void *)&sim->problemVotes[PROBNUM] ==
            (void *)&sim->problemOrder[0]) ? "SI" : "NO");
    printf("  &problemVotes[PROBNUM-1] = %p\n",
           (void *)&sim->problemVotes[PROBNUM - 1]);
    printf("  &problemOrder[0]         = %p\n", (void *)&sim->problemOrder[0]);

    /* --- A: cityEvaluation() tal cual (lectura fuera de limites) --- */
    setup_state(sim, seed);
    printf("=== A: cityEvaluation() del upstream ===\n");
    printf("  next_random_antes=%u\n", (unsigned)sim->nextRandom);
    sim->cityEvaluation();
    dump_state("A", sim);
    memcpy(reference, sim->problemVotes, sizeof(reference));

    /* --- B: replicacion manual con array de 11 elementos --- */
    setup_state(sim, seed);
    printf("=== B: replicacion manual (problemTable[10] = 0) ===\n");
    printf("  next_random_antes=%u\n", (unsigned)sim->nextRandom);
    manual_evaluation(sim);
    dump_state("B", sim);
    {
        int i;
        int iguales = 1;
        for (i = 0; i < PROBNUM; i++) {
            if (sim->problemVotes[i] != reference[i]) {
                iguales = 0;
            }
        }
        printf("  B coincide con A: %s\n", iguales ? "SI" : "NO");
    }

    /* --- C: barrido del valor fuera de limites --- */
    printf("=== C: busqueda del valor real de problemTable[10] ===\n");
    setup_state(sim, seed);
    next_random_antes = sim->nextRandom;
    {
        int v;
        int encontrados = 0;
        int primero = 0;
        int ultimo = 0;

        for (v = -32768; v <= 32767; v++) {
            short table[PROBNUM + 1];
            int i;
            int match = 1;

            memset(table, 0, sizeof(table));
            table[10] = (short)v;

            reset_for_do_problems(sim, next_random_antes);
            sim->doProblems(table);

            for (i = 0; i < PROBNUM; i++) {
                if (sim->problemVotes[i] != reference[i]) {
                    match = 0;
                    break;
                }
            }

            if (match) {
                if (encontrados == 0) {
                    primero = v;
                }
                ultimo = v;
                encontrados++;
            }
        }

        printf("  candidatos que reproducen A: %d (rango %d..%d)\n",
               encontrados, primero, ultimo);
    }

    delete sim;

    return 0;
}
