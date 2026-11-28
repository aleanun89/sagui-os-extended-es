/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Arnés de h494 (D494) para el anfitrión: bancos de perlas y mejoras del Muelle de AoEN, sin ventana y sin datos del juego original.
 *   aoen_perlas MODO [argumentos]
 * Modos: tasas, limite, vaciar, cambio, generador MAPA TAM JUGADORES SEMILLA, mejoras, ia SEMILLA MINUTOS, guardar.
 * Cada comprobación imprime líneas «clave=valor» que lee tests/h494_aoen_perlas.py. */
#include "../userland/juegos/aoen/game.h"
#include "../userland/juegos/aoen/ia.h"
#include "../userland/juegos/aoen/hilos.h"

static int tidx(int x, int y) { return y * W.w + x; }
static void mundo(int mapa, int tam, int np, int seed, int ia, int explorado) {
	Setup s;
	memset(&s, 0, sizeof s);
	s.width = s.height = tam; s.seed = seed; s.players = np; s.map_kind = mapa; s.popcap = 75; s.villagers = 4; s.explored = explorado;
	s.start_res[RES_WOOD] = 200; s.start_res[RES_FOOD] = 200; s.start_res[RES_GOLD] = 100;
	for (int i = 0; i < MAX_PLAYERS; ++i) { s.ai_diff[i] = 2; s.civ[i] = 1; s.team[i] = i + 1; }
	world_new(&s);
	for (int p = 0; p < np; ++p) W.pl[p].ai = ia;
}

/* una bahía de prueba: agua en x 30..79, y 20..69 (sin nada dentro), tierra en x 24..29 con un muelle terminado del jugador 0 */
static int muelle;
static void bahia(void) {
	for (int i = 0; i < W.nents; ++i) {
		Entity *r = &W.ents[i];
		if (r->alive && !(r->type == E_TOWN_CENTER) && r->bx >= 20 && r->bx <= 82 && r->by >= 16 && r->by <= 72 && (is_resource(r->type) || is_unit(r->type) || is_building(r->type))) r->alive = 0;
	}
	for (int y = 16; y <= 72; ++y) for (int x = 20; x <= 82; ++x) {
		int i = tidx(x, y);
		W.tile[i] = x >= 30 && x < 80 && y >= 20 && y < 70 ? TILE_WATER : TILE_GRASS;
		W.block[i] = 0;
	}
	memset(W.fog, 2, (size_t)W.w * W.h);
	for (int p = 0; p < MAX_PLAYERS; ++p) W.pl[p].ai = 0;
	W.pl[0].age = AGE_IRON;
	muelle = dev_place(E_DOCK, 0, 28.0f, 45.0f);
}
static int banco(float x, float y) { int i = dev_place(E_PEARL, -1, x, y); return i; }
static int barco(float x, float y) { return dev_place(E_FISHBOAT, 0, x, y); }
static void avanzar(float s) { float t = W.time + s; while (W.time < t) world_update(1.0f / 30); }
static int activos(int bk) {
	int n = 0;
	for (int i = 0; i < W.nents; ++i) { Entity *b = &W.ents[i]; if (b->alive && b->type == E_FISHBOAT && b->state == ST_GATHER && b->acting && b->target.idx == bk) ++n; }
	return n;
}

/* recogida medida: unidades que baja el banco por segundo mientras el barco recoge (sin viajes) */
static float medir(int b, int bk, float seg) {
	float quito = 0, t_act = 0, a0 = W.ents[bk].amount;
	(void)a0;
	float t_fin = W.time + seg;
	while (W.time < t_fin) {
		float antes = W.ents[bk].amount;
		int acting;
		world_update(1.0f / 30);
		acting = W.ents[b].acting;
		if (acting) { quito += antes - W.ents[bk].amount; t_act += 1.0f / 30; }
	}
	return t_act > 0 ? quito / t_act : 0;
}

