#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# gcc_fuentes.sh - descarga y prepara las fuentes de «GCC dentro de SaguiOS» (D647).
#
# GCC 13.3.0 (C y C++), las binutils 2.42 y lo que GCC necesita para correr (GMP, MPFR, MPC), más GNU patch
# y pkgconf, se compilan en cruzado para que corran DENTRO del SaguiOS (userland/terceros/gcc/gcc.mk).
# Las fuentes NO van en git: este guion baja los tarball de ftp.gnu.org (y pkgconf de distfiles.ariadne.space),
# comprueba su SHA-512 y extrae lo necesario en userland/terceros/gcc/fuentes/ (ignorada por git):
#
#   gcc-13.3.0       sin los demás lenguajes (Ada, Go, Fortran, D, Modula-2), sus bibliotecas ni testsuite/
#                    (el tarball es el mismo de tools/libstdcxx_fuentes.sh: la versión del g++ del anfitrión)
#   binutils-2.42    sin gdb, gold, gprofng, sim ni testsuite/ (la versión de las binutils del anfitrión)
#   gmp-6.2.1, mpfr-4.1.0, mpc-1.2.1   las de contrib/download_prerequisites de GCC 13.3.0 (sus SHA-512)
#   patch-2.7.6      GNU patch
#   pkgconf-2.1.1    pkg-config (ISC; sin glib, a diferencia del pkg-config de freedesktop)
#   cmake-3.28.3     CMake (BSD-3-Clause; la versión del cmake del anfitrión), sin la ayuda en HTML (Tests/ hace falta para configurarlo)
#
# Licencias (docs/terceros.md): GCC, binutils, GMP/MPFR/MPC (LGPL-3.0+) y patch son GPL-3.0-or-later o
# compatibles con la GPL v3 del proyecto (D258); pkgconf es ISC y CMake BSD-3-Clause (con sus bibliotecas incluidas:
# libuv, zlib, libarchive, expat, jsoncpp, librhash..., todas permisivas). Todo queda fuera de SEM_GPL=1.
#
#   tools/gcc_fuentes.sh [--forzar]
#
# Los tarball se guardan en ~/.local/saguitools/descargas (los comparten las copias de trabajo).
# Al final deja userland/terceros/gcc/fuentes/.preparado: sin él, el sistema se construye igual, sin el GCC
# de dentro (h641 lo salta).
set -euo pipefail

RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
DEST="$RAIZ/userland/terceros/gcc/fuentes"
CACHE="$HOME/.local/saguitools/descargas"
FORZAR=0
case "${1:-}" in
    --forzar) FORZAR=1 ;;
    -h|--help|--ayuda) sed -n '2,25p' "$0"; exit 0 ;;
    "") ;;
    *) echo "gcc_fuentes.sh: opción desconocida: $1" >&2; exit 2 ;;
esac

if [ -f "$DEST/.preparado" ] && [ "$FORZAR" = 0 ]; then
    echo "gcc_fuentes.sh: ya preparado en $DEST (--forzar para rehacer)"
    exit 0
fi
for h in curl sha512sum tar xz bzip2 gzip; do
    command -v "$h" >/dev/null 2>&1 || { echo "gcc_fuentes.sh: falta $h" >&2; exit 1; }
done

# fichero  URL  SHA-512. GCC: el de gcc.gnu.org/pub/gcc/releases/gcc-13.3.0/sha512.sum; GMP, MPFR y MPC: los de
# contrib/prerequisites.sha512 de GCC 13.3.0; CMake: el SHA-256 de su cmake-3.28.3-SHA-256.txt (72b7570e...) y su SHA-512
# calculado aquí; binutils, patch y pkgconf: comprobados el 2026-12-14 contra dos
# réplicas distintas (ftp.gnu.org y mirrors.kernel.org; pkgconf, contra el de su página de versiones).
TARBALLS=(
"gcc-13.3.0.tar.xz https://ftp.gnu.org/gnu/gcc/gcc-13.3.0/gcc-13.3.0.tar.xz ed5f2f4c6ed2c796fcf2c93707159e9dbd3ddb1ba063d549804dd68cdabbb6d550985ae1c8465ae9a336cfe29274a6eb0f42e21924360574ebd8e5d5c7c9a801"
"binutils-2.42.tar.xz https://ftp.gnu.org/gnu/binutils/binutils-2.42.tar.xz 155f3ba14cd220102f4f29a4f1e5cfee3c48aa03b74603460d05afb73c70d6657a9d87eee6eb88bf13203fe6f31177a5c9addc04384e956e7da8069c8ecd20a6"
"gmp-6.2.1.tar.bz2 https://ftp.gnu.org/gnu/gmp/gmp-6.2.1.tar.bz2 8904334a3bcc5c896ececabc75cda9dec642e401fb5397c4992c4fabea5e962c9ce8bd44e8e4233c34e55c8010cc28db0545f5f750cbdbb5f00af538dc763be9"
"mpfr-4.1.0.tar.bz2 https://ftp.gnu.org/gnu/mpfr/mpfr-4.1.0.tar.bz2 410208ee0d48474c1c10d3d4a59decd2dfa187064183b09358ec4c4666e34d74383128436b404123b831e585d81a9176b24c7ced9d913967c5fce35d4040a0b4"
"mpc-1.2.1.tar.gz https://ftp.gnu.org/gnu/mpc/mpc-1.2.1.tar.gz 3279f813ab37f47fdcc800e4ac5f306417d07f539593ca715876e43e04896e1d5bceccfb288ef2908a3f24b760747d0dbd0392a24b9b341bc3e12082e5c836ee"
"patch-2.7.6.tar.xz https://ftp.gnu.org/gnu/patch/patch-2.7.6.tar.xz fcca87bdb67a88685a8a25597f9e015f5e60197b9a269fa350ae35a7991ed8da553939b4bbc7f7d3cfd863c67142af403b04165633acbce4339056a905e87fbd"
"cmake-3.28.3.tar.gz https://github.com/Kitware/CMake/releases/download/v3.28.3/cmake-3.28.3.tar.gz 66e923925b764e1fe3d150c69dab3e0abd9e0c90d8e30cab63c3a1f70c3e37df0a5e3ff12b378eeae3bdc6608495f41399e6f81602e26b513b19fa19ff6c48fc"
"pkgconf-2.1.1.tar.xz https://distfiles.ariadne.space/pkgconf/pkgconf-2.1.1.tar.xz cdf0998cd87f6d5e5a6560037eb847fd9613d237858d26eec321c42f54ca40ac72b6749c48c5b32611841d701393b1217bdb6c0cba5efd2c138be10d0e8fb32d"
)

