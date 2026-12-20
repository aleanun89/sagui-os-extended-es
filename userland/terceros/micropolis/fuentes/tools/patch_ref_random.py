#!/usr/bin/env python3
"""Parchea una COPIA de random.cpp del upstream para la build de referencia.

POR QUE
------
`Micropolis::randomlySeedRandom()` (random.cpp:155-164) siembra el PRNG con el
RELOJ:

    void Micropolis::randomlySeedRandom()
    {
    #ifdef _WIN32
        seedRandom(::GetTickCount());
    #else
        struct timeval time;
        gettimeofday(&time, NULL);
        seedRandom(time.tv_usec ^ time.tv_sec);
    #endif
    }

Esa funcion la llama `initWillStuff()` (initialize.cpp:78), que a su vez la
llaman `loadFile()` y `loadScenario()` (fileio.cpp). Al cargar una ciudad o un
escenario, el PRNG queda sembrado con la hora del reloj: el resultado depende
de la HORA EXACTA de la ejecucion.

Consecuencia para el harness: la seccion 13 (guardar/cargar ciudad + los ocho
escenarios) es NO DETERMINISTA, tanto en la referencia como en el port. Al
cargar un escenario, `doSimInit()` -> `mapScan()` consume el PRNG (los
incendios se propagan al azar) y el mapa resultante cambia entre ejecuciones.

DECISION DEL PORT
-----------------
El port siembra el PRNG con una semilla FIJA (0) en `mp_randomly_seed_random()`
para que el motor sea REPRODUCIBLE. Este parche hace que la REFERENCIA lea la
misma semilla fija, de modo que ambos motores son comparables bit a bit.

El arbol del upstream NO se toca: el parche se aplica a una copia en
build/refsrc/ y se compila esa.
"""

import io
import os
import sys

OLD = """void Micropolis::randomlySeedRandom()
{
#ifdef _WIN32
    seedRandom(::GetTickCount());
#else
    struct timeval time;
    gettimeofday(&time, NULL);
    seedRandom(time.tv_usec ^ time.tv_sec);
#endif
}
"""

NEW = """void Micropolis::randomlySeedRandom()
{
    /* PATCH PORT: el original siembra el PRNG con el reloj (random.cpp:155),
     * lo que hace la referencia NO DETERMINISTA al cargar ciudades y
     * escenarios (initWillStuff() la llama). El port usa una semilla fija
     * para que el motor sea reproducible; aqui se hace lo mismo. */
    seedRandom(0);
}
"""


def main():
    if len(sys.argv) != 3:
        sys.stderr.write("uso: patch_ref_random.py <entrada> <salida>\n")
        return 2

    src, dst = sys.argv[1], sys.argv[2]

    with io.open(src, "r", encoding="utf-8", newline="") as fh:
        text = fh.read()

    count = text.count(OLD)
    if count != 1:
        sys.stderr.write(
            "ERROR: el bloque a parchear aparece %d veces (se esperaba 1)\n"
            % count
        )
        return 1

    text = text.replace(OLD, NEW)

    out_dir = os.path.dirname(dst)
    if out_dir and not os.path.isdir(out_dir):
        os.makedirs(out_dir)

    with io.open(dst, "w", encoding="utf-8", newline="") as fh:
        fh.write(text)

    sys.stderr.write("OK: random.cpp parcheado -> %s\n" % dst)
    return 0


if __name__ == "__main__":
    sys.exit(main())
