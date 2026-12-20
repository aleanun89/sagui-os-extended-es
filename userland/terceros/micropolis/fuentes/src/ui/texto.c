/* texto.c
 *
 * Micropolis para SaguiOS (D660) -- utilidades de dibujo de la interfaz: texto con caché de texturas, rectángulos
 * redondeados con las esquinas suavizadas (texturas de disco teñidas), sombras, iconos, botones y globos de ayuda.
 */

#include "ui.h"
#include "pintura.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef SAGUI_MICROPOLIS
#include "gui.h"
#endif

#define CACHE_N 512

Uint32 ui_acento = 0x3fae6au, ui_acento2 = 0x6fd396u, ui_sobre_acento = 0x0b1a10u;

typedef struct Entrada {
    unsigned hash;
    TTF_Font *f;
    Uint32 col;
    SDL_Texture *tex;
    int w, h;
    char *txt;
} Entrada;

static Entrada g_cache[CACHE_N];
static int g_cache_n;

static const char *const k_rutas_fuente[] = {
    "/fontes/DejaVuSans.ttf", "/apps/fuentes/DejaVuSans.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", NULL
};
static const char *const k_rutas_negrita[] = {
    "/fontes/DejaVuSans-Bold.ttf", "/apps/fuentes/DejaVuSans-Bold.ttf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", NULL
};

static TTF_Font *abrir_fuente(const char *const *rutas, int pt)
{
    int i;
#ifdef __ANDROID__
    /* D665: la fuente va con los datos del APK, copiados al almacenamiento interno (android.c) */
    {
        char r[512];
        const char *base = SDL_AndroidGetInternalStoragePath();
        TTF_Font *f;
        snprintf(r, sizeof(r), "%s/datos/fuentes/%s", base ? base : ".",
                 rutas == k_rutas_negrita ? "DejaVuSans-Bold.ttf" : "DejaVuSans.ttf");
        if ((f = TTF_OpenFont(r, pt)) != NULL) return f;
    }
#endif
    for (i = 0; rutas[i] != NULL; i++) {
        TTF_Font *f = TTF_OpenFont(rutas[i], pt);
        if (f != NULL) {
            return f;
        }
    }
    return NULL;
}

/* D674c: tamaño real de una fuente de «pt» puntos lógicos con la escala de la interfaz (k4 en cuartos). */
static int pt_real(const App *a, int pt)
{
    return layout_pt(a->k4, pt);
}

static void cerrar_fuentes(App *a)
{
    TTF_Font **f[6] = { &a->f_xs, &a->f_s, &a->f_n, &a->f_b, &a->f_t, &a->f_g };
    int i;
    for (i = 0; i < 6; i++) {
        if (*f[i] != NULL) TTF_CloseFont(*f[i]);
        *f[i] = NULL;
    }
}

/* Abre (o reabre, al cambiar la escala) las fuentes al tamaño real: nítidas, sin que la SDL las escale. */
int ui_fuentes(App *a)
{
    cerrar_fuentes(a);
    a->f_xs = abrir_fuente(k_rutas_negrita, pt_real(a, 9));
    a->f_s = abrir_fuente(k_rutas_fuente, pt_real(a, 11));
    a->f_n = abrir_fuente(k_rutas_fuente, pt_real(a, 13));
    a->f_b = abrir_fuente(k_rutas_negrita, pt_real(a, 13));
    a->f_t = abrir_fuente(k_rutas_negrita, pt_real(a, 16));
    a->f_g = abrir_fuente(k_rutas_negrita, pt_real(a, 20));
    return (a->f_xs && a->f_s && a->f_n && a->f_b && a->f_t && a->f_g) ? 0 : -1;
}

/* ---- escala de la interfaz (D674c) ----
 * Con k4 > 4 el renderizador trabaja en coordenadas lógicas (pantalla / k) y la SDL las amplía; lo que tiene que verse
 * nítido (texto, iconos, mapa) se dibuja con el tamaño lógico desactivado, en píxeles reales: ui_fis_ini / ui_fis_fin. */
