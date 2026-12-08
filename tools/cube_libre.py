#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""cube_libre.py - genera el «paquete libre» de Cube para SaguiOS (D543) en rootfs/jogos/CubeLibre.

Los datos del Cube de 2005 son de decenas de autores con condiciones propias (docs/cube.md): no van
en git. Este paquete sí, porque todo en él es libre:
  - las 4 texturas de Aardappel (packages/aard: «completely free to use in any way you like») y sus
    17 sonidos (packages/sounds/aard: «placed in the public domain»), copiados tal cual de un paquete
    de Cube ya extraído (--paquete DIR; tools/cube_datos.sh deja uno en input_share/games/Cube);
  - todo lo demás, hecho aquí: la fuente de texto (la del propio SaguiOS, tools/fonte/sagui8x16.txt),
    la mira, los iconos, los sprites de partículas, los guiones de configuración y un mapa de
    prueba («libre1») escrito en el formato .cgz de Cube.
Uso: tools/cube_libre.py [--paquete DIR]   (sin --paquete reutiliza lo ya copiado en el destino)
"""
import gzip
import math
import os
import re
import shutil
import struct
import sys
import zlib

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEST = os.path.join(RAIZ, "rootfs", "jogos", "CubeLibre")
sys.path.insert(0, os.path.join(RAIZ, "tools"))
import mkfonte  # noqa: E402


# ---------------------------------------------------------------- PNG
def png(ruta, w, h, px, alfa=False):
    """px(x, y) -> (r, g, b[, a])"""
    n = 4 if alfa else 3
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        for x in range(w):
            raw += bytes(px(x, y)[:n])

    def trozo(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    os.makedirs(os.path.dirname(ruta), exist_ok=True)
    with open(ruta, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + trozo(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6 if alfa else 2, 0, 0, 0))
                + trozo(b"IDAT", zlib.compress(bytes(raw), 9)) + trozo(b"IEND", b""))


def lerp(a, b, t):
    return int(a + (b - a) * t)


# ---------------------------------------------------------------- fuente (512x512, rectángulos de rendertext.cpp)
def fuente():
    src = open(os.path.join(RAIZ, "userland", "terceros", "cube", "jogo", "src", "rendertext.cpp"), encoding="latin-1").read()
    rects = [tuple(map(int, m)) for m in re.findall(r"\{(\d+),(\d+),(\d+),(\d+)\},", src)][:95]
    bl = mkfonte.ler(os.path.join(RAIZ, "tools", "fonte", "sagui8x16.txt"))
    img = [[0] * 512 for _ in range(512)]
    for i, (x0, y0, x1, y1) in enumerate(rects):
        ch = chr(33 + i)
        if ch not in bl:
            continue
        cel = mkfonte.celula(bl[ch])   # 16 bytes, bit 7 = columna izquierda
        # el glifo ocupa 7 columnas de 8 y de la fila 1 a la 13: se estira a todo el rectángulo (alto 64)
        w, h = x1 - x0, y1 - y0
        for yy in range(h):
            fy = min(15, int(yy * 16 / h))
            for xx in range(w):
                fx = min(7, int(xx * 8 / max(w, 1) * 1.0))
                if cel[fy] & (0x80 >> fx):
                    img[y0 + yy][x0 + xx] = 255
    png(os.path.join(DEST, "data", "newchars.png"), 512, 512, lambda x, y: (img[y][x],) * 3)


# ---------------------------------------------------------------- imágenes de interfaz y partículas
def interfaz():
    d = os.path.join(DEST, "data")
    # mira 32x32: una cruz blanca sobre negro (se dibuja sumando)
    def mira(x, y):
        c = 15.5
        v = 255 if (abs(x - c) < 1.5 and 5 < abs(y - c) < 14) or (abs(y - c) < 1.5 and 5 < abs(x - c) < 14) else 0
        return (v, v, v)
    png(os.path.join(d, "crosshair.png"), 32, 32, mira)

    # iconos 192x192 en cuadrícula de 3x3 de 64: [0,0] y [1,0] blindajes, [2,0] ..., [2,2] salud; el resto, armas (colores distintos)
    def iconos(x, y):
        cx, cy = x // 64, y // 64
        u, v = (x % 64) - 31.5, (y % 64) - 31.5
        col = [(60, 200, 60), (230, 200, 40), (200, 200, 200), (230, 120, 40), (200, 60, 60), (80, 160, 230), (230, 80, 200), (120, 230, 230), (255, 255, 255)][cy * 3 + cx]
        if cx == 2 and cy == 2:   # salud: cruz
            on = (abs(u) < 7 and abs(v) < 24) or (abs(v) < 7 and abs(u) < 24)
        elif cy == 0 and cx < 2:  # blindaje: escudo
            on = abs(u) < 22 and -24 < v < 24 - abs(u) * 0.6
        else:                      # arma: cañón y culata
            on = (abs(v + 4) < 6 and -26 < u < 26) or (abs(v - 8) < 12 and -26 < u < -8)
        return col if on else (0, 0, 0)
    png(os.path.join(d, "items.png"), 192, 192, iconos)

    def bola(c1, c2):
        def f(x, y, n=128):
            r = math.hypot(x - n / 2 + .5, y - n / 2 + .5) / (n / 2)
            t = max(0.0, 1 - r)
            t = t * t
            return (lerp(c2[0], c1[0], t) * t // 1, lerp(c2[1], c1[1], t) * t // 1, lerp(c2[2], c1[2], t) * t // 1)
        return f
    for nome, n, c in (("ball1", 128, (255, 160, 60)), ("ball2", 128, (120, 200, 255)), ("ball3", 128, (140, 255, 120))):
        png(os.path.join(d, "martin", nome + ".png"), n, n, lambda x, y, c=c, n=n: tuple(int(v) for v in bola(c, (0, 0, 0))(x, y, n)))
    png(os.path.join(d, "martin", "smoke.png"), 64, 64, lambda x, y: tuple(int(v) for v in bola((200, 200, 200), (0, 0, 0))(x, y, 64)))
    png(os.path.join(d, "martin", "base.png"), 64, 64, lambda x, y: tuple(int(v) for v in bola((255, 255, 255), (0, 0, 0))(x, y, 64)))
    png(os.path.join(d, "explosion.png"), 64, 64, lambda x, y: tuple(int(v) for v in bola((255, 230, 120), (120, 20, 0))(x, y, 64)))


# ---------------------------------------------------------------- guiones
KEYS = """8 BACKSPACE|9 TAB|12 CLEAR|13 RETURN|19 PAUSE|27 ESCAPE|32 SPACE|33 EXCLAIM|34 QUOTEDBL|35 HASH|36 DOLLAR|38 AMPERSAND|39 QUOTE|40 LEFTPAREN|41 RIGHTPAREN|42 ASTERISK|43 PLUS|44 COMMA|45 MINUS|46 PERIOD|47 SLASH|58 COLON|59 SEMICOLON|60 LESS|61 EQUALS|62 GREATER|63 QUESTION|64 AT|91 LEFTBRACKET|92 BACKSLASH|93 RIGHTBRACKET|94 CARET|95 UNDERSCORE|96 BACKQUOTE|127 DELETE|256 KP0|257 KP1|258 KP2|259 KP3|260 KP4|261 KP5|262 KP6|263 KP7|264 KP8|265 KP9|266 KP_PERIOD|267 KP_DIVIDE|268 KP_MULTIPLY|269 KP_MINUS|270 KP_PLUS|271 KP_ENTER|272 KP_EQUALS|273 UP|274 DOWN|275 RIGHT|276 LEFT|277 INSERT|278 HOME|279 END|280 PAGEUP|281 PAGEDOWN|300 NUMLOCK|301 CAPSLOCK|302 SCROLLOCK|303 RSHIFT|304 LSHIFT|305 RCTRL|306 LCTRL|307 RALT|308 LALT|309 RMETA|310 LMETA"""
ENLACES = {"BACKSPACE": "", "TAB": "showscores", "ESCAPE": "showmenu main", "SPACE": "jump", "UP": "forward", "DOWN": "backward",
           "RIGHT": "right", "LEFT": "left", "RCTRL": "jump", "LCTRL": "jump", "F12": "screenshot", "KP_MINUS": "conskip 1",
           "KP_PLUS": "conskip -1000", "BACKQUOTE": "saycommand /", "COMMA": "equalize 0", "PERIOD": "equalize 2",
           "E": "edittoggle", "T": "saycommand", "R": "recalc",
           "0": "weapon 0 1 2", "1": "weapon 1 2 4", "2": "weapon 2 1 4", "3": "weapon 3 4 2", "4": "weapon 4 3 2"}


def guiones():
    d = os.path.join(DEST, "data")
    os.makedirs(d, exist_ok=True)
    L = ["// keymap.cfg del paquete libre de Cube para SaguiOS: los nombres de las teclas (códigos de SDL 1.2) y lo que hacen por defecto.",
         'keymap -1 MOUSE1 "attack"', 'keymap -3 MOUSE2 "jump"', 'keymap -2 MOUSE3 "weapon"',
         'keymap -4 MOUSE4 "weapon 2 3 1"', 'keymap -5 MOUSE5 "weapon 4 1 2"']
    for it in KEYS.split("|"):
        c, n = it.split(" ", 1)
        L.append('keymap %s %s "%s"' % (c, n, ENLACES.get(n, "")))
    for c in range(48, 58):
        L.append('keymap %d %s "%s"' % (c, chr(c), ENLACES.get(chr(c), "")))
    for c in range(97, 123):
        L.append('keymap %d %s "%s"' % (c, chr(c).upper(), ENLACES.get(chr(c).upper(), "")))
    for i in range(1, 16):
        L.append('keymap %d F%d "%s"' % (281 + i, i, ENLACES.get("F%d" % i, "")))
    open(os.path.join(d, "keymap.cfg"), "w").write("\n".join(L) + "\n")

    open(os.path.join(d, "defaults.cfg"), "w").write("""// defaults.cfg del paquete libre de Cube para SaguiOS: se ejecuta cuando no hay config.cfg
