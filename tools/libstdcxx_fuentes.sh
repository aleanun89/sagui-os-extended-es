#!/usr/bin/env bash
# libstdcxx_fuentes.sh - descarga y prepara las fuentes de la libstdc++ de GCC (D671).
#
# La biblioteca estándar de C++ del SaguiOS «completa» (C++20: thread, filesystem, format...) es la
# libstdc++ de GCC compilada sobre la libc común (userland/libc). Es GPL-3.0 con la GCC Runtime Library
# Exception 3.1 (docs/terceros.md). Las fuentes NO van en git: este guion baja el tarball de GCC de la
# MISMA versión que el g++ del anfitrión (las cabeceras de la libstdc++ usan funciones internas del
# compilador y deben ir a juego), comprueba su SHA-512 y extrae solo lo necesario en
# userland/terceros/libstdcxx/fuentes/ (ignorada por git):
#
#   gcc-13.3.0/libstdc++-v3   sin testsuite/ ni doc/ (60+16 MB que no se usan; solo sus Makefile.in)
#   gcc-13.3.0/libgcc         solo por las cabeceras gthr*.h (los hilos sobre pthread)
#   gcc-13.3.0/config, config.sub, config.guess, config.rpath, install-sh, ltmain.sh, missing, mkinstalldirs,
#   config-ml.in, gcc/BASE-VER, gcc/DATESTAMP, COPYING3, COPYING.RUNTIME: lo que pide el configure;
#   gcc-13.3.0/include y libiberty/cp-demangle.[ch]: el demangler (abi::__cxa_demangle) de la libsupc++.
#
# El configure y la compilación los hace el Makefile (userland/libstdcxx/libstdcxx.mk), en build/.
#
#   tools/libstdcxx_fuentes.sh [--tarball FICHERO] [--forzar]
#
#   --tarball FICHERO  usar un tarball ya descargado (se comprueba igual el SHA-512)
#   --forzar           borrar lo preparado y volver a empezar
#
# El tarball se guarda en ~/.local/saguitools/descargas (lo comparten las copias de trabajo).
# Al final deja userland/terceros/libstdcxx/fuentes/.preparado: sin él, el sistema se construye igual,
# con el C++ mínimo de siempre (userland/libcxx) y sin lo que necesita la libstdc++ (h671, OpenRCT2).
set -euo pipefail

VERSAO=13.3.0
URL="https://ftp.gnu.org/gnu/gcc/gcc-${VERSAO}/gcc-${VERSAO}.tar.xz"
# El de https://gcc.gnu.org/pub/gcc/releases/gcc-13.3.0/sha512.sum (comprobado el 2026-12-13).
SHA512=ed5f2f4c6ed2c796fcf2c93707159e9dbd3ddb1ba063d549804dd68cdabbb6d550985ae1c8465ae9a336cfe29274a6eb0f42e21924360574ebd8e5d5c7c9a801

RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
DEST="$RAIZ/userland/terceros/libstdcxx/fuentes"
CACHE="$HOME/.local/saguitools/descargas"
TARBALL=""
FORZAR=0

while [ $# -gt 0 ]; do
    case "$1" in
        --tarball) TARBALL="$2"; shift 2 ;;
        --forzar)  FORZAR=1; shift ;;
        -h|--help|--ayuda) sed -n '2,26p' "$0"; exit 0 ;;
        *) echo "libstdcxx_fuentes.sh: opción desconocida: $1" >&2; exit 2 ;;
    esac
done

if [ -f "$DEST/.preparado" ] && [ "$FORZAR" = 0 ]; then
    echo "libstdcxx_fuentes.sh: ya preparado en $DEST (--forzar para rehacer)"
    exit 0
fi

for h in curl sha512sum tar xz; do
    command -v "$h" >/dev/null 2>&1 || { echo "libstdcxx_fuentes.sh: falta $h" >&2; exit 1; }
done

# El g++ que compila el SaguiOS debe ser de la misma versión (aviso, no error: otra 13.x suele valer).
if command -v g++ >/dev/null 2>&1; then
    v="$(g++ -dumpfullversion 2>/dev/null || true)"
    if [ "$v" != "$VERSAO" ]; then
        echo "libstdcxx_fuentes.sh: AVISO: el g++ del anfitrión es $v y las fuentes son de GCC $VERSAO" >&2
    fi
fi

mkdir -p "$DEST" "$CACHE"
TMP="$(mktemp -d "$DEST/tmp.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT

if [ -z "$TARBALL" ]; then
    TARBALL="$CACHE/gcc-${VERSAO}.tar.xz"
    if [ ! -f "$TARBALL" ]; then
        echo "libstdcxx_fuentes.sh: descargando $URL"
        curl -fsSL -o "$TMP/descarga.tar.xz" "$URL"
        mv "$TMP/descarga.tar.xz" "$TARBALL"
    fi
fi
echo "$SHA512  $TARBALL" | sha512sum -c --quiet - || {
    echo "libstdcxx_fuentes.sh: el SHA-512 de $TARBALL no es el esperado" >&2
    exit 1
}

G="gcc-${VERSAO}"
tar xJf "$TARBALL" -C "$TMP" \
    --exclude="$G/libstdc++-v3/testsuite" --exclude="$G/libstdc++-v3/doc" \
    "$G/libstdc++-v3" "$G/libgcc" "$G/config" "$G/config.sub" "$G/config.guess" \
    "$G/install-sh" "$G/ltmain.sh" "$G/missing" "$G/mkinstalldirs" "$G/config-ml.in" "$G/config.rpath" \
    "$G/gcc/BASE-VER" "$G/gcc/DATESTAMP" "$G/COPYING3" "$G/COPYING.RUNTIME" \
    "$G/include" "$G/libiberty/cp-demangle.c" "$G/libiberty/cp-demangle.h"
# De testsuite/ y doc/, solo las plantillas que el configure exige que existan.
tar xJf "$TARBALL" -C "$TMP" "$G/libstdc++-v3/testsuite/Makefile.in" \
    "$G/libstdc++-v3/doc/Makefile.in" "$G/libstdc++-v3/doc/xsl/customization.xsl.in"

rm -rf "$DEST/$G"
mv "$TMP/$G" "$DEST/$G"
echo "$VERSAO" > "$DEST/.preparado"
echo "libstdcxx_fuentes.sh: fuentes de la libstdc++ de GCC $VERSAO en $DEST/$G"
