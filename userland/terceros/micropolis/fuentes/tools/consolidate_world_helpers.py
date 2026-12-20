#!/usr/bin/env python3
"""Elimina los helpers duplicados de `mp_zone.c`.

El port de zone.cpp creo copias locales de `mp_map_world_get()` /
`mp_map_world_set()` porque creia (erroneamente) que la comprobacion de
limites de la capa base estaba invertida. La capa base es correcta; este
script deja una sola implementacion, la de la capa base, que ademas ha sido
reforzada con la comprobacion de limites de cluster.

Uso:
    python tools/consolidate_world_helpers.py src/core/mp_zone.c
"""

import re
import sys


def main():
    path = sys.argv[1]

    with open(path, "r", encoding="utf-8") as fh:
        text = fh.read()

    # 1. Localiza y elimina las dos definiciones duplicadas.
    pattern = re.compile(
        r"/\* -+ \*/\n"
        r"/\* Mapas en coordenadas de mundo \(helpers locales\).*?\n"
        r"/\* -+ \*/\n\n"
        r"/\*\n.*?\*/\n"
        r"static int16_t mp_zone_world_get\(.*?\n\}\n\n"
        r"static void mp_zone_world_set\(.*?\n\}\n\n",
        re.DOTALL,
    )

    new_text, n = pattern.subn(
        "/* ------------------------------------------------------------------ */\n"
        "/* Mapas en coordenadas de mundo                                        */\n"
        "/* ------------------------------------------------------------------ */\n"
        "/*\n"
        " * Se usan las funciones publicas de la capa base (`mp_map_world_get()` y\n"
        " * `mp_map_world_set()`), que reproducen la semantica de\n"
        " * `Map::worldGet()` / `Map::worldSet()` del original.\n"
        " */\n\n",
        text,
    )

    if n != 1:
        print("No se ha encontrado el bloque de helpers duplicados (%d)" % n)
        return 1

    # 2. Redirige las llamadas a los helpers de la capa base.
    new_text = new_text.replace("mp_zone_world_get(", "mp_map_world_get(")
    new_text = new_text.replace("mp_zone_world_set(", "mp_map_world_set(")

    with open(path, "w", encoding="utf-8", newline="\n") as fh:
        fh.write(new_text)

    remaining = new_text.count("mp_zone_world_")
    print("Helpers duplicados eliminados. Referencias residuales: %d" % remaining)

    return 0


if __name__ == "__main__":
    sys.exit(main())
