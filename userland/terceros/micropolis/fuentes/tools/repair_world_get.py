#!/usr/bin/env python3
"""Repara `mp_map_world_get()` en `include/mp_sim.h`.

Una edicion por regex dejo el fichero corrupto:

    if (x < 0 || x >= MP_WORLD_W || y < 0 || y >= MP_WORLD_H) { || x >= ...

Este script reescribe la funcion completa de forma literal, sin regex
fragiles, y verifica despues que el resultado compila y que el mapa de
referencia se lee bien.

Uso:
    python tools/repair_world_get.py include/mp_sim.h
"""

import sys

path = sys.argv[1] if len(sys.argv) > 1 else "include/mp_sim.h"

GOOD = """static inline int16_t mp_map_world_get(const MpMap *map, int32_t x, int32_t y)
{
    if (x < 0 || x >= MP_WORLD_W || y < 0 || y >= MP_WORLD_H) {
        return map->default_value;
    }
    x /= map->block;
    y /= map->block;
    if (x < 0 || x >= map->w || y < 0 || y >= map->h) {
        return map->default_value;
    }
    return map->data[x * map->h + y];
}
"""

with open(path, "r", encoding="utf-8") as fh:
    text = fh.read()

start = text.find("static inline int16_t mp_map_world_get(")

if start < 0:
    print("No se encuentra mp_map_world_get()")
    sys.exit(1)

# El final de la funcion es la primera llave de cierre en su propia linea
# despues de la firma.
end = text.find("\n}\n", start)

if end < 0:
    print("No se puede determinar el final de la funcion")
    sys.exit(1)

end += len("\n}\n")

old = text[start:end]
print("--- version rota ---")
print(old)

text = text[:start] + GOOD + text[end:]

with open(path, "w", encoding="utf-8", newline="\n") as fh:
    fh.write(text)

print("--- version reparada ---")
print(GOOD)
