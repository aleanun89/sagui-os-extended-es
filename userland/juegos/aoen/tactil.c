/* SPDX-License-Identifier: GPL-3.0-or-later */
/* AoEN, copyright de su autor (el mantenedor de SaguiOS-Extended); GPL v3 o posterior.
 * tactil.c - la pantalla táctil de Android (D665). Solo se compila con __ANDROID__.
 *
 * Con un dedo, SDL convierte el toque en el ratón de siempre: tocar es el clic izquierdo (elegir, botones) y
 * arrastrar sobre el mapa hace el recuadro de selección. Lo que el ratón hace con el botón derecho y la rueda:
 *  - pulsación larga (450 ms sin moverse) = clic derecho en ese punto: mover, atacar, recolectar, construir;
 *    se cancela el recuadro que había empezado y no se cuenta el clic izquierdo al levantar el dedo;
 *  - dos dedos: arrastrar mueve la cámara y pellizcar es la rueda (un paso cada 12 %, como la del ratón);
 *    mientras haya dos dedos, los eventos de ratón que SDL fabrica con el toque se ignoran;
 *  - Atrás = Esc.
 */
#ifdef __ANDROID__

#include "aoen.h"
#include "interfaz.h"
#include "ui.h"

#include <SDL.h>

extern int selecting;            /* ui_hud.c: recuadro de selección en curso */

#define MAX_DEDOS 4
#define LARGA_MS 450
#define TOLERANCIA 18            /* píxeles que puede moverse el dedo sin dejar de ser una pulsación larga */

static struct { SDL_FingerID id; float x, y; } dedo[MAX_DEDOS];
static int n_dedos, gesto, tragar_suelta, larga_hecha, movido;
static Uint32 t_baja;
static float x_baja, y_baja, ult_cx, ult_cy, dist0;

int tactil_orden, tactil_mayus;   /* botones de la barra táctil (ui_hud.c): cada toque ordena / Mayús pulsada */

/* una vibración corta (si el móvil vibra y la SDL lo ve como «haptic») */
static void vibrar(int ms)
{
	static SDL_Haptic *h;
	static int probado;
	if (!probado) {
		probado = 1;
		if (SDL_InitSubSystem(SDL_INIT_HAPTIC) == 0 && SDL_NumHaptics() > 0) {
			h = SDL_HapticOpen(0);
			if (h && SDL_HapticRumbleInit(h) != 0) { SDL_HapticClose(h); h = NULL; }
		}
	}
	if (h) SDL_HapticRumblePlay(h, 0.6f, (Uint32)ms);
}

static int buscar(SDL_FingerID id)
{
	for (int i = 0; i < n_dedos; ++i) if (dedo[i].id == id) return i;
	return -1;
}

static void centro(float *cx, float *cy, float *d)
{
	float dx = dedo[1].x - dedo[0].x, dy = dedo[1].y - dedo[0].y;
	*cx = (dedo[0].x + dedo[1].x) * 0.5f;
	*cy = (dedo[0].y + dedo[1].y) * 0.5f;
	*d = SDL_sqrtf(dx * dx + dy * dy);
}

