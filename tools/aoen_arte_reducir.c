/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Herramienta del PC para tools/aoen_arte_libre.sh (D495): lee un PNG RGBA grande (arte libre CC0), lo reduce por área con
 * el alfa premultiplicado y lo escribe como un fichero crudo: marca, ancho, alto y el desplazamiento (x, y) del recorte dentro de la imagen reducida (u32 little endian), y los píxeles RGBA.
 *   uso: aoen_arte_reducir entrada.png salida.raw factor [recorte]
 * factor es la escala (0,055 = 5,5 %); con recorte (otro argumento cualquiera) no se recorta el borde transparente. */
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#include "stb_image.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
	if (argc < 4) { fprintf(stderr, "uso: %s entrada.png salida.raw factor [sin-recorte]\n", argv[0]); return 2; }
	int w, h, n;
	unsigned char *s = stbi_load(argv[1], &w, &h, &n, 4);
	if (!s) { fprintf(stderr, "no se pudo leer %s\n", argv[1]); return 1; }
	double f = atof(argv[3]);
	int dw = (int)(w * f + 0.5), dh = (int)(h * f + 0.5);
	if (dw < 1 || dh < 1) return 1;
	unsigned char *d = (unsigned char *)calloc((size_t)dw * dh, 4);
	for (int y = 0; y < dh; ++y) {
		int y0 = (int)(y / f), y1 = (int)((y + 1) / f); if (y1 <= y0) y1 = y0 + 1; if (y1 > h) y1 = h;
		for (int x = 0; x < dw; ++x) {
			int x0 = (int)(x / f), x1 = (int)((x + 1) / f); if (x1 <= x0) x1 = x0 + 1; if (x1 > w) x1 = w;
			double r = 0, g = 0, b = 0, a = 0; int cnt = 0;
			for (int j = y0; j < y1; ++j) for (int i = x0; i < x1; ++i) {
				const unsigned char *p = s + ((size_t)j * w + i) * 4;
				r += p[0] * p[3]; g += p[1] * p[3]; b += p[2] * p[3]; a += p[3]; ++cnt;
			}
			unsigned char *o = d + ((size_t)y * dw + x) * 4;
			if (a > 0) { o[0] = (unsigned char)(r / a + 0.5); o[1] = (unsigned char)(g / a + 0.5); o[2] = (unsigned char)(b / a + 0.5); o[3] = (unsigned char)(a / cnt + 0.5); }
		}
	}
	free(s);
	int x0 = 0, y0 = 0, x1 = dw, y1 = dh;
	if (argc < 5) {
		x0 = dw; y0 = dh; x1 = 0; y1 = 0;
		for (int y = 0; y < dh; ++y) for (int x = 0; x < dw; ++x) if (d[((size_t)y * dw + x) * 4 + 3] > 8) { if (x < x0) x0 = x; if (x >= x1) x1 = x + 1; if (y < y0) y0 = y; if (y >= y1) y1 = y + 1; }
		if (x1 <= x0) { x0 = 0; y0 = 0; x1 = dw; y1 = dh; }
	}
	FILE *o = fopen(argv[2], "wb");
	if (!o) return 1;
	unsigned hdr[5] = { 0x41474252u, (unsigned)(x1 - x0), (unsigned)(y1 - y0), (unsigned)x0, (unsigned)y0 };
	fwrite(hdr, 4, 5, o);
	for (int y = y0; y < y1; ++y) fwrite(d + ((size_t)y * dw + x0) * 4, 4, (size_t)(x1 - x0), o);
	fclose(o);
	free(d);
	return 0;
}
