/* SPDX-License-Identifier: GPL-3.0-or-later */
/* AoEN en el PC (D530): tamaño de dibujo «Tamaño real -> 768», partida de 12 jugadores y muros por arrastre, sin ventana.
 * Imprime «FALLO ...» por cada comprobación que no se cumple y «aoen_muros OK» si todo va bien. */
#include "../userland/juegos/aoen/game.h"
#include "../userland/juegos/aoen/hilos.h"
#include "../userland/juegos/aoen/muros.h"
#include "../userland/juegos/aoen/ordenes.h"
#include <time.h>

static int fallos;
#define COMPROBAR(c, ...) do { if (!(c)) { ++fallos; printf("FALLO: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

/* ---------- el tamaño de dibujo ---------- */
static void tamanos(void) {
	int w, h, ch;
	ch = dibujo_tam(1920, 1080, ESCALA_ALTO_768, &w, &h);
	COMPROBAR(ch && w == 1365 && h == 768, "1920x1080 -> %dx%d (se esperaba 1365x768)", w, h);
	printf("tamaño: 1920x1080 -> %dx%d\n", w, h);
	dibujo_tam(2560, 1440, ESCALA_ALTO_768, &w, &h);
	COMPROBAR(w == 1365 && h == 768, "2560x1440 -> %dx%d", w, h);
	dibujo_tam(1920, 1200, ESCALA_ALTO_768, &w, &h);
	COMPROBAR(w == 1229 && h == 768, "1920x1200 -> %dx%d (16:10: 1229x768)", w, h);
	dibujo_tam(3440, 1440, ESCALA_ALTO_768, &w, &h);
	COMPROBAR(w == 1835 && h == 768, "3440x1440 -> %dx%d (21:9)", w, h);
	ch = dibujo_tam(1024, 768, ESCALA_ALTO_768, &w, &h);
	COMPROBAR(!ch && w == 1024 && h == 768, "un escritorio de 768 de alto no cambia (%dx%d)", w, h);
	ch = dibujo_tam(1366, 768, ESCALA_ALTO_768, &w, &h);
	COMPROBAR(!ch && w == 1366 && h == 768, "1366x768 no cambia (%dx%d)", w, h);
	dibujo_tam(1920, 1080, 75, &w, &h);
	COMPROBAR(w == 1440 && h == 810, "el 75 %% de siempre sigue igual (%dx%d)", w, h);
	dibujo_tam(1920, 1080, 100, &w, &h);
	COMPROBAR(w == 1920 && h == 1080, "el 100 %% no cambia (%dx%d)", w, h);
}