int tactil_evento(const SDL_Event *ev, SDL_Window *win)
{
	/* en coordenadas del búfer de dibujo (main.c lo hace de ~720 px de alto y la SDL lo amplía a la pantalla) */
	int ww = V.sw > 0 ? V.sw : 1, wh = V.sh > 0 ? V.sh : 1, i;
	(void)win;
	switch (ev->type) {
	case SDL_FINGERDOWN:
		if (n_dedos < MAX_DEDOS && buscar(ev->tfinger.fingerId) < 0) {
			dedo[n_dedos].id = ev->tfinger.fingerId;
			dedo[n_dedos].x = ev->tfinger.x * ww;
			dedo[n_dedos].y = ev->tfinger.y * wh;
			n_dedos++;
		}
		if (n_dedos == 1) {
			t_baja = SDL_GetTicks();
			x_baja = dedo[0].x; y_baja = dedo[0].y;
			larga_hecha = movido = 0;
		} else if (n_dedos == 2) {
			gesto = 1;
			in.mdown = 0;                  /* el primer dedo deja de seleccionar */
			selecting = 0;
			centro(&ult_cx, &ult_cy, &dist0);
		}
		return gesto;
	case SDL_FINGERMOTION:
		i = buscar(ev->tfinger.fingerId);
		if (i >= 0) {
			dedo[i].x = ev->tfinger.x * ww;
			dedo[i].y = ev->tfinger.y * wh;
		}
		if (n_dedos == 1 && (SDL_fabsf(dedo[0].x - x_baja) > TOLERANCIA || SDL_fabsf(dedo[0].y - y_baja) > TOLERANCIA)) movido = 1;
		if (gesto && n_dedos >= 2) {
			float cx, cy, d;
			centro(&cx, &cy, &d);
			V.cx -= (cx - ult_cx) / V.zoom;   /* la cámara sigue a los dedos */
			V.cy -= (cy - ult_cy) / V.zoom;
			ult_cx = cx; ult_cy = cy;
			if (dist0 > 1 && (d > dist0 * 1.12f || d < dist0 / 1.12f)) {
				in.wheel += d > dist0 ? 1 : -1;   /* el zoom, alrededor del centro de los dedos */
				in.mx = (int)cx; in.my = (int)cy;
				dist0 = d;
			}
		}
		return gesto;
	case SDL_FINGERUP:
		i = buscar(ev->tfinger.fingerId);
		if (i >= 0) dedo[i] = dedo[--n_dedos];
		if (gesto && n_dedos >= 2) centro(&ult_cx, &ult_cy, &dist0);
		if (n_dedos == 0) gesto = 0;
		return 1;
	case SDL_MOUSEBUTTONDOWN:
		return ev->button.which == SDL_TOUCH_MOUSEID && gesto;
	case SDL_MOUSEBUTTONUP:
		if (ev->button.which != SDL_TOUCH_MOUSEID) return 0;
		if (tragar_suelta) { tragar_suelta = 0; return 1; }
		return gesto;
	case SDL_MOUSEMOTION:
		return ev->motion.which == SDL_TOUCH_MOUSEID && gesto;
	case SDL_KEYDOWN:
		if (ev->key.keysym.sym == SDLK_AC_BACK) {
			if (!ev->key.repeat) in.key[SDL_SCANCODE_ESCAPE] = 1;
			return 1;
		}
		return 0;
	default:
		return 0;
	}
}

void tactil_cuadro(void)
{
	/* el teclado en pantalla, solo con un campo de texto con el foco (la semilla o los de la red) */
	int texto = (app.screen == SC_SETUP && su.seed_focus) || ui_red_campo_activo() || editor_campo_activo();
	if (texto && !SDL_IsTextInputActive()) SDL_StartTextInput();
	else if (!texto && SDL_IsTextInputActive()) SDL_StopTextInput();

	/* pulsación larga: un dedo quieto -> clic derecho donde está */
	if (n_dedos == 1 && !gesto && !movido && !larga_hecha && SDL_GetTicks() - t_baja >= LARGA_MS) {
		larga_hecha = 1;
		in.rclick = 1;
		in.mx = (int)x_baja; in.my = (int)y_baja;
		in.mdown = 0;
		selecting = 0;
		tragar_suelta = 1;               /* al levantar el dedo no hay clic izquierdo */
		vibrar(25);
	}
}

/* la pulsación larga en curso: un círculo que se llena alrededor del dedo (se dibuja con la interfaz) */
void tactil_dibujar(void)
{
	if (n_dedos != 1 || gesto || movido || larga_hecha) return;
	Uint32 t = SDL_GetTicks() - t_baja;
	if (t < 120 || t >= LARGA_MS) return;
	int r = 8 + (int)(26 * (t - 120) / (LARGA_MS - 120));
	gfx_ellipse((int)x_baja, (int)y_baja, 34, 34, gfx_rgb(20, 14, 8), 70);
	gfx_ellipse((int)x_baja, (int)y_baja, r, r, gfx_rgb(240, 200, 90), 110);
}

