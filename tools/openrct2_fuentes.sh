#!/usr/bin/env bash
# openrct2_fuentes.sh - descarga OpenRCT2 y prepara la versión recortada del SaguiOS (D671).
#
# OpenRCT2 (GPL-3.0-or-later) es la reimplementación libre de RollerCoaster Tycoon 2. Sus fuentes NO van
# en git (son ~120 MB; recortadas, ~85 MB): este guion baja la versión fijada, comprueba su SHA-256 y deja
# en userland/terceros/openrct2/fuentes/ (ignorada por git) solo lo que usa el port; lo quitado y el
# porqué están en userland/terceros/openrct2/ORIGEM.md. Si hay parches propios en
# userland/terceros/openrct2/parches/*.patch, se aplican en orden.
#
# Con --datos-libres baja también los datos LIBRES de OpenRCT2 (objetos, secuencias del título, sonidos
# y música; CC-BY-4.0, CC-BY-SA-4.0 y MIT) a userland/terceros/openrct2/datos-libres/ (ignorada por git).
# Los datos del juego original (RCT2) son comerciales y van aparte: tools/openrct2_datos.sh.
#
#   tools/openrct2_fuentes.sh [--datos-libres] [--forzar]
#
# Las descargas se guardan en ~/.local/saguitools/descargas/openrct2 (las comparten las copias de trabajo).
set -euo pipefail

VERSAO=0.5.8
URL="https://github.com/OpenRCT2/OpenRCT2/archive/refs/tags/v${VERSAO}.tar.gz"
SHA256=5a62a2e18f04603ced27b8f12453e7af23a190f6e4a4e715042808d2eb3eafd6
# nlohmann/json (MIT, una sola cabecera): OpenRCT2 la pide al sistema.
JSON_URL="https://github.com/nlohmann/json/releases/download/v3.11.3/json.hpp"
JSON_SHA256=9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6
JSON_FWD_URL="https://github.com/nlohmann/json/releases/download/v3.11.3/json_fwd.hpp"
JSON_FWD_SHA256=5cefbba751baf5243033fd894c70be9b37103d64b3d3a959e4173197d71137b9
# zstd (BSD-3-Clause o GPL-2.0, a elegir; se usa como BSD): los .park van comprimidos con él. Solo lib/.
ZSTD_URL="https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz"
ZSTD_SHA256=eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3

# Los datos libres, con las versiones y sumas de assets.json de la 0.5.8.
DATOS_LIBRES="
objects https://github.com/OpenRCT2/objects/releases/download/v1.8.1/objects.zip 3252a55634db940ebca1df6c8e1f34eb53784d77d8ed99d668f4613196540c4f
title-sequences https://github.com/OpenRCT2/title-sequences/releases/download/v0.5.6/title-sequences.zip 37ac28985baf183bae27af72710613595f683dc24892c05989fb6bfd016bdb5d
opensound https://github.com/OpenRCT2/OpenSoundEffects/releases/download/v1.0.6/opensound.zip 06b90f3e19c216752df441d551b26a9e3e1ba7755bdd2102504b73bf993608be
openmusic https://github.com/OpenRCT2/OpenMusic/releases/download/v1.6.1/openmusic.zip 994b350d3b180ee1cb9619fe27f7ebae3a1a5232840c4bd47a89f33fa89de1a1
"

RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
BASE="$RAIZ/userland/terceros/openrct2"
DEST="$BASE/fuentes"
CACHE="$HOME/.local/saguitools/descargas/openrct2"
FORZAR=0
LIVRES=0

while [ $# -gt 0 ]; do
    case "$1" in
        --forzar)       FORZAR=1; shift ;;
        --datos-libres) LIVRES=1; shift ;;
        -h|--help|--ayuda) sed -n '2,17p' "$0"; exit 0 ;;
        *) echo "openrct2_fuentes.sh: opción desconocida: $1" >&2; exit 2 ;;
    esac
done

for h in curl sha256sum tar; do
    command -v "$h" >/dev/null 2>&1 || { echo "openrct2_fuentes.sh: falta $h" >&2; exit 1; }
done
mkdir -p "$CACHE"

# baixar URL FICHERO SHA256: descarga si falta y comprueba la suma (si no cuadra, se borra y se para).
baixar() {
    local url="$1" f="$2" suma="$3"
    if [ ! -f "$f" ]; then
        echo "openrct2_fuentes.sh: descargando $url"
        curl -fL --retry 3 -o "$f.parcial" "$url"
        mv "$f.parcial" "$f"
    fi
    if ! echo "$suma  $f" | sha256sum -c --status; then
        echo "openrct2_fuentes.sh: la suma SHA-256 de $f no cuadra; se borra" >&2
        rm -f -- "$f"
        exit 1
    fi
}

if [ -f "$DEST/.preparado" ] && [ "$FORZAR" = 0 ]; then
    echo "openrct2_fuentes.sh: fuentes ya preparadas en $DEST (--forzar para rehacer)"
