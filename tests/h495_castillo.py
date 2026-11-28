#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H495 - AoEN: Castillo, Pólvora, Torre de bombardeo y Galeón cañonero (D495).

Las partes están en tests/h389_aoen.py (canon y canon-aoe2); esta prueba las ejecuta juntas:
  canon       en el PC (reglas, proyectil, alcance mínimo, guardar/cargar y rechazo de formatos anteriores, IA, arte libre) y en SaguiOS con DRS
              sintéticos (captura H389-40-canon: arte libre, sin datos originales).
  canon-aoe2  solo en local con input_share/Age of Empires II/Data: el camino privado; se salta sola sin esos datos. No guarda capturas.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import h389_aoen

if __name__ == "__main__":
    partes = sys.argv[1:] or ["canon", "canon-aoe2"]
    for p in partes:
        print("== " + p)
        {"canon": h389_aoen.canon, "canon-aoe2": h389_aoen.canon_aoe2}[p]()
    print("H495 ok")
