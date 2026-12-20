#!/usr/bin/env python3
"""Quita la sonda de depuracion de `mp_map_world_get()`.

La sonda se insertó con tools/inject_probe.py para diagnosticar un problema
de layout de struct; una vezLocalized, se retira.
"""

import re
import sys

path = sys.argv[1] if len(sys.argv) > 1 else "include/mp_sim.h"

with open(path, "r", encoding="utf-8") as fh:
    text = fh.read()

pattern = re.compile(
    r"    \{\n"
    r"        extern int mp_debug_enabled;\n"
    r"        if \(mp_debug_enabled\) \{\n"
    r"            fprintf\(stderr,\n"
    r".*?\n"
    r".*?\n"
    r".*?\n"
    r"        \}\n"
    r"    \}\n\n",
    re.DOTALL,
)

new_text, n = pattern.subn("", text)

if n != 1:
    print("No se ha encontrado la sonda (%d)" % n)
    sys.exit(1)

with open(path, "w", encoding="utf-8", newline="\n") as fh:
    fh.write(new_text)

print("Sonda retirada de %s" % path)
