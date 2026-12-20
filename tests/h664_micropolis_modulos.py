#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H664 (D664) - Micropolis: módulos de ampliación (vías, control de tráfico, agua en el subsuelo, transporte público).

  unidad     en el PC: con los módulos compilados dentro, el motor clásico da las mismas huellas que el original
             (tests/dorado, banco diferencial) y tests/modulos_test.c mide el efecto de cada módulo sobre una ciudad de
             ejemplo (avenidas y rotondas bajan el tráfico, la red de agua sube la población frente a no tenerla, el
             transporte baja el tráfico y sube el valor del suelo), guarda y carga el bloque «MPXT» (secciones con
             etiqueta, versión y longitud; una sección desconocida se salta) y comprueba que el fichero clásico no cambia.
  fuentes    el arte (datos/modulos.png, de la hoja del mantenedor y openTextures, CC BY 4.0) con su atribución en docs/terceros.md y ORIGEM.md,
             la decisión D664 y la ayuda.
  saguios    en QEMU: una ciudad con todos los módulos y el escaparate (--demo-modulos): superficie con avenida, tranvía,
             paradas, semáforos y rotondas (H664-1), la vista del subsuelo con tuberías y metro (H664-2), el diálogo de
             ciudad nueva con los módulos (H664-3) y el prototipo de mapa moderno (H664-4); guarda con módulos y al cargar siguen.

Uso: h664_micropolis_modulos.py [unidad] [fuentes] [saguios]   (sin nada: todo)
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
PAT_MOD = (r"micropolis: modulos (\d+): trafico (\d+), agua (\d+)/(\d+) zonas, lineas bus (\d+) tranvia (\d+) "
           r"metro (\d+), viajes (\d+), mantenimiento (\d+)")


def leer(*r):
    return open(os.path.join(RAIZ, *r), encoding="utf-8").read()


def unidad():
    import h660_micropolis as h660
    h660.unidad()            # paridad clásica bit a bit con los módulos compilados dentro
    out = os.path.join(SAIDA, "h660")
    objs = [os.path.join(out, c[:-2] + ".o") for d in ("core", "ext")
            for c in sorted(os.listdir(os.path.join(F, "src", d))) if c.endswith(".c")]
    exe = os.path.join(out, "modulos_test")
    subprocess.run(["gcc", "-std=c11", "-O1", "-I" + os.path.join(F, "include"), "-o", exe,
                    os.path.join(F, "tests", "modulos_test.c")] + objs + ["-lm"], check=True, env=dict(os.environ))
    r = subprocess.run([exe, os.path.join(D, "datos", "ciudades", "haight.cty"), out], capture_output=True, text=True,
                       timeout=600)
    for linea in r.stdout.splitlines():
        if linea.startswith("    ") or linea.startswith("FALLO"):
            print(linea)
    verificar(r.returncode == 0 and "MODULOS OK" in r.stdout, "modulos_test sin fallos: " + r.stdout[-600:])


def fuentes():
    png = os.path.join(D, "datos", "modulos.png")
    verificar(os.path.isfile(png), "existe datos/modulos.png")
    verificar(os.path.isfile(os.path.join(RAIZ, "tools", "micropolis_modulos_arte.py")), "el generador del arte")
    ter = leer("docs", "terceros.md")
    for t in ("aleanun89", "TopDown Vehicles", "MinZiin", "CC BY 4.0"):
        verificar(t in ter, "docs/terceros.md cita " + t)
    ori = leer("userland", "terceros", "micropolis", "ORIGEM.md")
    verificar("aleanun89" in ori and "MinZiin" in ori, "ORIGEM.md atribuye el arte de los módulos")
    verificar(os.path.isfile(os.path.join(D, "datos", "arte_mantenedor", "servicios_agua_transporte.png")),
              "la hoja fuente del mantenedor")
    verificar("cp $(MPL_DIR)/datos/*.png " in leer("userland", "terceros", "micropolis", "micropolis.mk"),
              "las hojas fuente (datos/arte_mantenedor/) no entran en la imagen")
    verificar("## D664." in leer("docs", "decisoes.md"), "decisión D664")
    ay = leer("rootfs", "ayuda", "micropolis.md")
    verificar("subsuelo" in ay.lower() and "módulos" in ay.lower(), "la ayuda explica los módulos")
    for dirpath, _, nombres in os.walk(os.path.join(F, "src", "ext")):
        for n in nombres:
            t = open(os.path.join(dirpath, n), encoding="utf-8").read()
            verificar("SPDX-License-Identifier" in t, "cabecera SPDX en " + n)
            verificar(not re.search("[Ͱ-ӿ　-鿿]", t), "sin otros alfabetos en " + n)


