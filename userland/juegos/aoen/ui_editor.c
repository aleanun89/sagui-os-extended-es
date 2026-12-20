/* SPDX-License-Identifier: GPL-3.0-or-later */
/* AoEN, copyright de su autor (el mantenedor de SaguiOS-Extended); GPL v3 o posterior. Port a SaguiOS: D382. */
/* Editor de mapas y escenarios (D644): se pinta el terreno (hierba, arena, agua y agua honda, con pinceles de bosque y de costa), se
 * ponen recursos (árboles, oro, piedra, bayas, peces, perlas, reliquias), animales y los inicios de los jugadores (hasta 12), y se
 * guarda en una de las 12 ranuras de mapas. Cuatro pestañas, al estilo del editor de escenarios de los juegos del género: Terreno,
 * Recursos, Jugadores (civilización, edad y recursos iniciales de cada uno) y Unidades (unidades y edificios de cada jugador, ya
 * hechos). Se puede partir de un mapa del generador, ponerle nombre y deshacer (Ctrl+Z, 24 pasos).
 * El mapa se juega desde la configuración de la partida («Tipo»: los mapas editados van tras los generados) o con «Jugar».
 * Ratón: clic o arrastre pinta; rueda acerca; flechas, WASD y los bordes mueven la cámara. Táctil: un dedo pinta, dos mueven
 * y acercan. */
#include "interfaz.h"
#include "config.h"

enum {
	H_HIERBA, H_ARENA, H_AGUA, H_HONDA,
	H_ARBOL, H_ORO, H_PIEDRA, H_BAYAS, H_PECES, H_PERLAS, H_RELIQUIA, H_CABALLOS, H_ELEFANTE, H_INICIO, H_BORRAR,
	H_BOSQUE, H_COSTA, H_UNIDAD,   /* van al final para no mover los números del guion de pruebas */
	H_N
};
enum { P_TERRENO, P_RECURSOS, P_JUGADORES, P_UNIDADES, P_N };
static const char *k_pest[P_N] = { "Terreno", "Recursos", "Jugadores", "Unidades" };
static const char *k_nombre[H_N] = { "Hierba", "Arena", "Agua", "Hondo", "Árbol", "Oro", "Piedra", "Bayas", "Peces", "Perlas", "Reliquia", "Caballos", "Elefante", "Inicio", "Borrar", "Bosque", "Costa", "Unidad" };
static const char *k_ayuda[H_N] = {
	"Tierra con hierba: se anda y se construye.", "Tierra de arena: se anda y se construye.", "Agua poco honda: navegable; los aldeanos pescan desde la orilla.",
	"Agua honda: solo para barcos.", "Bosque: madera. Con pincel grande pone árboles sueltos (3 de cada 4 casillas).", "Mina de oro (400 por casilla).",
	"Cantera de piedra (250 por casilla).", "Arbustos de bayas (200 de comida).", "Peces (300 de comida), en el agua.", "Banco de perlas: oro que solo sacan los barcos de pesca.",
	"Reliquia: con la victoria por reliquias hay que llevarlas al templo.", "Manada de tres caballos para cazar.", "Elefante salvaje: mucha comida, pero se defiende.",
	"Inicio de un jugador (hasta 12): clic en vacío lo añade, cerca de uno lo quita (con sus unidades y edificios). El centro urbano despeja 3 casillas alrededor.",
	"Quita lo que haya bajo el pincel: recursos y animales (en Terreno y Recursos), inicios, o unidades y edificios de los jugadores (en Unidades).",
	"Bosque natural: árboles con claros y densidad distinta en cada trazo.", "Costa: el agua honda a menos de tres casillas de tierra pasa a poco honda (orillas para pescar y atracar).",
	"Pone la unidad o el edificio elegido para el jugador elegido, ya hecho y sin coste. Las murallas se arrastran.",
};
static const char *k_tipos_gen[6] = { "Aleatorio", "Islas", "Continentes", "Costero", "Interior", "Tierras altas" };
static const int k_pinceles[4] = { 0, 1, 2, 4 };   /* radio: 1x1, 3x3, 5x5 y 9x9 */
static const int k_lados[6] = { 48, 72, 100, 150, 200, 260 };
static const int k_recs[] = { -1, 0, 50, 100, 200, 500, 1000, 2000, 5000, 10000 };   /* recursos iniciales: -1 = los de la configuración */
static const int k_orden_rec[4] = { RES_FOOD, RES_WOOD, RES_GOLD, RES_STONE };
static const char *k_nom_rec[4] = { "Comida", "Madera", "Oro", "Piedra" };

static int herr = H_HIERBA, pincel = 1, ranura = 1, sucio, salir_aviso, pest;
static EdDatos ed;           /* inicios y datos de los jugadores del escenario (el terreno y los objetos están en W) */
static char nombre[32];
static int nombre_foco;      /* el nombre del mapa se está escribiendo */
static int dialogo;          /* 0 ninguno, 1 nuevo, 2 abrir, 3 guardar */
static int nuevo_lado = 2, nuevo_fondo, nuevo_tipo, nuevo_jug = 4, nuevo_semilla = 1;
static int jsel;             /* jugador elegido en Jugadores y Unidades (0..nini-1) */
static int tipo_u;           /* índice en la lista de tipos de Unidades */
static EntType tipos_u[64]; static int ntipos_u;
static int trazo, trazo_guardado, cambios, cambios_ini; static unsigned trazo_sem;
static char aviso_txt[160]; static Uint32 aviso_t;
static Uint32 t_pulsa;
static int ult_x = -1, ult_y = -1;

static void avisar(const char *s) { snprintf(aviso_txt, sizeof aviso_txt, "%s", s); aviso_t = SDL_GetTicks(); }