name "jugador"
team "azul"
invmouse 0
sensitivity 30
sensitivityscale 10
fov 105
musicvol 150
soundvol 150
minmillis 5
dynlight 16
gamma 100
hudgun 1
bind F attack
bind W forward
bind A left
bind S backward
bind D right
bind F8 "savegame quicksave"
bind F9 "loadgame quicksave"
alias sp    [ mode -2; map $arg1 ]
alias dmsp  [ mode -1; map $arg1 ]
alias ffa   [ mode  0; map $arg1 ]
""")
    open(os.path.join(d, "prefabs.cfg"), "w").write("// sin prefabricados en el paquete libre\n")
    open(os.path.join(d, "menus.cfg"), "w").write("""// menus.cfg del paquete libre de Cube para SaguiOS
bind ESCAPE "showmenu main"

newmenu main
menuitem "jugar el mapa libre1 (un jugador)" "mode -2; map libre1"
menuitem "jugar libre1 contra otros (ffa)" "mode 0; map libre1"
menuitem "multijugador.." "showmenu multiplayer"
menuitem "acerca de.." "showmenu about"
menuitem "salir" "quit"

newmenu about
menuitem "Cube, de Wouter van Oortmerssen" " "
menuitem "codigo con licencia zlib" " "
menuitem "paquete libre para SaguiOS" " "

