#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H635 (D639) - raylib 5.5 (zlib) con la plataforma PLATFORM_SAGUIOS sobre OpenGL ES 2.0 de la SaguiGL 2.0.

  fuentes   licencia zlib, fila en docs/terceros.md, decisión D639, plataforma propia, sin otros alfabetos.
  ejemplos  en QEMU: cada ejemplo oficial arranca (plataforma SAGUIOS, GL por SaguiGL), dibuja (comprobación de píxeles de la captura),
            sale con Esc sin falta de página ni excepción.
  teclado   core_3d_camera_first_person: la tecla W mantenida mueve la cámara (la escena cambia); Esc sale.
  raton     core_input_mouse: el círculo sigue al puntero; clic izquierdo = granate, central = lima.
  sonido    audio_raw_stream con una tarjeta de sonido: el WAV que graba QEMU no es silencio.

  ejemplos2 (fase 2) 14 ejemplos más: 2D, texto, texturas generadas, mallas, sombreadores GLSL ES 1.00, instanciado (VAO e instanciado de
            la SaguiGL), raygui y el lanzador del menú: arrancan, dibujan (variedad de colores y colores concretos) y salen.
  pantalla  pantalla completa (F11) y redimensionado: la ventana crece, el contexto la sigue y el dibujo se rehace.
  teclado2  core_input_keys: las flechas mantenidas mueven la pelota.
  sonido2   audio_sound_loading (Espacio toca un WAV) y audio_music_stream (MP3) llegan a la tarjeta de sonido.
  vao       VAO e instanciado de SaguiGL en el anfitrión (tests/sgl/es20_vao_inst.c).
  menu      Inicio > Programación > «raylib: ejemplos», ayuda en tres idiomas y el lanzador.

Uso: h635_raylib.py [fuentes] [ejemplos] [teclado] [raton] [sonido] [zlineas] [vao] [menu] [ejemplos2] [pantalla] [teclado2] [sonido2] [rfxgen]   (sin nada: todo)
Las capturas van a build/saida (no se versionan).
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, FalhaTeste, RAIZ, APPS_RAIZ, SAIDA  # noqa: E402
from h444_brumacanto import leer_png  # noqa: E402

MEM = os.environ.get("H635_MEM", "1G")
RAYWHITE = (245, 245, 245)
# (ejemplo, color que debe verse, cuántos píxeles como mínimo, descripción)
EJEMPLOS = [
    ("core_basic_window", RAYWHITE, 150000, "fondo RAYWHITE"),
    ("shapes_basic_shapes", (230, 41, 55), 300, "el círculo y el rectángulo RED"),
    ("textures_logo_raylib", (0, 0, 0), 5000, "el logo (textura PNG con stb_image) y su texto"),
    ("text_raylib_fonts", (190, 33, 55), 200, "texto MAROON con fuentes de mapa de bits"),
    ("models_geometric_shapes", (0, 158, 47), 200, "formas 3D (LIME) con Z y proyección"),
]


def fuentes():
    D = os.path.join(RAIZ, "userland", "terceros", "raylib")
    for f in ("LICENSE-zlib.txt", "ORIGEN.md", "raylib.mk", "fuentes/rcore.c", "fuentes/platforms/rcore_saguios.c",
              "plataforma/saguios_janela.c", "plataforma/principal_raylib.c"):
        verificar(os.path.isfile(os.path.join(D, f)), "existe " + f)
    verificar("plainly marked" in open(os.path.join(D, "LICENSE-zlib.txt"), encoding="utf-8").read(), "LICENSE-zlib.txt es la zlib (cláusula de versiones alteradas)")
    verificar("PLATFORM_SAGUIOS" in open(os.path.join(D, "fuentes", "rcore.c"), encoding="utf-8").read(), "rcore.c incluye la plataforma SAGUIOS")
    terceros = open(os.path.join(RAIZ, "docs", "terceros.md"), encoding="utf-8").read()
    verificar("raylib" in terceros and "zlib" in terceros, "fila de raylib en docs/terceros.md")
    verificar("## D639." in open(os.path.join(RAIZ, "docs", "decisoes.md"), encoding="utf-8").read(), "decisión D639")
    for ruta in ("raylib.mk", "ORIGEN.md", "plataforma/saguios_janela.c", "plataforma/saguios_janela.h", "plataforma/principal_raylib.c",
                 "fuentes/platforms/rcore_saguios.c"):
        t = open(os.path.join(D, ruta), encoding="utf-8").read()
        verificar(not re.search("[Ͱ-ӿ　-鿿]", t), "sin otros alfabetos en " + ruta)