/* ---------- cambios y deshacer ---------- */
static void tocar(void) { sucio = 1; ++cambios; }
/* un trazo de pincel (de pulsar a soltar) es un paso para deshacer: la instantánea se toma al pintar la primera casilla */
static void trazo_empezar(void) {
	if (trazo) return;
	trazo_guardado = ed_deshacer_guardar(&ed);
	trazo = 1; cambios_ini = cambios; ++trazo_sem;
}
static void trazo_fin(void) {
	if (!trazo) return;
	trazo = 0;
	if (cambios == cambios_ini && trazo_guardado) ed_deshacer_descartar();   /* no cambió nada: no es un paso */
}
/* un cambio suelto (selector de civilización, etc.): instantánea y cambio */
static void paso_suelto(void) { trazo_fin(); ed_deshacer_guardar(&ed); tocar(); }
static void sincronizar_civs(void) { for (int p = 0; p < MAX_PLAYERS; ++p) W.pl[p].civ = ed.esc.jug[p].civ >= 0 ? ed.esc.jug[p].civ : 0; }
static void deshacer(void) {
	trazo_fin();
	EdDatos d;
	if (!ed_deshacer(&d)) { avisar("No hay nada que deshacer"); return; }
	ed = d; sincronizar_civs();
	jsel = CLAMP(jsel, 0, MAX(0, ed.nini - 1));
	tocar();
	avisar("Deshecho");
}

static void lista_tipos(void) {
	if (ntipos_u) return;
	for (int t = E_TOWN_CENTER; t <= E_ULTIMO_EDIFICIO; ++t) tipos_u[ntipos_u++] = (EntType)t;
	for (int t = E_VILLAGER; t < E_HORSE; ++t) tipos_u[ntipos_u++] = (EntType)t;
}
static const char *nombre_tipo(EntType t) { return is_building(t) ? bld_def[t].name : unit_def[t - E_VILLAGER].name; }

static void centrar(void) {
	view_center_on(W.w * 0.5f, W.h * 0.5f);
	V.zoom = default_zoom();
}

/* entra en el editor: abre la ranura 1 si existe o un mapa nuevo mediano */
void editor_abrir(void) {
	MapaCab c;
	char ruta[1200];
	dialogo = 0; sucio = 0; salir_aviso = 0; aviso_txt[0] = 0;
	if (getenv("AOEN_MAPA_ED")) ranura = CLAMP(atoi(getenv("AOEN_MAPA_ED")), 1, MAPA_RANURAS);   /* pruebas */
	mapa_ruta(ranura, ruta, sizeof ruta);
	memset(&ed, 0, sizeof ed);
	ed_deshacer_vaciar(); trazo = 0; nombre_foco = 0; jsel = 0; pest = P_TERRENO; herr = H_HIERBA; lista_tipos();
	mapa_esc_defecto(&ed.esc);
	if (mapa_editar_abrir(ruta, &c, &ed.esc)) {
		ed.nini = c.ninicios; memcpy(ed.ini, c.ini, sizeof ed.ini); snprintf(nombre, sizeof nombre, "%s", c.nombre);
	} else {
		mapa_editar_nuevo(100, 0); ed.nini = 0; snprintf(nombre, sizeof nombre, "Mapa %d", ranura);
	}
	sincronizar_civs();
	centrar();
	if (ed.nini > 0) view_center_on(ed.ini[0][0] + 0.5f, ed.ini[0][1] + 0.5f);
	app.screen = SC_EDITOR;
	AOEN_LOG("[AOEN] editor: abierto (ranura %d, %dx%d, %d inicios, %d unidades y edificios con dueño)", ranura, W.w, W.h, ed.nini, ed.esc.nent);
}

static void editor_cerrar(Screen destino) {
	trazo_fin(); ed_deshacer_vaciar(); nombre_foco = 0;
	world_free();
	dialogo = 0;
	app.screen = destino;
}

static int guardar(int r) {
	char ruta[1200];
	mapa_ruta(r, ruta, sizeof ruta);
	trazo_fin();
	if (!nombre[0]) snprintf(nombre, sizeof nombre, "Mapa %d", r);
	if (!mapa_guardar(ruta, nombre, (const int (*)[2])ed.ini, ed.nini, &ed.esc)) { avisar("No se pudo guardar el mapa"); return 0; }
	ranura = r; sucio = 0;
	avisar("Mapa guardado");
	return 1;
}

/* ---------- pintar ---------- */

static int es_agua(int x, int y) { return W.tile[y * W.w + x] >= TILE_WATER; }

/* quita lo que hay en la casilla: sin dueño (recursos y animales; con todo=0 solo lo que no encaja con el terreno) o, con duenos, las
 * unidades y edificios de los jugadores (un edificio, si la casilla cae en su huella). Devuelve cuántos quitó */
static int quitar_en(int x, int y, int todo, int duenos) {
	int n = 0;
	for (int i = 0; i < W.nents; ++i) {
		Entity *e = &W.ents[i];
		if (!e->alive) continue;
		if (duenos) {
			if (e->owner < 0) continue;
			int dentro = is_building(e->type) ? x >= e->bx && x < e->bx + e->size && y >= e->by && y < e->by + e->size : (int)floorf(e->x) == x && (int)floorf(e->y) == y;
			if (dentro) { ent_quitar(i); ++n; }
			continue;
		}
		if (e->owner >= 0) continue;
		if ((int)floorf(e->x) != x || (int)floorf(e->y) != y) continue;
		int de_agua = e->type == E_FISH || e->type == E_PEARL;
		if (todo || de_agua != es_agua(x, y) || (e->type == E_PEARL && W.tile[y * W.w + x] != TILE_DEEP && W.tile[y * W.w + x] != TILE_WATER)) { ent_quitar(i); ++n; }
	}
	return n;
}

