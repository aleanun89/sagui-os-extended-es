#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H674c (D674c) - Micropolis: pantalla completa cómoda, panorámicas y textos legibles (escala de la interfaz).

  unidad     en el PC: fuentes/tests/layout_test.c (escala automática y reparto de la pantalla para 4:3, 16:9, 16:10, 21:9
             y la ventana pequeña, incluidas 2560x1080 y 3440x1440, que el sistema no da: 8 MB por ventana, D059).
  fuentes    la decisión, la ayuda, el botón de pantalla completa, los Ajustes (escala y pantalla completa), las traducciones.
  saguios    en QEMU, en pantalla completa a 1024x768, 1360x768 y 1920x1080: la interfaz sin bandas negras (los cuatro bordes de
             la captura llevan color de interfaz), el mapa ocupa el ancho extra, la escala sale en el log (100 % / 150 %) y el
             alto del texto medido en la captura crece con la pantalla. F11 entra y sale y se recuerda en ajustes.txt.
             Capturas H674c-1..5 (ciudad de ejemplo, GPL: datos libres).

Uso: h674c_micropolis_pantalla.py [unidad] [fuentes] [saguios]   (sin nada: todo)
"""
import os
import re
import struct
import subprocess
import sys
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, FalhaTeste, RAIZ, APPS_RAIZ, SAIDA  # noqa: E402

D = os.path.join(RAIZ, "userland", "terceros", "micropolis")
F = os.path.join(D, "fuentes")
PAT_PANT = r"micropolis: pantalla (\d+)x(\d+), interfaz (\d+)% \(logica (\d+)x(\d+)\)"


def leer(*r):
    return open(os.path.join(RAIZ, *r), encoding="utf-8").read()


def unidad():
    exe = os.path.join(SAIDA, "layout_test")
    os.makedirs(SAIDA, exist_ok=True)
    subprocess.run(["gcc", "-std=c11", "-O1", "-Wall", "-Werror", "-I" + os.path.join(F, "src", "ui"), "-o", exe,
                    os.path.join(F, "tests", "layout_test.c"), os.path.join(F, "src", "ui", "layout.c")], check=True,
                   env=dict(os.environ))
    r = subprocess.run([exe], capture_output=True, text=True, timeout=60)
    for linea in r.stdout.splitlines():
        print("   ", linea)
    verificar(r.returncode == 0 and "LAYOUT OK" in r.stdout, "layout_test sin fallos")
    verificar("2560x1080" in r.stdout and "UWFHD" in r.stdout, "se probó el 21:9 de 2560x1080")


def fuentes():
    dec = leer("docs", "decisoes.md")
    verificar("## D674c." in dec, "decisión D674c")
    ay = leer("rootfs", "ayuda", "micropolis.md")
    for t in ("pantalla completa", "125", "Auto", "panorámicas"):
        verificar(t in ay, "la ayuda dice «%s»" % t)
    ven = leer("userland", "terceros", "micropolis", "fuentes", "src", "ui", "ventanas.c")
    for t in ("escala_interfaz=", "pantalla_completa=", "TAMAÑO DE LA INTERFAZ", "app_pantalla_completa"):
        verificar(t in ven, "los Ajustes llevan " + t)
    main = leer("userland", "terceros", "micropolis", "fuentes", "src", "ui", "main.c")
    for t in ("ICO_PANTALLA", "layout_zonas", "SDL_SetWindowSize", "SDL_WINDOWEVENT_SIZE_CHANGED", "ui_raton"):
        verificar(t in main, "main.c usa " + t)
    r = subprocess.run([sys.executable, os.path.join(RAIZ, "tools", "micropolis_idiomas.py"), "comprobar"],
                       capture_output=True, text=True)
    verificar(r.returncode == 0, "los idiomas completos con los textos nuevos")
    # el motor no cambia: la paridad bit a bit de la h660 sigue (nada de src/core ni src/ext tocado)
    r = subprocess.run(["git", "diff", "--name-only", "main", "--", "userland/terceros/micropolis/fuentes/src/core"],
                       capture_output=True, text=True, cwd=RAIZ)
    verificar(r.stdout.strip() == "", "src/core intacto")


def rgb(png):
    """(ancho, alto, bytes RGB) de una captura (PNG RGB de 8 bits sin filtros: lo que escribe la herramienta convert del entorno)."""
    d = open(png, "rb").read()
    verificar(d[:8] == b"\x89PNG\r\n\x1a\n", "la captura es un PNG")
    i, idat, w, h, tipo = 8, b"", 0, 0, 0
    while i < len(d):
        n, t = struct.unpack(">I4s", d[i:i + 8])
        c = d[i + 8:i + 8 + n]
        i += 12 + n
        if t == b"IHDR":
            w, h, _, tipo = struct.unpack(">IIBB", c[:10])
        elif t == b"IDAT":
            idat += c
    verificar(tipo == 2, "captura RGB de 8 bits")
    raw = zlib.decompress(idat)
    st = w * 3
    verificar(len(raw) == h * (st + 1) and all(raw[y * (st + 1)] == 0 for y in range(h)), "captura sin filtros")
    datos = b"".join(raw[y * (st + 1) + 1:(y + 1) * (st + 1)] for y in range(h))
    return w, h, datos


def px(img, x, y):
    w, h, d = img
    i = (y * w + x) * 3
    return d[i], d[i + 1], d[i + 2]


def sin_bandas(img, nombre):
    """Los cuatro bordes de la pantalla completa llevan color de interfaz: ni un píxel negro puro (las bandas de la SDL lo son)."""
    w, h, _ = img
    negros = 0
    for t in range(0, w, 5):
        for y in (0, 1, h - 1, h - 2):
            negros += px(img, t, y) == (0, 0, 0)
    for t in range(0, h, 5):
        for x in (0, 1, w - 1, w - 2):
            negros += px(img, x, t) == (0, 0, 0)
    verificar(negros == 0, "%s: sin bandas negras (%d píxeles negros en los bordes)" % (nombre, negros))


def colores(img, x0, x1, y0, y1):
    return len({px(img, x, y) for x in range(x0, x1, 3) for y in range(y0, y1, 3)})


def alto_texto(img, k):
    """Alto en píxeles de las líneas con texto de la barra inferior (26 px lógicos): crece con la escala."""
    w, h, _ = img
    filas = []
    for y in range(h - int(26 * k), h):
        if any(sum(px(img, x, y)) > 330 for x in range(10, w // 2)):
            filas.append(y)
    verificar(len(filas) > 0, "hay texto en la barra inferior")
    return filas[-1] - filas[0] + 1


def saguios():
    from h60_barra_tareas import esperar
    from h660_micropolis import lanzar
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "micropolis")):
        raise FalhaTeste("la imagen no lleva micropolis (make)")
    img = imagem_de_teste("h674c", ["--vesa", "--apps", APPS_RAIZ])
    fin = r"processo \d+ \(micropolis\) terminou com codigo (\d+)"
    base = "--city /apps/micropolis/ciudades/haight.cty --velocidad 0 --sin-musica "
    medidas = {}
    with Maquina("h674c", "ide", imagem=img, memoria="256M") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        for nombre, res, k4, extra in (("H674c-1-micropolis-1024x768-completa", "1024x768", 4, ""),
                                       ("H674c-2-micropolis-1360x768-completa", "1360x768", 4, ""),
                                       ("H674c-3-micropolis-1920x1080-completa", "1920x1080", 6, "--modulos todos ")):
            if res != "1024x768":
                out = m.comando("pantalla " + res)
                verificar("Pantalla cambiada a %s." % res in out, "pantalla " + res)
                time.sleep(2)
            marca, g = lanzar(m, base + extra + "--pantalla-completa", PAT_PANT, 120)
            w, h, pct, lw, lh = (int(v) for v in g)
            print("    %s: lienzo %dx%d, interfaz %d%%, logica %dx%d" % (res, w, h, pct, lw, lh))
            verificar("%dx%d" % (w, h) == res, "el lienzo toma el tamaño de la pantalla (%s)" % res)
            verificar(pct == k4 * 25, "escala automática %d%%" % (k4 * 25))
            time.sleep(8)
            png = m.captura(nombre)
            im = rgb(png)
            verificar((im[0], im[1]) == (w, h), "la captura mide %dx%d" % (w, h))
            sin_bandas(im, res)
            k = k4 / 4.0
            panel_der = int(236 * k)
            n = colores(im, w - panel_der - 60, w - panel_der - 8, int(h * 0.35), int(h * 0.65))
            verificar(n >= 12, "%s: el mapa llega hasta el panel derecho (%d colores)" % (res, n))
            n2 = colores(im, w // 2 - 200, w // 2 + 200, int(h * 0.35), int(h * 0.65))
            verificar(n2 >= 30, "%s: el mapa ocupa el centro (%d colores)" % (res, n2))
            medidas[res] = alto_texto(im, k)
            print("    alto del texto de la barra inferior: %d px" % medidas[res])
            m.tecla("esc", 0.5)
            esperar(m, fin, 120, desde=marca)
            esperar(m, r"sagui:/\$", 60, desde=marca)
        verificar(medidas["1920x1080"] >= medidas["1024x768"] * 1.3,
                  "el texto crece con la pantalla (%d px -> %d px)" % (medidas["1024x768"], medidas["1920x1080"]))
        # Ajustes en 1920x1080: la ventana en dos columnas, con la escala y la pantalla completa
        marca, _ = lanzar(m, base + "--modulos todos --ventana 7 --pantalla-completa", PAT_PANT, 120)
        time.sleep(8)
        m.captura("H674c-4-micropolis-ajustes-1920x1080")
        m.tecla("esc", 0.5)
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # --escala manda sobre los Ajustes: 200 % en 1920x1080 (logica 960x540) y 100 % a la fuerza
        for esc, esperado in ((200, 200), (100, 100)):
            marca, g = lanzar(m, base + "--pantalla-completa --escala %d" % esc, PAT_PANT, 120)
            verificar(int(g[2]) == esperado, "--escala %d da %d%% (%s)" % (esc, esperado, g))
            if esc == 200:
                time.sleep(6)
                m.captura("H674c-5-micropolis-1920x1080-200")
            m.tecla("esc", 0.5)
            esperar(m, fin, 120, desde=marca)
            esperar(m, r"sagui:/\$", 60, desde=marca)
        # F11 desde la ventana: entra en pantalla completa, se guarda y se recuerda; otro F11 sale
        out = m.comando("pantalla 1024x768")
        time.sleep(2)
        marca, g = lanzar(m, base, PAT_PANT, 120)
        print("    ventana:", g)
        verificar(int(g[0]) < 1024 or int(g[1]) < 768, "sin pantalla completa, la ventana es menor que la pantalla (%sx%s)" % (g[0], g[1]))
        time.sleep(3)
        m.tecla("f11", 1.5)
        esperar(m, r"micropolis: pantalla 1024x768, interfaz 100%", 30, desde=marca)
        verificar(True, "F11 pasa a pantalla completa y el lienzo toma 1024x768")
        time.sleep(3)
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        marca, g = lanzar(m, base, PAT_PANT, 120)
        verificar(g[0] == "1024" and g[1] == "768", "se recuerda la pantalla completa en la partida siguiente (%sx%s)" % (g[0], g[1]))
        time.sleep(3)
        marca2 = len(m.serial())
        m.tecla("f11", 1.5)
        g = esperar(m, PAT_PANT, 30, desde=marca2)
        verificar(int(g[0]) < 1024 or int(g[1]) < 768, "otro F11 sale de la pantalla completa (%sx%s)" % (g[0], g[1]))
        time.sleep(3)
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        s = m.serial()
        verificar("EXCECAO" not in s and "PANICO" not in s, "sin excepciones")


def main():
    pedidas = sys.argv[1:] or ["unidad", "fuentes", "saguios"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H674c OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
