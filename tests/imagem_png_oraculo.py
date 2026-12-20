#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""PNG de 8 bits de la libsagui contra un oráculo en Python (D684): sin QEMU.

Genera PNG aleatorios (gris, paleta con tRNS, RGB, RGBA y gris con alfa de 8 bits, y gris de 16 bits) de
tamaños pequeños e impares, con TODOS los filtros (cada línea el suyo, incluidos Paeth con píxeles de 3 y de 4
bytes), los codifica al revés en Python (filtro directo + zlib) y comprueba que imagem_decodificar() y
imagem_decodificar_alfa() de libsagui devuelven los píxeles originales (con las reglas de mezcla con blanco
y de alfa de imagem.c), con la ruta SSE2 y con la escalar (variable SIN_SSE2): tienen que salir iguales.
"""
import os
import random
import struct
import subprocess
import sys
import tempfile
import zlib

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

SHIM = """#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#define aloca malloc
#define libera free
#define aloca_zerado(n) calloc(1, (n))
#define ABRIR_LER 0
#define ABRIR_ESCREVER 1
#define ABRIR_CRIAR 2
#define ABRIR_TRUNCAR 4
#define ERRO_LIMITE -5
#define ERRO_E_PASTA -6
#define TIPO_PASTA 2
typedef struct { int tipo; unsigned tamanho; } info_arquivo_t;
static inline int info_arquivo(const char*c, info_arquivo_t*i){return -1;}
static inline int abrir(const char*c,int m){return -1;}
static inline int ler(int f,void*b,unsigned n){return -1;}
static inline int escrever(int f,const void*b,unsigned n){return -1;}
static inline int fechar(int f){return 0;}
static inline char *copia_texto(char *d, const char *s, size_t m) { strncpy(d, s, m - 1); d[m - 1] = 0; return d; }
bool cpu_tem_sse2(void);
"""
PRINCIPAL = """#include "imagem.h"
bool cpu_tem_sse2(void) { return !getenv("SIN_SSE2"); }
int eh_espaco(int c){return c==' '||(c>=9&&c<=13);}
void preencher32(uint32_t*d,uint32_t v,size_t n){for(size_t i=0;i<n;i++)d[i]=v;}
int formatar_texto(char*d,size_t m,const char*f,...){return 0;}
const char*nome_erro(int e){return "";}
size_t tam_texto(const char*s){return strlen(s);}
void atomico_barreira(void){}
void*realoca(void*p,size_t n){return realloc(p,n);}
int main(int c, char **v) {
    for (int k = 1; k + 2 < c; k += 3) {
        FILE *f = fopen(v[k], "rb"); static uint8_t b[1 << 24]; int n = (int)fread(b, 1, sizeof b, f); fclose(f);
        for (int alfa = 0; alfa < 2; alfa++) {
            imagem_t im; int r = alfa ? imagem_decodificar_alfa(b, n, &im) : imagem_decodificar(b, n, &im);
            FILE *o = fopen(v[k + 1 + alfa], "wb");
            if (r < 0) { fprintf(o, "ERR %d", r); fclose(o); continue; }
            fwrite(&im.larg, 4, 1, o); fwrite(&im.alt, 4, 1, o);
            fwrite(im.px, 4, (size_t)im.larg * im.alt, o);
            fclose(o); free(im.px);
        }
    }
    return 0;
}
"""


def paeth(a, b, c):
    p = a + b - c
    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    return b if pb <= pc else c


def filtrar(lineas, bpp, rnd):
    """Filtro directo de cada línea (el tipo al azar); devuelve los bytes del flujo."""
    out = bytearray()
    prev = bytes(len(lineas[0]))
    for lin in lineas:
        f = rnd.randrange(5)
        fil = bytearray(len(lin))
        for x in range(len(lin)):
            a = lin[x - bpp] if x >= bpp else 0
            b = prev[x]
            c = prev[x - bpp] if x >= bpp else 0
            pred = (0, a, b, (a + b) >> 1, paeth(a, b, c))[f]
            fil[x] = (lin[x] - pred) & 255
        out.append(f)
        out += fil
        prev = lin
    return bytes(out)


def pedaco(t, d):
    return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)


def blanco(r, g, b, a):
    if a == 255:
        return r << 16 | g << 8 | b
    f = 255 - a
    return ((r * a + 255 * f + 127) // 255) << 16 | ((g * a + 255 * f + 127) // 255) << 8 | ((b * a + 255 * f + 127) // 255)


def generar(rnd, tipo, prof, w, h):
    """-> (bytes del PNG, píxeles esperados sin alfa, píxeles esperados con alfa)."""
    canales = {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[tipo]
    bpp = canales * prof // 8
    lineas, sin, con = [], [], []
    paleta = [tuple(rnd.randrange(256) for _ in range(3)) for _ in range(256)]
    alfas = [rnd.choice((255, 255, 0, rnd.randrange(256))) for _ in range(256)]
    for _ in range(h):
        lin = bytearray()
        for _ in range(w):
            if tipo == 3:
                i = rnd.randrange(256)
                lin.append(i)
                r, g, b = paleta[i]
                a = alfas[i]
            else:
                v = [rnd.choice((0, 255, rnd.randrange(256))) if rnd.random() < .5 else rnd.randrange(256) for _ in range(canales)]
                if prof == 16:
                    for x in v:
                        lin += bytes((x, rnd.randrange(256)))
                else:
                    lin += bytes(v)
                if tipo == 0:
                    r = g = b = v[0]; a = 255
                elif tipo == 2:
                    r, g, b = v; a = 255
                elif tipo == 4:
                    r = g = b = v[0]; a = v[1]
                else:
                    r, g, b, a = v
            sin.append(blanco(r, g, b, a))
            con.append(a << 24 | r << 16 | g << 8 | b)
        lineas.append(bytes(lin))
    cab = pedaco(b"IHDR", struct.pack(">IIBBBBB", w, h, prof, tipo, 0, 0, 0))
    if tipo == 3:
        cab += pedaco(b"PLTE", b"".join(bytes(c) for c in paleta)) + pedaco(b"tRNS", bytes(alfas))
    png = b"\x89PNG\r\n\x1a\n" + cab + pedaco(b"IDAT", zlib.compress(filtrar(lineas, max(1, bpp), rnd), 6)) + pedaco(b"IEND", b"")
    return png, sin, con


def main():
    rnd = random.Random(684)
    d = tempfile.mkdtemp()
    for n, t in (("sagui.h", SHIM), ("principal.c", PRINCIPAL)):
        open(os.path.join(d, n), "w").write(t)
    open(os.path.join(d, "imagem.h"), "w").write(open(os.path.join(RAIZ, "userland", "inc", "imagem.h"), encoding="utf-8").read())
    open(os.path.join(d, "compressao.h"), "w").write(open(os.path.join(RAIZ, "userland", "inc", "compressao.h"), encoding="utf-8").read())
    lib = os.path.join(RAIZ, "userland", "libsagui")
    exe = os.path.join(d, "dec")
    subprocess.run(["gcc", "-O2", "-w", "-msse2", "-fsanitize=address,undefined", "-I" + d, "-I" + lib, "-o", exe,
                    os.path.join(d, "principal.c"), os.path.join(lib, "imagem.c"), os.path.join(lib, "imagem_idct.c"),
                    os.path.join(lib, "imagem_sse2.c"), os.path.join(lib, "compressao.c"), os.path.join(lib, "imagem_jpeg.c"),
                    os.path.join(lib, "imagem_webp.c"), os.path.join(lib, "imagem_gif.c")], check=True)
    casos = []
    for i in range(240):
        tipo, prof = rnd.choice(((0, 8), (2, 8), (3, 8), (4, 8), (6, 8), (6, 8), (2, 8), (0, 16)))
        w, h = rnd.randrange(1, 40), rnd.randrange(1, 14)
        png, sin, con = generar(rnd, tipo, prof, w, h)
        ruta = os.path.join(d, "c%d.png" % i)
        open(ruta, "wb").write(png)
        casos.append((i, tipo, prof, w, h, sin, con, ruta))
    malos = 0
    for modo in ("SSE2", "escalar"):
        env = dict(os.environ)
        if modo == "escalar":
            env["SIN_SSE2"] = "1"
        args = []
        for i, *_r, ruta in casos:
            args += [ruta, os.path.join(d, "%s%d.sin" % (modo, i)), os.path.join(d, "%s%d.con" % (modo, i))]
        r = subprocess.run([exe] + args, capture_output=True, text=True, env=env)
        if r.returncode:
            print(r.stderr[-2000:])
            malos += 1
        for i, tipo, prof, w, h, sin, con, ruta in casos:
            for ext, esp in (("sin", sin), ("con", con)):
                dat = open(os.path.join(d, "%s%d.%s" % (modo, i, ext)), "rb").read()
                ok = len(dat) == 8 + 4 * w * h and list(struct.unpack("<%dI" % (w * h), dat[8:])) == esp
                if not ok:
                    malos += 1
                    if malos < 6:
                        print("  FALLA [%s] caso %d tipo %d prof %d %dx%d (%s)" % (modo, i, tipo, prof, w, h, ext))
    print("  %s: %d PNG (%d tipos/filtros mezclados) contra el oráculo, SSE2 y escalar" % ("ok" if not malos else "FALLA", len(casos), 5))
    if malos:
        sys.exit(1)
    print("imagem_png_oraculo OK")


if __name__ == "__main__":
    main()
