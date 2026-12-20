#!/bin/sh
# Comprueba si un binario produce la MISMA salida en N ejecuciones.
# Uso: sh tools/determinism.sh <binario> [semilla] [repeticiones]

BIN="$1"
SEED="${2:-777}"
REPS="${3:-25}"

./build/"$BIN" "$SEED" > /tmp/det_first.txt 2>/dev/null

FAILS=0
i=1
while [ "$i" -le "$REPS" ]; do
    ./build/"$BIN" "$SEED" > /tmp/det_cur.txt 2>/dev/null
    if ! diff -q /tmp/det_first.txt /tmp/det_cur.txt > /dev/null; then
        echo "iteracion $i: salida distinta"
        FAILS=$((FAILS + 1))
    fi
    i=$((i + 1))
done

echo "$BIN: $REPS ejecuciones, $FAILS salidas distintas"
