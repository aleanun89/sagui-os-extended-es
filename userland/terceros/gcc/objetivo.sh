#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# objetivo.sh as|ld|nm|objdump|readelf|cc ARGUMENTOS... - las herramientas del PC en 32 bits para lo del OBJETIVO
# (D647): las binutils (las 2.42, como las de dentro), para que el configure de GCC pruebe qué sabe el ensamblador
# del objetivo (i686) y el enlazador; y «cc», el gcc 13.3.0 del PC en 32 bits con las cabeceras del GCC recién hecho
# (SAGUI_GCC_INC) y la libc común, para compilar la libgcc.a de los programas de dentro. Sin __SAGUIOS__ y con
# __linux__: la libgcc se configura para el objetivo i686-pc-linux-gnu (es el ABI del SaguiOS, ver gcc.mk).
herramienta="$1"; shift
case "$herramienta" in
    as) exec as --32 "$@" ;;
    ld) exec ld -m elf_i386 "$@" ;;
    nm|objdump|readelf) exec "$herramienta" "$@" ;;
    cc) unset CPATH C_INCLUDE_PATH LIBRARY_PATH
        exec gcc -m32 -march=i686 -fno-pic -fno-pie -fno-stack-protector -nostdinc \
             -isystem "$SAGUI_GCC_INC" -isystem "$SAGUI_RAIZ/userland/libc" -isystem "$SAGUI_RAIZ/userland/libstdcxx/inc" "$@" ;;
    *) echo "objetivo.sh: herramienta desconocida: $herramienta" >&2; exit 2 ;;
esac
