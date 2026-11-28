/* SPDX-License-Identifier: GPL-3.0-or-later */
/* AoEN, copyright de su autor (el mantenedor de SaguiOS-Extended); GPL v3 o posterior. Port a SaguiOS: D382. */
/* Muros por arrastre (D530). Ver muros.h. El arte es propio: piedra clara en bloques, con un pilar solo donde el muro
 * cambia de dirección o acaba; los tramos rectos son una pieza continua que enlaza con la casilla vecina sin huecos. */
#include "muros.h"
#include "ui.h"

int muro_tinte;

/* ---------- trazado ---------- */

int muro_trazar(int x0, int y0, int x1, int y1, int *tx, int *ty, int max) {
	int dx = x1 - x0, dy = y1 - y0, adx = abs(dx), ady = abs(dy), n = 0;
	int sx = dx < 0 ? -1 : 1, sy = dy < 0 ? -1 : 1;
	if (max > MURO_MAX) max = MURO_MAX;
	if (adx >= 2 * ady || ady == 0) {          /* a lo largo de x */
		for (int k = 0; k <= adx && n < max; ++k) { tx[n] = x0 + sx * k; ty[n] = y0; ++n; }
	} else if (ady >= 2 * adx) {               /* a lo largo de y */
		for (int k = 0; k <= ady && n < max; ++k) { tx[n] = x0; ty[n] = y0 + sy * k; ++n; }
	} else {                                   /* diagonal en escalera: cada paso en diagonal lleva una casilla de enlace */
		int d = (adx + ady + 1) / 2;
		for (int k = 0; k <= d && n < max; ++k) {
			tx[n] = x0 + sx * k; ty[n] = y0 + sy * k; ++n;
			if (k < d && n < max) { tx[n] = x0 + sx * (k + 1); ty[n] = y0 + sy * k; ++n; }
		}
	}
	return n;
}

/* ---------- rejilla de vecinos ---------- */

static u8 *rej; static int rej_w, rej_h, rej_gen;
static int *rej_lista, rej_n, rej_cap;   /* casillas marcadas, para borrarlas sin recorrer todo el mapa */

static void rej_poner(int i, int v) {
	if (rej[i] == 0 && v) {
		if (rej_n == rej_cap) { int c = rej_cap ? rej_cap * 2 : 256; int *p = (int *)realloc(rej_lista, sizeof(int) * (size_t)c); if (!p) return; rej_lista = p; rej_cap = c; }
		rej_lista[rej_n++] = i;
	}
	rej[i] = (u8)v;
}

void muro_rejilla_rehacer(void) {
	if (!W.w || !W.h) return;
	if (!rej || rej_w != W.w || rej_h != W.h || rej_gen != (int)world_gen()) {
		free(rej); free(rej_lista);
		rej = (u8 *)calloc((size_t)W.w * W.h, 1); rej_lista = NULL; rej_n = rej_cap = 0;
		rej_w = W.w; rej_h = W.h; rej_gen = (int)world_gen();
		if (!rej) return;
	}
	for (int k = 0; k < rej_n; ++k) rej[rej_lista[k]] = 0;
	rej_n = 0;
	for (int i = 0; i < W.nents; ++i) {
		const Entity *e = &W.ents[i];
		if (!e->alive || e->owner < 0 || (e->type != E_WALL && e->type != E_TOWER)) continue;
		int x = (int)floorf(e->x), y = (int)floorf(e->y);
		if (x < 0 || y < 0 || x >= W.w || y >= W.h) continue;
		rej_poner(y * W.w + x, e->owner + 1);
	}
}

void muro_rejilla_marcar(int x, int y, int dueno) {
	if (!rej || x < 0 || y < 0 || x >= rej_w || y >= rej_h) return;
	if (dueno < 0) { rej[y * rej_w + x] = 0; return; }   /* la casilla sigue en la lista: al rehacer se borra igual */
	rej_poner(y * rej_w + x, dueno + 1);
}

int muro_vecinos(int x, int y, int dueno) {
	static const int d[4][2] = { { 1, 0 }, { 0, 1 }, { -1, 0 }, { 0, -1 } };
	int m = 0;
	if (!rej) return 0;
	for (int k = 0; k < 4; ++k) {
		int nx = x + d[k][0], ny = y + d[k][1];
		if (nx < 0 || ny < 0 || nx >= rej_w || ny >= rej_h) continue;
		int v = rej[ny * rej_w + nx];
		if (v && same_team(dueno, v - 1)) m |= 1 << k;
	}
	return m;
}