/* al cambiar el terreno de una casilla, lo de los jugadores que ya no encaja (edificios en el agua, barcos en tierra...) se quita */
static void limpiar_duenos(int x, int y) {
	for (int i = 0; i < W.nents; ++i) {
		Entity *e = &W.ents[i];
		if (!e->alive || e->owner < 0) continue;
		if (is_building(e->type)) {
			if (x >= e->bx && x < e->bx + e->size && y >= e->by && y < e->by + e->size && es_agua(x, y)) ent_quitar(i);
		} else if ((int)floorf(e->x) == x && (int)floorf(e->y) == y && (es_agua(x, y) != 0) != (is_naval(e->type) != 0)) ent_quitar(i);
	}
}

static void poner_en(int x, int y, int primera) {
	if (x < 0 || y < 0 || x >= W.w || y >= W.h) return;
	int i = y * W.w + x;
	switch (herr) {
	case H_HIERBA: case H_ARENA: case H_AGUA: case H_HONDA: {
		static const u8 tk[4] = { TILE_GRASS, TILE_DESERT, TILE_WATER, TILE_DEEP };
		if (W.tile[i] != tk[herr]) { W.tile[i] = tk[herr]; W.variant[i] = (u8)(rand() % 9); quitar_en(x, y, 0, 0); limpiar_duenos(x, y); tocar(); }
		break;
	}
	case H_ARBOL: case H_ORO: case H_PIEDRA: case H_BAYAS:
		if (es_agua(x, y) || W.block[i]) break;
		if (herr == H_ARBOL && pincel > 0 && rand() % 4 == 0) break;
		{
			static const EntType t[4] = { E_TREE, E_GOLD, E_STONE, E_BERRIES };
			if (ent_poner(t[herr - H_ARBOL], (float)x, (float)y) >= 0) tocar();
		}
		break;
	case H_PECES: case H_PERLAS:
		if (!es_agua(x, y) || W.block[i]) break;
		if (ent_poner(herr == H_PECES ? E_FISH : E_PEARL, (float)x, (float)y) >= 0) tocar();
		break;
	case H_RELIQUIA:
		if (primera && !es_agua(x, y) && !W.block[i] && ent_poner(E_RELIC, (float)x, (float)y) >= 0) tocar();
		break;
	case H_CABALLOS: case H_ELEFANTE:
		if (!primera || es_agua(x, y) || W.block[i]) break;
		if (herr == H_ELEFANTE) ent_poner(E_ELEPHANT, x + 0.5f, y + 0.5f);
		else for (int k = 0; k < 3; ++k) ent_poner(E_HORSE, x + 0.3f + k * 0.8f, y + 0.4f + (k % 2) * 0.8f);
		tocar();
		break;
	case H_BORRAR:
		if (pest == P_UNIDADES) { if (quitar_en(x, y, 1, 1)) tocar(); break; }
		if (quitar_en(x, y, 1, 0)) tocar();
		for (int p = 0; p < ed.nini; ++p)
			if (ed.ini[p][0] == x && ed.ini[p][1] == y) { ed_quitar_inicio(&ed, p); tocar(); break; }
		break;
	case H_UNIDAD: {
		EntType t = tipos_u[CLAMP(tipo_u, 0, ntipos_u - 1)];
		if (!primera && t != E_WALL) break;   /* una unidad o un edificio por clic; las murallas, por casilla al arrastrar */
		if (ed.nini < 1) { if (primera) avisar("Pon primero los inicios de los jugadores (pestaña Jugadores)"); break; }
		if (ent_poner_dueno(t, jsel, x + 0.5f, y + 0.5f, 1) >= 0) tocar();
		else if (primera) avisar(is_building(t) ? "El edificio no cabe ahí (tierra libre; el muelle, en la orilla)" : "Ahí no puede estar esa unidad (los barcos, en el agua)");
		break;
	}
	}
}

static void inicio_en(int x, int y) {
	for (int p = 0; p < ed.nini; ++p)
		if (abs(ed.ini[p][0] - x) <= 3 && abs(ed.ini[p][1] - y) <= 3) {
			ed_quitar_inicio(&ed, p); jsel = CLAMP(jsel, 0, MAX(0, ed.nini - 1)); tocar();
			return;
		}
	if (ed.nini >= MAX_PLAYERS) { avisar("Ya hay 12 inicios: quita uno antes de poner otro"); return; }
	if (x < 3 || y < 3 || x > W.w - 4 || y > W.h - 4) { avisar("Demasiado cerca del borde del mapa"); return; }
	if (es_agua(x, y)) { avisar("Los inicios van en tierra"); return; }
	ed.ini[ed.nini][0] = x; ed.ini[ed.nini][1] = y; ++ed.nini; tocar();
}

static int radio_pincel(void) { return herr == H_INICIO || herr == H_UNIDAD ? 0 : (herr >= H_RELIQUIA && herr <= H_ELEFANTE) ? 0 : k_pinceles[pincel]; }

static void pintar(int tx, int ty, int primera) {
	if (herr == H_INICIO) { if (primera) inicio_en(tx, ty); return; }
	if (herr == H_BOSQUE) { if (mapa_pincel_bosque(tx, ty, k_pinceles[pincel], trazo_sem) > 0) tocar(); return; }
	if (herr == H_COSTA) { if (mapa_pincel_costa(tx, ty, MAX(1, k_pinceles[pincel])) > 0) tocar(); return; }
	int r = radio_pincel();
	for (int y = ty - r; y <= ty + r; ++y)
		for (int x = tx - r; x <= tx + r; ++x)
			if (r < 2 || (x - tx) * (x - tx) + (y - ty) * (y - ty) <= r * r + r) poner_en(x, y, primera);
}

static int en_mapa_ui(void) {   /* el ratón está sobre el mapa (no sobre las barras ni un diálogo) */
	int ly = in.my / app.us;
	return !dialogo && ly >= ED_TOP && ly < gfx_real_h() / app.us - ED_BOT;
}

