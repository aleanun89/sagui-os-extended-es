/* scen_cols.cpp
 *
 * Sonda de diagnostico: replica la cadena de `loadScenario()` paso a paso y
 * ejecuta el barrido del mapa FILA A FILA, imprimiendo el estado del PRNG y
 * el vecindario 3x3 de cada tile tras procesarlo.
 *
 * El barrido se hace con las funciones REALES del motor (`doRoad`, `doZone`,
 * `doRail`, `doFire`...), replicando solo el reparto de `mapScan()`, que ya
 * se verifico linea a linea. Una segunda pasada usa `mapScan()` original y
 * sirve de autocomprobacion: las lineas "COL" de ambas pasadas deben ser
 * identicas.
 *
 * Sirve para localizar la FILA exacta en la que divergen el port C y la
 * referencia C++ (es decir, donde se consume un numero distinto de valores
 * del PRNG).
 *
 * Uso: ./mp_scen_cols <numero_de_escenario>
 */

#define private public
#include "micropolis.h"
#undef private

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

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

/**
 * Procesa UN tile del mapa, igual que hace `mapScan()`.
 *
 * Reproduce el reparto de `Micropolis::mapScan()` (simulate.cpp:929) usando
 * las funciones reales del motor.
 */
static void scan_row(Micropolis *sim, int x, int y)
{
    MapValue mapVal = sim->map[x][y];

    if (mapVal == DIRT) {
        return;
    }

    MapTile tile = mapVal & LOMASK;  /* Mask off status bits  */

    if (tile < FLOOD) {
        return;
    }

    Position pos(x, y);

    if (tile < ROADBASE) {

        if (tile >= FIREBASE) {
            sim->firePop++;
            if (!(sim->getRandom16() & 3)) {
                sim->doFire(pos);    /* 1 in 4 times */
            }
            return;
        }

        if (tile < RADTILE) {
            sim->doFlood(pos);
        } else {
            sim->doRadTile(pos);
        }

        return;
    }

    if (sim->newPower && (mapVal & CONDBIT)) {
        sim->setZonePower(pos);
    }

    if (tile >= ROADBASE && tile < POWERBASE) {
        sim->doRoad(pos);
        return;
    }

    if (mapVal & ZONEBIT) { /* process Zones */
        sim->doZone(pos);
        return;
    }

    if (tile >= RAILBASE && tile < RESBASE) {
        sim->doRail(pos);
        return;
    }

    if (tile >= SOMETINYEXP && tile <= LASTTINYEXP) {
        /* clear AniRubble */
        sim->map[x][y] = sim->randomRubble();
    }
}

