#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H675 (D675) - Luanti 5.18.1 (antes Minetest) sobre SDL 2 y OpenGL ES 2.0 de SaguiGL: prueba de viabilidad.

  fuentes       lo versionado: script con las sumas SHA-256, parche, luanti.mk apagado de serie, licencias, decisión y terceros;
  sombreadores  en el PC, sin QEMU: los sombreadores que usa Luanti en OpenGL ES 2.0 (los de builtin e Irrlicht, con las
                definiciones que pone el motor) compilan en el compilador de GLSL de SaguiGL, y los que no, son los apuntados;
  saguios       en QEMU (por la CPU): menú principal, «New», crear un mundo de devtest, jugarlo, mirar y andar (la posición
                cambia), captura, y sin excepciones ni errores de fichero; salir y que el mundo siga ahí;
  multi         el transporte UDP: un servidor en un proceso y un cliente en otro, por 127.0.0.1, sin salir de la máquina;
  voxelibre     VoxeLibre (el juego de serie de las privadas) por la CPU con 1 GB: primer cuadro, dibuja, sin errores, sale bien;
  virgl         por la GPU con VirGL (se omite sin pantalla con GL): todos los dibujos en la GPU (también las líneas), los
                envíos en lotes (más de 30 cuadros/s), los VBO en la GPU y una captura hecha dentro del sistema (sin screendump con GL);
  medidas       (solo si se pide) FPS, tiempo de carga y memoria: medidas VISION MB [CPU] [ajuste=valor ...]
                SAGUI_VIRGL=1: por la GPU con VirGL (pantalla con GL). SAGUI_CAPTURA=nombre: guarda la pantalla.
                LUANTI_JUEGO=mineclone2: con VoxeLibre en vez de devtest. LUANTI_ENTORNO: variables para Luanti (SGL2_PERFIL=1).