static int fis_on(const App *a)
{
    return a->k4 > 4 && a->fis_w > 0 && a->W > 0 && a->fis_w != a->W;
}

int ui_fx(const App *a, int x)
{
    return fis_on(a) ? (int)((long long)x * a->fis_w / a->W) : x;
}

int ui_fy(const App *a, int y)
{
    return fis_on(a) ? (int)((long long)y * a->fis_h / a->H) : y;
}

void ui_raton(const App *a, int *x, int *y)
{
#ifdef __ANDROID__
    (void)a; (void)x; (void)y;           /* la SDL real ya devuelve el ratón en coordenadas lógicas */
#else
    if (fis_on(a)) {
        *x = (int)((long long)*x * a->W / a->fis_w);
        *y = (int)((long long)*y * a->H / a->fis_h);
    }
#endif
}

int ui_fis_ini(App *a, FisEstado *e)
{
    if (!fis_on(a)) return 0;
    e->hay = SDL_RenderIsClipEnabled(a->ren);
    if (e->hay) {
        SDL_Rect c;
        SDL_RenderGetClipRect(a->ren, &e->clip);
        c.x = ui_fx(a, e->clip.x); c.y = ui_fy(a, e->clip.y);
        c.w = ui_fx(a, e->clip.x + e->clip.w) - c.x;
        c.h = ui_fy(a, e->clip.y + e->clip.h) - c.y;
        SDL_RenderSetLogicalSize(a->ren, 0, 0);
        SDL_RenderSetClipRect(a->ren, &c);
    } else {
        SDL_RenderSetLogicalSize(a->ren, 0, 0);
    }
    return 1;
}

void ui_fis_fin(App *a, FisEstado *e)
{
    SDL_RenderSetLogicalSize(a->ren, a->W, a->H);
    if (e->hay) SDL_RenderSetClipRect(a->ren, &e->clip);
}

Uint32 ui_mezcla(Uint32 a, Uint32 b, int t)
{
    return lz_mezcla(a | 0xff000000u, b | 0xff000000u, t) & 0xffffffu;
}

static int luminancia(Uint32 c)
{
    return (int)((((c >> 16) & 255) * 77 + ((c >> 8) & 255) * 150 + (c & 255) * 29) >> 8);
}

void ui_tema(void)
{
    Uint32 acc = 0x3fae6au;
#ifdef SAGUI_MICROPOLIS
    esq_recargar();                       /* si falla, queda el esquema «SaguiOS» de serie */
    acc = sagui_esq.destaque & 0xffffffu;
#endif
    /* sobre el fondo oscuro, el acento tiene que verse: se aclara hasta una luminancia mínima */
    {
        int i;
        for (i = 0; i < 10 && luminancia(acc) < 120; i++) acc = ui_mezcla(acc, 0xffffffu, 40);
    }
    ui_acento = acc;
    ui_acento2 = ui_mezcla(acc, 0xffffffu, 70);
    ui_sobre_acento = luminancia(acc) > 150 ? 0x0e1612u : 0xffffffu;
}

void ui_limpiar_cache(App *a)
{
    int i;
    (void)a;
    for (i = 0; i < g_cache_n; i++) {
        if (g_cache[i].tex) {
            SDL_DestroyTexture(g_cache[i].tex);
        }
        free(g_cache[i].txt);
    }
    memset(g_cache, 0, sizeof(g_cache));
    g_cache_n = 0;
}

static unsigned hash_txt(const char *t, Uint32 col, const TTF_Font *f)
{
    unsigned h = 2166136261u ^ col ^ (unsigned)(size_t)f;
    while (*t) {
        h = (h ^ (unsigned char)*t++) * 16777619u;
    }
    return h;
}

