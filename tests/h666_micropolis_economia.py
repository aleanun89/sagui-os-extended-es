#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H666 (D666) - Micropolis: mapas de varios tamaños, impuestos por sector y turismo.

  unidad     en el PC: el motor clásico sigue dando las huellas del original (banco diferencial de h660, con el tamaño
             del mundo ya variable) y tests/economia_test.c comprueba los tamaños (terreno vacío, aleatorio, una ciudad
             que crece en el centro, cabecera «MPXG», guardar y cargar, módulos en un mundo grande), los impuestos por
             sector (recaudación, efecto en la demanda, impuesto medio, guardado) y el turismo (herramienta del hotel,
             atractivo, demanda, plazas, ocupación, tasa hotelera, valor del suelo y guardado).
  fuentes    la decisión D666, la ayuda y las cabeceras de los ficheros nuevos.
  saguios    en QEMU: un mapa vacío enorme (H666-1), una isla grande (H666-2), el diálogo de ciudad nueva con tamaño y
             terreno (H666-3), y una ciudad con turismo e impuestos: hoteles en el mapa (H666-4), la ventana de turismo
             (H666-5) y el presupuesto por sectores (H666-6); se guarda y al cargar conserva hoteles e impuestos.

Uso: h666_micropolis_economia.py [unidad] [fuentes] [saguios]   (sin nada: todo)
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
PAT_TUR = (r"micropolis: turismo: atractivo (\d+), demanda (\d+), plazas (\d+), ocupadas (\d+), hoteles (\d+), "
           r"tasa (\d+), ingreso (\d+)")


def leer(*r):
    return open(os.path.join(RAIZ, *r), encoding="utf-8").read()


def unidad():
    import h660_micropolis as h660
    h660.unidad()            # paridad clásica bit a bit y objetos del motor en SAIDA/h660
    out = os.path.join(SAIDA, "h660")
    objs = [os.path.join(out, c[:-2] + ".o") for d in ("core", "ext")
            for c in sorted(os.listdir(os.path.join(F, "src", d))) if c.endswith(".c")]
    exe = os.path.join(out, "economia_test")
    subprocess.run(["gcc", "-std=c11", "-O1", "-I" + os.path.join(F, "include"), "-o", exe,
                    os.path.join(F, "tests", "economia_test.c")] + objs + ["-lm"], check=True, env=dict(os.environ))
    r = subprocess.run([exe, os.path.join(D, "datos", "ciudades", "haight.cty"), out], capture_output=True, text=True,
                       timeout=900)
    for linea in r.stdout.splitlines():
        if linea.startswith("    ") or linea.startswith("FALLO"):
            print(linea)
    verificar(r.returncode == 0 and "ECONOMIA OK" in r.stdout, "economia_test sin fallos: " + r.stdout[-800:])


def fuentes():
    verificar("## D666." in leer("docs", "decisoes.md"), "decisión D666")
    ay = leer("rootfs", "ayuda", "micropolis.md").lower()
    for t in ("tamaño", "hotel", "tasa hotelera", "impuestos por sector"):
        verificar(t in ay, "la ayuda explica «%s»" % t)
    for n in ("src/ext/mp_ext_turismo.c", "tests/economia_test.c"):
        t = open(os.path.join(F, n), encoding="utf-8").read()
        verificar("SPDX-License-Identifier" in t, "cabecera SPDX en " + n)
        verificar(not re.search("[Ͱ-ӿ　-鿿]", t), "sin otros alfabetos en " + n)


def saguios():
    from h60_barra_tareas import esperar
    from h660_micropolis import lanzar
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "micropolis")):
        raise FalhaTeste("la imagen no lleva micropolis (make)")
    img = imagem_de_teste("h666", ["--vesa", "--apps", APPS_RAIZ])
    fin = r"processo \d+ \(micropolis\) terminou com codigo (\d+)"
    with Maquina("h666", "ide", imagem=img, memoria="256M") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        # 1. mapa vacío enorme (256x208)
        marca, r = lanzar(m, "--mundo 4 --terreno 1 --zoom 0 --velocidad 0", r"micropolis: mundo (\d+)x(\d+)", 120)
        verificar(r == ("256", "208"), "mundo enorme de 256x208 (%sx%s)" % r)
        time.sleep(8)
        m.captura("H666-1-micropolis-mapa-vacio-enorme")
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # 2. isla grande (160x128)
        marca, r = lanzar(m, "--mundo 2 --terreno 5 --seed 777 --zoom 0 --velocidad 0", r"micropolis: mundo (\d+)x(\d+)", 120)
        verificar(r == ("160", "128"), "mundo grande de 160x128 (%sx%s)" % r)
        time.sleep(16)
        m.captura("H666-2-micropolis-isla-grande")
        # 3. el diálogo de ciudad nueva (Ctrl+N, como el jugador)
        m.tecla("ctrl-n", 1.0)
        time.sleep(4)
        m.captura("H666-3-micropolis-ciudad-nueva-tamano")
        m.tecla("esc", 0.5)
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # 4. turismo e impuestos: hoteles de muestra, se avanza, se guarda
        marca, r = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --modulos impuestos,turismo --demo-turismo "
                          "--pasos 3000 --frames 1 --guardar /home/micropolis/h666.cty", PAT_TUR, 300)
        s = m.serial()[marca:]
        print("   ", r)
        verificar("guardar /home/micropolis/h666.cty: bien" in s, "se guarda la ciudad con turismo")
        verificar(int(r[4]) >= 3 and int(r[2]) > 0 and int(r[3]) > 0, "hoteles con plazas y clientes")
        verificar(int(r[6]) > 0, "la tasa hotelera recauda (%s $/año)" % r[6])
        verificar(re.search(r"micropolis: impuestos residencial \d+ comercial \d+ industrial \d+", s), "impuestos por sector")
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # 5. al cargarla siguen los hoteles; capturas del mapa, la ventana de turismo y el presupuesto
        marca, r2 = lanzar(m, "--city /home/micropolis/h666.cty --demo-turismo --zoom 3 --velocidad 0", PAT_TUR, 120)
        print("   ", r2)
        verificar(int(r2[4]) == int(r[4]), "la ciudad cargada conserva los hoteles (%s)" % r2[4])
        time.sleep(8)
        m.captura("H666-4-micropolis-hoteles")
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        marca, _ = lanzar(m, "--city /home/micropolis/h666.cty --ventana 9 --velocidad 0", PAT_TUR, 120)
        time.sleep(8)
        m.captura("H666-5-micropolis-turismo")
        m.tecla("esc", 0.5)
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        marca, _ = lanzar(m, "--city /home/micropolis/h666.cty --ventana 1 --velocidad 0", PAT_TUR, 120)
        time.sleep(8)
        m.captura("H666-6-micropolis-presupuesto-sectores")
        m.tecla("esc", 0.5)
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        s = m.serial()
        verificar("EXCECAO" not in s and "PANICO" not in s, "sin excepciones")


def main():
    pedidas = sys.argv[1:] or ["unidad", "fuentes", "saguios"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H666 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
