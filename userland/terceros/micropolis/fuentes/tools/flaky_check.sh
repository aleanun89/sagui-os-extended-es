#!/bin/sh
# Repite la comparacion N veces para detectar comportamiento no determinista.
# Uso: sh tools/flaky_check.sh [semilla] [repeticiones]

set -e

SEED="${1:-777}"
REPS="${2:-20}"

FAILS=0
i=1
while [ "$i" -le "$REPS" ]; do
    ./build/mp_ref "$SEED" > /tmp/fr.txt 2>/dev/null
    ./build/mp_diff_test "$SEED" > /tmp/fc.txt 2>/dev/null
    if ! diff -q /tmp/fr.txt /tmp/fc.txt > /dev/null; then
        echo "iteracion $i: DIVERGENCIA"
        diff /tmp/fr.txt /tmp/fc.txt | head -6
        FAILS=$((FAILS + 1))
    fi
    i=$((i + 1))
done

echo "$REPS iteraciones, $FAILS divergencias"
