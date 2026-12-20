#!/bin/sh
# Localiza la primera FILA (y columna) en la que divergen el PRNG del port C y
# el de la referencia C++ durante el barrido del mapa.
#
# Antes comprueba la autocomprobacion de las sondas: las lineas "COL" (barrido
# replicado fila a fila) deben coincidir con las "COL2" (mapScan original).
#
# Uso: sh tools/scen_cols_diff.sh [escenario]

SCEN="${1:-6}"

make clean >/dev/null
make build/mp_scen_cols_c >/dev/null
make -f Makefile.ref build/mp_scen_cols >/dev/null

./build/mp_scen_cols "$SCEN" > /tmp/cols_ref.txt
./build/mp_scen_cols_c "$SCEN" > /tmp/cols_c.txt

echo "--- autocomprobacion (COL vs COL2) ---"
for f in /tmp/cols_ref.txt /tmp/cols_c.txt; do
    grep '^COL ' "$f" | sed 's/^COL /COL /' > /tmp/ac1.txt
    grep '^COL2 ' "$f" | sed 's/^COL2 /COL /' > /tmp/ac2.txt
    if cmp -s /tmp/ac1.txt /tmp/ac2.txt; then
        echo "OK   $f: el barrido replicado coincide con mapScan()"
    else
        echo "FALLO $f: el barrido replicado NO coincide con mapScan()"
        diff /tmp/ac1.txt /tmp/ac2.txt | head -6
    fi
done

echo ""
echo "--- primera divergencia (escenario $SCEN) ---"
diff /tmp/cols_ref.txt /tmp/cols_c.txt | head -6

echo ""
echo "--- numero de lineas divergentes ---"
diff /tmp/cols_ref.txt /tmp/cols_c.txt | grep -c '^<'