/* antes de dibujar el mundo: cámara y pintura (coordenadas reales) */
void editor_entrada(float dt) {
	int sw = gfx_real_w(), sh = gfx_real_h();
	float sp = 700.0f * dt / V.zoom;
	int dx = 0, dy = 0;
	if (!dialogo && !nombre_foco) {
		if (in.keys[SDL_SCANCODE_LEFT] || in.keys[SDL_SCANCODE_A]) --dx;
		if (in.keys[SDL_SCANCODE_RIGHT] || in.keys[SDL_SCANCODE_D]) ++dx;
		if (in.keys[SDL_SCANCODE_UP] || in.keys[SDL_SCANCODE_W]) --dy;
		if (in.keys[SDL_SCANCODE_DOWN] || in.keys[SDL_SCANCODE_S]) ++dy;
	}
#ifndef __ANDROID__
	if (in.mouse_seen && in.foco && !dialogo) {
		if (in.mx <= 2) --dx; else if (in.mx >= sw - 3) ++dx;
		if (in.my <= 2) --dy; else if (in.my >= sh - 3) ++dy;
	}
#endif
	V.cx += CLAMP(dx, -1, 1) * sp;
	V.cy += CLAMP(dy, -1, 1) * sp;
	if (in.wheel && en_mapa_ui()) {
		float wx, wy, px, py;
		screen_to_world(in.mx, in.my, &wx, &wy);
		V.zoom = CLAMP(V.zoom * powf(1.12f, (float)in.wheel), 0.3f, 2.5f);
		view_proj(wx, wy, &px, &py);
		V.cx = px - (in.mx - sw * 0.5f) / V.zoom;
		V.cy = py - (in.my - sh * 0.5f) / V.zoom;
	}
	view_clamp();

	if (trazo && !in.mdown && !in.mclick) trazo_fin();   /* soltó fuera del mapa */
	/* pintura: al pulsar, mientras se arrastra (pasado un instante, para que el segundo dedo de un gesto no pinte) y al soltar */
	if (in.mpressed) { t_pulsa = SDL_GetTicks(); ult_x = ult_y = -1; }
	if (!en_mapa_ui()) { if (!in.mdown) ult_x = ult_y = -1; return; }
	float wx, wy;
	screen_to_world(in.mx, in.my, &wx, &wy);
	int tx = (int)floorf(wx), ty = (int)floorf(wy);
	if (tx < 0 || ty < 0 || tx >= W.w || ty >= W.h) return;
	int arrastre = in.mdown && SDL_GetTicks() - t_pulsa >= 90;
	if (arrastre || in.mclick) {
		int primera = ult_x < 0;
		if (primera) trazo_empezar();
		if (tx != ult_x || ty != ult_y) pintar(tx, ty, primera);
		ult_x = tx; ult_y = ty;
		if (in.mclick) { ult_x = ult_y = -1; trazo_fin(); }
	}
}

/* marcas sobre el mundo (coordenadas reales): inicios y contorno del pincel */
void editor_mundo(void) {
	for (int p = 0; p < ed.nini; ++p) {
		int sx, sy;
		view_to_screen(ed.ini[p][0] + 0.5f, ed.ini[p][1] + 0.5f, &sx, &sy);
		int r = (int)(26 * V.zoom) + 6;
		u32 c = col_player[p % MAX_PLAYERS];
		gfx_ellipse(sx, sy, r, r / 2, c, 110);
		gfx_ellipse(sx, sy, r / 3 + 2, r / 6 + 2, c, 255);
		char b[8]; snprintf(b, sizeof b, "%d", p + 1);
		gfx_text_c(sx, sy - r / 2 - 18, b, gfx_rgb(255, 255, 255), 2);
	}
	if (en_mapa_ui() && !dialogo) {
		float wx, wy;
		screen_to_world(in.mx, in.my, &wx, &wy);
		int tx = (int)floorf(wx), ty = (int)floorf(wy);
		int r = herr == H_INICIO ? 3 : radio_pincel();
		int x0, y0, x1, y1, x2, y2, x3, y3;
		view_to_screen((float)(tx - r), (float)(ty - r), &x0, &y0);
		view_to_screen((float)(tx + r + 1), (float)(ty - r), &x1, &y1);
		view_to_screen((float)(tx + r + 1), (float)(ty + r + 1), &x2, &y2);
		view_to_screen((float)(tx - r), (float)(ty + r + 1), &x3, &y3);
		u32 c = herr == H_BORRAR ? gfx_rgb(255, 90, 70) : gfx_rgb(255, 235, 140);
		gfx_line(x0, y0, x1, y1, c); gfx_line(x1, y1, x2, y2, c); gfx_line(x2, y2, x3, y3, c); gfx_line(x3, y3, x0, y0, c);
	}
}

/* ---------- nombre del mapa ---------- */

void editor_texto(const char *t) {
	if (!nombre_foco || app.screen != SC_EDITOR) return;
	ed_nombre_texto(nombre, sizeof nombre, t);
	sucio = 1;
}
int editor_tecla(int sym) {
	if (!nombre_foco || app.screen != SC_EDITOR) return 0;
	if (sym == SDLK_BACKSPACE) { ed_nombre_borrar(nombre); sucio = 1; return 1; }
	if (sym == SDLK_RETURN || sym == SDLK_ESCAPE || sym == SDLK_KP_ENTER) { nombre_foco = 0; return 1; }
	return 0;
}
int editor_campo_activo(void) { return app.screen == SC_EDITOR && nombre_foco; }

/* ---------- interfaz (coordenadas lógicas) ---------- */

static void centrar_en_inicio(void) { if (ed.nini > 0) view_center_on(ed.ini[0][0] + 0.5f, ed.ini[0][1] + 0.5f); else centrar(); }

