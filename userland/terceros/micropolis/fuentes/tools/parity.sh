#!/bin/sh
# Micropolis C -- verificacion de paridad entre el port en C y la referencia C++.
#
# Compara las huellas de estado de ambos motores para varias semillas.
# Si coinciden, el modulo portado es bit-exacto con el original.

set -e

cd /repo/micropolis-c

SEEDS="${SEEDS:-12345 777 20240101 42}"
STATUS=0

echo "=== Compilando el banco de pruebas del port ==="
make build/mp_diff_test >/dev/null

echo
echo "=== Verificacion del atlas de tiles ==="
python3 tools/verify_tileset.py ../laszlo/micropolis/resources/images/tiles

echo
echo "=== Paridad bit a bit: motor C vs referencia C++ (32 bits) ==="

for seed in $SEEDS; do
    echo
    echo "--- semilla $seed ---"

    ./build/mp_ref "$seed" > build/ref.txt
    ./build/mp_diff_test "$seed" > build/c.txt

    if diff -u build/ref.txt build/c.txt > build/diff.txt; then
        sed 's/^/    /' build/c.txt
        echo "    => PARIDAD OK"
    else
        echo "    => DIVERGENCIA:"
        sed 's/^/    /' build/diff.txt
        STATUS=1
    fi
done

echo
if [ "$STATUS" -eq 0 ]; then
    echo "RESULTADO: todos los modulos portados coinciden bit a bit con el original."
else
    echo "RESULTADO: hay divergencias que corregir."
fi

exit $STATUS
