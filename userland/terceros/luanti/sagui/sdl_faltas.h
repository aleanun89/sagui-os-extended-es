// SPDX-License-Identifier: LGPL-2.1-or-later
// sdl_faltas.h - lo que CIrrDeviceSDL.cpp usa de la SDL 2 y la del SaguiOS (userland/libsdl2) no tiene (D675). Las pistas
// (SDL_SetHint) que no se conocen se guardan y no hacen nada, igual que en la SDL de verdad fuera de su plataforma.
#pragma once
#include <SDL_video.h>
#define SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR "SDL_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR"
#define SDL_HINT_TOUCH_MOUSE_EVENTS "SDL_TOUCH_MOUSE_EVENTS"
#define SDL_HINT_MOUSE_TOUCH_EVENTS "SDL_MOUSE_TOUCH_EVENTS"
#define SDL_HINT_IME_INTERNAL_EDITING "SDL_IME_INTERNAL_EDITING"
// Sin contextos de depuración: SDL_GL_SetAttribute guarda el valor y el contexto sale normal.
#define SDL_GL_CONTEXT_DEBUG_FLAG 0x0001
#define SDL_GL_CONTEXT_ROBUST_ACCESS_FLAG 0x0004
// Eventos y teclas de Android, y el cambio de monitor: la SDL del SaguiOS no los manda nunca (valores de la SDL 2).
#define SDL_SCANCODE_AC_BACK ((SDL_Scancode)270)
#define SDL_WINDOWEVENT_DISPLAY_CHANGED 18
#define SDL_APP_WILLENTERBACKGROUND 0x103
#define SDL_APP_WILLENTERFOREGROUND 0x105
// Teclas F13-F24 y la de apagado (SDL_SCANCODE_F13 = 104, HID).
#define SDLK_F13 ((SDL_Keycode)(0x40000000 | 104))
#define SDLK_F14 ((SDL_Keycode)(0x40000000 | 105))
#define SDLK_F15 ((SDL_Keycode)(0x40000000 | 106))
#define SDLK_F16 ((SDL_Keycode)(0x40000000 | 107))
#define SDLK_F17 ((SDL_Keycode)(0x40000000 | 108))
#define SDLK_F18 ((SDL_Keycode)(0x40000000 | 109))
#define SDLK_F19 ((SDL_Keycode)(0x40000000 | 110))
#define SDLK_F20 ((SDL_Keycode)(0x40000000 | 111))
#define SDLK_F21 ((SDL_Keycode)(0x40000000 | 112))
#define SDLK_F22 ((SDL_Keycode)(0x40000000 | 113))
#define SDLK_F23 ((SDL_Keycode)(0x40000000 | 114))
#define SDLK_F24 ((SDL_Keycode)(0x40000000 | 115))
#define SDLK_POWER ((SDL_Keycode)(0x40000000 | 102))
// Cursores que no hay: la flecha.
#define SDL_SYSTEM_CURSOR_NO SDL_SYSTEM_CURSOR_ARROW
#define SDL_SYSTEM_CURSOR_SIZEALL SDL_SYSTEM_CURSOR_ARROW
#define SDL_SYSTEM_CURSOR_SIZENESW SDL_SYSTEM_CURSOR_ARROW
#define SDL_SYSTEM_CURSOR_SIZENWSE SDL_SYSTEM_CURSOR_ARROW
#define SDL_SYSTEM_CURSOR_SIZENS SDL_SYSTEM_CURSOR_ARROW
#define SDL_SYSTEM_CURSOR_SIZEWE SDL_SYSTEM_CURSOR_ARROW
