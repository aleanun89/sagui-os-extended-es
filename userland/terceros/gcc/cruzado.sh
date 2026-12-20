#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# cruzado.sh c|c++ ARGUMENTOS... - el compilador cruzado «PC -> SaguiOS» con el que se construyen las binutils,
# GCC, patch y pkgconf que corren DENTRO del SaguiOS (D647).
#
# Es el gcc/g++ del anfitrión en 32 bits (D001), como userland/libstdcxx/compilador.sh (D671): sin las cabeceras
# del anfitrión, con la libc común (con su C99 entero, SAGUI_LIBC_COMPLETA) y, en C++, la libstdc++ de la D671.
# La diferencia: el enlace deja un ejecutable de verdad del SaguiOS (programa_cxx.ld, a 0x80000000, estático),
# porque aquí el configure sabe que es cruzado y no lo ejecuta. Si falta una función, el enlace falla y el
# configure la da por ausente.
#
# Las -l de las bibliotecas del sistema (-lc, -lm, -lpthread, -ldl, -lrt) se quitan: todo eso está en los objetos
# de $SAGUI_ENLACE. Las demás -l y las -L (las bibliotecas propias de GCC: -lgmp, -lmpfr...) se respetan.
#
# Variables (las pone userland/terceros/gcc/gcc.mk):
#   SAGUI_RAIZ    la raíz del repositorio (absoluta)
#   SAGUI_ENVOLT  las cabeceras de la libc con «extern "C"» (tools/cxx_envoltorios.py)
#   SAGUI_STDCXX  la carpeta obra/ de la libstdc++ (D671), con include/ y src/.libs/libstdc++.a
#   SAGUI_ENLACE  fichero con los objetos que se enlazan (libc, libm, libsagui...), uno por línea
set -u
lenguaje="$1"; shift
case "$lenguaje" in
    c)   comp=gcc ;;
    c++) comp=g++ ;;
    *) echo "cruzado.sh: el primer argumento es c o c++" >&2; exit 2 ;;
esac
unset CPATH C_INCLUDE_PATH CPLUS_INCLUDE_PATH LIBRARY_PATH
R="$SAGUI_RAIZ"
GCCINC="$(gcc -print-file-name=include)"

comunes=(-m32 -march=i686 -fno-pic -fno-pie -fno-stack-protector -mfpmath=387 -fexcess-precision=standard
         -ffunction-sections -fdata-sections
         -include "$SAGUI_RAIZ/userland/terceros/gcc/plataforma/sagui_gcc.h"
         -nostdinc -U__linux__ -U__linux -Ulinux -U__gnu_linux__ -U__unix__ -U__unix -Uunix -D__SAGUIOS__ -DSAGUI_LIBC_COMPLETA)
if [ "$comp" = g++ ]; then
    S="$SAGUI_STDCXX"
    cabeceras=(-nostdinc++ -isystem "$S/include/i686-pc-elf" -isystem "$S/include"
               -isystem "$R/userland/terceros/libstdcxx/fuentes/gcc-13.3.0/libstdc++-v3/libsupc++"
               -isystem "$R/userland/terceros/gcc/plataforma/antes" -isystem "$SAGUI_ENVOLT" -isystem "$R/userland/libc" -isystem "$R/userland/libstdcxx/inc" -isystem "$GCCINC"
               -idirafter "$R/userland/inc" -idirafter "$R/kernel/inc" -idirafter "$R/userland/terceros/gcc/plataforma/include")
else
    comunes+=(-fno-asynchronous-unwind-tables)
    cabeceras=(-isystem "$R/userland/terceros/gcc/plataforma/antes" -isystem "$R/userland/libc" -isystem "$R/userland/libstdcxx/inc" -isystem "$GCCINC"
               -idirafter "$R/userland/inc" -idirafter "$R/kernel/inc" -idirafter "$R/userland/terceros/gcc/plataforma/include")
fi

for a in "$@"; do
    case "$a" in
        -v|--version|-dumpversion|-dumpfullversion|-dumpmachine|-print-*) exec "$comp" -m32 "$@" ;;
    esac
done

enlaza=1
argumentos=()
for a in "$@"; do
    case "$a" in
        -c|-S|-E|-M|-MM) enlaza=0 ;;
    esac
done
for a in "$@"; do
    case "$a" in
        -lc|-lm|-lpthread|-ldl|-lrt|-pthread|-static|-static-libgcc|-static-libstdc++|-rdynamic|-shared|-pie|-fPIC|-fpic|-fPIE|-fpie)
            continue ;;
    esac
    argumentos+=("$a")
done

if [ "$enlaza" = 0 ]; then
    exec "$comp" "${comunes[@]}" "${cabeceras[@]}" "${argumentos[@]}"
fi

# El enlace: programa_cxx.ld (con .eh_frame: la libstdc++ y GCC pueden lanzar excepciones) y, detrás de lo del
# programa, la libstdc++ (en C también: --gc-sections deja solo lo que se usa, y así un programa en C que enlace una
# biblioteca de C++ no falla), nuestro desenrollador, lo del sistema y la libc.
# --allow-multiple-definition: en la libc común un .o lleva muchas funciones (posix.o: getopt, stat, fork...), y
# la libiberty de GCC trae su getopt; al sacar posix.o por stat, getopt saldría dos veces. Gana la primera
# definición, la del programa y sus bibliotecas (como con una libc de una función por objeto).
# El ejecutable sale SIN permiso de ejecución: es del SaguiOS y en el PC no debe correr. Algunos configure (el
# «japanese locale» de gnulib, en patch) ejecutan ./conftest aunque sean cruzados, y un programa del SaguiOS
# lanzado en Linux se queda dando vueltas. Sin el permiso, falla al momento («Permission denied») y el configure
# lo da por no disponible. gcc.mk se lo vuelve a dar al copiarlo a /apps.
mapfile -t objetos < "$SAGUI_ENLACE"
salida=a.out
anterior=""
for a in "${argumentos[@]}"; do
    [ "$anterior" = "-o" ] && salida="$a"
    anterior="$a"
done
"$comp" "${comunes[@]}" "${cabeceras[@]}" -nostdlib -nostartfiles -static \
    -Wl,-m,elf_i386 -Wl,-T,"$R/userland/programa_cxx.ld" -Wl,--gc-sections -Wl,-z,max-page-size=4096 \
    -Wl,-z,noexecstack -Wl,--no-warn-rwx-segments -Wl,--allow-multiple-definition "${argumentos[@]}" -Wl,--start-group "${objetos[@]}" -Wl,--end-group || exit 1
[ -f "$salida" ] && chmod a-x "$salida"
exit 0