static void tasas(void) {
	mundo(MAP_ISLANDS, 100, 2, 1, 0, 1);
	bahia();
	W.pl[0].civ = 1;   /* sin bonificaciones de recolección */
	/* tasas por fórmula */
	int b = barco(40.5f, 45.5f);
	static const unsigned conj[3] = { 0, 1u << T_FISH_NETS, (1u << T_FISH_NETS) | (1u << T_FISH_HULLS) };
	for (int c = 0; c < 3; ++c) {
		W.pl[0].techs = conj[c];
		W.ents[b].carry_kind = RES_FOOD;
		float pez = tasa_recoleccion(&W.ents[b], E_FISH), perla = tasa_recoleccion(&W.ents[b], E_PEARL);
		printf("formula conjunto=%d pez=%.4f perla=%.4f ratio=%.4f mult_rec=%.3f mult_vel=%.3f\n", c, pez, perla, perla / pez, pesca_mult_recogida(0), pesca_mult_velocidad(0));
	}
	W.pl[0].techs = 0;
	printf("banco_oro=%d\n", (int)W.ents[banco(60.5f, 45.5f)].amount);
	/* medidas en la simulación: cada conjunto con el barco puesto junto a un banco de peces y uno de perlas (con mucha cantidad) */
	for (int c = 0; c < 3; ++c) {
		for (int kind = 0; kind < 2; ++kind) {
			mundo(MAP_ISLANDS, 100, 2, 1, 0, 1);
			bahia();
			W.pl[0].civ = 1; W.pl[0].techs = conj[c];
			int bk = kind ? banco(46.5f, 45.5f) : dev_place(E_FISH, -1, 46.5f, 45.5f);
			W.ents[bk].amount = 1e6f;
			int bt = barco(44.5f, 45.5f);
			cmd_target(ent_ref(bt), ent_ref(bk));
			printf("medida conjunto=%d recurso=%s tasa=%.4f\n", c, kind ? "perla" : "pez", medir(bt, bk, 240.0f));
		}
	}
	/* velocidad: distancia recorrida en 5 s por el agua con cada conjunto */
	for (int c = 0; c < 3; ++c) {
		mundo(MAP_ISLANDS, 100, 2, 1, 0, 1);
		bahia();
		W.pl[0].techs = conj[c];
		int bt = barco(34.5f, 30.5f);
		cmd_move(ent_ref(bt), 78.0f, 30.5f);
		avanzar(2.0f);
		float x0 = W.ents[bt].x;
		avanzar(6.0f);
		printf("velocidad conjunto=%d distancia=%.4f\n", c, W.ents[bt].x - x0);
	}
}

static void limite(void) {
	for (int caso = 0; caso < 4; ++caso) {
		/* caso 0: 7 barcos y 1 banco; 1: 7 barcos y 2 bancos; 2: 9 barcos y 2 bancos; 3: 5 barcos y 1 banco (el quinto, sin otro banco, espera) */
		mundo(MAP_ISLANDS, 100, 2, 1, 0, 1);
		bahia();
		int nb = caso == 0 ? 7 : caso == 1 ? 7 : caso == 2 ? 9 : 5, nbk = caso == 0 || caso == 3 ? 1 : 2;
		int bk[2] = { banco(50.5f, 45.5f), nbk > 1 ? banco(50.5f, 52.5f) : -1 };
		int maxim[2] = { 0, 0 }, ancho = 0, esperan10 = -1;
		float lejos = 0;
		int ids[16];
		for (int k = 0; k < nb; ++k) ids[k] = barco(40.5f + (k % 3) * 1.2f, 42.5f + (k / 3) * 1.4f);
		for (int k = 0; k < nb; ++k) cmd_target(ent_ref(ids[k]), ent_ref(bk[0]));
		for (int t = 0; t < 90 * 30; ++t) {
			world_update(1.0f / 30);
			for (int j = 0; j < nbk; ++j) { int a = activos(bk[j]); if (a > maxim[j]) maxim[j] = a; }
			if (t == 10 * 30) {
				esperan10 = 0;
				for (int k = 0; k < nb; ++k) {
					Entity *b = &W.ents[ids[k]];
					if (b->state != ST_GATHER || b->acting) continue;
					Entity *tg = &W.ents[b->target.idx];
					float d = sqrtf((b->x - tg->x) * (b->x - tg->x) + (b->y - tg->y) * (b->y - tg->y));
					++esperan10; if (d > lejos) lejos = d;
				}
			}
			if (t % 30 == 0) {
				int sobran = 0;
				for (int k = 0; k < nb; ++k) if (W.ents[ids[k]].state == ST_GATHER && !W.ents[ids[k]].acting) ++sobran;
				if (sobran > ancho) ancho = sobran;
			}
		}
		int a0 = activos(bk[0]), a1 = nbk > 1 ? activos(bk[1]) : 0, esperan = 0;
		for (int k = 0; k < nb; ++k) if (W.ents[ids[k]].state == ST_GATHER && !W.ents[ids[k]].acting) ++esperan;
		printf("limite caso=%d barcos=%d bancos=%d max0=%d max1=%d final0=%d final1=%d esperan=%d esperan10=%d max_esperan=%d espera_lejos=%.2f\n", caso, nb, nbk, maxim[0], maxim[1], a0, a1, esperan, esperan10, ancho, lejos);
	}
}

