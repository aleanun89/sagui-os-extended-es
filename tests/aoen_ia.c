/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Arnés de h389 para el anfitrión: partidas de AoEN de IA contra IA, sin ventana y a toda velocidad.
 *   aoen_ia SEMILLA DIF_A DIF_B [MAPA] [TAMAÑO] [MINUTOS] [JUGADORES]
 * Los jugadores pares son del equipo 1 con dificultad DIF_A y los impares del equipo 2 con DIF_B
 * (0 fácil, 1 normal, 2 difícil, 3 muy difícil). Imprime una línea por jugador y al final
 *   resultado ganador=EQUIPO tiempo=SEGUNDOS
 * (ganador=0 si se acaba el tiempo: gana entonces quien tiene más puntuación, «ganador_puntos=»). */
#include "../userland/juegos/aoen/game.h"
#include "../userland/juegos/aoen/ia.h"
#include "../userland/juegos/aoen/hilos.h"

/* Comprobación de terreno: ningún barco fuera del agua y ninguna unidad de tierra en el agua (salvo a bordo o muriendo).
 * Cuenta las unidades mal colocadas en este momento; la primera de cada partida se cuenta en stderr. */
static long terreno_malas, terreno_comprobaciones;
static void comprobar_terreno(void) {
	++terreno_comprobaciones;
	for (int i = 0; i < W.nents; ++i) {
		Entity *e = &W.ents[i];
		if (!e->alive || !is_unit(e->type) || e->state == ST_DYING || e->state == ST_ABOARD) continue;
		int x = (int)floorf(e->x), y = (int)floorf(e->y);
		if (x < 0 || y < 0 || x >= W.w || y >= W.h) { if (!terreno_malas++) fprintf(stderr, "terreno: %s fuera del mapa en %.2f,%.2f\n", unit_def[e->type - E_VILLAGER].name, e->x, e->y); continue; }
		int agua = W.tile[y * W.w + x] >= TILE_WATER;
		if (agua != is_naval(e->type)) {
			if (!terreno_malas++) fprintf(stderr, "terreno: %s del jugador %d en %s (%.2f,%.2f) estado %d t=%.1f\n", unit_def[e->type - E_VILLAGER].name, e->owner, agua ? "agua" : "tierra", e->x, e->y, e->state, W.time);
		}
	}
}

/* AOEN_IA_AZAR=SEGUNDOS: sin IA, cada jugador recibe barcos (en agua) y soldados y aldeanos (en tierra) junto a su centro
 * urbano y, cada medio segundo, órdenes al azar (moverse a cualquier sitio del mapa, atacar o seguir a cualquier entidad,
 * embarcar, desembarcar en cualquier punto, cola, patrulla). Al final imprime «terreno malas=N comprobaciones=M». */
static unsigned azar_s = 12345;
static int azar(int n) { azar_s = azar_s * 1103515245u + 12345u; return (int)((azar_s >> 8) % (unsigned)n); }
static void prueba_azar(float segundos) {
	int np = W.setup.players;
	for (int p = 0; p < np; ++p) W.pl[p].ai = 0;
	for (int p = 0; p < np; ++p) {
		float cx = 0, cy = 0;
		for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_TOWN_CENTER && W.ents[i].owner == p) { cx = W.ents[i].x; cy = W.ents[i].y; }
		static const EntType barcos[] = { E_WARSHIP, E_WARSHIP, E_TRANSPORT, E_TRANSPORT, E_FISHBOAT, E_TRADESHIP };
		static const EntType tierra[] = { E_CLUBMAN, E_CLUBMAN, E_VILLAGER, E_VILLAGER, E_BOWMAN, E_SCOUT, E_PRIEST, E_CATAPULT };
		int nb = 0, nt = 0;
		for (int r = 2; r < 40 && (nb < 6 || nt < 8); ++r)
			for (int k = 0; k < 16 && (nb < 6 || nt < 8); ++k) {
				int x = (int)cx + azar(2 * r + 1) - r, y = (int)cy + azar(2 * r + 1) - r;
				if (nb < 6 && tile_sail(x, y)) { dev_place(barcos[nb], p, x + 0.5f, y + 0.5f); ++nb; }
				else if (nt < 8 && tile_walk(x, y)) { dev_place(tierra[nt], p, x + 0.5f, y + 0.5f); ++nt; }
			}
		fprintf(stderr, "azar: jugador %d con %d barcos y %d de tierra\n", p, nb, nt);
	}
	float next = 0, rec_barcos = 0, rec_tierra = 0;
	static float px[1 << 16], py[1 << 16];
	while (W.time < segundos) {
		int n0 = MIN(W.nents, 1 << 16);
		for (int i = 0; i < n0; ++i) { px[i] = W.ents[i].x; py[i] = W.ents[i].y; }
		world_update(1.0f / 30);
		comprobar_terreno();
		for (int i = 0; i < n0; ++i) {   /* lo que anda cada clase de unidad: que nadie se quede clavado en la orilla */
			Entity *e = &W.ents[i];
			if (!e->alive || !is_unit(e->type) || e->owner < 0 || e->state == ST_ABOARD) continue;
			float d = fabsf(e->x - px[i]) + fabsf(e->y - py[i]);
			if (d > 1.0f) continue;   /* desembarco o aparición: no es andar */
			if (is_naval(e->type)) rec_barcos += d; else rec_tierra += d;
		}
		if (W.time < next) continue;
		next += 0.5f;
		for (int i = 0; i < W.nents; ++i) {
			Entity *e = &W.ents[i];
			if (!e->alive || !is_unit(e->type) || e->owner < 0 || e->state == ST_DYING || e->state == ST_ABOARD || azar(4)) continue;
			Ref r = ent_ref(i);
			float x = (float)azar(W.w * 10) / 10.0f, y = (float)azar(W.h * 10) / 10.0f;
			int q = azar(100);
			if (q < 35) cmd_move(r, x, y);
			else if (q < 60) {
				int j = azar(W.nents);
				if (W.ents[j].alive) cmd_target(r, ent_ref(j));
			} else if (q < 75 && !is_naval(e->type)) {
				for (int j = 0; j < W.nents; ++j) if (W.ents[j].alive && W.ents[j].type == E_TRANSPORT && W.ents[j].owner == e->owner && !azar(2)) { cmd_target(r, ent_ref(j)); break; }
			} else if (q < 85) cmd_move_queue(r, x, y);
			else if (q < 92) cmd_patrol(r, x, y);
			else cmd_set_stance(r, azar(4));
		}
	}
	int a_bordo = 0;
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_TRANSPORT) a_bordo += W.ents[i].ncargo;
	printf("azar recorrido barcos=%.0f tierra=%.0f a_bordo=%d\n", rec_barcos, rec_tierra, a_bordo);
	printf("terreno malas=%ld comprobaciones=%ld\n", terreno_malas, terreno_comprobaciones);
}

