#!/bin/sh
# Micropolis C -- diagnostico del harness diferencial.
#
# Ejecuta por separado la referencia C++ y el port en C para localizar
# divergencias (incluidos fallos de segmentacion) sin que `set -e` corte la
# ejecucion.

cd /repo/micropolis-c

SEED="${SEED:-12345}"

make >/dev/null 2>&1 || { echo "FALLO: el motor no compila"; exit 1; }
make -f Makefile.ref ref >/dev/null 2>&1 || {
    echo "FALLO: la referencia C++ no compila"; exit 1; }
make build/mp_diff_test >/dev/null 2>&1 || {
    echo "FALLO: el banco de pruebas no compila"; exit 1; }

echo "--- Referencia C++ (semilla $SEED) ---"
./build/mp_ref "$SEED" > build/ref.txt 2> build/ref.err
echo "exit=$?"
cat build/ref.err
sed 's/^/    /' build/ref.txt

echo
echo "--- Port en C (semilla $SEED) ---"
./build/mp_diff_test "$SEED" > build/c.txt 2> build/c.err
echo "exit=$?"
cat build/c.err
sed 's/^/    /' build/c.txt

echo
echo "--- Diferencias ---"
diff -u build/ref.txt build/c.txt && echo "IDENTICOS"
