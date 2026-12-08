#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""aoen_arte_png_h.py - escribe arte_png.h con los PNG libres de AoEN (castillo, bombarda, galeón) como tablas de C.

Uso: aoen_arte_png_h.py DIR_ARTE SALIDA.h
Para compilar AoEN con TCC dentro de SaguiOS: TCC no admite el .incbin que usa arte.c con GCC (D495, mejora 142).
Define arte_png_<nombre>[] y arte_png_<nombre>_fin, igual que la macro INCBIN de arte.c.
"""
import os
import sys

dir_arte, salida = sys.argv[1], sys.argv[2]
with open(salida, "w", encoding="utf-8") as f:
    f.write("/* generado por tools/aoen_arte_png_h.py: no editar */\n")
    for nombre in ("castillo", "bombarda", "galeon"):
        datos = open(os.path.join(dir_arte, nombre + ".png"), "rb").read()
        f.write("static const unsigned char arte_png_%s[%d] = {\n" % (nombre, len(datos)))
        for i in range(0, len(datos), 20):
            f.write("\t" + ",".join(str(b) for b in datos[i:i + 20]) + ",\n")
        f.write("};\n#define arte_png_%s_fin (arte_png_%s + sizeof arte_png_%s)\n" % (nombre, nombre, nombre))
