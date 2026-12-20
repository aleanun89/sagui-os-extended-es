#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H670 (D670) - Micropolis en cinco idiomas: español (el original), inglés, portugués, francés e italiano.

  fuentes    los cuatro .po están completos y con los mismos %d/%s que el original
             (tools/micropolis_idiomas.py comprobar), la tabla compilada está al día con los .po,
             no queda texto de la interfaz sin marcar en los sitios de siempre y la decisión D670 está escrita.
  saguios    en QEMU: sin --idioma sale el del sistema (español); con --idioma en, fr, it y pt la interfaz
             cambia (el registro dice el idioma) y se capturan los Ajustes en inglés (H670-1) y la evaluación en
             francés (H670-2) con la ciudad de ejemplo de Micropolis (GPL).

Uso: h670_micropolis_idiomas.py [fuentes] [saguios]   (sin nada: todo)
"""
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, FalhaTeste, RAIZ, APPS_RAIZ  # noqa: E402

D = os.path.join(RAIZ, "userland", "terceros", "micropolis")
TABLAS = os.path.join(D, "fuentes", "src", "ext", "mp_idioma_tablas.c")


def fuentes():
    r = subprocess.run([sys.executable, os.path.join(RAIZ, "tools", "micropolis_idiomas.py"), "comprobar"],
                       capture_output=True, text=True)
    print(r.stdout.strip())
    verificar(r.returncode == 0, "los cuatro idiomas completos y con los mismos formatos")
    for c in ("en", "pt", "fr", "it"):
        verificar(os.path.isfile(os.path.join(D, "idiomas", c + ".po")), "existe idiomas/%s.po" % c)
    antes = open(TABLAS, encoding="utf-8").read()
    subprocess.run([sys.executable, os.path.join(RAIZ, "tools", "micropolis_idiomas.py"), "generar"], check=True,
                   capture_output=True)
    verificar(open(TABLAS, encoding="utf-8").read() == antes, "mp_idioma_tablas.c está al día con los .po")
    n = antes.count('{ "')
    verificar(n >= 4 * 600, "la tabla lleva las cuatro traducciones (%d pares)" % n)
    dec = open(os.path.join(RAIZ, "docs", "decisoes.md"), encoding="utf-8").read()
    verificar("## D670." in dec, "decisión D670")
    ay = open(os.path.join(RAIZ, "rootfs", "ayuda", "micropolis.md"), encoding="utf-8").read().lower()
    verificar("idioma" in ay, "la ayuda explica el idioma")


def saguios():
    from h60_barra_tareas import esperar
    from h660_micropolis import lanzar
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "micropolis")):
        raise FalhaTeste("la imagen no lleva micropolis (make)")
    img = imagem_de_teste("h670", ["--vesa", "--apps", APPS_RAIZ])
    fin = r"processo \d+ \(micropolis\) terminou com codigo (\d+)"
    ciudad = "--city /apps/micropolis/ciudades/haight.cty --sin-musica"
    with Maquina("h670", "ide", imagem=img, memoria="256M") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        marca, r = lanzar(m, ciudad + " --pasos 4 --frames 1", r"micropolis: idioma (\w+)", 120)
        verificar(r == "es", "sin --idioma, el del sistema: español (%s)" % r)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        for c in ("it", "pt"):
            marca, r = lanzar(m, ciudad + " --pasos 4 --frames 1 --idioma " + c, r"micropolis: idioma (\w+)", 120)
            verificar(r == c, "--idioma %s (%s)" % (c, r))
            esperar(m, fin, 120, desde=marca)
            esperar(m, r"sagui:/\$", 60, desde=marca)
        # capturas: los Ajustes en inglés y la evaluación en francés
        for c, ven, nombre in (("en", 7, "H670-1-micropolis-ajustes-ingles"), ("fr", 2, "H670-2-micropolis-evaluacion-frances")):
            marca, r = lanzar(m, ciudad + " --velocidad 0 --ventana %d --idioma %s" % (ven, c), r"micropolis: idioma (\w+)", 120)
            verificar(r == c, "--idioma %s (%s)" % (c, r))
            time.sleep(10)
            m.captura(nombre)
            m.tecla("esc", 0.5)
            m.tecla("esc", 0.5)
            esperar(m, fin, 120, desde=marca)
            esperar(m, r"sagui:/\$", 60, desde=marca)
        s = m.serial()
        verificar("EXCECAO" not in s and "PANICO" not in s, "sin excepciones")


def main():
    pedidas = sys.argv[1:] or ["fuentes", "saguios"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H670 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