newmenu multiplayer
menuitem "buscador de servidores.." "servermenu"
menuitem "conectar a localhost" "connect localhost"
menuitem "desconectar" "disconnect"
menuitem "equipo rojo" "team red"
menuitem "equipo azul" "team blue"
""")
    # sonidos: el orden manda (los primeros los usa el motor); solo hay los de Aardappel, así que se reparten
    s = ["aard/jump", "aard/land", "aard/tak", "aard/bang", "aard/tak", "aard/bang", "aard/weapload", "aard/bang", "aard/weapload", "aard/itempick",
         "aard/itempick", "aard/tak", "aard/itempick", "aard/itempick", "aard/itempick", "aard/outofammo", "aard/itempick",
         "aard/pain1", "aard/pain2", "aard/pain3", "aard/pain4", "aard/pain5", "aard/pain6", "aard/die1", "aard/die2", "aard/weapload",
         "aard/bang", "aard/land", "aard/land", "aard/grunt1", "aard/grunt2"] + ["aard/pain1"] * 21
    open(os.path.join(d, "sounds.cfg"), "w").write("// sonidos: el orden importa (los primeros los usa el motor)\n" + "\n".join('registersound "%s"' % n for n in s) + "\n")
    open(os.path.join(d, "default_map_settings.cfg"), "w").write("""// ajustes por defecto de cada mapa (paquete libre): texturas de Aardappel
