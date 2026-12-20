#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Atlas «moderno» de Micropolis (D664, prototipo): reduce atlas_urbano_moderno.png del mantenedor al formato del atlas
clásico (512x512, 32x32 casillas de 16 px, mismo orden que datos/micropolis_tiles.png) para que el cliente lo use en lugar
del clásico con `micropolis --mapa-moderno` (el remasterizado xBR de arte.c se aplica igual).

Uso: micropolis_atlas_moderno.py atlas_urbano_moderno.png CLASICO.png SALIDA.png

La hoja del mantenedor (1254x1254, CC BY 4.0, «el mantenedor de SaguiOS-Extended (aleanun89)») es el atlas clásico
redibujado a unos 39,2 px por casilla, sin rejilla exacta: cada casilla se toma de [i * 1254 / 32, (i + 1) * 1254 / 32) y se
reduce con filtro de área. Para comprobar que el orden coincide, compara el color medio de cada casilla con la del atlas
clásico e informa de las que más se separan.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from micropolis_modulos_arte import leer_png, escribir_png, reducir  # noqa: E402


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        sys.exit(2)
    w, h, px = leer_png(open(sys.argv[1], "rb").read())
    _, _, cl = leer_png(open(sys.argv[2], "rb").read())
    px = [[(p[0], p[1], p[2], 255) for p in f] for f in px]       # opaco, como el clásico
    out = reducir(px, w, h, 512, 512)
    escribir_png(sys.argv[3], 512, 512, out)
    difs = []
    for j in range(32):
        for i in range(32):
            a = [0, 0, 0]
            b = [0, 0, 0]
            for y in range(16):
                for x in range(16):
                    p, q = out[j * 16 + y][i * 16 + x], cl[j * 16 + y][i * 16 + x]
                    for k in range(3):
                        a[k] += p[k]
                        b[k] += q[k]
            difs.append((sum(abs(a[k] - b[k]) for k in range(3)) / 256 / 3, j * 32 + i))
    difs.sort(reverse=True)
    media = sum(d for d, _ in difs) / len(difs)
    print("atlas moderno: %s; diferencia media de color por casilla con el clásico: %.1f (de 255)" % (sys.argv[3], media))
    print("las que más se separan:", ", ".join("%d (%.0f)" % (t, d) for d, t in difs[:8]))


if __name__ == "__main__":
    main()