/* AOEN_IA_DIPLO=1 (D415): diplomacia entre el humano (jugador 0) y la máquina (jugador 1 normal, jugador 2 difícil), con
 * guion fijo y sin dibujo. Cada paso imprime «diplo: paso -> resultado» y, si lo hay, lo que dijo la máquina en el chat. */
static unsigned chat_visto;
static void chat_volcar(void) {
	for (; chat_visto < W.chat_n; ++chat_visto) printf("chat: jugador %d dice \"%s\"\n", W.chat[chat_visto % 8].de + 1, W.chat[chat_visto % 8].texto);
}
static void paso(const char *nombre, int ok) { printf("diplo: %s -> %s\n", nombre, ok ? "si" : "no"); chat_volcar(); }
static void avanzar(float s) { float t = W.time + s; while (W.time < t && !W.over) world_update(1.0f / 30); }
static void prueba_diplo(void) {
	W.human = 0; W.pl[0].ai = 0;
	/* el jugador 1 es de personalidad equilibrada (1): se ajusta la semilla, que solo la usa la personalidad */
	while (ia_personalidad(1) != 1) ++W.setup.seed;
	printf("diplo: personalidad jugador 1 = %d, jugador 2 = %d\n", ia_personalidad(1), ia_personalidad(2));
	for (int p = 0; p < 3; ++p) for (int q = 0; q < 3; ++q) if (p != q) W.pl[p].dipl[q] = DIPL_ENEMY;
	W.pl[0].dipl[1] = W.pl[1].dipl[0] = DIPL_NEUTRAL;
	W.pl[1].dipl[2] = W.pl[2].dipl[1] = DIPL_NEUTRAL;   /* sin enemigo común */
	for (int k = 0; k < RES_COUNT; ++k) { W.pl[0].res[k] = 3000; W.pl[1].res[k] = 3000; }
	for (int p = 0; p < 2; ++p) for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].owner == p && W.ents[i].type == E_TOWN_CENTER) {
		int m = dev_place(E_MARKET, p, W.ents[i].x + 5, W.ents[i].y + 5);
		if (m >= 0) { W.ents[m].progress = 1; W.ents[m].hp = W.ents[m].maxhp; }
		break;
	}
	W.pl[1].diff = 1;
	paso("alianza sin tributos", cmd_diplomacy(0, 1, DIPL_ALLY));
	paso("tributo de 200 de oro", cmd_tribute(0, 1, RES_GOLD, 200));
	paso("alianza con un solo tributo", cmd_diplomacy(0, 1, DIPL_ALLY));
	for (int k = 0; k < 3; ++k) cmd_tribute(0, 1, RES_GOLD, 200);
	chat_volcar();
	paso("alianza tras 800 en tributos", cmd_diplomacy(0, 1, DIPL_ALLY));
	/* peticiones: un aliado con sobra de recursos envía; con poco, no */
	int antes = W.pl[0].res[RES_WOOD];
	paso("pide 200 de madera al aliado", cmd_pedir(0, 1, RES_WOOD, 200));
	printf("diplo: madera del humano %+d\n", W.pl[0].res[RES_WOOD] - antes);
	W.pl[1].res[RES_FOOD] = 100;
	paso("pide 200 de comida al aliado sin comida", cmd_pedir(0, 1, RES_FOOD, 200));
	/* traición: romper la alianza; la máquina la recuerda y no acepta la paz */
	paso("declara la guerra al aliado (traición)", cmd_diplomacy(0, 1, DIPL_ENEMY));
	paso("paz justo después de traicionar", cmd_diplomacy(0, 1, DIPL_NEUTRAL));
	paso("pide madera al traicionado", cmd_pedir(0, 1, RES_WOOD, 100));
	/* el tiempo pasa; la máquina piensa y el humano se hace mucho más fuerte: la traición se recuerda, pero la paz cuenta */
	W.pl[0].units_killed = 1000;   /* el humano pasa a ser, con mucho, el más fuerte de la puntuación */
	W.pl[1].ai = 1; W.pl[2].ai = 1;
	avanzar(60.0f);
	paso("paz con la traición reciente y el humano más fuerte", cmd_diplomacy(0, 1, DIPL_NEUTRAL));
	/* la máquina propone: tras 5 minutos, si es mucho más débil que el humano, propone la paz (se responde en F3) */
	int quien = 0;
	for (int t = 0; t < 1500 && !quien; t += 5) {
		avanzar(5.0f);
		for (int p = 1; p < 3; ++p) if (W.prop_nivel[p] && W.time <= W.prop_t[p] && !quien) quien = p;
	}
	chat_volcar();
	printf("diplo: puntuaciones t=%.0f humano %d, jugador 2 %d, jugador 3 %d (vivos %d %d %d)\n", W.time, world_team_score(0), world_team_score(1), world_team_score(2), W.pl[0].alive, W.pl[1].alive, W.pl[2].alive);
	printf("diplo: propuesta pendiente del jugador %d, nivel %s\n", quien + 1, quien ? dipl_name(W.prop_nivel[quien] - 1) : "ninguna");
	if (quien) {
		paso("el humano acepta la propuesta", cmd_responder_propuesta(quien, 1));
		printf("diplo: relación con el jugador %d = %s\n", quien + 1, dipl_name(W.pl[0].dipl[quien]));
	}
}

/* AOEN_IA_CAIDA=1|2|3 (D415, regla de conquista sin bloqueos): el jugador 1 pierde todos sus edificios.
 *   1: le quedan aldeanos y tropa (nadie los reconstruye: sin IA); debe caer a los 180 s y la partida acabar;
 *   2: solo le queda un barco de pesca; cae enseguida;
 *   3: le queda un aldeano y construye un edificio a los 100 s; no cae (el contador vuelve a cero). */