else
    TAR="$CACHE/OpenRCT2-v${VERSAO}.tar.gz"
    baixar "$URL" "$TAR" "$SHA256"
    baixar "$JSON_URL" "$CACHE/json-3.11.3.hpp" "$JSON_SHA256"
    baixar "$JSON_FWD_URL" "$CACHE/json_fwd-3.11.3.hpp" "$JSON_FWD_SHA256"
    baixar "$ZSTD_URL" "$CACHE/zstd-1.5.7.tar.gz" "$ZSTD_SHA256"

    # Se extrae a una carpeta nueva y solo después se sustituye la anterior.
    TMP="$BASE/fuentes.nuevas"
    rm -rf -- "$TMP"
    mkdir -p "$TMP"
    # Lo que se deja fuera (ORIGEM.md explica cada cosa).
    tar -xzf "$TAR" -C "$TMP" --strip-components=1 \
        --exclude="OpenRCT2-${VERSAO}/test" \
        --exclude="OpenRCT2-${VERSAO}/docs" \
        --exclude="OpenRCT2-${VERSAO}/debian" \
        --exclude="OpenRCT2-${VERSAO}/emscripten" \
        --exclude="OpenRCT2-${VERSAO}/scripts" \
        --exclude="OpenRCT2-${VERSAO}/resources/mac" \
        --exclude="OpenRCT2-${VERSAO}/data/shaders" \
        --exclude="OpenRCT2-${VERSAO}/src/openrct2-android" \
        --exclude="OpenRCT2-${VERSAO}/src/openrct2-win" \
        --exclude="OpenRCT2-${VERSAO}/src/thirdparty/quickjs-ng" \
        --exclude="OpenRCT2-${VERSAO}/distribution/android" \
        --exclude="OpenRCT2-${VERSAO}/distribution/windows" \
        --exclude="OpenRCT2-${VERSAO}/distribution/macos" \
        --exclude="OpenRCT2-${VERSAO}/*.sln" \
        --exclude="OpenRCT2-${VERSAO}/*.proj" \
        --exclude="OpenRCT2-${VERSAO}/*.props" \
        --exclude="OpenRCT2-${VERSAO}/*.targets" \
        --exclude="OpenRCT2-${VERSAO}/OpenRCT2.entitlements" \
        --exclude="OpenRCT2-${VERSAO}/CMakeLists_mingw.txt" \
        --exclude="OpenRCT2-${VERSAO}/CMakeSettings.json"
    # Idiomas: solo el inglés británico (la base obligatoria) y el español.
    find "$TMP/data/language" -name '*.txt' ! -name 'en-GB.txt' ! -name 'es-ES.txt' -delete
    mkdir -p "$TMP/terceros-incluidos/nlohmann"
    cp "$CACHE/json-3.11.3.hpp" "$TMP/terceros-incluidos/nlohmann/json.hpp"
    cp "$CACHE/json_fwd-3.11.3.hpp" "$TMP/terceros-incluidos/nlohmann/json_fwd.hpp"
    mkdir -p "$TMP/terceros-incluidos/zstd"
    tar -xzf "$CACHE/zstd-1.5.7.tar.gz" -C "$TMP/terceros-incluidos/zstd" --strip-components=2 \
        zstd-1.5.7/lib/common zstd-1.5.7/lib/compress zstd-1.5.7/lib/decompress \
        zstd-1.5.7/lib/zstd.h zstd-1.5.7/lib/zstd_errors.h
    tar -xzf "$CACHE/zstd-1.5.7.tar.gz" -C "$TMP/terceros-incluidos/zstd" --strip-components=1 zstd-1.5.7/LICENSE

    if [ -d "$BASE/parches" ]; then
        for p in "$BASE"/parches/*.patch; do
            [ -f "$p" ] || continue
            echo "openrct2_fuentes.sh: parche $(basename "$p")"
            patch -d "$TMP" -p1 --forward --batch < "$p"
        done
    fi
    echo "$VERSAO" > "$TMP/.preparado"
    rm -rf -- "$DEST"
    mv "$TMP" "$DEST"
    echo "openrct2_fuentes.sh: listo en $DEST ($(du -sh "$DEST" | cut -f1))"
fi

if [ "$LIVRES" = 1 ]; then
    command -v python3 >/dev/null 2>&1 || { echo "openrct2_fuentes.sh: falta python3" >&2; exit 1; }
    LD="$BASE/datos-libres"
    mkdir -p "$LD"
    echo "$DATOS_LIBRES" | while read -r nome url suma; do
        [ -n "$nome" ] || continue
        baixar "$url" "$CACHE/$nome.zip" "$suma"
        # Como el «make install» de OpenRCT2: objetos en object/, secuencias en sequence/; los zip de
        # sonido y música ya traen sus carpetas (assetpack/ y object/).
        case "$nome" in
            objects)         sub=object ;;
            title-sequences) sub=sequence ;;
            *)               sub=. ;;
        esac
        mkdir -p "$LD/$sub"
        python3 -I -c 'import sys,zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' \
            "$CACHE/$nome.zip" "$LD/$sub"
    done
    echo "openrct2_fuentes.sh: datos libres en $LD"
fi
