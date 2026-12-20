#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""gerar.py FUENTES DESTINO - lo que el CMake de Luanti genera al configurar (D675): cmake_config.h, cmake_config_githash.h y
builtin_files.cpp (la suma SHA-256 de cada .lua de builtin/, que el motor comprueba antes de ejecutarlo)."""
import hashlib
import os
import re
import sys

fuentes, destino = sys.argv[1:3]
cm = open(os.path.join(fuentes, "CMakeLists.txt"), encoding="utf-8").read()
v = [re.search(r"set\(VERSION_%s (\d+)\)" % n, cm).group(1) for n in ("MAJOR", "MINOR", "PATCH")]
VAL = {"PROJECT_NAME": "luanti", "PROJECT_NAME_CAPITALIZED": "Luanti", "VERSION_MAJOR": v[0], "VERSION_MINOR": v[1],
       "VERSION_PATCH": v[2], "VERSION_EXTRA": "", "VERSION_STRING": ".".join(v), "SHAREDIR": "/apps/luanti",
       "LOCALEDIR": "", "CMAKE_BUILD_TYPE": "Release", "ICONDIR": ""}
SIM = {"HAVE_ENDIAN_H", "USE_SOUND", "USE_GETTEXT"}   # lo demás (#cmakedefine01), a 0; sonido y traducciones con sagui/ (D675)

t = open(os.path.join(fuentes, "src", "cmake_config.h.in"), encoding="utf-8").read()
t = re.sub(r"@(\w+)@", lambda m: VAL[m.group(1)], t)
t = re.sub(r"#cmakedefine01 (\w+)", lambda m: "#define %s %d" % (m.group(1), m.group(1) in SIM), t)
open(os.path.join(destino, "cmake_config_githash.h"), "w").write('#pragma once\n#define VERSION_GITHASH "%s"\n' % VAL["VERSION_STRING"])

base = os.path.join(fuentes, "builtin")
linhas = []
for pasta, _, arqs in sorted(os.walk(base)):
    for a in sorted(arqs):
        if a.endswith(".lua"):
            c = os.path.join(pasta, a)
            linhas.append('{"%s"sv, "%s"sv}' % (os.path.relpath(c, base), hashlib.sha256(open(c, "rb").read()).hexdigest()))
b = open(os.path.join(fuentes, "src", "builtin_files.cpp.in"), encoding="utf-8").read()
open(os.path.join(destino, "builtin_files.cpp"), "w").write(b.replace("@BUILTIN_SHA256S_INITIALIZER_LIST@", ",\n".join(linhas)))
open(os.path.join(destino, "cmake_config.h"), "w").write(t)   # el último: es el que mira el .mk
