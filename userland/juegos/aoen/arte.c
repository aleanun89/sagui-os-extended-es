/* SPDX-License-Identifier: GPL-3.0-or-later */
/* AoEN, copyright de su autor (el mantenedor de SaguiOS-Extended); GPL v3 o posterior. Port a SaguiOS: D382. */
/* Arte libre del Castillo, la Torre de bombardeo y el Galeón cañonero (D495). Los PNG de userland/juegos/aoen/arte/ (arte CC0 de
 * OpenGameArt, convertido por tools/aoen_arte_libre.sh; licencias en docs/terceros.md) van dentro del programa y al arrancar se
 * convierten a la PALETA de AoEN (la del juego original que haya cargado el juego): cada píxel pasa al color más cercano. Los
 * píxeles con alfa 254 son del color del jugador: su luminancia elige el tono de la rampa de ese color. Así los sprites nuevos
 * son iguales que los demás para el dibujo (sombras de la niebla, GPU, recortes, color de jugador). */
#include "ui.h"
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#include "stb_image.h"
#include "arte/arte_meta.h"

/* los PNG dentro del ejecutable. TCC no admite .incbin: para compilar dentro de SaguiOS (/apps/aoen/fuentes) los trae
 * arte/arte_png.h, que genera el Makefile (tcc.mk) con los mismos bytes como tablas de C. */
#if defined(__TINYC__) || defined(__ANDROID__)   /* D665: en Android, también las tablas (el NDK no ve la ruta del .incbin) */
#include "arte/arte_png.h"
#else
#define INCBIN(sym, fichero) \
	__asm__(".section .rodata\n.balign 4\n.global " #sym "\n" #sym ":\n.incbin \"" fichero "\"\n.global " #sym "_fin\n" #sym "_fin:\n.previous\n"); \
	extern const unsigned char sym[], sym##_fin[];
INCBIN(arte_png_castillo, "userland/juegos/aoen/arte/castillo.png")
INCBIN(arte_png_bombarda, "userland/juegos/aoen/arte/bombarda.png")
INCBIN(arte_png_galeon, "userland/juegos/aoen/arte/galeon.png")
#endif

#define JUG 254   /* alfa de los píxeles del color del jugador */
#define NARTE 3
static Slp arte_slp[NARTE];
static const char *const arte_nombre[NARTE] = { "castillo", "bombarda", "galeon" };
static int arte_listo;

static short cache_cercano[32768];
static int cache_ok;
static u8 rampa[16];   /* índices base 1..15 de la rampa del jugador, de más oscuro a más claro */
static int nrampa;

static int lum(u32 c) { return (int)((((c >> 16) & 255) * 3 + ((c >> 8) & 255) * 6 + (c & 255)) / 10); }

static void preparar_paleta(void) {
	for (int i = 0; i < 32768; ++i) cache_cercano[i] = -1;
	/* la rampa del jugador: los índices base 1..15 (el 0 es transparente), ordenados por la luz del color del jugador 0 */
	nrampa = 0;
	for (int i = 1; i < 16; ++i) rampa[nrampa++] = (u8)i;
	for (int a = 1; a < nrampa; ++a)
		for (int b = a; b > 0 && lum(fb.pal[16 + rampa[b]]) < lum(fb.pal[16 + rampa[b - 1]]); --b) { u8 t = rampa[b]; rampa[b] = rampa[b - 1]; rampa[b - 1] = t; }
	cache_ok = 1;
}

/* el índice de paleta más cercano (1..255; el negro puro se evita porque el dibujo lo toma por sombra) */
static u8 cercano(int r, int g, int b) {
	int clave = ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3);
	if (cache_cercano[clave] >= 0) return (u8)cache_cercano[clave];
	int rr = (r & ~7) | 4, gg = (g & ~7) | 4, bb = (b & ~7) | 4, mejor = 1, md = 1 << 30;
	for (int i = 1; i < 256; ++i) {
		u32 c = fb.pal[i] & 0xffffff;
		if (c == 0) continue;
		int dr = (int)((c >> 16) & 255) - rr, dg = (int)((c >> 8) & 255) - gg, db = (int)(c & 255) - bb;
		int d = 2 * dr * dr + 4 * dg * dg + 3 * db * db;
		if (d < md) { md = d; mejor = i; }
	}
	cache_cercano[clave] = (short)mejor;
	return (u8)mejor;
}

