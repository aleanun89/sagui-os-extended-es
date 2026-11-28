/* SPDX-License-Identifier: GPL-3.0-or-later */
/* AoEN, copyright de su autor (el mantenedor de SaguiOS-Extended); GPL v3 o posterior. Port a SaguiOS: D382. */
/* Muros por arrastre (D530): trazado de la línea de tramos, vecinos de cada tramo (para que se vean como un muro continuo),
 * dibujo propio de las piezas (extremo, recto, esquina, T, cruz) y avance de los constructores al tramo siguiente. */
#ifndef AOEN_MUROS_H
#define AOEN_MUROS_H
#include "game.h"

#define MURO_MAX 160   /* tramos de una línea como mucho */

/* bits de la máscara de vecinos de un tramo, en ejes de casilla: +x, +y, -x, -y */
enum { MV_XP = 1, MV_YP = 2, MV_XM = 4, MV_YM = 8 };
/* clases de pieza según los vecinos */
enum { PZ_AISLADA, PZ_EXTREMO, PZ_RECTA, PZ_ESQUINA, PZ_T, PZ_CRUZ, PZ_CLASES };

/* casillas de la línea que va de (x0,y0) a (x1,y1): recta a lo largo de un eje o diagonal en escalera (siempre con vecinos de
 * lado, sin huecos por donde pase una unidad). Devuelve cuántas (como mucho max). */
int muro_trazar(int x0, int y0, int x1, int y1, int *tx, int *ty, int max);

/* rejilla de muros y torres por casilla (dueño + 1): se rehace en cada cuadro de dibujo y al contar piezas */
void muro_rejilla_rehacer(void);
void muro_rejilla_marcar(int x, int y, int dueno);   /* un tramo de la vista previa (dueno < 0: lo quita) */
int muro_vecinos(int x, int y, int dueno);           /* máscara MV_* de los vecinos del mismo bando */
int muro_clase(int mascara);                          /* PZ_* */

/* dibuja un tramo con el centro de su casilla en (sx,sy) de pantalla; shade 0..256; tinte 1: en rojo (no cabe) */
void muro_dibujar(const Entity *e, int sx, int sy, int color, int shade, int mascara, int tinte);
extern int muro_tinte;

/* cuenta los muros terminados por clase de pieza y lo deja en el registro; devuelve cuántos hay */
int muro_resumen(int dueno, int *clases);

/* un constructor termina un tramo: pasa al siguiente sin terminar cercano (devuelve 1 si lo encontró) */
int muro_siguiente(Entity *constructor, const Entity *hecho);
#endif
