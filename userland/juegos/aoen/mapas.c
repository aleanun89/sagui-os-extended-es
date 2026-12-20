/* SPDX-License-Identifier: GPL-3.0-or-later */
/* AoEN, copyright de su autor (el mantenedor de SaguiOS-Extended); GPL v3 o posterior. Port a SaguiOS: D382. */
/* Mapas del editor (D644): un fichero binario «AOENMAP1» con la cabecera (tamaño, inicios de los jugadores, nombre), el terreno
 * y su variante por casilla, y los objetos sin dueño (recursos y animales) con su posición. La versión 2 (escenarios) añade tras
 * la cabecera los datos por jugador (civilización, edad y recursos) y al final las unidades y edificios con dueño; la versión 1
 * se sigue leyendo. Orden en el fichero: MapaCab, [MapaEsc], terreno, variantes, MapaObj*nobj, [MapaObjD*nent]. Se guardan en 12 ranuras
 * (mapas/mapaN.aoenmap). Para jugarlos, world_new lee el que diga mapa_propio en lugar de generar el terreno. */
#include "game.h"
#include "config.h"

#define MAPA_MAGIC "AOENMAP1"
#define MAPA_VERSION 2

typedef struct { int tipo; float x, y; } MapaObj;

void mapa_ruta(int ranura, char *out, size_t n) {
	char d[1100];
	cfg_mapas_dir(d, sizeof d);
	snprintf(out, n, "%smapa%d.aoenmap", d, ranura);
}

static int objeto_de_mapa(EntType t) { return (is_resource(t) && t != E_CARCASS) || t == E_HORSE || t == E_ELEPHANT; }
static int objeto_de_dueno(EntType t) { return is_building(t) || (is_unit(t) && t != E_HORSE && t != E_ELEPHANT); }
/* cuánto ocupa lo que va antes del terreno */
static long antes_del_terreno(const MapaCab *c) { return (long)sizeof(MapaCab) + (c->version >= 2 ? (long)sizeof(MapaEsc) : 0); }

void mapa_esc_defecto(MapaEsc *e) {
	memset(e, 0, sizeof *e);
	for (int p = 0; p < MAX_PLAYERS; ++p) { e->jug[p].civ = -1; for (int k = 0; k < RES_COUNT; ++k) e->jug[p].res[k] = -1; }
}

int mapa_cabecera(const char *ruta, MapaCab *c) {
	FILE *f = fopen(ruta, "rb");
	if (!f) return 0;
	int ok = fread(c, 1, sizeof *c, f) == sizeof *c;
	fclose(f);
	if (!ok || memcmp(c->magic, MAPA_MAGIC, 8) || (c->version != 1 && c->version != 2)) return 0;
	if (c->w < 48 || c->w > 512 || c->h < 48 || c->h > 512 || c->ninicios < 0 || c->ninicios > MAX_PLAYERS) return 0;
	if (c->nobj < 0 || c->nobj > c->w * c->h + 4096) return 0;
	c->nombre[sizeof c->nombre - 1] = 0;
	return 1;
}

