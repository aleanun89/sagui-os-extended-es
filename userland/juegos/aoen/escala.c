/* SPDX-License-Identifier: GPL-3.0-or-later */
/* AoEN, copyright de su autor (el mantenedor de SaguiOS-Extended); GPL v3 o posterior. Port a SaguiOS: D382. */
/* Tamaño del búfer de dibujo en pantalla completa a partir del escritorio y de la resolución de dibujo elegida (D530).
 * Es una función pura (sin SDL) para probarla en el PC. */
#include "aoen.h"

/* escala: 100 = nativa; 75 o 50 = ese porcentaje del escritorio (nunca por debajo de 640x480);
 * ESCALA_ALTO_768 = «Tamaño real -> 768»: el alto pasa a 768 y el ancho sigue la relación de aspecto real del escritorio
 * (1920x1080 -> 1365x768). Si el escritorio ya tiene 768 de alto o menos, se queda como está. Devuelve 1 si cambió el tamaño. */
int dibujo_tam(int dw, int dh, int escala, int *w, int *h) {
	*w = dw; *h = dh;
	if (dw <= 0 || dh <= 0) return 0;
	if (escala == ESCALA_ALTO_768) {
		if (dh <= 768) return 0;
		int ew = (int)(((long long)dw * 768 + dh / 2) / dh);
		if (ew < 640) ew = 640;
		*w = ew; *h = 768;
		return 1;
	}
	int pct = escala > 0 && escala < 100 ? escala : 100;
	int ew = (dw * pct / 100) & ~1, eh = (dh * pct / 100) & ~1;
	if (pct < 100 && ew >= 640 && eh >= 480) { *w = ew; *h = eh; return 1; }
	return 0;
}
