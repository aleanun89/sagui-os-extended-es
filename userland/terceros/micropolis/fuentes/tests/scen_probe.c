/* scen_probe.c
 *
 * Sonda de diagnostico (lado C): carga uno de los ficheros de escenario
 * `snro.NNN` con el port y vuelca el mapa tile a tile, en dos etapas:
 *
 *   etapa 1: justo despues de `mp_load_file_dir()` (contenido CRUDO)
 *   etapa 2: despues de `mp_load_scenario()` (con `doSimInit()` aplicado)
 *
 * Se compara con tests/scen_probe.cpp (referencia C++) para localizar los
 * tiles exactos en los que divergen los dos motores.
 *
 * Uso: ./mp_scen_probe_c <numero_de_escenario>
 */

#include "mp_sim.h"
#include "mp_fileio.h"

#include <stdio.h>
#include <stdlib.h>

static void dump_map(const char *stage, const MpSim *sim)
{
    int32_t x, y;

    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            printf("%s %d %d %u\n", stage, (int)x, (int)y,
                   (unsigned)sim->map[x][y]);
        }
    }
}

int main(int argc, char **argv)
{
    MpSim *sim;
    int32_t scenario = 1;
    const char *fname = "snro.111";

    if (argc > 1) {
        scenario = (int32_t)atoi(argv[1]);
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

    sim = mp_sim_new();

    if (sim == NULL) {
        fprintf(stderr, "No se pudo crear el simulador\n");
        return 2;
    }

    /* Etapa 1: lectura cruda del fichero. */
    mp_load_file_dir(sim, fname, "../MicropolisCore/res");
    dump_map("RAW", sim);

    /* Etapa 2: el escenario completo. */
    mp_load_scenario(sim, scenario, "../MicropolisCore/res");
    dump_map("FIN", sim);

    mp_sim_free(sim);

    return 0;
}
