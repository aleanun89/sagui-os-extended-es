#!/usr/bin/env python3
"""Genera el cuerpo del struct `MpSim` en C a partir de la clase C++ original.

El motor C++ guarda todo el estado en la clase `Micropolis`, con ~180 miembros.
El port en C necesita el mismo estado, asi que este script traduce las
declaraciones de `micropolis.h` a campos de C con tipos de ancho fijo.

Traduccion:
    short        -> int16_t
    int / long   -> int32_t
    Quad         -> int32_t
    UQuad        -> uint32_t
    bool         -> int
    float        -> float
    MapTile      -> uint16_t
    MapValue     -> uint16_t
    GameLevel    -> int32_t
    Scenario     -> int32_t
    Direction2   -> int32_t

Uso:
    python tools/gen_state.py <micropolis.h> > include/mp_state.inc
"""

import re
import sys

SCALAR_TYPES = (
    "short", "int", "long", "bool", "char", "float", "double",
    "Quad", "UQuad", "Byte", "MapTile", "MapValue",
    "GameLevel", "Scenario", "Direction", "Direction2",
)

C_TYPE = {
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
    "GameLevel": "int32_t",
    "Scenario": "int32_t",
    "Direction": "int32_t",
    "Direction2": "int32_t",
}

# Punteros que el original declara con `short *nombre;`.
POINTER_NAMES = (
    "resHist", "comHist", "indHist", "moneyHist", "pollutionHist",
    "crimeHist", "miscHist", "cellSrc", "cellDst",
)


def extract(lines):
    start = None
    for i, line in enumerate(lines):
        if not re.search(r"^\s*class\s+Micropolis\b", line):
            continue
        if line.rstrip().endswith(";"):
            continue
        start = i
        break
    if start is None:
        return []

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

        m = re.match(
            r"^(?:static\s+)?(?:const\s+)?([A-Za-z_][\w:]*)\s*(\*?)\s*"
            r"([A-Za-z_]\w*)\s*(?:=[^;]*)?;$",
            line,
        )
        if not m:
            continue

        ctype, stars, name = m.group(1), m.group(2), m.group(3)
        if ctype not in SCALAR_TYPES:
            continue
        if name in seen:
            continue
        seen.add(name)
        members.append((ctype, stars, name))

    return members


def to_snake(name):
    """camelCase del original -> snake_case del port."""
    out = []
    for ch in name:
        if ch.isupper():
            out.append("_")
            out.append(ch.lower())
        else:
            out.append(ch)
    return "".join(out)


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 1

    path = sys.argv[1]
    out_path = None
    if len(sys.argv) > 2 and sys.argv[2] != "-":
        out_path = sys.argv[2]

    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        lines = fh.readlines()

    members = extract(lines)

    out = []
    out.append("    /* --- Estado generado desde micropolis.h (no editar a mano) ---")
    out.append("     *")
    out.append("     * Tipos de ancho fijo: el original usa `long`/`Quad`, que en")
    out.append("     * LP64 miden 8 bytes y rompen el formato de los ficheros de")
    out.append("     * ciudad y el layout de la memoria de pantalla. Aqui todo es")
    out.append("     * de ancho fijo.")
    out.append("     *")
    out.append("     * Regenerar con:")
    out.append("     *   python tools/gen_state.py \\")
    out.append("     *       ../MicropolisCore/src/MicropolisEngine/src/micropolis.h \\")
    out.append("     *       include/mp_state.inc")
    out.append("     */")
    out.append("")

    for ctype, stars, name in members:
        if name in POINTER_NAMES:
            ctype_out = "int16_t *"
        else:
            ctype_out = C_TYPE[ctype] + (" *" if stars else " ")
        out.append("    %s%s;" % (ctype_out, to_snake(name)))

    text = "\n".join(out) + "\n"

    if out_path:
        # UTF-8 sin BOM: el fichero se incluye en el compilador de C.
        with open(out_path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(text)
        print("Escrito %s (%d campos)" % (out_path, len(members)))
    else:
        sys.stdout.write(text)

    return 0


if __name__ == "__main__":
    sys.exit(main())
