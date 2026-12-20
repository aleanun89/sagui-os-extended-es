#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H669 (D669) - Micropolis: lo del subsuelo con presencia en la superficie, avisos y consejos, destinos del
transporte público, centrales solares y música de fondo.

  unidad     en el PC: la paridad clásica (h660, con los módulos nuevos compilados dentro) y
             fuentes/tests/mejoras_test.c: bomba, depósito, depuradora y estación ocupan su casilla en la superficie
             (no se construye encima, la excavadora y el fuego las quitan con aviso, sin calle no funcionan, las de un
             fichero anterior se adoptan), los viajes solo van en metro si la línea lleva a su destino, la central
             solar (3x3, alimenta una zona sin centrales clásicas, según la estación, derribo y fuego, se guarda) y los
             avisos y consejos. Además, los seis MIDI se leen con el sintetizador de la libsagui.
  fuentes    la música con sus créditos (dominio público, ninguna NC/ND), docs/terceros.md, la decisión D669 y la ayuda.
  saguios    en QEMU (con tarjeta de sonido AC97): todos los módulos con el escaparate (bombas, depósito, depuradora y
             estaciones en la superficie y una central solar) en H669-1, el subsuelo en H669-2, los Ajustes con la
             música en H669-3; suena una pieza; se guarda y se carga con la central solar.

Uso: h669_micropolis_mejoras.py [unidad] [fuentes] [saguios]   (sin nada: todo)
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
MUS = os.path.join(D, "datos", "musica")
PAT_SOLAR = r"micropolis: solar: centrales (\d+), produccion (\d+)"


def leer(*r):
    return open(os.path.join(RAIZ, *r), encoding="utf-8").read()


def piezas():
    return [l.strip() for l in open(os.path.join(MUS, "lista.txt"), encoding="utf-8")
            if l.strip() and not l.startswith("#")]


def unidad():
    import h660_micropolis as h660
    h660.unidad()            # paridad clásica bit a bit con los módulos nuevos compilados dentro; objetos en SAIDA/h660
    out = os.path.join(SAIDA, "h660")
    objs = [os.path.join(out, c[:-2] + ".o") for d in ("core", "ext")
            for c in sorted(os.listdir(os.path.join(F, "src", d))) if c.endswith(".c")]
    exe = os.path.join(out, "mejoras_test")
    subprocess.run(["gcc", "-std=c11", "-O1", "-Wall", "-I" + os.path.join(F, "include"), "-o", exe,
                    os.path.join(F, "tests", "mejoras_test.c")] + objs + ["-lm"], check=True, env=dict(os.environ))
    r = subprocess.run([exe, os.path.join(D, "datos", "ciudades", "haight.cty"), out], capture_output=True, text=True,
                       timeout=300)
    for linea in r.stdout.splitlines():
        print("   ", linea)
    verificar(r.returncode == 0 and "MEJORAS OK" in r.stdout, "mejoras_test sin fallos")
    # los MIDI, con el mismo sintetizador que el juego (compilado en el anfitrión)
    deco = os.path.join(out, "audio_decodificar")
    fuentes = ["tools/audio_decodificar.c"] + ["userland/libsagui/" + f for f in
                                               ("audio_formato.c", "audio_midi.c", "audio_adpcm.c", "audio_flac.c",
                                                "audio_mp3.c", "audio_mp3_tabelas.c")]
    subprocess.run(["gcc", "-O2", "-DAUDIO_HOST", "-Itools", "-Iuserland/inc", "-Iuserland/libsagui", "-o", deco] + fuentes,
                   cwd=RAIZ, check=True)
    lista = piezas()
    verificar(4 <= len(lista) <= 8, "entre 4 y 8 piezas en lista.txt (%d)" % len(lista))
    total = 0
    for p in lista:
        ruta = os.path.join(MUS, p)
        total += os.path.getsize(ruta)
        r = subprocess.run([deco, ruta], capture_output=True, timeout=120)
        info = r.stderr.decode("latin-1").splitlines()[0] if r.stderr else ""
        m = re.search(r"MIDI \(formato \d\).* (\d+) ms", info)
        verificar(m is not None and 60000 <= int(m.group(1)) <= 400000, "%s se sintetiza (%s ms)" % (p, m and m.group(1)))
    verificar(total < 200 * 1024, "la música ocupa poco (%d bytes)" % total)


