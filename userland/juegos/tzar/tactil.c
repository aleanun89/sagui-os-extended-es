/* SPDX-License-Identifier: GPL-3.0-or-later */
/* tactil.c - la pantalla táctil de Android para Tzar (D668). Código propio (no viene de ReTzar); solo con __ANDROID__.
 *
 * La SDL no fabrica ratón con los toques (SDL_HINT_TOUCH_MOUSE_EVENTS=0, en jogo.c): los gestos se traducen aquí a las
 * entradas de la interfaz (TzUiEntrada), así el clic izquierdo no llega hasta saber qué gesto es:
 *  - tocar y soltar = clic izquierdo (elegir, botones); dos toques seguidos, el doble clic del original;
 *  - tocar y arrastrar = arrastre con el botón izquierdo (el recuadro de selección, las barras del menú);
 *  - pulsación larga (450 ms sin moverse) = clic derecho en ese punto: mover, atacar, recoger, entrar;
 *  - dos dedos = mover la cámara (en la partida) o las listas (en el menú);
 *  - Atrás = Esc.
 * El texto del teclado en pantalla (SDL_TEXTINPUT) llega como teclas; mientras está abierto se ignoran las teclas
 * imprimibles de SDL_KEYDOWN, que la SDL de Android manda también y saldrían dobles.
 */
#ifdef __ANDROID__

#include "tactil.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define MAX_DEDOS 4
#define LARGA_MS 450
#define TOLERANCIA 14            /* píxeles del lienzo que puede moverse el dedo sin dejar de ser un toque */

enum { T_NADA, T_PENDIENTE, T_ARRASTRE, T_LARGA, T_GESTO };

static struct { SDL_FingerID id; float x, y; } dedo[MAX_DEDOS];   /* en píxeles del lienzo */
static int n_dedos, estado;
static Uint32 t_baja;
static int x_baja, y_baja, x_ult, y_ult;
static float gx, gy;             /* centro de los dos dedos */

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

static void centro(float *cx, float *cy)
{
	*cx = (dedo[0].x + dedo[1].x) * 0.5f;
	*cy = (dedo[0].y + dedo[1].y) * 0.5f;
}

static void punto(const SDL_Event *e, SDL_Window *win, TzTactilLienzo lienzo, float *x, float *y)
{
	int ww = 1, wh = 1;
	SDL_GetWindowSize(win, &ww, &wh);
	int px = (int)(e->tfinger.x * ww), py = (int)(e->tfinger.y * wh);
	lienzo(&px, &py);
	*x = (float)px; *y = (float)py;
}

static int poner(TzUiEntrada *o, int n, int tipo, int botao, int x, int y)
{
	if (n >= TZ_TACTIL_MAX) return n;
	memset(&o[n], 0, sizeof o[n]);
	o[n].tipo = tipo; o[n].botao = botao; o[n].x = x; o[n].y = y;
	return n + 1;
}

static int tecla(TzUiEntrada *o, int n, int t)
{
	if (n >= TZ_TACTIL_MAX) return n;
	memset(&o[n], 0, sizeof o[n]);
	o[n].tipo = TZ_IN_TECLA; o[n].tecla = t;
	return n + 1;
}

int tz_tactil_evento(const SDL_Event *e, SDL_Window *win, TzTactilLienzo lienzo, int texto_activo, TzUiEntrada *o, int *rx, int *ry)
{
	int n = 0, i;
	float x, y;
	*rx = *ry = 0;
	switch (e->type) {
	case SDL_FINGERDOWN:
		punto(e, win, lienzo, &x, &y);
		if (n_dedos < MAX_DEDOS && buscar(e->tfinger.fingerId) < 0) {
			dedo[n_dedos].id = e->tfinger.fingerId; dedo[n_dedos].x = x; dedo[n_dedos].y = y;
			n_dedos++;
		}
		if (n_dedos == 1) {
			estado = T_PENDIENTE;
			t_baja = SDL_GetTicks();
			x_baja = x_ult = (int)x; y_baja = y_ult = (int)y;
			n = poner(o, n, TZ_IN_MOVER, 0, x_baja, y_baja);    /* la interfaz sabe qué hay bajo el dedo */
		} else if (n_dedos == 2) {
			/* el segundo dedo: un arrastre empezado se suelta donde empezó (no hace recuadro) y empieza el gesto */
			if (estado == T_ARRASTRE) n = poner(o, n, TZ_IN_CIMA, 1, x_baja, y_baja);
			estado = T_GESTO;
			centro(&gx, &gy);
		}
		return n;
	case SDL_FINGERMOTION:
		punto(e, win, lienzo, &x, &y);
		i = buscar(e->tfinger.fingerId);
		if (i >= 0) { dedo[i].x = x; dedo[i].y = y; }
		if (estado == T_GESTO && n_dedos >= 2) {
			float cx, cy;
			centro(&cx, &cy);
			*rx = (int)(cx - gx); *ry = (int)(cy - gy);
			gx += (float)*rx; gy += (float)*ry;              /* lo que no llegó a un píxel se queda para la próxima */
			return 0;
		}
		if (n_dedos != 1) return 0;
		if (estado == T_PENDIENTE && (SDL_abs((int)x - x_baja) > TOLERANCIA || SDL_abs((int)y - y_baja) > TOLERANCIA)) {
			estado = T_ARRASTRE;
			n = poner(o, n, TZ_IN_BAIXO, 1, x_baja, y_baja);
		}
		if (estado == T_ARRASTRE || estado == T_PENDIENTE) {
			x_ult = (int)x; y_ult = (int)y;
			n = poner(o, n, TZ_IN_MOVER, 0, x_ult, y_ult);
		}
		return n;
	case SDL_FINGERUP:
		i = buscar(e->tfinger.fingerId);
		if (i >= 0) dedo[i] = dedo[--n_dedos];
		if (estado == T_GESTO) {
			if (n_dedos >= 2) centro(&gx, &gy);
			if (n_dedos == 0) estado = T_NADA;
			return 0;
		}
		if (n_dedos > 0) return 0;
		if (estado == T_PENDIENTE) {                          /* un toque: clic izquierdo donde se tocó */
			n = poner(o, n, TZ_IN_BAIXO, 1, x_baja, y_baja);
			n = poner(o, n, TZ_IN_CIMA, 1, x_baja, y_baja);
		} else if (estado == T_ARRASTRE) n = poner(o, n, TZ_IN_CIMA, 1, x_ult, y_ult);
		estado = T_NADA;
		return n;
	case SDL_MOUSEMOTION:
		return e->motion.which == SDL_TOUCH_MOUSEID ? 0 : -1;
	case SDL_MOUSEBUTTONDOWN: case SDL_MOUSEBUTTONUP:
		return e->button.which == SDL_TOUCH_MOUSEID ? 0 : -1;
	case SDL_KEYDOWN:
		if (e->key.keysym.sym == SDLK_AC_BACK) return e->key.repeat ? 0 : tecla(o, n, TZ_TC_ESC);
		if (texto_activo && e->key.keysym.sym >= 32 && e->key.keysym.sym < 127) return 0;   /* llega por SDL_TEXTINPUT */
		return -1;
	case SDL_TEXTINPUT:
		if (!texto_activo) return 0;
		for (const unsigned char *s = (const unsigned char *)e->text.text; *s; ++s) {
			int c = *s;
			if ((c == 0xc2 || c == 0xc3) && (s[1] & 0xc0) == 0x80) { c = ((c & 0x1f) << 6) | (s[1] & 0x3f); ++s; }   /* UTF-8 a Latin-1 */
			else if (c >= 0x80) continue;
			if (c >= 32) n = tecla(o, n, c);
		}
		return n;
	default:
		return -1;
	}
}