static void dialogo_nuevo(void) {
	int gen = nuevo_fondo == 3;
	int pw = MIN(fb.w - 20, 440), ph = gen ? 330 : 220, px = (fb.w - pw) / 2, py = (fb.h - ph) / 2, c;
	gfx_fill_a(0, 0, fb.w, fb.h, gfx_rgb(0, 0, 0), 120);
	panel(px, py, pw, ph);
	gfx_ts(px + 20, py + 14, "Mapa nuevo", COL_GOLD, 2);
	char b[64];
	snprintf(b, sizeof b, "%d x %d casillas", k_lados[nuevo_lado], k_lados[nuevo_lado]);
	gfx_ts(px + 20, py + 64, "Tamaño", COL_CREAM, 1);
	if ((c = cycler(px + 130, py + 60, pw - 150, b))) nuevo_lado = (nuevo_lado + c + 6) % 6;
	static const char *fondos[4] = { "Hierba", "Arena", "Mar (pinta tú la tierra)", "Generado" };
	gfx_ts(px + 20, py + 100, "Partir de", COL_CREAM, 1);
	if ((c = cycler(px + 130, py + 96, pw - 150, fondos[nuevo_fondo]))) nuevo_fondo = (nuevo_fondo + c + 4) % 4;
	int y = py + 136;
	if (gen) {
		gfx_ts(px + 20, y + 4, "Tipo", COL_CREAM, 1);
		if ((c = cycler(px + 130, y, pw - 150, k_tipos_gen[nuevo_tipo]))) nuevo_tipo = (nuevo_tipo + c + 6) % 6;
		y += 36;
		snprintf(b, sizeof b, "%d jugadores", nuevo_jug);
		gfx_ts(px + 20, y + 4, "Inicios", COL_CREAM, 1);
		if ((c = cycler(px + 130, y, pw - 150, b))) nuevo_jug = 2 + (nuevo_jug - 2 + c + 7) % 7;
		y += 36;
		snprintf(b, sizeof b, "%d", nuevo_semilla);
		gfx_ts(px + 20, y + 4, "Semilla", COL_CREAM, 1);
		panel_hueco(px + 130, y, pw - 150 - 100, 26);
		gfx_ts(px + 138, y + 5, b, COL_CREAM, 1);
		if (button(px + pw - 20 - 94, y, 94, 26, "Otra", 1, 1)) nuevo_semilla = (int)(SDL_GetTicks() * 2654435761u) & 0x7fffffff;
		y += 34;
		gfx_ts(px + 20, y, "Deja el terreno, los recursos y los animales; las posiciones", COL_DIM, 1);
		gfx_ts(px + 20, y + 14, "de inicio pasan a ser los inicios del editor.", COL_DIM, 1);
	} else if (sucio) gfx_ts(px + 20, y, "Lo que no guardaste se pierde.", COL_AVISO, 1);
	if (button(px + 20, py + ph - 50, (pw - 50) / 2, 34, "Crear", 1, 2)) {
		int ok;
		trazo_fin();
		if (gen) ok = mapa_generado_base(k_lados[nuevo_lado], nuevo_tipo, nuevo_jug, nuevo_semilla, &ed);
		else { ok = mapa_editar_nuevo(k_lados[nuevo_lado], nuevo_fondo); memset(&ed, 0, sizeof ed); mapa_esc_defecto(&ed.esc); }
		if (ok) {
			ed_deshacer_vaciar(); sucio = 0; jsel = 0; nombre_foco = 0; snprintf(nombre, sizeof nombre, "Mapa %d", ranura); sincronizar_civs();
			if (gen) centrar_en_inicio(); else centrar();
			dialogo = 0; avisar(gen ? "Mapa generado: ya puedes cambiarlo" : "Mapa nuevo");
		} else avisar("Sin memoria para un mapa tan grande");
	}
	if (button(px + 30 + (pw - 50) / 2, py + ph - 50, (pw - 50) / 2, 34, "Cancelar", 1, 2) || tecla(SDL_SCANCODE_ESCAPE)) dialogo = 0;
}

/* abrir o guardar: las 12 ranuras */
static void dialogo_ranuras(void) {
	static int confirmar = -1;
	int pw = MIN(fb.w - 20, 620), ph = MIN(fb.h - 20, 6 * 44 + 140), px = (fb.w - pw) / 2, py = (fb.h - ph) / 2;
	gfx_fill_a(0, 0, fb.w, fb.h, gfx_rgb(0, 0, 0), 120);
	panel(px, py, pw, ph);
	gfx_ts(px + 20, py + 14, dialogo == 2 ? "Abrir un mapa" : "Guardar el mapa", COL_GOLD, 2);
	int cw = (pw - 50) / 2, rh = MIN(40, (ph - 130) / 6 - 4);
	for (int r = 1; r <= MAPA_RANURAS; ++r) {
		int x = px + 20 + ((r - 1) % 2) * (cw + 10), y = py + 56 + ((r - 1) / 2) * (rh + 4);
		char ruta[1200], b[96];
		MapaCab c;
		mapa_ruta(r, ruta, sizeof ruta);
		int hay = mapa_cabecera(ruta, &c);
		if (hay) snprintf(b, sizeof b, "%d. %s (%d, %d inicios)", r, c.nombre, c.w, c.ninicios);
		else snprintf(b, sizeof b, "%d. (vacía)", r);
		if (confirmar == r) snprintf(b, sizeof b, "%d. ¿Sobrescribir? Pulsa otra vez", r);
		int en = dialogo == 3 || hay;
		if (button(x, y, cw, rh, b, en, 1)) {
			if (dialogo == 2) {
				if (mapa_editar_abrir(ruta, &c, &ed.esc)) {
					trazo_fin(); ed_deshacer_vaciar();
					ranura = r; ed.nini = c.ninicios; memcpy(ed.ini, c.ini, sizeof ed.ini); snprintf(nombre, sizeof nombre, "%s", c.nombre);
					sucio = 0; jsel = 0; nombre_foco = 0; sincronizar_civs(); centrar(); dialogo = 0; avisar("Mapa abierto");
				}
				else avisar("No se pudo abrir el mapa");
			} else if (hay && r != ranura && confirmar != r) confirmar = r;
			else { confirmar = -1; if (guardar(r)) dialogo = 0; }
		}
		if (r == ranura) gfx_rect(x - 2, y - 2, cw + 4, rh + 4, COL_GOLD);
	}
	if (button(px + (pw - 200) / 2, py + ph - 48, 200, 34, "Cancelar", 1, 2) || tecla(SDL_SCANCODE_ESCAPE)) { dialogo = 0; confirmar = -1; }
}

