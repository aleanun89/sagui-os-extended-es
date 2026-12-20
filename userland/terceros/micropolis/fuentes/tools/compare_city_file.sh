#!/bin/sh
# Compara byte a byte el fichero de ciudad guardado por la referencia C++ y
# el guardado por el port C.
#
# Uso: sh tools/compare_city_file.sh [semilla]

set -e

SEED="${1:-12345}"

make clean >/dev/null
make >/dev/null
make -f Makefile.ref ref >/dev/null
make build/mp_diff_test >/dev/null

./build/mp_ref "$SEED" > /dev/null
cp /tmp/mp_test_city /tmp/city_ref.bin

./build/mp_diff_test "$SEED" > /dev/null
cp /tmp/mp_test_city /tmp/city_c.bin

echo "--- diferencias byte a byte (posicion octal, ref, port) ---"
cmp -l /tmp/city_ref.bin /tmp/city_c.bin | head -40 || true

echo "--- numero total de bytes distintos ---"
cmp -l /tmp/city_ref.bin /tmp/city_c.bin | wc -l
