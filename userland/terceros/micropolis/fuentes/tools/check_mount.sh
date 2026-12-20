#!/bin/sh
# Micropolis C -- compara el contenido de los ficheros entre el host y el
# contenedor. Sirve para detectar incoherencias del bind mount de Docker
# Desktop en Windows (el contenedor puede ver una version antigua).

cd /repo/micropolis-c

echo "===Dentro del contenedor ==="
for f in src/core/mp_hash.c include/mp_sim.h src/core/mp_map.c src/core/mp_zone.c; do
    if [ -f "$f" ]; then
        printf '%s  %s  %s lineas\n' "$(md5sum "$f" | cut -d' ' -f1)" "$f" "$(wc -l < "$f")"
    else
        echo "AUSENTE: $f"
    fi
done

echo
echo "=== ultimas lineas de mp_hash.c ==="
tail -5 src/core/mp_hash.c

echo
echo "=== donde esta mp_state_hash en mp_sim.h ==="
grep -n "mp_state_hash" include/mp_sim.h