static void jugar(void) {
	if (ed.nini < 1) { avisar("Pon al menos un inicio (dos o más para jugar contra la máquina)"); return; }
	if (sucio && !guardar(ranura)) return;
	su.mapa = ranura;
	if (su.players > ed.nini) su.players = ed.nini;
	if (su.players < 2 && ed.nini >= 2) su.players = 2;
	AOEN_LOG("[AOEN] editor: a jugar el mapa %d (%d inicios)", ranura, ed.nini);
	editor_cerrar(SC_SETUP);
}

/* ¿esta herramienta pertenece a la pestaña? (al cambiar de pestaña se pasa a la primera de la nueva si no) */
static int herr_de_pest(int h, int p) {
	switch (p) {
	case P_TERRENO: return h <= H_HONDA || h == H_BOSQUE || h == H_COSTA || h == H_BORRAR;
	case P_RECURSOS: return (h >= H_ARBOL && h <= H_ELEFANTE) || h == H_BORRAR;
	case P_JUGADORES: return h == H_INICIO;
	default: return h == H_UNIDAD || h == H_BORRAR;
	}
}
static void elegir_pest(int p) {
	pest = p;
	if (!herr_de_pest(herr, p)) herr = p == P_TERRENO ? H_HIERBA : p == P_RECURSOS ? H_ARBOL : p == P_JUGADORES ? H_INICIO : H_UNIDAD;
}

static void herr_boton(int x, int y, int w, int h, int k) {
	if (button(x, y, w, h, k_nombre[k], 1, 1) && !dialogo) herr = k;
	if (herr == k) gfx_rect(x - 2, y - 2, w + 4, h + 4, COL_OK);
	if (hit(x, y, w, h)) tip_simple((Rect){ x, y, w, h }, k_nombre[k], k_ayuda[k]);
}

static void pinceles_fila(int x, int y, int w, int h) {
	static const char *pn[4] = { "1x1", "3x3", "5x5", "9x9" };
	for (int k = 0; k < 4; ++k, x += w + 4) {
		if (button(x, y, w, h, pn[k], 1, 1) && !dialogo) pincel = k;
		if (pincel == k) gfx_rect(x - 2, y - 2, w + 4, h + 4, COL_AVISO);
	}
}

/* selector del jugador del escenario (pestañas Jugadores y Unidades) */
static void selector_jugador(int x, int y, int w) {
	char b[48];
	if (ed.nini < 1) { cycler(x, y, w, "Sin inicios"); return; }
	jsel = CLAMP(jsel, 0, ed.nini - 1);
	snprintf(b, sizeof b, "Jugador %d", jsel + 1);
	int c = cycler(x, y, w, b);
	if (c && !dialogo) jsel = (jsel + c + ed.nini) % ed.nini;
	gfx_rect(x - 2, y - 2, w + 4, 30, col_player[jsel % MAX_PLAYERS]);
}

static void pestana_jugadores(int x, int by, int aw) {
	herr_boton(x, by + 38, 80, 34, H_INICIO);
	if (ed.nini < 1) { gfx_ts(x + 96, by + 46, "Pon un inicio por jugador (el 1 es el humano) y vuelve aquí a elegir su civilización, edad y recursos.", COL_AVISO, 1); return; }
	int cw = (aw - x - 96 - 8) / 3;
	selector_jugador(x + 92, by + 42, cw);
	MapaJug *j = &ed.esc.jug[jsel];
	char b[64];
	snprintf(b, sizeof b, "Civ: %s", j->civ < 0 ? "la del menú" : civ_def[j->civ].name);
	int c = cycler(x + 96 + cw, by + 42, cw, b);
	if (c && !dialogo) {
		paso_suelto();
		int idx = (j->civ + 1 + c + NUM_CIVS + 1) % (NUM_CIVS + 1);
		j->civ = idx - 1; W.pl[jsel].civ = j->civ < 0 ? 0 : j->civ;
	}
	if (hit(x + 96 + cw, by + 42, cw, 26)) tip_simple((Rect){ x + 96 + cw, by + 42, cw, 26 }, "Civilización", "La que tendrá este jugador al jugar el mapa; «la del menú» deja elegir en la configuración de la partida.");
	snprintf(b, sizeof b, "Edad: %s", age_def[j->edad].name);
	c = cycler(x + 100 + 2 * cw, by + 42, cw, b);
	if (c && !dialogo) { paso_suelto(); j->edad = (j->edad + c + AGE_COUNT) % AGE_COUNT; }
	if (hit(x + 100 + 2 * cw, by + 42, cw, 26)) tip_simple((Rect){ x + 100 + 2 * cw, by + 42, cw, 26 }, "Edad inicial", "La edad con que empieza este jugador (no se paga: las mejoras de edad se siguen investigando).");
	int rw = (aw - x - 12) / 4;
	for (int k = 0; k < 4; ++k) {
		int *v = &j->res[k_orden_rec[k]], idx = 0;
		for (int q = 0; q < (int)ARRAY_LEN(k_recs); ++q) if (k_recs[q] == *v) idx = q;
		if (*v < 0) snprintf(b, sizeof b, "%s: menú", k_nom_rec[k]); else snprintf(b, sizeof b, "%s: %d", k_nom_rec[k], *v);
		c = cycler(x + k * (rw + 4), by + 80, rw, b);
		if (c && !dialogo) { paso_suelto(); *v = k_recs[(idx + c + (int)ARRAY_LEN(k_recs)) % (int)ARRAY_LEN(k_recs)]; }
		if (hit(x + k * (rw + 4), by + 80, rw, 26)) tip_simple((Rect){ x + k * (rw + 4), by + 80, rw, 26 }, k_nom_rec[k], "Recurso inicial de este jugador (antes de la bonificación de su civilización). «menú»: el de la configuración de la partida.");
	}
}