/* ---------- 12 jugadores ---------- */
static void doce(void) {
	Setup s;
	memset(&s, 0, sizeof s);
	s.width = s.height = 48;   /* con más de 8 jugadores el motor sube el lado a 100 */
	s.seed = 21; s.players = 12; s.map_kind = 3; s.popcap = 75; s.villagers = 4; s.victory = VIC_STANDARD;
	for (int i = 0; i < MAX_PLAYERS; ++i) { s.civ[i] = i % NUM_CIVS; s.team[i] = 100 + i; s.ai_diff[i] = 1; s.color[i] = i + 1; }
	world_new(&s);
	COMPROBAR(MAX_PLAYERS == 12, "MAX_PLAYERS = %d", MAX_PLAYERS);
	COMPROBAR(W.w >= 100 && W.h >= 100, "con 12 jugadores el mapa mide %dx%d (mínimo 100)", W.w, W.h);
	float cx[12], cy[12]; int tc[12] = { 0 };
	for (int i = 0; i < W.nents; ++i) {
		Entity *e = &W.ents[i];
		if (e->alive && e->type == E_TOWN_CENTER && e->owner >= 0 && e->owner < 12) { cx[e->owner] = e->x; cy[e->owner] = e->y; ++tc[e->owner]; }
	}
	float dmin = 1e9f;
	for (int p = 0; p < 12; ++p) {
		COMPROBAR(tc[p] == 1 && W.pl[p].active, "el jugador %d tiene %d centros urbanos (activo=%d)", p + 1, tc[p], W.pl[p].active);
		for (int q = p + 1; q < 12; ++q) { float d = hypotf(cx[p] - cx[q], cy[p] - cy[q]); if (d < dmin) dmin = d; }
	}
	COMPROBAR(dmin >= 12.0f, "dos jugadores empiezan a solo %.1f casillas", dmin);
	printf("12 jugadores: mapa %dx%d, distancia mínima entre inicios %.1f casillas\n", W.w, W.h, dmin);
	int vistos = 0;
	for (int p = 0; p < 12; ++p) { int c = pcolor(p); COMPROBAR(c >= 0 && c < 12 && !((vistos >> c) & 1), "color repetido o fuera de rango en el jugador %d (%d)", p + 1, c); vistos |= 1 << c; }
	for (int p = 0; p < 12; ++p) W.pl[p].ai = 1;
	W.human = 0;
	clock_t t0 = clock();
	long ticks = 0;
	while (W.time < 300.0f && !W.over) { world_update(1.0f / 30); ++ticks; }
	double seg = (double)(clock() - t0) / CLOCKS_PER_SEC;
	int con_aldeanos = 0, con_edificios = 0;
	for (int p = 0; p < 12; ++p) {
		int ald = 0, edi = 0;
		for (int i = 0; i < W.nents; ++i) { Entity *e = &W.ents[i]; if (!e->alive || e->owner != p) continue; if (e->type == E_VILLAGER) ++ald; else if (is_building(e->type)) ++edi; }
		con_aldeanos += ald > 4; con_edificios += edi > 1;
	}
	COMPROBAR(con_aldeanos == 12 && con_edificios == 12, "tras 300 s: %d con aldeanos nuevos y %d con edificios nuevos (se esperaban 12)", con_aldeanos, con_edificios);
	printf("12 jugadores de la máquina: %ld tics (%.0f s de juego) en %.2f s de CPU = %.3f ms por tic\n", ticks, W.time, seg, seg * 1000.0 / (double)ticks);
	COMPROBAR(seg * 1000.0 / (double)ticks < 8.0, "demasiado lento: %.2f ms por tic", seg * 1000.0 / (double)ticks);
	world_free();
}

/* ---------- muros ---------- */
static void mundo2(void) {
	Setup s;
	memset(&s, 0, sizeof s);
	s.width = s.height = 64; s.seed = 5; s.players = 2; s.map_kind = 3; s.popcap = 75; s.villagers = 4;
	s.start_res[RES_WOOD] = 200; s.start_res[RES_FOOD] = 200;
	for (int i = 0; i < MAX_PLAYERS; ++i) { s.civ[i] = i % NUM_CIVS; s.team[i] = i + 1; }
	world_new(&s);
	for (int p = 0; p < 2; ++p) { W.pl[p].ai = 0; W.pl[p].age = AGE_IRON; }
	for (int j = 0; j < W.h; ++j) for (int i = 0; i < W.w; ++i) { W.tile[j * W.w + i] = TILE_GRASS; }
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && is_resource(W.ents[i].type)) W.ents[i].alive = 0;
	memset(W.block, 0, (size_t)W.w * W.h);
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && is_building(W.ents[i].type)) {   /* los bloqueos de los edificios que quedan */
		Entity *e = &W.ents[i]; for (int y = 0; y < e->size; ++y) for (int x = 0; x < e->size; ++x) W.block[(e->by + y) * W.w + e->bx + x] = 1;
	}
}

static int aldeanos(Ref *r, int n, float x, float y) {
	int k = 0;
	for (; k < n; ++k) { int i = dev_place(E_VILLAGER, 0, x + k * 0.5f, y); r[k] = ent_ref(i); }
	return k;
}
static int hasta_terminar(float max) {   /* avanza hasta que no queden tramos sin terminar */
	for (float t = 0; t < max; t += 1.0f / 30) {
		world_update(1.0f / 30);
		int pend = 0;
		for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_WALL && W.ents[i].progress < 1) ++pend;
		if (!pend) return 1;
	}
	return 0;
}
static int stone(void) { return W.pl[0].res[RES_STONE]; }