static void prueba_caida(int modo) {
	W.human = 0; W.pl[1].ai = 0; W.pl[0].ai = 0;
	while (W.time < 3) world_update(1.0f / 30);   /* el mundo anota que ambos tuvieron edificios */
	float bx = 0, by = 0;
	for (int i = 0; i < W.nents; ++i) {
		Entity *e = &W.ents[i];
		if (!e->alive || e->owner != 1) continue;
		if (e->type == E_TOWN_CENTER) { bx = e->x; by = e->y; }
		if (is_building(e->type) || (modo == 2 && is_unit(e->type))) e->alive = 0;
	}
	if (modo == 2) dev_place(E_FISHBOAT, 1, bx, by);
	int ini = 0;
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].owner == 1 && is_unit(W.ents[i].type)) ++ini;
	float cae = -1; int construido = 0;
	while (W.time < 400 && !W.over) {
		world_update(1.0f / 30);
		if (modo == 3 && !construido && W.time >= 100) { construido = 1; int c = dev_place(E_HOUSE, 1, bx + 2, by + 2); if (c >= 0) { W.ents[c].progress = 1; W.ents[c].hp = W.ents[c].maxhp; } }
		if (cae < 0 && !W.pl[1].alive && W.time > 1) cae = W.time;
	}
	int quedan = 0;
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].owner == 1 && is_unit(W.ents[i].type)) ++quedan;
	printf("caida: modo=%d unidades_antes=%d unidades_despues=%d cae_en=%.0f vivo=%d fin=%d\n", modo, ini, quedan, cae, W.pl[1].alive, W.over);
}

/* ---------- D495: Castillo, Pólvora, Torre de bombardeo y Galeón cañonero (AOEN_IA_CANON=reglas|tiro|castillo|naval|guardar) ---------- */
static int primero_de(int owner, EntType t) {
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].owner == owner && W.ents[i].type == t) return i;
	return -1;
}
static int sitio_libre(EntType t, int *ox, int *oy) {   /* una casilla donde se pueda construir, en espiral alrededor del centro urbano del jugador 0 */
	int c = primero_de(0, E_TOWN_CENTER);
	if (c < 0) return 0;
	for (int r = 5; r < 30; ++r)
		for (int k = 0; k < 40; ++k) {
			int x = (int)W.ents[c].x + (k * 7) % (2 * r + 1) - r, y = (int)W.ents[c].y + (k * 11) % (2 * r + 1) - r;
			if (can_place(t, x, y)) { *ox = x; *oy = y; return 1; }
		}
	return 0;
}
static int agua_par(int sep, float *ax, float *ay) {   /* dos casillas de agua en línea separadas `sep` casillas, con agua libre entre ellas */
	for (int y = 4; y < W.h - 4; ++y)
		for (int x = 4; x < W.w - 4 - sep; ++x) {
			int ok = 1;
			for (int k = -1; k <= sep + 1 && ok; ++k) ok = tile_sail(x + k, y) && tile_sail(x + k, y + 1);
			if (ok) { *ax = x + 0.5f; *ay = y + 0.5f; return 1; }
		}
	return 0;
}
static int balas_nuevas(void) {   /* balas de cañón recién disparadas en este tic */
	int n = 0;
	for (int k = 0; k < W.nshots; ++k) if (W.shots[k].kind == 4 && W.shots[k].t < 0.08f) ++n;
	return n;
}
static int vida(int i) { return i >= 0 && W.ents[i].alive ? (int)W.ents[i].hp : 0; }
static int pasivo(EntType t, int owner, float x, float y) { int i = dev_place(t, owner, x, y); if (i >= 0) W.ents[i].stance = STANCE_PASSIVE; return i; }