int tz_tactil_cuadro(TzUiEntrada *o)
{
	int n = 0;
	if (estado == T_PENDIENTE && n_dedos == 1 && SDL_GetTicks() - t_baja >= LARGA_MS) {
		estado = T_LARGA;                                     /* al soltar ya no hay clic izquierdo */
		n = poner(o, n, TZ_IN_BAIXO, 3, x_baja, y_baja);
		n = poner(o, n, TZ_IN_CIMA, 3, x_baja, y_baja);
		vibrar(25);
	}
	return n;
}

static void anel(TzTela *t, int cx, int cy, int r, uint32_t cor)
{
	for (int a = 0; a < 64; ++a) {
		float s = SDL_sinf(a * 6.2831853f / 64), c = SDL_cosf(a * 6.2831853f / 64);
		for (int k = 0; k < 3; ++k) {
			int x = cx + (int)(c * (r - k)), y = cy + (int)(s * (r - k));
			if (x >= 0 && y >= 0 && x < t->w && y < t->h) t->px[(size_t)y * t->w + x] = cor;
		}
	}
}

void tz_tactil_desenhar(TzTela *t)
{
	if (estado != T_PENDIENTE || n_dedos != 1) return;
	Uint32 d = SDL_GetTicks() - t_baja;
	if (d < 120 || d >= LARGA_MS) return;
	anel(t, x_baja, y_baja, 30, 0xff201408);
	anel(t, x_baja, y_baja, 8 + (int)(22 * (d - 120) / (LARGA_MS - 120)), 0xfff0c85a);
}

int tz_tactil_dedos(void) { return n_dedos; }

void tz_tactil_teclado(int quer)
{
	if (quer && !SDL_IsTextInputActive()) SDL_StartTextInput();
	else if (!quer && SDL_IsTextInputActive()) SDL_StopTextInput();
}

/* ---------- APK completo: datos privados dentro del APK ----------
 * El APK que hace tools/apk_completo.sh del proyecto de Android (solo para uso propio, nunca en git ni publicado) lleva
 * en assets/privado/ la instalación de Tzar de input_share. El juego lee con fopen, así que la primera vez se copian a
 * la carpeta externa de la app, donde los busca jogo.c. assets/privado/lista.txt: la primera línea es la versión del
 * paquete y el resto, las rutas relativas; si la versión ya está en files/.privado_version, no se copia nada. Sin
 * assets/privado (el APK normal) no hace nada. Igual que en AoEN (D665). */
static void crear_carpetas(char *ruta)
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

void tz_android_datos_privados(void)
{
	const char *ext = SDL_AndroidGetExternalStoragePath();
	if (!ext) return;
	SDL_RWops *rw = SDL_RWFromFile("privado/lista.txt", "rb");
	if (!rw) return;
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
	if (!strcmp(hay, lista)) { SDL_free(lista); return; }
	SDL_Log("[TZAR] copiando los datos del APK a %s", ext);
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
			if (copiar_asset(o, d)) ++copiados; else { ++fallos; SDL_Log("[TZAR] no se pudo copiar %s", l); }
		}
		if (!nl) break;
		l = nl + 1;
	}
	SDL_Log("[TZAR] %d ficheros copiados, %d fallos", copiados, fallos);
	if (!fallos && (f = fopen(marca, "wb")) != NULL) { fprintf(f, "%s\n", lista); fclose(f); }
	SDL_free(lista);
}

#endif /* __ANDROID__ */
