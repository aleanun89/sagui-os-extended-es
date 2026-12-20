#!/bin/sh
# Localiza el primer frame en el que el port C diverge de la referencia C++.
# Uso: sh tools/trace_divergence.sh [semilla]

set -e

SEED="${1:-777}"

MP_SIM_TRACE=1 ./build/mp_ref "$SEED" > /tmp/ref_trace.txt 2>/dev/null
MP_SIM_TRACE=1 ./build/mp_diff_test "$SEED" > /tmp/c_trace.txt 2>/dev/null

FIRST=$(diff /tmp/ref_trace.txt /tmp/c_trace.txt | grep -m1 '^<' | \
        sed 's/^< trace=\([0-9]*\).*/\1/')

if [ -z "$FIRST" ]; then
    echo "sin divergencia"
    exit 0
fi

echo "primer frame divergente: $FIRST"
N=$((FIRST - 3))
[ $N -lt 1 ] && N=1

echo "--- referencia ---"
sed -n "${N},$((FIRST + 2))p" /tmp/ref_trace.txt
echo "--- port C ---"
sed -n "${N},$((FIRST + 2))p" /tmp/c_trace.txt