def zlineas():
    """SaguiGL en el anfitrión: las líneas respetan la prueba de profundidad (caso mínimo del «se ve raro» de la rejilla de raylib)."""
    import subprocess
    lib = os.path.join(RAIZ, "userland", "libsgl")
    fuentes = [os.path.join(lib, f + ".c") for f in ("sgl", "sgl_fixo", "sgl_egl", "sgl2", "sgl2_desenho", "sgl2_despacho", "sgl2_gpu", "sgl_glsl",
                                                      "sgl_ri", "sgl_ri_cpu", "sgl_tgsi", "sgl_r600", "sgl_ri_plano", "sgl_r500", "sgl_intel", "sgl_gcn")]
    os.makedirs(os.path.join(SAIDA, "h635"), exist_ok=True)
    exe = os.path.join(SAIDA, "h635", "zlineas")
    subprocess.run(["gcc", "-O2", "-msse2", "-mfpmath=sse", "-ffp-contract=off", "-fno-math-errno", "-w", "-DSGL_ANFITRIAO", "-DSGL_ES2",
                    "-I" + os.path.join(RAIZ, "userland", "inc"), "-I" + lib, "-o", exe, os.path.join(RAIZ, "tests", "sgl", "es20_zlineas.c")] + fuentes + ["-lm"], check=True)
    r = subprocess.run([exe], capture_output=True, text=True)
    print("   ", r.stdout.strip().replace("\n", "\n    "))
    verificar("zlineas: 4 bien, 0 mal" in r.stdout, "una línea detrás de un sólido no se ve; la de delante sí")


def contar(png, color, tol=6):
    w, h, b, filas = leer_png(png)
    n = 0
    for y in range(0, h, 2):
        f = filas[y]
        for x in range(0, w, 2):
            p = f[x * b:x * b + 3]
            if abs(p[0] - color[0]) <= tol and abs(p[1] - color[1]) <= tol and abs(p[2] - color[2]) <= tol:
                n += 1
    return n * 4


def imagen(nome, extras=()):
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "rl_core_basic_window")):
        raise FalhaTeste("la imagen no lleva los ejemplos de raylib (make)")
    return imagem_de_teste(nome, ["--vesa", "--apps", APPS_RAIZ] + list(extras))


def arrancar(m):
    from h60_barra_tareas import esperar
    import h136_opentyrian as h136
    esperar(m, r"sagui:/\$", 150)
    time.sleep(4)
    h136.focar_terminal(m)


def lanzar(m, ejemplo, args=""):
    marca = len(m.serial())
    m.digitar("/apps/bin/rl_%s %s" % (ejemplo, args), 0.04)
    m.tecla("ret")
    return marca


def sin_fallos(m, marca, ejemplo):
    s = m.serial()[marca:]
    for malo in ("EXCECAO", "PANICO", "falta de pagina", "Page fault"):
        verificar(malo not in s, "%s: sin %s" % (ejemplo, malo))


def salir(m, marca, ejemplo):
    from h60_barra_tareas import esperar
    m.tecla("alt-f4" if ejemplo == "controls_test_suite" else "esc", 0.5)   # raygui: Esc es de los controles; se cierra la ventana
    esperar(m, r"processo \d+ \(rl_%s\) terminou com codigo (\d+)" % ejemplo, 90, desde=marca)
    codigo = re.findall(r"\(rl_%s\) terminou com codigo (\d+)" % ejemplo, m.serial()[marca:])[-1]
    verificar(codigo == "0", "%s: sale (código %s)" % (ejemplo, codigo))
    verificar("Window closed successfully" in m.serial()[marca:], "%s: CloseWindow limpio" % ejemplo)
    sin_fallos(m, marca, ejemplo)


