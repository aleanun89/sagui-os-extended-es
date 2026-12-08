// SPDX-License-Identifier: GPL-2.0-or-later
/* sdl12_tipos.h - los tipos de eventos de SDL 1.2 (con otros nombres para no chocar con la SDL 2) (D543). */
#ifndef SAGUI_SDL12_TIPOS_H
#define SAGUI_SDL12_TIPOS_H
#include <stdint.h>

#define SDL12_ACTIVEEVENT     1
#define SDL12_KEYDOWN         2
#define SDL12_KEYUP           3
#define SDL12_MOUSEMOTION     4
#define SDL12_MOUSEBUTTONDOWN 5
#define SDL12_MOUSEBUTTONUP   6
#define SDL12_QUIT            12
#define SDL12_VIDEORESIZE     16

typedef struct { uint8_t scancode; int32_t sym; int32_t mod; uint16_t unicode; } SDL12_keysym;
typedef struct { uint8_t type, which, state; SDL12_keysym keysym; } SDL12_KeyboardEvent;
typedef struct { uint8_t type, which, state; uint16_t x, y; int16_t xrel, yrel; } SDL12_MouseMotionEvent;
typedef struct { uint8_t type, which, button, state; uint16_t x, y; } SDL12_MouseButtonEvent;
typedef struct { uint8_t type; } SDL12_QuitEvent;
typedef struct { uint8_t type; int w, h; } SDL12_ResizeEvent;
typedef union SDL12_Event {
    uint8_t type;
    SDL12_KeyboardEvent key;
    SDL12_MouseMotionEvent motion;
    SDL12_MouseButtonEvent button;
    SDL12_QuitEvent quit;
    SDL12_ResizeEvent resize;
} SDL12_Event;
#endif