int mapa_guardar(const char *ruta, const char *nombre, const int ini[][2], int nini, const MapaEsc *esc0) {
	if (!W.w || !W.tile) return 0;
	MapaCab c;
	memset(&c, 0, sizeof c);
	memcpy(c.magic, MAPA_MAGIC, 8);
	c.version = MAPA_VERSION; c.w = W.w; c.h = W.h;
	c.ninicios = CLAMP(nini, 0, MAX_PLAYERS);
	for (int p = 0; p < c.ninicios; ++p) { c.ini[p][0] = ini[p][0]; c.ini[p][1] = ini[p][1]; }
	MapaEsc esc;
	if (esc0) esc = *esc0; else mapa_esc_defecto(&esc);
	esc.nent = 0;
	for (int i = 0; i < W.nents; ++i) {
		const Entity *e = &W.ents[i];
		if (!e->alive) continue;
		if (e->owner < 0 && objeto_de_mapa(e->type)) ++c.nobj;
		else if (e->owner >= 0 && e->owner < c.ninicios && objeto_de_dueno(e->type)) ++esc.nent;
	}
	snprintf(c.nombre, sizeof c.nombre, "%s", nombre ? nombre : "");

	char tmp[1200];
	snprintf(tmp, sizeof tmp, "%s.tmp", ruta);
	FILE *f = fopen(tmp, "wb");
	if (!f) return 0;
	size_t n = (size_t)W.w * W.h;
	int ok = fwrite(&c, 1, sizeof c, f) == sizeof c && fwrite(&esc, 1, sizeof esc, f) == sizeof esc && fwrite(W.tile, 1, n, f) == n && fwrite(W.variant, 1, n, f) == n;
	for (int i = 0; ok && i < W.nents; ++i) {
		const Entity *e = &W.ents[i];
		if (!e->alive || e->owner >= 0 || !objeto_de_mapa(e->type)) continue;
		MapaObj o = { (int)e->type, e->x, e->y };
		ok = fwrite(&o, 1, sizeof o, f) == sizeof o;
	}
	for (int i = 0; ok && i < W.nents; ++i) {
		const Entity *e = &W.ents[i];
		if (!e->alive || e->owner < 0 || e->owner >= c.ninicios || !objeto_de_dueno(e->type)) continue;
		MapaObjD o = { (int)e->type, e->owner, e->x, e->y };
		ok = fwrite(&o, 1, sizeof o, f) == sizeof o;
	}
	if (fclose(f) != 0) ok = 0;
	if (!ok) { remove(tmp); return 0; }
	remove(ruta);
	if (rename(tmp, ruta) != 0) { remove(tmp); return 0; }
	AOEN_LOG("[AOEN] mapa guardado: %s (%dx%d, %d inicios, %d objetos, %d unidades y edificios con dueño)", ruta, c.w, c.h, c.ninicios, c.nobj, esc.nent);
	return 1;
}

/* lee todo antes de tocar el mundo: un fichero dañado no deja un mapa a medias */
int mapa_rellenar(const char *ruta, const MapaCab *c) {
	if (W.w != c->w || W.h != c->h || !W.tile) return 0;
	FILE *f = fopen(ruta, "rb");
	if (!f) return 0;
	size_t n = (size_t)c->w * c->h;
	u8 *t = (u8 *)malloc(2 * n);
	MapaObj *o = (MapaObj *)malloc(sizeof(MapaObj) * (size_t)(c->nobj + 1));
	int ok = t && o && fseek(f, antes_del_terreno(c), SEEK_SET) == 0 && fread(t, 1, 2 * n, f) == 2 * n
		&& fread(o, sizeof(MapaObj), (size_t)c->nobj, f) == (size_t)c->nobj;
	fclose(f);
	if (ok) {
		for (size_t i = 0; i < n; ++i) { W.tile[i] = (u8)(t[i] & 3); W.variant[i] = (u8)(t[n + i] % 9); }
		for (int k = 0; k < c->nobj; ++k) {
			EntType tp = (EntType)o[k].tipo;
			if (o[k].tipo < 0 || o[k].tipo >= E_TYPE_COUNT || !objeto_de_mapa(tp)) continue;
			if (!(o[k].x >= 0 && o[k].y >= 0 && o[k].x < W.w && o[k].y < W.h)) continue;
			int i = ent_poner(tp, o[k].x, o[k].y);
			if (i >= 0 && tp == E_TREE) W.ents[i].variant = ((int)o[k].x * 7 + (int)o[k].y * 13) & 3;
		}
	}
	free(t); free(o);
	return ok;
}