static void vaciar(void) {
	mundo(MAP_ISLANDS, 100, 2, 1, 0, 1);
	bahia();
	W.pl[0].civ = 1;
	int bk = banco(44.5f, 45.5f), bt = barco(41.5f, 45.5f);
	W.ents[bk].amount = 30;
	int oro0 = W.pl[0].res[RES_GOLD];
	cmd_target(ent_ref(bt), ent_ref(bk));
	avanzar(120.0f);
	Entity *b = &W.ents[bt];
	printf("vaciar banco_vivo=%d oro_ganado=%d oro_llevado=%d recogido_k=%d estado=%d\n", W.ents[bk].alive, W.pl[0].res[RES_GOLD] - oro0, b->carry, W.pl[0].gathered_k[RES_GOLD], b->state);
	/* conservación: lo que baja el banco es lo entregado más lo que lleva el barco */
	mundo(MAP_ISLANDS, 100, 2, 1, 0, 1);
	bahia();
	bk = banco(46.5f, 45.5f); bt = barco(43.5f, 45.5f);
	oro0 = W.pl[0].res[RES_GOLD];
	cmd_target(ent_ref(bt), ent_ref(bk));
	avanzar(200.0f);
	b = &W.ents[bt];
	printf("conserva banco=%d entregado=%d lleva=%d comida=%d kind=%d\n", (int)(PERLA_ORO - W.ents[bk].amount), W.pl[0].res[RES_GOLD] - oro0, b->carry, W.pl[0].gathered_k[RES_FOOD], b->carry_kind);
}

static void cambio(void) {
	mundo(MAP_ISLANDS, 100, 2, 1, 0, 1);
	bahia();
	int pez = dev_place(E_FISH, -1, 46.5f, 45.5f), perla = banco(46.5f, 50.5f), bt = barco(42.5f, 45.5f);
	W.ents[bt].carry_kind = RES_FOOD; W.ents[bt].carry = 7;
	cmd_target(ent_ref(bt), ent_ref(perla));
	printf("cambio de_comida_a_oro carga=%d clase=%d\n", W.ents[bt].carry, W.ents[bt].carry_kind);
	W.ents[bt].carry = 4;
	cmd_target(ent_ref(bt), ent_ref(pez));
	printf("cambio de_oro_a_comida carga=%d clase=%d\n", W.ents[bt].carry, W.ents[bt].carry_kind);
	W.ents[bt].carry = 4;
	cmd_target(ent_ref(bt), ent_ref(pez));
	printf("cambio mismo_recurso carga=%d\n", W.ents[bt].carry);
	/* un aldeano no recoge perlas */
	int al = dev_place(E_VILLAGER, 0, 28.5f, 40.5f);
	cmd_target(ent_ref(al), ent_ref(perla));
	printf("cambio aldeano_estado=%d\n", W.ents[al].state);
	/* el muelle acepta el oro de un barco de pesca, no el de un aldeano */
	printf("cambio muelle_acepta_oro_barco=%d\n", W.ents[muelle].alive);
}

