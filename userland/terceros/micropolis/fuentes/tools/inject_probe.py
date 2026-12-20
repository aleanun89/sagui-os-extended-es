#!/usr/bin/env python3
"""Inserta una sonda de depuracion en `mp_map_world_get()`.

Temporal: sirve para ver que lee realmente la funcion inline.
"""

import re
import sys

path = sys.argv[1] if len(sys.argv) > 1 else "include/mp_sim.h"

with open(path, "r", encoding="utf-8") as fh:
    text = fh.read()

probe = """static inline int16_t mp_map_world_get(const MpMap *map, int32_t x, int32_t y)
{
    {
        extern int mp_debug_enabled;
        if (mp_debug_enabled) {
            fprintf(stderr,
                    "[DBG] world_get map=%p block=%d w=%d h=%d data=%p "
                    "x=%d y=%d default=%d idx=%ld\\n",
                    (const void *)map, map->block, map->w, map->h,
                    (const void *)map->data, x, y, map->default_value,
                    (long)(x * map->h + y));
        }
    }

    if (x < 0 || x >= MP_WORLD_W || y < 0 || y >= MP_WORLD_H) {"""

pattern = re.compile(
    r"static inline int16_t mp_map_world_get\(const MpMap \*map, int32_t x, "
    r"int32_t y\)\n\{\n    if \(x < 0",
    re.DOTALL,
)

new_text, n = pattern.subn(probe, text)

if n != 1:
    print("No se ha podido insertar la sonda (%d sustituciones)" % n)
    print("--- contexto ---")
    idx = text.find("mp_map_world_get(const MpMap")
    print(repr(text[idx - 60:idx + 260]))
    sys.exit(1)

with open(path, "w", encoding="utf-8", newline="\n") as fh:
    fh.write(new_text)

print("Sonda insertada en %s" % path)
