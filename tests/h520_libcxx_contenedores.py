#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H520 - los contenedores del C++ propio (D520, mejora 146, tanda 1).

<unordered_map>, <unordered_set> (y multi), <deque>, <queue> (queue y priority_queue), <array>,
<bitset> y <forward_list> de userland/libcxx/include, con tests/cxx_contenedores.cpp.
Partes (por defecto las dos; o las que se pidan: h520_libcxx_contenedores.py unidad sistema):
  unidad    en el PC: el programa de prueba compilado con las cabeceras propias (-nostdinc++) a -O0, -O2 y
            -Os y con AddressSanitizer + UBSan (sin accesos fuera de límites ni fugas); cada contenedor se
            compara con un modelo (inserción y borrado masivos, iteración, casos límite, hash malo,
            excepciones, tipos con destructor).
  sistema   el mismo fuente compilado por el Makefile para el SaguiOS (/apps/testes/cxx_contenedores) y
            ejecutado dentro del sistema (QEMU): sale «todo bien» y sin faltas de página.
Sin compilador de C++ se salta (como h228).
"""
import os
import subprocess
import sys
import tempfile

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
from qemu import Maquina, verificar, imagem_de_teste, SAIDA, BUILD  # noqa: E402
import h228_openjazz as h228  # noqa: E402

KVM = os.environ.get("SAGUI_KVM") == "1"
LIBSTDCXX = "/usr/lib/x86_64-linux-gnu/libstdc++.so.6"


def unidad():
    if not (h228.compilador_cxx() and os.path.exists(LIBSTDCXX)):
        print("AVISO: sin compilador de C++ (tools/entorno-local.sh): se salta la parte «unidad»")
        return
    env = dict(os.environ)   # con el CPATH del env.sh: la libc del PC (como h230)
    d = tempfile.mkdtemp(prefix="h520-", dir=SAIDA if os.path.isdir(SAIDA) else None)
    for rotulo, opc in (("-O0", ["-O0"]), ("-O2", ["-O2"]), ("-Os", ["-Os"]),
                        ("-O1 con ASan+UBSan", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined"])):
        exe = os.path.join(d, "cxx_contenedores")
        r = subprocess.run(["g++", "-Wall", "-Wextra", "-std=gnu++17", "-nostdinc++", "-I", "userland/libcxx/include", *opc,
                            "-o", exe, "tests/cxx_contenedores.cpp", LIBSTDCXX, "-lm"],
                           capture_output=True, text=True, env=env, cwd=RAIZ)
        if r.returncode != 0 or r.stderr.strip():
            print(r.stderr[-2500:])
        verificar(r.returncode == 0, f"[{rotulo}] compila en el PC")
        verificar(not r.stderr.strip(), f"[{rotulo}] sin avisos del compilador")
        r = subprocess.run([exe], capture_output=True, text=True, timeout=300)
        print("    [%s] %s" % (rotulo, (r.stdout.strip().split("\n") or [""])[-1]))
        verificar(r.returncode == 0 and "todo bien" in r.stdout and not r.stderr.strip(), f"[{rotulo}] todo bien")


def sistema():
    prog = os.path.join(BUILD, "userland", "testes-cxx", "cxx_contenedores")
    if not os.path.exists(prog):
        print("AVISO: sin %s (no hay compilador de C++ al hacer make): se salta la parte «sistema»" % prog)
        return
    with Maquina("h520", "ide", imagem=imagem_de_teste("/apps/testes/cxx_contenedores")) as m:
        m.esperar_serial("todo bien", 300 if KVM else 900)
        s = m.serial().replace("\r", "")
    for l in s.split("\n"):
        if "comprobaciones" in l or "FALLO" in l or "EXCECAO" in l:
            print("    %s" % l.strip())
    verificar("todo bien" in s and "FALLO" not in s, "dentro del SaguiOS: todo bien")
    verificar("EXCECAO" not in s and "terminate" not in s, "sin excepciones del kernel ni std::terminate")


if __name__ == "__main__":
    partes = sys.argv[1:] or ["unidad", "sistema"]
    for p in partes:
        {"unidad": unidad, "sistema": sistema}[p]()
    print("H520: OK")
