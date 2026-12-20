#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Monta la hoja de la educación, los aparcamientos, los hoteles y la central solar de Micropolis (D674).

Uso: micropolis_educacion_arte.py solar_hoteles_aparcamientos.png educacion_deportes.png SALIDA.png
     (las dos hojas del mantenedor están en userland/terceros/micropolis/datos/arte_mantenedor/; la salida que usa el
     juego es userland/terceros/micropolis/datos/educacion.png)

Fuentes: dos hojas de pixel art aportadas por el mantenedor de SaguiOS-Extended (aleanun89) el 2026-12-13, de 1254x1254,
CC BY 4.0 o hechas por él (lo dijo al aportarlas; pueden ir al repositorio):
  - solar_hoteles_aparcamientos.png (antes «assets_2.png»): paneles y huertos solares, subestaciones, molinos, estadios,
    hoteles, parques, aparcamientos y paradas;
  - educacion_deportes.png (antes «assets_3.png»): guarderías, colegios, institutos, una universidad, bibliotecas, pistas
    deportivas y mobiliario.
El fondo es transparente; los píxeles de fuera llevan alfa 1 con colores chillones (verde, amarillo, blanco), que un
visor sin alfa enseña como un halo. Se descartan (alfa < 16 pasa a transparente) antes de reducir.

Cada dibujo se recorta con su caja (medida sobre la hoja, ajustada al alfa) y se lleva al tamaño exacto de su huella en
el mapa a 64 px por casilla, con el filtro de área de micropolis_modulos_arte.py (alfa premultiplicado): el juego dibuja
a 16, 24, 32, 48 o 64 px por casilla y reduce desde aquí. Algunos dibujos se estiran un poco para llenar su huella (lo
dice la tabla); se eligieron los de proporción más cercana.

Hoja de salida (RGBA, 1024x320):
  y = 0, alto 192:  universidad 4x3 (256x192) en x = 0; hotel pequeño, mediano y torre (3x3, 192x192) en x = 256, 448
                    y 640; central solar (3x3) en x = 832.
  y = 192, alto 128: colegio 3x2 (192x128) en x = 0; instituto 3x2 en x = 192; biblioteca 2x2 (128x128) en x = 384;
                    pistas deportivas 2x2 en x = 512; aparcamiento 3x2 (192x128) en x = 640.
Solo usa la biblioteca estándar.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from micropolis_modulos_arte import leer_png, escribir_png, recorte, reducir, ajustar  # noqa: E402

W, H = 1024, 320
# nombre: (hoja, caja (x0, y0, x1, y1) en la hoja fuente, destino (x, y) en la hoja de salida, ancho, alto)
#   hoja 2 = solar_hoteles_aparcamientos.png, hoja 3 = educacion_deportes.png
PIEZAS = {
    "universidad":   (3, (15, 520, 493, 847), (0, 0), 256, 192),        # campus con cúpula (478x327 -> 4x3)
    "hotel_pequeno": (2, (771, 566, 906, 656), (256, 0), 192, 192),     # hotel de dos plantas (135x90, estirado)
    "hotel_mediano": (2, (915, 505, 1095, 660), (448, 0), 192, 192),    # hotel de cinco plantas (casi cuadrado)
    "hotel_torre":   (2, (1099, 481, 1238, 654), (640, 0), 192, 192),   # torre (139x173)
    "solar":         (2, (449, 137, 572, 233), (832, 0), 192, 192),     # huerto solar de cuatro filas (123x96)
    "colegio":       (3, (124, 197, 304, 301), (0, 192), 192, 128),     # colegio con reloj (180x104 -> 3x2)
    "instituto":     (3, (577, 348, 834, 497), (192, 192), 192, 128),   # instituto de cuatro plantas (257x149)
    "biblioteca":    (3, (520, 551, 680, 680), (384, 192), 128, 128),   # edificio con columnas (160x129)
    "pistas":        (3, (920, 914, 1050, 1012), (512, 192), 128, 128),  # dos pistas de baloncesto (130x98)
    "aparcamiento":  (2, (224, 1054, 351, 1139), (640, 192), 192, 128),  # aparcamiento con plazas (127x85 -> 3x2)
}


def limpiar(px):
    """Lo casi transparente (alfa < 16, el «halo» de colores) pasa a transparente del todo."""
    return [[(0, 0, 0, 0) if p[3] < 16 else p for p in fila] for fila in px]


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        sys.exit(2)
    hojas = {}
    for n, ruta in ((2, sys.argv[1]), (3, sys.argv[2])):
        w, h, px = leer_png(open(ruta, "rb").read())
        if (w, h) != (1254, 1254):
            sys.exit("micropolis_educacion_arte: %s mide %dx%d, se esperaba 1254x1254" % (ruta, w, h))
        hojas[n] = limpiar(px)
    salida = [[(0, 0, 0, 0)] * W for _ in range(H)]
    for nombre, (n, caja, (ox, oy), w, h) in PIEZAS.items():
        px = hojas[n]
        x0, y0, x1, y1 = ajustar(px, caja)
        f = reducir(recorte(px, x0, y0, x1 - x0, y1 - y0), x1 - x0, y1 - y0, w, h)
        for j in range(h):
            salida[oy + j][ox:ox + w] = f[j]
        print("  %-14s %3dx%-3d -> %dx%d en (%d, %d)" % (nombre, x1 - x0, y1 - y0, w, h, ox, oy))
    escribir_png(sys.argv[3], W, H, salida)
    print("hoja de la educación: %s (%dx%d)" % (sys.argv[3], W, H))


if __name__ == "__main__":
    main()
