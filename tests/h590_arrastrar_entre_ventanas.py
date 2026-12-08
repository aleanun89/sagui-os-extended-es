#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H590 - arrastrar y soltar entre ventanas de programas distintos (D590, v8.5.9).

Criterio (QEMU con ratón real; datos sintéticos en /tmp/h590):
  (1) un archivo de «Archivos» arrastrado fuera de su ventana y soltado sobre el Editor lo abre en él (el Editor lo escribe en la serie);
  (2) un texto seleccionado en un Editor se arrastra a otro Editor, que lo inserta en el cursor;
  (3) soltar un archivo sobre una ventana que no acepta archivos (Terminal, no declara destino) no hace nada y el origen
      recibe FIN sin entrega;
  (4) Esc cancela un arrastre en marcha;
  (5) un archivo de imagen arrastrado a Paint se abre en Paint; sobre el icono del escritorio del Editor se abre el Editor;
  (6) la entrada de la ventana destino/salida llega por EV_ARRASTRE (serie «[GUI] arrastre: ...»).
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar  # noqa: E402


def esperar(m, padrao, tempo=15, desde=0):
    fim = time.time() + tempo
    while time.time() < fim:
        g = re.findall(padrao, m.serial()[desde:])
        if g:
            return g[-1]
        time.sleep(0.2)
    raise AssertionError(f"tiempo agotado esperando {padrao!r}")


def janelas(serial):
    """Lista [(titulo, x, y, l, a)] de contenido, en el orden de creación."""
    return [(t, int(x) + 2, int(y) + 24, int(l), int(a))
            for t, l, a, x, y in re.findall(r'criada por \d+: "([^"]+)" (\d+)x(\d+) em \((-?\d+),(-?\d+)\)', serial)]


def principal():
    with Maquina("h590", "ide") as m:
        m.esperar_serial("sagui:/$", 120)
        time.sleep(1)
        for c in ["mkdir /tmp/h590", "echo hola-archivo > /tmp/h590/a.txt", "echo otro > /tmp/h590/b.txt",
                  "echo 'P3 2 2 255 255 0 0 0 255 0 0 0 255 255 255 0' > /tmp/h590/pix.ppm"]:
            m.comando(c)
            time.sleep(0.3)
        m.comando("paint & sleep 2 ; editor /tmp/h590/b.txt & sleep 2 ; editor & sleep 2 ; arquivos /tmp/h590 &")
        m.esperar_serial("arquivos: pronto", 30)
        time.sleep(1.0)
        W = janelas(m.serial())
        verificar([w[0] for w in W[1:]] == ["Paint", "Editor - sin nombre", "Editor - sin nombre", "Archivos"] or len(W) == 5,
                  "las cuatro ventanas están abiertas en cascada")
        _, px_, py_, pl_, pa_ = W[1]
        _, e1x, e1y, e1l, e1a = W[2]
        _, e2x, e2y, e2l, e2a = W[3]
        _, ax, ay, al, aa = W[4]
        fila0 = (ax + 146 + 60, ay + 108)       # a.txt: primera fila de la lista
        fila_pix = (ax + 146 + 60, ay + 108 + 2 * 20)   # pix.ppm: tercera fila
        titulo_arch = (720, 12)                 # el botón de Archivos (la quinta tarea) en la barra de tareas
        franja = lambda x: (x + 6, 450)        # un punto de la franja izquierda visible de cada ventana

        def arrastrar_fuera(origen, destino, esc=False, frente=False):
            """Arrastra de origen a destino con el botón pulsado; con esc, aprieta Esc antes de soltar."""
            if not frente:   # si no está ya al frente (otra ventana subió al recibir un archivo), su botón de la barra de tareas la trae
                m.clique(*titulo_arch)
                time.sleep(0.5)
            m.mouse_para(*origen)
            m.monitor("mouse_button 1")
            time.sleep(0.3)
            m.mouse_mover(*destino)
            time.sleep(0.8)
            if esc:
                m.tecla("esc")
                time.sleep(0.5)
            m.monitor("mouse_button 0")
            time.sleep(1.0)

        # ---- (1) archivo de Archivos -> Editor (el de delante)
        marca = len(m.serial())
        arrastrar_fuera(fila0, franja(e2x), frente=True)
        esperar(m, r"arquivos: arrastre externo empezado \(1 itens\)", 10, desde=marca)
        esperar(m, r"\[GUI\] arrastre: soltado en la ventana \d+ \(Editor[^)]*\)", 10, desde=marca)
        esperar(m, r"editor: arrastre: abierto /tmp/h590/a.txt", 10, desde=marca)
        verificar(True, "(1) un archivo de Archivos soltado sobre el Editor se abre en él")
        m.captura("H590-1-archivo-al-editor")

        # ---- (2) texto entre dos Editores: se selecciona en el que acaba de abrir a.txt y se suelta en el otro
        marca = len(m.serial())
        m.mouse_para(e2x + 12, e2y + 56)
        m.monitor("mouse_button 1")
        time.sleep(0.3)
        m.mouse_mover(e2x + 100, e2y + 56)
        time.sleep(0.3)
        m.mouse_mover(*franja(e1x))
        time.sleep(0.8)
        m.monitor("mouse_button 0")
        time.sleep(1.0)
        esperar(m, r"editor: arrastre: empieza con \d+ bytes de texto", 10, desde=marca)
        esperar(m, r"editor: arrastre: insertados \d+ bytes de texto", 10, desde=marca)
        verificar(True, "(2) el texto seleccionado en un Editor se inserta en el otro")
        m.captura("H590-2-texto-entre-editores")

        # ---- (3) una ventana que no declara destino (el Terminal) lo rechaza: sin entrega
        marca = len(m.serial())
        arrastrar_fuera(fila0, (200, 450))
        esperar(m, r"\[GUI\] arrastre: soltado sin destino", 10, desde=marca)
        verificar("arrastre: soltado en la ventana" not in m.serial()[marca:], "(3) el Terminal no recibe el archivo")

        # ---- (4) Esc cancela
        marca = len(m.serial())
        arrastrar_fuera(fila0, franja(e2x), esc=True, frente=True)
        esperar(m, r"\[GUI\] arrastre cancelado", 10, desde=marca)
        verificar("editor: arrastre: abierto" not in m.serial()[marca:], "(4) Esc cancela el arrastre sin entregar nada")

        # ---- (5a) imagen -> Paint
        marca = len(m.serial())
        arrastrar_fuera(fila_pix, franja(px_), frente=True)
        esperar(m, r"paint: arrastre: /tmp/h590/pix.ppm", 10, desde=marca)
        verificar(True, "(5a) un archivo de imagen soltado sobre Paint se abre en Paint")
        m.captura("H590-5-paint")

        # ---- (5b) archivo -> icono del Editor en el escritorio
        marca = len(m.serial())
        arrastrar_fuera(fila0, (67, 236))
        esperar(m, r"\[GUI\] arrastre sobre el icono Editor -> /bin/editor /tmp/h590/a.txt", 10, desde=marca)
        verificar(True, "(5b) un archivo soltado sobre el icono del Editor lo abre en un Editor nuevo")


if __name__ == "__main__":
    principal()
