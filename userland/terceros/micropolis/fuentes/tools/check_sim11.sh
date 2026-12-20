#!/bin/sh
# Compara la seccion 11 (ciclo completo de simulacion) con la referencia C++.
# Uso: sh tools/check_sim11.sh [semilla ...]

set -e

SEEDS="$*"
if [ -z "$SEEDS" ]; then
    SEEDS="12345 777 20240101 42"
fi

for seed in $SEEDS; do
    ./build/mp_ref "$seed" > /tmp/ref.txt 2>/dev/null
    ./build/mp_diff_test "$seed" > /tmp/c.txt 2>/dev/null

    if diff -u /tmp/ref.txt /tmp/c.txt > /tmp/diff.txt; then
        echo "semilla $seed: PARIDAD OK"
    else
        echo "semilla $seed: DIVERGENCIA"
        head -40 /tmp/diff.txt
    fi
done

echo "--- valores de la seccion 11 (semilla 12345) ---"
grep '^sim11_' /tmp/c.txt
