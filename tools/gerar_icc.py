#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""gerar_icc.py - genera los perfiles ICC propios de Quati (D498) y los escribe como arrays de C en userland/programas/quati_icc.h.

No se usa ningún perfil de terceros: los de la ECI (ISO Coated v2, eciCMYK) y los de Fogra tienen sus propias condiciones de licencia, que no se han podido
comprobar desde aquí; por eso Quati lleva dos perfiles ICC v2.1 **generados** por este script (el código y los datos que salen son GPL-3.0-or-later):

  * «Quati CMYK sencillo»: perfil de salida CMYK (clase prtr, PCS Lab, tablas lut8 A2B0/B2A0 de 9 puntos por canal) que describe un papel estucado con
    un modelo simple: transmitancias multiplicativas de las cuatro tintas, ganancia de punto y blanco de papel L*~95. NO es una caracterización medida de
    FOGRA39 ni de SWOP: es una aproximación coherente con la conversión RGB -> CMYK de Quati (GCR sencillo). Quien necesite FOGRA39 de verdad puede
    incrustar su propio perfil (`--icc`).
  * «Quati sRGB»: perfil de monitor RGB (matriz y curva de 256 puntos de sRGB, primarios adaptados a D50) para el espacio por defecto del PDF/X-4.

Uso: python3 tools/gerar_icc.py [salida.h]   (sin argumentos escribe userland/programas/quati_icc.h)
"""
import math
import os
import struct
import sys
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# ---------------------------------------------------------------- modelo de impresión (CMYK 0..1 -> RGB lineal del papel)
PAPEL = (0.90, 0.90, 0.87)                       # blanco del papel estucado (lineal): L* ~ 95
TINTA = {"c": (0.10, 0.45, 0.80), "m": (0.80, 0.10, 0.45), "y": (0.95, 0.85, 0.08), "k": (0.03, 0.03, 0.03)}


def ganancia(x):
    """Ganancia de punto del 15 % hacia las medias tintas."""
    return min(1.0, x + 0.60 * x * (1 - x))


def cmyk_a_rgb_lineal(c, m, y, k):
    t = list(PAPEL)
    for v, nombre in ((c, "c"), (m, "m"), (y, "y"), (k, "k")):
        v = ganancia(v)
        for i in range(3):
            t[i] *= 1 - v * (1 - TINTA[nombre][i])
    return t


M_RGB_XYZ = ((0.4360747, 0.3850649, 0.1430804), (0.2225045, 0.7168786, 0.0606169), (0.0139322, 0.0971045, 0.7141733))   # sRGB adaptada a D50
D50 = (0.9642, 1.0, 0.8249)


def rgb_lineal_a_lab(rgb):
    xyz = [sum(M_RGB_XYZ[i][j] * rgb[j] for j in range(3)) for i in range(3)]
    f = lambda t: t ** (1 / 3) if t > 216 / 24389 else (24389 / 27 * t + 16) / 116
    fx, fy, fz = (f(xyz[i] / D50[i]) for i in range(3))
    return 116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz)


def lab_a_rgb_lineal(L, a, b):
    fy = (L + 16) / 116
    fx, fz = fy + a / 500, fy - b / 200
    inv = lambda t: t ** 3 if t ** 3 > 216 / 24389 else (116 * t - 16) * 27 / 24389
    xyz = (inv(fx) * D50[0], inv(fy) * D50[1], inv(fz) * D50[2])
    # inversa de la matriz
    m = M_RGB_XYZ
    det = (m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) + m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]))
    inv_m = [[(m[(j + 1) % 3][(i + 1) % 3] * m[(j + 2) % 3][(i + 2) % 3] - m[(j + 1) % 3][(i + 2) % 3] * m[(j + 2) % 3][(i + 1) % 3]) / det for j in range(3)] for i in range(3)]
    return [sum(inv_m[i][j] * xyz[j] for j in range(3)) for i in range(3)]


def srgb_codificar(v):
    v = max(0.0, min(1.0, v))
    return 12.92 * v if v <= 0.0031308 else 1.055 * v ** (1 / 2.4) - 0.055


def srgb_decodificar(v):
    return v / 12.92 if v <= 0.04045 else ((v + 0.055) / 1.055) ** 2.4


def rgb_a_cmyk(r, g, b):
    """El mismo GCR sencillo que la conversión de la libsagui (pdf_escribir.c, pdfw_rgb_a_cmyk): K = 1 - max, el resto proporcional."""
    k = 1 - max(r, g, b)
    if k >= 1:
        return 0.0, 0.0, 0.0, 1.0
    return (1 - r - k) / (1 - k), (1 - g - k) / (1 - k), (1 - b - k) / (1 - k), k


# ---------------------------------------------------------------- escritura ICC
def s15(v):
    return struct.pack(">i", int(round(v * 65536)))


def cabecera(tam, clase, espacio, pcs):
    t = time.gmtime(1700000000)                           # fecha fija: el archivo sale idéntico cada vez
    h = struct.pack(">I4sI4s4s4s", tam, b"\0\0\0\0", 0x02100000, clase, espacio, pcs)
    h += struct.pack(">6H", t.tm_year, t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec)
    h += b"acsp" + b"\0\0\0\0" + struct.pack(">I", 0) + b"\0\0\0\0" + b"\0\0\0\0" + struct.pack(">Q", 0) + struct.pack(">I", 0)
    h += s15(D50[0]) + s15(D50[1]) + s15(D50[2]) + b"\0\0\0\0" + b"\0" * 16 + b"\0" * 28
    assert len(h) == 128, len(h)
    return h


def texto_desc(s):
    b = s.encode("ascii") + b"\0"
    return b"desc" + b"\0\0\0\0" + struct.pack(">I", len(b)) + b + struct.pack(">IIH", 0, 0, 0) + b"\0" * 67


def texto_cprt(s):
    return b"text" + b"\0\0\0\0" + s.encode("ascii") + b"\0"


def xyz_tag(x, y, z):
    return b"XYZ " + b"\0\0\0\0" + s15(x) + s15(y) + s15(z)


def montar(cab_fun, etiquetas):
    """etiquetas: lista (firma, datos); las repetidas (mismos datos) comparten sitio."""
    n = len(etiquetas)
    cuerpo = b""
    tabla = b""
    pos = 128 + 4 + 12 * n
    vistos = {}
    for firma, datos in etiquetas:
        if datos in vistos:
            off, tam = vistos[datos]
        else:
            relleno = (-len(cuerpo)) % 4
            cuerpo += b"\0" * relleno
            off, tam = pos + len(cuerpo), len(datos)
            cuerpo += datos
            vistos[datos] = (off, tam)
        tabla += firma + struct.pack(">II", off, tam)
    cuerpo += b"\0" * ((-len(cuerpo)) % 4)
    total = 128 + 4 + 12 * n + len(cuerpo)
    return cab_fun(total) + struct.pack(">I", n) + tabla + cuerpo


def lut8(entradas, salidas, puntos, clut, tablas_ent=None, tablas_sal=None):
    ident = bytes(range(256))
    d = b"mft1" + b"\0\0\0\0" + bytes([entradas, salidas, puntos, 0])
    d += s15(1) + s15(0) + s15(0) + s15(0) + s15(1) + s15(0) + s15(0) + s15(0) + s15(1)
    d += (tablas_ent or ident * entradas) + bytes(clut) + (tablas_sal or ident * salidas)
    return d


def codificar_lab8(L, a, b):
    return (max(0, min(255, int(round(L * 255 / 100)))), max(0, min(255, int(round(a + 128)))), max(0, min(255, int(round(b + 128)))))


def perfil_cmyk():
    n = 9
    clut = bytearray()
    for ic in range(n):
        for im in range(n):
            for iy in range(n):
                for ik in range(n):
                    rgb = cmyk_a_rgb_lineal(ic / (n - 1), im / (n - 1), iy / (n - 1), ik / (n - 1))
                    clut += bytes(codificar_lab8(*rgb_lineal_a_lab(rgb)))
    a2b = lut8(4, 3, n, clut)
    # B2A0: Lab -> CMYK con la misma conversión que usa Quati (el color RGB que corresponde a ese Lab, dentro de la gama)
    m = 9
    clut2 = bytearray()
    for iL in range(m):
        for ia in range(m):
            for ib in range(m):
                L, a, b = iL * 100 / (m - 1), (ia * 255 / (m - 1)) - 128, (ib * 255 / (m - 1)) - 128
                lin = lab_a_rgb_lineal(L, a, b)
                lin = [max(0.0, min(1.0, v / max(PAPEL))) for v in lin]
                c, mm, y, k = rgb_a_cmyk(*(srgb_codificar(v) for v in lin))
                clut2 += bytes(int(round(v * 255)) for v in (c, mm, y, k))
    b2a = lut8(3, 4, m, clut2)
    etiquetas = [(b"desc", texto_desc("Quati CMYK sencillo (aproximacion estucado)")),
                 (b"cprt", texto_cprt("Perfil generado por Quati (SaguiOS-Extended), GPL-3.0-or-later. Aproximacion, no una caracterizacion medida.")),
                 (b"wtpt", xyz_tag(*D50)), (b"A2B0", a2b), (b"A2B1", a2b), (b"A2B2", a2b), (b"B2A0", b2a), (b"B2A1", b2a), (b"B2A2", b2a)]
    etiquetas.sort(key=lambda e: e[0])
    return montar(lambda tam: cabecera(tam, b"prtr", b"CMYK", b"Lab "), etiquetas)


def perfil_srgb():
    curva = b"curv" + b"\0\0\0\0" + struct.pack(">I", 256) + b"".join(struct.pack(">H", int(round(srgb_decodificar(i / 255) * 65535))) for i in range(256))
    cols = [xyz_tag(M_RGB_XYZ[0][i], M_RGB_XYZ[1][i], M_RGB_XYZ[2][i]) for i in range(3)]
    etiquetas = [(b"desc", texto_desc("Quati sRGB")), (b"cprt", texto_cprt("Perfil generado por Quati (SaguiOS-Extended), GPL-3.0-or-later.")), (b"wtpt", xyz_tag(*D50)),
                 (b"rXYZ", cols[0]), (b"gXYZ", cols[1]), (b"bXYZ", cols[2]), (b"rTRC", curva), (b"gTRC", curva), (b"bTRC", curva)]
    etiquetas.sort(key=lambda e: e[0])
    return montar(lambda tam: cabecera(tam, b"mntr", b"RGB ", b"XYZ "), etiquetas)


def como_c(nombre, datos):
    filas = []
    for i in range(0, len(datos), 24):
        filas.append("    " + ", ".join("0x%02X" % b for b in datos[i:i + 24]) + ",")
    return "static const unsigned char %s[%d] = {\n%s\n};\n" % (nombre, len(datos), "\n".join(filas))


def main():
    salida = sys.argv[1] if len(sys.argv) > 1 else os.path.join(RAIZ, "userland/programas/quati_icc.h")
    cmyk, rgb = perfil_cmyk(), perfil_srgb()
    with open(salida, "w") as f:
        f.write("// SPDX-License-Identifier: GPL-3.0-or-later\n/* quati_icc.h - los perfiles ICC propios de Quati (D498). GENERADO por tools/gerar_icc.py: no se edita a mano.\n"
                " * Perfil CMYK de salida (aproximacion a un papel estucado, no una caracterizacion medida) y perfil sRGB. */\n"
                "#ifndef QUATI_ICC_H\n#define QUATI_ICC_H\n\n" + como_c("QUATI_ICC_CMYK", cmyk) + "\n" + como_c("QUATI_ICC_RGB", rgb) + "\n#endif\n")
    print("quati_icc.h: perfil CMYK %d bytes, perfil sRGB %d bytes" % (len(cmyk), len(rgb)))


if __name__ == "__main__":
    main()