int mapa_escenario(const char *ruta, MapaEsc *e) {
	MapaCab c;
	mapa_esc_defecto(e);
	if (!mapa_cabecera(ruta, &c)) return 0;
	if (c.version < 2) return 1;
	FILE *f = fopen(ruta, "rb");
	if (!f) return 0;
	MapaEsc x;
	int ok = fseek(f, (long)sizeof(MapaCab), SEEK_SET) == 0 && fread(&x, 1, sizeof x, f) == sizeof x;
	fclose(f);
	if (!ok) return 0;
	for (int p = 0; p < MAX_PLAYERS; ++p) {
		e->jug[p].civ = x.jug[p].civ >= 0 && x.jug[p].civ < NUM_CIVS ? x.jug[p].civ : -1;
		e->jug[p].edad = CLAMP(x.jug[p].edad, 0, AGE_COUNT - 1);
		for (int k = 0; k < RES_COUNT; ++k) e->jug[p].res[k] = x.jug[p].res[k] >= 0 ? MIN(x.jug[p].res[k], 99999) : -1;
	}
	e->nent = CLAMP(x.nent, 0, c.w * c.h);
	return 1;
}

int mapa_leer_duenos(const char *ruta, const MapaCab *c, const MapaEsc *e, MapaObjD **out) {
	*out = NULL;
	if (c->version < 2 || e->nent <= 0) return 0;
	FILE *f = fopen(ruta, "rb");
	if (!f) return 0;
	long pos = antes_del_terreno(c) + 2L * c->w * c->h + (long)sizeof(MapaObj) * c->nobj;
	MapaObjD *o = (MapaObjD *)malloc(sizeof(MapaObjD) * (size_t)e->nent);
	int ok = o && fseek(f, pos, SEEK_SET) == 0 && fread(o, sizeof *o, (size_t)e->nent, f) == (size_t)e->nent;
	fclose(f);
	if (!ok) { free(o); return 0; }
	*out = o;
	return e->nent;
}

int mapa_editar_nuevo(int lado, int fondo) {
	world_free();
	lado = CLAMP(lado, 48, 512);
	if (!world_alloc(lado, lado)) { world_free(); return 0; }
	size_t n = (size_t)lado * lado;
	u8 tk = fondo == 1 ? TILE_DESERT : fondo == 2 ? TILE_DEEP : TILE_GRASS;
	for (size_t i = 0; i < n; ++i) { W.tile[i] = tk; W.variant[i] = (u8)((i * 2654435761u) >> 28) % 9; }
	memset(W.fog, 2, n);
	W.setup.width = W.setup.height = lado;
	W.setup.explored = 1;
	W.human = 0;
	W.pl[0].active = 1;
	for (int p = 0; p < MAX_PLAYERS; ++p) W.pl[p].civ = 0;
	W.over = 0;
	W.rng = 2463534242u;   /* el azar del mundo (variantes de los árboles) no puede ser 0 */
	return 1;
}

int mapa_editar_abrir(const char *ruta, MapaCab *c, MapaEsc *esc) {
	MapaEsc e;
	if (!mapa_cabecera(ruta, c)) return 0;
	mapa_escenario(ruta, &e);
	if (!mapa_editar_nuevo(c->w, 0)) return 0;
	if (!mapa_rellenar(ruta, c)) { world_free(); return 0; }
	for (int p = 0; p < MAX_PLAYERS; ++p) W.pl[p].civ = e.jug[p].civ >= 0 ? e.jug[p].civ : 0;
	MapaObjD *d;
	int n = mapa_leer_duenos(ruta, c, &e, &d);
	for (int k = 0; k < n; ++k)
		if (d[k].tipo >= 0 && d[k].tipo < E_TYPE_COUNT && d[k].dueno >= 0 && d[k].dueno < c->ninicios && d[k].x >= 0 && d[k].y >= 0 && d[k].x < W.w && d[k].y < W.h)
			ent_poner_dueno((EntType)d[k].tipo, d[k].dueno, d[k].x, d[k].y, 0);
	free(d);
	if (esc) *esc = e;
	return 1;
}