/* convierte un cuadro RGBA (w x h, con su stride en píxeles) en un Sprite de paleta */
static Sprite *a_sprite(const unsigned char *rgba, int stride, int w, int h, int hx, int hy) {
	Sprite *s = (Sprite *)calloc(1, sizeof *s);
	if (!s) return NULL;
	s->w = w; s->h = h; s->hx = hx; s->hy = hy;
	s->px = (u8 *)calloc((size_t)w * h, 1);
	s->pc = (u8 *)calloc((size_t)w * h, 1);
	if (!s->px || !s->pc) { free(s->px); free(s->pc); free(s); return NULL; }
	for (int y = 0; y < h; ++y)
		for (int x = 0; x < w; ++x) {
			const unsigned char *p = rgba + ((size_t)y * stride + x) * 4;
			if (p[3] < 128) continue;
			if (p[3] == JUG) {
				int l = (p[0] * 3 + p[1] * 6 + p[2]) / 10;
				s->px[y * w + x] = rampa[CLAMP(l * (nrampa - 1) / 255, 0, nrampa - 1)];
				s->pc[y * w + x] = 1;
			} else s->px[y * w + x] = cercano(p[0], p[1], p[2]);
		}
	return s;
}

static void cargar_tira(int k, const unsigned char *png, int n) {
	int w = 0, h = 0, c = 0;
	unsigned char *img = stbi_load_from_memory(png, n, &w, &h, &c, 4);
	if (!img) return;
	int nm = 0;
	for (int i = 0; i < (int)ARRAY_LEN(arte_cuadros); ++i) if (!strcmp(arte_cuadros[i].nombre, arte_nombre[k])) ++nm;
	Slp *s = &arte_slp[k];
	s->frames = (Sprite **)calloc((size_t)(nm ? nm : 1), sizeof(Sprite *));
	int j = 0;
	for (int i = 0; s->frames && i < (int)ARRAY_LEN(arte_cuadros); ++i) {
		if (strcmp(arte_cuadros[i].nombre, arte_nombre[k])) continue;
		if (arte_cuadros[i].x + arte_cuadros[i].w > w || arte_cuadros[i].h > h) continue;
		s->frames[j++] = a_sprite(img + (size_t)arte_cuadros[i].x * 4, w, arte_cuadros[i].w, arte_cuadros[i].h, arte_cuadros[i].hx, arte_cuadros[i].hy);
	}
	s->nframes = j;
	stbi_image_free(img);
}

/* ---------- camino privado: los gráficos del Age of Empires II del usuario (D495) ----------
 * Si se encuentran los DRS del Age of Empires II (+ The Conquerors) en los datos del usuario, el Castillo, la Torre de bombardeo y el
 * Galeón cañonero se dibujan con sus sprites originales; si no, con el arte libre de arriba. Los datos de AoE II NUNCA van a git, a las
 * imágenes públicas ni a capturas versionadas: solo se leen aquí, al arrancar, y se convierten en memoria. Se buscan en el argumento
 * AOEN_AOE2 (carpeta con graphics.drs e interfac.drs; «-» lo apaga), y en /jogos/AOE2 (Data o DATA, que copia tools/copiar_jogos.sh
 * de input_share/Age of Empires II). Conversión: el SLP de AoE II se reduce a 2/3 (su casilla es de 96x48 y la de AoEN, de 64x32),
 * y sus colores pasan a la paleta de AoEN; los píxeles del color del jugador de AoE II (rampa de 8 tonos, índices 16*(jugador+1)+0..7)
 * pasan a la rampa de 16 tonos de AoEN. Ids de graphics.drs (reconocidos con The Conquerors): castillo 302, torre de bombardeo 2549,
 * casco del galeón cañonero 4244 y sus velas 4245 (nueve cuadros de 16 direcciones cada uno, como el casco de los trirremes). */
enum { ID2_CASTILLO = 302, ID2_BOMBARDA = 2549, ID2_GALEON_CASCO = 4244, ID2_GALEON_VELAS = 4245 };
static const char *arte_origen_txt = "libre";