static Entrada *buscar(App *a, TTF_Font *f, const char *t, Uint32 col)
{
    unsigned h = hash_txt(t, col, f);
    int i;
    SDL_Surface *s;
    SDL_Color c;
    Entrada *e;

    for (i = 0; i < g_cache_n; i++) {
        if (g_cache[i].hash == h && g_cache[i].f == f && g_cache[i].col == col &&
            strcmp(g_cache[i].txt, t) == 0) {
            return &g_cache[i];
        }
    }
    if (g_cache_n >= CACHE_N) {
        ui_limpiar_cache(a);
    }
    c.r = (col >> 16) & 255; c.g = (col >> 8) & 255; c.b = col & 255; c.a = 255;
    s = TTF_RenderUTF8_Blended(f, t, c);
    if (s == NULL) {
        return NULL;
    }
    e = &g_cache[g_cache_n++];
    e->hash = h; e->f = f; e->col = col;
    e->tex = SDL_CreateTextureFromSurface(a->ren, s);
    if (e->tex) SDL_SetTextureBlendMode(e->tex, SDL_BLENDMODE_BLEND);   /* sin esto, cada texto lleva una caja negra */
    e->w = s->w; e->h = s->h;
    e->txt = strdup(t);
    SDL_FreeSurface(s);
    return e;
}

int ui_ancho(App *a, TTF_Font *f, const char *t)
{
    int w = 0, h = 0;
    TTF_SizeUTF8(f, t, &w, &h);
    return a->k4 > 4 ? (w * 4 + a->k4 - 1) / a->k4 : w;     /* D674c: en unidades lógicas */
}

/* Un alto en píxeles reales de fuente, en unidades lógicas. */
int ui_alto_l(const App *a, int h)
{
    return a->k4 > 4 ? (h * 4 + a->k4 / 2) / a->k4 : h;
}

void ui_texto(App *a, TTF_Font *f, const char *t, int x, int y, Uint32 col)
{
    Entrada *e;
    SDL_Rect d;

    if (t == NULL || t[0] == 0) {
        return;
    }
    e = buscar(a, f, t, col);
    if (e == NULL || e->tex == NULL) {
        return;
    }
    d.x = x; d.y = y; d.w = e->w; d.h = e->h;
    if (fis_on(a)) {            /* D674c: píxeles reales, 1:1 */
        FisEstado fe;
        d.x = ui_fx(a, x); d.y = ui_fy(a, y);
        ui_fis_ini(a, &fe);
        SDL_RenderCopy(a->ren, e->tex, NULL, &d);
        ui_fis_fin(a, &fe);
        return;
    }
    SDL_RenderCopy(a->ren, e->tex, NULL, &d);
}

/* D674b: etiqueta en mayúsculas con tilde. La fuente trae Á É Í Ó Ú Ñ Ü, pero la SDL_ttf recorta lo que sube por encima del
 * ascendente de la fuente: con 9 px la tilde de la Ó se perdía y salía «EDUCACION». Se dibuja la letra base y la marca
 * (tilde, virgulilla o diéresis) aparte, sobre la altura de las mayúsculas. */