Necesita la imagen con Luanti (tools/luanti_fuentes.sh y make LUANTI=1); sin ella, saguios y multi se omiten.
Uso: h675_luanti.py [fuentes] [sombreadores] [saguios] [menu] [sonido] [multi] [voxelibre] [virgl]   (sin nada: todo menos medidas)
"""
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, FalhaTeste, RAIZ, APPS_RAIZ, SAIDA, tem_gl  # noqa: E402

D = os.path.join(RAIZ, "userland", "terceros", "luanti")
MUNDO = "/root/.minetest/worlds/"


def ler(*p):
    with open(os.path.join(RAIZ, *p), encoding="utf-8") as f:
        return f.read()


def fuentes():
    sh = ler("tools", "luanti_fuentes.sh")
    verificar(len(re.findall(r"[0-9a-f]{64}", sh)) >= 3, "las tres descargas (Luanti, FreeType y zstd) con su SHA-256")
    for f in ("ORIGEM.md", "leeme.txt", "luanti.mk", "parches/0001-saguios.patch", "datos/minetest.conf"):
        verificar(os.path.isfile(os.path.join(D, f)), "existe " + f)
    mk = ler("userland", "terceros", "luanti", "luanti.mk")
    verificar("LUANTI ?= 0" in mk, "apagado de serie (LUANTI=0)")
    verificar("' TLS '" in mk, "el enlace falla si queda un thread_local (no hay TLS)")
    verificar("userland/terceros/luanti/fuentes" in ler(".gitignore"), "las fuentes no van en git")
    r = subprocess.run(["git", "-C", RAIZ, "ls-files", "userland/terceros/luanti"], capture_output=True, text=True)
    verificar("/fuentes/" not in r.stdout, "ninguna fuente descargada versionada")
    verificar("**Luanti 5.18.1**" in ler("docs", "terceros.md"), "fila en docs/terceros.md")
    for f in ("luanti.md", "luanti_EN.md", "luanti_PT.md"):
        verificar(ler("rootfs", "ayuda", f).startswith("<!-- categoria: Juegos y aplicaciones;"), "ayuda %s con su categoría" % f)
    b = ler("kernel", "gui", "barra.c")
    verificar('"/apps/bin/luanti"' in b and '{ "luanti", CJ_ACCION }' in b, "Luanti en Inicio > Juegos > Acción y aventura")
    verificar("## D675." in ler("docs", "decisoes.md"), "decisión D675")
    # D675 (2026-12-20): VoxeLibre, el juego de serie de las privadas; fuera de git, con su suma, y sus rutas acortadas
    vl = ler("tools", "voxelibre_fuentes.sh")
    verificar(re.search(r"SHA256=[0-9a-f]{64}", vl) and "VERSAO=0.92.4" in vl, "VoxeLibre fijado a la 0.92.4 con su SHA-256")
    verificar("113" in vl and "mod.conf" in vl, "VoxeLibre: rutas acortadas para el instalador, solo con el nombre del mod en mod.conf")
    verificar("/userland/terceros/luanti/voxelibre" in ler(".gitignore") and "/voxelibre/" not in r.stdout, "VoxeLibre no va en git")
    verificar("default_game = mineclone2" in mk and "menu_last_game = mineclone2" in mk, "VoxeLibre es el juego de serie (si está)")
    verificar("**VoxeLibre 0.92.4**" in ler("docs", "terceros.md"), "fila de VoxeLibre en docs/terceros.md")
    for f in os.listdir(os.path.join(D, "sagui")):
        if f.endswith((".cpp", ".h", ".py")):
            t = ler("userland", "terceros", "luanti", "sagui", f)
            verificar("SPDX-License-Identifier" in t, "licencia en sagui/" + f)
            verificar(not re.search("[Ͱ-ϿЀ-ӿ　-鿿]", t), "sin otros alfabetos en sagui/" + f)


# ---- sombreadores: lo que antepone src/client/shader.cpp con OpenGL ES 2.0 (GLSL 1.00)
CAB = """#version 100
#define CENTROID_
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
precision highp sampler2D;
#else
precision mediump float;
precision mediump sampler2D;
#endif
#define ATTRIBUTE_(n) attribute
"""
CAB_V = """uniform highp mat4 mWorldView;
uniform highp mat4 mWorldViewProj;
uniform mediump mat4 mTexture;
ATTRIBUTE_(0) highp vec4 inVertexPosition;
ATTRIBUTE_(1) mediump vec3 inVertexNormal;
ATTRIBUTE_(2) lowp vec4 inVertexColor_raw;
ATTRIBUTE_(4) mediump vec2 inTexCoord0;
ATTRIBUTE_(5) mediump vec2 inTexCoord1;
ATTRIBUTE_(6) mediump vec4 inVertexTangent;
ATTRIBUTE_(7) mediump vec4 inVertexBinormal;
#define VARYING_ varying
#define inVertexColor (inVertexColor_raw.bgra)
"""
CAB_F = "#define VARYING_ varying\n#define baseTexture texture0\n"
MATERIALES = ("BASIC", "ALPHA", "LIQUID_TRANSPARENT", "LIQUID_OPAQUE", "WAVING_LEAVES", "WAVING_PLANTS", "OPAQUE", "WAVING_LIQUID_BASIC",
              "WAVING_LIQUID_TRANSPARENT", "WAVING_LIQUID_OPAQUE", "PLAIN", "PLAIN_ALPHA")
ONDAS = {"ENABLE_WAVING_WATER": 1, "WATER_WAVE_HEIGHT": "1.0", "WATER_WAVE_LENGTH": "20.0", "WATER_WAVE_SPEED": "5.0",
         "ENABLE_WAVING_LEAVES": 1, "ENABLE_WAVING_PLANTS": 1, "ENABLE_TONE_MAPPING": 1, "MATERIAL_WAVING_LIQUID": 1,
         "MATERIAL_WATER_REFLECTIONS": 0, "USE_DISCARD_REF": 1}
PERFILES = {
    "minimo": {"ENABLE_WAVING_WATER": 0, "ENABLE_WAVING_LEAVES": 0, "ENABLE_WAVING_PLANTS": 0, "ENABLE_TONE_MAPPING": 0,
               "MATERIAL_WAVING_LIQUID": 0, "MATERIAL_WATER_REFLECTIONS": 0, "USE_DISCARD": 1},
    "ondas": ONDAS,
    "posproceso": dict(ONDAS, ENABLE_BLOOM=1, ENABLE_AUTO_EXPOSURE=1, ENABLE_SSAA=1, SSAA_SCALE="2.0", ENABLE_DITHERING=1,
                       VOLUMETRIC_LIGHT=1),
}
# Errores del propio Luanti con GLSL 1.00 (asigna un vec2 a un vec4); es el 3D entrelazado, que aquí no se usa.
CONOCIDOS = {"3d_interlaced_merge/opengl_vertex.glsl"}


def sombreadores():
    base = os.path.join(D, "fuentes", "client", "shaders")
    if not os.path.isdir(base):
        print("    OMITIDA: sin las fuentes (tools/luanti_fuentes.sh)")
        return
    import h475_saguigl2 as h475
    lib = os.path.join(RAIZ, "userland", "libsgl")
    exe = h475.compilar("es20_ri", os.path.join(RAIZ, "tests/sgl/es20_ri.c"), [os.path.join(lib, f) for f in ("sgl_glsl.c", "sgl_ri.c", "sgl_ri_cpu.c")])
    tmp = os.path.join(SAIDA, "h675.glsl")
    bien, mal, maximo = 0, [], 0

    def compilar(tipo, txt, nome):
        nonlocal bien, maximo
        with open(tmp, "w", encoding="utf-8") as f:
            f.write(txt)
        r = subprocess.run([exe, tipo, tmp], capture_output=True, text=True)
        if r.returncode == 0:
            bien += 1
            maximo = max(maximo, int(re.search(r"(\d+) instrucciones", r.stdout).group(1)))
        else:
            mal.append((nome, r.stdout.strip()[:120]))

    for sub, _, fs in os.walk(base):
        for f in sorted(fs):
            rel, txt = os.path.relpath(os.path.join(sub, f), base), open(os.path.join(sub, f), encoding="utf-8").read()
            v = f.endswith(".vsh") or "vertex" in f
            if rel.startswith("Irrlicht"):
                compilar("v" if v else "f", "#version 100\n" + txt, rel)
                continue
            for d in PERFILES.values():
                for mt in range(len(MATERIALES)) if "nodes_shader" in rel else (0,):
                    defs = "".join("#define TILE_MATERIAL_%s %d\n" % (n, i) for i, n in enumerate(MATERIALES))
                    defs += "".join("#define %s %s\n" % x for x in d.items()) + "#define MATERIAL_TYPE %d\n" % mt
                    compilar("v" if v else "f", CAB + defs + (CAB_V if v else CAB_F) + "#line 0\n" + txt, rel)
    print("    %d compilaciones bien; la mayor, %d instrucciones de la RI; mal: %s" % (bien, maximo, sorted({n for n, _ in mal})))
    verificar(bien >= 150 and {n for n, _ in mal} == CONOCIDOS, "los sombreadores de Luanti compilan en SaguiGL (menos los apuntados): %s" % mal[:2])


# ---- en el sistema
def hay_luanti():
    if os.path.isfile(os.path.join(APPS_RAIZ, "bin", "luanti")):
        return True
    print("    OMITIDA: la imagen no lleva Luanti (tools/luanti_fuentes.sh y make LUANTI=1)")
    return False


def maquina(nome, memoria="1024M", nucleos=1, som=None, gl=False):
    img = imagem_de_teste("h675", ["--vesa", "--apps", APPS_RAIZ] + (["--smp"] if nucleos > 1 else []))
    virgl = ["-vga", "none", "-device", "virtio-vga-gl", "-display", "sdl,gl=on"] if gl or os.environ.get("SAGUI_VIRGL") == "1" else None
    return Maquina(nome, "ide", imagem=img, memoria=memoria, nucleos=nucleos, extras=virgl, som=som)


def arrancar(m):
    from h60_barra_tareas import esperar
    import h136_opentyrian as h136
    esperar(m, r"sagui:/\$", 150)
    time.sleep(4)
    h136.focar_terminal(m)
    return esperar


def orden(m, texto, pausa=1.0):
    m.digitar(texto, 0.03)
    m.tecla("ret")
    time.sleep(pausa)


def sin_fallos(s):
    for malo in ("EXCECAO", "PANICO", "[LUANTI] senal", "IO error", "peaked at 4.29497e+06"):
        verificar(malo not in s, "sin «%s» en el registro" % malo)


def posicion(m, marca):
    g = re.findall(r"MEDIDA fps ([\d.]+) dibujo_ms ([\d.]+) vision (\d+) pos (-?[\d.]+),(-?[\d.]+),(-?[\d.]+)", m.serial()[marca:])
    return [float(x) for x in g[-1]] if g else None


def vista(m, marca):
    """(giro, inclinación) de la cámara, en grados."""
    g = re.findall(r"MEDIDA camara (-?[\d.]+),(-?[\d.]+)", m.serial()[marca:])
    return tuple(abs(float(x)) for x in g[-1]) if g else None


def saguios():
    if not hay_luanti():
        return
    with maquina("h675") as m:
        esperar = arrancar(m)
        orden(m, "mkdir /root/.minetest; cp /apps/luanti/minetest.conf /root/.minetest/")
        orden(m, "echo 'fixed_map_seed = sagui' >> /root/.minetest/minetest.conf")
        marca = len(m.serial())
        orden(m, "LUANTI_INFO=1 /apps/bin/luanti")
        esperar(m, r"Initialized main menu", 90, desde=marca)
        s = m.serial()[marca:]
        verificar("SaguiGL 2.0 (CPU)" in s and "OpenGL ES 2" in s, "contexto de OpenGL ES 2.0 de la SDL 2 (SaguiGL por la CPU)")
        t = re.search(r"\[LUANTI\] textos: idioma (\S+), (\d+) traducciones", s)
        verificar(t and t.group(1) == "es" and int(t.group(2)) > 1000, "textos en español, del catálogo de Luanti (%s)" % (t.groups() if t else None,))
        time.sleep(4)
        m.captura("H675-1-menu")
        m.clique(884, 513)                      # New
        time.sleep(2)
        for t in "mundo":
            m.tecla(t, 0.2)
        time.sleep(1)
        m.captura("H675-2-crear-mundo")
        m.tecla("ret")
        esperar(m, r"Initializing world at \S+/mundo", 30, desde=marca)
        verificar(True, "el menú crea el mundo «mundo»")
        time.sleep(2)
        m.clique(844, 561)                      # Play Game
        t = esperar(m, r"MEDIDA primer_cuadro_s ([\d.]+)", 200, desde=marca)
        esperar(m, r"MEDIDA fps", 60, desde=marca)
        time.sleep(12)                          # el terreno de alrededor
        verificar(vista(m, marca) == (0.0, 0.0), "la vista empieza al frente, sin un giro por centrar el ratón (%s)" % (vista(m, marca),))
        for _ in range(12):
            m.monitor("mouse_move 0 10")   # desplazamiento crudo (mouse_mover es absoluto)
            time.sleep(0.05)
        time.sleep(6)
        v = vista(m, marca)
        verificar(v[0] == 0 and 5 < v[1] < 60, "el ratón capturado inclina la vista hacia el suelo (%s)" % (v,))
        antes = posicion(m, marca)
        m.monitor("sendkey w 3000")
        time.sleep(13)
        m.captura("H675-3-andando")
        depois = posicion(m, marca)
        dist = ((antes[3] - depois[3]) ** 2 + (antes[5] - depois[5]) ** 2) ** 0.5
        print("    primer cuadro a los %s s de abrir el programa (con el menú); %.1f cuadros/s (visión %d); anda %.1f bloques"
              % (t, depois[0], depois[2], dist))
        verificar(dist > 3, "la W mueve al jugador por el mundo (%.1f bloques)" % dist)
        m.tecla("i")                            # inventario
        time.sleep(3)
        m.captura("H675-4-inventario")
        m.tecla("esc")
        time.sleep(2)
        m.tecla("alt-f4")
        c = esperar(m, r"processo \d+ \(luanti\) terminou com codigo (-?\d+)", 90, desde=marca)
        verificar(c == "0", "sale con código 0 (%s)" % c)
        verificar("ServerMap: Saved map" in m.serial()[marca:], "el servidor guarda el mundo al salir")
        picos = [float(x) for x in re.findall(r"\[luanti \d+\] \[LUANTI\] [^\n]*Maximum lag peaked at ([\d.]+)", m.serial()[marca:])]
        verificar(picos and max(picos) < 1.5, "guardar el mundo nuevo no para el servidor (pico de %.2f s; antes 1,8-3,1)" % max(picos or [0]))
        time.sleep(2)
        marca = len(m.serial())
        orden(m, "LUANTI_INFO=1 /apps/bin/luanti --go --gameid devtest --world " + MUNDO + "mundo")
        esperar(m, r"MEDIDA fps", 200, desde=marca)
        depois2 = posicion(m, marca)
        verificar(abs(depois2[3] - depois[3]) < 3 and abs(depois2[5] - depois[5]) < 3, "al volver, el jugador sigue donde estaba")
        sin_fallos(m.serial())


def menu():
    """D675 (fase 2): Inicio > Juegos > Acción y aventura > Luanti abre el programa, con su título en la barra de la ventana."""
    if not hay_luanti():
        return
    from h60_barra_tareas import painel, submenu_pelo_mouse, clicar_aqui
    with maquina("h675i") as m:
        esperar = arrancar(m)
        marca = len(m.serial())
        m.clique(40, 12)
        p = painel(m, marca)
        sub = submenu_pelo_mouse(m, p, "Juegos", "Luanti")
        verificar("Luanti" in sub["linhas"], "Juegos > Acción y aventura contiene Luanti (%s)" % ", ".join(sub["linhas"]))
        time.sleep(0.5)
        m.captura("H675-7-menu-inicio")
        marca = len(m.serial())
        clicar_aqui(m)
        esperar(m, r"inicio -> /apps/bin/luanti", 20, desde=marca)
        esperar(m, r"\[LUANTI\] escala: lienzo", 90, desde=marca)
        time.sleep(25)
        m.captura("H675-8-titulo")
        verificar(True, "el menú abre Luanti (mirar en H675-8 el título de la ventana)")
        m.tecla("alt-f4")
        c = esperar(m, r"processo \d+ \(luanti\) terminou com codigo (-?\d+)", 60, desde=marca)
        verificar(c == "0", "sale con código 0 (%s)" % c)


# Un mod de mundo solo para la prueba: al entrar, el sonido mono de devtest en bucle, 6 bloques a la derecha del jugador
# (mira hacia +Z al empezar, así que la derecha es +X) y, 2 s después, el estéreo sin posición.
MOD_SONIDO = (
    "core.register_on_joinplayer(function(p) core.after(4, function() local q = p:get_pos(); "
    "core.sound_play('soundstuff_mono', {pos = {x = q.x + 6, y = q.y + 1.5, z = q.z}, gain = 1.0, max_hear_distance = 60, loop = true}) "
    "end) end)")


def canales(wav, desde_s, hasta_s):
    """RMS de los canales izquierdo y derecho del WAV de QEMU (48 kHz, 16 bits, estéreo) entre dos instantes."""
    import array
    import math
    with open(wav, "rb") as f:
        d = f.read()
    i = d.find(b"data") + 8
    a = array.array("h", d[i:i + (len(d) - i) // 4 * 4])
    a = a[int(desde_s * 48000) * 2:int(hasta_s * 48000) * 2]
    if not a:
        return 0.0, 0.0
    e = math.sqrt(sum(x * x for x in a[0::2]) / (len(a) / 2))
    r = math.sqrt(sum(x * x for x in a[1::2]) / (len(a) / 2))
    return e, r


def sonido():
    """D675 (fase 2): el sonido de Luanti (OpenAL y vorbisfile propios) sale por la tarjeta, situado en el espacio."""
    if not hay_luanti():
        return
    with maquina("h675s", som="hda") as m:
        esperar = arrancar(m)
        w = MUNDO + "sonido"
        orden(m, "mkdir /root/.minetest; cp /apps/luanti/minetest.conf /root/.minetest/")
        orden(m, "mkdir -p %s/worldmods/sonido" % w)
        orden(m, "echo 'name = sonido' > %s/worldmods/sonido/mod.conf" % w, 0.5)
        orden(m, "echo \"%s\" > %s/worldmods/sonido/init.lua" % (MOD_SONIDO, w), 0.5)
        marca = len(m.serial())
        t0 = time.time()
        orden(m, "LUANTI_INFO=1 /apps/bin/luanti --go --gameid devtest --world " + w)
        esperar(m, r"MEDIDA fps", 200, desde=marca)
        s = m.serial()[marca:]
        verificar("Audio: Global Initialized: OpenAL 1.1" in s, "OpenAL propio abierto (%s)" %
                  (re.findall(r"Audio: [^\r\n]*", s)[:2],))
        time.sleep(14)
        t1 = time.time()
        m.tecla("alt-f4")
        esperar(m, r"processo \d+ \(luanti\) terminou", 90, desde=marca)
        s = m.serial()[marca:]
        verificar("Error decoding" not in s and "Failed to load sound" not in s, "los .ogg de devtest se decodifican (stb_vorbis)")
        sin_fallos(m.serial())
    # el WAV se cierra al apagar: los últimos 8 s antes de cerrar Luanti
    total = (os.path.getsize(m.wav) - 44) / 192000.0
    fin = total - (time.time() - t1) - 1
    e, r = canales(m.wav, max(0, fin - 8), fin)
    print("    RMS izquierda %.0f, derecha %.0f (de %.0f s grabados)" % (e, r, total))
    verificar(r > 200, "suena (RMS del canal derecho %.0f)" % r)
    verificar(r > 2 * e, "la fuente a la derecha del jugador suena más por la derecha (%.0f contra %.0f)" % (r, e))


def multi():
    if not hay_luanti():
        return
    with maquina("h675m") as m:
        esperar = arrancar(m)
        marca = len(m.serial())
        orden(m, "/apps/bin/luanti --server --gameid devtest --world " + MUNDO + "srv --port 30123 &")
        esperar(m, r"listening on \S+:30123", 90, desde=marca)
        verificar(True, "el servidor, sin ventana, escucha en el puerto UDP 30123")
        time.sleep(2)
        marca2 = len(m.serial())
        orden(m, "/apps/bin/luanti --go --address 127.0.0.1 --port 30123 --name prueba --password clave")
        esperar(m, r"prueba \[127\.0\.0\.1\] joins game", 120, desde=marca2)
        esperar(m, r"MEDIDA fps", 120, desde=marca2)
        time.sleep(10)
        m.captura("H675-5-servidor-local")
        pids = set(re.findall(r"\[luanti (\d+)\]", m.serial()[marca:]))
        verificar(len(pids) == 2, "son dos procesos: el servidor y el cliente (%s)" % sorted(pids))
        p = posicion(m, marca2)
        verificar(p and p[0] > 1, "el cliente dibuja el mundo que le manda el servidor (%s cuadros/s)" % p[0])
        m.tecla("alt-f4")
        esperar(m, r"prueba leaves game|prueba timed out", 60, desde=marca2)
        verificar(True, "el servidor ve salir al jugador")
        sin_fallos(m.serial())


def captura_dentro(m, esperar, ruta, nome):
    """D675: con VirGL el QEMU no hace screendump: la captura la hace «captura» dentro del sistema y llega en base64 por el serie."""
    import base64
    k = len(m.serial())
    orden(m, "base64 %s; echo FIN64" % ruta)
    esperar(m, r"\nFIN64", 300, desde=k)
    time.sleep(2)
    s = m.serial()[k:]
    a = s.find("iVBOR")
    b = s.find("\nFIN64", a)
    verificar(a >= 0 and b > a, "la captura de dentro llega por el serie")
    t = re.sub(r"\[SAGUI\][^\n]*\n", "", s[a:b])       # mensajes del kernel colados entre medias
    t = re.sub(r"[^A-Za-z0-9+/=]", "", t)
    png = base64.b64decode(t + "=" * (-len(t) % 4))
    verificar(png[:8] == b"\x89PNG\r\n\x1a\n" and len(png) > 20000, "la captura es un PNG (%d bytes)" % len(png))
    with open(os.path.join(RAIZ, "docs", "capturas", nome + ".png"), "wb") as f:
        f.write(png)


def voxelibre():
    """D675: VoxeLibre (el juego de serie de las privadas) por la CPU con 1 GB: genera, dibuja y sale sin errores de Lua."""
    if not hay_luanti():
        return
    if not os.path.isfile(os.path.join(APPS_RAIZ, "luanti", "games", "mineclone2", "game.conf")):
        print("    OMITIDA: la imagen no lleva VoxeLibre (tools/voxelibre_fuentes.sh)")
        return
    with maquina("h675l") as m:
        esperar = arrancar(m)
        orden(m, "mkdir /root/.minetest; cp /apps/luanti/minetest.conf /root/.minetest/; grep -c mineclone2 /root/.minetest/minetest.conf")
        for l in ["fixed_map_seed = sagui"]:
            orden(m, "echo '%s' >> /root/.minetest/minetest.conf" % l, 0.5)
        marca = len(m.serial())
        orden(m, "LUANTI_INFO=1 /apps/bin/luanti --go --gameid mineclone2 --world " + MUNDO + "vl")
        t = esperar(m, r"MEDIDA primer_cuadro_s ([\d.]+)|terminou com codigo", 400, desde=marca)
        s = m.serial()[marca:]
        verificar("terminou com codigo" not in s, "VoxeLibre llega al primer cuadro (%s s)" % t)
        verificar("Must only be called in a mapgen thread" not in s, "el generador de VoxeLibre ve su hilo (pthread_self, D675)")
        verificar("media/" not in s or "IO error" not in s, "sin copiar los medios a la caché (en la RAM)")
        time.sleep(30)
        s = m.serial()[marca:]
        g = re.findall(r"MEDIDA fps ([\d.]+) dibujo_ms ([\d.]+)", s)
        ram = re.findall(r"MEDIDA ram_kb (\d+) libre_kb (\d+)", s)
        print("    VoxeLibre por la CPU, 1 GB: primer cuadro %s s; %s cuadros/s; memoria usada/libre %s KB" % (t, g[-1][0] if g else "-", ram[-1] if ram else "-"))
        verificar(g and float(g[-1][0]) > 3, "VoxeLibre dibuja (%s cuadros/s)" % (g[-1][0] if g else "-"))
        verificar("ERROR[" not in s.replace("ERROR[Main]: Irrlicht", ""), "sin errores en el registro de Luanti")
        m.captura("H675-10-voxelibre")
        m.tecla("alt-f4")
        r = esperar(m, r"\(luanti\) terminou com codigo (-?\d+)", 120, desde=marca)
        verificar(r == "0", "VoxeLibre sale bien (código %s)" % r)
        sin_fallos(m.serial()[marca:])


def virgl():
    """D675: Luanti por la GPU con VirGL: nada vuelve a la CPU, los envíos van en lotes y se ve bien."""
    if not hay_luanti():
        return
    if not tem_gl():
        print("    OMITIDA: este QEMU no puede abrir una pantalla con GL (virtio-vga-gl, display sdl,gl=on)")
        return
    with maquina("h675v", gl=True) as m:
        esperar = arrancar(m)
        orden(m, "mkdir /root/.minetest; cp /apps/luanti/minetest.conf /root/.minetest/")
        for l in ["viewing_range = 40", "fixed_map_seed = sagui", "undersampling = 1"]:
            orden(m, "echo '%s' >> /root/.minetest/minetest.conf" % l, 0.5)
        orden(m, "captura -t 40 /root/v.png &")
        marca = len(m.serial())
        orden(m, "SGL2_PERFIL=1 LUANTI_INFO=1 /apps/bin/luanti --go --gameid devtest --world " + MUNDO + "virgl")
        esperar(m, r"MEDIDA primer_cuadro_s", 300, desde=marca)
        esperar(m, r"perfil 200:[\s\S]*?perfil 200:", 120, desde=marca)
        time.sleep(30)
        s = m.serial()[marca:]
        rend = re.findall(r"Irrlicht: Renderer: ([^\r\n]+)", s)
        verificar(rend and "VirGL" in rend[-1], "el dibujo va por VirGL (%s)" % (rend[-1:] or "-"))
        p = re.findall(r"perfil 200: (\d+) Mc/cuadro; dib (\d+) x (\d+) kc, leer (\d+) x (\d+) kc.*?, (\d+) KB vert, (\d+) CPU", s)
        verificar(len(p) >= 2, "el perfil de SaguiGL 2.0 (SGL2_PERFIL) sale en el registro")
        u = p[-1]
        print("    perfil: %s Mciclos/cuadro, %s dibujos de %s kciclos, %s lectura(s) de %s kciclos, %s KB de vertices, %s por la CPU" % u)
        verificar(u[6] == "0", "ningún dibujo vuelve a la CPU (las líneas también van por la GPU)")
        verificar(int(u[3]) <= 1, "una sola lectura del cuadro por cuadro (%s)" % u[3])
        verificar(int(u[5]) < 1000, "los VBO viven en la GPU: menos de 1 MB de vértices por cuadro en el flujo (%s KB; antes 2500)" % u[5])
        g = re.findall(r"MEDIDA fps ([\d.]+)", s)
        verificar(g and float(g[-1]) > 30, "más de 30 cuadros/s con VirGL (%s; antes de los lotes, 20)" % (g[-1] if g else "-"))
        esperar(m, r"\(captura\) terminou com codigo 0", 60, desde=marca)
        m.tecla("alt-f4")
        r = esperar(m, r"\(luanti\) terminou com codigo (-?\d+)", 60, desde=marca)
        verificar(r == "0", "Luanti sale bien (código %s)" % r)
        time.sleep(5)
        import h136_opentyrian as h136
        h136.focar_terminal(m)
        captura_dentro(m, esperar, "/root/v.png", "H675-9-virgl")
        sin_fallos(m.serial()[marca:])


def medidas(args):
    vision, mem = args[0], args[1]
    resto = args[2:]
    nucleos = int(resto.pop(0)) if resto and resto[0].isdigit() else 1
    with maquina("h675x", memoria=mem + "M", nucleos=nucleos) as m:
        esperar = arrancar(m)
        orden(m, "mkdir /root/.minetest; cp /apps/luanti/minetest.conf /root/.minetest/")
        for l in ["viewing_range = " + vision, "fixed_map_seed = sagui"] + resto:
            orden(m, "echo '%s' >> /root/.minetest/minetest.conf" % l, 0.5)
        marca = len(m.serial())
        # LUANTI_ENTORNO: variables de más para Luanti (p. ej. SGL2_PERFIL=1, perfil de SaguiGL 2.0 por la GPU)
        entorno = os.environ.get("LUANTI_ENTORNO", "")
        juego = os.environ.get("LUANTI_JUEGO", "devtest")      # D675: mineclone2 = VoxeLibre
        orden(m, (entorno + " " if entorno else "") + "LUANTI_INFO=1 /apps/bin/luanti --go --gameid " + juego + " --world " + MUNDO + "medida")
        g = None
        t = esperar(m, r"MEDIDA primer_cuadro_s ([\d.]+)|terminou com codigo", 300, desde=marca)
        time.sleep(25)
        for _ in range(12):
            m.monitor("mouse_move 0 10")
            time.sleep(0.05)
        time.sleep(17)
        if os.environ.get("SAGUI_CAPTURA"):
            m.captura(os.environ["SAGUI_CAPTURA"])
        g = re.findall(r"MEDIDA fps ([\d.]+) dibujo_ms ([\d.]+)", m.serial()[marca:])
        ram = re.findall(r"MEDIDA ram_kb (\d+) libre_kb (\d+)", m.serial()[marca:])
        rend = re.findall(r"Irrlicht: Renderer: ([^\r\n]+)", m.serial()[marca:])
        print("    visión %s, %s MB, %d CPU %s: primer cuadro %s s; fps %s; ms de dibujo %s; memoria %s; %s"
              % (vision, mem, nucleos, " ".join(resto), t, g[-1][0] if g else "-", g[-1][1] if g else "-", ram[-1] if ram else "-", rend[-1:] ))
        for l in re.findall(r"perfil \d+: [^\r\n]+", m.serial()[marca:])[-3:]:
            print("    " + l)
        if "terminou com codigo" in m.serial()[marca:] or not g:
            print(m.serial()[marca:][-1500:])


def main():
    args = sys.argv[1:]
    if args and args[0] == "medidas":
        medidas(args[1:])
        return
    for p in args or ["fuentes", "sombreadores", "saguios", "menu", "sonido", "multi", "voxelibre", "virgl"]:
        print("==", p)
        globals()[p]()
    print("H675 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
