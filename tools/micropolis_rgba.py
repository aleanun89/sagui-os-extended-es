#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Conversión PNG <-> ARGB crudo para el banco de la vista de Micropolis en el PC (D660, tests/vista_pc.c).

  micropolis_rgba.py a-rgba ENTRADA.png SALIDA.rgba        PNG (RGBA o RGB de 8 bits) -> ARGB de 32 bits little-endian
  micropolis_rgba.py a-png ENTRADA.rgba ANCHO ALTO SALIDA.png
Solo usa la biblioteca estándar (zlib).
"""
import struct
import sys
import zlib


def leer_png(ruta):
    d = open(ruta, "rb").read()
    i, idat = 8, b""
    while i < len(d):
        n, t = struct.unpack(">I4s", d[i:i + 8])
        c = d[i + 8:i + 8 + n]
        if t == b"IHDR":
            w, h, prof, ct = struct.unpack(">IIBB", c[:10])
            assert prof == 8 and ct in (2, 6), "solo RGB o RGBA de 8 bits: " + ruta
        elif t == b"IDAT":
            idat += c
        i += 12 + n
    bpp = 4 if ct == 6 else 3
    raw = zlib.decompress(idat)
    st = w * bpp
    out, prev, o = bytearray(), bytearray(st), 0
    for _ in range(h):
        f = raw[o]
        ln = bytearray(raw[o + 1:o + 1 + st])
        o += 1 + st
        for x in range(st):
            a = ln[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            if f == 1:
                ln[x] = (ln[x] + a) & 255
            elif f == 2:
                ln[x] = (ln[x] + b) & 255
            elif f == 3:
                ln[x] = (ln[x] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                ln[x] = (ln[x] + (a if pa <= pb and pa <= pc else (b if pb <= pc else c))) & 255
        prev = ln
        for x in range(w):
            r, g, b = ln[x * bpp], ln[x * bpp + 1], ln[x * bpp + 2]
            a = ln[x * bpp + 3] if bpp == 4 else 255
            out += bytes((b, g, r, a))          # ARGB little-endian
    return w, h, bytes(out)


def escribir_png(ruta, w, h, argb):
    raw = bytearray()
    for y in range(h):
        raw.append(0)
        fila = argb[y * w * 4:(y + 1) * w * 4]
        for x in range(w):
            b, g, r, a = fila[x * 4:x * 4 + 4]
            raw += bytes((r, g, b))

    def ch(t, c):
        return struct.pack(">I", len(c)) + t + c + struct.pack(">I", zlib.crc32(t + c) & 0xffffffff)
    open(ruta, "wb").write(b"\x89PNG\r\n\x1a\n" + ch(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                           ch(b"IDAT", zlib.compress(bytes(raw), 6)) + ch(b"IEND", b""))


def main():
    if len(sys.argv) == 4 and sys.argv[1] == "a-rgba":
        _, _, datos = leer_png(sys.argv[2])
        open(sys.argv[3], "wb").write(datos)
    elif len(sys.argv) == 6 and sys.argv[1] == "a-png":
        w, h = int(sys.argv[3]), int(sys.argv[4])
        escribir_png(sys.argv[5], w, h, open(sys.argv[2], "rb").read())
    else:
        print(__doc__)
        sys.exit(2)


if __name__ == "__main__":
    main()