void ui_texto_mayus(App *a, TTF_Font *f, const char *t, int x, int y, Uint32 col)
{
    const unsigned char *p = (const unsigned char *)t;
    char run[160];
    int n = 0, cap = ui_alto_l(a, TTF_FontAscent(f)) * 4 / 5;

    if (t == NULL) return;
    while (*p) {
        char base = 0, marca = 0;
        if (p[0] == 0xC3 && p[1]) {
            switch (p[1]) {
                case 0x81: base = 'A'; marca = '\''; break;
                case 0x89: base = 'E'; marca = '\''; break;
                case 0x8D: base = 'I'; marca = '\''; break;
                case 0x93: base = 'O'; marca = '\''; break;
                case 0x9A: base = 'U'; marca = '\''; break;
                case 0x91: base = 'N'; marca = '~'; break;
                case 0x9C: base = 'U'; marca = '"'; break;
                default: break;
            }
        }
        if (base == 0) {
            if (n < (int)sizeof(run) - 1) run[n++] = (char)*p;
            p++;
            continue;
        }
        p += 2;
        run[n] = 0;
        ui_texto(a, f, run, x, y, col);
        x += ui_ancho(a, f, run);
        n = 0;
        {
            char b[2] = { base, 0 };
            int w = ui_ancho(a, f, b), cx = x + w / 2, ya = y + ui_alto_l(a, TTF_FontAscent(f)) - cap - 3;
            ui_texto(a, f, b, x, y, col);
            int mh = a->k4 > 4 ? (a->k4 + 3) / 4 : 1;      /* D674c: la marca crece con la escala (1 px a 100 %, 2 px a 125 % o más) */
            if (marca == '\'') {
                ui_rect_a(a, (SDL_Rect){ cx, ya - mh + 1, 2 * mh, mh }, col, 255);
                ui_rect_a(a, (SDL_Rect){ cx - mh, ya + 1, 2 * mh, mh }, col, 255);
            } else if (marca == '~') {
                ui_rect_a(a, (SDL_Rect){ cx - 2 * mh, ya + 1, 2 * mh, mh }, col, 255);
                ui_rect_a(a, (SDL_Rect){ cx, ya - mh + 1, 2 * mh, mh }, col, 255);
            } else {
                ui_rect_a(a, (SDL_Rect){ cx - 2 * mh, ya, mh, mh }, col, 255);
                ui_rect_a(a, (SDL_Rect){ cx + mh, ya, mh, mh }, col, 255);
            }
            x += w;
        }
    }
    run[n] = 0;
    ui_texto(a, f, run, x, y, col);
}

void ui_texto_c(App *a, TTF_Font *f, const char *t, SDL_Rect r, Uint32 col)
{
    int w = ui_ancho(a, f, t);
    int h = ui_alto_l(a, TTF_FontHeight(f));
    ui_texto(a, f, t, r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, col);
}

void ui_texto_d(App *a, TTF_Font *f, const char *t, int xder, int y, Uint32 col)
{
    ui_texto(a, f, t, xder - ui_ancho(a, f, t), y, col);
}

void ui_rect(App *a, SDL_Rect r, Uint32 col)
{
    SDL_SetRenderDrawBlendMode(a->ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(a->ren, (col >> 16) & 255, (col >> 8) & 255, col & 255, 255);
    SDL_RenderFillRect(a->ren, &r);
}

void ui_rect_a(App *a, SDL_Rect r, Uint32 col, int alfa)
{
    if (alfa >= 255) { ui_rect(a, r, col); return; }
    if (alfa <= 0 || r.w <= 0 || r.h <= 0) return;
    SDL_SetRenderDrawBlendMode(a->ren, SDL_BLENDMODE_BLEND);
    SDL_SetRenderDrawColor(a->ren, (col >> 16) & 255, (col >> 8) & 255, col & 255, (Uint8)alfa);
    SDL_RenderFillRect(a->ren, &r);
    SDL_SetRenderDrawBlendMode(a->ren, SDL_BLENDMODE_NONE);
}

void ui_marco(App *a, SDL_Rect r, Uint32 col)
{
    SDL_SetRenderDrawBlendMode(a->ren, SDL_BLENDMODE_NONE);
    SDL_SetRenderDrawColor(a->ren, (col >> 16) & 255, (col >> 8) & 255, col & 255, 255);
    SDL_RenderDrawRect(a->ren, &r);
}

void ui_marco_a(App *a, SDL_Rect r, Uint32 col, int alfa)
{
    ui_rect_a(a, (SDL_Rect){ r.x, r.y, r.w, 1 }, col, alfa);
    ui_rect_a(a, (SDL_Rect){ r.x, r.y + r.h - 1, r.w, 1 }, col, alfa);
    ui_rect_a(a, (SDL_Rect){ r.x, r.y + 1, 1, r.h - 2 }, col, alfa);
    ui_rect_a(a, (SDL_Rect){ r.x + r.w - 1, r.y + 1, 1, r.h - 2 }, col, alfa);
}

/* ---- discos suavizados (esquinas y círculos) ---- */

#define DISCO_MAX 64
static SDL_Texture *g_disco[DISCO_MAX + 1];

static SDL_Texture *disco(App *a, int r)
{
    if (r < 1) r = 1;
    if (r > DISCO_MAX) r = DISCO_MAX;
    if (g_disco[r] == NULL) {
        int lado = 2 * r;
        uint32_t *px = calloc((size_t)lado * lado, 4);
        Lienzo l;
        if (px == NULL) return NULL;
        l.px = px; l.w = lado; l.h = lado;
        lz_circulo(&l, (float)r, (float)r, (float)r, 0xffffffffu);
        g_disco[r] = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, lado, lado);
        if (g_disco[r]) {
            SDL_UpdateTexture(g_disco[r], NULL, px, lado * 4);
            SDL_SetTextureBlendMode(g_disco[r], SDL_BLENDMODE_BLEND);
        }
        free(px);
    }
    return g_disco[r];
}

