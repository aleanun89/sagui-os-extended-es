#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H660 (D660) - Micropolis: simulador de ciudades (GPL-3.0, de Electronic Arts) con el motor en C y un cliente SDL 2 nuevo.

  unidad     en el PC: el banco diferencial del motor (tests/diff_test.c) da las mismas huellas que antes de tocar el motor
             (los ganchos de sprites no cambian el estado: tests/dorado/*.txt) y tests/sprite_test.c (sprites, banderas
             del motor y cola de avisos); tests/vista_pc.c compone el mapa con el arte nuevo (arte.c, vista.c, pintura.c)
             en dos zooms y comprueba que el repintado incremental da lo mismo que pintarlo todo.
  fuentes    licencia (COPYING GPL-3.0 con los términos de EA), ORIGEM.md, datos (atlas, hoja de sprites, 8 escenarios),
             sin el nombre de la marca en el cliente, fila en docs/terceros.md, decisión D660, entrada en Inicio > Juegos y ayuda.
  saguios    en QEMU: avanza una ciudad de ejemplo (central, carretera, cables y zonas) y crece la población; guarda y
             vuelve a cargar; abre el juego con una ciudad grande (capturas H660-1 la ciudad con la capa de valor del suelo
             en el minimapa, H660-2 presupuesto, H660-3 evaluación, H660-6 zoom cercano), un tornado con su sprite (H660-4)
             y carga un escenario (H660-5).

Uso: h660_micropolis.py [unidad] [fuentes] [saguios]   (sin nada: todo)
"""
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, FalhaTeste, RAIZ, APPS_RAIZ, SAIDA  # noqa: E402

D = os.path.join(RAIZ, "userland", "terceros", "micropolis")
F = os.path.join(D, "fuentes")


def leer(*r):
    return open(os.path.join(RAIZ, *r), encoding="utf-8").read()


def unidad():
    out = os.path.join(SAIDA, "h660")
    os.makedirs(out, exist_ok=True)
    env = dict(os.environ)   # las herramientas del PC usan la glibc del anfitrión por CPATH (D191)
    objs = []
    # el motor y los módulos de ampliación (D664: con los módulos apagados, el motor es el original bit a bit)
    for d in ("core", "ext"):
        for c in sorted(os.listdir(os.path.join(F, "src", d))):
            if c.endswith(".c"):
                o = os.path.join(out, c[:-2] + ".o")
                subprocess.run(["gcc", "-std=c11", "-O2", "-Wall", "-Wextra", "-Wno-unused-parameter", "-I" + os.path.join(F, "include"),
                                "-c", os.path.join(F, "src", d, c), "-o", o], check=True, env=env)
                objs.append(o)
    for nombre, args in (("diff_test", []), ("sprite_test", [])):
        exe = os.path.join(out, nombre)
        subprocess.run(["gcc", "-std=c11", "-O1", "-I" + os.path.join(F, "include"), "-o", exe,
                        os.path.join(F, "tests", nombre + ".c")] + objs + ["-lm"], check=True, env=env)
    # el banco carga los escenarios de «../MicropolisCore/res» respecto al directorio de trabajo
    res = os.path.join(SAIDA, "MicropolisCore", "res")
    if not os.path.exists(res):
        os.makedirs(os.path.dirname(res), exist_ok=True)
        os.symlink(os.path.join(D, "datos", "escenarios"), res)
    for semilla in ("12345", "777"):
        r = subprocess.run([os.path.join(out, "diff_test"), semilla], capture_output=True, text=True, cwd=out)
        esperado = open(os.path.join(F, "tests", "dorado", "diff_%s.txt" % semilla), encoding="utf-8").read()
        verificar(r.stdout == esperado, "el banco diferencial da las mismas huellas que el motor sin ganchos (semilla %s)" % semilla)
    r = subprocess.run([os.path.join(out, "sprite_test")], capture_output=True, text=True)
    print("   ", r.stdout.strip().splitlines()[-1])
    verificar(r.returncode == 0 and "SPRITES OK" in r.stdout, "sprite_test sin fallos: " + r.stdout[-300:])
    # el arte nuevo del mapa, sin SDL
    ui = os.path.join(F, "src", "ui")
    exe = os.path.join(out, "vista_pc")
    subprocess.run(["gcc", "-std=gnu11", "-O2", "-Wall", "-Wno-unused-parameter", "-I" + os.path.join(F, "include"), "-o", exe,
                    os.path.join(F, "tests", "vista_pc.c"), os.path.join(ui, "arte.c"), os.path.join(ui, "vista.c"),
                    os.path.join(ui, "pintura.c")] + objs + ["-lm"], check=True, env=env)
    rgba = {}
    for n, f in (("atlas", "micropolis_tiles.png"), ("spr", "sprites.png")):
        rgba[n] = os.path.join(out, n + ".rgba")
        subprocess.run([sys.executable, os.path.join(RAIZ, "tools", "micropolis_rgba.py"), "a-rgba",
                        os.path.join(D, "datos", f), rgba[n]], check=True)
    for ciudad, pasos, zoom, extra in (("haight.cty", 40, 0, []), ("semilla:12345", 200, 4, ["monstruo"])):
        c = ciudad if ciudad.startswith("semilla:") else os.path.join(D, "datos", "ciudades", ciudad)
        sal = os.path.join(out, "vista.rgba")
        r = subprocess.run([exe, rgba["atlas"], rgba["spr"], c, str(pasos), str(zoom), "60", "50", "640", "480", sal] + extra,
                           capture_output=True, text=True, timeout=300)
        print("   ", ciudad, "zoom", zoom, "|", " | ".join(r.stdout.strip().splitlines()))
        verificar(r.returncode == 0, "vista_pc compone %s: %s" % (ciudad, r.stderr[-300:]))
        verificar("incremental igual al completo: si" in r.stdout, "el repintado incremental da lo mismo que el completo (%s)" % ciudad)
        px = open(sal, "rb").read()
        colores = set(px[i:i + 4] for i in range(0, len(px), 4 * 97))
        verificar(len(px) == 640 * 480 * 4 and len(colores) > 200, "la vista tiene dibujo (%d colores muestreados)" % len(colores))


def fuentes():
    for f in ("COPYING", "ORIGEM.md", "LEEME.txt", "micropolis.mk", "datos/micropolis_tiles.png", "datos/sprites.png",
              "plataforma/principal_micropolis.c"):
        verificar(os.path.isfile(os.path.join(D, f)), "existe " + f)
    verificar("GNU GENERAL PUBLIC LICENSE" in leer("userland", "terceros", "micropolis", "COPYING") and "Version 3" in leer("userland", "terceros", "micropolis", "COPYING"), "COPYING es la GPL v3")
    for n in range(1, 9):
        verificar(os.path.getsize(os.path.join(D, "datos", "escenarios", "snro.%d%d%d" % (n, n, n))) == 27120, "escenario %d" % n)
    verificar(len(os.listdir(os.path.join(D, "datos", "ciudades"))) >= 20, "ciudades de ejemplo")
    ori = leer("userland", "terceros", "micropolis", "ORIGEM.md")
    verificar("GPL-3.0" in ori and "SimCity" in ori and "CellEngine" in ori, "ORIGEM.md: licencia, términos de EA y CellEngine")
    for dirpath, _, nombres in os.walk(D):
        for n in nombres:
            verificar(not n.lower().endswith((".exe", ".dll", ".o", ".so")) and "Zone.Identifier" not in n, "sin binarios ni restos: " + n)
    # el cliente no usa la marca
    for dirpath, _, nombres in os.walk(os.path.join(F, "src", "ui")):
        for n in nombres:
            t = open(os.path.join(dirpath, n), encoding="utf-8").read()
            verificar("simcity" not in t.lower(), "sin la marca SimCity en " + n)
            verificar(not re.search("[Ͱ-ӿ　-鿿]", t), "sin otros alfabetos en " + n)
    verificar("micropolis" in leer("docs", "terceros.md").lower(), "fila en docs/terceros.md")
    verificar("## D660." in leer("docs", "decisoes.md"), "decisión D660")
    verificar("/apps/bin/micropolis" in leer("kernel", "gui", "barra.c"), "entrada en Inicio > Juegos")
    verificar(os.path.isfile(os.path.join(RAIZ, "rootfs", "ayuda", "micropolis.md")), "ayuda en rootfs/ayuda")
    verificar("SEM_GPL" in leer("Makefile").split("micropolis.mk")[0][-300:], "no entra en la variante sin GPL")
    for ruta in ("rootfs/ayuda/micropolis.md", "userland/terceros/micropolis/LEEME.txt"):
        t = leer(*ruta.split("/"))
        verificar(not re.search("[Ͱ-ӿ　-鿿]", t), "sin otros alfabetos en " + ruta)


def lanzar(m, args, patron, tiempo=240, rapido=False):
    from h60_barra_tareas import esperar
    import h136_opentyrian as h136
    h136.focar_terminal(m)
    marca = len(m.serial())
    m.digitar("/apps/bin/micropolis " + args, 0.04)
    m.tecla("ret")
    return marca, esperar(m, patron, tiempo, desde=marca)


def saguios():
    from h60_barra_tareas import esperar
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "micropolis")):
        raise FalhaTeste("la imagen no lleva micropolis (make)")
    img = imagem_de_teste("h660", ["--vesa", "--apps", APPS_RAIZ])
    with Maquina("h660", "ide", imagem=img, memoria="256M") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        # 1. ciudad de ejemplo: la población crece con el tiempo; se guarda y se vuelve a cargar
        marca, r = lanzar(m, "--seed 12345 --autoprueba --velocidad 3 --pasos 12000 --frames 1 --guardar /home/micropolis/h660.cty",
                          r"micropolis: puntuacion (-?\d+), clase (\d+), res=(\d+) com=(\d+) ind=(\d+)")
        s = m.serial()[marca:]
        pob = int(re.search(r"poblacion (\d+)", s).group(1))
        print("    población tras 12000 pasos:", pob)
        verificar("guardar /home/micropolis/h660.cty: bien" in s, "se guarda la ciudad en /home/micropolis")
        verificar(pob > 0, "la población crece con zona residencial, carretera y central (%d)" % pob)
        esperar(m, r"sagui:/\$", 120, desde=marca)
        marca, r = lanzar(m, "--city /home/micropolis/h660.cty --frames 1", r"micropolis: puntuacion (-?\d+), clase", 120)
        pob2 = int(re.search(r"poblacion (\d+)", m.serial()[marca:]).group(1))
        verificar(pob2 == pob, "la ciudad cargada tiene la misma población (%d)" % pob2)
        esperar(m, r"sagui:/\$", 120, desde=marca)
        # 2. la interfaz con una ciudad grande: mapa con el arte nuevo, minimapa con la capa de valor del suelo,
        #    presupuesto, evaluación y zoom cercano
        marca, _ = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --capa 8 --velocidad 2", r"micropolis: puntuacion", 120)
        time.sleep(10)
        m.captura("H660-1-micropolis-ciudad")
        m.tecla("f2", 1.0)
        time.sleep(3)
        m.captura("H660-2-micropolis-presupuesto")
        m.tecla("f3", 1.0)
        time.sleep(4)
        m.captura("H660-3-micropolis-evaluacion")
        m.tecla("esc", 0.5)
        m.tecla("esc", 0.5)
        esperar(m, r"micropolis: (\d+) fotogramas por segundo al salir", 120, desde=marca)
        fps = re.findall(r"micropolis: (\d+) fotogramas por segundo al salir", m.serial()[marca:])
        print("    fotogramas por segundo (zoom 32 px):", fps[-1] if fps else "?")
        esperar(m, r"processo \d+ \(micropolis\) terminou com codigo (\d+)", 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        marca, _ = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --zoom 4 --velocidad 2", r"micropolis: puntuacion", 120)
        time.sleep(10)
        m.captura("H660-6-micropolis-zoom-cercano")
        m.tecla("esc", 0.5)
        esperar(m, r"processo \d+ \(micropolis\) terminou com codigo (\d+)", 120, desde=marca)
        fps = re.findall(r"micropolis: (\d+) fotogramas por segundo al salir", m.serial()[marca:])
        print("    fotogramas por segundo (zoom 64 px):", fps[-1] if fps else "?")
        verificar(bool(fps) and int(fps[-1]) > 0, "el cliente dibuja (fotogramas por segundo)")
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # 3. desastres con sprites
        # (el monstruo del original muere al dar el primer paso si nace sobre el agua, RIVER: sprite.cpp, «kill scary
        #  monster»; el motor es el mismo, así que la captura es del tornado sobre una ciudad)
        marca, _ = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --desastre tornado --zoom 3 --velocidad 1",
                          r"micropolis: puntuacion", 120)
        time.sleep(3)
        m.captura("H660-4-micropolis-tornado")
        m.tecla("esc", 0.5)
        esperar(m, r"processo \d+ \(micropolis\) terminou com codigo (\d+)", 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # 4. escenario
        marca, _ = lanzar(m, "--scenario 5 --velocidad 2", r"micropolis: puntuacion", 120)
        time.sleep(6)
        m.captura("H660-5-micropolis-escenario-tokio")
        m.tecla("esc", 0.5)
        esperar(m, r"processo \d+ \(micropolis\) terminou com codigo (\d+)", 120, desde=marca)
        s = m.serial()
        verificar("EXCECAO" not in s and "PANICO" not in s, "sin excepciones")


def main():
    pedidas = sys.argv[1:] or ["unidad", "fuentes", "saguios"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H660 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
