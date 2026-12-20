#!/bin/sh
# Comprueba si la seccion 13 (escenarios) es DETERMINISTA en la referencia C++.
#
# Uso: sh tools/check_determinism13.sh [iteraciones]

set -e

ITER="${1:-5}"

make clean >/dev/null
make >/dev/null
make -f Makefile.ref ref >/dev/null
make build/mp_diff_test >/dev/null

i=1
while [ "$i" -le "$ITER" ]; do
    ./build/mp_ref 12345 | grep "^scen_" | md5sum > "/tmp/det13_ref_$i.txt"
    ./build/mp_diff_test 12345 | grep "^scen_" | md5sum > "/tmp/det13_c_$i.txt"
    i=$((i + 1))
done

echo "--- huellas de la seccion 13 del escenario (referencia) ---"
md5sum /tmp/det13_ref_*.txt | awk '{print $1}' | sort | uniq -c

echo "--- huellas de la seccion 13 del escenario (port C) ---"
md5sum /tmp/det13_c_*.txt | awk '{print $1}' | sort | uniq -c
