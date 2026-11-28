/* SPDX-License-Identifier: GPL-3.0-or-later */
/* AoEN en el PC (D443): daño en área de la catapulta y recarga de la fe del sacerdote, con un mundo sintético pequeño.
 * Imprime «FALLO ...» por cada comprobación que no se cumple y «aoen_area OK» si todo va bien. */
#include "../userland/juegos/aoen/game.h"
#include "../userland/juegos/aoen/hilos.h"

static int fallos;
#define COMPROBAR(c, ...) do { if (!(c)) { ++fallos; printf("FALLO: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

static void mundo(int amigo) {
	Setup s;
	memset(&s, 0, sizeof s);
	s.fuego_amigo = amigo;   /* D447: la opción de la partida */
	s.width = s.height = 64; s.seed = 5; s.players = 2; s.map_kind = 3; s.popcap = 75; s.villagers = 4;
	s.start_res[RES_WOOD] = 200; s.start_res[RES_FOOD] = 200;
	for (int i = 0; i < MAX_PLAYERS; ++i) { s.civ[i] = i % NUM_CIVS; s.team[i] = i + 1; }
	world_new(&s);
	for (int p = 0; p < 2; ++p) { W.pl[p].ai = 0; W.pl[p].age = AGE_IRON; }
}

/* despeja un claro de hierba de 40x20 alrededor de (x, y) */
static void claro(float x, float y) {
	for (int i = 0; i < W.nents; ++i) { Entity *r = &W.ents[i]; if (r->alive && is_resource(r->type) && fabsf(r->bx - x) < 24 && fabsf(r->by - y) < 14) r->alive = 0; }
	for (int j = (int)y - 12; j <= (int)y + 12; ++j) for (int i = (int)x - 22; i <= (int)x + 22; ++i)
		if (i > 0 && j > 0 && i < W.w - 1 && j < W.h - 1) { W.tile[j * W.w + i] = TILE_GRASS; W.block[j * W.w + i] = 0; }
}

static int pasivo(EntType t, int dueno, float x, float y) {
	int i = dev_place(t, dueno, x, y);
	if (i >= 0) W.ents[i].stance = STANCE_PASSIVE;
	return i;
}

static void area(int amigo) {
	mundo(amigo);
	COMPROBAR(fuego_amigo == amigo && W.setup.fuego_amigo == amigo, "la opción de la partida no llegó al motor");
	float cx = 0, cy = 0;
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_TOWN_CENTER && W.ents[i].owner == 0) { cx = W.ents[i].x; cy = W.ents[i].y; }
	claro(cx + 12, cy + 12);
	float x = cx + 4, y = cy + 12;
	int cat = dev_place(E_CATAPULT, 0, x, y);
	int a = pasivo(E_CLUBMAN, 1, x + 7.0f, y);           /* el objetivo */
	int b = pasivo(E_CLUBMAN, 1, x + 7.0f, y + 0.8f);    /* dentro del radio (1,3) */
	int c = pasivo(E_CLUBMAN, 1, x + 7.0f, y + 3.5f);    /* fuera del radio */
	int f = pasivo(E_CLUBMAN, 0, x + 7.0f, y - 0.8f);    /* propio, dentro del radio */
	COMPROBAR(cat >= 0 && a >= 0 && b >= 0 && c >= 0 && f >= 0, "no se pudieron colocar las unidades");
	float hp_b = W.ents[b].hp, hp_c = W.ents[c].hp, hp_f = W.ents[f].hp;
	cmd_target(ent_ref(cat), ent_ref(a));
	int disparos = 0;
	for (float t = 0; t < 30 && W.ents[a].hp >= W.ents[a].maxhp; t += 1.0f / 30) { world_update(1.0f / 30); disparos += W.nshots > 0; }
	COMPROBAR(W.ents[a].hp < W.ents[a].maxhp, "la catapulta no alcanzó al objetivo");
	COMPROBAR(W.ents[b].hp < hp_b, "amigo=%d: el enemigo dentro del radio no recibió daño en área", amigo);
	COMPROBAR(W.ents[c].hp == hp_c, "amigo=%d: el enemigo fuera del radio recibió daño (%.1f de %.1f)", amigo, W.ents[c].hp, hp_c);
	if (amigo) COMPROBAR(W.ents[f].hp < hp_f, "con fuego amigo el propio dentro del radio no recibió daño");
	else COMPROBAR(W.ents[f].hp == hp_f, "sin fuego amigo el propio recibió daño");
	COMPROBAR(disparos > 0, "no hubo piedra en vuelo");
	/* el proyectil es de tipo piedra y deja un impacto */
	for (float t = 0; t < 2 && W.nimpactos == 0; t += 1.0f / 30) world_update(1.0f / 30);
	COMPROBAR(W.nimpactos > 0, "la piedra no dejó impacto");
	world_free();
}

