#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""JPEG progresivo (SOF2) en libsagui/imagem_jpeg.c (cipo-web-real.md, causa 1).

Compila el decodificador con gcc del anfitrión (con un sagui.h mínimo) y decodifica tres JPEG progresivos
sintéticos (tests/webreal/prog*.jpg: 4:2:0, 4:4:4 y gris, con refinamiento por aproximaciones sucesivas, hechos
con libjpeg) comparando con lo que decodifica libjpeg (tests/webreal/prog*.rgb). La diferencia vale poco: la
IDCT entera y el submuestreo por vecino más próximo no coinciden exactamente con el «fancy upsampling».
No necesita QEMU ni red.
"""
import os
import subprocess
import sys
import tempfile

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
WEB = os.path.join(RAIZ, "tests", "webreal")

SHIM = "#include <stdint.h>\n#include <stdbool.h>\n#include <stdlib.h>\n#include <string.h>\n#define aloca malloc\n#define libera free\nbool cpu_tem_sse2(void);\n"
CRIAR = """#include "imagem.h"
bool imagem_criar(imagem_t *img, int larg, int alt, uint32_t cor) {
    img->px = malloc((size_t)larg * alt * 4); if (!img->px) return false;
    img->larg = larg; img->alt = alt; img->formato[0] = 0;
    for (int i = 0; i < larg * alt; i++) img->px[i] = cor;
    return true;
}
void imagem_liberar(imagem_t *img) { free(img->px); img->px = NULL; }
/* D684: con SIN_SSE2 en el entorno, la ruta escalar; si no, la SSE2 */
bool cpu_tem_sse2(void) { return !getenv("SIN_SSE2"); }
"""
PRINCIPAL = """#include <stdio.h>
#include "imagem.h"
int main(int c, char **v) {
    FILE *f = fopen(v[1], "rb"); static uint8_t b[1 << 22]; int n = (int)fread(b, 1, sizeof b, f); fclose(f);
    imagem_t im; int r = imagem_ler_jpeg(b, n, &im);
    if (r < 0) { printf("ERR %d\\n", r); return 1; }
    printf("%d %d\\n", im.larg, im.alt);
    FILE *o = fopen(v[2], "wb");
    for (int i = 0; i < im.larg * im.alt; i++) { fputc(im.px[i] >> 16, o); fputc(im.px[i] >> 8, o); fputc(im.px[i], o); }
    fclose(o); return 0;
}
"""


def comprobar(cond, msg):
    print(("  ok: " if cond else "  FALLA: ") + msg)
    if not cond:
        sys.exit(1)


def main():
    d = tempfile.mkdtemp()
    for nombre, texto in (("sagui.h", SHIM), ("imagem_host.c", CRIAR), ("principal.c", PRINCIPAL)):
        open(os.path.join(d, nombre), "w").write(texto)
    open(os.path.join(d, "imagem.h"), "w").write(open(os.path.join(RAIZ, "userland", "inc", "imagem.h"), encoding="utf-8").read())
    exe = os.path.join(d, "dec")
    subprocess.run(["gcc", "-O1", "-w", "-I" + d, "-o", exe, os.path.join(d, "principal.c"), os.path.join(d, "imagem_host.c"),
                    os.path.join(RAIZ, "userland", "libsagui", "imagem_jpeg.c"), os.path.join(RAIZ, "userland", "libsagui", "imagem_idct.c"),
                    os.path.join(RAIZ, "userland", "libsagui", "imagem_sse2.c"), "-msse2"], check=True)
    # (nombre, ancho, alto, media máxima, máximo permitido)
    for nombre, w, h, media_max, max_max in (("prog444", 61, 45, 2.0, 12), ("progcinza", 50, 37, 1.5, 6), ("prog420", 120, 80, 4.5, 140)):
        sal = os.path.join(d, nombre + ".out")
        r = subprocess.run([exe, os.path.join(WEB, nombre + ".jpg"), sal], capture_output=True, text=True)
        comprobar(r.returncode == 0 and r.stdout.split()[:2] == [str(w), str(h)], "%s: se decodifica y mide %dx%d (%s)" % (nombre, w, h, r.stdout.strip()))
        a = open(sal, "rb").read()
        sal2 = sal + ".escalar"   # D684: la ruta sin SSE2 da exactamente los mismos píxeles
        subprocess.run([exe, os.path.join(WEB, nombre + ".jpg"), sal2], capture_output=True, text=True, env=dict(os.environ, SIN_SSE2="1"))
        comprobar(open(sal2, "rb").read() == a, "%s: SSE2 y escalar dan los mismos píxeles" % nombre)
        b = open(os.path.join(WEB, nombre + ".rgb"), "rb").read()
        dif = [abs(x - y) for x, y in zip(a, b)]
        media = sum(dif) / len(dif)
        comprobar(len(a) == len(b) and media <= media_max and max(dif) <= max_max,
                  "%s: se parece a libjpeg (diferencia media %.2f, máxima %d)" % (nombre, media, max(dif)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
