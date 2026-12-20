#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""iso9660_extraer.py - lista o extrae ficheros de una imagen ISO 9660 sin montarla (D671).

Para los datos de juegos que vienen en CD (RollerCoaster Tycoon 2: tools/openrct2_datos.sh) sin depender de
7z, bsdtar ni de montar la imagen (en WSL no hay sudo). Lee el descriptor primario (y el de Joliet, si lo hay,
para los nombres largos), recorre los directorios y copia los ficheros tal cual. Solo lectura de la imagen.

    iso9660_extraer.py IMAGEN.iso listar
    iso9660_extraer.py IMAGEN.iso extraer DESTINO [RUTA...]    (sin RUTA: todo; RUTA: fichero o carpeta, sin
                                                                distinguir mayúsculas)
"""
import os
import struct
import sys

SECTOR = 2048


def _descriptores(f):
    prim = joliet = None
    s = 16
    while True:
        f.seek(s * SECTOR)
        d = f.read(SECTOR)
        if len(d) < SECTOR or d[1:6] != b"CD001":
            break
        if d[0] == 1 and prim is None:
            prim = d
        elif d[0] == 2 and d[88:91] in (b"%/@", b"%/C", b"%/E"):
            joliet = d
        elif d[0] == 255:
            break
        s += 1
    if prim is None:
        raise SystemExit("iso9660_extraer: no es una imagen ISO 9660")
    return (joliet, True) if joliet is not None else (prim, False)


def _registros(f, ext, tam, ucs2):
    f.seek(ext * SECTOR)
    dados = f.read(tam)
    i = 0
    while i < len(dados):
        l = dados[i]
        if l == 0:   # el resto del sector está vacío
            i = (i // SECTOR + 1) * SECTOR
            continue
        r = dados[i:i + l]
        i += l
        nl = r[32]
        nome = r[33:33 + nl]
        if nome in (b"\x00", b"\x01"):
            continue
        nome = nome.decode("utf-16-be") if ucs2 else nome.decode("latin-1")
        nome = nome.split(";")[0].rstrip(".")
        yield nome, struct.unpack("<I", r[2:6])[0], struct.unpack("<I", r[10:14])[0], bool(r[25] & 2)


def recorrer(f):
    """Da (ruta, extensión, tamaño, es_carpeta) de toda la imagen."""
    d, ucs2 = _descriptores(f)
    raiz = d[156:156 + 34]
    pila = [("", struct.unpack("<I", raiz[2:6])[0], struct.unpack("<I", raiz[10:14])[0])]
    vistos = set()
    while pila:
        base, ext, tam = pila.pop()
        if ext in vistos:
            continue
        vistos.add(ext)
        for nome, e, t, carpeta in _registros(f, ext, tam, ucs2):
            ruta = base + "/" + nome if base else nome
            yield ruta, e, t, carpeta
            if carpeta:
                pila.append((ruta, e, t))


def main():
    if len(sys.argv) < 3 or sys.argv[2] not in ("listar", "extraer"):
        sys.stderr.write(__doc__)
        return 2
    with open(sys.argv[1], "rb") as f:
        entradas = list(recorrer(f))
        if sys.argv[2] == "listar":
            for ruta, _, tam, carpeta in sorted(entradas):
                print("%s%s %d" % (ruta, "/" if carpeta else "", tam))
            return 0
        if len(sys.argv) < 4:
            sys.stderr.write(__doc__)
            return 2
        destino = sys.argv[3]
        pedidas = [p.strip("/").lower() for p in sys.argv[4:]]
        n = 0
        for ruta, ext, tam, carpeta in entradas:
            if carpeta:
                continue
            r = ruta.lower()
            if pedidas and not any(r == p or r.startswith(p + "/") for p in pedidas):
                continue
            saida = os.path.join(destino, *ruta.split("/"))
            os.makedirs(os.path.dirname(saida), exist_ok=True)
            f.seek(ext * SECTOR)
            with open(saida, "wb") as o:
                resta = tam
                while resta > 0:
                    b = f.read(min(resta, 1 << 20))
                    if not b:
                        raise SystemExit("iso9660_extraer: imagen cortada en %s" % ruta)
                    o.write(b)
                    resta -= len(b)
            n += 1
        print("iso9660_extraer: %d ficheros en %s" % (n, destino))
    return 0


if __name__ == "__main__":
    sys.exit(main())
