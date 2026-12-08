// SPDX-License-Identifier: GPL-2.0-or-later
/* sdl12_sobre2.c - SDL 1.2 (lo que usan los juegos con OpenGL) sobre la SDL 2 del SaguiOS (D543).
 * Ver SDL.h. Este fichero incluye la SDL 2 sola: los nombres de 1.2 que chocan llevan el prefijo SDL12_. */
#include "../libsdl2/SDL.h"
#include "../libsdl2/SDL_image.h"
#include "sdl12_tipos.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static SDL_Window *janela;
static SDL_GLContext ctx;
static SDL_Surface tela_falsa;
static SDL_PixelFormat tela_fmt;
static int repetir = 0, unicode_on = 0, quer_captura = 0;
static SDL_Event pendente;
static int tem_pendente;

SDL_Surface *SDL12_SetVideoMode(int w, int h, int bpp, Uint32 flags)
{
    (void)bpp;
    if (janela) { SDL_GL_DeleteContext(ctx); SDL_DestroyWindow(janela); janela = NULL; ctx = NULL; }
    Uint32 f = SDL_WINDOW_OPENGL | ((flags & 0x80000000u) ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
    janela = SDL_CreateWindow("SaguiOS", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, w, h, f);
    if (!janela) return NULL;
    ctx = SDL_GL_CreateContext(janela);
    if (!ctx) return NULL;
    SDL_GL_SetSwapInterval(1);
    tela_fmt.BitsPerPixel = 32; tela_fmt.BytesPerPixel = 4;
    tela_falsa.format = &tela_fmt; tela_falsa.w = w; tela_falsa.h = h;
    return &tela_falsa;
}

void SDL12_GL_SwapBuffers(void) { if (janela) SDL_GL_SwapWindow(janela); }
void SDL12_WM_SetCaption(const char *t, const char *i) { (void)i; if (janela && t) SDL_SetWindowTitle(janela, t); }
int SDL12_WM_GrabInput(int modo)
{
    if (modo == -1) return quer_captura;
    quer_captura = modo == 1;
    SDL_SetRelativeMouseMode(quer_captura ? SDL_TRUE : SDL_FALSE);
    return quer_captura;
}
int SDL12_EnableKeyRepeat(int retardo, int intervalo) { (void)intervalo; repetir = retardo > 0; return 0; }
int SDL12_EnableUNICODE(int on) { int a = unicode_on; if (on >= 0) unicode_on = on; return a; }
int SDL12_SetGamma(float r, float g, float b) { (void)r; (void)g; (void)b; return 0; }
int SDL12_GetModState(void) { return (int)SDL_GetModState(); }

/* teclas de SDL 2 a los códigos de SDL 1.2 */
static int tecla12(SDL_Keycode k)
{
    if (k < 0x40000000) return (int)k;   /* ASCII: igual en las dos */
    switch (k) {
    case SDLK_UP: return 273; case SDLK_DOWN: return 274; case SDLK_RIGHT: return 275; case SDLK_LEFT: return 276;
    case SDLK_INSERT: return 277; case SDLK_HOME: return 278; case SDLK_END: return 279;
    case SDLK_PAGEUP: return 280; case SDLK_PAGEDOWN: return 281;
    case SDLK_F1: return 282; case SDLK_F2: return 283; case SDLK_F3: return 284; case SDLK_F4: return 285;
    case SDLK_F5: return 286; case SDLK_F6: return 287; case SDLK_F7: return 288; case SDLK_F8: return 289;
    case SDLK_F9: return 290; case SDLK_F10: return 291; case SDLK_F11: return 292; case SDLK_F12: return 293;
    case SDLK_KP_0: return 256; case SDLK_KP_1: return 257; case SDLK_KP_2: return 258; case SDLK_KP_3: return 259;
    case SDLK_KP_4: return 260; case SDLK_KP_5: return 261; case SDLK_KP_6: return 262; case SDLK_KP_7: return 263;
    case SDLK_KP_8: return 264; case SDLK_KP_9: return 265; case SDLK_KP_PERIOD: return 266;
    case SDLK_KP_DIVIDE: return 267; case SDLK_KP_MULTIPLY: return 268; case SDLK_KP_MINUS: return 269;
    case SDLK_KP_PLUS: return 270; case SDLK_KP_ENTER: return 271;
    case SDLK_NUMLOCKCLEAR: return 300; case SDLK_CAPSLOCK: return 301; case SDLK_SCROLLLOCK: return 302;
    case SDLK_RSHIFT: return 303; case SDLK_LSHIFT: return 304; case SDLK_RCTRL: return 305; case SDLK_LCTRL: return 306;
    case SDLK_RALT: return 307; case SDLK_LALT: return 308; case SDLK_RGUI: return 309; case SDLK_LGUI: return 310;
    case SDLK_PAUSE: return 19;
    default: return 0;
    }
}

static int siguiente(SDL_Event *e)
{
    if (tem_pendente) { *e = pendente; tem_pendente = 0; return 1; }
    return SDL_PollEvent(e);
}

int SDL12_PollEvent(SDL12_Event *out)
{
    SDL_Event e;
    while (siguiente(&e)) {
        switch (e.type) {
        case SDL_QUIT:
            out->type = SDL12_QUIT; return 1;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_CLOSE) { out->type = SDL12_QUIT; return 1; }
            if (e.window.event == SDL_WINDOWEVENT_SIZE_CHANGED && janela) {
                /* El tamaño de dibujo nuevo (F11 del kernel, maximizar), como el SDL_VIDEORESIZE de la 1.2. */
                int dw = 0, dh = 0;
                SDL_GL_GetDrawableSize(janela, &dw, &dh);
                if (dw > 0 && dh > 0) {
                    out->type = SDL12_VIDEORESIZE; out->resize.w = dw; out->resize.h = dh;
                    return 1;
                }
            }
            break;
        case SDL_KEYDOWN:
        case SDL_KEYUP: {
            int s = tecla12(e.key.keysym.sym);
            if (!s) break;
            if (e.type == SDL_KEYDOWN && e.key.repeat && !repetir) break;
            memset(out, 0, sizeof *out);
            out->type = e.type == SDL_KEYDOWN ? SDL12_KEYDOWN : SDL12_KEYUP;
            out->key.state = e.type == SDL_KEYDOWN ? 1 : 0;
            out->key.keysym.sym = s;
            out->key.keysym.mod = (int)e.key.keysym.mod;
            if (e.type == SDL_KEYDOWN && unicode_on) {
                /* en la SDL 2 el texto llega como evento aparte justo después: se le pega a la tecla */
                SDL_Event t;
                if (SDL_PollEvent(&t)) {
                    if (t.type == SDL_TEXTINPUT) out->key.keysym.unicode = (unsigned char)t.text.text[0];
                    else { pendente = t; tem_pendente = 1; }
                }
            }
            return 1;
        }
        case SDL_MOUSEMOTION:
            memset(out, 0, sizeof *out);
            out->type = SDL12_MOUSEMOTION;
            out->motion.state = (uint8_t)e.motion.state;
            out->motion.x = (uint16_t)e.motion.x; out->motion.y = (uint16_t)e.motion.y;
            out->motion.xrel = (int16_t)e.motion.xrel; out->motion.yrel = (int16_t)e.motion.yrel;
            return 1;
        case SDL_MOUSEBUTTONDOWN:
        case SDL_MOUSEBUTTONUP:
            /* el sistema suelta la captura (Ctrl+Alt, otra ventana): el siguiente clic la vuelve a pedir */
            if (e.type == SDL_MOUSEBUTTONDOWN && quer_captura && !SDL_GetRelativeMouseMode()) SDL_SetRelativeMouseMode(SDL_TRUE);
            memset(out, 0, sizeof *out);
            out->type = e.type == SDL_MOUSEBUTTONDOWN ? SDL12_MOUSEBUTTONDOWN : SDL12_MOUSEBUTTONUP;
            out->button.button = e.button.button;   /* 1 izquierdo, 2 central, 3 derecho: como en 1.2 */
            out->button.state = e.type == SDL_MOUSEBUTTONDOWN ? 1 : 0;
            out->button.x = (uint16_t)e.button.x; out->button.y = (uint16_t)e.button.y;
            return 1;
        case SDL_MOUSEWHEEL: {
            /* la rueda de 1.2 son los botones 4 (arriba) y 5 (abajo): se entrega la pulsación y, con ella, la suelta */
            static int suelta;
            memset(out, 0, sizeof *out);
            if (!e.wheel.y) break;
            out->type = SDL12_MOUSEBUTTONDOWN;
            out->button.button = e.wheel.y > 0 ? 4 : 5;
            out->button.state = 1;
            (void)suelta;
            return 1;
        }
        default: break;
        }
    }
    return 0;
}

