#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H650 - Seleccionar texto en los campos de una línea (D654, issue #59).

Criterio (`componentes --moderno`, campo de búsqueda = caixa_t con el motor común; datos sintéticos):
  (1) arrastrar con el ratón selecciona y escribir/borrar actúa sobre la selección;
  (2) Mayús+Inicio / Mayús+flechas extienden la selección y Supr la borra;
  (3) doble clic selecciona la palabra;
  (4) Ctrl+A, Ctrl+C, Ctrl+V y Ctrl+X (copiar/pegar con la selección sustituida);
  (5) el fondo de la selección se dibuja (captura: píxeles distintos del fondo del campo).
Los resultados salen de la serie: «componentes: busca '<texto>'» cada vez que cambia el texto.
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, ler_ppm, SAIDA  # noqa: E402
from h423_componentes import janela, esperar, posiciones, tela, pixel  # noqa: E402

LETRA_L = 8      # ancho de un carácter en el campo
TX = 10 + 16 + 6  # CAMPO_PAD + MB_ICONO_L + 6: x del primer carácter dentro del campo


def texto_busca(m, desde):
    g = re.findall(r"componentes: busca '([^']*)'", m.serial()[desde:])
    return g[-1] if g else None


def esperar_texto(m, esperado, desde, tiempo=10):
    fin = time.time() + tiempo
    while time.time() < fin:
        if texto_busca(m, desde) == esperado:
            return True
        time.sleep(0.2)
    return False


def principal():
    with Maquina("h650", "ide") as m:
        m.esperar_serial("sagui:/$", 120)
        time.sleep(1)
        m.comando("componentes --moderno &")
        esperar(m, r"componentes: moderno pronto", 40)
        time.sleep(1.5)
        w = janela(m.serial(), "Componentes modernos")
        bx, by, bl, ba = posiciones(m.serial())["busca"]
        cy = w["y"] + by + ba // 2
        x0 = w["x"] + bx
        col = lambda c: x0 + TX + c * LETRA_L          # x del borde izquierdo del carácter c (la columna c)
        # el LETRA_L real se mide con la propia captura más abajo; aquí basta que caiga dentro del carácter
        k = len(m.serial())
        m.clique(x0 + 60, cy)
        m.digitar("hola mundo feliz", 0.06)
        verificar(esperar_texto(m, "hola mundo feliz", k), "(0) el campo recibe «hola mundo feliz»")
        m.captura("H650-1-texto")

        # (1) arrastrar de «mundo» (columnas 5 a 10) y escribir encima
        k = len(m.serial())
        m.arrastar(col(5), cy, col(10), cy)
        time.sleep(0.5)
        m.captura("H650-2-seleccion")
        img = tela(m, "sel")
        fondo = pixel(img, x0 + bl - 40, cy)          # parte vacía del campo
        sel = pixel(img, col(7), cy - 8)               # dentro de la selección, sobre el texto, sin glifo
        verificar(sel != fondo, "(5) el fondo de la selección se dibuja (%s frente a %s)" % (sel, fondo))
        m.digitar("X", 0.06)
        verificar(esperar_texto(m, "hola X feliz", k), "(1) escribir sobre la selección arrastrada: «hola X feliz»")

        # (2) Mayús+Inicio selecciona desde el cursor hasta el principio; Supr la borra
        k = len(m.serial())
        m.tecla("end")
        m.tecla("shift-home")
        m.tecla("delete")
        verificar(esperar_texto(m, "", k), "(2) Mayús+Inicio y Supr vacían el campo")
        m.digitar("uno dos tres", 0.06)
        k = len(m.serial())
        m.tecla("shift-left"); m.tecla("shift-left"); m.tecla("shift-left"); m.tecla("shift-left")
        m.tecla("backspace")
        verificar(esperar_texto(m, "uno dos ", k), "(2) Mayús+flecha izquierda x4 y Retroceso: «uno dos »")

        # (3) doble clic sobre «dos» (columnas 4..7, centro col 5)
        k = len(m.serial())
        m.clique(col(5) + 2, cy, duplo=True)
        time.sleep(0.4)
        m.tecla("delete")
        verificar(esperar_texto(m, "uno  ", k), "(3) doble clic selecciona la palabra: queda «uno» y sus dos espacios")

        # (4) Ctrl+A, Ctrl+C, fin, Ctrl+V -> duplicado; Ctrl+X vacía y deja pegar
        k = len(m.serial())
        m.tecla("ctrl-a")
        m.tecla("ctrl-c")
        m.tecla("end")
        m.tecla("ctrl-v")
        verificar(esperar_texto(m, "uno  uno  ", k), "(4) Ctrl+A, Ctrl+C y Ctrl+V duplican el texto")
        k = len(m.serial())
        m.tecla("ctrl-a")
        m.tecla("ctrl-x")
        verificar(esperar_texto(m, "", k), "(4) Ctrl+X corta toda la selección")
        k = len(m.serial())
        m.tecla("ctrl-v")
        verificar(esperar_texto(m, "uno  uno  ", k), "(4) y Ctrl+V devuelve lo cortado")

        m.captura("H650-3-final")


if __name__ == "__main__":
    principal()
    print("H650 OK")