static void prueba_canon(const char *modo) {
	for (int p = 0; p < W.setup.players; ++p) W.pl[p].ai = 0;
	W.pl[0].age = AGE_IRON;
	for (int k = 0; k < RES_COUNT; ++k) W.pl[0].res[k] = 5000;
	int c0 = primero_de(0, E_TOWN_CENTER);
	float cx = c0 >= 0 ? W.ents[c0].x : 50, cy = c0 >= 0 ? W.ents[c0].y : 50;
	if (!strcmp(modo, "reglas")) {
		printf("canon datos: castillo piedra=%d madera=%d oro=%d edad=%d tiempo=%.0f tamano=%d hp=%d | bombarda madera=%d oro=%d piedra=%d edad=%d tamano=%d | polvora comida=%d oro=%d edad=%d en=%s | galeon madera=%d oro=%d edad=%d en=%s tecnologia=%d\n",
		       bld_def[E_CASTLE].stone, bld_def[E_CASTLE].wood, bld_def[E_CASTLE].gold, bld_def[E_CASTLE].age, bld_def[E_CASTLE].build_time, bld_def[E_CASTLE].size, bld_def[E_CASTLE].hp,
		       bld_def[E_BOMBARD].wood, bld_def[E_BOMBARD].gold, bld_def[E_BOMBARD].stone, bld_def[E_BOMBARD].age, bld_def[E_BOMBARD].size,
		       tech_def[T_GUNPOWDER].food, tech_def[T_GUNPOWDER].gold, tech_def[T_GUNPOWDER].age, bld_def[tech_def[T_GUNPOWDER].bld].name,
		       unit_def[E_GALLEON - E_VILLAGER].wood, unit_def[E_GALLEON - E_VILLAGER].gold, unit_def[E_GALLEON - E_VILLAGER].age, bld_def[unit_def[E_GALLEON - E_VILLAGER].trainer].name, unit_tech_req(E_GALLEON));
		int v = primero_de(0, E_VILLAGER), bx = 0, by = 0;
		/* sin Pólvora: ni la torre ni el galeón */
		int muelle = dev_place(E_DOCK, 0, cx + 12.5f, cy + 0.5f);
		int d0 = sitio_libre(E_BOMBARD, &bx, &by);
		int piedra = W.pl[0].res[RES_STONE], oro = W.pl[0].res[RES_GOLD];
		int r_torre = d0 && v >= 0 ? cmd_build(0, ent_ref(v), E_BOMBARD, bx, by) : -1;
		int r_galeon = muelle >= 0 ? cmd_train(0, ent_ref(muelle), E_GALLEON) : -1;
		printf("canon requisito sin_polvora: torre=%d galeon=%d gasto_piedra=%d gasto_oro=%d\n", r_torre, r_galeon, piedra - W.pl[0].res[RES_STONE], oro - W.pl[0].res[RES_GOLD]);
		/* el castillo: lo levanta un aldeano (cuesta 650 de piedra) y se termina a mano */
		int cx2 = 0, cy2 = 0;
		sitio_libre(E_CASTLE, &cx2, &cy2);
		piedra = W.pl[0].res[RES_STONE];
		int r_cast = cmd_build(0, ent_ref(v), E_CASTLE, cx2, cy2);
		int cast = primero_de(0, E_CASTLE);
		printf("canon castillo: construido=%d gasto_piedra=%d progreso=%.2f\n", r_cast, piedra - W.pl[0].res[RES_STONE], cast >= 0 ? W.ents[cast].progress : -1);
		/* sin terminar no investiga */
		int r_pre = cast >= 0 ? cmd_research(0, ent_ref(cast), T_GUNPOWDER) : -1;
		if (cast >= 0) { W.ents[cast].progress = 1; W.ents[cast].hp = W.ents[cast].maxhp; }
		int comida = W.pl[0].res[RES_FOOD]; oro = W.pl[0].res[RES_GOLD];
		/* la edad: un jugador de la Edad del Bronce no puede */
		W.pl[0].age = AGE_BRONZE;
		int r_bronce = cmd_research(0, ent_ref(cast), T_GUNPOWDER);
		W.pl[0].age = AGE_IRON;
		int r_inv = cmd_research(0, ent_ref(cast), T_GUNPOWDER);
		printf("canon polvora: sin_terminar=%d en_bronce=%d investigando=%d gasto_comida=%d gasto_oro=%d\n", r_pre, r_bronce, r_inv, comida - W.pl[0].res[RES_FOOD], oro - W.pl[0].res[RES_GOLD]);
		for (float t = 0; t < 70; t += 1.0f / 30) world_update(1.0f / 30);
		printf("canon polvora: tecnologia=%d tras 70 s\n", has_tech(0, T_GUNPOWDER));
		/* con Pólvora sí */
		int piedra1 = W.pl[0].res[RES_STONE], oro1 = W.pl[0].res[RES_GOLD], madera1 = W.pl[0].res[RES_WOOD];
		d0 = sitio_libre(E_BOMBARD, &bx, &by);   /* otro sitio: el castillo ocupa sitio */
		int r_torre2 = d0 && v >= 0 ? cmd_build(0, ent_ref(v), E_BOMBARD, bx, by) : -1;
		printf("canon requisito con_polvora: torre=%d gasto_madera=%d gasto_oro=%d gasto_piedra=%d\n", r_torre2, madera1 - W.pl[0].res[RES_WOOD], oro1 - W.pl[0].res[RES_GOLD], piedra1 - W.pl[0].res[RES_STONE]);
		madera1 = W.pl[0].res[RES_WOOD]; oro1 = W.pl[0].res[RES_GOLD];
		int r_galeon2 = muelle >= 0 ? cmd_train(0, ent_ref(muelle), E_GALLEON) : -1;
		printf("canon requisito galeon: entrenando=%d gasto_madera=%d gasto_oro=%d\n", r_galeon2, madera1 - W.pl[0].res[RES_WOOD], oro1 - W.pl[0].res[RES_GOLD]);
		/* un aldeano del jugador 1 (sin Pólvora) tampoco puede */
		W.pl[1].age = AGE_IRON; for (int k = 0; k < RES_COUNT; ++k) W.pl[1].res[k] = 5000;
		int v1 = primero_de(1, E_VILLAGER), c1 = primero_de(1, E_TOWN_CENTER), r_otro = -1;
		int sx = c1 >= 0 ? (int)W.ents[c1].x + 6 : 0, sy = c1 >= 0 ? (int)W.ents[c1].y + 6 : 0, sitio_ok = can_place(E_BOMBARD, sx, sy);
		if (v1 >= 0 && c1 >= 0) r_otro = cmd_build(1, ent_ref(v1), E_BOMBARD, sx, sy);
		printf("canon requisito otro_jugador: sitio_ok=%d torre=%d\n", sitio_ok, r_otro);
	} else if (!strcmp(modo, "tiro")) {
		int t = dev_place(E_BOMBARD, 0, cx - 8.0f, cy + 14.0f);
		float tx = W.ents[t].x, ty = W.ents[t].y;
		int pegado = pasivo(E_CLUBMAN, 1, tx + 2.0f, ty), lejos = pasivo(E_CLUBMAN, 1, tx - 7.0f, ty);
		int h0p = vida(pegado), h0l = vida(lejos), balas = 0;
		for (float s = 0; s < 14; s += 1.0f / 30) { world_update(1.0f / 30); balas += balas_nuevas(); }
		printf("canon tiro unidades: pegado_antes=%d pegado_despues=%d lejos_antes=%d lejos_despues=%d balas=%d\n", h0p, vida(pegado), h0l, vida(lejos), balas);
		/* edificio a 8 casillas: 70 por bala */
		W.ents[lejos].alive = 0; W.ents[pegado].alive = 0;
		int casa = dev_place(E_BARRACKS, 1, tx, ty + 9.5f);
		int hb0 = vida(casa); balas = 0;
		W.ents[t].timer = 0;
		for (float s = 0; s < 13; s += 1.0f / 30) { world_update(1.0f / 30); balas += balas_nuevas(); }
		printf("canon tiro edificio: antes=%d despues=%d balas=%d\n", hb0, vida(casa), balas);
		/* fuera de alcance (14 casillas): no dispara */
		W.ents[casa].alive = 0;
		int lej = pasivo(E_CLUBMAN, 1, tx, ty - 14.0f); balas = 0;
		for (float s = 0; s < 9; s += 1.0f / 30) { world_update(1.0f / 30); balas += balas_nuevas(); }
		printf("canon tiro alcance: lejos14_hp=%d balas=%d\n", vida(lej), balas);
		/* en obras: no dispara */
		W.ents[lej].alive = 0;
		W.ents[t].alive = 0;
		int t2 = dev_place(E_BOMBARD, 0, cx - 8.0f, cy + 14.0f); W.ents[t2].progress = 0.5f;
		int obj = pasivo(E_CLUBMAN, 1, W.ents[t2].x + 6.0f, W.ents[t2].y); balas = 0;
		for (float s = 0; s < 9; s += 1.0f / 30) { world_update(1.0f / 30); balas += balas_nuevas(); }
		printf("canon tiro obras: hp=%d balas=%d\n", vida(obj), balas);
	} else if (!strcmp(modo, "castillo")) {
		int t = dev_place(E_CASTLE, 0, cx - 8.0f, cy + 14.0f);
		float tx = W.ents[t].x, ty = W.ents[t].y;
		int a[3], lej;
		for (int k = 0; k < 3; ++k) a[k] = pasivo(E_CLUBMAN, 1, tx + 6.0f * dcosf(k * 2.0f), ty + 6.0f * dsinf(k * 2.0f));
		lej = pasivo(E_CLUBMAN, 1, tx + 14.0f, ty);
		for (float s = 0; s < 2.0f; s += 1.0f / 30) world_update(1.0f / 30);
		int danados = 0;
		for (int k = 0; k < 3; ++k) danados += vida(a[k]) < 40;
		printf("canon castillo flechas: danados_en_2s=%d de 3 lejos_hp=%d hp=%d\n", danados, vida(lej), (int)W.ents[t].maxhp);
	} else if (!strcmp(modo, "naval")) {
		float ax, ay;
		if (!agua_par(6, &ax, &ay)) { printf("canon naval: sin agua\n"); return; }
		int g = dev_place(E_GALLEON, 0, ax, ay), e = dev_place(E_WARSHIP, 1, ax + 6.0f, ay);
		W.ents[e].stance = STANCE_PASSIVE;
		int h0 = vida(e), balas = 0, g0 = vida(g);
		float muere = -1;
		for (float s = 0; s < 40; s += 1.0f / 30) { world_update(1.0f / 30); balas += balas_nuevas(); if (muere < 0 && !W.ents[e].alive) muere = W.time; }
		printf("canon naval: galeon_hp=%d/%d trirreme_antes=%d trirreme_despues=%d muerto_en=%.0f balas=%d\n", vida(g), g0, h0, vida(e), muere, balas);
		/* el galeón a 12 casillas: fuera de alcance, no dispara */
		int g2 = dev_place(E_GALLEON, 0, ax, ay + 0.0f), e2 = dev_place(E_WARSHIP, 1, ax + 14.0f, ay);
		if (g2 >= 0 && e2 >= 0) { W.ents[e2].stance = STANCE_PASSIVE; W.ents[g2].stance = STANCE_STAND; }
		int h2 = vida(e2); balas = 0;
		for (float s = 0; s < 8; s += 1.0f / 30) { world_update(1.0f / 30); balas += balas_nuevas(); }
		printf("canon naval alcance: lejos_antes=%d lejos_despues=%d balas=%d\n", h2, vida(e2), balas);
	} else if (!strcmp(modo, "guardar")) {
		float ax, ay;
		int hay_agua = agua_par(3, &ax, &ay);
		int cas = dev_place(E_CASTLE, 0, cx - 8.0f, cy + 14.0f), bom = dev_place(E_BOMBARD, 0, cx + 8.0f, cy + 14.0f);
		if (hay_agua) dev_place(E_GALLEON, 0, ax, ay);
		W.pl[0].techs |= 1u << T_GUNPOWDER;
		W.ents[cas].hp = 1234;
		W.ents[bom].timer = 2.5f;
		int cuenta0[E_TYPE_COUNT] = { 0 };
		for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive) ++cuenta0[W.ents[i].type];
		const char *ruta = "/tmp/aoen_canon.sav";
		int ok = world_save(ruta, 1), ok2 = ok ? world_load(ruta) : 0;
		int cuenta1[E_TYPE_COUNT] = { 0 };
		for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive) ++cuenta1[W.ents[i].type];
		int iguales = memcmp(cuenta0, cuenta1, sizeof cuenta0) == 0;
		int c1 = primero_de(0, E_CASTLE), b1 = primero_de(0, E_BOMBARD), g1 = primero_de(0, E_GALLEON);
		printf("canon guardar: guardado=%d cargado=%d tipos_iguales=%d castillo=%d bombarda=%d galeon=%d polvora=%d castillo_hp=%d bombarda_timer=%.1f\n", ok, ok2, iguales,
		       c1 >= 0, b1 >= 0, hay_agua ? g1 >= 0 : 1, has_tech(0, T_GUNPOWDER), c1 >= 0 ? (int)W.ents[c1].hp : 0, b1 >= 0 ? W.ents[b1].timer : -1);
		/* una partida de un formato anterior (6, 7 o 8: 8 jugadores) se rechaza y la partida en marcha se conserva (D530) */
		{
			FILE *f = fopen(ruta, "rb");
			fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
			unsigned char *b = (unsigned char *)malloc((size_t)n);
			fread(b, 1, (size_t)n, f); fclose(f);
			int rechazadas = 0, antes = W.nents;
			for (int v = 6; v <= 8; ++v) {
				*(int *)(b + 8) = v;   /* SaveHeader.version va tras el número mágico de 8 bytes */
				f = fopen("/tmp/aoen_canon_vieja.sav", "wb"); fwrite(b, 1, (size_t)n, f); fclose(f);
				if (!world_load("/tmp/aoen_canon_vieja.sav")) ++rechazadas;
			}
			free(b);
			printf("canon guardar anteriores: rechazadas=%d partida_intacta=%d\n", rechazadas, W.nents == antes && W.ents != NULL);
		}
	}
}

