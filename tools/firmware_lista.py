#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""firmware_lista.py - sello del firmware que entra en las imágenes (D605).

    firmware_lista.py SELLO TEXTO CARPETA [CARPETA...]

Escribe en SELLO el TEXTO y, por cada fichero de las CARPETAS, su ruta relativa,
tamaño y SHA-256, ordenados, pero solo si el contenido cambió: la fecha del sello
cambia únicamente cuando cambia el conjunto de firmware (o INPUT_SHARE, que va en
el TEXTO) y el Makefile puede hacer depender de él el ramdisk. Con la fecha de los
ficheros no basta: un «make INPUT_SHARE=» deja un ramdisk sin firmware más nuevo
que los ficheros y el siguiente «make» lo daba por al día. Una carpeta que no
existe cuenta como vacía.
"""
import hashlib
import os
import sys


def main():
    if len(sys.argv) < 3:
        sys.stderr.write(__doc__)
        return 2
    sello, texto, carpetas = sys.argv[1], sys.argv[2], sys.argv[3:]
    lineas = [texto]
    for carpeta in carpetas:
        lineas.append('# ' + carpeta)
        if not carpeta or not os.path.isdir(carpeta):
            continue
        for raiz, dirs, ficheros in os.walk(carpeta):
            dirs.sort()
            for f in sorted(ficheros):
                c = os.path.join(raiz, f)
                try:
                    with open(c, 'rb') as fh:
                        datos = fh.read()
                except OSError:
                    continue
                lineas.append('%s\t%d\t%s' % (os.path.relpath(c, carpeta), len(datos),
                                              hashlib.sha256(datos).hexdigest()))
    nuevo = '\n'.join(lineas) + '\n'
    try:
        with open(sello, encoding='utf-8', errors='surrogateescape') as f:
            if f.read() == nuevo:
                return 0
    except OSError:
        pass
    os.makedirs(os.path.dirname(os.path.abspath(sello)), exist_ok=True)
    with open(sello, 'w', encoding='utf-8', errors='surrogateescape') as f:
        f.write(nuevo)
    return 0


if __name__ == '__main__':
    sys.exit(main())
