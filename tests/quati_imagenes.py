# SPDX-License-Identifier: GPL-3.0-or-later
"""Imágenes sintéticas para las pruebas de Quati (D496): un JPEG baseline (bloques de color plano, DC solo) y un PNG, sin dependencias."""
import struct
import zlib


def png_rgb(ancho, alto, f):
    """PNG RGB de 8 bits; f(x, y) -> (r, g, b)."""
    raw = b"".join(b"\x00" + bytes(c for x in range(ancho) for c in f(x, y)) for y in range(alto))

    def trozo(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    return b"\x89PNG\r\n\x1a\n" + trozo(b"IHDR", struct.pack(">IIBBBBB", ancho, alto, 8, 2, 0, 0, 0)) + trozo(b"IDAT", zlib.compress(raw)) + trozo(b"IEND", b"")


def jpeg_bloques(ancho, alto, f):
    """JPEG baseline de 3 componentes sin submuestreo cuyos bloques de 8x8 son de un solo color: f(bx, by) -> (r, g, b).
    Cuantización de 8 (el DC es el valor menos 128) y tablas de Huffman propias y mínimas (DC de 4 bits, AC solo con fin de bloque)."""
    assert ancho % 8 == 0 and alto % 8 == 0
    out = bytearray(b"\xff\xd8")
    out += b"\xff\xe0" + struct.pack(">H", 16) + b"JFIF\x00\x01\x01\x00\x00\x01\x00\x01\x00\x00"
    out += b"\xff\xdb" + struct.pack(">HB", 67, 0) + bytes([8] * 64)
    out += b"\xff\xc0" + struct.pack(">HBHHB", 17, 8, alto, ancho, 3) + b"".join(bytes([i, 0x11, 0]) for i in (1, 2, 3))
    dc = [0, 0, 0, 9, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0]
    out += b"\xff\xc4" + struct.pack(">H", 2 + 1 + 16 + 9) + bytes([0x00]) + bytes(dc) + bytes(range(9))
    ac = [1] + [0] * 15
    out += b"\xff\xc4" + struct.pack(">H", 2 + 1 + 16 + 1) + bytes([0x10]) + bytes(ac) + bytes([0])
    out += b"\xff\xda" + struct.pack(">HB", 12, 3) + b"".join(bytes([i, 0x00]) for i in (1, 2, 3)) + bytes([0, 63, 0])
    bits = []
    prev = [0, 0, 0]

    def poner(valor, n):
        for i in range(n - 1, -1, -1):
            bits.append((valor >> i) & 1)

    for by in range(alto // 8):
        for bx in range(ancho // 8):
            r, g, b = f(bx, by)
            y = 0.299 * r + 0.587 * g + 0.114 * b
            cb = 128 - 0.168736 * r - 0.331264 * g + 0.5 * b
            cr = 128 + 0.5 * r - 0.418688 * g - 0.081312 * b
            for k, v in enumerate((y, cb, cr)):
                nivel = max(-128, min(127, int(round(v)) - 128))
                d = nivel - prev[k]
                prev[k] = nivel
                cat = 0 if d == 0 else abs(d).bit_length()
                poner(cat, 4)                                   # código DC: el número de categoría en 4 bits
                if cat:
                    poner(d if d > 0 else d + (1 << cat) - 1, cat)
                poner(0, 1)                                     # AC: fin de bloque
    while len(bits) % 8:
        bits.append(1)
    for i in range(0, len(bits), 8):
        byte = int("".join(map(str, bits[i:i + 8])), 2)
        out.append(byte)
        if byte == 0xFF:
            out.append(0)
    out += b"\xff\xd9"
    return bytes(out)
