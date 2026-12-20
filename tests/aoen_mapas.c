/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Arnés de h638 (D644) para el anfitrión: mapas del editor de AoEN, sin ventana y sin datos del juego original.
 * Hace un mapa con el editor (lago, bosque, oro, peces, caballos y tres inicios), lo guarda, lo vuelve a abrir y juega una partida
 * en él; luego prueba lo que añadió el editor de escenarios: mapa de partida hecho con el generador, nombre, deshacer, pinceles de
 * bosque y de costa, formato versión 2 (jugadores y unidades con dueño) y la lectura de la versión 1. Imprime líneas «clave=valor»
 * (con una palabra delante cuando la línea necesita prefijo) que lee tests/h638_aoen_mapas.py. */
#include "../userland/juegos/aoen/game.h"

static int prueba_escenarios(const char *base);
static int contar(EntType t, int dueno) {
	int n = 0;
	for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive && W.ents[i].type == t && (dueno == -2 || W.ents[i].owner == dueno)) ++n;
	return n;
}

static unsigned suma_terreno(void) {
	unsigned h = 2166136261u;
	for (int i = 0; i < W.w * W.h; ++i) h = (h ^ W.tile[i]) * 16777619u;
	return h;
}
static int contar_agua(int honda) {
	int n = 0;
	for (int i = 0; i < W.w * W.h; ++i) n += honda ? W.tile[i] == TILE_DEEP : W.tile[i] >= TILE_WATER;
	return n;
}
static int con_dueno(void) {
	int n = 0;
	for (int i = 0; i < W.nents; ++i) n += W.ents[i].alive && W.ents[i].owner >= 0;
	return n;
}
static void v1_desde_v2(const char *v2, const char *v1) {   /* reescribe un mapa guardado como el de la versión 1 (sin escenario ni dueños) */
	FILE *f = fopen(v2, "rb");
	fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
	unsigned char *b = (unsigned char *)malloc((size_t)n);
	fread(b, 1, (size_t)n, f); fclose(f);
	MapaCab c; memcpy(&c, b, sizeof c);
	MapaEsc e; memcpy(&e, b + sizeof c, sizeof e);
	long cuerpo = 2L * c.w * c.h + 12L * c.nobj;   /* terreno, variantes y objetos sin dueño (MapaObj ocupa 12) */
	c.version = 1;
	f = fopen(v1, "wb");
	fwrite(&c, 1, sizeof c, f); fwrite(b + sizeof c + sizeof e, 1, (size_t)cuerpo, f); fclose(f);
	free(b);
}