static float dist_tierra(int x, int y) {
	float m = 99;
	for (int dy = -8; dy <= 8; ++dy) for (int dx = -8; dx <= 8; ++dx) {
		int xx = x + dx, yy = y + dy;
		if (xx < 0 || yy < 0 || xx >= W.w || yy >= W.h) continue;
		if (W.tile[tidx(xx, yy)] < TILE_WATER) { float d = sqrtf((float)(dx * dx + dy * dy)); if (d < m) m = d; }
	}
	return m;
}

static void generador(int mapa, int tam, int np, int seed) {
	mundo(mapa, tam, np, seed, 0, 0);
	int sx[MAX_PLAYERS], sy[MAX_PLAYERS];
	for (int p = 0; p < np; ++p) for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_TOWN_CENTER && W.ents[i].owner == p) { sx[p] = (int)W.ents[i].x; sy[p] = (int)W.ents[i].y; }
	int n = 0, peces = 0, porjug[MAX_PLAYERS] = { 0 };
	float fish_costa = 99, perla_costa = 99;
	for (int i = 0; i < W.nents; ++i) {
		Entity *e = &W.ents[i];
		if (!e->alive) continue;
		if (e->type == E_FISH) { ++peces; float d = dist_tierra(e->bx, e->by); if (d < fish_costa) fish_costa = d; }
		if (e->type != E_PEARL) continue;
		int mejor = 0; float md = 1e9f;
		for (int p = 0; p < np; ++p) { float d = sqrtf((float)((e->bx - sx[p]) * (e->bx - sx[p]) + (e->by - sy[p]) * (e->by - sy[p]))); if (d < md) { md = d; mejor = p; } }
		float dt = dist_tierra(e->bx, e->by);
		if (dt < perla_costa) perla_costa = dt;
		mejor = e->variant - 1;   /* para quién lo puso el generador */
		printf("banco mapa=%d tam=%d jug=%d semilla=%d x=%d y=%d dueno=%d dist_inicio=%.1f dist_tierra=%.1f oro=%d agua=%d\n", mapa, tam, np, seed, e->bx, e->by, mejor, md, dt, (int)e->amount, W.tile[tidx(e->bx, e->by)] >= TILE_WATER);
		++porjug[mejor]; ++n;
	}
	printf("resumen mapa=%d tam=%d jug=%d semilla=%d bancos=%d peces=%d min_costa_peces=%.1f min_costa_perlas=%.1f", mapa, tam, np, seed, n, peces, fish_costa, perla_costa);
	for (int p = 0; p < np; ++p) printf(" j%d=%d", p, porjug[p]);
	printf("\n");
}