static void tenir(SDL_Texture *t, Uint32 col, int alfa)
{
    SDL_SetTextureColorMod(t, (col >> 16) & 255, (col >> 8) & 255, col & 255);
    SDL_SetTextureAlphaMod(t, (Uint8)(alfa < 0 ? 0 : (alfa > 255 ? 255 : alfa)));
}

void ui_circulo(App *a, int cx, int cy, int radio, Uint32 col, int alfa)
{
    SDL_Texture *t = disco(a, radio);
    SDL_Rect d = { cx - radio, cy - radio, 2 * radio, 2 * radio };
    if (t == NULL) return;
    tenir(t, col, alfa);
    SDL_RenderCopy(a->ren, t, NULL, &d);
}

void ui_redondo(App *a, SDL_Rect r, int radio, Uint32 col, int alfa)
{
    SDL_Texture *t;
    if (r.w <= 0 || r.h <= 0 || alfa <= 0) return;
    if (radio > r.w / 2) radio = r.w / 2;
    if (radio > r.h / 2) radio = r.h / 2;
    if (radio <= 0) { ui_rect_a(a, r, col, alfa); return; }
    t = disco(a, radio);
    if (t == NULL) { ui_rect_a(a, r, col, alfa); return; }
    tenir(t, col, alfa);
    {
        SDL_Rect q[4] = { { 0, 0, radio, radio }, { radio, 0, radio, radio }, { 0, radio, radio, radio }, { radio, radio, radio, radio } };
        SDL_Rect d[4] = { { r.x, r.y, radio, radio }, { r.x + r.w - radio, r.y, radio, radio },
                          { r.x, r.y + r.h - radio, radio, radio }, { r.x + r.w - radio, r.y + r.h - radio, radio, radio } };
        int i;
        for (i = 0; i < 4; i++) SDL_RenderCopy(a->ren, t, &q[i], &d[i]);
    }
    /* el resto, en tres franjas que no se solapan (el alfa no se suma) */
    ui_rect_a(a, (SDL_Rect){ r.x + radio, r.y, r.w - 2 * radio, r.h }, col, alfa);
    ui_rect_a(a, (SDL_Rect){ r.x, r.y + radio, radio, r.h - 2 * radio }, col, alfa);
    ui_rect_a(a, (SDL_Rect){ r.x + r.w - radio, r.y + radio, radio, r.h - 2 * radio }, col, alfa);
}

void ui_redondo_b(App *a, SDL_Rect r, int radio, Uint32 fondo, Uint32 borde)
{
    ui_redondo(a, r, radio, borde, 255);
    ui_redondo(a, (SDL_Rect){ r.x + 1, r.y + 1, r.w - 2, r.h - 2 }, radio > 1 ? radio - 1 : 0, fondo, 255);
}

void ui_sombra(App *a, SDL_Rect r, int radio, int fuerza)
{
    int i;
    for (i = 4; i >= 1; i--) {
        SDL_Rect q = { r.x - i * 2, r.y - i * 2 + 4, r.w + i * 4, r.h + i * 4 };
        ui_redondo(a, q, radio + i * 2, 0x000000u, fuerza / (i + 1));
    }
}

/* ---- iconos ---- */