static int abrir_aoe2(Drs *g, Drs *ifz) {
	const char *env = getenv("AOEN_AOE2");
	if (env && !strcmp(env, "-")) return 0;
	static const char *carpetas[] = { "/jogos/AOE2/Data", "/jogos/AOE2/DATA", "/jogos/AOE2", "/jogos/aoe2/Data", "/jogos/aoe2" };
	static const char *nombres_g[] = { "graphics.drs", "GRAPHICS.DRS", "Graphics.drs" }, *nombres_i[] = { "interfac.drs", "INTERFAC.DRS", "Interfac.drs" };
#ifdef __ANDROID__
	/* D665: en Android, en la carpeta de la app (Android/data/org.saguios.aoen/files/AOE2/Data) */
	char android2[1100] = "";
	{ const char *ext = SDL_AndroidGetExternalStoragePath(); if (ext) snprintf(android2, sizeof android2, "%s/AOE2/Data", ext); }
	if (!env || !*env) env = android2;
#endif
	for (int c = env && *env ? -1 : 0; c < (int)ARRAY_LEN(carpetas); ++c) {
		const char *dir = c < 0 ? env : carpetas[c];
		int og = 0, oi = 0;
		for (int k = 0; k < 3 && !og; ++k) { char r[1300]; snprintf(r, sizeof r, "%s/%s", dir, nombres_g[k]); og = drs_open(g, r); }
		for (int k = 0; k < 3 && og && !oi; ++k) { char r[1300]; snprintf(r, sizeof r, "%s/%s", dir, nombres_i[k]); oi = drs_open(ifz, r); }
		if (og && oi) return 1;
		if (og) drs_close(g);
	}
	return 0;
}

/* un cuadro de AoE II (índices de la paleta de AoE II) a RGBA reducido a 2/3, con la convención del arte libre (alfa 254 = color del jugador,
 * con su tono en el gris del RGB). Devuelve el búfer (malloc) y su tamaño, y el ancla ya reducida. */
static unsigned char *reducir_aoe2(const Sprite *sp, const u32 *pal2, int *ow, int *oh, int *ohx, int *ohy) {
	if (!sp || !sp->px || sp->w < 3 || sp->h < 3) return NULL;
	int dw = (sp->w * 2 + 1) / 3, dh = (sp->h * 2 + 1) / 3;
	unsigned char *d = (unsigned char *)calloc((size_t)dw * dh, 4);
	if (!d) return NULL;
	for (int y = 0; y < dh; ++y) {
		int y0 = y * 3 / 2, y1 = MIN(sp->h, ((y + 1) * 3 + 1) / 2);
		for (int x = 0; x < dw; ++x) {
			int x0 = x * 3 / 2, x1 = MIN(sp->w, ((x + 1) * 3 + 1) / 2);
			int n = 0, no = 0, npc = 0, r = 0, g = 0, b = 0, sh = 0;
			for (int j = y0; j < y1; ++j)
				for (int i = x0; i < x1; ++i) {
					++n;
					u8 v = sp->px[j * sp->w + i];
					if (sp->pc[j * sp->w + i]) { ++no; ++npc; sh += v & 7; continue; }
					if (!v) continue;
					u32 c = pal2[v];
					++no; r += (int)((c >> 16) & 255); g += (int)((c >> 8) & 255); b += (int)(c & 255);
				}
			unsigned char *o = d + ((size_t)y * dw + x) * 4;
			if (!n || no * 2 < n) continue;   /* menos de la mitad cubierta: transparente */
			if (npc * 2 >= no) { int t = 40 + sh / npc * 30; o[0] = o[1] = o[2] = (unsigned char)MIN(250, t); o[3] = JUG; }
			else { int m = no - npc; o[0] = (unsigned char)(r / m); o[1] = (unsigned char)(g / m); o[2] = (unsigned char)(b / m); o[3] = 255; }
		}
	}
	*ow = dw; *oh = dh; *ohx = sp->hx * 2 / 3; *ohy = sp->hy * 2 / 3;
	return d;
}

/* pone en la tira k los cuadros (id, y opcionalmente otro encima) de AoE II, ya en la paleta de AoEN */
static int cargar_aoe2(int k, Drs *g, const u32 *pal2, u32 id1, u32 id2) {
	Slp *a = slp_load2(g, id1), *b = id2 ? slp_load2(g, id2) : NULL;
	/* las velas pueden traer varios cuadros de animación por dirección (ordenados por dirección): se toma el primero de cada una */
	if (!a || a->nframes <= 0 || (id2 && (!b || b->nframes < a->nframes || b->nframes % a->nframes))) return 0;
	int paso_b = b ? b->nframes / a->nframes : 1;
	int nf = MIN(a->nframes, 16);
	Sprite **fr = (Sprite **)calloc((size_t)nf, sizeof(Sprite *));
	if (!fr) return 0;
	for (int f = 0; f < nf; ++f) {
		int w, h, hx, hy;
		unsigned char *ra = reducir_aoe2(slp_frame(a, f), pal2, &w, &h, &hx, &hy);
		if (!ra) { for (int j = 0; j < f; ++j) { free(fr[j]->px); free(fr[j]->pc); free(fr[j]); } free(fr); return 0; }
		if (b) {
			/* el casco y las velas tienen el mismo ancla: se componen en un lienzo común (las velas encima) */
			int w2, h2, hx2, hy2;
			unsigned char *rb = reducir_aoe2(slp_frame(b, f * paso_b), pal2, &w2, &h2, &hx2, &hy2);
			if (rb) {
				int ax = MAX(hx, hx2), ay = MAX(hy, hy2), cw = ax + MAX(w - hx, w2 - hx2), ch = ay + MAX(h - hy, h2 - hy2);
				unsigned char *c = (unsigned char *)calloc((size_t)cw * ch, 4);
				if (c) {
					for (int pass = 0; pass < 2; ++pass) {
						const unsigned char *src = pass ? rb : ra; int sw = pass ? w2 : w, sh = pass ? h2 : h, ox = ax - (pass ? hx2 : hx), oy = ay - (pass ? hy2 : hy);
						for (int y = 0; y < sh; ++y) for (int x = 0; x < sw; ++x) if (src[((size_t)y * sw + x) * 4 + 3]) memcpy(c + ((size_t)(oy + y) * cw + ox + x) * 4, src + ((size_t)y * sw + x) * 4, 4);
					}
					free(ra); ra = c; w = cw; h = ch; hx = ax; hy = ay;
				}
				free(rb);
			}
		}
		fr[f] = a_sprite(ra, w, w, h, hx, hy);
		free(ra);
	}
	Slp *t = &arte_slp[k];
	free(t->frames);
	t->frames = fr; t->nframes = nf;
	return 1;
}