/* lo del editor de escenarios (D644 ampliada) */
static int prueba_escenarios(const char *base) {
	char ruta[1024], ruta2[1024];
	snprintf(ruta, sizeof ruta, "%s.gen", base);
	snprintf(ruta2, sizeof ruta2, "%s.esc", base);
	MapaCab c;
	EdDatos d;

	/* 1. mapa de partida hecho con el generador: terreno y recursos sí, jugadores no, sus posiciones pasan a ser inicios */
	int g1 = mapa_generado_base(100, 2, 4, 7, &d);
	unsigned t1 = suma_terreno();
	int tc1 = contar(E_TOWN_CENTER, -2), aldeanos1 = contar(E_VILLAGER, -2);
	printf("generado ok=%d lado=%d inicios=%d dueno=%d centros=%d aldeanos=%d arboles=%d oro=%d agua=%d\n", g1, W.w, d.nini, con_dueno(), tc1, aldeanos1, contar(E_TREE, -2) > 100, contar(E_GOLD, -2) > 0, contar_agua(0) > 0);
	int lejos = 1;
	for (int p = 0; p < d.nini; ++p) for (int q = p + 1; q < d.nini; ++q) if (abs(d.ini[p][0] - d.ini[q][0]) + abs(d.ini[p][1] - d.ini[q][1]) < 20) lejos = 0;
	int en_tierra = 1;
	for (int p = 0; p < d.nini; ++p) en_tierra &= W.tile[d.ini[p][1] * W.w + d.ini[p][0]] < TILE_WATER;
	printf("generado separados=%d en_tierra=%d\n", lejos, en_tierra);
	int g1b = mapa_generado_base(100, 2, 4, 7, &d);
	printf("generado igual=%d\n", g1b && suma_terreno() == t1);
	int g2 = mapa_generado_base(100, 3, 4, 8, &d);
	printf("generado otro=%d\n", g2 && suma_terreno() != t1);
	mapa_generado_base(100, 2, 4, 7, &d);
	int ini0[2] = { d.ini[0][0], d.ini[0][1] }, ar = contar(E_TREE, -2);
	printf("generado guardar=%d\n", mapa_guardar(ruta, "Base", (const int (*)[2])d.ini, d.nini, &d.esc));
	world_free();
	MapaEsc e0;
	int ab = mapa_editar_abrir(ruta, &c, &e0);
	printf("generado abrir=%d inicios=%d ini0=%d arboles=%d\n", ab, c.ninicios, c.ini[0][0] == ini0[0] && c.ini[0][1] == ini0[1], contar(E_TREE, -2) == ar);
	world_free();

	/* 2. el nombre se escribe con el teclado (solo ASCII imprimible) y se guarda con el mapa */
	char nom[32] = "";
	ed_nombre_texto(nom, sizeof nom, "Isla");
	ed_nombre_texto(nom, sizeof nom, "\xc3\xb1Oro\t");
	ed_nombre_borrar(nom);
	printf("nombre texto=%s\n", nom);
	char largo[32] = "";
	for (int k = 0; k < 10; ++k) ed_nombre_texto(largo, sizeof largo, "0123456789");
	printf("nombre largo=%d\n", (int)strlen(largo));
	mapa_editar_nuevo(80, 0);
	int ini2[2][2] = { { 20, 20 }, { 60, 60 } };
	mapa_guardar(ruta2, nom, (const int (*)[2])ini2, 2, NULL);
	world_free();
	mapa_editar_abrir(ruta2, &c, NULL);
	printf("nombre guardado=%s\n", c.nombre);
	world_free();

	/* 3. deshacer: un trazo es un paso; restaura terreno, objetos, inicios y datos de jugadores; 24 pasos como mínimo */
	mapa_editar_nuevo(80, 0);
	memset(&d, 0, sizeof d); mapa_esc_defecto(&d.esc);
	ed_deshacer_vaciar();
	d.nini = 1; d.ini[0][0] = 20; d.ini[0][1] = 20;
	ed_deshacer_guardar(&d);   /* estado A */
	unsigned ta = suma_terreno();
	for (int x = 30; x < 40; ++x) { W.tile[40 * W.w + x] = TILE_DEEP; ent_poner(E_TREE, (float)x, 10.0f); }
	d.nini = 2; d.ini[1][0] = 60; d.ini[1][1] = 60; d.esc.jug[1].civ = 4;
	ed_deshacer_guardar(&d);   /* estado B */
	unsigned tb = suma_terreno();
	int arb_b = contar(E_TREE, -2);
	ent_quitar(0); W.tile[0] = TILE_WATER; d.nini = 1;
	EdDatos r;
	int u1 = ed_deshacer(&r);
	printf("deshacerb ok=%d terreno=%d arboles=%d inicios=%d civ=%d\n", u1, suma_terreno() == tb, contar(E_TREE, -2) == arb_b, r.nini, r.esc.jug[1].civ);
	int u2 = ed_deshacer(&r);
	printf("deshacera ok=%d terreno=%d arboles=%d inicios=%d civ=%d\n", u2, suma_terreno() == ta, contar(E_TREE, -2), r.nini, r.esc.jug[1].civ);
	printf("deshacer vacio=%d\n", ed_deshacer(&r));
	for (int k = 0; k < 30; ++k) { W.tile[k] = (k & 1) ? TILE_WATER : TILE_GRASS; ed_deshacer_guardar(&d); }
	int pasos = 0;
	while (ed_deshacer(&r)) ++pasos;
	printf("deshacer pila=%d\n", pasos);
	world_free();

	/* 4. pinceles: el bosque deja claros y cambia de un trazo a otro; la costa pone agua poco honda donde el agua honda toca tierra */
	mapa_editar_nuevo(80, 0);
	int p1 = mapa_pincel_bosque(40, 40, 9, 1), area = 0;
	for (int dy = -9; dy <= 9; ++dy) for (int dx = -9; dx <= 9; ++dx) area += dx * dx + dy * dy <= 9 * 9 + 9;
	int p2 = mapa_pincel_bosque(40, 40, 9, 1);
	int claros = 0;
	for (int y = 31; y <= 49; y += 3) for (int x = 31; x <= 49; x += 3) if (W.block[y * W.w + x] == 0) ++claros;
	int p3 = mapa_pincel_bosque(10, 70, 9, 2);
	printf("bosque puestos=%d area=%d repetido=%d claros=%d otro=%d\n", p1, area, p2, claros > 0, p3 != p1);
	world_free();
	mapa_editar_nuevo(80, 0);
	for (int y = 20; y < 50; ++y) for (int x = 20; x < 60; ++x) W.tile[y * W.w + x] = TILE_DEEP;   /* lago hondo 40x30 en tierra */
	int hondas0 = contar_agua(1), cambio = 0;
	for (int y = 20; y < 50; y += 3) for (int x = 20; x < 60; x += 3) cambio += mapa_pincel_costa(x, y, 4);
	int junto = 0;
	for (int y = 1; y < W.h - 1; ++y) for (int x = 1; x < W.w - 1; ++x) {
		if (W.tile[y * W.w + x] != TILE_DEEP) continue;
		for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) if (y + dy >= 0 && x + dx >= 0 && y + dy < W.h && x + dx < W.w && W.tile[(y + dy) * W.w + x + dx] < TILE_WATER) ++junto;
	}
	printf("costa cambio=%d hondas=%d queda_hondo=%d honda_junto_a_tierra=%d\n", cambio > 0, contar_agua(1) < hondas0, contar_agua(1) > 0, junto);
	world_free();

	/* 5. escenario (versión 2): el jugador 2 trae sus unidades y edificios, civilización, edad y recursos; el 1 usa el inicio estándar */
	mapa_editar_nuevo(80, 0);
	for (int y = 50; y < 56; ++y) for (int x = 45; x < 55; ++x) W.tile[y * W.w + x] = TILE_WATER;
	for (int p = 0; p < MAX_PLAYERS; ++p) W.pl[p].civ = 0;
	memset(&d, 0, sizeof d); mapa_esc_defecto(&d.esc);
	d.nini = 2; d.ini[0][0] = 20; d.ini[0][1] = 20; d.ini[1][0] = 60; d.ini[1][1] = 60;
	d.esc.jug[1].civ = 3; d.esc.jug[1].edad = 2; d.esc.jug[1].res[RES_WOOD] = 777;
	W.pl[1].civ = 3;
	int v1 = 0;
	for (int k = 0; k < 3; ++k) v1 += ent_poner_dueno(E_VILLAGER, 1, 58.5f + k, 64.5f, 1) >= 0;
	int cuartel = ent_poner_dueno(E_BARRACKS, 1, 62.5f, 64.5f, 1) >= 0;
	int muro = ent_poner_dueno(E_WALL, 1, 66.5f, 64.5f, 1) >= 0;
	int en_agua = ent_poner_dueno(E_BARRACKS, 1, 50.5f, 52.5f, 1) >= 0;       /* no cabe: agua */
	int barco = ent_poner_dueno(E_FISHBOAT, 1, 50.5f, 52.5f, 1) >= 0;       /* un barco sí cabe en el agua */
	int barco_tierra = ent_poner_dueno(E_FISHBOAT, 1, 10.5f, 10.5f, 1) >= 0;   /* y en tierra no */
	int caballo = ent_poner_dueno(E_HORSE, 1, 10.5f, 10.5f, 1) >= 0;           /* los animales salvajes no son de nadie */
	printf("escenario puestas aldeanos=%d cuartel=%d muro=%d en_agua=%d barco=%d barco_tierra=%d caballo=%d\n", v1, cuartel, muro, en_agua, barco, barco_tierra, caballo);
	printf("escenario guardar=%d\n", mapa_guardar(ruta2, "Escenario", (const int (*)[2])d.ini, 2, &d.esc));
	world_free();
	MapaEsc e1;
	int ab2 = mapa_editar_abrir(ruta2, &c, &e1);
	printf("escenario abrir=%d civ=%d edad=%d madera=%d comida=%d dueno=%d nent=%d\n", ab2, e1.jug[1].civ, e1.jug[1].edad, e1.jug[1].res[RES_WOOD], e1.jug[1].res[RES_FOOD], con_dueno(), e1.nent);
	world_free();
	Setup s;
	memset(&s, 0, sizeof s);
	s.width = s.height = 150; s.seed = 3; s.players = 4; s.popcap = 75; s.villagers = 4;
	for (int i = 0; i < MAX_PLAYERS; ++i) { s.civ[i] = 1; s.team[i] = i + 1; s.ai_diff[i] = 1; }
	s.start_res[RES_WOOD] = 100; s.start_res[RES_FOOD] = 50;
	snprintf(mapa_propio, sizeof mapa_propio, "%s", ruta2);
	world_new(&s);
	mapa_propio[0] = 0;
	int tc0 = 0, tc1b = 0, ald0 = 0, ald1 = 0, cuartel1 = 0, muros1 = 0, barcos1 = 0;
	for (int i = 0; i < W.nents; ++i) {
		const Entity *e = &W.ents[i];
		if (!e->alive) continue;
		tc0 += e->type == E_TOWN_CENTER && e->owner == 0; tc1b += e->type == E_TOWN_CENTER && e->owner == 1;
		ald0 += e->type == E_VILLAGER && e->owner == 0; ald1 += e->type == E_VILLAGER && e->owner == 1;
		cuartel1 += e->type == E_BARRACKS && e->owner == 1 && e->progress >= 1; muros1 += e->type == E_WALL && e->owner == 1; barcos1 += e->type == E_FISHBOAT && e->owner == 1;
	}
	printf("juego jugadores=%d tc0=%d tc1=%d aldeanos0=%d aldeanos1=%d cuartel=%d muros=%d barcos=%d\n", W.setup.players, tc0, tc1b, ald0, ald1, cuartel1, muros1, barcos1);
	printf("juego civ0=%d civ1=%d edad0=%d edad1=%d madera0=%d madera1=%d comida1=%d\n", W.pl[0].civ, W.pl[1].civ, W.pl[0].age, W.pl[1].age,
	       W.pl[0].res[RES_WOOD] - civ_def[1].start_wood, W.pl[1].res[RES_WOOD] - civ_def[3].start_wood, W.pl[1].res[RES_FOOD] - civ_def[3].start_food);
	for (int k = 0; k < 30 * 5; ++k) world_update(1.0f / 30);
	printf("juego sigue=%d\n", W.nents > 0 && !W.over);
	world_free();

	/* 6. la versión 1 se sigue leyendo: sin escenario ni dueños, con el inicio estándar */
	v1_desde_v2(ruta2, ruta);
	int ab3 = mapa_editar_abrir(ruta, &c, &e1);
	printf("v1 abrir=%d version=%d civ=%d madera=%d dueno=%d nombre=%s\n", ab3, c.version, e1.jug[1].civ, e1.jug[1].res[RES_WOOD], con_dueno(), c.nombre);
	world_free();
	snprintf(mapa_propio, sizeof mapa_propio, "%s", ruta);
	world_new(&s);
	mapa_propio[0] = 0;
	printf("v1 juego jugadores=%d centros=%d aldeanos=%d civ1=%d\n", W.setup.players, contar(E_TOWN_CENTER, -2), contar(E_VILLAGER, -2), W.pl[1].civ);
	world_free();
	return 0;
}

