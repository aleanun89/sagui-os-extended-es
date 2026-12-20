#!/usr/bin/env python3
"""Extrae la tabla de animacion de tiles del original y la genera en C.

El original (animate.cpp) declara `static short animatedTiles[TILE_COUNT]`
con el tile siguiente a mostrar para cada tile. La tabla se copia aqui para
no arrastrar un bloque de 1024 numeros a mano.

Ademas comprueba el defecto conocido que documenta el propio upstream:

    @bug Tile 620 points to 852. That should be tile 621.

Uso:
    python tools/gen_anim_table.py <animate.cpp> include/mp_anim_table.inc
"""

import re
import sys


def extract_table(path):
    with open(path, "r", encoding="utf-8", errors="replace") as fh:
        lines = fh.readlines()

    start = None
    for i, line in enumerate(lines):
        if "animatedTiles" in line and "=" in line and "{" in line:
            start = i
            break
    if start is None:
        raise SystemExit("No se encuentra la tabla animatedTiles")

    values = []
    for raw in lines[start + 1:]:
        if "};" in raw:
            break
        line = re.sub(r"/\*.*?\*/", " ", raw)
        line = re.sub(r"//.*$", " ", line)
        values.extend(int(n) for n in re.findall(r"-?\d+", line))

    return values


def main():
    path = sys.argv[1]
    out_path = sys.argv[2] if len(sys.argv) > 2 else None

    values = extract_table(path)

    if len(values) != 1024:
        raise SystemExit(
            "La tabla tiene %d entradas, se esperaban 1024" % len(values))

    # Defecto conocido del upstream (documentado en el propio animate.cpp).
    anomalies = []
    for i, v in enumerate(values):
        if v == 852 and i != 621:
            anomalies.append((i, v))

    out = []
    out.append("    /* --- Tabla de animacion de tiles (generada, no editar a mano) ---")
    out.append("     *")
    out.append("     * Para cada tile, el siguiente tile a mostrar. Copia exacta")
    out.append("     * de `animatedTiles[]` de animate.cpp para mantener la paridad")
    out.append("     * con el motor original.")
    out.append("     *")
    out.append("     * DEFECTO CONOCIDO DEL UPSTREAM (documentado en el propio")
    out.append("     * animate.cpp): la entrada del tile 621 vale 852 en lugar de 621,")
    out.append("     * de modo que el tile industrial 621 se dibuja como otro.")
    out.append("     * Se reproduce a proposito para no divergir de la referencia;")
    out.append("     * corregirlo es cambiar esa entrada a 621.")
    out.append("     *")
    out.append("     * Regenerar con:")
    out.append("     *   python tools/gen_anim_table.py \\")
    out.append("     *       ../MicropolisCore/src/MicropolisEngine/src/animate.cpp \\")
    out.append("     *       include/mp_anim_table.inc")
    out.append("     */")
    out.append("    static const int16_t mp_animated_tiles[1024] = {")

    for i in range(0, 1024, 16):
        chunk = values[i:i + 16]
        out.append("        " + ", ".join("%d" % v for v in chunk) + ",")
    out.append("    };")

    text = "\n".join(out) + "\n"

    if out_path:
        with open(out_path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(text)
        print("Escrito %s (1024 entradas)" % out_path)
    else:
        sys.stdout.write(text)

    print("Entrada 621 = %d (el upstream espera 621; documentado como bug)"
          % values[621])
    if anomalies:
        print("Otras entradas con 852: %s" % anomalies)

    return 0


if __name__ == "__main__":
    sys.exit(main())
