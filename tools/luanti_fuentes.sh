#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# luanti_fuentes.sh - descarga Luanti y prepara la versión recortada del SaguiOS (D675, prueba de viabilidad).
#
# Luanti (antes Minetest; LGPL-2.1-or-later) es un motor libre de mundos de bloques. Sus fuentes NO van en git: este
# guion baja la versión estable fijada, comprueba su SHA-256 y deja en userland/terceros/luanti/fuentes/ (ignorada
# por git) lo que usa el port, con los parches de userland/terceros/luanti/parches/*.patch. Baja también FreeType
# (licencia FTL o GPL-2.0, a elegir; se usa como FTL) y la zstd (BSD-3-Clause), que Luanti pide al sistema.
# El detalle de lo que se quita y por qué: userland/terceros/luanti/ORIGEM.md.
#
#   tools/luanti_fuentes.sh [--forzar]
#
# Las descargas se guardan en ~/.local/saguitools/descargas/luanti (las comparten las copias de trabajo).
set -euo pipefail

VERSAO=5.18.1
URL="https://github.com/luanti-org/luanti/archive/refs/tags/${VERSAO}.tar.gz"
SHA256=bb471ca0499e890efa482b37dd6d7f81e4c212927fd3939a598831ba50368b62
FT_VERSAO=2.13.3
FT_URL="https://download.savannah.gnu.org/releases/freetype/freetype-${FT_VERSAO}.tar.xz"
FT_SHA256=0550350666d427c74daeb85d5ac7bb353acba5f76956395995311a9c6f063289
# La misma zstd y la misma suma que tools/openrct2_fuentes.sh (D671).
ZSTD_URL="https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz"
ZSTD_SHA256=eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3

RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
BASE="$RAIZ/userland/terceros/luanti"
DEST="$BASE/fuentes"
CACHE="$HOME/.local/saguitools/descargas/luanti"
FORZAR=0
while [ $# -gt 0 ]; do
    case "$1" in
        --forzar) FORZAR=1; shift ;;
        -h|--help|--ayuda) sed -n '3,14p' "$0"; exit 0 ;;
        *) echo "luanti_fuentes.sh: opción desconocida: $1" >&2; exit 2 ;;
    esac
done
for h in curl sha256sum tar xz patch; do
    command -v "$h" >/dev/null 2>&1 || { echo "luanti_fuentes.sh: falta $h" >&2; exit 1; }
done
mkdir -p "$CACHE"

# baixar URL FICHERO SHA256: descarga si falta y comprueba la suma (si no cuadra, se borra y se para).
baixar() {
    local url="$1" f="$2" suma="$3"
    if [ ! -f "$f" ]; then
        echo "luanti_fuentes.sh: descargando $url"
        curl -fL --retry 3 -o "$f.parcial" "$url"
        mv "$f.parcial" "$f"
    fi
    if ! echo "$suma  $f" | sha256sum -c --status; then
        echo "luanti_fuentes.sh: la suma SHA-256 de $f no cuadra; se borra" >&2
        rm -f -- "$f"
        exit 1
    fi
}

if [ -f "$DEST/.preparado" ] && [ "$FORZAR" = 0 ]; then
    echo "luanti_fuentes.sh: fuentes ya preparadas en $DEST (--forzar para rehacer)"
    exit 0
fi
baixar "$URL" "$CACHE/luanti-${VERSAO}.tar.gz" "$SHA256"
baixar "$FT_URL" "$CACHE/freetype-${FT_VERSAO}.tar.xz" "$FT_SHA256"
baixar "$ZSTD_URL" "$CACHE/zstd-1.5.7.tar.gz" "$ZSTD_SHA256"

# Se extrae a una carpeta nueva y solo después se sustituye la anterior.
TMP="$BASE/fuentes.nuevas"
rm -rf -- "$TMP"
mkdir -p "$TMP/terceros-incluidos/freetype" "$TMP/terceros-incluidos/zstd"
L="luanti-${VERSAO}"
tar -xzf "$CACHE/luanti-${VERSAO}.tar.gz" -C "$TMP" --strip-components=1 \
    --exclude="$L/android" --exclude="$L/fastlane" --exclude="$L/po" --exclude="$L/util" \
    --exclude="$L/lib/catch2" --exclude="$L/lib/sha256" --exclude="$L/src/unittest" --exclude="$L/src/benchmark" --exclude="$L/src/test" \
    --exclude="$L/.github" --exclude="$L/Dockerfile" --exclude="$L/shell.nix" --exclude="$L/vcpkg.json"
# D675 (fase 2): de las traducciones, solo las de los idiomas del sistema (español y portugués de Brasil); el inglés es el original.
tar -xzf "$CACHE/luanti-${VERSAO}.tar.gz" -C "$TMP" --strip-components=1 "$L/po/es/luanti.po" "$L/po/pt_BR/luanti.po"
F="freetype-${FT_VERSAO}"
tar -xJf "$CACHE/freetype-${FT_VERSAO}.tar.xz" -C "$TMP/terceros-incluidos/freetype" --strip-components=1 \
    "$F/include" "$F/LICENSE.TXT" "$F/docs/FTL.TXT" "$F/src/autofit" "$F/src/base" "$F/src/gzip" "$F/src/psnames" "$F/src/raster" \
    "$F/src/sfnt" "$F/src/smooth" "$F/src/truetype"
Z="$TMP/terceros-incluidos/zstd"
tar -xzf "$CACHE/zstd-1.5.7.tar.gz" -C "$Z" --strip-components=2 zstd-1.5.7/lib/common zstd-1.5.7/lib/compress \
    zstd-1.5.7/lib/decompress zstd-1.5.7/lib/zstd.h zstd-1.5.7/lib/zstd_errors.h
tar -xzf "$CACHE/zstd-1.5.7.tar.gz" -C "$Z" --strip-components=1 zstd-1.5.7/LICENSE
for p in "$BASE"/parches/*.patch; do
    [ -f "$p" ] || continue
    echo "luanti_fuentes.sh: parche $(basename "$p")"
    patch -d "$TMP" -p1 --forward --batch < "$p"
done
echo "$VERSAO" > "$TMP/.preparado"
rm -rf -- "$DEST"
mv "$TMP" "$DEST"
echo "luanti_fuentes.sh: listo en $DEST ($(du -sh "$DEST" | cut -f1))"