static void muros(void) {
	int tx[MURO_MAX], ty[MURO_MAX];
	/* el trazado: recta, vertical y diagonal en escalera siempre con vecinos de lado */
	int n = muro_trazar(10, 10, 17, 10, tx, ty, MURO_MAX);
	COMPROBAR(n == 8 && tx[0] == 10 && tx[7] == 17 && ty[3] == 10, "recta en x: %d tramos", n);
	n = muro_trazar(10, 10, 10, 4, tx, ty, MURO_MAX);
	COMPROBAR(n == 7 && ty[6] == 4, "recta en y hacia atrás: %d tramos", n);
	n = muro_trazar(10, 10, 16, 15, tx, ty, MURO_MAX);   /* casi diagonal */
	int ok = n > 6;
	for (int k = 1; k < n; ++k) ok &= abs(tx[k] - tx[k - 1]) + abs(ty[k] - ty[k - 1]) == 1;
	COMPROBAR(ok && n >= 12, "diagonal en escalera sin saltos: %d tramos", n);
	n = muro_trazar(5, 5, 5, 5, tx, ty, MURO_MAX);
	COMPROBAR(n == 1, "un solo clic = 1 tramo (%d)", n);
	n = muro_trazar(0, 0, 400, 0, tx, ty, MURO_MAX);
	COMPROBAR(n == MURO_MAX, "el tope de %d tramos (%d)", MURO_MAX, n);
	/* las clases de pieza según la máscara */
	COMPROBAR(muro_clase(0) == PZ_AISLADA && muro_clase(MV_XP) == PZ_EXTREMO && muro_clase(MV_XP | MV_XM) == PZ_RECTA && muro_clase(MV_YP | MV_YM) == PZ_RECTA
		&& muro_clase(MV_XP | MV_YP) == PZ_ESQUINA && muro_clase(MV_XP | MV_YP | MV_XM) == PZ_T && muro_clase(15) == PZ_CRUZ, "clases de pieza");

	/* un muro de 9 tramos: cuesta 45 de piedra y deja 9 piezas unidas (2 extremos y 7 rectas) */
	mundo2();
	float cx = 0, cy = 0;
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_TOWN_CENTER && W.ents[i].owner == 0) { cx = W.ents[i].x; cy = W.ents[i].y; }
	int bx = (int)cx + 6, by = (int)cy - 8;
	W.pl[0].res[RES_STONE] = 200;
	Ref trab[4]; aldeanos(trab, 4, cx + 3, cy + 4);
	int antes = stone();
	COMPROBAR(cmd_muro(0, trab, 4, bx, by, bx + 8, by), "cmd_muro devolvió 0");
	COMPROBAR(antes - stone() == 45, "el muro de 9 tramos costó %d de piedra (45)", antes - stone());
	int obras = 0; for (int i = 0; i < W.nents; ++i) obras += W.ents[i].alive && W.ents[i].type == E_WALL && W.ents[i].progress < 1;
	COMPROBAR(obras == 9, "9 tramos en obra (%d)", obras);
	COMPROBAR(hasta_terminar(300), "los aldeanos no terminaron el muro");
	int cl[PZ_CLASES], tot = muro_resumen(0, cl);
	printf("muro recto: %d piezas (extremos %d, rectas %d, esquinas %d, T %d, cruces %d, aisladas %d)\n", tot, cl[PZ_EXTREMO], cl[PZ_RECTA], cl[PZ_ESQUINA], cl[PZ_T], cl[PZ_CRUZ], cl[PZ_AISLADA]);
	COMPROBAR(tot == 9 && cl[PZ_EXTREMO] == 2 && cl[PZ_RECTA] == 7 && cl[PZ_AISLADA] == 0, "muro recto: %d piezas, %d extremos, %d rectas", tot, cl[PZ_EXTREMO], cl[PZ_RECTA]);

	/* desde su final, otro en perpendicular de 5 tramos (uno ya existe): una esquina; y una travesía por el medio: una T */
	COMPROBAR(cmd_muro(0, trab, 4, bx + 8, by, bx + 8, by + 4), "cmd_muro 2 devolvió 0");
	COMPROBAR(cmd_muro(0, trab, 4, bx + 4, by + 1, bx + 4, by + 3), "cmd_muro 3 devolvió 0");
	COMPROBAR(hasta_terminar(300), "no terminaron los otros");
	tot = muro_resumen(0, cl);
	printf("muro en L con una T: %d piezas (extremos %d, rectas %d, esquinas %d, T %d, cruces %d, aisladas %d)\n", tot, cl[PZ_EXTREMO], cl[PZ_RECTA], cl[PZ_ESQUINA], cl[PZ_T], cl[PZ_CRUZ], cl[PZ_AISLADA]);
	COMPROBAR(tot == 9 + 4 + 3, "total de piezas %d (16)", tot);
	COMPROBAR(cl[PZ_ESQUINA] == 1 && cl[PZ_T] == 1 && cl[PZ_AISLADA] == 0, "esquinas %d, T %d", cl[PZ_ESQUINA], cl[PZ_T]);
	COMPROBAR(cl[PZ_EXTREMO] == 2 + 1 - 1 + 0 + 1 - 0 || cl[PZ_EXTREMO] == 3, "extremos %d", cl[PZ_EXTREMO]);
	/* cada pieza terminada tiene al menos un vecino y nunca hay un hueco: todas son del mismo conjunto conexo */
	int conexas = 0, total = 0;
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_WALL) { ++total; conexas += muro_vecinos((int)W.ents[i].x, (int)W.ents[i].y, 0) != 0; }
	COMPROBAR(conexas == total, "%d de %d tramos sin vecinos", total - conexas, total);

	/* sin piedra bastante: solo los tramos que se pueden pagar */
	W.pl[0].res[RES_STONE] = 12;
	int antes2 = stone();
	COMPROBAR(cmd_muro(0, trab, 4, bx, by + 10, bx + 5, by + 10), "con 12 de piedra cmd_muro debería hacer 2 tramos");
	COMPROBAR(antes2 - stone() == 10, "con 12 de piedra se pagan 2 tramos (%d)", antes2 - stone());
	W.pl[0].res[RES_STONE] = 0;
	COMPROBAR(!cmd_muro(0, trab, 4, bx, by + 12, bx + 3, by + 12), "sin piedra no se construye nada");
	/* una línea que cruza algo ocupado se salta esas casillas y no las cobra */
	W.pl[0].res[RES_STONE] = 200;
	int a3 = stone();
	COMPROBAR(cmd_muro(0, trab, 4, bx, by, bx + 8, by) == 0 && a3 == stone(), "sobre un muro ya hecho no hace nada ni cobra");
	/* la orden en red: ida y vuelta por el formato de red */
	OrdRed o; memset(&o, 0, sizeof o);
	o.op = OP_MURO; o.jug = 3; o.nref = 2; o.ref[0] = trab[0]; o.ref[1] = trab[1]; o.a = 300 | (200 << 16); o.b = 310 | (205 << 16);
	u8 buf[128]; int len = ord_codificar(&o, buf, sizeof buf);
	OrdRed p2; int r = ord_decodificar(buf, len, &p2);
	COMPROBAR(len > 0 && r == len && p2.op == OP_MURO && p2.a == o.a && p2.b == o.b && p2.nref == 2, "OP_MURO ida y vuelta por la red");
	world_free();
}

int main(void) {
	hilos_iniciar();
	tamanos();
	doce();
	muros();
	if (fallos) { printf("aoen_muros: %d fallos\n", fallos); return 1; }
	printf("aoen_muros OK\n");
	return 0;
}
