/* SPDX-License-Identifier: GPL-3.0-or-later */
/* AoEN, copyright de su autor (el mantenedor de SaguiOS-Extended); GPL v3 o posterior. Port a SaguiOS: D382. */
/* Parte del editor de mapas (D644) que no es interfaz: mapa de partida hecho con el generador, pinceles de bosque y de costa, pila de
 * deshacer, quitar un inicio y el nombre del mapa. Va aparte de ui_editor.c para probarla en el PC sin los datos del juego (h638). */
#include "game.h"

static unsigned mezcla(unsigned a, unsigned b, unsigned c) {
	unsigned h = a * 2654435761u ^ (b + 0x9e3779b9u) * 2246822519u ^ (c + 0x85ebca6bu) * 3266489917u;
	h ^= h >> 15; h *= 2246822519u; h ^= h >> 13; h *= 3266489917u; h ^= h >> 16;
	return h;
}

static int en_pincel(int dx, int dy, int r) { return r < 2 || dx * dx + dy * dy <= r * r + r; }
static int es_agua(int x, int y) { return W.tile[y * W.w + x] >= TILE_WATER; }

/* ---------- mapa de partida con el generador ---------- */

int mapa_generado_base(int lado, int tipo, int jugadores, int semilla, EdDatos *d) {
	Setup s;
	memset(&s, 0, sizeof s);
	lado = CLAMP(lado, 48, 512);
	s.width = s.height = lado; s.seed = semilla; s.players = CLAMP(jugadores, 1, 8); s.popcap = 75; s.villagers = 4;
	s.map_kind = tipo <= 0 ? semilla % MAP_COUNT : (tipo - 1) % MAP_COUNT;
	s.explored = 1;
	for (int i = 0; i < MAX_PLAYERS; ++i) { s.civ[i] = 0; s.team[i] = 10 + i; s.ai_diff[i] = 1; }
	mapa_propio[0] = 0;
	world_new(&s);
	if (!W.w || !W.tile) { world_free(); return 0; }
	memset(d, 0, sizeof *d);
	mapa_esc_defecto(&d->esc);
	/* el centro urbano de cada jugador marca su inicio; luego se quita todo lo de los jugadores (queda terreno, recursos y animales) */
	for (int i = 0; i < W.nents; ++i) {
		const Entity *e = &W.ents[i];
		if (e->alive && e->type == E_TOWN_CENTER && e->owner >= 0 && e->owner < s.players) {
			d->ini[e->owner][0] = CLAMP((int)floorf(e->x), 3, W.w - 4);
			d->ini[e->owner][1] = CLAMP((int)floorf(e->y), 3, W.h - 4);
		}
	}
	d->nini = s.players;
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].owner >= 0) ent_quitar(i);
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_CARCASS) ent_quitar(i);
	memset(W.fog, 2, (size_t)W.w * W.h);
	W.setup.explored = 1;
	W.human = 0; W.over = 0;
	for (int p = 0; p < MAX_PLAYERS; ++p) W.pl[p].civ = 0;
	W.pl[0].active = 1;
	if (!W.rng) W.rng = 2463534242u;
	AOEN_LOG("[AOEN] editor: mapa generado de tipo %d, %dx%d, semilla %d, %d inicios", s.map_kind, W.w, W.h, semilla, d->nini);
	return 1;
}

/* ---------- pinceles ---------- */

/* Bosque: la densidad del trazo (55 a 90 %) sale de su número; en celdas de 5x5 una de cada cinco queda casi vacía (claros), y el
 * resto se decide casilla a casilla, de modo que no salen filas ni rectángulos llenos. */
int mapa_pincel_bosque(int cx, int cy, int r, unsigned trazo) {
	int dens = 55 + (int)(mezcla(trazo, 1, 2) % 36), puestos = 0;
	for (int y = cy - r; y <= cy + r; ++y)
		for (int x = cx - r; x <= cx + r; ++x) {
			if (x < 0 || y < 0 || x >= W.w || y >= W.h || !en_pincel(x - cx, y - cy, r)) continue;
			if (es_agua(x, y) || W.block[y * W.w + x]) continue;
			int d = mezcla(trazo, (unsigned)(x / 5), (unsigned)(y / 5)) % 5 == 0 ? 6 : dens;
			if ((int)(mezcla(trazo + 7, (unsigned)x, (unsigned)y) % 100) >= d) continue;
			if (ent_poner(E_TREE, (float)x, (float)y) >= 0) ++puestos;
		}
	return puestos;
}

/* Costa: el agua honda a menos de tres casillas de tierra pasa a poco honda: una orilla de dos casillas alrededor de las islas y
 * de la ribera, donde se puede pescar desde la orilla y llegan los barcos pequeños. */