static void cargar_privado(void) {
	Drs g, ifz;
	memset(&g, 0, sizeof g); memset(&ifz, 0, sizeof ifz);
	if (!abrir_aoe2(&g, &ifz)) return;
	u32 rgb[256];
	if (pal_load(&ifz, 50500, rgb)) {
		int n = (cargar_aoe2(0, &g, rgb, ID2_CASTILLO, 0) ? 1 : 0) + (cargar_aoe2(1, &g, rgb, ID2_BOMBARDA, 0) ? 1 : 0) + (cargar_aoe2(2, &g, rgb, ID2_GALEON_CASCO, ID2_GALEON_VELAS) ? 1 : 0);
		if (n) arte_origen_txt = n == 3 ? "aoe2" : "aoe2 parcial";
		AOEN_LOG("[AOEN] arte: gráficos de Age of Empires II (datos del usuario): %d de 3", n);
	}
	drs_close(&g); drs_close(&ifz);
}

const char *arte_origen(void) { return arte_origen_txt; }

/* se llama cuando la paleta del juego (fb.pal) ya está puesta */
void arte_iniciar(void) {
	preparar_paleta();
	cargar_tira(0, arte_png_castillo, (int)(arte_png_castillo_fin - arte_png_castillo));
	cargar_tira(1, arte_png_bombarda, (int)(arte_png_bombarda_fin - arte_png_bombarda));
	cargar_tira(2, arte_png_galeon, (int)(arte_png_galeon_fin - arte_png_galeon));
	cargar_privado();   /* si están los datos de Age of Empires II del usuario, sustituyen al arte libre */
	arte_listo = 1;
}

Slp *arte_castillo(void) { return arte_listo && arte_slp[0].nframes ? &arte_slp[0] : NULL; }
Slp *arte_bombarda(void) { return arte_listo && arte_slp[1].nframes ? &arte_slp[1] : NULL; }
Slp *arte_galeon(void) { return arte_listo && (arte_slp[2].nframes == 8 || arte_slp[2].nframes == 9) ? &arte_slp[2] : NULL; }   /* 8 vistas (arte libre) o 9 de 16 direcciones (AoE II) */

/* El cuadro del galeón para una orientación del mundo (radianes, atan2(dy, dx)): ocho vistas, E, SE, S, SO, O, NO, N, NE en
 * pantalla. La proyección es x' = (x + y) * 32, y' = (x - y) * 16. */
int arte_galeon_cuadro(float angle) {
	float dx = dcosf(angle), dy = dsinf(angle);
	float sx = (dx + dy) * 32.0f, sy = (dx - dy) * 16.0f;
	float a = datan2f(sy, sx);   /* -pi..pi, 0 = hacia la derecha, positivo hacia abajo */
	int k = (int)floorf(a / 0.7853982f + 0.5f);
	return ((k % 8) + 8) % 8;
}

/* iconos de la interfaz: el propio dibujo reducido por la caja */
Sprite *arte_icono(EntType t) {
	Slp *s = t == E_CASTLE ? arte_castillo() : t == E_BOMBARD ? arte_bombarda() : t == E_GALLEON ? arte_galeon() : NULL;
	return s ? s->frames[t == E_GALLEON ? MIN(1, s->nframes - 1) : 0] : NULL;
}
