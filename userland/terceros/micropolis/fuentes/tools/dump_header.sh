#!/bin/sh
# Micropolis C -- vuelca la definicion de mp_map_world_get tal y como la ve
# el compilador dentro del contenedor, con los bytes visibles.

cd /repo/micropolis-c

echo "=== grep con numeros de linea ==="
grep -n "mp_map_world_get" include/mp_sim.h

echo
echo "=== bloque completo (lineas 86-120) ==="
awk 'NR>=86 && NR<=120 { printf "%3d|%s\n", NR, $0 }' include/mp_sim.h

echo
echo "===是否存在 otro mp_sim.h en el arbol? ==="
find /repo -name 'mp_sim.h' 2>/dev/null

echo
echo "=== preprocesado: como ve el compilador el getter ==="
gcc -std=c11 -E -Iinclude -x c - <<'EOF' 2>/dev/null | grep -A12 "mp_map_world_get"
#include "mp_sim.h"
int16_t probe(const MpMap *m, int32_t x, int32_t y)
{
    return mp_map_world_get(m, x, y);
}
EOF