int mapa_pincel_costa(int cx, int cy, int r) {
	int n = 0;
	for (int y = cy - r; y <= cy + r; ++y)
		for (int x = cx - r; x <= cx + r; ++x) {
			if (x < 0 || y < 0 || x >= W.w || y >= W.h || !en_pincel(x - cx, y - cy, r)) continue;
			int i = y * W.w + x;
			if (W.tile[i] != TILE_DEEP) continue;
			int tierra = 0;
			for (int dy = -2; dy <= 2 && !tierra; ++dy)
				for (int dx = -2; dx <= 2; ++dx) {
					int xx = x + dx, yy = y + dy;
					if (xx >= 0 && yy >= 0 && xx < W.w && yy < W.h && W.tile[yy * W.w + xx] < TILE_WATER) { tierra = 1; break; }
				}
			if (!tierra) continue;
			W.tile[i] = TILE_WATER; W.variant[i] = (u8)(mezcla((unsigned)x, (unsigned)y, 3) % 9);
			for (int k = 0; k < W.nents; ++k)   /* las perlas necesitan agua honda */
				if (W.ents[k].alive && W.ents[k].type == E_PEARL && (int)floorf(W.ents[k].x) == x && (int)floorf(W.ents[k].y) == y) ent_quitar(k);
			++n;
		}
	return n;
}

/* ---------- deshacer ---------- */

typedef struct { short tipo, dueno; float x, y; int variant; } ObjInst;
typedef struct { int w, h, n; u8 *tile, *variant; ObjInst *obj; EdDatos d; } Inst;
static Inst pila[ED_DESHACER_MAX];
static int npila;

static void inst_liberar(Inst *s) { free(s->tile); free(s->variant); free(s->obj); memset(s, 0, sizeof *s); }

void ed_deshacer_vaciar(void) { for (int i = 0; i < npila; ++i) inst_liberar(&pila[i]); npila = 0; }
int ed_deshacer_hay(void) { return npila > 0; }

int ed_deshacer_guardar(const EdDatos *d) {
	if (!W.w || !W.tile) return 0;
	if (npila == ED_DESHACER_MAX) {   /* llena: se pierde la más antigua */
		inst_liberar(&pila[0]);
		memmove(&pila[0], &pila[1], sizeof(Inst) * (ED_DESHACER_MAX - 1));
		memset(&pila[ED_DESHACER_MAX - 1], 0, sizeof(Inst));
		--npila;
	}
	Inst *s = &pila[npila];
	size_t n = (size_t)W.w * W.h;
	int vivas = 0;
	for (int i = 0; i < W.nents; ++i) vivas += W.ents[i].alive;
	s->w = W.w; s->h = W.h; s->d = *d;
	s->tile = (u8 *)malloc(n); s->variant = (u8 *)malloc(n); s->obj = (ObjInst *)malloc(sizeof(ObjInst) * (size_t)(vivas + 1));
	if (!s->tile || !s->variant || !s->obj) { inst_liberar(s); return 0; }   /* sin memoria: no se puede deshacer este paso */
	memcpy(s->tile, W.tile, n); memcpy(s->variant, W.variant, n);
	for (int i = 0; i < W.nents; ++i) {
		const Entity *e = &W.ents[i];
		if (!e->alive) continue;
		ObjInst o = { (short)e->type, (short)e->owner, e->x, e->y, e->variant };
		s->obj[s->n++] = o;
	}
	++npila;
	return 1;
}

void ed_deshacer_descartar(void) { if (npila > 0) inst_liberar(&pila[--npila]); }

int ed_deshacer(EdDatos *d) {
	if (npila <= 0) return 0;
	Inst *s = &pila[--npila];
	if (s->w != W.w || s->h != W.h) { inst_liberar(s); return 0; }
	size_t n = (size_t)W.w * W.h;
	memcpy(W.tile, s->tile, n); memcpy(W.variant, s->variant, n);
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive) ent_quitar(i);
	for (int k = 0; k < s->n; ++k) {
		const ObjInst *o = &s->obj[k];
		int i = o->dueno < 0 ? ent_poner((EntType)o->tipo, o->x, o->y) : ent_poner_dueno((EntType)o->tipo, o->dueno, o->x, o->y, 0);
		if (i >= 0) W.ents[i].variant = o->variant;
	}
	*d = s->d;
	inst_liberar(s);
	return 1;
}

/* ---------- inicios y nombre ---------- */

int ed_quitar_inicio(EdDatos *d, int p) {
	if (p < 0 || p >= d->nini) return 0;
	for (int i = 0; i < W.nents; ++i) {
		Entity *e = &W.ents[i];
		if (!e->alive || e->owner < 0) continue;
		if (e->owner == p) ent_quitar(i);
		else if (e->owner > p) --e->owner;
	}
	for (int q = p; q < MAX_PLAYERS - 1; ++q) { d->esc.jug[q] = d->esc.jug[q + 1]; W.pl[q].civ = W.pl[q + 1].civ; }
	{ MapaEsc v; mapa_esc_defecto(&v); d->esc.jug[MAX_PLAYERS - 1] = v.jug[0]; W.pl[MAX_PLAYERS - 1].civ = 0; }
	memmove(d->ini[p], d->ini[p + 1], sizeof d->ini[0] * (size_t)(d->nini - p - 1));
	--d->nini;
	return 1;
}

void ed_nombre_texto(char *nombre, size_t n, const char *texto) {
	for (const char *c = texto; *c; ++c) {
		size_t l = strlen(nombre);
		unsigned char u = (unsigned char)*c;
		if (l + 1 >= n || u < 32 || u >= 127) continue;
		nombre[l] = (char)u; nombre[l + 1] = 0;
	}
}

void ed_nombre_borrar(char *nombre) { size_t l = strlen(nombre); if (l) nombre[l - 1] = 0; }