static void sacerdote(void) {
	fuego_amigo = 0;
	mundo(0);
	float cx = 0, cy = 0;
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_TOWN_CENTER && W.ents[i].owner == 0) { cx = W.ents[i].x; cy = W.ents[i].y; }
	claro(cx + 12, cy + 12);
	float x = cx + 4, y = cy + 12;
	int pr = dev_place(E_PRIEST, 0, x, y);
	int e1 = pasivo(E_CLUBMAN, 1, x + 2.0f, y), e2 = pasivo(E_CLUBMAN, 1, x + 2.0f, y + 1.0f);
	COMPROBAR(pr >= 0 && e1 >= 0 && e2 >= 0, "no se pudieron colocar el sacerdote y los enemigos");
	W.pl[0].dipl[1] = W.pl[1].dipl[0] = DIPL_ENEMY;
	COMPROBAR(priest_fe(&W.ents[pr]) == 0, "el sacerdote empieza sin fe");
	float t = 0, t1 = -1, t2 = -1;
	cmd_target(ent_ref(pr), ent_ref(e1));
	for (; t < 120 && t2 < 0; t += 1.0f / 30) {
		world_update(1.0f / 30);
		if (getenv("AOEN_AREA_DEP") && ((int)(t * 30) % 150) == 0) printf("t=%.1f estado=%d timer=%.2f fe=%.2f e1.dueno=%d alive=%d dist=%.2f\n", t, W.ents[pr].state, W.ents[pr].timer, W.ents[pr].gacc, W.ents[e1].owner, W.ents[e1].alive, hypotf(W.ents[pr].x - W.ents[e1].x, W.ents[pr].y - W.ents[e1].y));
		/* una conversión fallida deja al sacerdote ocioso: se le vuelve a ordenar */
		if (W.ents[pr].state == ST_IDLE) cmd_target(ent_ref(pr), ent_ref(t1 < 0 ? e1 : e2));
		if (t1 < 0 && W.ents[e1].owner == 0) {
			t1 = t;
			COMPROBAR(priest_fe(&W.ents[pr]) > 9.0f && priest_fe(&W.ents[pr]) <= 10.0f, "tras convertir faltan %.2f s de fe (esperaba ~10)", priest_fe(&W.ents[pr]));
			cmd_target(ent_ref(pr), ent_ref(e2));
		}
		if (t1 >= 0 && t2 < 0 && W.ents[e2].owner == 0) t2 = t;
		/* mientras se recarga no puede haber convertido a la segunda */
		if (t1 >= 0 && t < t1 + 9.5f) COMPROBAR(W.ents[e2].owner == 1, "convirtió otra unidad con la fe sin recargar (t=%.1f, primera a %.1f)", t, t1);
		if (t1 >= 0 && t < t1 + 9.5f && W.ents[e2].owner != 1) break;
	}
	COMPROBAR(t1 >= 0, "no convirtió la primera unidad");
	COMPROBAR(t2 >= t1 + 9.5f, "la segunda conversión llegó antes de la recarga (primera %.1f, segunda %.1f)", t1, t2);
	COMPROBAR(t2 >= 0, "no volvió a convertir tras la recarga");
	printf("sacerdote: primera conversión a %.1f s, segunda a %.1f s\n", t1, t2);
	world_free();
}

/* D447: la opción se guarda con la partida; las de formatos anteriores (8 jugadores) se rechazan (D530) */
typedef struct { char magic[8]; int version; long long stamp; int sizeof_setup, sizeof_player, sizeof_entity; int w, h, nents, capents; float time; int over, human; unsigned rng; } CabGuardado;   /* copia de SaveHeader */

static void guardado(void) {
	const char *ruta = "/tmp/aoen_area_d447.sav", *vieja = "/tmp/aoen_area_d447_v8.sav";
	mundo(1);
	COMPROBAR(world_save(ruta, 7), "no se pudo guardar la partida con fuego amigo");
	world_free();
	COMPROBAR(world_load(ruta) && W.setup.fuego_amigo == 1 && fuego_amigo == 1, "la partida guardada con fuego amigo no lo conserva");
	world_free();
	mundo(0);
	COMPROBAR(world_save(ruta, 8), "no se pudo guardar la partida sin fuego amigo");
	world_free();
	fuego_amigo = 1;
	COMPROBAR(world_load(ruta) && W.setup.fuego_amigo == 0 && fuego_amigo == 0, "la partida guardada sin fuego amigo lo trae activado");
	world_free();
	/* una partida de un formato anterior (8): misma cabecera con otra versión; se rechaza y la partida en marcha se conserva */
	FILE *f = fopen(ruta, "rb");
	COMPROBAR(f != NULL, "no se pudo reabrir el guardado");
	if (f) {
		fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
		unsigned char *b = malloc(n);
		COMPROBAR(fread(b, 1, n, f) == (size_t)n, "lectura del guardado");
		fclose(f);
		CabGuardado *c = (CabGuardado *)b;
		COMPROBAR(c->version == 9 && c->sizeof_setup == (int)sizeof(Setup), "el guardado nuevo debería ser del formato 9");
		for (int v = 5; v <= 8; ++v) {
			c->version = v;
			FILE *o = fopen(vieja, "wb");
			fwrite(b, 1, n, o); fclose(o);
			SaveInfo si;
			COMPROBAR(!save_info(vieja, &si), "save_info no rechaza una partida de formato anterior");
			COMPROBAR(!world_load(vieja), "world_load no rechaza una partida de formato anterior");
		}
		free(b);
		remove(vieja);
	}
	remove(ruta);
}

