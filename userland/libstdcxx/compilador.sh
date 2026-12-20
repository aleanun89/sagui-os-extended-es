#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# compilador.sh c|c++ ARGUMENTOS... - el compilador «del SaguiOS» que ve el configure de la libstdc++ (D671).
#
# Es el gcc/g++ del anfitrión en 32 bits (D001) con las cabeceras de la libc común y sin las del anfitrión.
# Al compilar (-c, -S, -E) solo añade las opciones. Al ENLAZAR hace el enlace de verdad contra la libc
# común, la libm y la libsagui (la lista la deja el Makefile en $SAGUI_ENLACE): si falta una función, el
# enlace falla y el configure la da por ausente, que es justo lo que tiene que saber. Si el enlace sale
# bien, el ejecutable no puede correr en el PC (es del SaguiOS), así que la salida se sustituye por una
# copia de /bin/true: el configure nos cree «nativos» (build = host, sin las tablas a mano de los
# cruzados) y sus pocas pruebas que ejecutan algo (TLS, CET) se apagan con --disable-tls y --disable-cet.
#
# Variables (las pone userland/libstdcxx/libstdcxx.mk):
#   SAGUI_RAIZ    la raíz del repositorio (absoluta)
#   SAGUI_ENVOLT  las cabeceras de la libc con «extern "C"» (tools/cxx_envoltorios.py)
#   SAGUI_ENLACE  fichero con los objetos que se enlazan (libc, libm, libsagui), uno por línea
set -u
lenguaje="$1"; shift
case "$lenguaje" in
    c)   comp=gcc ;;
    c++) comp=g++ ;;
    *) echo "compilador.sh: el primer argumento es c o c++" >&2; exit 2 ;;
esac
R="$SAGUI_RAIZ"
GCCINC="$(gcc -print-file-name=include)"

# Lo de la libc va con -isystem: detrás de los -I que pone la libstdc++ (sus <cstdlib> hacen
# #include_next <stdlib.h> y tienen que encontrar la nuestra después de las suyas).
comunes=(-m32 -march=i686 -fno-pic -fno-pie -fno-stack-protector -mfpmath=387 -fexcess-precision=standard
         -nostdinc -U__linux__ -U__linux -Ulinux -U__gnu_linux__ -U__unix__ -U__unix -Uunix -D__SAGUIOS__ -DSAGUI_LIBC_COMPLETA)
if [ "$comp" = g++ ]; then
    cabeceras=(-isystem "$SAGUI_ENVOLT" -isystem "$R/userland/libc" -isystem "$R/userland/libstdcxx/inc" -isystem "$GCCINC"
               -idirafter "$R/userland/inc" -idirafter "$R/kernel/inc")
else
    cabeceras=(-isystem "$R/userland/libc" -isystem "$R/userland/libstdcxx/inc" -isystem "$GCCINC"
               -idirafter "$R/userland/inc" -idirafter "$R/kernel/inc")
fi

# Preguntas al compilador (-v, -print-*, --version): tal cual.
for a in "$@"; do
    case "$a" in
        -v|--version|-dumpversion|-dumpfullversion|-dumpmachine|-print-*) exec "$comp" -m32 "$@" ;;
    esac
done

enlaza=1
salida=a.out
argumentos=()
siguiente_salida=0
for a in "$@"; do
    if [ "$siguiente_salida" = 1 ]; then salida="$a"; siguiente_salida=0; argumentos+=("$a"); continue; fi
    case "$a" in
        -c|-S|-E|-M|-MM) enlaza=0 ;;
        -o) siguiente_salida=1 ;;
    esac
    case "$a" in
        -l*|-pthread|-static|-shared|-rdynamic) [ "$enlaza" = 1 ] && continue ;;
    esac
    argumentos+=("$a")
done

if [ "$enlaza" = 0 ]; then
    exec "$comp" "${comunes[@]}" "${cabeceras[@]}" "${argumentos[@]}"
fi

# Enlace de prueba (solo lo usa el configure). Se quitan las -l: lo que hay es lo de $SAGUI_ENLACE.
mapfile -t objetos < "$SAGUI_ENLACE"
"$comp" "${comunes[@]}" "${cabeceras[@]}" -nostdlib -nostartfiles -static \
    -Wl,-m,elf_i386 -Wl,-T,"$R/userland/programa_cxx.ld" -Wl,--gc-sections -Wl,-z,max-page-size=4096 \
    -Wl,--no-warn-rwx-segments "${argumentos[@]}" "${objetos[@]}" || exit 1
cp /bin/true "$salida"