/* AOEN_IA_ARTE=1: carga el arte del Castillo, la Torre de bombardeo y el Galeón (arte.c) con una paleta sintética y cuenta cuadros, tamaños y
 * píxeles del color del jugador. Con AOEN_AOE2=<carpeta> usa los DRS de AoE II del usuario (camino privado); con «-», solo el arte libre. */
#include "../userland/juegos/aoen/ui.h"
static void prueba_arte(void) {
	fb.pal[0] = 0xff000000u;
	for (int i = 1; i < 256; ++i) {
		int r, g, b;
		if (i < 16) { r = g = b = 40 + i * 12; }                         /* grises */
		else if (i < 144) { int j = (i - 16) % 16, jug = (i - 16) / 16; int t = 30 + j * 14; r = (jug & 1) ? t : t / 3; g = (jug & 2) ? t : t / 3; b = (jug & 4) ? t : t / 2 + 40; }
		else { r = ((i - 144) % 6) * 50; g = (((i - 144) / 6) % 6) * 50; b = (((i - 144) / 36) % 3) * 100 + 30; }
		if (!r && !g && !b) r = 3;
		fb.pal[i] = 0xff000000u | (u32)(r << 16 | g << 8 | b);
	}
	arte_iniciar();
	Slp *sl[3] = { arte_castillo(), arte_bombarda(), arte_galeon() };
	static const char *nom[3] = { "castillo", "bombarda", "galeon" };
	printf("arte origen=%s\n", arte_origen());
	for (int k = 0; k < 3; ++k) {
		if (!sl[k]) { printf("arte %s: falta\n", nom[k]); continue; }
		int pc = 0, opacos = 0, mw = 0, mh = 0;
		for (int f = 0; f < sl[k]->nframes; ++f) {
			Sprite *sp = slp_frame(sl[k], f);
			if (!sp) continue;
			mw = MAX(mw, sp->w); mh = MAX(mh, sp->h);
			for (int i = 0; i < sp->w * sp->h; ++i) { opacos += sp->px[i] != 0; pc += sp->pc[i] != 0; }
		}
		Sprite *f0 = slp_frame(sl[k], 0);
		printf("arte %s: cuadros=%d ancho_max=%d alto_max=%d ancla0=%d,%d opacos=%d color_jugador=%d\n", nom[k], sl[k]->nframes, mw, mh, f0 ? f0->hx : -1, f0 ? f0->hy : -1, opacos, pc);
	}
	/* la vista del galeón según la orientación: E, S, O y N en el mundo (x crece hacia abajo a la derecha en pantalla) */
	printf("arte galeon_cuadros: %d %d %d %d\n", arte_galeon_cuadro(0.0f), arte_galeon_cuadro(1.5707964f), arte_galeon_cuadro(3.1415927f), arte_galeon_cuadro(-1.5707964f));
}