int muro_clase(int m) {
	int n = (m & 1) + ((m >> 1) & 1) + ((m >> 2) & 1) + ((m >> 3) & 1);
	if (n == 0) return PZ_AISLADA;
	if (n == 1) return PZ_EXTREMO;
	if (n == 2) return (m == (MV_XP | MV_XM) || m == (MV_YP | MV_YM)) ? PZ_RECTA : PZ_ESQUINA;
	return n == 3 ? PZ_T : PZ_CRUZ;
}

int muro_resumen(int dueno, int *clases) {
	int c[PZ_CLASES] = { 0 }, total = 0;
	muro_rejilla_rehacer();
	for (int i = 0; i < W.nents; ++i) {
		const Entity *e = &W.ents[i];
		if (!e->alive || e->type != E_WALL || e->owner != dueno || e->progress < 1) continue;
		++c[muro_clase(muro_vecinos((int)floorf(e->x), (int)floorf(e->y), dueno))];
		++total;
	}
	if (clases) memcpy(clases, c, sizeof c);
	return total;
}

int muro_siguiente(Entity *u, const Entity *hecho) {
	int mejor = -1; float mejor_d = 1e9f;
	for (int j = 0; j < W.nents; ++j) {
		const Entity *t = &W.ents[j];
		if (!t->alive || t->type != E_WALL || t->owner != hecho->owner || t->progress >= 1 || t == hecho) continue;
		float dx = t->x - u->x, dy = t->y - u->y, d = dx * dx + dy * dy;
		if (d > 36.0f) continue;
		d += 9.0f * t->builders;   /* mejor un tramo sin nadie que otro con constructores */
		if (d < mejor_d) { mejor_d = d; mejor = j; }
	}
	if (mejor < 0) return 0;
	cmd_target(ent_ref((int)(u - W.ents)), ent_ref(mejor));
	return 1;
}

/* ---------- dibujo ---------- */

static u32 mul(u32 c, int f) {   /* f: 0..256 */
	return gfx_rgb((int)((c >> 16) & 255) * f >> 8, (int)((c >> 8) & 255) * f >> 8, (int)(c & 255) * f >> 8);
}

/* relleno de un cuadrilátero convexo por filas */
static void cuadrilatero(const int *p, u32 col) {
	int y0 = p[1], y1 = p[1];
	for (int i = 1; i < 4; ++i) { if (p[2 * i + 1] < y0) y0 = p[2 * i + 1]; if (p[2 * i + 1] > y1) y1 = p[2 * i + 1]; }
	for (int y = y0; y <= y1; ++y) {
		int xl = 1 << 30, xr = -(1 << 30);
		for (int i = 0; i < 4; ++i) {
			int ax = p[2 * i], ay = p[2 * i + 1], bx = p[2 * ((i + 1) & 3)], by = p[2 * ((i + 1) & 3) + 1];
			if (ay == by) { if (y == ay) { xl = MIN(xl, MIN(ax, bx)); xr = MAX(xr, MAX(ax, bx)); } continue; }
			if ((y < ay && y < by) || (y > ay && y > by)) continue;
			int x = ax + (bx - ax) * (y - ay) / (by - ay);
			xl = MIN(xl, x); xr = MAX(xr, x);
		}
		if (xl <= xr) gfx_fill(xl, y, xr - xl + 1, 1, col);
	}
}

typedef struct { int cx, cy; float z, alt; u32 claro, medio, oscuro, junta; } Ctx;

/* proyección de un punto en coordenadas relativas al centro de la casilla (en casillas) y altura (en unidades de 1/32 de casilla) */
static void pr(const Ctx *c, float x, float y, float h, int *sx, int *sy) {
	*sx = c->cx + (int)floorf((x + y) * 32.0f * c->z + 0.5f);
	*sy = c->cy + (int)floorf((x - y) * 16.0f * c->z - h * c->z * c->alt + 0.5f);
}