int main(int argc, char **argv) {
	const char *ruta = argc > 1 ? argv[1] : "mapa_prueba.aoenmap";
	if (!mapa_editar_nuevo(80, 0)) { printf("nuevo=0\n"); return 1; }
	for (int y = 30; y < 45; ++y) for (int x = 30; x < 50; ++x) W.tile[y * W.w + x] = y < 33 || y > 41 ? TILE_WATER : TILE_DEEP;
	for (int x = 10; x < 20; ++x) ent_poner(E_TREE, (float)x, 26.0f);   /* bosque a 8 casillas del inicio 1 */
	ent_poner(E_GOLD, 40.0f, 60.0f); ent_poner(E_GOLD, 41.0f, 60.0f);
	ent_poner(E_FISH, 35.0f, 31.0f);
	int encima_agua = ent_poner(E_TREE, 35.0f, 31.0f);   /* ocupado: no se pone */
	ent_poner(E_HORSE, 50.5f, 60.5f);
	ent_poner(E_TREE, 20.0f, 20.0f);   /* junto al inicio 1: la partida lo despeja */
	int ini[3][2] = { { 18, 18 }, { 62, 62 }, { 62, 18 } };
	printf("guardar=%d ocupado=%d\n", mapa_guardar(ruta, "Lago", (const int (*)[2])ini, 3, NULL), encima_agua < 0);
	world_free();

	MapaCab c;
	int ab = mapa_editar_abrir(ruta, &c, NULL);
	int agua = 0;
	for (int i = 0; i < W.w * W.h; ++i) agua += W.tile[i] >= TILE_WATER;
	printf("abrir=%d nombre=%s lado=%d inicios=%d agua=%d arboles=%d oro=%d peces=%d caballos=%d\n", ab, c.nombre, c.w, c.ninicios, agua,
	       contar(E_TREE, -2), contar(E_GOLD, -2), contar(E_FISH, -2), contar(E_HORSE, -2));
	world_free();

	Setup s;
	memset(&s, 0, sizeof s);
	s.width = s.height = 150; s.seed = 7; s.players = 4; s.popcap = 75; s.villagers = 4;
	for (int i = 0; i < MAX_PLAYERS; ++i) { s.civ[i] = 1; s.team[i] = i + 1; s.ai_diff[i] = 1; }
	snprintf(mapa_propio, sizeof mapa_propio, "%s", ruta);
	world_new(&s);
	mapa_propio[0] = 0;
	int tc_ok = 1;
	for (int i = 0; i < W.nents; ++i) {
		Entity *e = &W.ents[i];
		if (!e->alive || e->type != E_TOWN_CENTER) continue;
		if (fabsf(e->x - ini[e->owner][0] - 0.5f) > 1.5f || fabsf(e->y - ini[e->owner][1] - 0.5f) > 1.5f) tc_ok = 0;
	}
	printf("partida lado=%d jugadores=%d centros=%d centros_en_inicio=%d aldeanos=%d arboles=%d oro=%d tipo=%d\n", W.w, W.setup.players,
	       contar(E_TOWN_CENTER, -2), tc_ok, contar(E_VILLAGER, -2), contar(E_TREE, -2), contar(E_GOLD, -2), W.setup.map_kind);
	for (int p = 0; p < W.setup.players; ++p) W.pl[p].ai = 1;
	for (int k = 0; k < 30 * 120; ++k) world_update(1.0f / 30);
	printf("minuto aldeanos=%d recogido=%d\n", contar(E_VILLAGER, -2), W.pl[0].gathered + W.pl[1].gathered + W.pl[2].gathered);
	return prueba_escenarios(ruta);
}
