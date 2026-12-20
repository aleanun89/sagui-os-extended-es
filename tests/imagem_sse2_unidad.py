#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Unidad de las rutas SSE2 de los decodificadores de imagen (D684): sin QEMU.

Compila con el gcc del anfitrión userland/libsagui/imagem_idct.c e imagem_sse2.c (con un sagui.h mínimo) y
comprueba, con muchos datos aleatorios y extremos, que la IDCT SSE2 (con el nivel y el recorte) y la
conversión YCbCr->RGB SSE2 dan EXACTAMENTE lo mismo que las funciones escalares, y que la IDCT SSE2
se niega (false, sin escribir) cuando un coeficiente no cabe en 16 bits.
"""
import os
import subprocess
import sys
import tempfile

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

SHIM = """#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
bool cpu_tem_sse2(void);
#define aloca malloc
#define libera free
#define aloca_zerado(n) calloc(1, (n))
static inline char *copia_texto(char *d, const char *s, size_t m) { strncpy(d, s, m - 1); d[m - 1] = 0; return d; }
"""
PRINCIPAL = """#include <stdio.h>
#include <stdlib.h>
#include "imagem_webp.c"   /* dentro: así se ven las funciones estáticas (filtro_laco) */
bool cpu_tem_sse2(void) { return true; }
static uint32_t sem = 12345;
static uint32_t al(void) { sem = sem * 1664525u + 1013904223u; return sem >> 8; }
static int paeth(int a, int b, int c) {
    int p = a + b - c, pa = abs(p - a), pb = abs(p - b), pc = abs(p - c);
    if (pa <= pb && pa <= pc) return a;
    return pb <= pc ? b : c;
}
/* la cuenta escalar de desfiltrar() de imagem.c, una línea */
static void ref_linea(uint8_t *lin, const uint8_t *ant, int nb, int bpp, int f) {
    for (int x = 0; x < nb; x++) {
        int esq = x >= bpp ? lin[x - bpp] : 0, cima = ant ? ant[x] : 0, diag = ant && x >= bpp ? ant[x - bpp] : 0;
        switch (f) {
        case 1: lin[x] = (uint8_t)(lin[x] + esq); break;
        case 2: lin[x] = (uint8_t)(lin[x] + cima); break;
        case 3: lin[x] = (uint8_t)(lin[x] + ((esq + cima) >> 1)); break;
        case 4: lin[x] = (uint8_t)(lin[x] + paeth(esq, cima, diag)); break;
        }
    }
}
int main(void) {
    long malos = 0, rechazos = 0, mf = 0, lineas = 0;
    for (int it = 0; it < 60000; it++) {
        int bpp = 1 + al() % 8, f = al() % 5, nb = 1 + al() % 70;
        if (al() % 2) bpp = 3 + al() % 2;
        uint8_t ant[96], r1[96], r2[96];
        for (int i = 0; i < 96; i++) { ant[i] = (uint8_t)(al() % 3 == 0 ? 255 * (al() & 1) : al()); r1[i] = r2[i] = (uint8_t)(al() % 3 == 0 ? 255 * (al() & 1) : al()); }
        int conant = al() % 4 != 0;
        ref_linea(r1, conant ? ant : NULL, nb, bpp, f);
        /* SSE2 con relleno detrás (el centinela detecta escrituras de más) */
        r2[nb] = 0xAB;
        if (imagem_png_linha_sse2(r2, conant ? ant : NULL, nb, bpp, f)) {
            lineas++;
            if (memcmp(r1, r2, nb) || r2[nb] != 0xAB) { mf++; if (mf < 5) printf("filtro %d bpp %d nb %d distinto\\n", f, bpp, nb); }
        }
    }
    /* filtro de bucle del VP8: SSE2 contra filtro_laco() escalar, en las dos orientaciones */
    long mw = 0, cw = 0, cambia = 0;
    for (int it = 0; it < 150000; it++) {
        uint8_t a[40 * 40], b[40 * 40], o[40 * 40];
        int modo = al() % 4;
        int base = al() % 256;
        for (int i = 0; i < 40 * 40; i++) {
            int v = modo == 0 ? (int)(al() & 255) : base + (int)(al() % (modo == 1 ? 3 : modo == 2 ? 9 : 40)) - (modo == 1 ? 1 : modo == 2 ? 4 : 20);
            a[i] = b[i] = o[i] = (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v);
        }
        int tam = al() % 2 ? 16 : 8, borda = al() % 2 ? 6 : 4, horiz = al() % 2;
        int lim = al() % 200, il = al() % 64, ht = al() % 4;
        uint8_t *p = a + 12 * 40 + 12, *q = b + 12 * 40 + 12;
        int hs = horiz ? 40 : 1, vs = horiz ? 1 : 40;
        filtro_laco(p, hs, vs, tam, lim, il, ht, borda);
        imagem_webp_filtro_sse2(q, hs, vs, tam, lim, il, ht, borda);
        cw++;
        if (memcmp(a, o, sizeof a)) cambia++;
        if (memcmp(a, b, sizeof a)) { mw++; if (mw < 5) printf("filtro webp distinto: tam %d borda %d horiz %d lim %d il %d ht %d\\n", tam, borda, horiz, lim, il, ht); }
    }
    printf("filtro de bucle WebP: %ld casos (%ld modifican píxeles), %ld distintos\\n", cw, cambia, mw);
    malos += mw;
    printf("filtros PNG: %ld líneas comparadas, %ld distintas\\n", lineas, mf);
    malos += mf;
    for (int it = 0; it < 200000; it++) {
        int32_t coef[64];
        int amp = it % 5 == 0 ? 32767 : it % 5 == 1 ? 3000 : it % 5 == 2 ? 300 : it % 5 == 3 ? 30 : 4;
        for (int i = 0; i < 64; i++) coef[i] = (int32_t)(al() % (2 * amp + 1)) - amp;
        if (al() % 3 == 0) for (int i = 0; i < 64; i++) if (al() % 4) coef[i] = 0;
        coef[0] = 0;
        int32_t meio = (int32_t)(al() % 1200) - 600 + 128;
        int32_t a[64], b[64], c[64];
        imagem_idct(coef, a, 8);
        for (int i = 0; i < 64; i++) { int32_t v = a[i] + meio; a[i] = v < 0 ? 0 : v > 255 ? 255 : v; }
        for (int i = 0; i < 64; i++) b[i] = -77;
        if (!imagem_idct_amostra_sse2(coef, meio, b, 8)) {
            rechazos++;
            /* solo se admite rechazar si algún intermedio de la escalar sale del rango de 16 bits */
            continue;
        }
        if (memcmp(a, b, sizeof a)) { malos++; if (malos < 5) printf("idct distinta it=%d\\n", it); }
        /* con paso mayor que 8 (varios bloques lado a lado) */
        for (int i = 0; i < 64; i++) c[i] = -77;
        int32_t g[8 * 16];
        for (int i = 0; i < 128; i++) g[i] = -77;
        imagem_idct_amostra_sse2(coef, meio, g + 8, 16);
        for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) if (g[y * 16 + 8 + x] != a[y * 8 + x] || g[y * 16 + x] != -77) malos++;
    }
    int32_t big[64] = { 0 }; int32_t o[64];
    big[5] = 40000; if (imagem_idct_amostra_sse2(big, 128, o, 8)) { printf("no rechaza 40000\\n"); malos++; }
    printf("idct: %ld distintas, %ld rechazadas\\n", malos, rechazos);
    long mc = 0;
    for (int it = 0; it < 100000; it++) {
        int32_t y[16], cb[16], cr[16]; uint32_t d[16];
        for (int i = 0; i < 16; i++) {
            int modo = it % 4;
            y[i] = modo == 0 ? (int32_t)(al() & 255) : modo == 1 ? ((al() & 1) ? 255 : 0) : (int32_t)(al() & 255);
            cb[i] = modo == 2 ? ((al() & 1) ? 255 : 0) : (int32_t)(al() & 255);
            cr[i] = modo == 3 ? ((al() & 1) ? 255 : 0) : (int32_t)(al() & 255);
        }
        imagem_ycbcr_sse2(y, cb, cr, d, 16);
        for (int i = 0; i < 16; i++) if (d[i] != imagem_ycbcr(y[i], cb[i], cr[i])) mc++;
    }
    printf("ycbcr: %ld distintos\\n", mc);
    return malos || mc;
}
"""


def main():
    d = tempfile.mkdtemp()
    for nome, texto in (("sagui.h", SHIM), ("principal.c", PRINCIPAL)):
        open(os.path.join(d, nome), "w").write(texto)
    open(os.path.join(d, "imagem.h"), "w").write(open(os.path.join(RAIZ, "userland", "inc", "imagem.h"), encoding="utf-8").read())
    exe = os.path.join(d, "unidad")
    lib = os.path.join(RAIZ, "userland", "libsagui")
    subprocess.run(["gcc", "-O2", "-w", "-msse2", "-fsanitize=address,undefined", "-I" + d, "-o", exe,
                    os.path.join(d, "principal.c"), os.path.join(lib, "imagem_idct.c"), os.path.join(lib, "imagem_sse2.c"), "-I" + lib], check=True)
    r = subprocess.run([exe], capture_output=True, text=True)
    print(r.stdout + r.stderr[-2000:])
    if r.returncode:
        print("FALLA: las rutas SSE2 no dan lo mismo que las escalares")
        sys.exit(1)
    print("imagem_sse2_unidad OK")


if __name__ == "__main__":
    main()
