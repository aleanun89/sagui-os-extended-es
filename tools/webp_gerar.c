// SPDX-License-Identifier: GPL-2.0-or-later
/* webp_gerar.c - herramienta del anfitrión para tests/webp_decodificador.py (D681): genera WebP sintéticos
 * con libwebp (si está instalada la de desarrollo) y su decodificación de referencia (ancho, alto y RGBA).
 *   gcc -O1 -o gerar tools/webp_gerar.c -lwebpdemux -lwebpmux -lwebp && ./gerar carpeta [1]
 * Con 1 añade 300 imágenes aleatorias. No forma parte del SaguiOS. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <webp/encode.h>
#include <webp/decode.h>
#include <webp/mux.h>
#include <webp/demux.h>

static unsigned semente = 12345;
static unsigned rnd(void) { semente = semente * 1103515245u + 12345u; return semente >> 16; }

static uint8_t *padrao(int w, int h, int tipo, int alfa)
{
    uint8_t *p = malloc((size_t)w * h * 4);
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        uint8_t *q = p + ((size_t)y * w + x) * 4;
        int r, g, b;
        if (tipo == 0) { r = x * 255 / (w > 1 ? w - 1 : 1); g = y * 255 / (h > 1 ? h - 1 : 1); b = (x ^ y) & 255; }
        else if (tipo == 1) { r = rnd() & 255; g = rnd() & 255; b = rnd() & 255; }
        else if (tipo == 2) { int c = ((x / 8) + (y / 8)) & 1; r = c ? 230 : 20; g = c ? 40 : 200; b = (x * 3 + y) & 255; }
        else { int dx = x - w / 2, dy = y - h / 2; int d = (dx * dx + dy * dy) / 16; r = (d * 7) & 255; g = (d * 3 + x) & 255; b = 128 + ((rnd() & 31) - 16); }
        q[0] = r; q[1] = g; q[2] = b;
        q[3] = alfa ? (uint8_t)((x * 255 / (w > 1 ? w - 1 : 1) + y) & 255) : 255;
        if (alfa == 2) q[3] = ((x / 5 + y / 7) & 1) ? 255 : 0;
    }
    return p;
}

static void gravar(const char *dir, const char *nome, const uint8_t *d, size_t n)
{
    char c[512]; snprintf(c, sizeof c, "%s/%s.webp", dir, nome);
    FILE *f = fopen(c, "wb"); fwrite(d, 1, n, f); fclose(f);
    int w, h;
    uint8_t *rgba = WebPDecodeRGBA(d, n, &w, &h);
    uint8_t *anim = NULL;
    if (!rgba) {
        WebPData wd = { d, n }; WebPAnimDecoderOptions o; WebPAnimDecoderOptionsInit(&o); o.color_mode = MODE_RGBA;
        WebPAnimDecoder *ad = WebPAnimDecoderNew(&wd, &o); WebPAnimInfo inf; WebPAnimDecoderGetInfo(ad, &inf);
        int ts; uint8_t *buf; WebPAnimDecoderGetNext(ad, &buf, &ts); w = inf.canvas_width; h = inf.canvas_height;
        anim = malloc((size_t)w * h * 4); memcpy(anim, buf, (size_t)w * h * 4); WebPAnimDecoderDelete(ad);
    }
    if (!rgba && !anim) { fprintf(stderr, "libwebp no decodifica %s\n", nome); exit(1); }
    snprintf(c, sizeof c, "%s/%s.rgba", dir, nome);
    f = fopen(c, "wb"); fwrite(&w, 4, 1, f); fwrite(&h, 4, 1, f); fwrite(rgba ? rgba : anim, 1, (size_t)w * h * 4, f); fclose(f);
    if (rgba) WebPFree(rgba); free(anim);
    printf("%s %dx%d %zu bytes\n", nome, w, h, n);
}

static void com_config(const char *dir, const char *nome, int w, int h, int tipo, int alfa, WebPConfig *cfg)
{
    uint8_t *p = padrao(w, h, tipo, alfa);
    WebPPicture pic; WebPPictureInit(&pic);
    pic.width = w; pic.height = h; pic.use_argb = 1;
    WebPPictureImportRGBA(&pic, p, w * 4);
    WebPMemoryWriter wr; WebPMemoryWriterInit(&wr);
    pic.writer = WebPMemoryWrite; pic.custom_ptr = &wr;
    if (!WebPEncode(cfg, &pic)) { fprintf(stderr, "falla %s\n", nome); exit(1); }
    gravar(dir, nome, wr.mem, wr.size);
    WebPMemoryWriterClear(&wr); WebPPictureFree(&pic); free(p);
}

int main(int argc, char **argv)
{
    const char *dir = argv[1];
    int modo = argc > 2 ? atoi(argv[2]) : 0;   /* 0 = conjunto pequeño (para el repositorio); 1 = grande */
    WebPConfig c;
    struct { const char *n; int w, h, tipo, alfa, q, lossless, filtro, nitidez, seg, part, sns, metodo, alfa_filt, alfa_comp, exact; } casos[] = {
        { "vp8-q75-grad", 61, 45, 0, 0, 75, 0, 60, 0, 4, 0, 50, 4, 1, 1, 0 },
        { "vp8-q20-ruido", 33, 17, 1, 0, 20, 0, 100, 3, 4, 1, 80, 2, 1, 1, 0 },
        { "vp8-q95-xadrez", 120, 80, 2, 0, 95, 0, 30, 7, 1, 2, 0, 6, 1, 1, 0 },
        { "vp8-q50-simples", 47, 31, 3, 0, 50, 0, 40, 0, 2, 3, 50, 0, 1, 1, 0 },
        { "vp8-alfa", 40, 30, 0, 1, 70, 0, 60, 0, 4, 0, 50, 4, 1, 1, 0 },
        { "vp8-alfa-grad", 37, 23, 3, 1, 70, 0, 60, 0, 4, 0, 50, 4, 3, 0, 0 },
        { "vp8-alfa-vert", 29, 19, 2, 2, 60, 0, 60, 0, 4, 0, 50, 4, 2, 1, 0 },
        { "vp8l-grad", 61, 45, 0, 0, 75, 1, 0, 0, 0, 0, 0, 4, 0, 0, 0 },
        { "vp8l-ruido", 50, 37, 1, 1, 100, 1, 0, 0, 0, 0, 0, 6, 0, 0, 1 },
        { "vp8l-xadrez", 120, 80, 2, 0, 50, 1, 0, 0, 0, 0, 0, 3, 0, 0, 0 },
        { "vp8l-alfa", 45, 33, 3, 2, 90, 1, 0, 0, 0, 0, 0, 5, 0, 0, 1 },
        { "vp8-1x1", 1, 1, 0, 0, 80, 0, 60, 0, 4, 0, 50, 4, 1, 1, 0 },
        { "vp8l-1x1", 1, 1, 1, 1, 80, 1, 0, 0, 0, 0, 0, 4, 0, 0, 1 },
    };
    int nc = sizeof casos / sizeof casos[0];
    for (int i = 0; i < nc; i++) {
        WebPConfigInit(&c);
        c.quality = casos[i].q; c.lossless = casos[i].lossless; c.filter_strength = casos[i].filtro;
        c.filter_sharpness = casos[i].nitidez; c.segments = casos[i].seg ? casos[i].seg : 1; c.partitions = casos[i].part;
        c.sns_strength = casos[i].sns; c.method = casos[i].metodo; c.alpha_filtering = casos[i].alfa_filt;
        c.alpha_compression = casos[i].alfa_comp; c.exact = casos[i].exact;
        if (!strcmp(casos[i].n, "vp8-q50-simples")) c.filter_type = 0;
        com_config(dir, casos[i].n, casos[i].w, casos[i].h, casos[i].tipo, casos[i].alfa, &c);
    }
    /* paletas (2, 4, 16 y 200 colores) */
    for (int k = 0; k < 4; k++) {
        int ncor = (int[]){ 2, 4, 16, 200 }[k];
        int w = 53, h = 29;
        uint8_t *p = malloc(w * h * 4);
        for (int i = 0; i < w * h; i++) { int idx = (i * 7 + i / w) % ncor; p[i*4] = idx * 37; p[i*4+1] = idx * 11; p[i*4+2] = 255 - idx; p[i*4+3] = k == 1 ? (idx & 1) * 255 : 255; }
        uint8_t *o; size_t n = WebPEncodeLosslessRGBA(p, w, h, w * 4, &o);
        char nome[64]; snprintf(nome, sizeof nome, "vp8l-paleta%d", ncor);
        gravar(dir, nome, o, n); WebPFree(o); free(p);
    }
    /* animado: tres cuadros, el primero más pequeño y desplazado */
    {
        WebPAnimEncoderOptions ao; WebPAnimEncoderOptionsInit(&ao);
        ao.allow_mixed = 0;
        WebPAnimEncoder *e = WebPAnimEncoderNew(64, 48, &ao);
        WebPConfigInit(&c); c.quality = 80;
        for (int f = 0; f < 3; f++) {
            uint8_t *p = padrao(64, 48, f, 0);
            WebPPicture pic; WebPPictureInit(&pic); pic.width = 64; pic.height = 48; pic.use_argb = 1;
            WebPPictureImportRGBA(&pic, p, 64 * 4);
            WebPAnimEncoderAdd(e, &pic, f * 100, &c);
            WebPPictureFree(&pic); free(p);
        }
        WebPAnimEncoderAdd(e, NULL, 300, NULL);
        WebPData d; WebPDataInit(&d);
        WebPAnimEncoderAssemble(e, &d);
        gravar(dir, "anim-vp8", d.bytes, d.size);
        WebPDataClear(&d); WebPAnimEncoderDelete(e);
    }
    if (modo == 1) {
        /* conjunto grande y aleatorio para comprobar a fondo (no va al repositorio) */
        for (int i = 0; i < 300; i++) {
            WebPConfigInit(&c);
            int w = 1 + rnd() % 300, h = 1 + rnd() % 200;
            c.lossless = rnd() % 3 == 0;
            c.quality = rnd() % 101; c.method = rnd() % 7;
            c.filter_strength = rnd() % 101; c.filter_sharpness = rnd() % 8; c.filter_type = rnd() % 2;
            c.segments = 1 + rnd() % 4; c.partitions = rnd() % 4; c.sns_strength = rnd() % 101;
            c.alpha_filtering = rnd() % 3; c.alpha_compression = rnd() % 2; c.exact = rnd() % 2;
            char nome[64]; snprintf(nome, sizeof nome, "r%03d", i);
            com_config(dir, nome, w, h, rnd() % 4, rnd() % 3, &c);
        }
    }
    return 0;
}