static void pestana_unidades(int x, int by, int aw) {
	if (ed.nini < 1) { gfx_ts(x, by + 46, "Pon primero los inicios de los jugadores (pestaña Jugadores).", COL_AVISO, 1); return; }
	int w1 = MIN(170, (aw - x) / 3);
	selector_jugador(x + 2, by + 42, w1);
	tipo_u = CLAMP(tipo_u, 0, ntipos_u - 1);
	char b[64];
	snprintf(b, sizeof b, "%s", nombre_tipo(tipos_u[tipo_u]));
	int c = cycler(x + w1 + 12, by + 42, MIN(240, aw - x - w1 - 20), b);
	if (c && !dialogo) { tipo_u = (tipo_u + c + ntipos_u) % ntipos_u; herr = H_UNIDAD; }
	herr_boton(x + 2, by + 78, 90, 34, H_UNIDAD);
	herr_boton(x + 102, by + 78, 90, 34, H_BORRAR);
	snprintf(b, sizeof b, "%s del jugador %d", is_building(tipos_u[tipo_u]) ? "Edificio terminado" : "Unidad", jsel + 1);
	gfx_ts(x + 204, by + 88, b, COL_DIM, 1);
}

void draw_editor(void) {
	foco_inicio();
	char b[160];
	/* barra de arriba: nombre del mapa (se escribe), y los botones */
	gfx_fill_a(0, 0, fb.w, ED_TOP, COL_PANEL2, 235);
	gfx_fill(0, ED_TOP - 2, fb.w, 2, COL_GOLD);
	int nw = MAX(150, MIN(260, fb.w / 4));
	gfx_fill(6, 5, nw, ED_TOP - 11, gfx_rgb(10, 8, 6));
	bevel(6, 5, nw, ED_TOP - 11, nombre_foco ? COL_CREAM : COL_GOLD);
	snprintf(b, sizeof b, "%s%s%s", nombre, sucio ? "*" : "", nombre_foco && ((SDL_GetTicks() / 400) & 1) ? "_" : "");
	gfx_ts(12, 11, b, nombre_foco ? COL_CREAM : COL_AVISO, 1);
	if (hit(6, 5, nw, ED_TOP - 11)) tip_simple((Rect){ 6, 5, nw, ED_TOP - 11 }, "Nombre del mapa", "Clic para escribirlo (Intro termina). Se guarda con el mapa y sale en la lista de «Tipo» de la partida.");
	if (in.mclick && !dialogo) nombre_foco = hit(6, 5, nw, ED_TOP - 11);
	static const char *bt[6] = { "Nuevo", "Abrir", "Guardar", "Deshacer", "Jugar", "Salir" };
	int bw = MIN(100, (fb.w - nw - 24) / 6 - 6), bx = fb.w - 6 * (bw + 6);
	for (int k = 0; k < 6; ++k) {
		const char *l = k == 5 && salir_aviso ? "¿Salir?" : bt[k];
		if (!button(bx + k * (bw + 6), 4, bw, ED_TOP - 10, l, k != 3 || ed_deshacer_hay(), 1) || dialogo) continue;
		if (k == 0) dialogo = 1;
		else if (k == 1) dialogo = 2;
		else if (k == 2) dialogo = 3;
		else if (k == 3) deshacer();
		else if (k == 4) jugar();
		else if (!sucio || salir_aviso) { editor_cerrar(SC_MENU); return; }
		else { salir_aviso = 1; avisar("Hay cambios sin guardar: pulsa Salir otra vez para salir sin guardar"); }
		if (k != 5) salir_aviso = 0;
	}
	if (app.screen != SC_EDITOR) return;

	/* barra de abajo: pestañas, herramientas de la pestaña y el minimapa */
	int by = fb.h - ED_BOT;
	gfx_fill_a(0, by, fb.w, ED_BOT, COL_PANEL2, 235);
	gfx_fill(0, by, fb.w, 2, COL_GOLD);
	int mmh = MIN(ED_BOT - 12, 80), mmw = 2 * mmh, mmx = fb.w - mmw - 8, mmy = by + 6;
	render_minimap(mmx, mmy, mmw, mmh);
	if (in.mdown && hit(mmx, mmy, mmw, mmh) && !dialogo) {
		float wx, wy;
		if (minimap_pick(mmx, mmy, mmw, mmh, in.mx / app.us, in.my / app.us, &wx, &wy)) view_center_on(wx, wy);
		in.bloqueo = 1;
	}
	snprintf(b, sizeof b, "%dx%d  %d inicio%s", W.w, W.h, ed.nini, ed.nini == 1 ? "" : "s");
	gfx_ts(mmx, mmy + mmh + 4, b, COL_DIM, 1);
	int aw = mmx - 16, x = 8;
	int tw = MIN(110, (aw - 8 - 12) / P_N);
	for (int k = 0; k < P_N; ++k) {
		if (button(x + k * (tw + 4), by + 6, tw, 26, k_pest[k], 1, 1) && !dialogo) elegir_pest(k);
		if (pest == k) gfx_rect(x + k * (tw + 4) - 2, by + 4, tw + 4, 30, COL_GOLD);
	}
	if (pest == P_TERRENO) {
		int n1 = 4 + 2 + 4, w1 = MIN(96, (aw - 4 * (n1 - 1) - 20) / n1);
		for (int k = H_HIERBA; k <= H_HONDA; ++k, x += w1 + 4) herr_boton(x, by + 44, w1, 34, k);
		herr_boton(x, by + 44, w1, 34, H_BOSQUE); x += w1 + 4;
		herr_boton(x, by + 44, w1, 34, H_COSTA); x += w1 + 4;
		x += 12;
		pinceles_fila(x, by + 44, w1, 34);
		herr_boton(8, by + 84, MIN(96, w1 + 20), 34, H_BORRAR);
	} else if (pest == P_RECURSOS) {
		int n1 = H_ELEFANTE - H_ARBOL + 1, w1 = MIN(96, (aw - 4 * (n1 - 1) - 8) / n1);
		for (int k = H_ARBOL; k <= H_ELEFANTE; ++k, x += w1 + 4) herr_boton(x, by + 44, w1, 34, k);
		herr_boton(8, by + 84, 96, 34, H_BORRAR);
		pinceles_fila(120, by + 84, MIN(64, w1), 34);
	} else if (pest == P_JUGADORES) pestana_jugadores(8, by, aw);
	else pestana_unidades(8, by, aw);

	if (aviso_txt[0] && SDL_GetTicks() - aviso_t < 3500) {
		int tw2 = gfx_t_w(aviso_txt, 1);
		gfx_fill_a(fb.w / 2 - tw2 / 2 - 10, ED_TOP + 8, tw2 + 20, 26, gfx_rgb(0, 0, 0), 170);
		gfx_ts(fb.w / 2 - tw2 / 2, ED_TOP + 13, aviso_txt, COL_AVISO, 1);
	}
	if (dialogo == 1) dialogo_nuevo();
	else if (dialogo == 2 || dialogo == 3) dialogo_ranuras();
	else if (tecla(SDL_SCANCODE_ESCAPE)) {
		if (!sucio || salir_aviso) { editor_cerrar(SC_MENU); return; }
		salir_aviso = 1; avisar("Hay cambios sin guardar: Esc otra vez para salir sin guardar");
	}
	if (!dialogo && ctrl() && tecla(SDL_SCANCODE_S)) dialogo = 3;
	if (!dialogo && ctrl() && tecla(SDL_SCANCODE_Z)) deshacer();
}

