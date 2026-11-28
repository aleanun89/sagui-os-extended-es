#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Arte libre de AoEN (D495): castillo, torre de bombardeo y galeón cañonero, a partir de arte CC0 de OpenGameArt.

Lo llama tools/aoen_arte_libre.sh (que descarga, comprueba las sumas y reduce con tools/aoen_arte_reducir). Aquí se compone:
  - castillo: «Western-European Castle (Isometric 2.5D)» de feudalwars (CC0), con cuatro estandartes dibujados;
  - torre de bombardeo: «Medieval Wooden Guard Tower (Isometric 2.5D)» de feudalwars (CC0), sin el suelo de hierba y con un
    cañón y un estandarte dibujados;
  - galeón: «Pirate Ships» de City Building Game Art (CC0), barco grande con cañones, 8 ángulos; las velas se pintan del color
    del jugador.
Salida (userland/juegos/aoen/arte/*.png y arte_meta.h): PNG RGBA. Convención de AoEN: alfa 254 = píxel del color del jugador
(la luminancia del RGB elige el tono de la rampa del jugador); alfa 255 = opaco; menos de 128 = transparente. El juego
convierte esos PNG a la paleta de AoEN al arrancar (arte.c). Todo con la biblioteca estándar de Python.
"""
import os, struct, sys, zlib

JUG = 254  # alfa de los píxeles que toman el color del jugador


def leer(p):
    d = open(p, 'rb').read()
    m, w, h, x0, y0 = struct.unpack('<5I', d[:20])
    assert m == 0x41474252
    return w, h, x0, y0, bytearray(d[20:])


def png(p, w, h, px):
    raw = b''.join(b'\0' + bytes(px[y * w * 4:(y + 1) * w * 4]) for y in range(h))
    def ch(t, b):
        c = struct.pack('>I', len(b)) + t + b
        return c + struct.pack('>I', zlib.crc32(t + b) & 0xffffffff)
    open(p, 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 6, 0, 0, 0)) + ch(b'IDAT', zlib.compress(raw, 9)) + ch(b'IEND', b''))


class Img:
    def __init__(s, w, h, px): s.w, s.h, s.px = w, h, px
    def set(s, x, y, r, g, b, a=255):
        if 0 <= x < s.w and 0 <= y < s.h:
            o = (y * s.w + x) * 4; s.px[o:o + 4] = bytes((r, g, b, a))
    def get(s, x, y):
        o = (y * s.w + x) * 4; return tuple(s.px[o:o + 4])
    def rect(s, x, y, w, h, r, g, b, a=255):
        for j in range(h):
            for i in range(w): s.set(x + i, y + j, r, g, b, a)
    def line(s, x0, y0, x1, y1, r, g, b, grosor=1, a=255):
        n = max(abs(x1 - x0), abs(y1 - y0), 1)
        for k in range(n + 1):
            x = x0 + (x1 - x0) * k // n; y = y0 + (y1 - y0) * k // n
            for j in range(grosor):
                for i in range(grosor): s.set(x + i, y + j, r, g, b, a)
    def estandarte(s, x, y, alto=12, ancho=9):
        """asta oscura y bandera con tres tonos del color del jugador; (x, y) es el pie del asta"""
        s.line(x, y, x, y - alto, 70, 54, 40)
        for j in range(ancho * 2 // 3):
            for i in range(ancho - j // 2):
                t = 205 if j < 2 else (150 if j < 4 else 95)
                s.set(x + 1 + i, y - alto + j, t, t, t, JUG)
    def recortar(s):
        x0, y0, x1, y1 = s.w, s.h, 0, 0
        for y in range(s.h):
            for x in range(s.w):
                if s.px[(y * s.w + x) * 4 + 3] > 8:
                    x0 = min(x0, x); x1 = max(x1, x + 1); y0 = min(y0, y); y1 = max(y1, y + 1)
        px = bytearray()
        for y in range(y0, y1): px += s.px[(y * s.w + x0) * 4:(y * s.w + x1) * 4]
        return Img(x1 - x0, y1 - y0, px), x0, y0


def castillo(tmp):
    w, h, x0, y0, px = leer(os.path.join(tmp, 'castillo.raw'))
    im = Img(w, h, px)
    # la sombra proyectada del dibujo original (negro translúcido) se quita: el juego pinta la suya
    for i in range(0, len(px), 4):
        if px[i + 3] < 200 and px[i] + px[i + 1] + px[i + 2] < 120: px[i + 3] = 0
    f = 0.56
    for (ox, oy) in ((255, 50), (350, 88), (445, 138), (72, 208), (262, 302)):
        im.estandarte(int(ox * f), int(oy * f), 13, 10)
    # el centro de la huella (base del edificio) en el dibujo original: (277, 309)
    return im, int(277 * f), int(309 * f)


def torre(tmp):
    w, h, x0, y0, px = leer(os.path.join(tmp, 'torre.raw'))
    im = Img(w, h, px)
    # fuera la loseta de hierba (y su sombra): verdes dominantes
    for i in range(0, len(px), 4):
        r, g, b = px[i], px[i + 1], px[i + 2]
        if g > b + 18 and g >= r - 10: px[i + 3] = 0
    f = 0.72
    # cañón en el balcón, apuntando abajo a la derecha: cureña de madera, tubo de hierro con brillo y boca clara
    cx, cy = int(150 * f), int(80 * f)
    im.line(cx - 7, cy - 4, cx + 14, cy + 6, 38, 38, 44, 6)
    im.line(cx - 6, cy - 5, cx + 13, cy + 4, 92, 92, 100, 2)
    im.rect(cx + 13, cy + 3, 5, 7, 20, 20, 24)
    im.rect(cx + 14, cy + 4, 2, 4, 6, 6, 8)
    im.rect(cx - 9, cy - 5, 5, 7, 70, 50, 30)
    im.rect(cx - 4, cy + 3, 9, 3, 90, 62, 34)
    im.estandarte(int(150 * f), int(18 * f), 12, 10)
    # centro de la huella: el de la loseta original (155, 175)
    return im, int(155 * f), int(175 * f)


def galeon(tmp):
    marcos = []
    # orden de las ocho vistas en pantalla: E, SE, S, SO, O, NO, N, NE (el dibujo original numera 8, 1, 2, 3, 4, 5, 6, 7)
    for k in range(8):
        n = (k + 7) % 8 + 1
        w, h, x0, y0, px = leer(os.path.join(tmp, 'nave%d.raw' % n))
        im = Img(w, h, px)
        for i in range(0, len(px), 4):
            if px[i + 3] < 200: px[i + 3] = 0 if px[i + 3] < 128 else 255
            r, g, b = px[i], px[i + 1], px[i + 2]
            lum = (r * 3 + g * 6 + b) // 10
            # velas: claras y poco saturadas; pasan al color del jugador con su propia luz
            if px[i + 3] and lum > 128 and r >= g >= b - 6 and r - b < 95:
                t = min(255, 70 + (lum - 128) * 2)
                px[i] = px[i + 1] = px[i + 2] = t; px[i + 3] = JUG
        marcos.append(im)
    return marcos


def main(tmp, salida):
    meta = []
    def guardar(nombre, marcos):
        # una tira horizontal por objeto; (hx, hy) es el ancla de cada cuadro dentro de su casilla de la tira
        anchos = [m[0].w for m in marcos]; alto = max(m[0].h for m in marcos)
        tira = Img(sum(anchos), alto, bytearray(sum(anchos) * alto * 4)); x = 0
        for (m, hx, hy) in marcos:
            for j in range(m.h):
                tira.px[(j * tira.w + x) * 4:(j * tira.w + x + m.w) * 4] = m.px[j * m.w * 4:(j + 1) * m.w * 4]
            meta.append((nombre, x, m.w, m.h, hx, hy)); x += m.w
        png(os.path.join(salida, nombre + '.png'), tira.w, tira.h, tira.px)
    def recortado(im, hx, hy):
        r, dx, dy = im.recortar(); return (r, hx - dx, hy - dy)
    guardar('castillo', [recortado(*castillo(tmp))])
    guardar('bombarda', [recortado(*torre(tmp))])
    nav = []
    for im in galeon(tmp):
        r, dx, dy = im.recortar()
        nav.append((r, r.w // 2, r.h * 55 // 100))   # el casco se ancla en su centro, algo bajo
    guardar('galeon', nav)
    with open(os.path.join(salida, 'arte_meta.h'), 'w', encoding='utf-8') as f:
        f.write('/* SPDX-License-Identifier: CC0-1.0 */\n/* Generado por tools/aoen_arte_libre.py (D495): cuadros de las tiras de arte libre: nombre, x en la tira, ancho, alto, ancla. */\n')
        f.write('static const struct { const char *nombre; int x, w, h, hx, hy; } arte_cuadros[] = {\n')
        for m in meta: f.write('\t{ "%s", %d, %d, %d, %d, %d },\n' % m)
        f.write('};\n')
    print('arte libre: %d cuadros' % len(meta))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