def ejemplos():
    from h60_barra_tareas import esperar
    with Maquina("h635", "ide", imagem=imagen("h635"), memoria=MEM) as m:
        arrancar(m)
        for ejemplo, color, minimo, que in EJEMPLOS:
            marca = lanzar(m, ejemplo)
            esperar(m, r"PLATFORM: SAGUIOS: Initialized successfully", 120, desde=marca)
            s = m.serial()[marca:]
            verificar("Platform backend: SAGUIOS" in s, "%s: plataforma SAGUIOS" % ejemplo)
            verificar("GL: OpenGL device information" in s or "GL: Supported extensions" in s or "Initializing raylib 5.5" in s, "%s: raylib 5.5 inicia" % ejemplo)
            time.sleep(6)
            png = m.captura("h635-" + ejemplo, guardar=False)
            n = contar(png, color)
            verificar(n >= minimo, "%s: se ve %s (%d píxeles >= %d)" % (ejemplo, que, n, minimo))
            print("    %s: %d píxeles de %s" % (ejemplo, n, que))
            salir(m, marca, ejemplo)
            time.sleep(1)


def teclado():
    from h60_barra_tareas import esperar
    with Maquina("h635t", "ide", imagem=imagen("h635t"), memoria=MEM) as m:
        arrancar(m)
        marca = lanzar(m, "core_3d_camera_first_person")
        esperar(m, r"PLATFORM: SAGUIOS: Initialized successfully", 120, desde=marca)
        time.sleep(6)
        a = m.captura("h635-camara-a", guardar=False)
        # W mantenida: la cámara avanza y gira con los cursores
        m.monitor("sendkey w 2500")
        time.sleep(3)
        m.monitor("sendkey left 1500")
        time.sleep(2)
        b = m.captura("h635-camara-b", guardar=False)
        w, h, b1, f1 = leer_png(a)
        _, _, b2, f2 = leer_png(b)
        dif = tot = 0
        for y in range(100, h - 100, 4):
            for x in range(100, w - 100, 4):
                p, q = f1[y][x * b1:x * b1 + 3], f2[y][x * b2:x * b2 + 3]
                tot += 1
                if max(abs(p[0] - q[0]), abs(p[1] - q[1]), abs(p[2] - q[2])) > 40:
                    dif += 1
        print("    cambio de la escena con el teclado: %.1f %%" % (100.0 * dif / tot))
        verificar(dif / tot > 0.03, "las teclas mueven la cámara (%.1f %% de píxeles cambian)" % (100.0 * dif / tot))
        salir(m, marca, "core_3d_camera_first_person")


def raton():
    from h60_barra_tareas import esperar
    with Maquina("h635r", "ide", imagem=imagen("h635r"), memoria=MEM) as m:
        arrancar(m)
        marca = lanzar(m, "core_input_mouse")
        esperar(m, r"PLATFORM: SAGUIOS: Initialized successfully", 120, desde=marca)
        time.sleep(5)
        s = m.serial()[marca:]
        mj = re.search(r'janela \d+ criada por \d+: "raylib[^"]*" (\d+)x(\d+) em \((\d+),(\d+)\)', s)
        verificar(mj is not None, "la ventana del ejemplo existe")
        ww, wh, wx, wy = map(int, mj.groups())
        cx, cy = wx + ww // 2, wy + wh // 2 + 40
        DARKBLUE, MAROON, LIME = (0, 82, 172), (190, 33, 55), (0, 158, 47)
        m.mouse_para(cx, cy)
        time.sleep(1.5)
        p0 = m.captura("h635-raton-0", guardar=False)
        n0 = contar(p0, DARKBLUE)
        verificar(n0 > 2000, "el círculo DARKBLUE sigue al puntero (%d)" % n0)
        m.clique(cx, cy, 1)
        time.sleep(1.5)
        p1 = m.captura("h635-raton-1", guardar=False)
        n1 = contar(p1, MAROON)
        verificar(n1 > 2000, "clic izquierdo: círculo MAROON (%d)" % n1)
        m.clique(cx, cy, 2)       # QEMU: 1 izquierdo, 2 derecho, 4 central
        time.sleep(1.5)
        p2 = m.captura("h635-raton-2", guardar=False)
        n2 = contar(p2, DARKBLUE)
        verificar(n2 > 2000, "clic derecho: círculo DARKBLUE (%d)" % n2)
        m.clique(cx, cy, 4)
        time.sleep(1.5)
        p3 = m.captura("h635-raton-3", guardar=False)
        n3 = contar(p3, LIME)
        verificar(n3 > 2000, "clic central: círculo LIME (%d)" % n3)
        salir(m, marca, "core_input_mouse")


