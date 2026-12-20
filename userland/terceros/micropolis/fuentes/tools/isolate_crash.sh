#!/bin/sh
# Micropolis C -- aisla la causa del fallo de segmentacion.
#
# Compila el banco de pruebas de tres formas y las ejecuta:
#   1. fuentes directas, -O2, sin sanitizadores
#   2. a traves de la libreria estatica, -O2, sin sanitizadores
#   3. fuentes directas, -O2, con AddressSanitizer
#
# Asi se distingue si el problema esta en el codigo, en el enlazado o en la
# combinacion concreta de flags.

cd /repo/micropolis-c

CORE="src/core/mp_rand.c src/core/mp_map.c src/core/mp_pos.c src/core/mp_sim.c \
src/core/mp_hash.c src/core/mp_generate.c src/core/mp_anim.c src/core/mp_scan.c"

COMMON="-std=c11 -g -O2 -Wall -Wextra -Wno-unused-parameter -Iinclude"

echo "=== 1. Fuentes directas, -O2 ==="
gcc $COMMON -o build/t_direct tests/diff_test.c $CORE && ./build/t_direct 12345 > /dev/null 2>&1
echo "exit=$?"

echo
echo "=== 2. A traves de la libreria estatica, -O2 ==="
make clean >/dev/null 2>&1
make >/dev/null 2>&1
gcc $COMMON -o build/t_lib tests/diff_test.c build/libmicropolis.a && ./build/t_lib 12345 > /dev/null 2>&1
echo "exit=$?"

echo
echo "=== 3. Fuentes directas, -O2 + ASan ==="
gcc $COMMON -fsanitize=address,undefined -o build/t_asan tests/diff_test.c $CORE && ./build/t_asan 12345 > /dev/null 2>&1
echo "exit=$?"

echo
echo "=== 4. Fuentes directas, -O0 ==="
gcc -std=c11 -g -O0 -Wall -Wextra -Wno-unused-parameter -Iinclude -o build/t_o0 tests/diff_test.c $CORE && ./build/t_o0 12345 > /dev/null 2>&1
echo "exit=$?"