int editor_sobre_ui(void) { return !en_mapa_ui(); }

/* pruebas (AOEN_PRUEBA=editor, ui_pruebas.c): 0 elige herramienta a y pincel b; 1 guarda en la ranura a; 2 «Jugar»; 3 resumen al registro;
 * 4 deshacer; 5 pestaña a; 6 jugador a y tipo b de la pestaña Unidades; 7 civilización a y edad b del jugador elegido; 8 mapa generado de
 * tipo a y semilla b (100x100, 4 inicios); 9 nombre «Prueba» escrito como con el teclado; 10 jugador elegido a; 11 pone el tipo b del jugador a
 * junto a su inicio; 12 un trazo de la herramienta a con pincel b junto al inicio del jugador 1 */
void editor_prueba(int accion, int a, int b) {
	if (accion == 0) { herr = CLAMP(a, 0, H_N - 1); pincel = CLAMP(b, 0, 3); }
	else if (accion == 1) guardar(a);
	else if (accion == 2) jugar();
	else if (accion == 4) deshacer();
	else if (accion == 5) elegir_pest(CLAMP(a, 0, P_N - 1));
	else if (accion == 6) { jsel = CLAMP(a, 0, MAX(0, ed.nini - 1)); for (int k = 0; k < ntipos_u; ++k) if ((int)tipos_u[k] == b) tipo_u = k; herr = H_UNIDAD; }
	else if (accion == 7) { paso_suelto(); ed.esc.jug[jsel].civ = a; ed.esc.jug[jsel].edad = CLAMP(b, 0, AGE_COUNT - 1); sincronizar_civs(); }
	else if (accion == 8) {
		trazo_fin();
		if (mapa_generado_base(100, a, 4, b, &ed)) { ed_deshacer_vaciar(); sucio = 0; jsel = 0; sincronizar_civs(); centrar_en_inicio(); }
	}
	else if (accion == 9) { nombre[0] = 0; ed_nombre_texto(nombre, sizeof nombre, "Prueba"); sucio = 1; }
	else if (accion == 10) jsel = CLAMP(a, 0, MAX(0, ed.nini - 1));
	else if (accion == 11) {   /* pone el tipo b del jugador a cerca de su inicio, en la siguiente posición de la tabla */
		static const int off[][2] = { { 0, 0 }, { 5, 0 }, { 5, 1 }, { -5, 0 }, { 0, 6 }, { 5, 6 }, { 6, -4 }, { -6, 5 } };
		static int n;
		a = CLAMP(a, 0, MAX(0, ed.nini - 1));
		if (ed.nini < 1) return;
		jsel = a; herr = H_UNIDAD; pest = P_UNIDADES;
		for (int k = 0; k < ntipos_u; ++k) if ((int)tipos_u[k] == b) tipo_u = k;
		trazo_empezar();
		pintar(ed.ini[a][0] + off[n % 8][0], ed.ini[a][1] + off[n % 8][1], 1);
		trazo_fin();
		++n;
	}
	else if (accion == 12) {   /* pincel a (herramienta) tamaño b junto al inicio del jugador 1 */
		herr = CLAMP(a, 0, H_N - 1); pincel = CLAMP(b, 0, 3);
		if (ed.nini < 1) return;
		trazo_empezar();
		pintar(ed.ini[0][0] - 10, ed.ini[0][1] + 6, 1);
		trazo_fin();
	}
	else if (accion == 3) {
		int cuenta[E_TYPE_COUNT] = { 0 }, agua = 0;
		for (int i = 0; i < W.nents; ++i) if (W.ents[i].alive) ++cuenta[W.ents[i].type];
		for (int i = 0; i < W.w * W.h; ++i) agua += W.tile[i] >= TILE_WATER;
		AOEN_LOG("[AOEN] prueba editor: %dx%d agua=%d inicios=%d arboles=%d oro=%d peces=%d caballos=%d aldeanos=%d sucio=%d nombre=%s", W.w, W.h, agua, ed.nini, cuenta[E_TREE], cuenta[E_GOLD], cuenta[E_FISH], cuenta[E_HORSE], cuenta[E_VILLAGER], sucio, nombre);
	}
}