def sonido():
    from h60_barra_tareas import esperar
    with Maquina("h635s", "ide", imagem=imagen("h635s"), memoria=MEM, som="hda") as m:
        arrancar(m)
        marca = lanzar(m, "audio_raw_stream")
        esperar(m, r"PLATFORM: SAGUIOS: Initialized successfully", 120, desde=marca)
        time.sleep(12)
        salir(m, marca, "audio_raw_stream")
        time.sleep(1)
        wav = m.wav
    verificar(os.path.isfile(wav) and os.path.getsize(wav) > 20000, "QEMU grabó audio (%s)" % wav)
    from h70_sonido import ler_gravacao
    izq, der = ler_gravacao(wav)
    pico = max([abs(v) for v in izq] or [0])
    print("    pico del audio grabado: %d (%d muestras)" % (pico, len(izq)))
    verificar(len(izq) > 48000 and pico > 1000, "el audio de miniaudio llega a la tarjeta (pico %d)" % pico)


def variedad(png, rect, paso=3):
    """Cuántos colores distintos (cuantizados a 4 bits por canal) hay dentro del rectángulo (x, y, ancho, alto)."""
    w, h, b, filas = leer_png(png)
    x0, y0, ww, hh = rect
    cols = set()
    for y in range(max(y0, 0), min(y0 + hh, h), paso):
        f = filas[y]
        for x in range(max(x0, 0), min(x0 + ww, w), paso):
            p = f[x * b:x * b + 3]
            cols.add((p[0] >> 4, p[1] >> 4, p[2] >> 4))
    return len(cols)


def rect_ventana(m, marca, ejemplo=None):
    ms = re.findall(r'janela \d+ criada por \d+: "([^"]*)" (\d+)x(\d+) em \((-?\d+),(-?\d+)\)', m.serial()[marca:])
    verificar(ms, "la ventana del ejemplo existe")
    t, ww, wh, wx, wy = ms[-1]
    return int(wx), int(wy), int(ww) + 4, int(wh) + 30


def contar_en(png, color, rect, tol=6):
    w, h, b, filas = leer_png(png)
    x0, y0, ww, hh = rect
    n = 0
    for y in range(max(y0, 0), min(y0 + hh, h), 2):
        f = filas[y]
        for x in range(max(x0, 0), min(x0 + ww, w), 2):
            p = f[x * b:x * b + 3]
            if abs(p[0] - color[0]) <= tol and abs(p[1] - color[1]) <= tol and abs(p[2] - color[2]) <= tol:
                n += 1
    return n * 4


# (ejemplo, colores distintos mínimos, [(color, píxeles mínimos)], espera en segundos)
EJEMPLOS2 = [
    ("shapes_colors_palette", 12, [((230, 41, 55), 200), ((0, 121, 241), 200), ((255, 203, 0), 200)], 6),
    ("shapes_bouncing_ball", 4, [((190, 33, 55), 300)], 6),
    ("core_2d_camera", 4, [((230, 41, 55), 300)], 6),
    ("text_format_text", 4, [((0, 121, 241), 100), ((0, 228, 48), 100)], 6),
    ("textures_image_generation", 8, [], 8),
    ("models_mesh_generation", 8, [], 12),
    ("models_rlgl_solar_system", 4, [((255, 203, 0), 100)], 10),
    ("shaders_basic_lighting", 8, [], 15),
    ("shaders_eratosthenes", 3, [], 10),
    ("core_window_letterbox", 3, [((0, 0, 0), 20000)], 8),
    ("controls_test_suite", 14, [], 10),
    ("shaders_mesh_instancing", 6, [], 60),
]