/* D447: el carro mercante lleva carga y banda dorada dibujadas con primitivas de relleno (las mismas por CPU y GPU) */
static int pixeles_distintos(int shade, int sc, int *oro) {
	enum { LW = 128, LH = 96 };
	static u32 px[LW * LH];
	for (int i = 0; i < LW * LH; ++i) px[i] = 0xff202020u;
	fb.px = px; fb.pitch = LW; gfx_set_size(LW, LH); gfx_clip_reset();
	gfx_us = 1;
	carro_mercante_carga(64, 70, sc, shade);
	int n = 0, ymin = LH, ymax = -1; *oro = 0;
	for (int y = 0; y < LH; ++y) for (int x = 0; x < LW; ++x) if (px[y * LW + x] != 0xff202020u) {
		++n; if (y < ymin) ymin = y; if (y > ymax) ymax = y;
		if (((px[y * LW + x] >> 16) & 255) > 220 && ((px[y * LW + x] >> 8) & 255) > 180 && (px[y * LW + x] & 255) < 100) ++*oro;
	}
	COMPROBAR(ymax < 70 + 2 && ymin > 70 - 40, "la carga se sale de la zona del carro (filas %d..%d)", ymin, ymax);
	return n;
}

static void carro(void) {
	int oro1, oro2, oro3;
	int a = pixeles_distintos(256, 256, &oro1), b = pixeles_distintos(256, 128, &oro2), c = pixeles_distintos(100, 256, &oro3);
	COMPROBAR(a > 300, "la carga del carro mercante dibuja pocos píxeles (%d)", a);
	COMPROBAR(oro1 > 20, "no se ve la banda dorada (%d píxeles de oro)", oro1);
	COMPROBAR(b > 40 && b < a, "a media escala la carga debería ser menor pero existir (%d frente a %d)", b, a);
	COMPROBAR(c > 300 && oro3 == 0, "a la sombra el oro no debería brillar como a plena luz (%d)", oro3);
	printf("carro mercante: %d píxeles a escala 1 (%d de oro), %d a media escala\n", a, oro1, b);
}