static void mejoras(void) {
	mundo(MAP_ISLANDS, 100, 2, 1, 0, 1);
	bahia();
	Player *pl = &W.pl[0];
	pl->age = AGE_TOOL;
	for (int k = 0; k < RES_COUNT; ++k) pl->res[k] = 2000;
	Ref d = ent_ref(muelle);
	printf("mejoras edad_herramientas_redes=%d\n", cmd_research(0, d, T_FISH_NETS));
	pl->age = AGE_BRONZE;
	printf("mejoras bronce_cascos=%d\n", cmd_research(0, d, T_FISH_HULLS));
	int m0 = pl->res[RES_WOOD], c0 = pl->res[RES_FOOD], o0 = pl->res[RES_GOLD], p0 = pl->res[RES_STONE];
	printf("mejoras bronce_redes=%d\n", cmd_research(0, d, T_FISH_NETS));
	printf("mejoras coste_redes madera=%d comida=%d oro=%d piedra=%d tiempo=%.0f edad=%d\n", m0 - pl->res[RES_WOOD], c0 - pl->res[RES_FOOD], o0 - pl->res[RES_GOLD], p0 - pl->res[RES_STONE], tech_def[T_FISH_NETS].time, tech_def[T_FISH_NETS].age);
	float t0 = W.time;
	while (!has_tech(0, T_FISH_NETS) && W.time < 200) world_update(1.0f / 30);
	printf("mejoras redes_tarda=%.1f mult_rec=%.2f mult_vel=%.2f\n", W.time - t0, pesca_mult_recogida(0), pesca_mult_velocidad(0));
	printf("mejoras bronce_cascos_con_redes=%d\n", cmd_research(0, d, T_FISH_HULLS));
	pl->age = AGE_IRON;
	m0 = pl->res[RES_WOOD]; c0 = pl->res[RES_FOOD]; o0 = pl->res[RES_GOLD]; p0 = pl->res[RES_STONE];
	printf("mejoras hierro_cascos=%d\n", cmd_research(0, d, T_FISH_HULLS));
	printf("mejoras coste_cascos madera=%d comida=%d oro=%d piedra=%d tiempo=%.0f edad=%d requisito=%d\n", m0 - pl->res[RES_WOOD], c0 - pl->res[RES_FOOD], o0 - pl->res[RES_GOLD], p0 - pl->res[RES_STONE], tech_def[T_FISH_HULLS].time, tech_def[T_FISH_HULLS].age, tech_def[T_FISH_HULLS].prereq);
	t0 = W.time;
	while (!has_tech(0, T_FISH_HULLS) && W.time < 400) world_update(1.0f / 30);
	printf("mejoras cascos_tarda=%.1f mult_rec=%.2f mult_vel=%.2f\n", W.time - t0, pesca_mult_recogida(0), pesca_mult_velocidad(0));
	printf("mejoras otra_vez=%d\n", cmd_research(0, d, T_FISH_HULLS));
	/* sin requisito (la prueba salta las redes) */
	mundo(MAP_ISLANDS, 100, 2, 1, 0, 1);
	bahia();
	W.pl[0].age = AGE_IRON;
	for (int k = 0; k < RES_COUNT; ++k) W.pl[0].res[k] = 2000;
	printf("mejoras hierro_cascos_sin_redes=%d\n", cmd_research(0, ent_ref(muelle), T_FISH_HULLS));
	/* solo en el muelle */
	int alm = dev_place(E_STORAGE, 0, 24.0f, 30.0f);
	printf("mejoras redes_en_almacen=%d\n", alm >= 0 ? cmd_research(0, ent_ref(alm), T_FISH_NETS) : -1);
}