int main(int argc, char **argv)
{
    Micropolis *sim;
    int scenario = 1;
    const char *fname = "snro.111";
    const char *name = "Dullsville";
    int cityTime = 2;
    int funds = 5000;
    int x, y;

    static unsigned short copia[WORLD_W * WORLD_H];

    if (argc > 1) {
        scenario = atoi(argv[1]);
    }

    switch (scenario) {
        case 1: fname = "snro.111"; name = "Dullsville"; cityTime = 2; funds = 5000; break;
        case 2: fname = "snro.222"; name = "San Francisco"; cityTime = 290; funds = 20000; break;
        case 3: fname = "snro.333"; name = "Hamburg"; cityTime = 2114; funds = 20000; break;
        case 4: fname = "snro.444"; name = "Bern"; cityTime = 3122; funds = 20000; break;
        case 5: fname = "snro.555"; name = "Tokyo"; cityTime = 2738; funds = 20000; break;
        case 6: fname = "snro.666"; name = "Detroit"; cityTime = 3458; funds = 20000; break;
        case 7: fname = "snro.777"; name = "Boston"; cityTime = 5282; funds = 20000; break;
        case 8: fname = "snro.888"; name = "Rio de Janeiro"; cityTime = 7058; funds = 20000; break;
        default: break;
    }

    sim = new Micropolis();

    if (sim == NULL) {
        fprintf(stderr, "No se pudo crear el simulador\n");
        return 2;
    }

    /* --- Cadena de `loadScenario()` --- */
    sim->setCleanCityName(name);
    sim->setGameLevel(LEVEL_EASY);
    sim->scenario = (Scenario)scenario;
    sim->cityTime = cityTime;
    sim->setFunds(funds);
    sim->setSpeed(3);
    sim->setCityTax(7);

    sim->loadFileDir(fname, "../MicropolisCore/res");

    sim->initWillStuff();
    sim->initFundingLevel();
    sim->updateFunds();
    sim->invalidateMaps();
    sim->initSimLoad = 1;
    sim->doInitialEval = false;

    /* --- `doSimInit()` desglosado --- */
    sim->phaseCycle = 0;
    sim->simCycle = 0;
    sim->simLoadInit();
    sim->setValves();
    sim->clearCensus();

    memcpy(copia, &sim->map[0][0], sizeof(copia));
    unsigned int rand_inicial = sim->nextRandom;

    printf("PRE %u\n", (unsigned)sim->nextRandom);
    printf("STATE totalPop=%d resPop=%d comPop=%d indPop=%d\n",
           (int)sim->totalPop, (int)sim->resPop, (int)sim->comPop,
           (int)sim->indPop);
    printf("STATE resValve=%d comValve=%d indValve=%d\n",
           (int)sim->resValve, (int)sim->comValve, (int)sim->indValve);
    printf("STATE crimeRamp=%d pollutionRamp=%d landValueAverage=%d\n",
           (int)sim->crimeRamp, (int)sim->pollutionRamp,
           (int)sim->landValueAverage);
    printf("STATE crimeAverage=%d pollutionAverage=%d gameLevel=%d\n",
           (int)sim->crimeAverage, (int)sim->pollutionAverage,
           (int)sim->gameLevel);
    printf("STATE cityClass=%d cityScore=%d externalMarket=%f newPower=%d\n",
           (int)sim->cityClass, (int)sim->cityScore,
           (double)sim->externalMarket, (int)sim->newPower);
    printf("STATE resPop=%d cityTime=%d simCycle=%d phaseCycle=%d\n",
           (int)sim->resPop, (int)sim->cityTime, (int)sim->simCycle,
           (int)sim->phaseCycle);

    /* --- Pasada 1: barrido fila a fila con las funciones reales --- */
    for (x = 0; x < WORLD_W; x++) {
        for (y = 0; y < WORLD_H; y++) {
            int dx, dy;

            scan_row(sim, x, y);

            printf("R %d %d %u |", x, y, (unsigned)sim->nextRandom);
            for (dy = -1; dy <= 1; dy++) {
                for (dx = -1; dx <= 1; dx++) {
                    int xx = x + dx;
                    int yy = y + dy;
                    unsigned v = 0;

                    if (xx >= 0 && xx < WORLD_W && yy >= 0 && yy < WORLD_H) {
                        v = (unsigned)sim->map[xx][yy];
                    }
                    printf(" %u", v);
                }
                printf(" |");
            }
            printf("\n");
        }
        printf("COL %d %u %016llx %016llx\n", x, (unsigned)sim->nextRandom,
               (unsigned long long)hash_tiles(sim),
               (unsigned long long)hash_map(sim->trafficDensityMap));
    }

    /* --- Pasada 2: `mapScan()` original (autocomprobacion) --- */
    memcpy(&sim->map[0][0], copia, sizeof(copia));
    sim->nextRandom = rand_inicial;

    for (x = 0; x < WORLD_W; x++) {
        sim->mapScan(x, x + 1);
        printf("COL2 %d %u %016llx %016llx\n", x, (unsigned)sim->nextRandom,
               (unsigned long long)hash_tiles(sim),
               (unsigned long long)hash_map(sim->trafficDensityMap));
    }

    sim->doPowerScan();
    sim->newPower = true;
    sim->pollutionTerrainLandValueScan();
    sim->crimeScan();
    sim->populationDensityScan();
    sim->fireAnalysis();

    printf("POST %u\n", (unsigned)sim->nextRandom);

    delete sim;

    return 0;
}