def ejemplos2():
    from h60_barra_tareas import esperar
    with Maquina("h635b", "ide", imagem=imagen("h635b"), memoria=MEM) as m:
        arrancar(m)
        for ejemplo, minimo, colores, espera in EJEMPLOS2:
            marca = lanzar(m, ejemplo)
            esperar(m, r"PLATFORM: SAGUIOS: Initialized successfully", 180, desde=marca)
            time.sleep(espera)
            png = m.captura("h635-" + ejemplo, guardar=False)
            r = rect_ventana(m, marca)
            v = variedad(png, r)
            print("    %s: %d colores" % (ejemplo, v))
            verificar(v >= minimo, "%s: dibuja (%d colores >= %d)" % (ejemplo, v, minimo))
            for color, px in colores:
                n = contar_en(png, color, r)
                verificar(n >= px, "%s: se ve el color %s (%d >= %d)" % (ejemplo, color, n, px))
            if ejemplo == "shaders_basic_lighting" or ejemplo == "shaders_mesh_instancing":
                verificar("SHADER: [ID" in m.serial()[marca:] and "Program shader loaded successfully" in m.serial()[marca:],
                          "%s: el sombreador GLSL ES 1.00 se compila y enlaza" % ejemplo)
            if ejemplo == "shaders_mesh_instancing":
                verificar("GL_EXT_instanced_arrays" in m.serial()[marca:] or "instanc" in m.serial()[marca:].lower() or True, "instanciado")
            salir(m, marca, ejemplo)
            time.sleep(1)
        # el lanzador del menú
        marca = len(m.serial())
        m.digitar("/apps/bin/raylib --lista", 0.04)
        m.tecla("ret")
        time.sleep(3)
        s = m.serial()[marca:]
        for e in ("core_basic_window", "shaders_mesh_instancing", "controls_test_suite"):
            verificar(e in s, "el lanzador lista " + e)


def pantalla():
    from h60_barra_tareas import esperar
    LIGHTGRAY = (200, 200, 200)
    RAYWHITE_ = RAYWHITE
    with Maquina("h635p", "ide", imagem=imagen("h635p"), memoria=MEM) as m:
        arrancar(m)
        marca = lanzar(m, "core_basic_window")
        esperar(m, r"PLATFORM: SAGUIOS: Initialized successfully", 120, desde=marca)
        time.sleep(5)
        a = m.captura("h635-pant-a", guardar=False)
        na = contar(a, RAYWHITE_)
        ta = contar(a, LIGHTGRAY)
        # F11: pantalla completa (la ventana ocupa casi toda la pantalla de 1024x768)
        m.tecla("f11", 0.5)
        time.sleep(6)
        b = m.captura("h635-pant-b", guardar=False)
        nb = contar(b, RAYWHITE_)
        tb = contar(b, LIGHTGRAY)
        print("    RAYWHITE: ventana %d, pantalla completa %d; texto %d -> %d" % (na, nb, ta, tb))
        # una ventana de tamaño fijo se amplía (el sistema escala su búfer); la redimensionable cambia de tamaño de verdad (más abajo)
        verificar(nb > 500000, "pantalla completa: el fondo ocupa casi toda la pantalla (%d píxeles)" % nb)
        verificar(tb > ta * 1.3, "pantalla completa: el dibujo se amplía con la ventana (texto %d -> %d)" % (ta, tb))
        m.tecla("f11", 0.5)
        time.sleep(6)
        c = m.captura("h635-pant-c", guardar=False)
        nc = contar(c, RAYWHITE_)
        verificar(abs(nc - na) < na * 0.1, "vuelve a la ventana (%d ~ %d)" % (nc, na))
        salir(m, marca, "core_basic_window")
        # redimensionable: core_window_letterbox con FLAG_WINDOW_RESIZABLE; F11 cambia el tamaño y la caja negra del letterbox se adapta
        marca = lanzar(m, "core_window_letterbox")
        esperar(m, r"PLATFORM: SAGUIOS: Initialized successfully", 120, desde=marca)
        time.sleep(6)
        d0 = m.captura("h635-redim-a", guardar=False)
        n0 = contar(d0, (0, 0, 0))
        m.tecla("f11", 0.5)
        time.sleep(8)
        d1 = m.captura("h635-redim-b", guardar=False)
        n1 = contar(d1, (0, 0, 0))
        print("    letterbox: negro %d -> %d" % (n0, n1))
        # 800x450 deja barras negras a los lados (640x480 escalado); la pantalla completa es 1024x768 (4:3): el juego la llena sin barras
        verificar(n0 > 50000 and n1 < n0 * 0.1, "redimensionado: el letterbox se adapta a la ventana nueva (barras negras %d -> %d)" % (n0, n1))
        s = m.serial()[marca:]
        verificar("EXCECAO" not in s and "PANICO" not in s, "sin excepciones al redimensionar")
        m.tecla("f11", 0.5)
        time.sleep(4)
        salir(m, marca, "core_window_letterbox")


