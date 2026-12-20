#!/bin/sh
# Compara la seccion 13 del harness (guardar/cargar ciudad + escenarios)
# entre la referencia C++ y el port C.
#
# Uso: sh tools/check_fileio.sh [semilla]

set -e

SEED="${1:-12345}"

make clean >/dev/null
make >/dev/null
make -f Makefile.ref ref >/dev/null
make build/mp_diff_test >/dev/null

./build/mp_ref "$SEED" > /tmp/ref.txt
./build/mp_diff_test "$SEED" > /tmp/c.txt

if diff -u /tmp/ref.txt /tmp/c.txt > /tmp/diff.txt; then
    echo "PARIDAD_OK (semilla $SEED)"
else
    echo "DIVERGENCIA (semilla $SEED):"
    head -60 /tmp/diff.txt
    exit 1
fi

# Volcado de la seccion 13 para inspeccion manual.
echo "--- seccion 13 (referencia) ---"
sed -n '/^save_hash=/,$p' /tmp/ref.txt