static void ia(int seed, float minutos, int np) {
	mundo(MAP_ISLANDS, np > 8 ? 160 : 120, np, seed, 1, 1);   /* D530: hasta 12 jugadores */
	for (int p = 0; p < np; ++p) { W.pl[p].diff = 2; }
	hilos_iniciar();
	float inicial = 0; int bancos = 0;
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_PEARL) { inicial += W.ents[i].amount; ++bancos; }
	int max_gold_boats[MAX_PLAYERS] = { 0 }, max_barcos[MAX_PLAYERS] = { 0 }, sobre = 0, en_banco_max = 0;
	float t_primera_mejora[MAX_PLAYERS], t_segunda[MAX_PLAYERS];
	for (int p = 0; p < MAX_PLAYERS; ++p) t_primera_mejora[p] = t_segunda[p] = -1;
	while (W.time < minutos * 60.0f && !W.over) {
		world_update(1.0f / 30);
		if ((int)(W.time * 30) % 30 != 0) continue;
		/* PERLAS_SIN_ORO=1: el oro nunca pasa de 100 (la máquina siempre "falta de oro" y manda sus barcos a las perlas): prueba de 12 jugadores */
		if (getenv("PERLAS_SIN_ORO")) for (int p = 0; p < np; ++p) if (W.pl[p].res[RES_GOLD] > 100) W.pl[p].res[RES_GOLD] = 100;
		for (int p = 0; p < np; ++p) {
			int g = 0, b = 0;
			for (int i = 0; i < W.nents; ++i) { Entity *e = &W.ents[i]; if (e->alive && e->owner == p && e->type == E_FISHBOAT) { ++b; if (e->carry_kind == RES_GOLD && (e->state == ST_GATHER || e->state == ST_RETURN)) ++g; } }
			max_gold_boats[p] = MAX(max_gold_boats[p], g); max_barcos[p] = MAX(max_barcos[p], b);
			if (t_primera_mejora[p] < 0 && has_tech(p, T_FISH_NETS)) t_primera_mejora[p] = W.time;
			if (t_segunda[p] < 0 && has_tech(p, T_FISH_HULLS)) t_segunda[p] = W.time;
		}
		if (getenv("PERLAS_TRAZA") && (int)W.time % 60 == 0) for (int i = 0; i < W.nents; ++i) { Entity *e = &W.ents[i]; if (e->alive && e->type == E_FISHBOAT) fprintf(stderr, "t=%.0f P%d barco %d estado %d kind %d carry %d en %.1f,%.1f obj %d (%s) acting %d\n", W.time, e->owner, i, e->state, e->carry_kind, e->carry, e->x, e->y, e->target.idx, e->target.idx >= 0 ? (W.ents[e->target.idx].type == E_PEARL ? "perla" : W.ents[e->target.idx].type == E_FISH ? "pez" : "otro") : "-", e->acting); }
		for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_PEARL) { int a = perla_ocupacion(i, -1); if (a > en_banco_max) en_banco_max = a; if (a > PERLA_MAX_BARCOS) ++sobre; }
	}
	float resto = 0;
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_PEARL) resto += W.ents[i].amount;
	printf("ia semilla=%d minutos=%.0f bancos=%d oro_extraido=%.0f\n", seed, minutos, bancos, inicial - resto);
	for (int p = 0; p < np; ++p)
		printf("ia jugador=%d barcos_max=%d barcos_en_perlas_max=%d redes=%d cascos=%d t_redes=%.0f t_cascos=%.0f oro_recogido=%d\n", p, max_barcos[p], max_gold_boats[p], has_tech(p, T_FISH_NETS), has_tech(p, T_FISH_HULLS), t_primera_mejora[p], t_segunda[p], W.pl[p].gathered_k[RES_GOLD]);
	printf("ia max_barcos_por_banco=%d excesos=%d\n", en_banco_max, sobre);
	hilos_parar();
}

static void guardar(void) {
	mundo(MAP_ISLANDS, 100, 2, 1, 0, 1);
	bahia();
	int bk = banco(50.5f, 45.5f), bt = barco(46.5f, 45.5f);
	cmd_target(ent_ref(bt), ent_ref(bk));
	W.pl[0].techs |= (1u << T_FISH_NETS) | (1u << T_FISH_HULLS);
	W.pl[0].civ = 1;
	avanzar(20.0f);
	float resto = W.ents[bk].amount;
	int carry = W.ents[bt].carry, kind = W.ents[bt].carry_kind, nperlas = 0;
	for (int i = 0; i < W.nents; ++i) nperlas += W.ents[i].alive && W.ents[i].type == E_PEARL;
	const char *ruta = "/tmp/aoen_perlas_prueba.sav";
	printf("guardar guarda=%d\n", world_save(ruta, 1234));
	/* se estropea el mundo y se recarga */
	W.ents[bk].amount = 1; W.pl[0].techs = 0; W.ents[bt].carry = 0;
	printf("guardar carga=%d\n", world_load(ruta));
	int n2 = 0;
	for (int i = 0; i < W.nents; ++i) n2 += W.ents[i].alive && W.ents[i].type == E_PEARL;
	printf("guardar banco_amount_antes=%.3f despues=%.3f perlas=%d/%d techs=%d/%d carry=%d/%d kind=%d/%d objetivo=%d\n", resto, W.ents[bk].amount, nperlas, n2,
		has_tech(0, T_FISH_NETS), has_tech(0, T_FISH_HULLS), carry, W.ents[bt].carry, kind, W.ents[bt].carry_kind, W.ents[bt].target.idx == bk);
	avanzar(60.0f);
	printf("guardar sigue_recogiendo=%d\n", W.ents[bk].amount < resto);
	/* una partida «vieja»: sin bancos ni mejoras del Muelle */
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_PEARL) W.ents[i].alive = 0;
	W.pl[0].techs &= ~((1u << T_FISH_NETS) | (1u << T_FISH_HULLS));
	printf("guardar vieja_guarda=%d\n", world_save(ruta, 1));
	printf("guardar vieja_carga=%d\n", world_load(ruta));
	FILE *f = fopen(ruta, "rb");
	char cab[16] = { 0 };
	if (f) { if (fread(cab, 1, 12, f) != 12) cab[0] = 0; fclose(f); }
	int ver; memcpy(&ver, cab + 8, 4);
	printf("guardar version=%d\n", ver);
	remove(ruta);
}

