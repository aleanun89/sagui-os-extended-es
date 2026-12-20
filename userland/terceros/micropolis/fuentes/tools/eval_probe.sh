#!/bin/sh
# Micropolis C -- sonda de caracterizacion de evaluate.cpp contra el original.
#
# Compila la sonda con la referencia C++ (-m32) y la ejecuta.
set -e

cd /repo/micropolis-c

REF=../MicropolisCore/src/MicropolisEngine/src

mkdir -p build

echo "=== Compilando la sonda ==="
g++ -m32 -std=c++11 -O2 -w -fpermissive -msse2 -mfpmath=sse \
    -I"$REF" -o build/eval_probe tests/eval_probe.cpp "$REF"/*.cpp

echo
echo "=== Ejecutando la sonda (semilla 12345) ==="
./build/eval_probe 12345

echo
echo "=== Repeticion para comprobar el determinismo ==="
./build/eval_probe 12345 | sed -n '/^\[A\]/,/problem_order/p' > build/probe_a1.txt
./build/eval_probe 12345 | sed -n '/^\[A\]/,/problem_order/p' > build/probe_a2.txt
if diff -q build/probe_a1.txt build/probe_a2.txt >/dev/null; then
    echo "DETERMINISTA: dos ejecuciones dan el mismo resultado"
else
    echo "NO DETERMINISTA: el resultado cambia entre ejecuciones"
    diff -u build/probe_a1.txt build/probe_a2.txt || true
fi