/* La SDL 2 del SaguiOS solo tiene superficies de 8 y de 32 bits (IMG_Load da siempre ARGB8888): los juegos de SDL 1.2 que
 * pedían 24 bits (texturas RGB para OpenGL, capturas) usan estas dos funciones, que trabajan con un buffer RGB apretado. */
unsigned char *SDL12_IMG_LoadRGB(const char *ruta, int *w, int *h)
{
    SDL_Surface *s = IMG_Load(ruta);
    if (!s) return NULL;
    unsigned char *rgb = (unsigned char *)malloc((size_t)s->w * s->h * 3);
    if (!rgb) { SDL_FreeSurface(s); return NULL; }
    for (int y = 0; y < s->h; y++) {
        const Uint8 *q = (const Uint8 *)s->pixels + (size_t)y * s->pitch;
        Uint8 *o = rgb + (size_t)y * s->w * 3;
        for (int x = 0; x < s->w; x++) {   /* ARGB8888 de la arquitectura pequena en memoria: B G R A */
            o[x * 3] = q[x * 4 + 2]; o[x * 3 + 1] = q[x * 4 + 1]; o[x * 3 + 2] = q[x * 4];
        }
    }
    *w = s->w; *h = s->h;
    SDL_FreeSurface(s);
    return rgb;
}

