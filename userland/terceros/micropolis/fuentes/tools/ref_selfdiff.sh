#!/bin/sh
# Compara DOS ejecuciones de la referencia y muestra el primer frame en el que
# difieren, indicando QUE MAPA es el que cambia (diagnostico del estado no
# inicializado del upstream).
# Uso: sh tools/ref_selfdiff.sh [semilla]

set -e

SEED="${1:-777}"

MP_SIM_TRACE=1 ./build/mp_ref "$SEED" > /tmp/rr1.txt 2>/dev/null
MP_SIM_TRACE=1 ./build/mp_ref "$SEED" > /tmp/rr2.txt 2>/dev/null

if diff -q /tmp/rr1.txt /tmp/rr2.txt > /dev/null; then
    echo "coinciden"
    exit 0
fi

echo "primera linea que difiere:"
diff /tmp/rr1.txt /tmp/rr2.txt | head -4

LINE=$(diff /tmp/rr1.txt /tmp/rr2.txt | grep -m1 '^< ' | \
       cut -c3- | cut -d' ' -f1 | cut -d= -f2)

echo "frame: $LINE"
N=$((LINE - 1))
[ $N -lt 1 ] && N=1

echo "--- ejecucion 1 ---"
sed -n "${N}p;$((N + 1))p" /tmp/rr1.txt
echo "--- ejecucion 2 ---"
sed -n "${N}p;$((N + 1))p" /tmp/rr2.txt
