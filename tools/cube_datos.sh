#!/usr/bin/env bash
# cube_datos.sh - baja el paquete de Cube de agosto de 2005 para quien compila su imagen PRIVADA (D543).
#
# El CÓDIGO de Cube es libre (zlib), pero los datos del juego (mapas, texturas, modelos, sonidos y
# música) son de decenas de autores, con condiciones propias (no comercial, «sin modificar», «pida
# permiso»...; docs/cube.md). Por eso NO van en git ni en las imágenes públicas: este guion los baja
# del proyecto «cube» de SourceForge (cube_2005_08_29_unix.tar.gz), comprueba su suma SHA-256 y deja
# la carpeta del juego, sin tocar, en input_share/games/Cube (ignorada por git; el make la copia a
# /jogos/Cube de la partición de juegos). Es uso propio: las entregas se compilan sin input_share.
#
#   tools/cube_datos.sh [--tar FICHERO] [--forzar]
#
#   --tar FICHERO   usar un cube_2005_08_29_unix.tar.gz ya descargado (se comprueba igual la suma)
#   --forzar        rehacer aunque ya esté preparado
set -euo pipefail

URL="https://sourceforge.net/projects/cube/files/cube/2005_08_29/cube_2005_08_29_unix.tar.gz/download"
SHA256=f531fdeaa30e5af430b1c9c8eaeb44c92e349490d6235261368049e3915720c4

RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
DEST="$RAIZ/input_share/games/Cube"
TAR=""
FORZAR=0
while [ $# -gt 0 ]; do
    case "$1" in
        --tar)    TAR="$2"; shift 2 ;;
        --forzar) FORZAR=1; shift ;;
        -h|--help|--ayuda) sed -n '2,15p' "$0"; exit 0 ;;
        *) echo "cube_datos.sh: opción desconocida: $1" >&2; exit 2 ;;
    esac
done

if [ -f "$DEST/.preparado" ] && [ "$FORZAR" = 0 ]; then
    echo "cube_datos.sh: ya preparado en $DEST (--forzar para rehacer)"
    exit 0
fi
for h in curl sha256sum tar; do
    command -v "$h" >/dev/null 2>&1 || { echo "cube_datos.sh: falta $h" >&2; exit 1; }
done

TMP="$(mktemp -d "${TMPDIR:-/tmp}/cube-datos.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
if [ -z "$TAR" ]; then
    TAR="$TMP/cube.tar.gz"
    echo "cube_datos.sh: bajando $URL (unos 29 MB)"
    curl -fL --retry 3 -o "$TAR" "$URL"
fi
suma="$(sha256sum "$TAR" | cut -d' ' -f1)"
if [ "$suma" != "$SHA256" ]; then
    echo "cube_datos.sh: la suma SHA-256 no coincide ($suma, se esperaba $SHA256)" >&2
    exit 1
fi
# El archivo es dato no fiable: solo se extrae (sin ejecutar nada) y se copian las carpetas conocidas.
tar -xzf "$TAR" -C "$TMP"
rm -rf "$DEST"
mkdir -p "$DEST"
for d in data packages docs demos; do
    [ -d "$TMP/cube/$d" ] && cp -r "$TMP/cube/$d" "$DEST/"
done
cp "$TMP/cube/readme.html" "$TMP/cube/autoexec.cfg" "$DEST/" 2>/dev/null || true
mkdir -p "$DEST/savegames" "$DEST/screenshots"
touch "$DEST/.preparado"
echo "cube_datos.sh: listo en $DEST (uso propio: no se publica)"
