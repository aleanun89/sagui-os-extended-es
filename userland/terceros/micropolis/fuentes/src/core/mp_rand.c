/* mp_rand.c
 *
 * Micropolis C -- generador de numeros pseudoaleatorios.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/random.cpp.
 *
 * PARIDAD
 * -------
 * El original usa `UQuad nextRandom` (unsigned long). Sobre -m32 el
 * acumulador es de 32 bits; aqui se usa uint32_t, con el mismo resultado.
 * El paso `& 0xffff00) >> 8` extrae los bits 8..23, cuya evolucion solo
 * depende de los bits 0..23 del estado: por tanto el resultado es identico
 * tanto si el acumulador es de 32 como de 64 bits.
 */

#include "mp_sim.h"

#include <stdlib.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/time.h>
#endif

/**
 * Semilla fija usada por `mp_randomly_seed_random()`.
 *
 * El upstream usa el reloj (que hace el motor no reproducible); ver la
 * documentacion de `mp_randomly_seed_random()`.
 */
#define MP_FIXED_RANDOM_SEED 0

uint32_t mp_sim_random(MpSim *sim)
{
    sim->next_random = sim->next_random * 1103515245u + 12345u;
    return (sim->next_random & 0xffff00u) >> 8;
}

int32_t mp_get_random16(MpSim *sim)
{
    return (int32_t)(mp_sim_random(sim) & 0x0000ffffu);
}

int32_t mp_get_random16_signed(MpSim *sim)
{
    int32_t i = mp_get_random16(sim);

    if (i > 0x7fff) {
        i = 0x7fff - i;
    }

    return i;
}

int16_t mp_get_random(MpSim *sim, int16_t range)
{
    int32_t max_multiple;
    int32_t rnum;

    /* El original incrementa `range` (short) sin comprobar el desbordamiento.
     * Aqui se hace la misma operacion pero en int32, y se protege el caso
     * degenerado que en el original producia division por cero o bucle
     * infinito. */
    range = (int16_t)(range + 1);

    if (range <= 0) {
        return 0;
    }

    max_multiple = 0xffff / range;
    max_multiple *= range;

    do {
        rnum = mp_get_random16(sim);
    } while (rnum >= max_multiple);

    return (int16_t)(rnum % range);
}

int16_t mp_get_e_random(MpSim *sim, int16_t limit)
{
    int16_t z = mp_get_random(sim, limit);
    int16_t x = mp_get_random(sim, limit);

    return (z < x) ? z : x;
}

void mp_seed_random(MpSim *sim, int32_t seed)
{
    sim->next_random = (uint32_t)seed;
}

/**
 * Siembra el PRNG con una semilla "aleatoria".
 *
 * Port de `Micropolis::randomlySeedRandom()` (random.cpp:155).
 *
 * DESVIACION DELIBERADA
 * ---------------------
 * El upstream siembra el PRNG con el RELOJ (`GetTickCount()` en Windows,
 * `gettimeofday()` en POSIX). Eso hace que el motor NO SEA REPRODUCIBLE: dos
 * ejecuciones de la misma partida dan resultados distintos, y cargar una
 * ciudad o un escenario produce un mapa distinto cada vez (la propagacion de
 * incendios usa el PRNG).
 *
 * El port usa una semilla FIJA, de modo que el motor es DETERMINISTA y el
 * harness diferencial puede compararlo bit a bit con la referencia (la
 * referencia se parchea con `tools/patch_ref_random.py` para usar la misma
 * semilla).
 *
 * La semilla real de una partida la elige el cliente al generar el terreno:
 * `mp_generate_map()` siembra el PRNG con la semilla del terreno, asi que a
 * partir de ahi cada partida es distinta.
 *
 * @param sim Simulador.
 */
void mp_randomly_seed_random(MpSim *sim)
{
    mp_seed_random(sim, MP_FIXED_RANDOM_SEED);
}

