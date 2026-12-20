#!/bin/sh
# Micropolis C -- verificacion completa: paridad del motor + cliente SDL2.
#
# 1. Prueba unitaria de los mapas por bloques.
# 2. Comprueba que el atlas de tiles coincide con los 1024 PNG sueltos.
# 3. Compara las huellas de estado del motor en C con la referencia C++.
# 4. Arranca el cliente SDL2 en headless y genera una captura del render.

set -e

cd /repo/micropolis-c

SEEDS="${SEEDS:-12345 777 20240101 42}"
ATLAS="../laszlo/micropolis/resources/images/tiles/micropolis_tiles.png"
STATUS=0

echo "=== Compilando el motor, la referencia C++ y las pruebas ==="
# `make clean` evita que objetos obsoletos (compilados contra otra version
# de mp_sim.h, con otro layout de las structs) se mezclen al enlazar.
make clean >/dev/null
make >/dev/null
make -f Makefile.ref ref >/dev/null
make build/mp_diff_test build/mp_test_powergrid >/dev/null

echo
echo "=== 1. Pruebas unitarias de la capa base ==="
./build/mp_test_powergrid

echo
echo "=== 2. Verificacion del atlas de tiles ==="
python3 tools/verify_tileset.py ../laszlo/micropolis/resources/images/tiles

echo
echo "=== 3. Paridad bit a bit: motor C vs referencia C++ (32 bits) ==="

for seed in $SEEDS; do
    echo
    echo "--- semilla $seed ---"

    ./build/mp_ref "$seed" > build/ref.txt
    ./build/mp_diff_test "$seed" > build/c.txt

    if diff -u build/ref.txt build/c.txt > build/diff.txt; then
        echo "    => PARIDAD OK"
    else
        echo "    => DIVERGENCIA:"
        sed 's/^/    /' build/diff.txt
        STATUS=1
    fi
done

echo
echo "=== 4. Cliente SDL2 en headless (captura del render) ==="
SDL_VIDEODRIVER=dummy ./build/micropolis-c \
    --tiles "$ATLAS" --seed 12345 --frames 3 \
    --screenshot build/micropolis-c.png || STATUS=1

if [ -f build/micropolis-c.png ]; then
    echo "Captura generada: $(ls -l build/micropolis-c.png | awk '{print $5}') bytes"
else
    echo "No se pudo generar la captura."
    STATUS=1
fi

echo
echo "=== 5. Prueba de humo del cliente (herramientas, bulldozer, guardar) ==="
(cd build && ./micropolis-c --selftest) || STATUS=1

echo
echo "=== 6. Escenario desde la linea de comandos (Detroit) ==="
SDL_VIDEODRIVER=dummy ./build/micropolis-c \
    --tiles "$ATLAS" --scenario 6 --frames 3 \
    --screenshot build/micropolis-scenario6.png || STATUS=1

if [ -f build/micropolis-scenario6.png ]; then
    echo "Captura del escenario: $(ls -l build/micropolis-scenario6.png | awk '{print $5}') bytes"
else
    echo "No se pudo generar la captura del escenario."
    STATUS=1
fi

echo
if [ "$STATUS" -eq 0 ]; then
    echo "RESULTADO: todo correcto."
else
    echo "RESULTADO: hay problemas que corregir."
fi

exit $STATUS
