#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H657 - la carga «criba» del benchmark escala con varios núcleos (D657).

En el HP EliteBook 745 G3 (A8-8600B: dos módulos con 1 MB de L2 compartida por cada dos núcleos)
la criba de 1 MB de una vez daba 292 puntos con un núcleo y 83 con los cuatro (0,28x): dos
trabajadores por módulo no cabían en la L2 y cada marca iba a la RAM. Desde la D657 criba por
segmentos de 16 KB (en la L1), con el mismo resultado.

Criterio:
  - sin máquina: el benchmark criba por segmentos (CRIBA_SEG) y la ventana de Rendimiento pinta las
    barras con colores fijos (RD_COR_UM / RD_COR_TODOS), no con los del tema, que la leyenda
    «azul / verde» nombra;
  - con KVM, --smp y cuatro CPU: las ocho cargas dan su suma de comprobación (estado=1, errores=0)
    con un núcleo, con procesos y con hilos, y la criba escala >= 1,5x con procesos y con hilos
    (en el PC da ~3,5x; el umbral es prudente por el ruido del anfitrión).
Sin KVM se hace solo la parte sin máquina (con TCG el trabajo fijo tarda minutos).
"""
import io
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste  # noqa: E402

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CARGAS = ["hash", "criba", "mandel", "ncuerpos", "copia", "aleat", "sha256", "llamadas"]


def fuentes():
    b = io.open(os.path.join(RAIZ, "userland/programas/benchmark.c"), encoding="utf-8").read()
    verificar("#define CRIBA_SEG" in b and "lo += CRIBA_SEG" in b, "benchmark: la criba va por segmentos (D657)")
    i = io.open(os.path.join(RAIZ, "userland/programas/infopc.c"), encoding="utf-8").read()
    barras = re.findall(r"rd_barra\([^;]*;", i)
    verificar(len(barras) >= 2 and all("COR_SELECAO" not in x and "COR_DESTAQUE" not in x for x in barras),
              "infopc: las barras de Rendimiento no usan los colores del tema")
    verificar("RD_COR_UM" in i and "RD_COR_TODOS" in i and "(azul)" in i and "(verde)" in i,
              "infopc: colores fijos azul y verde, como dice la leyenda")


def main():
    fuentes()
    if os.environ.get("SAGUI_KVM") != "1":
        print("  SKIP (parte con máquina): h657 necesita KVM (SAGUI_KVM=1)")
        return 0
    with Maquina("h657-4", "ide", imagem=imagem_de_teste("/bin/benchmark --rapido", ["--smp"]), nucleos=4) as m:
        m.esperar_serial("benchmark: total", 240)
        time.sleep(1.0)
        s = m.serial().replace("\r", "")
    verificar("EXCECAO" not in s, "sin excepciones del kernel")
    cargas = {}
    for g in re.finditer(r"benchmark: carga (\S+) estado=(\d+) mono=(\d+) var=[\d.]+ procesos=(\d+) hilos=(\d+)", s):
        cargas[g.group(1)] = dict(estado=int(g.group(2)), mono=int(g.group(3)), procesos=int(g.group(4)), hilos=int(g.group(5)))
    t = re.search(r"benchmark: total mono=(\d+) procesos=(\d+) hilos=(\d+) escala=([\d.]+)x eficiencia=(\d+)% nucleos=(\d+) errores=(\d+)", s)
    verificar(t is not None, "el benchmark termina con su línea de total")
    if t:
        verificar(int(t.group(6)) == 4 and int(t.group(7)) == 0, f"cuatro núcleos y ninguna carga con error ({t.group(0)})")
    for c in CARGAS:
        v = cargas.get(c)
        verificar(v is not None and v["estado"] == 1 and v["mono"] > 0 and v["procesos"] > 0 and v["hilos"] > 0,
                  f"la carga {c} da su suma de comprobación ({v})")
        if v:
            print("      %-9s mono %5d  procesos %5d  hilos %5d" % (c, v["mono"], v["procesos"], v["hilos"]))
    cr = cargas.get("criba")
    if cr:
        for var in ("procesos", "hilos"):
            r = cr[var] / max(1, cr["mono"])
            verificar(r >= 1.5, f"criba con {var} escala {r:.2f}x con 4 CPU (>= 1,5x)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
