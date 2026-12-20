#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# openrct2_sonda.sh - mira qué ficheros de OpenRCT2 compilan ya con las cabeceras del SaguiOS (D671).
#
# Compila con -fsyntax-only cada .cpp de src/openrct2 y src/openrct2-ui del árbol recortado
# (tools/openrct2_fuentes.sh) con las opciones de la libstdc++ del SaguiOS (CXXFLAGS_STDCXX: C++20,
# libc común, libsdl2 propia) y deja el primer error de cada uno que falla. Sirve para medir lo que
# falta antes del port (fase 3): no genera nada para la imagen.
#
#   tools/openrct2_sonda.sh [CARPETA_DE_SALIDA]     (por omisión build/openrct2-sonda)
#
# Pide la libstdc++ ya construida (make, con tools/libstdcxx_fuentes.sh hecho).
set -uo pipefail
R="$(cd "$(dirname "$0")/.." && pwd)"
S="$R/userland/terceros/openrct2/fuentes"
OUT="${1:-$R/build/openrct2-sonda}"
[ -f "$S/.preparado" ] || { echo "openrct2_sonda.sh: faltan las fuentes; tools/openrct2_fuentes.sh" >&2; exit 1; }
[ -d "$R/build/stdcxx/obra/include" ] || { echo "openrct2_sonda.sh: falta la libstdc++ construida (make)" >&2; exit 1; }
cd "$R"
FL="-m32 -march=i686 -std=gnu++20 -fno-char8_t -O0 -fno-pic -fno-pie -fno-stack-protector -mfpmath=387
 -fexcess-precision=standard -nostdinc -nostdinc++ -Ibuild/stdcxx/obra/include/i686-pc-elf -Ibuild/stdcxx/obra/include
 -Iuserland/terceros/libstdcxx/fuentes/gcc-13.3.0/libstdc++-v3/libsupc++ -isystem build/cxx/envoltorios
 -isystem userland/libc -isystem userland/libstdcxx/inc -isystem $(gcc -print-file-name=include)
 -idirafter userland/inc -idirafter kernel/inc -U__linux__ -U__linux -Ulinux -U__gnu_linux__ -U__unix__ -U__unix
 -Uunix -D__SAGUIOS__ -DSAGUI_LIBC_COMPLETA -isystem $S/terceros-incluidos -isystem $S/src/thirdparty
 -isystem userland/libsdl2 -I$S/src -DDISABLE_NETWORK -DDISABLE_HTTP -DNO_TTF -DDISABLE_DISCORD_RPC
 -DDISABLE_OPENGL -DDISABLE_FLAC -DDISABLE_VORBIS -DDISABLE_VERSION_CHECKER -D__unix__ -w"
mkdir -p "$OUT"
rm -f -- "$OUT"/*.log
compila() { n=$(echo "${1#$S/src/}" | tr / _); env -u CPATH g++ $FL -fsyntax-only "$1" > "$OUT/$n.log" 2>&1 && rm -f -- "$OUT/$n.log"; }
export -f compila; export FL OUT S
total=$(find "$S/src/openrct2" "$S/src/openrct2-ui" -name '*.cpp' | wc -l)
find "$S/src/openrct2" "$S/src/openrct2-ui" -name '*.cpp' | sort | xargs -P2 -n1 bash -c 'compila "$0"'
mal=$(ls "$OUT" | wc -l)
for f in "$OUT"/*.log; do
    [ -f "$f" ] || continue
    echo "$(basename "$f" .log): $(grep -m1 'error' "$f" | sed 's/^[^ ]*: //' | cut -c1-100)"
done
echo "openrct2_sonda.sh: $((total - mal)) de $total ficheros compilan; los que fallan, en $OUT"