/* BMP de 24 bits desde un buffer RGB apretado con la fila de arriba primero (0 = la de abajo primero, como lee glReadPixels). */
int SDL12_SaveRGB_BMP(const char *ruta, const unsigned char *rgb, int w, int h, int abajo_primero)
{
    FILE *f = fopen(ruta, "wb");
    if (!f) return -1;
    int fila = (w * 3 + 3) & ~3;
    unsigned tam = 54u + (unsigned)fila * h;
    unsigned char cab[54];
    memset(cab, 0, sizeof cab);
    cab[0] = 'B'; cab[1] = 'M';
    memcpy(cab + 2, &tam, 4);
    unsigned off = 54, dib = 40; short planos = 1, bits = 24;
    memcpy(cab + 10, &off, 4); memcpy(cab + 14, &dib, 4);
    memcpy(cab + 18, &w, 4); memcpy(cab + 22, &h, 4);
    memcpy(cab + 26, &planos, 2); memcpy(cab + 28, &bits, 2);
    fwrite(cab, 1, 54, f);
    unsigned char *lin = (unsigned char *)calloc(1, fila);
    for (int y = 0; y < h; y++) {   /* el BMP guarda la fila de abajo primero */
        const unsigned char *o = rgb + (size_t)(abajo_primero ? y : h - 1 - y) * w * 3;
        for (int x = 0; x < w; x++) { lin[x * 3] = o[x * 3 + 2]; lin[x * 3 + 1] = o[x * 3 + 1]; lin[x * 3 + 2] = o[x * 3]; }
        fwrite(lin, 1, fila, f);
    }
    free(lin);
    fclose(f);
    return 0;
}

SDL_Thread *SDL12_CreateThread(int (*fn)(void *), void *datos) { return SDL_CreateThread(fn, "hilo", datos); }
void SDL12_KillThread(SDL_Thread *t) { if (t) SDL_DetachThread(t); }
