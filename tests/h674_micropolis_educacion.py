#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H674 (D674) - Micropolis: módulo de educación, aparcamientos y el pixel art del mantenedor para los edificios nuevos, los
hoteles y la central solar.

  unidad     en el PC: la paridad clásica (h660, con los módulos nuevos compilados dentro) y fuentes/tests/educacion_test.c:
             colocar (calle y corriente, tamaño, coste, mantenimiento, derribo y fuego, guardar y cargar), sin el módulo no
             hay colegios, efectos medidos con 6 semillas (población, valor del suelo, educación media, humo), aparcamiento
             (la mitad del tráfico por viaje), pistas y turismo, válvula industrial.
  fuentes    el arte generado (educacion.png de 1024x320) y su script, la procedencia (terceros.md, ORIGEM.md), la decisión,
             la ayuda y las traducciones completas.
  saguios    en QEMU: todos los módulos con la demo de educación; se avanza, se guarda y se carga con los mismos edificios;
             capturas H674-1 (superficie con los edificios, hoteles y aparcamientos), H674-2 (capa Educación del minimapa) y
             H674-3 (ciudad nueva con los módulos nuevos). Datos libres: la ciudad de ejemplo y el arte CC BY 4.0.

Uso: h674_micropolis_educacion.py [unidad] [fuentes] [pulido] [saguios]   (sin nada: todo)
"""
import os
import re
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, FalhaTeste, RAIZ, APPS_RAIZ, SAIDA  # noqa: E402

D = os.path.join(RAIZ, "userland", "terceros", "micropolis")
F = os.path.join(D, "fuentes")
PAT_EDU = (r"micropolis: educacion: edificios (\d+), funcionan (\d+), indice (\d+), cobertura (\d+)/(\d+)/(\d+)/(\d+), "
           r"aparcamientos (\d+), mantenimiento (\d+)")
CAPA_EDUCACION = 15     # 10 clásicas + vías, agua, transporte, hoteles, solar y luego educación


def leer(*r):
    return open(os.path.join(RAIZ, *r), encoding="utf-8").read()


def unidad():
    import h660_micropolis as h660
    h660.unidad()            # paridad clásica bit a bit con los módulos nuevos compilados dentro; objetos en SAIDA/h660
    out = os.path.join(SAIDA, "h660")
    objs = [os.path.join(out, c[:-2] + ".o") for d in ("core", "ext")
            for c in sorted(os.listdir(os.path.join(F, "src", d))) if c.endswith(".c")]
    exe = os.path.join(out, "educacion_test")
    subprocess.run(["gcc", "-std=c11", "-O1", "-Wall", "-I" + os.path.join(F, "include"), "-o", exe,
                    os.path.join(F, "tests", "educacion_test.c")] + objs + ["-lm"], check=True, env=dict(os.environ))
    r = subprocess.run([exe, os.path.join(D, "datos", "ciudades", "haight.cty"), out], capture_output=True, text=True,
                       timeout=600)
    for linea in r.stdout.splitlines():
        print("   ", linea)
    verificar(r.returncode == 0 and "EDUCACION OK" in r.stdout, "educacion_test sin fallos")


def medida_png(ruta):
    with open(ruta, "rb") as f:
        cab = f.read(24)
    verificar(cab[:8] == b"\x89PNG\r\n\x1a\n", "%s es un PNG" % os.path.basename(ruta))
    return struct.unpack(">II", cab[16:24])


def fuentes():
    png = os.path.join(D, "datos", "educacion.png")
    verificar(medida_png(png) == (1024, 320), "educacion.png mide 1024x320")
    for h in ("solar_hoteles_aparcamientos.png", "educacion_deportes.png"):
        verificar(os.path.isfile(os.path.join(D, "datos", "arte_mantenedor", h)), "la hoja fuente %s está" % h)
    script = leer("tools", "micropolis_educacion_arte.py")
    verificar("SPDX-License-Identifier" in script, "el script del arte lleva SPDX")
    ter = leer("docs", "terceros.md")
    org = leer("userland", "terceros", "micropolis", "ORIGEM.md")
    for t in ("educacion.png", "solar_hoteles_aparcamientos.png", "educacion_deportes.png"):
        verificar(t in ter and t in org, "terceros.md y ORIGEM.md citan " + t)
    verificar("CC BY 4.0" in org and "D674" in ter, "con la licencia CC BY 4.0 y la decisión")
    verificar("## D674." in leer("docs", "decisoes.md"), "decisión D674")
    ay = leer("rootfs", "ayuda", "micropolis.md").lower()
    for t in ("colegio", "instituto", "universidad", "biblioteca", "pistas deportivas", "aparcamiento", "educación media",
              "industria limpia", "nueve módulos"):
        verificar(t in ay, "la ayuda explica «%s»" % t)
    for n in ("src/ext/mp_ext_educacion.c", "tests/educacion_test.c"):
        t = open(os.path.join(F, n), encoding="utf-8").read()
        verificar("SPDX-License-Identifier" in t, "cabecera SPDX en " + n)
        verificar(not re.search("[Ͱ-ӿ　-鿿]", t), "sin otros alfabetos en " + n)
    r = subprocess.run([sys.executable, os.path.join(RAIZ, "tools", "micropolis_idiomas.py"), "comprobar"],
                       capture_output=True, text=True)
    verificar(r.returncode == 0, "las traducciones están completas")
    for c in ("en", "pt", "fr", "it"):
        po = leer("userland", "terceros", "micropolis", "idiomas", c + ".po")
        verificar('msgid "Pistas deportivas"' in po, "%s.po lleva los textos de la educación" % c)


def pulido():
    """D674b: rutas de las líneas por la red, tilde de las mayúsculas, demanda coherente y aviso de educación concreto."""
    mod = leer("userland", "terceros", "micropolis", "fuentes", "src", "ui", "modulos.c")
    verificar("ruta_linea" in mod and "tramo(a, vista" not in mod, "las líneas se dibujan por su ruta, no en L entre paradas")
    tr = leer("userland", "terceros", "micropolis", "fuentes", "src", "ext", "mp_ext_transporte.c")
    verificar("ruta_tramo" in tr, "la ruta se calcula por la red del modo")
    tex = leer("userland", "terceros", "micropolis", "fuentes", "src", "ui", "texto.c")
    pan = leer("userland", "terceros", "micropolis", "fuentes", "src", "ui", "paneles.c")
    verificar("ui_texto_mayus" in tex and "ui_texto_mayus(a, a->f_xs, TR(herr_grupos" in pan,
              "los títulos de grupo dibujan la tilde (EDUCACIÓN)")
    verificar("sim->res_pop" not in pan.split("/* demanda */")[1].split("/* D674b: población")[0],
              "el panel DEMANDA ya no mezcla la población con las barras")
    edu = leer("userland", "terceros", "micropolis", "fuentes", "src", "ext", "mp_ext_educacion.c")
    verificar("MPX_AV_EDU_BAJA, -1, -1, e->edu_indice | (falta + 1) << 8" in edu, "el aviso de educación dice qué construir")
    for c in ("en", "pt", "fr", "it"):
        po = leer("userland", "terceros", "micropolis", "idiomas", c + ".po")
        for t in ("construye un colegio en los barrios sin escuela", "faltan institutos, construye uno",
                  "una biblioteca es barata y sube la educación", "una universidad subiría la educación"):
            verificar('msgid "Educación media baja (%%d): %s"\nmsgstr "' % t in po and
                      'msgid "Educación media baja (%%d): %s"\nmsgstr ""' % t not in po, "%s.po traduce «%s»" % (c, t))
    verificar("D674b" in leer("docs", "decisoes.md"), "addenda D674b en decisoes.md")
    verificar("POBLACIÓN POR ZONA" in pan and "sim->censo_res * 20, sim->censo_com * 160, sim->censo_ind * 160" in pan,
              "tarjeta de población por zona en habitantes equivalentes (res*20, com y ind*160, como el total)")
    verificar("evaluar_ciudad" in pan and "mp_censo_parcial" in pan and "mp_poblacion_censada(sim)" in pan,
              "la evaluación espera al censo completo y la barra superior usa la copia del censo")
    verificar("((l % 3) - 1) * g" in mod, "las líneas que comparten calle se desplazan")
    for c in ("en", "pt", "fr", "it"):
        po = leer("userland", "terceros", "micropolis", "idiomas", c + ".po")
        verificar('msgid "POBLACIÓN POR ZONA"\nmsgstr ""' not in po and 'msgid "POBLACIÓN POR ZONA"' in po,
                  "%s.po traduce la población por zona" % c)


def saguios():
    from h60_barra_tareas import esperar
    from h660_micropolis import lanzar
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "micropolis")):
        raise FalhaTeste("la imagen no lleva micropolis (make)")
    if not os.path.isfile(os.path.join(APPS_RAIZ, "micropolis", "educacion.png")):
        raise FalhaTeste("la imagen no lleva educacion.png (make)")
    img = imagem_de_teste("h674", ["--vesa", "--apps", APPS_RAIZ])
    fin = r"processo \d+ \(micropolis\) terminou com codigo (\d+)"
    with Maquina("h674", "ide", imagem=img, memoria="256M") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        # 1. la demo pone los edificios; se avanza, se guarda y se miden
        marca, r = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --modulos todos --demo-educacion --pasos 600 "
                          "--frames 1 --sin-musica --guardar /home/micropolis/h674.cty", PAT_EDU, 300)
        s = m.serial()[marca:]
        print("   ", r)
        d = re.search(r"micropolis: demo de educacion en \((\d+),(\d+)\): (\d+) edificios, (\d+) aparcamientos", s)
        verificar(d is not None, "la demo pone los edificios de educación")
        print("   ", d.group(0))
        verificar(int(d.group(3)) >= 5, "al menos cinco edificios de educación (%s)" % d.group(3))
        verificar(int(d.group(4)) >= 1, "y algún aparcamiento (%s)" % d.group(4))
        verificar("guardar /home/micropolis/h674.cty: bien" in s, "se guarda la ciudad")
        n, funcionan, indice, mant = int(r[0]), int(r[1]), int(r[2]), int(r[8])
        verificar(n == int(d.group(3)) + int(d.group(4)), "edificios contados (%d)" % n)
        verificar(funcionan >= 1, "funcionan con calle y corriente (%d de %d)" % (funcionan, n))
        verificar(indice > 0, "la educación media sube (%d)" % indice)
        verificar(mant > 0, "con mantenimiento anual (%d)" % mant)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # al cargarla siguen los mismos edificios (secciones EDUC y APAR del bloque MPXT)
        marca, r2 = lanzar(m, "--city /home/micropolis/h674.cty --pasos 40 --frames 1 --sin-musica", PAT_EDU, 120)
        print("   ", r2)
        verificar(int(r2[0]) == n and int(r2[7]) == int(r[7]), "al cargarla siguen los edificios y los aparcamientos")
        verificar(int(r2[8]) == mant, "y el mismo mantenimiento (%s)" % r2[8])
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # 2. capturas: superficie con el arte nuevo (con hoteles de muestra), la capa Educación y la ciudad nueva
        marca, _ = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --modulos todos --demo-turismo --demo-educacion "
                          "--zoom 3 --velocidad 1 --sin-musica", PAT_EDU, 120)
        time.sleep(10)
        m.captura("H674-1-micropolis-educacion-superficie")
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        marca, _ = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --modulos todos --demo-educacion --zoom 1 "
                          "--velocidad 1 --sin-musica --capa %d" % CAPA_EDUCACION, PAT_EDU, 120)
        time.sleep(10)
        m.captura("H674-2-micropolis-capa-educacion")
        m.tecla("ctrl-n", 1.0)
        time.sleep(4)
        m.captura("H674-3-micropolis-ciudad-nueva-modulos")
        m.tecla("esc", 0.5)
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        # 3. D674b: la tarjeta POBLACIÓN POR ZONA en la ventana pequeña, con módulos y sin ellos
        for nombre, extra in (("H674-4-micropolis-ventana-pequena-modulos", "--modulos todos "),
                              ("H674-5-micropolis-ventana-pequena-clasico", "")):
            esperar(m, r"sagui:/\$", 60, desde=marca)
            marca, _ = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty %s--size 800x600 --velocidad 0 --sin-musica" % extra,
                              r"micropolis: mundo", 120)
            time.sleep(8)
            m.captura(nombre)
            m.tecla("esc", 0.5)
            esperar(m, fin, 120, desde=marca)
        s = m.serial()
        verificar("EXCECAO" not in s and "PANICO" not in s, "sin excepciones")


def main():
    pedidas = sys.argv[1:] or ["unidad", "fuentes", "pulido", "saguios"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H674 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
