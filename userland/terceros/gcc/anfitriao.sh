#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# anfitriao.sh c|c++ ARGUMENTOS... - el compilador del PC para los programas auxiliares que GCC y las binutils
# compilan y ejecutan durante su propia construcción (genattrtab, gengtype, el build/ de GCC...; D647).
# Es el gcc/g++ del anfitrión, con las cabeceras del anfitrión, que en un PC sin glibc en /usr/include (WSL con las
# de ~/.local/saguitools) solo llegan por CPATH: el Makefile lo anula para lo del SaguiOS y las deja en HOST_CPATH
# (D191). Nunca se usa para lo que corre dentro del SaguiOS (eso es cruzado.sh).
lenguaje="$1"; shift
case "$lenguaje" in
    c)   comp=gcc ;;
    c++) comp=g++ ;;
    *) echo "anfitriao.sh: el primer argumento es c o c++" >&2; exit 2 ;;
esac
if [ -n "${HOST_CPATH:-}" ]; then export CPATH="$HOST_CPATH"; else unset CPATH; fi
exec "$comp" "$@"
