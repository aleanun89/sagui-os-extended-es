#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H680 - OpenRCT2 dibuja a una resolución menor y la SDL la escala (D682).

OpenRCT2 (D671) pinta con la CPU en un búfer de 8 bits del tamaño de la ventana dividido por la escala
(window_scale de config.ini; en el juego, Opciones > Pantalla > Escala). En los equipos antiguos conviene
dibujar menos píxeles: con escala 2, un cuarto. Esta prueba mide el coste de cada fase por fotograma y comprueba
que la escala funciona (que el lienzo del juego es menor que la pantalla y que la imagen se ve).

Partes (por defecto «unidad» y «fisico»; «medir» solo a mano):
  unidad   sin QEMU: la lógica de escala de la SDL (libsdl2/escala.h) y las reglas de la escala por defecto, con
           tests/h680_unidad.c compilado con el gcc del PC.
  fisico   QEMU + datos de RCT2 (privados: input_share/games/RCT2, solo se lee; si faltan, se salta): arranca OpenRCT2
           a 1024x768 en pantalla completa con escala 2 y comprueba en la serie que el lienzo es de 512x384, que la
           ventana del sistema es de 1024x768, que el juego dibuja y avanza, y que la fase «copiar» no domina.
           La captura queda en build/testes (nunca en docs/capturas: lleva datos comerciales).
  medir    la matriz de mediciones (resolución x escala x movimiento), con las cifras de la D682. Uso:
           h680_openrct2_escala.py medir 1024x768 2 [ventana|completa] [quieto|mover]
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
from qemu import Maquina, verificar, imagem_de_teste, SAIDA, BUILD, APPS_RAIZ  # noqa: E402

KVM = os.environ.get("SAGUI_KVM") == "1"
RCT2 = os.environ.get("RCT2_DATOS", "/home/aanun/SO/sagui-os-main/input_share/games/RCT2")
ESCENARIO = os.environ.get("RCT2_ESCENARIO", "Africa - Oasis.SC6")


def jogos_rct2(ini):
    """Copia temporal (en build/, fuera de git) de lo que OpenRCT2 necesita de RCT2 (sin la música: 380 MB), con el
    escenario como /jogos/prueba.sc6 y /jogos/orct/config.ini (la carpeta del usuario: --user-data-path)."""
    d = tempfile.mkdtemp(prefix="h680-rct2-", dir=SAIDA if os.path.isdir(SAIDA) else None)
    r = os.path.join(d, "RCT2")
    os.makedirs(os.path.join(r, "Data"))
    for f in os.listdir(os.path.join(RCT2, "Data")):
        if re.fullmatch(r"css\d+\.dat", f, re.I) and f.lower() != "css1.dat":
            continue
        shutil.copy(os.path.join(RCT2, "Data", f), os.path.join(r, "Data", f))
    for sub in ("ObjData", "Scenarios", "Tracks"):
        shutil.copytree(os.path.join(RCT2, sub), os.path.join(r, sub))
    shutil.copy(os.path.join(RCT2, "Scenarios", ESCENARIO), os.path.join(d, "prueba.sc6"))
    os.makedirs(os.path.join(d, "orct"))
    with open(os.path.join(d, "orct", "config.ini"), "w") as f:
        f.write(ini)
    return d


def config_ini(ancho, alto, escala, completa, extra=""):
    return ("[general]\nwindow_width = %d\nwindow_height = %d\nwindow_scale = %s\nfullscreen_mode = %d\n"
            "infer_display_dpi = false\nuncap_fps = true\nuse_vsync = false\ngame_path = \"/jogos/RCT2\"\n%s" %
            (ancho, alto, escala, 1 if completa else 0, extra))