static void soltar_iconos(App *a)
{
    int i;
    for (i = 0; i < ICO_N; i++) {
        if (a->ico32[i]) SDL_DestroyTexture(a->ico32[i]);
        if (a->ico20[i]) SDL_DestroyTexture(a->ico20[i]);
        a->ico32[i] = a->ico20[i] = NULL;
    }
}

/* Los iconos se pintan al tamaño real (32 y 20 por la escala): son vectoriales y salen nítidos a cualquier tamaño. */
int ui_iconos(App *a)
{
    static uint32_t px[128 * 128];
    int i, l32 = pt_real(a, 32), l20 = pt_real(a, 20);

    soltar_iconos(a);
    if (l32 > 128) l32 = 128;
    if (l20 > 128) l20 = 128;
    for (i = 0; i < ICO_N; i++) {
        icono_pintar(i, px, l32);
        a->ico32[i] = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, l32, l32);
        if (a->ico32[i] == NULL) return -1;
        SDL_UpdateTexture(a->ico32[i], NULL, px, l32 * 4);
        SDL_SetTextureBlendMode(a->ico32[i], SDL_BLENDMODE_BLEND);
        icono_pintar(i, px, l20);
        a->ico20[i] = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, l20, l20);
        if (a->ico20[i] == NULL) return -1;
        SDL_UpdateTexture(a->ico20[i], NULL, px, l20 * 4);
        SDL_SetTextureBlendMode(a->ico20[i], SDL_BLENDMODE_BLEND);
    }
    return 0;
}

void ui_icono(App *a, int id, int x, int y, int lado, Uint32 col, int alfa)
{
    SDL_Texture *t;
    SDL_Rect d = { x, y, lado, lado };
    if (id < 0 || id >= ICO_N) return;
    t = lado >= 28 ? a->ico32[id] : a->ico20[id];
    if (t == NULL) return;
    if (id >= ICO_PRIMERO_UI) tenir(t, col, alfa);
    else tenir(t, 0xffffffu, alfa);
    if (fis_on(a)) {            /* D674c: el icono ya está al tamaño real */
        FisEstado fe;
        d.x = ui_fx(a, x); d.y = ui_fy(a, y);
        d.w = ui_fx(a, x + lado) - d.x; d.h = ui_fy(a, y + lado) - d.y;
        ui_fis_ini(a, &fe);
        SDL_RenderCopy(a->ren, t, NULL, &d);
        ui_fis_fin(a, &fe);
        return;
    }
    SDL_RenderCopy(a->ren, t, NULL, &d);
}

/* ---- botones ---- */

int ui_dentro(SDL_Rect r, int x, int y)
{
    return x >= r.x && y >= r.y && x < r.x + r.w && y < r.y + r.h;
}

int ui_hover(App *a, SDL_Rect r)
{
    return !a->bloquea && ui_dentro(r, a->mx, a->my);
}

int ui_clic(App *a, SDL_Rect r)
{
    if (!a->bloquea && a->click && a->click_btn == SDL_BUTTON_LEFT && ui_dentro(r, a->click_x, a->click_y)) {
        a->click = 0;
        return 1;
    }
    return 0;
}

int ui_boton(App *a, SDL_Rect r, const char *t, int estilo, const char *pista)
{
    int hover = ui_hover(a, r);
    Uint32 fondo, texto = C_TEXTO;

    if (estilo == 1) {
        fondo = hover ? C_ACENTO2 : C_ACENTO;
        texto = ui_sobre_acento;
        ui_redondo(a, r, 6, fondo, 255);
    } else if (estilo == 2) {
        if (hover) ui_redondo(a, r, 6, C_HOVER, 255);
    } else {
        ui_redondo_b(a, r, 6, hover ? C_HOVER : C_CARTA, C_BORDE);
    }
    ui_texto_c(a, estilo == 1 ? a->f_b : a->f_n, t, r, texto);
    if (hover && pista != NULL) {
        snprintf(a->ayuda, sizeof(a->ayuda), "%s", pista);
    }
    return ui_clic(a, r);
}