/* un bloque [x0,x1] x [y0,y1] de altura h: la cara +x, la cara -y y la tapa; las juntas de la piedra en las caras */
static void bloque(const Ctx *c, float x0, float x1, float y0, float y1, float h, u32 tapa) {
	int a[8], q[8];
	/* cara +x (a la derecha, abajo) */
	pr(c, x1, y0, 0, &q[0], &q[1]); pr(c, x1, y1, 0, &q[2], &q[3]); pr(c, x1, y1, h, &q[4], &q[5]); pr(c, x1, y0, h, &q[6], &q[7]);
	cuadrilatero(q, c->medio);
	/* cara -y (a la izquierda, abajo) */
	pr(c, x0, y0, 0, &a[0], &a[1]); pr(c, x1, y0, 0, &a[2], &a[3]); pr(c, x1, y0, h, &a[4], &a[5]); pr(c, x0, y0, h, &a[6], &a[7]);
	cuadrilatero(a, c->oscuro);
	/* juntas: una hilada a media altura y juntas verticales cada 0,25 casilla, desplazadas en la hilada de arriba */
	int j0x, j0y, j1x, j1y;
	pr(c, x1, y0, h * 0.5f, &j0x, &j0y); pr(c, x1, y1, h * 0.5f, &j1x, &j1y); gfx_line(j0x, j0y, j1x, j1y, c->junta);
	pr(c, x0, y0, h * 0.5f, &j0x, &j0y); pr(c, x1, y0, h * 0.5f, &j1x, &j1y); gfx_line(j0x, j0y, j1x, j1y, c->junta);
	for (float t = x0 + 0.125f; t < x1 - 0.01f; t += 0.25f) {   /* cara -y: juntas verticales según x */
		int top = (int)((t - x0) / 0.25f) & 1;
		pr(c, t, y0, top ? h * 0.5f : 0, &j0x, &j0y); pr(c, t, y0, top ? h : h * 0.5f, &j1x, &j1y); gfx_line(j0x, j0y, j1x, j1y, c->junta);
	}
	for (float t = y0 + 0.125f; t < y1 - 0.01f; t += 0.25f) {   /* cara +x: según y */
		int top = (int)((t - y0) / 0.25f) & 1;
		pr(c, x1, t, top ? h * 0.5f : 0, &j0x, &j0y); pr(c, x1, t, top ? h : h * 0.5f, &j1x, &j1y); gfx_line(j0x, j0y, j1x, j1y, c->junta);
	}
	/* tapa */
	pr(c, x0, y0, h, &a[0], &a[1]); pr(c, x1, y0, h, &a[2], &a[3]); pr(c, x1, y1, h, &a[4], &a[5]); pr(c, x0, y1, h, &a[6], &a[7]);
	cuadrilatero(a, tapa);
}

void muro_dibujar(const Entity *e, int sx, int sy, int color, int shade, int mascara, int tinte) {
	Ctx c;
	c.cx = sx; c.cy = sy; c.z = V.zoom;
	float prog = e->progress < 1 ? 0.25f + 0.75f * e->progress : 1.0f;
	c.alt = 1.0f;
	int f = shade > 256 ? 256 : shade;
	u32 base = tinte ? gfx_rgb(214, 120, 110) : gfx_rgb(206, 198, 178);
	/* el estado de los daños oscurece la piedra */
	if (e->maxhp > 0 && e->hp < e->maxhp * 0.5f) f = f * 85 / 100;
	c.claro = mul(base, f); c.medio = mul(tinte ? gfx_rgb(170, 90, 84) : gfx_rgb(158, 150, 134), f);
	c.oscuro = mul(tinte ? gfx_rgb(130, 66, 62) : gfx_rgb(122, 115, 103), f); c.junta = mul(tinte ? gfx_rgb(96, 46, 44) : gfx_rgb(88, 82, 72), f);
	u32 tapa = mul(base, f);
	float h = 20.0f * prog;           /* altura del muro, en unidades de 1/32 de casilla */
	float ancho = 0.17f, p = 0.23f;   /* medio ancho del tramo y del pilar */
	int clase = muro_clase(mascara);

	/* de lejos a cerca: -x y +y, el pilar, +x y -y */
	if (clase == PZ_RECTA) {
		if (mascara & MV_XP) bloque(&c, -0.5f, 0.5f, -ancho, ancho, h, tapa);
		else bloque(&c, -ancho, ancho, -0.5f, 0.5f, h, tapa);
	} else {
		if (mascara & MV_XM) bloque(&c, -0.5f, -p, -ancho, ancho, h, tapa);
		if (mascara & MV_YP) bloque(&c, -ancho, ancho, p, 0.5f, h, tapa);
		bloque(&c, -p, p, -p, p, h + 4.0f * prog, tapa);   /* pilar: un poco más alto */
		if (mascara & MV_XP) bloque(&c, p, 0.5f, -ancho, ancho, h, tapa);
		if (mascara & MV_YM) bloque(&c, -ancho, ancho, -0.5f, -p, h, tapa);
		/* en lo alto del pilar, un remate del color del jugador (se ve de quién es el muro) */
		int ax, ay;
		pr(&c, 0, 0, h + 4.0f * prog, &ax, &ay);
		int rr = MAX(2, (int)(5 * V.zoom));
		gfx_diamond(ax, ay, rr * 2, rr, mul(col_player[color % MAX_PLAYERS], tinte ? 200 : f));
	}
	/* grietas en un muro dañado */
	if (e->progress >= 1 && e->hp < e->maxhp * 0.5f) {
		int ax, ay;
		pr(&c, 0, 0, h * 0.6f, &ax, &ay);
		gfx_line(ax - 4, ay - 3, ax + 1, ay + 2, c.junta); gfx_line(ax + 1, ay + 2, ax - 1, ay + 6, c.junta);
	}
}
