#!/usr/bin/env python3
"""Parchea una COPIA de evaluate.cpp del upstream para la build de referencia.

POR QUE
------
`Micropolis::voteProblems()` (evaluate.cpp:293) usa el comparador `>` en vez
de `>=`:

    while (voteCount < 100 && loopCount < 600) {
        if (getRandom(300) < problemTable[problem]) {   // <-- lee el array
            problemVotes[problem]++;
            voteCount++;
        }
        problem++;
        if (problem > PROBNUM) {      // <-- BUG: deberia ser >=
            problem = 0;
        }
        loopCount++;
    }

`problem` llega a 10 y `problemTable` solo tiene 10 elementos (0..9): la
lectura `problemTable[10]` sale del array local de `cityEvaluation()` y depende
de la BASURA DE PILA. Como el valor leido decide si el voto se cuenta, el
numero de iteraciones (y por tanto el numero de llamadas al PRNG) cambia entre
ejecuciones: la REFERENCIA es NO DETERMINISTA (10 de cada 25 ejecuciones
daban una salida distinta) y no se puede comparar con el port.

DECISION DEL PORT
-----------------
El port fija ese valor a 0 explicita (arrays de `MP_PROBNUM + 1` con el indice
10 a cero, ver PORTAJE.md seccion 6.1) y documenta la desviacion. Este parche
hace que la REFERENCIA lea el MISMO valor (0) sin cambiar el recorrido de 11
posiciones, de modo que ambos motores son comparables bit a bit.

El arbol del upstream NO se toca: el parche se aplica a una copia en
build/refsrc/ y se compila esa.
"""

import io
import os
import sys

OLD = (
    "        short problemTable[PROBNUM]; "
    "// Score for each problem, higher the more severe the problem is.\n"
    "        for (int z = 0; z < PROBNUM; z++) {\n"
)

NEW = (
    "        /* PATCH PORT: el original lee problemTable[PROBNUM] fuera de\n"
    "         * rango (evaluate.cpp:293 usa `>` en vez de `>=`), lo que hace\n"
    "         * que la referencia dependa de la basura de pila. El port fija\n"
    "         * ese valor a 0; aqui se hace lo mismo. */\n"
    "        short problemTable[PROBNUM + 1];\n"
    "        for (int z = 0; z < PROBNUM + 1; z++) {\n"
)


def main():
    if len(sys.argv) != 3:
        sys.stderr.write("uso: patch_ref_evaluate.py <entrada> <salida>\n")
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

    sys.stderr.write("OK: evaluate.cpp parcheado -> %s\n" % dst)
    return 0


if __name__ == "__main__":
    sys.exit(main())