mkdir -p "$DEST" "$CACHE"
TMP="$(mktemp -d "$DEST/tmp.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT

for t in "${TARBALLS[@]}"; do
    set -- $t
    f="$CACHE/$1"
    if [ ! -f "$f" ]; then
        echo "gcc_fuentes.sh: descargando $2"
        curl -fsSL -o "$TMP/descarga" "$2"
        mv "$TMP/descarga" "$f"
    fi
    echo "$3  $f" | sha512sum -c --quiet - || { echo "gcc_fuentes.sh: el SHA-512 de $f no es el esperado" >&2; exit 1; }
done

# GCC: el compilador (gcc/, sin los frentes de otros lenguajes ni testsuite/) y las bibliotecas del anfitrión
# que necesita (libiberty, libcpp, libdecnumber, libcody, libbacktrace, zlib, include, c++tools) y libgcc
# (la libgcc.a de los programas de dentro). Lo de la raíz (configure, Makefile.in, config/...) entero.
G=gcc-13.3.0
tar xJf "$CACHE/$G.tar.xz" -C "$TMP" \
    --exclude="$G/gcc/testsuite" --exclude="$G/gcc/ada" --exclude="$G/gcc/go" --exclude="$G/gcc/fortran" \
    --exclude="$G/gcc/d" --exclude="$G/gcc/m2" --exclude="$G/gcc/jit" --exclude="$G/gcc/po" --exclude="$G/gcc/doc" \
    --exclude="$G/libstdc++-v3/testsuite" --exclude="$G/libstdc++-v3/doc" \
    --exclude="$G/libada" --exclude="$G/gnattools" --exclude="$G/libgo" --exclude="$G/gotools" \
    --exclude="$G/libphobos" --exclude="$G/libgfortran" --exclude="$G/libgm2" --exclude="$G/libobjc" \
    --exclude="$G/libsanitizer" --exclude="$G/libgomp" --exclude="$G/libffi" --exclude="$G/libvtv" \
    --exclude="$G/libitm" --exclude="$G/libquadmath" --exclude="$G/libatomic" --exclude="$G/libssp" \
    --exclude="$G/libcc1" --exclude="$G/lto-plugin" --exclude="$G/maintainer-scripts" "$G"
# gcc/doc: solo lo que el Makefile de gcc exige que exista (los .texi de las opciones y las páginas de manual
# no se construyen: --disable-doc no existe en GCC, pero sin makeinfo se saltan).
tar xJf "$CACHE/$G.tar.xz" -C "$TMP" --wildcards "$G/gcc/doc/include/*" "$G/gcc/doc/*.texi" 2>/dev/null || true
# Del frente de D, solo sus «ganchos» del objetivo: genhooks los lee aunque D no se construya.
tar xJf "$CACHE/$G.tar.xz" -C "$TMP" "$G/gcc/d/d-target.def" "$G/gcc/d/d-target.h" "$G/gcc/d/d-target-def.h"

B=binutils-2.42
tar xJf "$CACHE/$B.tar.xz" -C "$TMP" \
    --exclude="$B/gdb" --exclude="$B/gdbserver" --exclude="$B/gdbsupport" --exclude="$B/sim" \
    --exclude="$B/gold" --exclude="$B/gprofng" --exclude="$B/gprof" --exclude="$B/readline" \
    --exclude="$B/ld/testsuite" --exclude="$B/gas/testsuite" "$B"

tar xjf "$CACHE/gmp-6.2.1.tar.bz2" -C "$TMP"
tar xjf "$CACHE/mpfr-4.1.0.tar.bz2" -C "$TMP"
tar xzf "$CACHE/mpc-1.2.1.tar.gz" -C "$TMP"
tar xJf "$CACHE/patch-2.7.6.tar.xz" -C "$TMP"
tar xJf "$CACHE/pkgconf-2.1.1.tar.xz" -C "$TMP"
tar xzf "$CACHE/cmake-3.28.3.tar.gz" -C "$TMP" --exclude="cmake-3.28.3/Help"

for d in "$G" "$B" gmp-6.2.1 mpfr-4.1.0 mpc-1.2.1 patch-2.7.6 pkgconf-2.1.1 cmake-3.28.3; do
    rm -rf "$DEST/$d"
    mv "$TMP/$d" "$DEST/$d"
done
echo "gcc-13.3.0 binutils-2.42 gmp-6.2.1 mpfr-4.1.0 mpc-1.2.1 patch-2.7.6 pkgconf-2.1.1 cmake-3.28.3" > "$DEST/.preparado"
echo "gcc_fuentes.sh: fuentes en $DEST"
