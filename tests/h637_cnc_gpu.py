#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H637 - Command & Conquer: renderizador por GPU pedido y mezclador de la OpenAL en su propio hilo (D641).

Parte `unidad` (PC): el mezclador de la OpenAL con su cerrojo (tests/openal_unidad.c, como h230).
Parte `cnc` (QEMU, hacen falta los datos de C&C; sin ellos se salta): arranca Vanilla Conquer con --sdl-medir y
comprueba que
  - la SDL decide el renderizador por la GPU (video_sdl2.cpp pide SDL_RENDERER_ACCELERATED: en QEMU no hay GPU 3D y
    cae al software, pero lo dice con «[CNC] renderizador por ...»; nunca «apagado» por un fallo);
  - la OpenAL arranca su hilo («[OPENAL] hilo del mezclador») y el juego sale limpio con él vivo (exit del motor);
  - el menú y la primera misión siguen a >= 5 fps (mismo mínimo que h246) y no hay faltas de página.
"""
import os
import re
import subprocess
import sys
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
from qemu import Maquina, verificar, SAIDA  # noqa: E402
from h60_barra_tareas import esperar  # noqa: E402
import h228_openjazz as h228  # noqa: E402
import h230_conquer as h230  # noqa: E402


def unidad():
    h230.unidad()


def cnc():
    carpeta = h230.tem_dados_cnc(h230.JOGOS)
    if not carpeta:
        print("AVISO: sin datos de C&C en %s: se salta la parte «cnc»" % h230.JOGOS)
        return
    img = h230.imagem(h230.JOGOS)
    with Maquina("h637-cnc", "ide", imagem=img, som="hda-output") as m:
        h228.terminal(m)
        marca = len(m.serial())
        m.digitar("/apps/bin/conquer --sdl-medir", 0.04)
        m.tecla("ret")
        esperar(m, r"\[CNC\] primer cuadro dibujado", 120, desde=marca)
        s = m.serial()[marca:]
        r = re.search(r"\[CNC\] renderizador por (GPU|software)", s)
        verificar(r, "la SDL dice qué renderizador usa (pedido con SDL_RENDERER_ACCELERATED)")
        print("    renderizador:", r.group(0))
        verificar("renderizador por GPU apagado" not in s, "el renderizador por GPU no se apaga por un fallo")
        esperar(m, r"\[OPENAL\] hilo del mezclador", 30, desde=marca)
        verificar(True, "la OpenAL arranca el hilo del mezclador")
        time.sleep(10)
        menu = re.findall(r"\[CNC\] cuadro: [^\r\n]*", m.serial()[marca:])
        verificar(menu, "el menú escribe líneas «cuadro:»")
        fps = float(re.search(r"fps (\d+\.\d)", menu[-1]).group(1))
        print("    menú:", menu[-1])
        verificar(fps >= 5.0, f"el menú va a {fps} fps (mínimo 5 en QEMU)")
        h230.clique_jogo(m, 320, 380)
        m.tecla("ret"); time.sleep(4)
        m.tecla("ret"); time.sleep(6)
        h230.clique_jogo(m, 160, 200)
        time.sleep(30)
        m.tecla("ret")
        time.sleep(10)
        j = re.findall(r"\[CNC\] cuadro: [^\r\n]*", m.serial()[marca:])
        print("    misión:", j[-1])
        fps = float(re.search(r"fps (\d+\.\d)", j[-1]).group(1))
        verificar(fps >= 5.0, f"la misión va a {fps} fps (mínimo 5 en QEMU)")
        h230.sem_falhas(m, marca, "la partida")
        desde = len(m.serial())
        m.monitor("sendkey alt-f4")
        esperar(m, r"\[CNC\] fin", 30, desde=desde)
        verificar("Fallo de página" not in m.serial()[desde:], "salir con el hilo del mezclador vivo no da faltas")


PARTES = {"unidad": unidad, "cnc": cnc}


def main():
    os.makedirs(SAIDA, exist_ok=True)
    pedidas = sys.argv[1:] or list(PARTES)
    for p in pedidas:
        if p not in PARTES:
            print("uso: h637_cnc_gpu.py [%s]" % " ".join(PARTES))
            return 2
    for p in pedidas:
        print("== %s" % p)
        PARTES[p]()
    return 0


if __name__ == "__main__":
    sys.exit(main())