int main(int argc, char **argv) {
	if (argc < 4) { fprintf(stderr, "uso: aoen_ia SEMILLA DIF_A DIF_B [MAPA] [TAMAÑO] [MINUTOS] [JUGADORES]\n"); return 2; }
	int seed = atoi(argv[1]), da = atoi(argv[2]), db = atoi(argv[3]);
	int map = argc > 4 ? atoi(argv[4]) : 3, size = argc > 5 ? atoi(argv[5]) : 100;
	float maxt = (argc > 6 ? atof(argv[6]) : 60.0f) * 60.0f;
	int np = argc > 7 ? atoi(argv[7]) : 2;
	Setup s;
	memset(&s, 0, sizeof s);
	s.width = s.height = size; s.seed = seed; s.players = np; s.map_kind = map; s.popcap = 75; s.villagers = 4;
	s.victory = getenv("AOEN_IA_VICTORIA") ? atoi(getenv("AOEN_IA_VICTORIA")) : VIC_STANDARD;   /* 0 estándar, 1 conquista, 2 Maravilla, 3 reliquias */
	s.start_res[RES_WOOD] = 200; s.start_res[RES_FOOD] = 200; s.start_res[RES_GOLD] = 100;
	for (int i = 0; i < MAX_PLAYERS; ++i) {
		int d = (i & 1) ? db : da;
		s.ai_diff[i] = d; s.civ[i] = (seed + i * 3) % NUM_CIVS; s.team[i] = getenv("AOEN_IA_FFA") ? i + 1 : (i & 1) + 1;
	}
	s.recursos_mapa = getenv("AOEN_IA_RECURSOS") ? atoi(getenv("AOEN_IA_RECURSOS")) : 0;   /* 0 normales, 1 escasos, 2 abundantes */
	s.victoria_compartida = getenv("AOEN_IA_COMPARTIDA") ? atoi(getenv("AOEN_IA_COMPARTIDA")) : 0;
	world_new(&s);
	/* AOEN_IA_MAPA=1: dibuja el mapa en stderr (agua «.», tierra «o», tierra con edificio o recurso «b», agua con barco o pez «#») */
	if (getenv("AOEN_IA_MAPA"))
		for (int y = 0; y < W.h; ++y) { for (int x = 0; x < W.w; ++x) { int i = y * W.w + x; fputc(W.tile[i] >= TILE_WATER ? (W.block[i] ? '#' : '.') : (W.block[i] ? 'b' : 'o'), stderr); } fputc('\n', stderr); }
	/* ¿están todos los jugadores en la misma masa de tierra? (4 vecinos). «separadas=1» si algún centro urbano no se alcanza andando */
	{
		static unsigned char vis[512 * 512]; static int cola[512 * 512];
		int tcx = -1, tcy = -1, separadas = 0;
		for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == E_TOWN_CENTER && W.ents[i].owner == 0) { tcx = (int)W.ents[i].x; tcy = (int)W.ents[i].y; }
		memset(vis, 0, sizeof vis);
		int ini = 0, fin = 0;
		for (int y = tcy - 4; y <= tcy + 4 && tcx >= 0; ++y)
			for (int x = tcx - 4; x <= tcx + 4; ++x) if (tile_walk(x, y) && !vis[y * W.w + x]) { cola[fin++] = y * W.w + x; vis[y * W.w + x] = 1; }
		while (ini < fin) {
			int k = cola[ini++], x = k % W.w, y = k / W.w;
			static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
			for (int d = 0; d < 4; ++d) { int nx = x + dx[d], ny = y + dy[d]; if (nx < 0 || ny < 0 || nx >= W.w || ny >= W.h) continue; int j = ny * W.w + nx; if (!vis[j] && tile_walk(nx, ny)) { vis[j] = 1; cola[fin++] = j; } }
		}
		for (int i = 0; i < W.nents; ++i) {
			if (!W.ents[i].alive || W.ents[i].type != E_TOWN_CENTER) continue;
			int ve = 0, ex = (int)W.ents[i].x, ey = (int)W.ents[i].y;
			for (int y = ey - 4; y <= ey + 4; ++y) for (int x = ex - 4; x <= ex + 4; ++x) if (tile_walk(x, y) && vis[y * W.w + x]) ve = 1;
			if (!ve) separadas = 1;
		}
		printf("mapa separadas=%d\n", separadas);
	}
	hilos_iniciar();   /* D393: AOEN_HILOS=N reparte la IA y los caminos entre N hilos */
	/* AOEN_IA_REPARTO=1: solo genera el mapa y cuenta las casillas de oro y piedra (el reparto lo escribe game.c en el registro) */
	if (getenv("AOEN_IA_REPARTO")) {
		int oro = 0, piedra = 0;
		for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive) { oro += W.ents[i].type == E_GOLD; piedra += W.ents[i].type == E_STONE; }
		printf("mapa oro=%d piedra=%d\n", oro, piedra);
		hilos_parar();   /* sin esto, salir con los hilos dormidos en la condición falla a veces con SIGSEGV */
		return 0;
	}
	/* AOEN_IA_ALIADOS=1: los jugadores 0 y 1 empiezan aliados por la diplomacia (equipos distintos con AOEN_IA_FFA) */
	if (getenv("AOEN_IA_ALIADOS")) { W.pl[0].dipl[1] = W.pl[1].dipl[0] = DIPL_ALLY; }
	/* AOEN_IA_SIN_IA=1: nadie lo lleva la máquina (escenas de prueba con AOEN_ESCENA) */
	for (int p = 0; p < np; ++p) { W.pl[p].ai = !getenv("AOEN_IA_SIN_IA"); W.pl[p].diff = (p & 1) ? db : da; }
	/* AOEN_IA_RICO=1: todos empiezan en la Edad del Hierro con 3000 de cada recurso (para probar la Maravilla y el final) */
	if (getenv("AOEN_IA_RICO"))
		for (int p = 0; p < np; ++p) { W.pl[p].age = AGE_IRON; for (int k = 0; k < RES_COUNT; ++k) W.pl[p].res[k] = 3000; }
	/* AOEN_IA_PRUEBA_CAMBIO=1 (con la escena «comercio» en modo cambio): a los 30 s se cambia el modo de los mercantes a mitad
	 * de ruta (debe reiniciarla: carga 0, fase 0) y a los 40 s se derriba el muelle y el mercado ajenos (la ruta se pierde) */
	if (getenv("AOEN_IA_PRUEBA_CAMBIO")) {
		while (W.time < 30) world_update(1.0f / 30);
		for (int i = 0; i < W.nents; ++i) {
			Entity *e = &W.ents[i];
			if (!e->alive || !is_trader(e->type)) continue;
			int c0 = e->carry, f0 = e->com_fase;
			cmd_comercio(ent_ref(i), 0, e->com_dar, e->com_recibir);
			printf("cambio %s: antes carga %d fase %d, después carga %d fase %d\n", unit_def[e->type - E_VILLAGER].name, c0, f0, e->carry, e->com_fase);
		}
		for (int i = 0; i < W.nents; ++i) {
			Entity *e = &W.ents[i];
			if (e->alive && e->owner == 1 && (e->type == E_DOCK || e->type == E_MARKET)) e->alive = 0;   /* derribo brusco */
		}
		while (W.time < 40) world_update(1.0f / 30);
		for (int i = 0; i < W.nents; ++i) {
			Entity *e = &W.ents[i];
			if (e->alive && is_trader(e->type)) printf("ruta %s: destino %d fase %d carga %d\n", unit_def[e->type - E_VILLAGER].name, e->com_destino.idx, e->com_fase, e->carry);
		}
		return 0;
	}
	/* AOEN_IA_EDIFICIOS=1: qué entrena, qué investiga y qué recoge cada edificio (la tabla de docs/aoen.md) */
	if (getenv("AOEN_IA_EDIFICIOS")) {
		static const char *rn[] = { "madera", "comida", "oro", "piedra" };
		for (int b = E_TOWN_CENTER; b <= E_ULTIMO_EDIFICIO; ++b) {
			printf("edificio %s|entrena:", bld_def[b].name);
			for (int t = E_VILLAGER; t < E_HORSE; ++t) if (unit_def[t - E_VILLAGER].trainer == b) printf(" %s;", unit_def[t - E_VILLAGER].name);
			printf("|investiga:");
			for (int t = 0; t < T_COUNT; ++t) if (tech_def[t].bld == b) printf(" %s;", tech_def[t].name);
			printf("|recoge:");
			/* el muelle solo recoge lo que traen los barcos de pesca: pescado y, desde la D494, el oro de las perlas */
			if (b == E_DOCK) printf(" pescado; perlas;");
			else {
				for (int k = 0; k < RES_COUNT; ++k) if (edificio_recoge(b, k, 0)) printf(" %s;", rn[k]);
				if (edificio_recoge(b, RES_FOOD, 1)) printf(" carne;");
			}
			printf("\n");
		}
		return 0;
	}
	if (getenv("AOEN_IA_ARTE")) { prueba_arte(); return 0; }
	if (getenv("AOEN_IA_CANON")) { prueba_canon(getenv("AOEN_IA_CANON")); return 0; }
	if (getenv("AOEN_IA_CAIDA")) { prueba_caida(atoi(getenv("AOEN_IA_CAIDA"))); return 0; }
	if (getenv("AOEN_IA_DIPLO")) { prueba_diplo(); return 0; }
	if (getenv("AOEN_IA_AZAR")) { prueba_azar((float)atof(getenv("AOEN_IA_AZAR"))); return 0; }
	int age_t[MAX_PLAYERS][AGE_COUNT] = { { 0 } }, peak_vill[MAX_PLAYERS] = { 0 }, peak_army[MAX_PLAYERS] = { 0 };
	int alive_t[MAX_PLAYERS];
	int canon_max[MAX_PLAYERS][4] = { { 0 } };   /* D495: lo más que tuvo cada jugador de castillos, bombardas, galeones y Pólvora */
	for (int p = 0; p < np; ++p) alive_t[p] = -1;
	float next = 0, sig_suma = 60;
	float volcar = getenv("AOEN_IA_VOLCAR") ? (float)atof(getenv("AOEN_IA_VOLCAR")) : 0;
	int suma = getenv("AOEN_IA_SUMA") != NULL;   /* D393: suma del mundo cada minuto (h398: igual con 1 y con N hilos) */
	while (!W.over && W.time < maxt) {
		world_update(1.0f / 30);
		comprobar_terreno();
		/* AOEN_IA_VOLCAR=SEGUNDOS: a esa hora vuelca en stderr las unidades y edificios de cada jugador (depuración) */
		if (volcar > 0 && W.time >= volcar) {
			volcar = 0;
			for (int i = 0; i < W.nents; ++i) {
				Entity *e = &W.ents[i];
				if (!e->alive || e->owner < 0 || is_resource(e->type)) continue;
				fprintf(stderr, "volcado: P%d %s %.1f,%.1f estado %d vida %.0f obj %d destino %.1f,%.1f carga %d\n", e->owner, is_building(e->type) ? bld_def[e->type].name : unit_def[e->type - E_VILLAGER].name, e->x, e->y, e->state, e->hp, e->target.idx, e->tx, e->ty, e->ncargo);
			}
		}
		if (suma && W.time >= sig_suma) { printf("suma t=%.0f %08x\n", W.time, world_suma()); sig_suma += 60; }
		if (W.time >= next) {
			next += 5;
			for (int p = 0; p < np; ++p) {
				for (int a = 1; a < AGE_COUNT; ++a) if (!age_t[p][a] && W.pl[p].age >= a) age_t[p][a] = (int)W.time;
				int v = 0, m = 0;
				for (int i = 0; i < W.nents; ++i) {
					Entity *e = &W.ents[i];
					if (!e->alive || e->owner != p || e->state == ST_DYING || !is_unit(e->type)) continue;
					if (e->type == E_VILLAGER) ++v; else ++m;
				}
				peak_vill[p] = MAX(peak_vill[p], v); peak_army[p] = MAX(peak_army[p], m);
				{
					int cc = 0, bb = 0, gg = 0;
					for (int i = 0; i < W.nents; ++i) { Entity *e = &W.ents[i]; if (!e->alive || e->owner != p || e->state == ST_DYING) continue; cc += e->type == E_CASTLE && e->progress >= 1; bb += e->type == E_BOMBARD && e->progress >= 1; gg += e->type == E_GALLEON; }
					canon_max[p][0] = MAX(canon_max[p][0], cc); canon_max[p][1] = MAX(canon_max[p][1], bb); canon_max[p][2] = MAX(canon_max[p][2], gg); canon_max[p][3] |= has_tech(p, T_GUNPOWDER);
				}
				if (!W.pl[p].alive && alive_t[p] < 0 && W.time > 5) alive_t[p] = (int)W.time;
			}
			if (getenv("AOEN_IA_TRAZA") && (int)W.time % 60 == 0) {
				for (int p = 0; p < np; ++p) {
					int v = 0, m = 0, b = 0;
					for (int i = 0; i < W.nents; ++i) { Entity *e = &W.ents[i]; if (!e->alive || e->owner != p || e->state == ST_DYING) continue; if (e->type == E_VILLAGER) ++v; else if (is_unit(e->type)) ++m; else if (is_building(e->type)) ++b; }
					fprintf(stderr, "t=%4d P%d edad%d res %d/%d/%d/%d pob %d/%d aldeanos %d ejército %d edificios %d bajas %d | %s\n", (int)W.time, p, W.pl[p].age, W.pl[p].res[0], W.pl[p].res[1], W.pl[p].res[2], W.pl[p].res[3], W.pl[p].pop, world_pop_cap(p), v, m, b, W.pl[p].units_killed, ia_estado(p));
				}
			}
			if (getenv("AOEN_IA_TRAZA") && atoi(getenv("AOEN_IA_TRAZA")) > 1 && (int)W.time % 300 == 0) {
				for (int p = 0; p < np; ++p) {
					int c[E_TYPE_COUNT] = { 0 }, o[E_TYPE_COUNT] = { 0 };
					for (int i = 0; i < W.nents; ++i) { Entity *e = &W.ents[i]; if (e->alive && e->owner == p && e->state != ST_DYING) { ++c[e->type]; if (is_building(e->type) && e->progress < 1) ++o[e->type]; } }
					fprintf(stderr, "   P%d:", p);
					for (int t = 0; t < E_TYPE_COUNT; ++t) if (c[t]) fprintf(stderr, " %s=%d%s", is_building(t) ? bld_def[t].name : unit_def[t - E_VILLAGER].name, c[t], o[t] ? "(obra)" : "");
					fputc('\n', stderr);
				}
			}
			/* el mundo solo declara el final cuando cae el jugador 0 o todos sus rivales: aquí basta con un equipo */
			int team_alive[MAX_PLAYERS + 2] = { 0 }, equipos = 0;
			for (int p = 0; p < np; ++p) if (W.pl[p].alive && !team_alive[W.pl[p].team]++) ++equipos;
			if (W.time > 10 && equipos <= 1) break;
		}
	}
	int team_alive[MAX_PLAYERS + 2] = { 0 }, team_score[MAX_PLAYERS + 2] = { 0 };
	for (int p = 0; p < np; ++p) {
		int ec, mi, te;
		world_score(p, &ec, &mi, &te);
		team_score[W.pl[p].team] += ec + mi + te;
		if (W.pl[p].alive) team_alive[W.pl[p].team] = 1;
		printf("jugador %d equipo %d dif %d civ %s edades %d/%d/%d aldeanos_max %d ejercito_max %d bajas %d edificios_arrasados %d recogido %d puntos %d vivo %d\n",
			p, W.pl[p].team, W.pl[p].diff, civ_def[W.pl[p].civ].name, age_t[p][1], age_t[p][2], age_t[p][3], peak_vill[p], peak_army[p],
			W.pl[p].units_killed, W.pl[p].bld_razed, W.pl[p].gathered, ec + mi + te, W.pl[p].alive);
	}
	if (getenv("AOEN_IA_TRAZA"))
		for (int i = 0; i < W.nents; ++i) {
			Entity *e = &W.ents[i];
			if (e->alive && e->owner >= 0 && e->state != ST_DYING && e->owner < np && W.pl[e->owner].hist_n >= 0 && !is_resource(e->type) && e->owner % 2 == (team_alive[1] ? 1 : 0))
				fprintf(stderr, "queda: P%d %s en %.1f,%.1f estado %d casilla %d\n", e->owner, is_building(e->type) ? bld_def[e->type].name : unit_def[e->type - E_VILLAGER].name, e->x, e->y, e->state, W.tile[(int)e->y * W.w + (int)e->x]);
		}
	int win = team_alive[1] && !team_alive[2] ? 1 : team_alive[2] && !team_alive[1] ? 2 : 0;
	/* final por Maravilla o reliquias: W.over es 1 si gana el equipo del jugador 0 */
	const char *como = "conquista";
	if (W.over && team_alive[1] && team_alive[2]) { win = W.over == 1 ? W.pl[0].team : 3 - W.pl[0].team; como = W.setup.victory == VIC_RELICS ? "reliquias" : "maravilla"; }
	if (!W.over && !win) como = "tiempo";
	if (getenv("AOEN_IA_CANON_IA")) for (int p = 0; p < np; ++p) printf("canon ia: jugador %d dif %d castillos=%d polvora=%d bombardas=%d galeones=%d oro_recogido=%d\n", p, W.pl[p].diff, canon_max[p][0], canon_max[p][3], canon_max[p][1], canon_max[p][2], W.pl[p].gathered_k[RES_GOLD]);
	if (getenv("AOEN_IA_FFA"))
		for (int p = 0; p < np; ++p) for (int q = p + 1; q < np; ++q) if (W.pl[p].dipl[q] != DIPL_ENEMY) printf("diplomacia %d-%d: %s\n", p, q, dipl_name(W.pl[p].dipl[q]));
	for (int p = 0; p < np; ++p) printf("recursos jugador %d: %d %d %d %d\n", p + 1, W.pl[p].res[0], W.pl[p].res[1], W.pl[p].res[2], W.pl[p].res[3]);
	printf("terreno malas=%ld comprobaciones=%ld\n", terreno_malas, terreno_comprobaciones);
	printf("fin over=%d ganadores=%#x alianza01=%s\n", W.over, W.ganadores, dipl_name(W.pl[0].dipl[1]));
	if (suma) printf("suma final t=%.0f %08x hilos=%d\n", W.time, world_suma(), hilos_n());
	hilos_parar();
	printf("resultado ganador=%d tiempo=%d ganador_puntos=%d como=%s\n", win, (int)W.time, team_score[1] >= team_score[2] ? 1 : 2, como);
	return 0;
}
