#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H530 - AoEN: «Tamaño real -> 768», hasta 12 jugadores y muros por arrastre (D530).

Partes (por defecto todas; o las pedidas: h530_aoen_muros_12.py pc fuentes qemu):
  pc       En el PC: tests/aoen_muros.c compila el motor sin ventana y comprueba el tamaño de dibujo calculado (1920x1080 ->
           1365x768, 16:10, 21:9, un escritorio de 768 de alto no cambia), una partida de 12 jugadores (inicios separados,
           12 colores distintos, 300 s de partida de la máquina con tiempo por tic acotado) y los muros: trazado recto y en
           diagonal, coste, N tramos que acaban como N piezas unidas (extremos, rectas, esquina, T), falta de piedra, orden de red.
  fuentes  Lo que tiene que haber: ficheros, opción y texto, D530 y documentos.
  qemu     En SaguiOS con DRS sintéticos: la opción «Tamaño real -> 768» a 1920x1080 da 1365x768 en el registro (captura),
           una partida de 12 jugadores arranca y corre (captura) y un muro arrastrado con el ratón deja sus piezas unidas
           en el registro (captura).
Los datos del juego original nunca se usan aquí.
"""
import os
import re
import subprocess
import sys
import tempfile
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
AOEN = os.path.join(RAIZ, "userland", "juegos", "aoen")


def ler(rel):
    return open(os.path.join(RAIZ, rel), encoding="utf-8").read()


def pc():
    from qemu import verificar, SAIDA
    os.makedirs(SAIDA, exist_ok=True)
    exe = os.path.join(SAIDA, "aoen_muros")
    fuentes = [os.path.join(AOEN, f) for f in sorted(os.listdir(AOEN))
               if f.endswith(".c") and f not in ("aoen_config.c", "puente.c", "main.c", "rendimiento.c") and not f.startswith("ui_")]
    sdl = subprocess.run(["sdl2-config", "--cflags"], capture_output=True, text=True).stdout.split()
    libs = subprocess.run(["sdl2-config", "--libs"], capture_output=True, text=True).stdout.split()
    r = subprocess.run(["gcc", "-std=gnu99", "-O2", "-w", "-ffp-contract=off", "-I", AOEN, "-I", os.path.join(RAIZ, "userland", "terceros", "stbimage")] + sdl +
                       ["-o", exe, os.path.join(RAIZ, "tests", "aoen_muros.c")] + fuentes + libs + ["-lm", "-lpthread"], capture_output=True, text=True)
    verificar(r.returncode == 0, "aoen_muros.c compila con el motor: " + r.stderr[-1500:])
    r = subprocess.run([exe], capture_output=True, text=True, timeout=600)
    print(r.stdout, end="")
    verificar(r.returncode == 0 and "aoen_muros OK" in r.stdout, "aoen_muros: " + r.stdout[-800:])


def fuentes():
    from qemu import verificar
    for f in ("escala.c", "muros.c", "muros.h"):
        verificar(os.path.isfile(os.path.join(AOEN, f)), "existe userland/juegos/aoen/" + f)
        verificar("SPDX-License-Identifier: GPL-3.0-or-later" in ler("userland/juegos/aoen/" + f).split("\n")[0], f + " lleva SPDX")
    verificar("#define MAX_PLAYERS 12" in ler("userland/juegos/aoen/aoen.h"), "MAX_PLAYERS es 12")
    verificar("Tamaño real → 768" in ler("userland/juegos/aoen/ui_menu.c"), "la opción «Tamaño real → 768» está en Opciones > Gráficos")
    t = ler("docs/decisoes.md")
    verificar("## D530" in t, "docs/decisoes.md tiene D530")
    a = ler("docs/aoen.md")
    verificar("Tamaño real → 768" in a and "12 jugadores" in a and "muros" in a.lower(), "docs/aoen.md habla de las tres novedades")


def qemu():
    from qemu import Maquina, imagem_de_teste, verificar, APPS_RAIZ
    from h60_barra_tareas import esperar
    import h136_opentyrian as h136
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "aoen")):
        print("AVISO: la imagen no lleva aoen (make): se salta la parte «qemu»")
        return
    jogos = tempfile.mkdtemp(prefix="aoen-jogos-")
    subprocess.run([sys.executable, os.path.join(RAIZ, "tools", "aoen_drs_sintetico.py"), os.path.join(jogos, "AOE", "DATA")], check=True, stdout=subprocess.DEVNULL)

    # 1) «Tamaño real -> 768» en un escritorio de 1920x1080: el búfer pasa a 1365x768
    img = imagem_de_teste("h530-tam", ["--vesa", "--resolucao", "1920x1080", "--apps", APPS_RAIZ, "--jogos", jogos, "--jogos-mb", "64"])
    with Maquina("h530-tam", "ide", imagem=img, memoria="256M") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        h136.focar_terminal(m)
        marca = len(m.serial())
        m.digitar("AOEN_SHOT=/tmp/aoen.bmp AOEN_FRAMES=400 AOEN_FULL=1 AOEN_DIBUJO=768 AOEN_SCENE=game AOEN_SEED=7 /apps/bin/aoen", 0.03)
        m.tecla("ret")
        g = esperar(m, r"\[AOEN\] pantalla completa: escritorio (\d+)x(\d+), dibujo a alto 768 \((\d+)x(\d+)\)", 300, desde=marca)
        verificar(g[3] == "768" and int(g[2]) == round(int(g[0]) * 768 / int(g[1])), "«Tamaño real -> 768»: escritorio %sx%s -> dibujo %sx%s" % (g[0], g[1], g[2], g[3]))
        if (g[0], g[1]) == ("1920", "1080"):
            verificar((g[2], g[3]) == ("1365", "768"), "1920x1080 da 1365x768")
        esperar(m, r"\[AOEN\] pantalla %sx%s" % (g[2], g[3]), 120, desde=marca)
        time.sleep(1.2)
        m.captura("H530-1-tamano-real-768")
        esperar(m, r"\[AOEN\] captura guardada en el cuadro", 400, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)

    img = imagem_de_teste("h530-juego", ["--vesa", "--apps", APPS_RAIZ, "--jogos", jogos, "--jogos-mb", "64"])
    with Maquina("h530-juego", "ide", imagem=img, memoria="256M") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        h136.focar_terminal(m)
        # 2) 12 jugadores de la máquina: arranca y corre unos segundos
        marca = len(m.serial())
        m.digitar("AOEN_SCENE=game AOEN_PLAYERS=12 AOEN_SIZE=2 AOEN_SEED=9 AOEN_REVEAL=1 AOEN_FFWD=20 AOEN_SHOT=/tmp/aoen.bmp AOEN_FRAMES=240 /apps/bin/aoen", 0.03)
        m.tecla("ret")
        g = esperar(m, r"\[AOEN\] partida iniciada: 12 jugadores, mapa (\d+)x(\d+)", 300, desde=marca)
        verificar(int(g[0]) >= 100, "12 jugadores: el mapa es de %sx%s (mínimo 100)" % (g[0], g[1]))
        esperar(m, r"\[AOEN\] estado t=", 300, desde=marca)
        time.sleep(1.5)
        m.captura("H530-2-doce-jugadores")
        esperar(m, r"\[AOEN\] captura guardada en el cuadro", 600, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)

        # 3) muro arrastrado con el ratón simulado: línea de 8 y otra de 5 en perpendicular
        marca = len(m.serial())
        m.digitar("AOEN_SCENE=game AOEN_PLAYERS=2 AOEN_SEED=6 AOEN_PRUEBA=muro AOEN_PASO_FIJO=1 AOEN_FFWD=40 AOEN_EFECTOS=1 AOEN_SHOT=/tmp/aoen.bmp AOEN_FRAMES=1800 /apps/bin/aoen", 0.03)
        m.tecla("ret")
        esperar(m, r"\[AOEN\] muro terminado: \d+ piezas", 400, desde=marca)
        t0 = time.time()
        while time.time() - t0 < 60:   # la última línea de «muro terminado» es la que cuenta (el muro se acaba en dos veces)
            t = m.serial()[marca:]
            tr = [int(v) for v in re.findall(r"\[AOEN\] muro: jugador 0, (\d+) tramos de \d+ \(sin sitio \d+, sin piedra \d+\), coste \d+ de piedra", t)]
            fin = re.findall(r"\[AOEN\] muro terminado: (\d+) piezas \(aisladas (\d+), extremos (\d+), rectas (\d+), esquinas (\d+), T (\d+), cruces (\d+)\)", t)
            if len(tr) == 2 and fin and int(fin[-1][0]) == sum(tr):
                break
            time.sleep(1)
        verificar(len(tr) == 2 and tr[0] >= 1, "los dos arrastres crean sus tramos (%s)" % tr)
        verificar(bool(fin), "el registro cuenta las piezas del muro terminado")
        piezas, aisl, ext, rec, esq, te, cr = [int(v) for v in fin[-1]]
        verificar(piezas == sum(tr) and aisl == 0, "N tramos dan N piezas unidas (%d de %d, aisladas %d)" % (piezas, sum(tr), aisl))
        verificar(ext + rec + esq + te + cr == piezas and ext >= 1 and esq >= 1, "extremos %d, rectas %d, esquinas %d, T %d" % (ext, rec, esq, te))
        time.sleep(1.0)
        m.captura("H530-3-muro-arrastrado")
        esperar(m, r"\[AOEN\] captura guardada en el cuadro", 1200, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)


if __name__ == "__main__":
    partes = sys.argv[1:] or ["pc", "fuentes", "qemu"]
    for p in partes:
        print("== " + p)
        {"pc": pc, "fuentes": fuentes, "qemu": qemu}[p]()
    print("H530 ok")