int ui_boton_ico(App *a, SDL_Rect r, int ico, int activo, const char *pista)
{
    int hover = ui_hover(a, r);
    if (activo) ui_redondo(a, r, 7, C_ACENTO, 255);
    else if (hover) ui_redondo(a, r, 7, C_HOVER, 255);
    ui_icono(a, ico, r.x + (r.w - 20) / 2, r.y + (r.h - 20) / 2, 20, activo ? ui_sobre_acento : (hover ? 0xffffffu : 0xc9d2dcu), 255);
    if (hover && pista != NULL) {
        snprintf(a->ayuda, sizeof(a->ayuda), "%s", pista);
        ui_globo(a, r, pista, NULL, NULL, 0);
    }
    return ui_clic(a, r);
}

/* ---- globo de ayuda ---- */

void ui_globo(App *a, SDL_Rect ancla, const char *titulo, const char *l1, const char *l2, Uint32 col)
{
    a->tip_on = 1;
    a->tip_ancla = ancla;
    snprintf(a->tip_titulo, sizeof(a->tip_titulo), "%s", titulo ? titulo : "");
    snprintf(a->tip_l1, sizeof(a->tip_l1), "%s", l1 ? l1 : "");
    snprintf(a->tip_l2, sizeof(a->tip_l2), "%s", l2 ? l2 : "");
    a->tip_col = col;
}

void ui_globo_dibujar(App *a)
{
    int w, h, x, y;
    SDL_Rect r;
    if (!a->tip_on) return;
    w = ui_ancho(a, a->f_b, a->tip_titulo);
    if (a->tip_l1[0] && ui_ancho(a, a->f_s, a->tip_l1) > w) w = ui_ancho(a, a->f_s, a->tip_l1);
    if (a->tip_l2[0] && ui_ancho(a, a->f_s, a->tip_l2) > w) w = ui_ancho(a, a->f_s, a->tip_l2);
    w += 22;
    h = 26 + (a->tip_l1[0] ? 17 : 0) + (a->tip_l2[0] ? 16 : 0);
    /* a la derecha del ancla; si no cabe, debajo o a la izquierda */
    x = a->tip_ancla.x + a->tip_ancla.w + 8;
    y = a->tip_ancla.y + (a->tip_ancla.h - h) / 2;
    if (x + w > a->W - 4) {
        x = a->tip_ancla.x + (a->tip_ancla.w - w) / 2;
        y = a->tip_ancla.y + a->tip_ancla.h + 6;
    }
    if (x + w > a->W - 4) x = a->W - 4 - w;
    if (x < 4) x = 4;
    if (y + h > a->H - 4) y = a->tip_ancla.y - h - 6;
    if (y < 4) y = 4;
    r = (SDL_Rect){ x, y, w, h };
    ui_sombra(a, r, 7, 90);
    ui_redondo_b(a, r, 7, 0x0b0e12u, C_BORDE);
    if (a->tip_col) ui_redondo(a, (SDL_Rect){ x + 1, y + 6, 3, h - 12 }, 1, a->tip_col, 255);
    ui_texto(a, a->f_b, a->tip_titulo, x + 11, y + 5, C_TEXTO);
    if (a->tip_l1[0]) ui_texto(a, a->f_s, a->tip_l1, x + 11, y + 24, a->tip_col ? a->tip_col : C_TENUE);
    if (a->tip_l2[0]) ui_texto(a, a->f_s, a->tip_l2, x + 11, y + 40, C_TENUE);
    a->tip_on = 0;
}

char *ui_num(char *buf, int n)
{
    char t[24];
    int i, j = 0, l, neg = n < 0;

    if (neg) {
        n = -n;
    }
    snprintf(t, sizeof(t), "%d", n);
    l = (int)strlen(t);
    if (neg) {
        buf[j++] = '-';
    }
    for (i = 0; i < l; i++) {
        if (i > 0 && (l - i) % 3 == 0) {
            buf[j++] = '.';
        }
        buf[j++] = t[i];
    }
    buf[j] = 0;
    return buf;
}
