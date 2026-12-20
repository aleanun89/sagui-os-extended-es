#!/usr/bin/env python3
"""Verifica que el atlas `micropolis_tiles.png` coincide con los tiles sueltos.

El motor indexa los tiles por numero (0..1023). El atlas de 512x512 contiene
1024 celdas de 16x16 en una rejilla de 32x32. Este script comprueba que la
celda N del atlas es identica al PNG `micropolis_tile_NNNN.png`, que es la
suposicion que hace el renderizador en C.

Uso:
    python tools/verify_tileset.py <ruta_tiles>
"""

import os
import struct
import sys
import zlib


def decode_png(path):
    """Decodifica un PNG RGB/RGBA de 8 bits sin dependencias externas."""
    with open(path, "rb") as fh:
        data = fh.read()

    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("no es un PNG: %s" % path)

    pos = 8
    idat = bytearray()
    width = height = depth = color = None

    while pos < len(data):
        (length,) = struct.unpack(">I", data[pos:pos + 4])
        ctype = data[pos + 4:pos + 8]
        body = data[pos + 8:pos + 8 + length]
        pos += 12 + length

        if ctype == b"IHDR":
            width, height, depth, color = struct.unpack(">IIBB", body[:10])
        elif ctype == b"IDAT":
            idat += body
        elif ctype == b"IEND":
            break

    if depth != 8:
        raise ValueError("solo se admiten PNG de 8 bits: %s" % path)

    channels = {0: 1, 2: 3, 4: 2, 6: 4}[color]
    raw = zlib.decompress(bytes(idat))
    stride = width * channels

    out = bytearray(height * stride)
    prev = bytearray(stride)

    src = 0
    for row in range(height):
        ftype = raw[src]
        src += 1
        line = bytearray(raw[src:src + stride])
        src += stride

        if ftype == 1:      # Sub
            for i in range(channels, stride):
                line[i] = (line[i] + line[i - channels]) & 0xFF
        elif ftype == 2:    # Up
            for i in range(stride):
                line[i] = (line[i] + prev[i]) & 0xFF
        elif ftype == 3:    # Average
            for i in range(stride):
                left = line[i - channels] if i >= channels else 0
                line[i] = (line[i] + ((left + prev[i]) >> 1)) & 0xFF
        elif ftype == 4:    # Paeth
            for i in range(stride):
                a = line[i - channels] if i >= channels else 0
                b = prev[i]
                c = prev[i - channels] if i >= channels else 0
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                pr = a if (pa <= pb and pa <= pc) else (b if pb <= pc else c)
                line[i] = (line[i] + pr) & 0xFF

        out[row * stride:(row + 1) * stride] = line
        prev = line

    return width, height, channels, bytes(out)


def cell_of(atlas, atlas_w, channels, index, tile_size):
    """Extrae la celda `index` de la rejilla del atlas."""
    cols = atlas_w // tile_size
    cx = (index % cols) * tile_size
    cy = (index // cols) * tile_size
    stride = atlas_w * channels
    out = bytearray()
    for row in range(tile_size):
        base = (cy + row) * stride + cx * channels
        out += atlas[base:base + tile_size * channels]
    return bytes(out)


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else "."
    atlas_path = os.path.join(root, "micropolis_tiles.png")

    if not os.path.isfile(atlas_path):
        print("No se encuentra el atlas: %s" % atlas_path)
        return 1

    aw, ah, achannels, atlas = decode_png(atlas_path)
    print("Atlas: %dx%d px, %d canales -> %d celdas de 16x16"
          % (aw, ah, achannels, (aw // 16) * (ah // 16)))

    tile_size = 16
    checked = 0
    mismatches = []

    for index in range(1024):
        single = os.path.join(root, "micropolis_tile_%04d.png" % index)
        if not os.path.isfile(single):
            continue

        sw, sh, schannels, spix = decode_png(single)
        if sw != tile_size or sh != tile_size:
            print("Tile %d con tamano inesperado %dx%d" % (index, sw, sh))
            mismatches.append(index)
            continue

        if schannels != achannels:
            # Comparacion en escala de grises para comparar formatos distintos.
            gray = bytes(
                spix[i] for i in range(0, len(spix), schannels)
            )
            cell = cell_of(atlas, aw, achannels, index, tile_size)
            cell_gray = bytes(
                cell[i] for i in range(0, len(cell), achannels)
            )
            if gray != cell_gray:
                mismatches.append(index)
        else:
            cell = cell_of(atlas, aw, achannels, index, tile_size)
            if spix != cell:
                mismatches.append(index)

        checked += 1

    print("Tiles comparados: %d" % checked)
    if mismatches:
        print("DISCREPANCIAS en %d tiles: %s%s"
              % (len(mismatches), mismatches[:12],
                 " ..." if len(mismatches) > 12 else ""))
        return 1

    print("OK: el atlas coincide con los tiles sueltos en el mismo orden.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