/* D530/D494/D495: los 12 colores de jugador no se confunden (distancia CIELAB) y las rampas de los 4 nuevos caben en la paleta, sin pisarse */
extern const int col_base[8][3], col_extra[4][3];
static void lab_de(const int *c, float f, float *o) {
	float v[3];
	for (int k = 0; k < 3; ++k) { float u = c[k] * f / 255.0f; v[k] = u <= 0.04045f ? u / 12.92f : powf((u + 0.055f) / 1.055f, 2.4f); }
	float X = (0.4124f * v[0] + 0.3576f * v[1] + 0.1805f * v[2]) / 0.95047f, Y = 0.2126f * v[0] + 0.7152f * v[1] + 0.0722f * v[2], Z = (0.0193f * v[0] + 0.1192f * v[1] + 0.9505f * v[2]) / 1.089f;
	float t[3] = { X, Y, Z };
	for (int k = 0; k < 3; ++k) t[k] = t[k] > 0.008856f ? cbrtf(t[k]) : 7.787f * t[k] + 16.0f / 116.0f;
	o[0] = 116.0f * t[1] - 16.0f; o[1] = 500.0f * (t[0] - t[1]); o[2] = 200.0f * (t[1] - t[2]);
}
static void colores(void) {
	int c[MAX_PLAYERS][3];
	for (int i = 0; i < 8; ++i) memcpy(c[i], col_base[i], sizeof c[i]);
	for (int i = 0; i < 4; ++i) memcpy(c[8 + i], col_extra[i], sizeof c[0]);
	float peor_pleno = 1e9f, peor_medio = 1e9f;
	for (int i = 0; i < MAX_PLAYERS; ++i) for (int j = i + 1; j < MAX_PLAYERS; ++j)
		for (int m = 0; m < 2; ++m) {
			float a[3], b[3], f = m ? 0.6f : 1.0f;
			lab_de(c[i], f, a); lab_de(c[j], f, b);
			float d = sqrtf((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
			if (m) peor_medio = fminf(peor_medio, d); else peor_pleno = fminf(peor_pleno, d);
		}
	COMPROBAR(peor_pleno >= 30.0f && peor_medio >= 20.0f, "dos colores de jugador se parecen demasiado (peor par: %.1f a pleno brillo, %.1f a tono medio)", peor_pleno, peor_medio);
	for (int i = 0; i < MAX_PLAYERS; ++i) {
		int o = poff_color(i);
		COMPROBAR(o >= 16 && o + 16 <= PAL_N, "el color %d desborda la paleta (desplazamiento %d)", i, o);
		for (int j = i + 1; j < MAX_PLAYERS; ++j) COMPROBAR(poff_color(j) >= o + 16 || poff_color(j) + 16 <= o, "las rampas de los colores %d y %d se pisan", i, j);
	}
	printf("colores de jugador: peor par %.1f (pleno) y %.1f (tono medio) de distancia CIELAB\n", peor_pleno, peor_medio);
}

/* D494/D495: el arte libre del Castillo, la Torre de bombardeo y el Galeón (y, por el mismo camino, los sprites de AoE II, cuyo color de jugador pasa a la
 * rampa de AoEN al cargarlos) se ve de un color distinto para cada uno de los 12 jugadores */
void rampas_extra(void);
static void arte_colores(void) {
	fb.pal[0] = 0xff000000u;
	for (int i = 1; i < 16; ++i) fb.pal[i] = 0xff000000u | (u32)((40 + i * 12) * 0x010101);
	for (int i = 16; i < 256; ++i) fb.pal[i] = 0xff000000u | (u32)((i * 7 & 255) << 16 | (i * 13 & 255) << 8 | (i * 29 & 255));
	for (int j = 0; j < 8; ++j) for (int i = 0; i < 16; ++i) {   /* las 8 rampas de los datos originales: la del color j escalada con el brillo i */
		int l = 30 + i * 14;
		fb.pal[16 * (j + 1) + i] = 0xff000000u | (u32)(col_base[j][0] * l / 255 << 16 | col_base[j][1] * l / 255 << 8 | col_base[j][2] * l / 255);
	}
	rampas_extra();
	arte_iniciar();
	Slp *sl[3] = { arte_castillo(), arte_bombarda(), arte_galeon() };
	static const char *nom[3] = { "castillo", "bombarda", "galeon" };
	for (int k = 0; k < 3; ++k) {
		COMPROBAR(sl[k] && sl[k]->nframes > 0, "falta el arte del %s", nom[k]);
		if (!sl[k] || sl[k]->nframes <= 0) continue;
		float med[MAX_PLAYERS][3] = { { 0 } };
		int n = 0;
		for (int f = 0; f < sl[k]->nframes; ++f) {
			Sprite *sp = slp_frame(sl[k], f);
			if (!sp) continue;
			for (int i = 0; i < sp->w * sp->h; ++i) {
				if (!sp->pc[i]) continue;
				++n;
				for (int j = 0; j < MAX_PLAYERS; ++j) {
					u32 c = fb.pal[sp->px[i] + poff_color(j)];
					med[j][0] += (c >> 16) & 255; med[j][1] += (c >> 8) & 255; med[j][2] += c & 255;
				}
			}
		}
		COMPROBAR(n > 20, "el %s no tiene píxeles del color del jugador (%d)", nom[k], n);
		if (n <= 0) continue;
		float peor = 1e9f;
		for (int i = 0; i < MAX_PLAYERS; ++i) for (int j = i + 1; j < MAX_PLAYERS; ++j) {
			int a8[3], b8[3];
			for (int q = 0; q < 3; ++q) { a8[q] = (int)(med[i][q] / n); b8[q] = (int)(med[j][q] / n); }
			float la[3], lb[3]; lab_de(a8, 1.0f, la); lab_de(b8, 1.0f, lb);
			float d = sqrtf((la[0] - lb[0]) * (la[0] - lb[0]) + (la[1] - lb[1]) * (la[1] - lb[1]) + (la[2] - lb[2]) * (la[2] - lb[2]));
			peor = fminf(peor, d);
		}
		COMPROBAR(peor >= 15.0f, "el color de jugador medio del %s se confunde entre dos jugadores (distancia %.1f)", nom[k], peor);
		printf("arte %s: %d píxeles de color de jugador; los 12 colores medios se distinguen (peor par %.1f)\n", nom[k], n, peor);
	}
}

int main(void) {
	hilos_iniciar();
	colores();
	arte_colores();
	area(0);
	area(1);
	sacerdote();
	guardado();
	carro();
	printf(fallos ? "aoen_area FALLA (%d)\n" : "aoen_area OK\n", fallos);
	return fallos ? 1 : 0;
}