/* ---------- APK completo (D665): datos privados dentro del APK ----------
 * El APK que hace tools/apk_completo.sh (solo para uso propio, nunca en git) lleva en assets/privado/ los datos
 * de input_share: los DRS de AoE, los de AoE II, las texturas y la música. El juego lee con fopen, así que la
 * primera vez se copian a la carpeta externa de la app, donde los busca config.c. assets/privado/lista.txt:
 * la primera línea es la versión del paquete y el resto, las rutas relativas; si la versión ya está en
 * files/.privado_version, no se copia nada. Sin assets/privado (el APK normal) no hace nada. */
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

static void crear_carpetas(char *ruta)   /* crea las carpetas intermedias de ruta (sin el último nombre) */
{
	for (char *c = ruta + 1; *c; ++c)
		if (*c == '/') { *c = 0; mkdir(ruta, 0755); *c = '/'; }
}

static int copiar_asset(const char *origen, const char *destino)
{
	SDL_RWops *in = SDL_RWFromFile(origen, "rb");
	if (!in) return 0;
	char tmp[1200];
	snprintf(tmp, sizeof tmp, "%s.tmp", destino);
	FILE *out = fopen(tmp, "wb");
	if (!out) { SDL_RWclose(in); return 0; }
	static char buf[1 << 16];
	size_t n;
	int ok = 1;
	while ((n = SDL_RWread(in, buf, 1, sizeof buf)) > 0)
		if (fwrite(buf, 1, n, out) != n) { ok = 0; break; }
	SDL_RWclose(in);
	if (fclose(out) != 0) ok = 0;
	if (ok) ok = rename(tmp, destino) == 0;
	if (!ok) remove(tmp);
	return ok;
}

void android_datos_privados(void)
{
	const char *ext = SDL_AndroidGetExternalStoragePath();
	if (!ext) return;
	SDL_RWops *rw = SDL_RWFromFile("privado/lista.txt", "rb");
	if (!rw) return;                                  /* APK normal: sin datos */
	Sint64 tam = SDL_RWsize(rw);
	char *lista = tam > 0 ? (char *)SDL_malloc((size_t)tam + 1) : NULL;
	if (!lista || SDL_RWread(rw, lista, 1, (size_t)tam) != (size_t)tam) { SDL_RWclose(rw); SDL_free(lista); return; }
	SDL_RWclose(rw);
	lista[tam] = 0;

	char *fin = strchr(lista, '\n');
	if (!fin) { SDL_free(lista); return; }
	*fin = 0;
	char marca[1100], hay[128] = "";
	snprintf(marca, sizeof marca, "%s/.privado_version", ext);
	FILE *f = fopen(marca, "rb");
	if (f) { if (!fgets(hay, sizeof hay, f)) hay[0] = 0; fclose(f); hay[strcspn(hay, "\r\n")] = 0; }
	if (!strcmp(hay, lista)) { SDL_free(lista); return; }   /* ya copiados */

	SDL_Log("[AOEN] copiando los datos del APK a %s", ext);
	int fallos = 0, copiados = 0;
	for (char *l = fin + 1; *l; ) {
		char *nl = strchr(l, '\n');
		if (nl) *nl = 0;
		l[strcspn(l, "\r")] = 0;
		if (*l && !strstr(l, "..")) {
			char o[1100], d[1200];
			snprintf(o, sizeof o, "privado/%s", l);
			snprintf(d, sizeof d, "%s/%s", ext, l);
			crear_carpetas(d);
			if (copiar_asset(o, d)) ++copiados; else { ++fallos; SDL_Log("[AOEN] no se pudo copiar %s", l); }
		}
		if (!nl) break;
		l = nl + 1;
	}
	SDL_Log("[AOEN] %d ficheros copiados, %d fallos", copiados, fallos);
	if (!fallos && (f = fopen(marca, "wb")) != NULL) { fprintf(f, "%s\n", lista); fclose(f); }
	SDL_free(lista);
}

#endif /* __ANDROID__ */