def fuentes():
    cred = open(os.path.join(MUS, "CREDITOS.txt"), encoding="utf-8").read()
    ter = leer("docs", "terceros.md")
    for p in piezas():
        verificar(p in cred, "CREDITOS.txt cita " + p)
        verificar(p in ter, "docs/terceros.md cita " + p)
    for t in ("Mutopia", "Public Domain", "Satie", "Joplin"):
        verificar(t in cred, "los créditos dicen " + t)
    # cada pieza lleva su línea «Licencia:»; ninguna puede ser NC ni ND
    lic = re.findall(r"Licencia: *(.*)", cred)
    verificar(len(lic) == len(piezas()), "cada pieza dice su licencia (%d)" % len(lic))
    verificar(all(not re.search(r"\bNC\b|\bND\b|NoDerivs|NonCommercial", l) for l in lic),
              "ninguna pieza es NC ni ND")
    verificar("## D669." in leer("docs", "decisoes.md"), "decisión D669")
    ay = leer("rootfs", "ayuda", "micropolis.md").lower()
    for t in ("central solar", "música", "calle al lado"):
        verificar(t in ay, "la ayuda explica «%s»" % t)
    verificar("datos/musica/*" in leer("userland", "terceros", "micropolis", "micropolis.mk"), "la música entra en la imagen")
    for n in ("src/ext/mp_ext_solar.c", "src/ext/mp_ext_superficie.c", "src/ui/musica.c", "tests/mejoras_test.c"):
        t = open(os.path.join(F, n), encoding="utf-8").read()
        verificar("SPDX-License-Identifier" in t, "cabecera SPDX en " + n)
        verificar(not re.search("[\u0370-\u04ff\u3000-\u9fff]", t), "sin otros alfabetos en " + n)


def saguios():
    from h60_barra_tareas import esperar
    from h660_micropolis import lanzar
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "micropolis")):
        raise FalhaTeste("la imagen no lleva micropolis (make)")
    if not os.path.isfile(os.path.join(APPS_RAIZ, "micropolis", "musica", "lista.txt")):
        raise FalhaTeste("la imagen no lleva la música de Micropolis (make)")
    img = imagem_de_teste("h669", ["--vesa", "--apps", APPS_RAIZ])
    fin = r"processo \d+ \(micropolis\) terminou com codigo (\d+)"
    with Maquina("h669", "ide", imagem=img, memoria="256M", som="ac97") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        # 1. escaparate con todos los módulos; se avanza, se guarda y se mide la central solar
        marca, r = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --modulos todos --demo-modulos --pasos 600 "
                          "--frames 1 --sin-musica --guardar /home/micropolis/h669.cty", PAT_SOLAR, 240)
        s = m.serial()[marca:]
        print("   ", r)
        verificar("guardar /home/micropolis/h669.cty: bien" in s, "se guarda la ciudad")
        verificar(int(r[0]) == 1 and int(r[1]) > 0, "el escaparate pone una central solar que produce (%s)" % r[1])
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        marca, r2 = lanzar(m, "--city /home/micropolis/h669.cty --pasos 40 --frames 1 --sin-musica", PAT_SOLAR, 120)
        verificar(int(r2[0]) == 1, "al cargarla sigue la central solar")
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        # 2. capturas (datos sintéticos: la ciudad de ejemplo de Micropolis, GPL) y la música
        marca, _ = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --modulos todos --demo-modulos --zoom 2 "
                          "--velocidad 1", PAT_SOLAR, 120)
        r3 = esperar(m, r"micropolis: musica (\S+\.mid)", 60, desde=marca)
        verificar(r3 in piezas(), "suena una pieza de la lista (%s)" % r3)
        time.sleep(8)
        m.captura("H669-1-micropolis-superficie-solar")
        m.tecla("f5", 1.0)
        time.sleep(4)
        m.captura("H669-2-micropolis-subsuelo")
        m.tecla("esc", 0.5)
        esperar(m, fin, 120, desde=marca)
        esperar(m, r"sagui:/\$", 60, desde=marca)
        marca, _ = lanzar(m, "--city /apps/micropolis/ciudades/haight.cty --modulos todos --velocidad 0 --ventana 7",
                          r"micropolis: puntuacion", 120)
        time.sleep(8)
        m.captura("H669-3-micropolis-ajustes-musica")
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
    print("H669 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