texturereset
texture 0 "aard/aardfdry256_1.jpg"   // 0, cielo (vale cualquiera)
texture 0 "aard/aardmbr16_2.jpg"     // 1, liquido
texture 0 "aard/aardmmet32_1.jpg"    // 2, pared
texture 0 "aard/aardograss_1.jpg"    // 3, suelo
texture 0 "aard/aardmbr16_2.jpg"     // 4, techo
texture 0 "aard/aardfdry256_1.jpg"   // 5
mapmodelreset
""")


# ---------------------------------------------------------------- el mapa libre1
def mapa():
    sf = 6
    n = 1 << sf
    cu = [[dict(t=0, fl=0, ce=16, w=2, f=3, c=4, u=2) for _ in range(n)] for _ in range(n)]   # todo sólido

    def sala(x0, y0, x1, y1, fl=0, ce=16, w=2, f=3, c=4):
        for y in range(y0, y1):
            for x in range(x0, x1):
                cu[y][x] = dict(t=4, fl=fl, ce=ce, w=w, f=f, c=c, u=w)

    sala(8, 8, 40, 40)                       # sala grande
    for px, py in ((16, 16), (16, 30), (30, 16), (30, 30)):     # cuatro pilares
        for y in range(py, py + 2):
            for x in range(px, px + 2):
                cu[y][x] = dict(t=0, fl=0, ce=16, w=5, f=3, c=4, u=5)
    sala(22, 22, 27, 27, fl=3)               # tarima
    for i in range(4):                       # escalera a la tarima
        sala(22, 18 + i, 27, 19 + i, fl=i)
    sala(40, 20, 52, 26, ce=10)              # pasillo bajo
    sala(52, 12, 58, 34, fl=-2, ce=14)       # sala del fondo, algo más baja
    ents = []

    def ent(t, x, y, z=4, a1=0, a2=0, a3=0, a4=0):
        ents.append(struct.pack("<hhhhBBBB", x, y, z, a1, t, a2, a3, a4))
    for x, y in ((14, 14), (14, 34), (34, 14), (34, 34), (24, 24), (46, 23), (55, 20), (55, 28)):
        ent(1, x, y, 8, 24, 255, 255, 255)                             # LIGHT radio 24, color blanco (attr2-4 = rojo, verde, azul)
    ent(2, 12, 12, 8, 45)                                            # PLAYERSTART
    ent(2, 36, 36, 8, 225)
    ent(2, 55, 16, 6, 180)
    for t, x, y in ((3, 20, 12), (4, 12, 36), (5, 36, 12), (6, 24, 24), (7, 54, 30), (3, 46, 23), (4, 55, 14), (8, 55, 32)):
        ent(t, x, y, 4)
    hdr = bytearray()
    hdr += b"CUBE" + struct.pack("<iiii", 5, 980, sf, len(ents))
    hdr += b"Libre1: mapa de prueba del paquete libre".ljust(128, b"\0")
    hdr += bytes(range(256)) * 3
    hdr += struct.pack("<i", -100000) + bytes(60)
    body = bytearray()
    prev = None
    run = 0

    def volcar():
        nonlocal run
        while run:
            k = min(run, 255)
            body.extend([255, k])
            run -= k
    for y in range(n):
        for x in range(n):
            c = cu[y][x]
            # los bordes de 2 cubos siempre sólidos (MINBORD)
            if x < 2 or y < 2 or x >= n - 2 or y >= n - 2:
                c = dict(t=0, fl=0, ce=16, w=2, f=3, c=4, u=2)
            if c["t"] == 0:
                clave = (0, c["w"], 0)
            else:
                clave = (c["t"], c["fl"], c["ce"], c["w"], c["f"], c["c"], 0, c["u"], 0)
            if clave == prev:
                run += 1
                continue
            volcar()
            prev = clave
            if c["t"] == 0:
                body.extend([0, c["w"], 0])
            else:
                body.extend([c["t"], c["fl"] & 255, c["ce"] & 255, c["w"], c["f"], c["c"], 0, c["u"], 0])
    volcar()
    ruta = os.path.join(DEST, "packages", "base", "libre1.cgz")
    os.makedirs(os.path.dirname(ruta), exist_ok=True)
    with gzip.GzipFile(ruta, "wb", compresslevel=9, mtime=0) as f:
        f.write(bytes(hdr) + b"".join(ents) + bytes(body))


def copiar(paquete):
    for sub in ("packages/aard", "packages/sounds/aard"):
        o = os.path.join(paquete, sub)
        d = os.path.join(DEST, sub)
        if os.path.isdir(o):
            shutil.rmtree(d, ignore_errors=True)
            shutil.copytree(o, d)
        elif not os.path.isdir(d):
            sys.exit("cube_libre: falta %s (pase --paquete DIR con un Cube de 2005 extraído)" % sub)


def main():
    pq = None
    if "--paquete" in sys.argv:
        pq = sys.argv[sys.argv.index("--paquete") + 1]
    copiar(pq or "/nonexistente")
    fuente()
    interfaz()
    guiones()
    mapa()
    os.makedirs(os.path.join(DEST, "savegames"), exist_ok=True)
    open(os.path.join(DEST, "savegames", ".keep"), "w").close()
    print("cube_libre: paquete libre en", DEST)


if __name__ == "__main__":
    main()
