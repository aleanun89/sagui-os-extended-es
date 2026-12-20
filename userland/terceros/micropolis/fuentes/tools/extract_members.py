#!/usr/bin/env python3
"""Extrae los miembros de datos de la clase `Micropolis` del original en C++.

Sirve para mantener el struct `MpSim` del port en C alineado con el estado
real del motor, y para detectar de un vistazo los tipos que hay que traducir
a C (Map<...> -> MpMap, Quad -> int32_t, clases -> structs propios).

Uso:
    python tools/extract_members.py <micropolis.h> [--types]
"""

import re
import sys


TYPES = (
    "short", "int", "long", "bool", "char", "float", "double",
    "Quad", "UQuad", "Byte", "MapTile", "MapValue", "Position",
    "Direction", "Direction2", "GameLevel", "Scenario",
)


def main():
    path = sys.argv[1]
    show_types = "--types" in sys.argv

    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        lines = fh.readlines()

    # Recorta el cuerpo de la clase Micropolis.
    # Ojo: hay una declaracion adelantada (`class Micropolis;`) que hay que
    # saltar; la definicion real es `class Micropolis {`.
    start = None
    for i, line in enumerate(lines):
        if not re.search(r"^\s*class\s+Micropolis\b", line):
            continue
        if line.rstrip().endswith(";"):
            continue
        start = i
        break
    if start is None:
        print("No se encuentra la definicion de la clase Micropolis")
        return 1

    depth = 0
    started = False
    body = []

    for line in lines[start:]:
        depth += line.count("{") - line.count("}")
        if "{" in line:
            started = True
        if started:
            body.append(line)
        if started and depth <= 0:
            break

    members = []
    seen = set()

    for raw in body:
        line = raw.split("//")[0].split("/*")[0].strip()
        if not line or line.startswith("#"):
            continue

        # Miembro simple:  <tipo> <nombre>[ = valor];  (sin parentesis)
        m = re.match(
            r"^(?:static\s+)?(?:const\s+)?([A-Za-z_][\w:]*)\s*"
            r"\*?\s*([A-Za-z_]\w*)\s*(?:=[^;]*)?;$",
            line,
        )
        if not m:
            continue

        ctype, name = m.group(1), m.group(2)
        if ctype not in TYPES:
            continue
        if name in seen:
            continue
        seen.add(name)
        members.append((ctype, name))

    print("Miembros escalares detectados en `class Micropolis`: %d\n" % len(members))

    by_type = {}
    for ctype, name in members:
        by_type.setdefault(ctype, []).append(name)

    for ctype in sorted(by_type):
        names = by_type[ctype]
        print("%-10s (%2d): %s" % (ctype, len(names), ", ".join(names)))

    if show_types:
        print("\n--- Traduccion a C ---")
        translation = {
            "short": "int16_t",
            "int": "int32_t",
            "long": "int32_t",
            "bool": "int",
            "char": "char",
            "float": "float",
            "double": "double",
            "Quad": "int32_t",
            "UQuad": "uint32_t",
            "Byte": "uint8_t",
            "MapTile": "uint16_t",
            "MapValue": "uint16_t",
        }
        for ctype in sorted(by_type):
            if ctype in translation:
                print("%-10s -> %s" % (ctype, translation[ctype]))

    return 0


if __name__ == "__main__":
    sys.exit(main())
