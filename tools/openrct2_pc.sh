#!/usr/bin/env bash
# openrct2_pc.sh - compila en el PC (Linux, g++ y SDL2 del anfitrión) el OpenRCT2 recortado del SaguiOS (D671).
#
# Sirve de referencia antes y durante el port: lo que se recorta o se parchea en
# userland/terceros/openrct2/fuentes (tools/openrct2_fuentes.sh) se prueba primero aquí.
# Construye en ~/.local/saguitools/openrct2-pc (fuera del repositorio):
#   - libzip 1.11.2 estática (BSD-3-Clause; Ubuntu no trae la de desarrollo), si falta;
#   - nlohmann/json la trae ya el árbol recortado (terceros-incluidos/);
#   - OpenRCT2 con las mismas opciones que tendrá el port: sin red, HTTP, TTF, Discord, scripting,
#     OpenGL, FLAC ni Vorbis, y sin descargas.
# Los parches del SaguiOS cambian thread_local por ORCT_TLS (D671): aquí vale thread_local, como upstream.
# Pide al anfitrión: cmake, make, g++, pkg-config y las cabeceras de SDL2, libpng, zlib, zstd e ICU.
#
#   tools/openrct2_pc.sh            compilar (o seguir compilando)
#   tools/openrct2_pc.sh --ruta     decir dónde queda el ejecutable
#
# Para jugar en el PC hacen falta los datos del RCT2 (tools/openrct2_datos.sh, privados) y los libres
# (tools/openrct2_fuentes.sh --datos-libres); por ejemplo:
#   openrct2 --openrct2-data-path=userland/terceros/openrct2/datos-libres --rct2-data-path=input_share/games/RCT2
set -euo pipefail

RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
S="$RAIZ/userland/terceros/openrct2/fuentes"
PC="$HOME/.local/saguitools/openrct2-pc"
O="$PC/obra-recortada"
CACHE="$HOME/.local/saguitools/descargas/openrct2"
ZIP_VER=1.11.2
ZIP_URL="https://libzip.org/download/libzip-${ZIP_VER}.tar.xz"
ZIP_SHA256=5d471308cef4c4752bbcf973d9cd37ba4cb53739116c30349d4764ba1410dfc1

if [ "${1:-}" = "--ruta" ]; then echo "$O/openrct2"; exit 0; fi

[ -f "$S/.preparado" ] || { echo "openrct2_pc.sh: faltan las fuentes; tools/openrct2_fuentes.sh" >&2; exit 1; }
for h in cmake make g++ pkg-config curl sha256sum; do
    command -v "$h" >/dev/null 2>&1 || { echo "openrct2_pc.sh: falta $h" >&2; exit 1; }
done
# El CPATH del entorno del SaguiOS (D191) no debe llegar a una compilación del anfitrión.
unset CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH

if [ ! -f "$PC/lib/libzip.a" ]; then
    mkdir -p "$CACHE"
    T="$CACHE/libzip-${ZIP_VER}.tar.xz"
    [ -f "$T" ] || curl -fL --retry 3 -o "$T" "$ZIP_URL"
    echo "$ZIP_SHA256  $T" | sha256sum -c --status || { echo "openrct2_pc.sh: suma de libzip incorrecta" >&2; exit 1; }
    rm -rf -- "$CACHE/libzip-${ZIP_VER}"
    tar -xJf "$T" -C "$CACHE"
    cmake -S "$CACHE/libzip-${ZIP_VER}" -B "$CACHE/libzip-${ZIP_VER}/obra" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_INSTALL_PREFIX="$PC" -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF \
        -DENABLE_COMMONCRYPTO=OFF -DENABLE_GNUTLS=OFF -DENABLE_MBEDTLS=OFF -DENABLE_OPENSSL=OFF \
        -DENABLE_WINDOWS_CRYPTO=OFF -DENABLE_BZIP2=OFF -DENABLE_LZMA=OFF -DENABLE_ZSTD=OFF \
        -DBUILD_TOOLS=OFF -DBUILD_REGRESS=OFF -DBUILD_OSSFUZZ=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOC=OFF
    make -C "$CACHE/libzip-${ZIP_VER}/obra" -j2 install
fi

mkdir -p "$O"
export PKG_CONFIG_PATH="$PC/lib/pkgconfig"
# El CMake de OpenRCT2 toma la versión de «git describe»; las fuentes están dentro de NUESTRO repositorio
# y saldría la versión del SaguiOS. Sin git a la vista, dice la suya (v0.5.8).
GIT_DIR=/nonexistent GIT_CEILING_DIRECTORIES="$S" cmake -S "$S" -B "$O" -DCMAKE_BUILD_TYPE=RelWithDebInfo -DOPENRCT2_USE_CCACHE=OFF \
    -DDISABLE_NETWORK=ON -DDISABLE_HTTP=ON -DDISABLE_TTF=ON -DDISABLE_DISCORD_RPC=ON -DENABLE_SCRIPTING=OFF \
    -DDISABLE_OPENGL=ON -DDISABLE_FLAC=ON -DDISABLE_VORBIS=ON -DDISABLE_VERSION_CHECKER=ON \
    -DDISABLE_GOOGLE_BENCHMARK=ON -DDOWNLOAD_TITLE_SEQUENCES=OFF -DDOWNLOAD_OBJECTS=OFF \
    -DDOWNLOAD_OPENSFX=OFF -DDOWNLOAD_OPENMUSIC=OFF -DWITH_TESTS=OFF \
    -DCMAKE_CXX_FLAGS="-isystem $PC/include -isystem $S/terceros-incluidos -DORCT_TLS=thread_local" > "$O/cmake.log" 2>&1 \
    || { tail -20 "$O/cmake.log" >&2; exit 1; }
make -C "$O" -j2 > "$O/make.log" 2>&1 || { grep -n "error" "$O/make.log" | head -20 >&2; exit 1; }
echo "openrct2_pc.sh: listo: $O/openrct2"