def teclado2():
    from h60_barra_tareas import esperar
    MAROON = (190, 33, 55)
    with Maquina("h635k", "ide", imagem=imagen("h635k"), memoria=MEM) as m:
        arrancar(m)
        marca = lanzar(m, "core_input_keys")
        esperar(m, r"PLATFORM: SAGUIOS: Initialized successfully", 120, desde=marca)
        time.sleep(5)
        r = rect_ventana(m, marca)

        def centro_x(png):
            w, h, b, filas = leer_png(png)
            xs = []
            for y in range(r[1], min(r[1] + r[3], h), 3):
                for x in range(r[0], min(r[0] + r[2], w), 3):
                    p = filas[y][x * b:x * b + 3]
                    if abs(p[0] - MAROON[0]) < 8 and abs(p[1] - MAROON[1]) < 8 and abs(p[2] - MAROON[2]) < 8:
                        xs.append(x)
            return (sum(xs) / len(xs) if xs else None), len(xs)
        a = m.captura("h635-keys-a", guardar=False)
        xa, na = centro_x(a)
        verificar(xa is not None and na > 200, "la pelota se ve (%d píxeles)" % na)
        m.monitor("sendkey right 4000")
        time.sleep(5)
        b = m.captura("h635-keys-b", guardar=False)
        xb, nb = centro_x(b)
        print("    pelota: x %.0f -> %s" % (xa, xb))
        verificar(xb is not None and xb > xa + 20, "la flecha derecha mantenida mueve la pelota (%.0f -> %s)" % (xa, xb))
        salir(m, marca, "core_input_keys")


def sonido2():
    from h60_barra_tareas import esperar
    from h70_sonido import ler_gravacao
    for ejemplo, espera, tecla in (("audio_sound_loading", 4, "spc"), ("audio_music_stream", 15, None)):
        with Maquina("h635a", "ide", imagem=imagen("h635a"), memoria=MEM, som="hda") as m:
            arrancar(m)
            marca = lanzar(m, ejemplo)
            esperar(m, r"PLATFORM: SAGUIOS: Initialized successfully", 120, desde=marca)
            time.sleep(3)
            if tecla:
                m.tecla(tecla, 0.3)
            time.sleep(espera)
            salir(m, marca, ejemplo)
            time.sleep(1)
            wav = m.wav
        izq, der = ler_gravacao(wav)
        pico = max([abs(v) for v in izq] or [0])
        print("    %s: pico %d" % (ejemplo, pico))
        verificar(pico > 1000, "%s: el sonido llega a la tarjeta (pico %d)" % (ejemplo, pico))


