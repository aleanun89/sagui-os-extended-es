#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Decodificador WebP de la libsagui (userland/libsagui/imagem_webp.c, D681).

Compila el decodificador con gcc del anfitrión (con un sagui.h mínimo) y decodifica los WebP sintéticos de
tests/webreal/webp/ (hechos con libwebp por tools/webp_gerar.c: VP8 con pérdida de calidades, filtros,
segmentos y particiones distintos, con alfa sin comprimir y en VP8L con los tres filtros, VP8L con
transformadas, caché de color y paletas de 2, 4, 16 y 200 colores, 1x1 y un animado), comparando con lo que
decodifica libwebp (los .rgba.gz: ancho, alto y RGBA). Sin pérdida tiene que salir idéntico; con pérdida
también (mismo filtro de bucle, misma IDCT y mismo sobremuestreo de croma), con una tolerancia mínima.

Con WEBP_LIBWEBP=1 y libwebp de desarrollo en el anfitrión, compila además tools/webp_gerar.c y compara
300 imágenes aleatorias más (tamaños, calidades y opciones al azar). No necesita QEMU ni red.
"""
import glob
import gzip
import os
import struct
import subprocess
import sys
import tempfile

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DADOS = os.path.join(RAIZ, "tests", "webreal", "webp")

SHIM = """#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#define aloca malloc
#define libera free
#define aloca_zerado(n) calloc(1, (n))
bool cpu_tem_sse2(void);
static inline char *copia_texto(char *d, const char *s, size_t m) { strncpy(d, s, m - 1); d[m - 1] = 0; return d; }
"""
PRINCIPAL = """#include <stdio.h>
#include "imagem.h"
int imagem_ler_webp_alfa(const uint8_t *d, int n, imagem_t *img);
/* D684: con SIN_SSE2 en el entorno, la ruta escalar; si no, la SSE2 */
bool cpu_tem_sse2(void) { return !getenv("SIN_SSE2"); }
int main(int c, char **v) {
    for (int k = 1; k + 1 < c; k += 2) {
        FILE *f = fopen(v[k], "rb"); static uint8_t b[1 << 24]; int n = (int)fread(b, 1, sizeof b, f); fclose(f);
        imagem_t im; int r = imagem_ler_webp_alfa(b, n, &im);
        FILE *o = fopen(v[k + 1], "wb");
        if (r < 0) { fprintf(o, "ERR %d", r); fclose(o); continue; }
        fwrite(&im.larg, 4, 1, o); fwrite(&im.alt, 4, 1, o);
        for (int i = 0; i < im.larg * im.alt; i++) { uint32_t p = im.px[i]; fputc(p >> 16, o); fputc(p >> 8, o); fputc(p, o); fputc(p >> 24, o); }
        fclose(o); free(im.px);
    }
    return 0;
}
"""


def comprobar(cond, msg):
    print(("  ok: " if cond else "  FALLA: ") + msg)
    return cond


def compilar(d):
    for nombre, texto in (("sagui.h", SHIM), ("principal.c", PRINCIPAL)):
        open(os.path.join(d, nombre), "w").write(texto)
    open(os.path.join(d, "imagem.h"), "w").write(open(os.path.join(RAIZ, "userland", "inc", "imagem.h"), encoding="utf-8").read())
    exe = os.path.join(d, "dec")
    subprocess.run(["gcc", "-O2", "-w", "-fsanitize=address,undefined", "-I" + d, "-I" + os.path.join(RAIZ, "userland", "libsagui"),
                    "-msse2", "-o", exe, os.path.join(d, "principal.c"), os.path.join(RAIZ, "userland", "libsagui", "imagem_webp.c"),
                    os.path.join(RAIZ, "userland", "libsagui", "imagem_idct.c"), os.path.join(RAIZ, "userland", "libsagui", "imagem_sse2.c")], check=True)
    return exe


def comparar(exe, d, pares):
    """pares: [(nombre, ruta.webp, bytes de referencia)] -> lista de (nombre, ok, texto)."""
    args = []
    for nome, webp, _ in pares:
        args += [webp, os.path.join(d, nome + ".out")]
    r = subprocess.run([exe] + args, capture_output=True, text=True)
    if r.returncode != 0:
        print(r.stderr[-3000:])
    res = []
    for nome, _, ref in pares:
        sal = open(os.path.join(d, nome + ".out"), "rb").read()
        if sal.startswith(b"ERR") or len(sal) < 8:
            res.append((nome, False, "no decodifica (%s)" % sal[:20]))
            continue
        w, h = struct.unpack("<ii", sal[:8])
        rw, rh = struct.unpack("<ii", ref[:8])
        if (w, h) != (rw, rh) or len(sal) != len(ref):
            res.append((nome, False, "tamaño %dx%d, libwebp %dx%d" % (w, h, rw, rh)))
            continue
        a, b = sal[8:], ref[8:]
        dif = [abs(x - y) for x, y in zip(a, b)]
        media, maxi = sum(dif) / max(1, len(dif)), max(dif) if dif else 0
        perdida = not os.path.basename(nome).startswith("vp8l")
        ok = maxi == 0 if not perdida else (media <= 0.05 and maxi <= 8)
        res.append((nome, ok and r.returncode == 0, "%dx%d, diferencia media %.3f, máxima %d" % (w, h, media, maxi)))
    return res


def main():
    d = tempfile.mkdtemp()
    exe = compilar(d)
    pares = []
    for webp in sorted(glob.glob(os.path.join(DADOS, "*.webp"))):
        nome = os.path.basename(webp)[:-5]
        pares.append((nome, webp, gzip.open(webp[:-5] + ".rgba.gz").read()))
    tudo = True
    for nome, ok, txt in comparar(exe, d, pares):
        tudo &= comprobar(ok, "%s: igual que libwebp (%s)" % (nome, txt))
    # D684: la ruta sin SSE2 (filtro de bucle escalar) da exactamente los mismos píxeles que la SSE2
    args = []
    for nome, webp, _ in pares:
        args += [webp, os.path.join(d, nome + ".esc")]
    subprocess.run([exe] + args, capture_output=True, text=True, env=dict(os.environ, SIN_SSE2="1"))
    iguales = all(open(os.path.join(d, n + ".esc"), "rb").read() == open(os.path.join(d, n + ".out"), "rb").read() for n, _, _ in pares)
    tudo &= comprobar(iguales, "SSE2 y escalar dan los mismos píxeles en las %d imágenes" % len(pares))
    tudo &= comprobar(len(pares) >= 18, "%d imágenes de prueba" % len(pares))
    # archivos dañados y truncados: no deben colgar ni salirse de la memoria (ASan/UBSan lo vigilan)
    import random
    rnd = random.Random(700)
    args = []
    for i, (nome, webp, _) in enumerate(pares * 12):
        b = bytearray(open(webp, "rb").read())
        if i % 3 == 0:
            b = b[:rnd.randrange(12, len(b))]
        else:
            for _ in range(1 + rnd.randrange(6)):
                b[rnd.randrange(12, len(b))] = rnd.randrange(256)
        ruta = os.path.join(d, "malo%d.webp" % i)
        open(ruta, "wb").write(bytes(b))
        args += [ruta, os.path.join(d, "malo%d.out" % i)]
    r = subprocess.run([exe] + args, capture_output=True, text=True, timeout=300)
    if r.returncode:
        print(r.stderr[-3000:])
    tudo &= comprobar(r.returncode == 0, "%d archivos dañados o truncados sin fallos de memoria" % (len(args) // 2))
    if os.environ.get("WEBP_LIBWEBP") == "1":
        gen = os.path.join(d, "gerar")
        subprocess.run(["gcc", "-O1", "-o", gen, os.path.join(RAIZ, "tools", "webp_gerar.c"), "-lwebpdemux", "-lwebpmux", "-lwebp"], check=True)
        g = os.path.join(d, "grande")
        os.makedirs(g)
        subprocess.run([gen, g, "1"], check=True, stdout=subprocess.DEVNULL)
        pares = []
        for webp in sorted(glob.glob(os.path.join(g, "*.webp"))):
            nome = os.path.basename(webp)[:-5]
            pares.append(("g-" + nome, webp, open(webp[:-5] + ".rgba", "rb").read()))
        res = comparar(exe, d, pares)
        malos = [x for x in res if not x[1]]
        for x in malos[:20]:
            print("    ", x[0], x[2])
        tudo &= comprobar(not malos, "%d imágenes aleatorias de libwebp: %d distintas" % (len(res), len(malos)))
    if not tudo:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
