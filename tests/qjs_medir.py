#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Mide el QuickJS dentro de QEMU (D684): corre tests/js/medir_qjs.js con /apps/bin/qjs varias veces y da la
mejor marca de cada prueba (ms) y el tamaño del binario qjs. No es una prueba (no falla): es la herramienta
con la que se comparó -Os con -O2. Con SAGUI_KVM=1 en la máquina de verdad."""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, criar_pendrive, pendrive_qemu, imagem_console  # noqa: E402

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    js = open(os.path.join(RAIZ, "tests", "js", "medir_qjs.js"), "rb").read()
    pen = criar_pendrive("qjsmed-pen", rotulo="JS", arquivos={"m.js": js})
    extras = ["-device", "usb-ehci,id=ehci"] + pendrive_qemu(pen)
    mejor = {}
    sumas = {}
    with Maquina("qjsmed", "ide", imagem=imagem_console(apps=True), extras=extras) as m:
        m.esperar_serial("sagui:/$", 120)
        import time
        time.sleep(1)
        m.comando("montar usb0")
        for _ in range(int(os.environ.get("SAGUI_BENCH_N", "3"))):
            out = m.comando("qjs /usb/m.js", tempo=300)
            for n, ms, suma in re.findall(r"T (\S+) (\d+) (\S+)", out):
                mejor[n] = min(mejor.get(n, 1 << 30), int(ms))
                sumas[n] = suma
    for n in mejor:
        print("QJS %-10s %6d ms  (suma %s)" % (n, mejor[n], sumas[n]))
    print("QJS total      %6d ms" % sum(mejor.values()))
    for f in ("build/userland/bin/qjs", "build/userland/bin/cipo"):
        p = os.path.join(RAIZ, f)
        if os.path.exists(p):
            print("TAM %s %d bytes" % (f, os.path.getsize(p)))


if __name__ == "__main__":
    main()