def saguios():
    from h60_barra_tareas import esperar
    from h660_micropolis import lanzar
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "micropolis")):
        raise FalhaTeste("la imagen no lleva micropolis (make)")
    if not os.path.isfile(os.path.join(APPS_RAIZ, "micropolis", "modulos.png")):
        raise FalhaTeste("la imagen no lleva datos/modulos.png (make)")
    img = imagem_de_teste("h664", ["--vesa", "--apps", APPS_RAIZ])
    fin = r"processo \d+ \(micropolis\) terminou com codigo (\d+)"
    with Maquina("h664", "ide", imagem=img, memoria="256M") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        # 1. todos los módulos sobre una ciudad grande, con el escaparate; se avanza un poco, se guarda y se mide
        marca, r = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --modulos todos --demo-modulos --pasos 2000 "
                          "--frames 1 --guardar /home/micropolis/h664.cty", PAT_MOD, 240)
        s = m.serial()[marca:]
        print("   ", r)
        verificar("guardar /home/micropolis/h664.cty: bien" in s, "se guarda la ciudad con módulos")
        verificar(int(r[0]) & 15 == 15, "los cuatro módulos activos (y los de D666 y D669)")
        verificar(min(int(r[4]), int(r[5]), int(r[6])) >= 1, "el escaparate deja líneas de autobús, tranvía y metro")
        verificar(int(r[2]) > 0, "hay zonas con agua")
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # 2. al cargarla, los módulos siguen (bloque «MPXT» tras los 27120 bytes clásicos)
        marca, r2 = lanzar(m, "--city /home/micropolis/h664.cty --pasos 40 --frames 1", PAT_MOD, 120)
        print("   ", r2)
        verificar(int(r2[0]) == int(r[0]), "la ciudad cargada conserva los módulos")
        verificar(int(r2[8]) == int(r[8]), "y el mismo mantenimiento (%s)" % r2[8])
        verificar(int(r2[2]) > 0, "y al avanzar, las bombas vuelven a dar agua (%s zonas)" % r2[2])
        verificar(int(r2[4]) + int(r2[5]) + int(r2[6]) == int(r[4]) + int(r[5]) + int(r[6]), "y las mismas líneas")
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # 3. capturas: superficie, subsuelo, capa de agua del minimapa y diálogo de ciudad nueva
        marca, _ = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --modulos todos --demo-modulos --zoom 3 "
                          "--velocidad 2", PAT_MOD, 120)
        time.sleep(10)
        m.captura("H664-1-micropolis-modulos-superficie")
        m.tecla("f5", 1.0)
        time.sleep(4)
        m.captura("H664-2-micropolis-modulos-subsuelo")
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # (el diálogo se abre como lo haría el jugador, con Ctrl+N sobre una ciudad ya dibujada)
        marca, _ = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --velocidad 0", r"micropolis: puntuacion", 120)
        time.sleep(10)
        m.tecla("ctrl-n", 1.0)
        time.sleep(4)
        m.captura("H664-3-micropolis-ciudad-nueva")
        m.tecla("esc", 0.5)
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # 4. prototipo del mapa moderno: el atlas redibujado por el mantenedor en lugar del clásico
        marca, _ = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --mapa-moderno --zoom 3 --velocidad 0",
                          r"micropolis: puntuacion", 120)
        time.sleep(10)
        m.captura("H664-4-micropolis-mapa-moderno")
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        s = m.serial()
        verificar("EXCECAO" not in s and "PANICO" not in s, "sin excepciones")


def main():
    pedidas = sys.argv[1:] or ["unidad", "fuentes", "saguios"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H664 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