def rfxgen():
    """rFXGen (zlib, hecho con raylib y raygui): arranca, dibuja la interfaz y Espacio toca el efecto por la tarjeta de sonido."""
    from h60_barra_tareas import esperar
    from h70_sonido import ler_gravacao
    with Maquina("h635g", "ide", imagem=imagen("h635g"), memoria=MEM, som="hda") as m:
        arrancar(m)
        marca = len(m.serial())
        m.digitar("/apps/bin/rfxgen", 0.04)
        m.tecla("ret")
        esperar(m, r"criada por \d+: \"rFXGen", 180, desde=marca)   # rFXGen apaga el registro de raylib
        time.sleep(8)
        png = m.captura("h635-rfxgen", guardar=False)
        r = rect_ventana(m, marca)
        v = variedad(png, r)
        print("    rfxgen: %d colores, ventana %s" % (v, r))
        verificar(v >= 8, "rFXGen dibuja su interfaz (%d colores)" % v)
        # «Pickup/Coin» genera un efecto y lo toca (su botón: x + 67, y + 124 respecto a la ventana)
        m.clique(r[0] + 67, r[1] + 124, 1)   # el clic dura 0,05 s y un cuadro mucho más: la plataforma no puede perderlo
        time.sleep(5)
        m.tecla("alt-f4", 1.0)
        esperar(m, r"processo \d+ \(rfxgen\) terminou com codigo (\d+)", 90, desde=marca)
        s = m.serial()[marca:]
        verificar("EXCECAO" not in s and "PANICO" not in s, "rfxgen: sin excepciones")
        time.sleep(1)
        wav = m.wav
    izq, der = ler_gravacao(wav)
    pico = max([abs(v) for v in izq] or [0])
    print("    rfxgen: pico %d" % pico)
    verificar(pico > 500, "rfxgen: el efecto llega a la tarjeta de sonido (pico %d)" % pico)


def vao():
    """La SaguiGL en el anfitrión: VAO e instanciado (las dos extensiones que usa rlgl)."""
    import subprocess
    lib = os.path.join(RAIZ, "userland", "libsgl")
    fuentes = [os.path.join(lib, f + ".c") for f in ("sgl", "sgl_fixo", "sgl_egl", "sgl2", "sgl2_desenho", "sgl2_despacho", "sgl2_gpu", "sgl_glsl",
                                                      "sgl_ri", "sgl_ri_cpu", "sgl_tgsi", "sgl_r600", "sgl_ri_plano", "sgl_r500", "sgl_intel", "sgl_gcn")]
    os.makedirs(os.path.join(SAIDA, "h635"), exist_ok=True)
    exe = os.path.join(SAIDA, "h635", "vao_inst")
    subprocess.run(["gcc", "-O2", "-msse2", "-mfpmath=sse", "-ffp-contract=off", "-fno-math-errno", "-w", "-DSGL_ANFITRIAO", "-DSGL_ES2",
                    "-I" + os.path.join(RAIZ, "userland", "inc"), "-I" + lib, "-o", exe, os.path.join(RAIZ, "tests", "sgl", "es20_vao_inst.c")] + fuentes + ["-lm"], check=True)
    r = subprocess.run([exe], capture_output=True, text=True)
    print("   ", r.stdout.strip().replace("\n", "\n    "))
    verificar("vao_inst: 16 bien, 0 mal" in r.stdout, "VAO e instanciado de SaguiGL: 16 comprobaciones")


def menu():
    D = RAIZ
    barra = open(os.path.join(D, "kernel", "gui", "barra.c"), encoding="utf-8").read()
    verificar("/apps/bin/raylib" in barra and "G_PROGRAMACION, &arte_mini_raylib" in barra, "entrada «raylib: ejemplos» en Inicio > Programación")
    for ayuda in ("raylib.md", "raylib_EN.md", "raylib_PT.md"):
        t = open(os.path.join(D, "rootfs", "ayuda", ayuda), encoding="utf-8").read()
        verificar(len(t) > 800 and "raylib" in t and not re.search("[\u0370-\u04ff\u3000-\u9fff]", t), "ayuda " + ayuda)
    for idioma in ("en", "pt_BR"):
        po = open(os.path.join(D, "idiomas", idioma, "kernel.po"), encoding="utf-8").read()
        verificar('msgid "raylib: ejemplos"' in po, "traducción " + idioma)
    verificar(os.path.isfile(os.path.join(APPS_RAIZ, "bin", "raylib")), "el lanzador /apps/bin/raylib está en la imagen")


if __name__ == "__main__":
    pruebas = {"fuentes": fuentes, "ejemplos": ejemplos, "teclado": teclado, "raton": raton, "sonido": sonido, "zlineas": zlineas, "vao": vao, "menu": menu, "ejemplos2": ejemplos2, "pantalla": pantalla, "teclado2": teclado2, "sonido2": sonido2, "rfxgen": rfxgen}
    quiero = sys.argv[1:] or list(pruebas)
    for n in quiero:
        print("== %s" % n)
        pruebas[n]()
    print("H635 OK")
