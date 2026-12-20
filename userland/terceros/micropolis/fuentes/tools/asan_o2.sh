#!/bin/sh
# Micropolis C -- localiza fallos de memoria en el port con AddressSanitizer.
#
# Compila el banco de pruebas con ASan/UBSan y lo ejecuta. Util cuando el
# port falla con un fallo de segmentacion: la traza indica el punto exacto.

cd /repo/micropolis-c

SEED="${SEED:-12345}"

echo "=== Compilando con AddressSanitizer + UndefinedBehaviorSanitizer ==="

gcc -std=c11 -g -O2 \
    -fsanitize=address,undefined -fno-omit-frame-pointer \
    -Wall -Wextra -Wno-unused-parameter \
    -Iinclude \
    -o build/mp_diff_asan \
    tests/diff_test.c \
    src/core/mp_rand.c src/core/mp_map.c src/core/mp_pos.c src/core/mp_sim.c \
    src/core/mp_hash.c src/core/mp_generate.c src/core/mp_anim.c \
    src/core/mp_scan.c

if [ $? -ne 0 ]; then
    echo "El banco de pruebas no compila con ASan."
    exit 1
fi

echo
echo "=== Ejecutando (semilla $SEED) ==="
ASAN_OPTIONS=detect_leaks=0 ./build/mp_diff_asan "$SEED"