def medir(res, escala, completa, mover, ini_extra="", entorno="", segundos=22, captura=None):
    # repintar: SAGUI_ORCT_REDIBUJAR=1, el motor repinta la pantalla entera en cada fotograma (la imagen no cambia);
    # desplazar: SAGUI_ORCT_DESPLAZAR=1, la vista se mueve en cada fotograma (la imagen cambia entera; el caso real)
    if mover == "repintar":
        entorno = "SAGUI_ORCT_REDIBUJAR=1 " + entorno
    elif mover == "desplazar":
        entorno = "SAGUI_ORCT_DESPLAZAR=1 " + entorno
    """Arranca OpenRCT2 con esa resolución de pantalla y escala y devuelve las líneas de la serie."""
    from h60_barra_tareas import esperar
    import h136_opentyrian as h136
    ancho, alto = [int(x) for x in res.split("x")]
    jogos = jogos_rct2(config_ini(ancho, alto, escala, completa, ini_extra))
    lento = 1 if KVM else 6
    try:
        img = imagem_de_teste("", ["--vesa", "--apps", APPS_RAIZ, "--jogos", jogos, "--jogos-mb", "320"])
        with Maquina("h680-orct", "ide", imagem=img, memoria="1024M") as m:
            esperar(m, r"sagui:/\$", 150)
            time.sleep(4)
            h136.focar_terminal(m)
            if res != "1024x768":   # cambio de resolución en caliente (la lista del VBE no trae 1360x768 ni 1920x1080)
                m.digitar("pantalla %s" % res, 0.04)
                m.tecla("ret")
                time.sleep(5)
                h136.focar_terminal(m)
            marca = len(m.serial())
            m.digitar("%s/apps/bin/openrct2 /jogos/prueba.sc6 --user-data-path=/jogos/orct" % entorno, 0.04)
            m.tecla("ret")
            esperar(m, r"\[OPENRCT2\] (parque cargado|pantalla de titulo)|\(openrct2\) terminou|\[SDL2\] mensaje",
                    300 * lento, desde=marca)
            esperar(m, r"\[OPENRCT2\] estado fps=\d+", 60 * lento, desde=marca)
            time.sleep(3)
            m.mouse_para(ancho // 2, alto // 2)
            time.sleep(segundos)
            s = m.serial()[marca:].replace("\r", "")
            if captura:
                print("    captura (privada): %s" % m.captura(captura, guardar=False))
            return s
    finally:
        shutil.rmtree(jogos, ignore_errors=True)


def resumen(s):
    """Último «estado» y sus fases, y el lienzo/ventana de la SDL."""
    est = re.findall(r"\[OPENRCT2\] estado fps=(\d+) tics=(\d+)", s)
    fas = re.findall(r"\[OPENRCT2\] fase us/fotograma: pintar=(\d+) conv=(\d+) copiar=(\d+) presentar=(\d+)", s)
    esc = re.findall(r"\[SDL2\] escala: lienzo (\d+)x(\d+) en ventana (\d+)x(\d+) -> (\d+)x(\d+)", s)
    sdl = re.findall(r"\[SDL2\] cuadro: juego (\d+) us, paleta (\d+) us, escalado (\d+) us, presentar (\d+) us, fps (\d+)", s)
    return est, fas, esc, sdl


def mostrar(titulo, s):
    est, fas, esc, sdl = resumen(s)
    print("  %s" % titulo)
    for l in s.split("\n"):
        if "[SDL2] ventana" in l or "[SDL2] escala" in l or "pantalla completa" in l:
            print("    %s" % l.strip()[:150])
    if est:
        print("    fps=%s tics=%s" % est[-1])
    if fas:
        f = [int(x) for x in fas[-1]]
        print("    us/fotograma: pintar=%d conv=%d copiar=%d presentar=%d  (suma %d)" % (*f, sum(f)))
    if sdl:
        print("    SDL: %s" % (sdl[-1],))


def unidad():
    """La cuenta de la escala (SDL y por defecto) con el g++ del PC."""
    d = tempfile.mkdtemp(prefix="h680-", dir=SAIDA if os.path.isdir(SAIDA) else None)
    exe = os.path.join(d, "unidad")
    env = dict(os.environ)
    env.pop("CPATH", None)
    r = subprocess.run(["g++", "-std=gnu++20", "-O1", "-Wall", "-Wextra", "-o", exe,
                        os.path.join(RAIZ, "tests", "h680_unidad.cpp")], capture_output=True, text=True, env=env)
    if r.returncode != 0 or r.stderr.strip():
        print(r.stderr[-2000:])
    verificar(r.returncode == 0 and not r.stderr.strip(), "[PC] h680_unidad.cpp compila sin avisos")
    r = subprocess.run([exe], capture_output=True, text=True, timeout=60)
    print("    " + (r.stdout.strip().replace("\n", "\n    ")))
    verificar(r.returncode == 0 and "todo bien" in r.stdout, "[PC] la cuenta de la escala y la escala por defecto")
    shutil.rmtree(d, ignore_errors=True)


def captura_ppm(m, nombre):
    """Captura de la pantalla en build/testes (P6, sin convertir): (ancho, alto, bytes RGB). Datos de RCT2: nunca a git."""
    ppm = os.path.join(SAIDA, "h680-%s.ppm" % nombre)
    m.monitor("screendump %s" % ppm)
    for _ in range(50):
        if os.path.exists(ppm) and os.path.getsize(ppm) > 0:
            break
        time.sleep(0.1)
    time.sleep(0.3)
    with open(ppm, "rb") as f:
        datos = f.read()
    os.remove(ppm)
    m_ = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255\s", datos)
    return int(m_.group(1)), int(m_.group(2)), datos[m_.end():]


def analizar(ancho, alto, rgb):
    """(fracción de píxeles que no son negros, fracción de bloques de 2x2 de un solo color)."""
    negro = sum(1 for i in range(0, len(rgb), 3) if rgb[i] + rgb[i + 1] + rgb[i + 2] > 24)
    uni = tot = 0
    for y in range(0, alto - 1, 2):
        r0 = rgb[y * ancho * 3:(y + 1) * ancho * 3]
        r1 = rgb[(y + 1) * ancho * 3:(y + 2) * ancho * 3]
        for x in range(0, ancho - 1, 2):
            p = r0[x * 3:x * 3 + 3]
            tot += 1
            if p == r0[x * 3 + 3:x * 3 + 6] and p == r1[x * 3:x * 3 + 3] and p == r1[x * 3 + 3:x * 3 + 6]:
                uni += 1
    return negro / float(ancho * alto), uni / float(tot)


def una_prueba(res, escala, completa, extra="", sin_config=False, cerrar=None):
    """Una pasada: devuelve (serie, captura analizada). sin_config: sin config.ini (la escala sale de la máquina)."""
    from h60_barra_tareas import esperar
    import h136_opentyrian as h136
    ancho, alto = [int(x) for x in res.split("x")]
    ini = "" if sin_config else config_ini(ancho, alto, escala, completa)
    jogos = jogos_rct2(ini)
    if sin_config:
        os.remove(os.path.join(jogos, "orct", "config.ini"))
    lento = 1 if KVM else 6
    try:
        img = imagem_de_teste("", ["--vesa", "--apps", APPS_RAIZ, "--jogos", jogos, "--jogos-mb", "320"])
        with Maquina("h680-orct", "ide", imagem=img, memoria="1024M") as m:
            esperar(m, r"sagui:/\$", 150)
            time.sleep(4)
            h136.focar_terminal(m)
            marca = len(m.serial())
            m.digitar("%s/apps/bin/openrct2 /jogos/prueba.sc6 --user-data-path=/jogos/orct" % extra, 0.04)
            m.tecla("ret")
            esperar(m, r"\[OPENRCT2\] (parque cargado|pantalla de titulo)|\(openrct2\) terminou|\[SDL2\] mensaje",
                    300 * lento, desde=marca)
            esperar(m, r"\[OPENRCT2\] estado fps=\d+", 60 * lento, desde=marca)
            m.mouse_para(ancho // 2, alto // 2)
            # la primera línea de «fase» incluye la carga del parque: se espera a la segunda
            fin = time.time() + 90 * lento
            while len(re.findall(r"\[OPENRCT2\] fase us/fotograma", m.serial()[marca:])) < 2:
                if time.time() >= fin:
                    raise AssertionError("OpenRCT2 no da dos líneas de fases por fotograma")
                time.sleep(0.5)
            time.sleep(2)
            ancho_c, alto_c, rgb = captura_ppm(m, "pantalla")
            cap = analizar(ancho_c, alto_c, rgb)
            if cerrar:   # el ratón con la escala: un clic en la X de la ventana del objetivo la cierra
                m.clique(*cerrar)
                time.sleep(2)
                _, _, rgb2 = captura_ppm(m, "despues")
                zona = [(x, y) for x in range(320, 700, 19) for y in range(340, 640, 17)]
                cambia = sum(1 for x, y in zona if rgb[(y * ancho_c + x) * 3:(y * ancho_c + x) * 3 + 3]
                             != rgb2[(y * ancho_c + x) * 3:(y * ancho_c + x) * 3 + 3])
                cap = cap + (cambia / float(len(zona)),)
            s = m.serial()[marca:].replace("\r", "")
            return s, cap
    finally:
        shutil.rmtree(jogos, ignore_errors=True)


def fisico():
    """QEMU con datos de RCT2 (privados, solo se leen): lienzo menor que la pantalla y la imagen se ve."""
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "openrct2")) or not os.path.isfile(os.path.join(RCT2, "Data", "g1.dat")):
        print("AVISO: sin openrct2 en la imagen o sin los datos de RCT2 (%s): se salta «fisico»" % RCT2)
        return
    if not os.path.isdir(os.path.join(APPS_RAIZ, "openrct2", "object")):
        print("AVISO: sin los datos libres de OpenRCT2 (tools/openrct2_fuentes.sh --datos-libres): se salta «fisico»")
        return
    res = {}
    # escala 2 y escala 1 a pantalla completa (1024x768): el lienzo del juego, el coste de cada fase y la imagen
    for esc in ("2", "1"):
        # escala 2: además un clic en la X de la ventana del objetivo (727,225 con esta escala), que debe cerrarla
        s, cap = una_prueba("1024x768", esc, True, cerrar=(727, 225) if esc == "2" else None)
        est, fas, esc_l, sdl = resumen(s)
        print("  1024x768 pantalla completa, escala %s: fps/tics %s, fases %s, no negros %.0f %%, bloques 2x2 uniformes %.1f %%"
              % (esc, est[-1] if est else "?", fas[-1] if fas else "?", cap[0] * 100, cap[1] * 100))
        verificar(est and int(est[-1][0]) > 0 and int(est[-1][1]) > 0, "escala %s: el juego dibuja y avanza" % esc)
        verificar("EXCECAO" not in s and "terminate" not in s, "escala %s: sin excepciones del kernel ni std::terminate" % esc)
        verificar(cap[0] > 0.5, "escala %s: la imagen se ve (%.0f %% de la pantalla no es negra)" % (esc, cap[0] * 100))
        res[esc] = (s, cap, [int(x) for x in fas[-1]] if fas else None)
    s2, c2, f2 = res["2"]
    s1, c1, f1 = res["1"]
    verificar("escala: lienzo 512x384 en ventana 1024x768 -> 1024x768 en (0,0)" in s2,
              "escala 2: el lienzo del juego es de 512x384 en la ventana de 1024x768")
    verificar("escala de presentacion" not in s1, "escala 1: sin escala de presentación (lienzo = pantalla)")
    verificar(c2[1] > 0.97, "escala 2: la imagen sale ampliada, píxeles dobles (%.1f %% de bloques 2x2 de un color)" % (c2[1] * 100))
    verificar(len(c2) > 2 and c2[2] > 0.8, "escala 2: el ratón llega bien: un clic en la X de la ventana del objetivo la cierra (%.0f %% de la zona cambió)"
              % (100 * (c2[2] if len(c2) > 2 else 0)))
    verificar(c1[1] < 0.9, "escala 1: control: la misma comprobación no da píxeles dobles (%.1f %%)" % (c1[1] * 100))
    if f1 and f2:
        verificar(f2[1] * 2.5 < f1[1], "la conversión de paleta pinta menos píxeles con escala 2 (%d us contra %d us por fotograma)" % (f2[1], f1[1]))
        verificar(f2[2] <= f2[0] + f2[1] + 200, "escala 2: la ampliación al lienzo (copiar) no domina el fotograma (%d us)" % f2[2])
    # sin config.ini: la escala sale de la máquina (SAGUI_ORCT_VELOCIDAD finge una CPU lenta: 500 Mpx/s a 1024x768 da 1,5)
    s3, c3 = una_prueba("1024x768", "1", False, extra="SAGUI_ORCT_VELOCIDAD=500 ", sin_config=True)
    print("  sin config.ini y una CPU lenta (500 Mpx/s): %s" % [l.strip()[:120] for l in s3.split("\n") if "escala por defecto" in l or "escala de presentacion" in l])
    verificar("escala por defecto 1.50 (banco 500 Mpx/s" in s3, "sin config.ini, una CPU lenta da la escala 1,5")
    verificar(re.search(r"escala de presentacion 150%: lienzo \d+x\d+ en ventana", s3) is not None, "y la SDL la aplica (150 %)")
    verificar(c3[0] > 0.5, "con la escala por defecto la imagen se ve")


