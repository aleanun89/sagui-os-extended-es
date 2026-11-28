#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# aoen_arte_libre.sh - rehace el arte libre de AoEN (D495): userland/juegos/aoen/arte/{castillo,bombarda,galeon}.png y arte_meta.h.
#
# Descarga de OpenGameArt (todo CC0, ver docs/terceros.md) con sumas SHA-256 fijas, reduce con tools/aoen_arte_reducir.c
# (en el PC; usa stb_image del repositorio) y compone con tools/aoen_arte_libre.py (estandartes, cañón, quitar el suelo).
# Los PNG resultantes YA están en el repositorio (pequeños, CC0): este guion solo hace falta para regenerarlos.
#   tools/aoen_arte_libre.sh [CARPETA_DE_TRABAJO]
set -eu
RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
TMP="${1:-$(mktemp -d)}"
mkdir -p "$TMP/dl" "$TMP/raw"
OGA=https://opengameart.org/sites/default/files

bajar() {   # fichero_remoto suma local
    [ -f "$TMP/dl/$3" ] || curl -fsSL -o "$TMP/dl/$3" "$OGA/$1"
    echo "$2  $TMP/dl/$3" | sha256sum -c --quiet - || { echo "aoen_arte_libre: suma distinta en $3" >&2; exit 1; }
}
# «Western-European Castle (Isometric 2.5D)», feudalwars, CC0 (castle_7.png y castle_8.png son el mismo fichero)
bajar castle_8.png 09da8841806e1920b60e6e2c604aa750efe6d4482beab65160240c0c0555627e castillo.png
# «Medieval Wooden Guard Tower (Isometric 2.5D)», feudalwars, CC0
bajar watchtower_wooden.png 820127f433ba2843de67ab0b061156bb04e6d361e2faac21ab4818cc17fdde09 torre.png
# «Pirate Ships - 3 Types with Multiple Angle Renders», City Building Game Art (CityBuildingKit.com), CC0
bajar 'Pirates%21_Ships_sprites%20and%20sources.zip' 0305fe70cccfbe2fcc23e601ca167e59402a95a963ac74c497ffe5101c868842 barcos.zip

cc -O2 -o "$TMP/reducir" "$RAIZ/tools/aoen_arte_reducir.c" -I"$RAIZ/userland/terceros/stbimage" -lm
"$TMP/reducir" "$TMP/dl/castillo.png" "$TMP/raw/castillo.raw" 0.56 sin
"$TMP/reducir" "$TMP/dl/torre.png" "$TMP/raw/torre.raw" 0.72 sin
unzip -q -o "$TMP/dl/barcos.zip" 'Pirates!_Ships_sprites and sources/Pirates!_ShipCannonLarge/Pirates!_ShipCannonLarge_sprites/Pirates!_ShipLarge_rotation/*' -d "$TMP/zip"
for i in 1 2 3 4 5 6 7 8; do
    "$TMP/reducir" "$TMP/zip/Pirates!_Ships_sprites and sources/Pirates!_ShipCannonLarge/Pirates!_ShipCannonLarge_sprites/Pirates!_ShipLarge_rotation/Pirates!_ShipLarge_rotation_angle0$i.png" "$TMP/raw/nave$i.raw" 0.05 sin
done
python3 "$RAIZ/tools/aoen_arte_libre.py" "$TMP/raw" "$RAIZ/userland/juegos/aoen/arte"
