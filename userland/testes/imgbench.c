// SPDX-License-Identifier: GPL-2.0-or-later
/* imgbench - mide cuánto tarda la libsagui en decodificar imágenes (D684).
 *
 * Uso: imgbench [-n VUELTAS] [--escalar] archivo...
 * De cada archivo da el tiempo medio de decodificar (ms, sin leer del disco: el archivo se lee
 * una vez a memoria) y una suma FNV-1a de los píxeles. Con --escalar se apaga la ruta SSE2 de
 * las imágenes (si la CPU la tenía): la suma tiene que salir igual con y sin ella. */
#include "sagui.h"
#include "imagem.h"

static uint32_t suma_pixeles(const imagem_t *im)
{
    uint32_t h = 2166136261u;
    for (int i = 0; i < im->larg * im->alt; i++) {
        uint32_t p = im->px[i];
        h = (h ^ (p & 0xFF)) * 16777619u;
        h = (h ^ ((p >> 8) & 0xFF)) * 16777619u;
        h = (h ^ ((p >> 16) & 0xFF)) * 16777619u;
    }
    return h;
}

static uint8_t *ler_arquivo(const char *c, int *n)
{
    info_arquivo_t inf;
    if (info_arquivo(c, &inf) < 0) return NULL;
    int fd = abrir(c, ABRIR_LER);
    if (fd < 0) return NULL;
    uint8_t *b = aloca(inf.tamanho + 1);
    int t = 0, r;
    while (b && (r = ler(fd, b + t, (unsigned)(inf.tamanho - t))) > 0) t += r;
    fechar(fd);
    *n = t;
    return b;
}

int principal(int argc, char **argv)
{
    int vueltas = 5, escalar = 0, mal = 0;
    for (int i = 1; i < argc; i++) {
        if (!memcmp(argv[i], "-n", sizeof "-n") && i + 1 < argc) { vueltas = texto_para_int(argv[++i]); continue; }
        if (!memcmp(argv[i], "--escalar", sizeof "--escalar")) { escalar = 1; imagem_simd_forcar(0); continue; }
        int n;
        uint8_t *b = ler_arquivo(argv[i], &n);
        if (!b) { imprimir("imgbench: no puedo leer %s\n", argv[i]); mal = 1; continue; }
        imagem_t im;
        uint32_t soma = 0;
        unsigned t0 = tempo_ms();
        int r = 0;
        for (int v = 0; v < vueltas && r == 0; v++) {
            r = imagem_decodificar(b, n, &im);
            if (r == 0) { if (v == 0) soma = suma_pixeles(&im); imagem_liberar(&im); }
        }
        unsigned ms = tempo_ms() - t0;
        if (r) { imprimir("imgbench: %s: error %d\n", argv[i], r); mal = 1; }
        else imprimir("IMG %s %dx%d %u.%02u ms suma=%08x\n", argv[i], im.larg, im.alt,
                    ms * 100 / (unsigned)vueltas / 100, ms * 100 / (unsigned)vueltas % 100, soma);
        libera(b);
    }
    imprimir("imgbench: fin%s%s\n", escalar ? " (escalar)" : "", mal ? " con errores" : "");
    return mal;
}
