// SPDX-License-Identifier: GPL-2.0-or-later
/* SDL.h - la API de SDL 1.2 que usan los juegos con OpenGL, sobre la SDL 2 del SaguiOS (D543).
 *
 * Es la otra cara de userland/libsdl12 (que es una SDL 1.2 propia, de superficies por software
 * para juegos 2D): esta traduce SDL 1.2 a la SDL 2 de userland/libsdl2 (ventana con contexto de
 * OpenGL ES 1.1, audio, hilos), pensada para los juegos que piden OpenGL 1.x (con
 * userland/libglcompat). Solo lo que esos juegos usan:
 *   vídeo   SDL_SetVideoMode(SDL_OPENGL), SDL_GL_SwapBuffers, SDL_WM_*, SDL_ShowCursor, SDL_SetGamma (no hace nada)
 *   eventos SDL_Event de SDL 1.2 (key.keysym.sym con los códigos de 1.2, unicode, motion.xrel, button.button
 *           con la rueda como botones 4 y 5), SDL_EnableKeyRepeat, SDL_EnableUNICODE, SDL_GetModState
 *   hilos   SDL_CreateThread(fn, datos), SDL_KillThread (deja el hilo dormido), SDL_mutexP
 *   imagen  SDL12_IMG_LoadRGB y SDL12_SaveRGB_BMP: la SDL 2 del sistema no tiene superficies de 24 bits
 * Lo demás (SDL_Surface, SDL_CreateRGBSurface, SDL_SaveBMP, hilos, semáforos, SDL_mixer, SDL_image)
 * es la SDL 2 tal cual. Los nombres que cambian de forma se redefinen aquí con macros: este
 * fichero solo se incluye desde el juego; sdl12_sobre2.c incluye la SDL 2 sola y sdl12_tipos.h. */
#ifndef SAGUI_SDL12_SOBRE2_H
#define SAGUI_SDL12_SOBRE2_H

#include "../libsdl2/SDL.h"
#include "sdl12_tipos.h"

#ifdef __cplusplus
extern "C" {
#endif

/* eventos y teclado de 1.2 */
#define SDL_Event              SDL12_Event
#define SDL_PollEvent          SDL12_PollEvent
#define SDL_GetModState        SDL12_GetModState
#undef  SDL_QUIT
#undef  SDL_KEYDOWN
#undef  SDL_KEYUP
#undef  SDL_MOUSEMOTION
#undef  SDL_MOUSEBUTTONDOWN
#undef  SDL_MOUSEBUTTONUP
#define SDL_ACTIVEEVENT        SDL12_ACTIVEEVENT
#define SDL_KEYDOWN            SDL12_KEYDOWN
#define SDL_KEYUP              SDL12_KEYUP
#define SDL_MOUSEMOTION        SDL12_MOUSEMOTION
#define SDL_MOUSEBUTTONDOWN    SDL12_MOUSEBUTTONDOWN
#define SDL_MOUSEBUTTONUP      SDL12_MOUSEBUTTONUP
#define SDL_QUIT               SDL12_QUIT
#define SDL_VIDEORESIZE        SDL12_VIDEORESIZE
#define SDLK_RETURN            13
#define SDLK_ESCAPE            27
#define SDLK_BACKSPACE         8
#define SDLK_TAB               9
#define SDLK_v                 118
#define SDLK_LEFT              276
#define SDLK_RIGHT             275
#define SDLK_UP                273
#define SDLK_DOWN              274
#define KMOD_CTRL              (0x0040 | 0x0080)
#define KMOD_SHIFT             (0x0001 | 0x0002)
#define KMOD_ALT               (0x0100 | 0x0200)

#define SDL_DEFAULT_REPEAT_DELAY    500
#define SDL_DEFAULT_REPEAT_INTERVAL 30
#define SDL_GRAB_QUERY  (-1)
#define SDL_GRAB_OFF    0
#define SDL_GRAB_ON     1
#define SDL_OPENGL      0x00000002
#define SDL_FULLSCREEN  0x80000000u
#define SDL_RESIZABLE   0x00000010
#ifndef SDL_INIT_NOPARACHUTE
#define SDL_INIT_NOPARACHUTE 0x00100000u
#endif

int SDL12_PollEvent(SDL12_Event *e);
int SDL12_GetModState(void);
SDL_Surface *SDL12_SetVideoMode(int w, int h, int bpp, Uint32 flags);
#define SDL_SetVideoMode SDL12_SetVideoMode
void SDL12_GL_SwapBuffers(void);
#define SDL_GL_SwapBuffers SDL12_GL_SwapBuffers
void SDL12_WM_SetCaption(const char *titulo, const char *icono);
#define SDL_WM_SetCaption SDL12_WM_SetCaption
int  SDL12_WM_GrabInput(int modo);
#define SDL_WM_GrabInput SDL12_WM_GrabInput
int  SDL12_EnableKeyRepeat(int retardo, int intervalo);
#define SDL_EnableKeyRepeat SDL12_EnableKeyRepeat
int  SDL12_EnableUNICODE(int on);
#define SDL_EnableUNICODE SDL12_EnableUNICODE
int  SDL12_SetGamma(float r, float g, float b);
#define SDL_SetGamma SDL12_SetGamma
/* La SDL 2 del sistema no tiene superficies de 24 bits: buffers RGB apretados (extension nuestra, ver sdl12_sobre2.c) */
unsigned char *SDL12_IMG_LoadRGB(const char *ruta, int *w, int *h);   /* malloc; NULL si falla */
int SDL12_SaveRGB_BMP(const char *ruta, const unsigned char *rgb, int w, int h, int abajo_primero);

/* hilos de 1.2 */
#define SDL_CreateThread(fn, datos)  SDL12_CreateThread((fn), (datos))
SDL_Thread *SDL12_CreateThread(int (*fn)(void *), void *datos);
void SDL12_KillThread(SDL_Thread *t);
#define SDL_KillThread SDL12_KillThread
#define SDL_mutexP SDL_LockMutex
#define SDL_mutexV SDL_UnlockMutex

#ifdef __cplusplus
}
#endif
#endif
