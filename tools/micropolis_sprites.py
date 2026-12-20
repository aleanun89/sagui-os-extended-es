#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Monta la hoja de sprites de Micropolis (D660) a partir de los obj<tipo>-<n>.png de MicropolisJ.

Uso: micropolis_sprites.py CARPETA_RESOURCES SALIDA.png

Fila = tipo de sprite - 1 (1 tren, 2 helicoptero, 3 avion, 4 barco, 5 monstruo, 6 tornado, 7 explosion, 8 autobus);
columna = fotograma - 1 (el motor numera los fotogramas desde 1); celdas de 48x48 con la imagen en la esquina
superior izquierda. Todos los PNG de origen son RGBA de 8 bits.
"""
import os
import struct
import sys
import zlib


def leer(ruta):
    d = open(ruta, "rb").read()
    i, idat = 8, b""
    while i < len(d):
        n, t = struct.unpack(">I4s", d[i:i + 8])
        c = d[i + 8:i + 8 + n]
        if t == b"IHDR":
            w, h, prof, ct = struct.unpack(">IIBB", c[:10])
            assert prof == 8 and ct == 6, "solo RGBA de 8 bits: " + ruta
        elif t == b"IDAT":
            idat += c
        i += 12 + n
    raw = zlib.decompress(idat)
    st = w * 4
    filas, prev, o = [], bytearray(st), 0
    for _ in range(h):
        f = raw[o]
        ln = bytearray(raw[o + 1:o + 1 + st])
        o += 1 + st
        for x in range(st):
            a = ln[x - 4] if x >= 4 else 0
            b = prev[x]
            c = prev[x - 4] if x >= 4 else 0
            if f == 1:
                ln[x] = (ln[x] + a) & 255
            elif f == 2:
                ln[x] = (ln[x] + b) & 255
            elif f == 3:
                ln[x] = (ln[x] + ((a + b) >> 1)) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if pa <= pb and pa <= pc else (b if pb <= pc else c)
                ln[x] = (ln[x] + pr) & 255
        filas.append(bytes(ln))
        prev = ln
    return w, h, filas


def escribir(ruta, w, h, filas):
    def trozo(t, c):
        return struct.pack(">I", len(c)) + t + c + struct.pack(">I", zlib.crc32(t + c) & 0xFFFFFFFF)
    raw = b"".join(b"\0" + f for f in filas)
    open(ruta, "wb").write(b"\x89PNG\r\n\x1a\n" + trozo(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0))
                           + trozo(b"IDAT", zlib.compress(raw, 9)) + trozo(b"IEND", b""))


def main():
    src, dst = sys.argv[1], sys.argv[2]
    celda, cols, filas_n = 48, 16, 8
    W, H = celda * cols, celda * filas_n
    lienzo = [bytearray(W * 4) for _ in range(H)]
    n = 0
    for t in range(1, filas_n + 1):
        for f in range(cols):
            p = os.path.join(src, "obj%d-%d.png" % (t, f))
            if not os.path.exists(p):
                continue
            w, h, fl = leer(p)
            for y in range(h):
                lienzo[(t - 1) * celda + y][f * celda * 4:f * celda * 4 + w * 4] = fl[y]
            n += 1
    escribir(dst, W, H, [bytes(f) for f in lienzo])
    print("sprites:", n, "->", dst)


if __name__ == "__main__":
    main()
