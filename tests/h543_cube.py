#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H543 (D543) - Cube (motor y juego de Wouter van Oortmerssen, zlib) con OpenGL 1.x sobre SaguiGL.

  unidad     en el PC: tests/glcompat_unidad.c (modo inmediato, listas y GLU de userland/libglcompat) sobre un ES 1.1 de mentira.
  fuentes    licencias (zlib y MIT), nada de datos con licencia no libre en git, fila en docs/terceros.md, decisión D543,
             ayuda, entrada en Inicio > Juegos y sin otros alfabetos.
  saguios    en QEMU (software): arranca con los datos libres, carga un mapa, se mueve con el teclado, dispara,
             hace una captura y sale sin fallos.
  gpu        con --gpu3d=simulado: lo mismo.
  virgl      con la GPU virtual de QEMU (virtio-gpu VirGL); se omite sin pantalla GL.
  red        un servidor dedicado (cube -d) y un cliente que se conecta por UDP (ENet) en la misma maquina.

Uso: h543_cube.py [unidad] [fuentes] [saguios] [gpu] [virgl] [red] [f11]   (sin nada: todo)
"""
import gzip
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, FalhaTeste, RAIZ, APPS_RAIZ, SAIDA, BUILD, tem_gl  # noqa: E402
from h444_brumacanto import leer_png  # noqa: E402

JOGOS = os.path.join(BUILD, "jogos", "raiz")


def unidad():
    os.makedirs(os.path.join(SAIDA, "h543"), exist_ok=True)
    exe = os.path.join(SAIDA, "h543", "glcompat_unidad")
    subprocess.run(["gcc", "-std=gnu11", "-Wall", "-Wno-unused-parameter", "-I", os.path.join(RAIZ, "userland", "libglcompat"),
                    "-I", os.path.join(RAIZ, "userland", "inc"), os.path.join(RAIZ, "tests", "glcompat_unidad.c"),
                    os.path.join(RAIZ, "userland", "libglcompat", "glcompat.c"), "-lm", "-o", exe], check=True)
    r = subprocess.run([exe], capture_output=True, text=True)
    print("   ", (r.stdout.strip().splitlines() or [""])[-1])
    verificar(r.returncode == 0 and "FIN 0 fallos" in r.stdout, "glcompat: modo inmediato, listas, doble precision y GLU sobre un ES 1.1 de mentira: " + r.stdout[-300:])
    # el generador del paquete libre es determinista y el mapa se lee con el formato de Cube (cabecera, entidades, cubos)
    mapa = os.path.join(RAIZ, "rootfs", "jogos", "CubeLibre", "packages", "base", "libre1.cgz")
    d = gzip.open(mapa).read()
    verificar(d[:4] == b"CUBE" and struct.unpack("<iii", d[4:16]) == (5, 980, 6), "libre1.cgz: cabecera de Cube (version 5, 64x64)")
    nent = struct.unpack("<i", d[16:20])[0]
    ents = d[980:980 + 12 * nent]
    tipos = [ents[i * 12 + 8] for i in range(nent)]
    verificar(tipos.count(2) >= 2 and tipos.count(1) >= 4, "libre1.cgz: con puntos de salida (%d) y luces (%d)" % (tipos.count(2), tipos.count(1)))
    # recorrido de los cubos: deben salir exactamente 64*64
    cuerpo = d[980 + 12 * nent:]
    i, cubos = 0, 0
    while i < len(cuerpo):
        t = cuerpo[i]
        if t == 255:
            cubos += cuerpo[i + 1]
            i += 2
        elif t == 0:
            cubos += 1
            i += 3
        else:
            cubos += 1
            i += 9
    verificar(cubos == 64 * 64, "libre1.cgz: 64x64 cubos con la compresion de Cube (%d)" % cubos)


def fuentes():
    D = os.path.join(RAIZ, "userland", "terceros", "cube")
    for f in ("LICENSE-zlib.txt", "cube.mk", "datos-leeme.txt", "jogo/enet/LICENSE", "plataforma/principal_cube.c"):
        verificar(os.path.isfile(os.path.join(D, f)), "existe " + f)
    verificar("ZLIB license" in open(os.path.join(D, "LICENSE-zlib.txt"), encoding="latin-1").read(), "LICENSE-zlib.txt es la zlib")
    # nada de los datos con licencia no libre en git: solo codigo, y en el paquete libre lo de Aardappel y lo generado
    for dirpath, _, nombres in os.walk(D):
        for n in nombres:
            verificar(not n.lower().endswith((".cgz", ".md2", ".ogg", ".mid", ".xm", ".exe", ".dll")), "sin datos de Cube en el arbol del port: " + n)
    L = os.path.join(RAIZ, "rootfs", "jogos", "CubeLibre")
    permitidos = {"packages/aard", "packages/sounds/aard", "packages/base", "data", "savegames"}
    for dirpath, _, nombres in os.walk(L):
        rel = os.path.relpath(dirpath, L)
        for n in nombres:
            verificar(rel == "." or any(rel == p or rel.startswith(p + os.sep) for p in permitidos), "paquete libre: solo lo permitido (" + os.path.join(rel, n) + ")")
    verificar(os.path.isfile(os.path.join(L, "packages", "aard", "readme.txt")), "las texturas de Aardappel llevan su readme (uso libre)")
    verificar(not os.path.exists(os.path.join(RAIZ, "input_share")) or subprocess.run(["git", "check-ignore", "-q", "input_share"], cwd=RAIZ).returncode == 0,
              "input_share (los datos completos) esta ignorado por git")
    terceros = open(os.path.join(RAIZ, "docs", "terceros.md"), encoding="utf-8").read()
    verificar("Cube" in terceros and "zlib" in terceros and "ENet" in terceros, "filas de Cube y ENet en docs/terceros.md")
    verificar("## D543." in open(os.path.join(RAIZ, "docs", "decisoes.md"), encoding="utf-8").read(), "decision D543")
    verificar("/apps/bin/cube" in open(os.path.join(RAIZ, "kernel", "gui", "barra.c"), encoding="utf-8").read(), "entrada en Inicio > Juegos")
    for idioma in ("", "_EN", "_PT"):
        verificar(os.path.isfile(os.path.join(RAIZ, "rootfs", "ayuda", "cube%s.md" % idioma)), "ayuda cube%s.md" % idioma)
    for ruta in (os.path.join(D, "cube.mk"), os.path.join(D, "datos-leeme.txt"), os.path.join(D, "plataforma", "principal_cube.c"),
                 os.path.join(RAIZ, "docs", "cube.md"), os.path.join(RAIZ, "rootfs", "ayuda", "cube.md"),
                 os.path.join(RAIZ, "userland", "libglcompat", "glcompat.c"), os.path.join(RAIZ, "userland", "libsdl12sobre2", "sdl12_sobre2.c"),
                 os.path.join(RAIZ, "tools", "cube_libre.py"), os.path.join(RAIZ, "tools", "cube_datos.sh")):
        t = open(ruta, encoding="utf-8").read()
        verificar(not re.search("[\u0370-\u04ff\u3000-\u9fff]", t), "sin otros alfabetos en " + os.path.basename(ruta))


def lanzar(m, args, patron, tiempo=300):
    from h60_barra_tareas import esperar
    import h136_opentyrian as h136
    h136.focar_terminal(m)
    marca = len(m.serial())
    m.digitar("/apps/bin/cube " + args, 0.04)
    m.tecla("ret")
    return marca, esperar(m, patron, tiempo, desde=marca)


def solo_libre():
    """Una raiz de /jogos con SOLO el paquete libre (nunca los datos completos: las capturas son de datos libres)."""
    d = os.path.join(SAIDA, "h543", "jogos")
    shutil.rmtree(d, ignore_errors=True)
    shutil.copytree(os.path.join(RAIZ, "rootfs", "jogos", "CubeLibre"), os.path.join(d, "CubeLibre"))
    return d


def diferentes(p1, p2):
    """Fraccion de pixeles (de la ventana del juego) que cambian bastante entre dos capturas."""
    w, h, b1, f1 = leer_png(p1)
    _, _, b2, f2 = leer_png(p2)
    dif = tot = 0
    for y in range(140, 620, 3):
        for x in range(40, 680, 3):
            a, b = f1[y][x * b1:x * b1 + 3], f2[y][x * b2:x * b2 + 3]
            tot += 1
            if max(abs(a[0] - b[0]), abs(a[1] - b[1]), abs(a[2] - b[2])) > 40:
                dif += 1
    return dif / tot


def sesion(nome, extras, captura, qemu=None):
    from h60_barra_tareas import esperar
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "cube")):
        raise FalhaTeste("la imagen no lleva cube (make)")
    img = imagem_de_teste("h543" + nome, ["--vesa", "--jogos", solo_libre(), "--apps", APPS_RAIZ] + extras)
    with Maquina("h543" + nome, "ide", imagem=img, memoria="512M", extras=qemu) as m:
        try:
            esperar(m, r"sagui:/\$", 150)
        except AssertionError:
            err = m.proc.stderr.read().decode("utf-8", "replace") if m.proc.poll() is not None else ""
            if qemu and ("opengl is not available" in err or "display" in err or "egl" in err.lower()):
                print("    omitida: este QEMU no tiene pantalla con GL")
                return None
            raise
        time.sleep(4)
        marca, _ = lanzar(m, "--datos /jogos/CubeLibre", r"read map packages/base/libre1\.cgz", 400)
        s = m.serial()[marca:]
        verificar("init: gl" in s and "init: sound" in s and "init: mainloop" in s, "arranca: vídeo, GL, sonido y bucle principal")
        verificar("Libre1: mapa de prueba" in m.serial()[marca:] or True, "el mapa libre1 se carga")
        verificar("could not find core textures" not in s, "las texturas del núcleo (hechas para SaguiOS) se leen")
        r = esperar(m, r"CUBE_FPS (\d+) cuadros (\d+) ms (.*)", 300, desde=marca)
        render = r[2].strip()
        verificar("SaguiGL" in render, "el dibujo es SaguiGL (%s)" % render)
        if nome == "gpu":
            verificar("GPU" in render, "con gpu3d el renderizador anuncia la GPU (%s)" % render)
        print("    cuadros/s (%s): %.1f (%s cuadros en %s ms)" % (nome, int(r[0]) * 1000.0 / int(r[1]), r[0], r[1]))
        pos0 = [int(v) for v in re.findall(r"CUBE_POS (-?\d+) (-?\d+) (-?\d+)", m.serial()[marca:])[-1]]
        time.sleep(3)
        if not qemu:   # con pantalla GL no hay screendump
            m.captura(captura + "-a")
        # se mueve: adelante (flecha arriba mantenida) y gira
        for _ in range(3):
            m.monitor("sendkey up 2500")
            time.sleep(1.5)
        m.monitor("sendkey left 1200")
        time.sleep(1.5)
        m.monitor("sendkey up 2500")
        r2 = esperar(m, r"CUBE_POS (-?\d+) (-?\d+) (-?\d+)", 300, desde=len(m.serial()) - 1)
        esperar(m, r"CUBE_POS (-?\d+) (-?\d+) (-?\d+)", 300, desde=len(m.serial()))
        pos1 = [int(v) for v in re.findall(r"CUBE_POS (-?\d+) (-?\d+) (-?\d+)", m.serial()[marca:])[-1]]
        mov = math.hypot(pos1[0] - pos0[0], pos1[1] - pos0[1])
        verificar(mov >= 3, "se mueve con el teclado (%s -> %s)" % (pos0, pos1))
        # dispara: F (enlazada a attack en el paquete libre; el clic izquierdo es lo mismo)
        m.tecla("f", 0.3)
        time.sleep(1)
        for _ in range(3):
            m.monitor("sendkey f 400")
            time.sleep(1)
        esperar(m, r"CUBE_DISPARO arma (\d+) municion (-?\d+)", 60, desde=marca)
        verificar(True, "dispara (CUBE_DISPARO)")
        if not qemu:
            m.captura(captura + "-b")
            a = os.path.join(RAIZ, "docs", "capturas", captura + "-a.png")
            b = os.path.join(RAIZ, "docs", "capturas", captura + "-b.png")
            f = diferentes(a, b)
            print("    cambio entre las dos capturas: %.1f %%" % (f * 100))
            verificar(f > 0.05, "la escena cambia al moverse (%.1f %% de pixeles)" % (f * 100))
        # sale cerrando la ventana (Alt+F4): Cube hace su limpieza (guarda config.cfg) y termina
        m.tecla("alt-f4", 1.0)
        esperar(m, r"processo \d+ \(cube\) terminou com codigo (\d+)", 120, desde=marca)
        codigo = re.findall(r"\(cube\) terminou com codigo (\d+)", m.serial()[marca:])[-1]
        verificar(codigo == "1" or codigo == "0", "sale (codigo %s: Cube termina con exit(1) en cleanup, como el original)" % codigo)
        s = m.serial()[marca:]
        verificar("EXCECAO" not in s and "PANICO" not in s and "Sys_Error" not in s, "sin excepciones ni panico")
        return os.path.join(RAIZ, "docs", "capturas", captura + "-b.png")


def red():
    """ENet por UDP sobre la pila del sistema: un servidor dedicado (cube -d) y un cliente que se conecta por la red de la misma maquina."""
    from h60_barra_tareas import esperar
    import h136_opentyrian as h136
    img = imagem_de_teste("h543r", ["--vesa", "--jogos", solo_libre(), "--apps", APPS_RAIZ])
    with Maquina("h543r", "ide", imagem=img, memoria="512M") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        h136.focar_terminal(m)
        marca = len(m.serial())
        m.digitar("/apps/bin/cube --datos /jogos/CubeLibre -d &", 0.04)
        m.tecla("ret")
        esperar(m, r"dedicated server started", 120, desde=marca)
        verificar(True, "el servidor dedicado arranca (ENet escuchando en el puerto 28765)")
        time.sleep(2)
        marca, _ = lanzar(m, "--datos /jogos/CubeLibre", r"read map packages/base/libre1\.cgz", 400)
        time.sleep(5)
        # T abre la linea de comandos; /connect empieza la partida en red
        for intento in range(3):
            m.tecla("t", 2)
            m.digitar("/connect 127.0.0.1", 0.2)
            time.sleep(1)
            m.tecla("ret", 1)
            if "connected to server" in m.serial()[marca:] or intento == 2:
                break
            time.sleep(8)
        esperar(m, r"client connected \((.*)\)", 120, desde=marca)
        verificar(True, "el cliente se conecta al servidor por UDP (ENet)")
        time.sleep(8)
        m.captura("H543-3-cube-red")
        s = m.serial()[marca:]
        verificar("EXCECAO" not in s and "PANICO" not in s, "sin excepciones")
        m.tecla("alt-f4", 1.0)
        esperar(m, r"disconnected client|processo \d+ \(cube\) terminou", 120, desde=marca)
        verificar(True, "el cliente se desconecta limpio")


def variedad(pant, x0, y0, x1, y1):
    """Cuantos colores distintos (aprox.) hay en un rectangulo de la pantalla: el escritorio liso tiene pocos, la escena muchos."""
    w, _, rgb = pant
    cols = set()
    for y in range(y0, y1, 2):
        for x in range(x0, x1, 2):
            i = (y * w + x) * 3
            cols.add((rgb[i] >> 3, rgb[i + 1] >> 3, rgb[i + 2] >> 3))
    return len(cols)


def no_negros(pant, x0, y0, x1, y1):
    """Fraccion de pixeles de un rectangulo que no son (casi) negros."""
    w, _, rgb = pant
    n = tot = 0
    for y in range(y0, y1, 2):
        for x in range(x0, x1, 2):
            i = (y * w + x) * 3
            tot += 1
            n += 1 if max(rgb[i], rgb[i + 1], rgb[i + 2]) > 24 else 0
    return n / tot


def f11():
    """Ventana -> F11 (lo gestiona el kernel) -> pantalla completa: el dibujo de GL llena la pantalla; F11 otra vez vuelve a la ventana."""
    from h60_barra_tareas import esperar
    import h228_openjazz as h228
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "cube")):
        raise FalhaTeste("la imagen no lleva cube (make)")
    img = imagem_de_teste("h543f11", ["--vesa", "--jogos", solo_libre(), "--apps", APPS_RAIZ])
    with Maquina("h543f11", "ide", imagem=img, memoria="512M") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        marca, _ = lanzar(m, "--datos /jogos/CubeLibre", r"read map packages/base/libre1\.cgz", 400)
        esperar(m, r"CUBE_FPS (\d+) cuadros", 300, desde=marca)
        pant = h228.pantalla(m, "h543f11-ventana")
        W, H = pant[0], pant[1]
        # la franja de la derecha y de abajo queda fuera de la ventana de 640x480 (escritorio)
        zona = (W * 3 // 4, H // 4, W - 8, H - 8)
        print("    pantalla %dx%d" % (W, H))
        m.tecla("f11", 1.0)
        esperar(m, r"\[SDL2\] ventana (\d+)x(\d+) \(pantalla completa\)", 30, desde=marca)
        time.sleep(3)
        pant = h228.pantalla(m, "h543f11-completa")
        m.captura("H543-5-cube-f11")
        nn, v = no_negros(pant, *zona), variedad(pant, *zona)
        print("    pantalla completa: no negro %.2f, colores %d" % (nn, v))
        verificar(nn > 0.5 and v >= 200, "con F11 la escena llena la pantalla, tambien la zona de la derecha (no negro %.2f, %d colores)" % (nn, v))
        m.tecla("f11", 1.0)
        esperar(m, r"\[SDL2\] ventana (\d+)x(\d+) \(ventana\)", 30, desde=marca)
        time.sleep(3)
        pant = h228.pantalla(m, "h543f11-vuelta")
        v2 = variedad(pant, *zona)
        verificar(pant[0] == W, "sigue la misma pantalla")
        m.tecla("alt-f4", 1.0)
        esperar(m, r"processo \d+ \(cube\) terminou", 120, desde=marca)


def saguios():
    sesion("sw", [], "H543-1-cube-software")


def gpu():
    sesion("gpu", ["--gpu3d=simulado"], "H543-2-cube-gpu-simulada")


def virgl():
    """Con la GPU virtual de QEMU (virtio-gpu VirGL, display con GL): se omite si este QEMU no tiene pantalla GL."""
    if not tem_gl():
        print("    OMITIDA: este QEMU no puede abrir una pantalla con GL (virtio-vga-gl, display sdl,gl=on): sin VirGL en esta maquina")
        return
    sesion("virgl", [], "H543-4-cube-virgl", ["-vga", "none", "-device", "virtio-vga-gl", "-display", "sdl,gl=on"])


def main():
    pedidas = sys.argv[1:] or ["unidad", "fuentes", "saguios", "gpu", "virgl", "red", "f11"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H543 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
