/* scen_probe.cpp
 *
 * Sonda de diagnostico: carga uno de los ficheros de escenario `snro.NNN`
 * con el motor C++ original y vuelca el mapa tile a tile, en dos etapas:
 *
 *   etapa 1: justo despues de `loadFileDir()` (contenido CRUDO del fichero)
 *   etapa 2: despues de `loadScenario()` (con `doSimInit()` aplicado)
 *
 * Se compara con tests/scen_probe.c (el port C) para localizar los tiles
 * exactos en los que divergen los dos motores.
 *
 * Uso: ./mp_scen_probe <numero_de_escenario>
 */

#define private public
#include "micropolis.h"
#undef private

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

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

static void dump_map(const char *stage, Micropolis *sim)
{
    int x, y;

    for (x = 0; x < WORLD_W; x++) {
        for (y = 0; y < WORLD_H; y++) {
            printf("%s %d %d %u\n", stage, x, y, (unsigned)sim->map[x][y]);
        }
    }
}

int main(int argc, char **argv)
{
    Micropolis *sim;
    int scenario = 1;
    const char *fname = "snro.111";

    if (argc > 1) {
        scenario = atoi(argv[1]);
    }

    switch (scenario) {
        case 1: fname = "snro.111"; break;
        case 2: fname = "snro.222"; break;
        case 3: fname = "snro.333"; break;
        case 4: fname = "snro.444"; break;
        case 5: fname = "snro.555"; break;
        case 6: fname = "snro.666"; break;
        case 7: fname = "snro.777"; break;
        case 8: fname = "snro.888"; break;
        default: break;
    }

    /* --- Simulador A: exactamente lo que hace el harness (loadScenario). --- */
    sim = new Micropolis();

    if (sim == NULL) {
        fprintf(stderr, "No se pudo crear el simulador\n");
        return 2;
    }

    sim->resourceDir = "../MicropolisCore/res";
    sim->loadScenario((Scenario)scenario);
    printf("HASH_A=%016llx\n", (unsigned long long)hash_tiles(sim));
    delete sim;

    /* --- Simulador B: primero la lectura cruda, luego loadScenario. --- */
    sim = new Micropolis();

    if (sim == NULL) {
        fprintf(stderr, "No se pudo crear el simulador\n");
        return 2;
    }

    sim->resourceDir = "../MicropolisCore/res";

    sim->loadFileDir(fname, "../MicropolisCore/res");
    dump_map("RAW", sim);

    sim->loadScenario((Scenario)scenario);
    dump_map("FIN", sim);
    printf("HASH_B=%016llx\n", (unsigned long long)hash_tiles(sim));

    delete sim;

    return 0;
}
