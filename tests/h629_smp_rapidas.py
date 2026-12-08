#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H629 - llamadas al sistema sin el cerrojo general (D633).

Criterio (cuatro CPU con --smp; con KVM si lo hay):
  1. `bench 4 s` (dos millones de SIS_PID con algo de cálculo por proceso) corre con 1 y con 4 procesos,
     sin excepciones, y la suma de los pid es la correcta (el benchmark lo comprueba);
  2. con KVM, la ganancia de 4 procesos es al menos 2,5x (con el cerrojo general era ~2,3x, D168/D169);
  3. `bench 4 y` (lo mismo cediendo la CPU, SIS_CEDER, con nadie más listo): con KVM, un proceso tarda
     como mucho el doble que `bench 4 s` (con el cerrojo tardaba 3,4 veces más: 3770 ms frente a 1110);
  4. `bench 4` (la carga mixta de siempre) y una CPU (sin --smp) siguen igual.
Imprime las medidas para la tabla de la D633.

Uso: h629_smp_rapidas.py [s] [y] [mixto] [uno]   (sin argumentos, todo)
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste  # noqa: E402

KVM = os.environ.get("SAGUI_KVM") == "1"


def medir(nome, prog, opcoes, nucleos):
    with Maquina(nome, "ide", imagem=imagem_de_teste(prog, opcoes), nucleos=nucleos) as m:
        m.esperar_serial("bench: ganho", 300)
        s = m.serial().replace("\r", "")
        verificar("EXCECAO" not in s and "PANICO" not in s, f"[{nome}] sin excepciones")
        m1 = re.search(r"bench: 1 processo: (\d+) ms", s)
        mn = re.search(r"bench: (\d+) processos: (\d+) ms", s)
        g = re.search(r"bench: ganho (\d+)\.(\d+)x", s)
        verificar(m1 and mn and g, f"[{nome}] el benchmark dio sus medidas")
        ganho = int(g.group(1)) + int(g.group(2)) / 100
        print(f"MEDIDA {nome}: 1 proceso {m1.group(1)} ms, {mn.group(1)} procesos {mn.group(2)} ms, ganancia {ganho:.2f}x"
              f" ({'KVM' if KVM else 'TCG'})")
        return ganho, int(m1.group(1)), int(mn.group(2))


def main():
    partes = sys.argv[1:] or ["s", "y", "mixto", "uno"]
    t1_s = None
    if "s" in partes:
        g, t1_s, _ = medir("h629-s", "/testes/bench 4 s", ["--smp"], 4)
        if KVM:
            verificar(g >= 2.5, f"con KVM, llamadas al sistema en 4 CPU: ganancia >= 2,5x (dio {g:.2f}x)")
    if "y" in partes:
        g, t1_y, _ = medir("h629-y", "/testes/bench 4 y", ["--smp"], 4)
        if KVM and t1_s:
            verificar(t1_y <= 2 * t1_s, f"con KVM, ceder sin nadie listo cuesta como pedir el pid ({t1_y} ms frente a {t1_s} ms)")
    if "mixto" in partes:
        g, _, _ = medir("h629-mixto", "/testes/bench 4", ["--smp"], 4)
        verificar(g > 0, "carga mixta en 4 CPU medida")
    if "uno" in partes:
        medir("h629-uno", "/testes/bench 4 s", [], 1)
    print("H629 OK")


if __name__ == "__main__":
    main()
