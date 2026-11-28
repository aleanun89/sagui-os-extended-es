#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Genera los ejemplos de Quati (D496) en rootfs/ejemplos/quati/: las plantillas como documentos .quati y una lista de contactos
sintética (CSV) para probar «Combinar correspondencia». Usa el modo sin ventana de la compilación portable (build/portable/quati)."""
import os
import subprocess
import sys

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEST = os.path.join(RAIZ, "rootfs/ejemplos/quati")
PLANTILLAS = ["folleto", "triptico", "cartel", "tarjeta", "tarjetas", "boletin", "diploma", "calendario", "etiquetas"]
NOMBRES = ["Ana Pérez", "Luis Gómez", "María Núñez", "Íñigo Ruiz", "Lucía Fernández", "Mateo Álvarez", "Sofía Castro", "Hugo Navarro",
           "Elena Ortiz", "Pablo Ramos", "Clara Iglesias", "Diego Marín"]


def main():
    exe = os.path.join(RAIZ, "build/portable/quati")
    if not os.path.exists(exe):
        subprocess.check_call(["make", "-C", os.path.join(RAIZ, "userland/portable"), "-j4", "APPS=quati"])
    os.makedirs(DEST, exist_ok=True)
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SAGUI_DATOS=os.path.join(RAIZ, "rootfs"))
    for p in PLANTILLAS:
        subprocess.check_call([exe, "--plantilla", p, "--guardar", os.path.join(DEST, p + ".quati")], env=env, stdout=subprocess.DEVNULL)
    with open(os.path.join(DEST, "contactos.csv"), "w", encoding="utf-8") as f:
        f.write("nombre;cargo;telefono;correo;direccion;ciudad\n")
        for k, n in enumerate(NOMBRES):
            f.write(f"{n};Socio {k + 1};600 000 {k + 1:03d};socio{k + 1}@ejemplo.org;Calle del Olivo {k + 1};Villanueva\n")
    print("ejemplos de Quati en", DEST)


if __name__ == "__main__":
    sys.exit(main())