/* D530: guardar y cargar una partida de 12 jugadores con perlas: los datos del jugador 12 (índice 11) y los bancos sobreviven */
static void guardar12(void) {
	mundo(MAP_ISLANDS, 160, 12, 5, 1, 1);
	for (int p = 0; p < 12; ++p) W.setup.color[p] = 12 - p;
	W.pl[11].techs |= (1u << T_FISH_NETS) | (1u << T_GUNPOWDER); W.pl[11].res[RES_GOLD] = 777; W.pl[11].dipl[0] = DIPL_ALLY;
	avanzar(20.0f);
	int perlas = 0, uni11 = 0;
	for (int i = 0; i < W.nents; ++i) { perlas += W.ents[i].alive && W.ents[i].type == E_PEARL; uni11 += W.ents[i].alive && W.ents[i].owner == 11; }
	const char *ruta = "/tmp/aoen_perlas_12.sav";
	int g = world_save(ruta, 12);
	W.pl[11].techs = 0; W.pl[11].res[RES_GOLD] = 0;
	int c = world_load(ruta);
	int perlas2 = 0, uni11b = 0;
	for (int i = 0; i < W.nents; ++i) { perlas2 += W.ents[i].alive && W.ents[i].type == E_PEARL; uni11b += W.ents[i].alive && W.ents[i].owner == 11; }
	printf("guardar12 guarda=%d carga=%d jugadores=%d perlas=%d/%d jugador11=%d/%d oro11=%d techs11=%d aliado=%d color11=%d\n", g, c, W.setup.players, perlas, perlas2, uni11, uni11b,
	       W.pl[11].res[RES_GOLD], has_tech(11, T_FISH_NETS) && has_tech(11, T_GUNPOWDER), W.pl[11].dipl[0] == DIPL_ALLY, W.setup.color[11]);
	avanzar(10.0f);
	printf("guardar12 sigue=%d\n", W.time > 25.0f);
	remove(ruta);
}

int main(int argc, char **argv) {
	if (argc < 2) { fprintf(stderr, "uso: aoen_perlas MODO ...\n"); return 2; }
	if (!strcmp(argv[1], "tasas")) tasas();
	else if (!strcmp(argv[1], "limite")) limite();
	else if (!strcmp(argv[1], "vaciar")) vaciar();
	else if (!strcmp(argv[1], "cambio")) cambio();
	else if (!strcmp(argv[1], "generador") && argc >= 6) generador(atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]));
	else if (!strcmp(argv[1], "mejoras")) mejoras();
	else if (!strcmp(argv[1], "ia") && argc >= 4) ia(atoi(argv[2]), (float)atof(argv[3]), argc >= 5 ? CLAMP(atoi(argv[4]), 2, MAX_PLAYERS) : 2);
	else if (!strcmp(argv[1], "guardar")) guardar();
	else if (!strcmp(argv[1], "guardar12")) guardar12();
	else { fprintf(stderr, "modo desconocido\n"); return 2; }
	return 0;
}
