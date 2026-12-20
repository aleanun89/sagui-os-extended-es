/* SPDX-License-Identifier: GPL-3.0-or-later */
/* tactil.h - la pantalla táctil de Android para Tzar (D668). Solo existe con __ANDROID__ (tactil.c). */
#ifndef TZ_TACTIL_H
#define TZ_TACTIL_H
#ifdef __ANDROID__

#include "ui.h"
#include <SDL.h>

#define TZ_TACTIL_MAX 8   /* entradas que puede dar un evento o un cuadro */

/* convierte un punto de la ventana (píxeles) al lienzo del juego */
typedef void (*TzTactilLienzo)(int *x, int *y);

/* Traduce un evento táctil (o el botón Atrás o el texto del teclado en pantalla) a entradas de la interfaz.
 * Devuelve -1 si el evento no es suyo (sigue por la traducción normal) y si no, cuántas entradas dejó en o[].
 * *rx y *ry reciben lo que arrastraron dos dedos (en píxeles del lienzo) para mover la cámara o las listas. */
int tz_tactil_evento(const SDL_Event *e, SDL_Window *win, TzTactilLienzo lienzo, int texto_activo, TzUiEntrada *o, int *rx, int *ry);
/* una vez por cuadro: la pulsación larga (clic derecho) cuando se cumple su tiempo */
int tz_tactil_cuadro(TzUiEntrada *o);
/* el círculo que se llena mientras dura la pulsación larga */
void tz_tactil_desenhar(TzTela *t);
/* dedos en la pantalla ahora */
int tz_tactil_dedos(void);
/* el teclado en pantalla, solo mientras hay un campo de texto con el foco */
void tz_tactil_teclado(int quer);
/* APK completo (solo uso propio): copia assets/privado/ a la carpeta externa de la app la primera vez */
void tz_android_datos_privados(void);

#endif /* __ANDROID__ */
#endif