def banco():
    """A mano: lo que elige esta máquina sin config.ini (el banco de pruebas y la pantalla), y lo que cuesta repintar."""
    s, cap = una_prueba("1024x768", "1", False, extra="SAGUI_ORCT_REDIBUJAR=1 ", sin_config=True)
    for l in s.split("\n"):
        if "escala por defecto" in l or "escala de presentacion" in l or "us/fotograma" in l:
            print("    %s" % l.strip()[:150])
    est = resumen(s)[0]
    print("    fps/tics: %s" % (est[-1],) if est else "    sin estado")


if __name__ == "__main__":
    partes = sys.argv[1:] or ["unidad", "fisico"]
    if partes[0] == "medir":
        res, escala = partes[1], partes[2]
        modo = partes[3] if len(partes) > 3 else "ventana"
        mov = partes[4] if len(partes) > 4 else "quieto"
        mov = "repintar" if mov == "mover" else mov
        entorno = os.environ.get("H680_ENTORNO", "")
        if entorno:
            entorno += " "
        s = medir(res, escala, modo == "completa", mov, entorno=entorno, captura="h680-medir")
        mostrar("%s escala %s %s %s" % (res, escala, modo, mov), s)
        sys.exit(0)
    for p in partes:
        {"unidad": unidad, "fisico": fisico, "banco": banco}[p]()
    print("H680: OK")
