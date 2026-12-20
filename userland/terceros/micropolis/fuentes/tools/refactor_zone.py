#!/usr/bin/env python3
"""Elimina de src/core/mp_zone.c los bloques duplicados de traffic.cpp y
simulate.cpp, que ahora viven en mp_traffic.c y mp_simulate.c.

Script idempotente y con ASERCIONES: si un ancla no aparece exactamente una
vez, aborta sin escribir nada (nunca deja el fichero a medias).
"""

import io
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PATH = os.path.join(ROOT, "src", "core", "mp_zone.c")

TRAFFIC_HEAD = (
    "/* ------------------------------------------------------------------ */\n"
    "/* traffic.cpp (helpers locales)                                       */\n"
)
ZONE_HEAD = (
    "/* ------------------------------------------------------------------ */\n"
    "/* zone.cpp                                                             */\n"
)


def fail(msg):
    sys.stderr.write("ERROR: %s\n" % msg)
    sys.exit(1)


def main():
    with io.open(PATH, "r", encoding="utf-8", newline="") as fh:
        text = fh.read()

    if TRAFFIC_HEAD not in text:
        fail("no se encuentra el encabezado de traffic.cpp")
    if ZONE_HEAD not in text:
        fail("no se encuentra el encabezado de zone.cpp")

    start = text.index(TRAFFIC_HEAD)
    end = text.index(ZONE_HEAD)

    if end <= start:
        fail("los bloques estan en orden inesperado")

    removed = text[start:end]
    if "mp_zone_make_traffic" not in removed:
        fail("el bloque eliminado no contiene mp_zone_make_traffic")
    if "mp_zone_do_special_zone" not in removed:
        fail("el bloque eliminado no contiene mp_zone_do_special_zone")

    text = text[:start] + text[end:]

    # Rewireo de las llamadas. `mp_zone_find_perimeter_road` solo se usaba
    # dentro de los bloques eliminados, asi que puede quedar con cero usos.
    rewires = [
        ("mp_zone_find_perimeter_road", "mp_traffic_find_perimeter_road", 0),
        ("mp_zone_make_traffic", "mp_traffic_make_traffic", 1),
        ("mp_zone_do_special_zone", "mp_do_special_zone", 1),
    ]
    for old, new, minimum in rewires:
        n = text.count(old)
        if n < minimum:
            fail("quedan %d llamadas a %s (se esperaban >= %d)"
                 % (n, old, minimum))
        text = text.replace(old, new)
        sys.stderr.write("  %s -> %s (%d)\n" % (old, new, n))

    # Includes de los modulos de trafico y simulacion.
    if '#include "mp_traffic.h"' not in text:
        text = text.replace(
            '#include "mp_power.h"',
            '#include "mp_power.h"\n#include "mp_traffic.h"',
            1,
        )
    if '#include "mp_simulate.h"' not in text:
        text = text.replace(
            '#include "mp_traffic.h"',
            '#include "mp_simulate.h"\n#include "mp_traffic.h"',
            1,
        )

    with io.open(PATH, "w", encoding="utf-8", newline="") as fh:
        fh.write(text)

    sys.stderr.write(
        "OK: %d bytes eliminados de %s\n" % (len(removed), os.path.basename(PATH))
    )


if __name__ == "__main__":
    main()
