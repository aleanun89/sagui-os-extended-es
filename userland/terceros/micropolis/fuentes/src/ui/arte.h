/* arte.h
 *
 * Micropolis para SaguiOS (D660) -- el aspecto del mapa, sin SDL: tiles «remasterizados» a varios tamaños.
 *
 * - Terreno (tierra, agua, bosque): procedural, en una rejilla dual (cada tile dual cubre la esquina común de cuatro
 *   casillas y depende solo de sus cuatro clases), con costas y lindes de bosque curvas, playa y espuma.
 * - Carreteras, vías, cables, puentes y cruces: procedurales según la forma que el motor ya codifica en el número de
 *   tile; llevan alfa y se dibujan sobre el terreno. El tráfico son coches que avanzan con los fotogramas del motor.
 * - Solares vacíos de zona y parques: procedurales.
 * - Edificios, zonas crecidas y animaciones: el arte original (GPL-3.0) con la paleta suavizada, sin el moteado del
 *   suelo, y escalado x4 con xBR (dos pasadas de 2x) a un «maestro» de 64 px; cada zoom se saca del maestro con un
 *   filtro de área. Todo se genera la primera vez que se pide y queda en caché.
 */

#ifndef MP_ARTE_H
#define MP_ARTE_H

#include <stdint.h>

#define ARTE_MAESTRO 64
#define ARTE_NZOOM 5

extern const int arte_base[ARTE_NZOOM];   /* 16, 24, 32, 48, 64: lado lógico de la casilla */
extern int arte_lado[ARTE_NZOOM];         /* lado real en píxeles: arte_base * escala de la interfaz (D674c) */
/** D674c: fija la escala de la interfaz en cuartos (4 = 100 %, 5 = 125 %, 6 = 150 %, 8 = 200 %); suelta la caché. */
void arte_escala(int k4);

enum { ARTE_TIERRA = 0, ARTE_AGUA = 1, ARTE_BOSQUE = 2 };   /* clase del terreno bajo la casilla */
enum { ARTE_NATURAL = 0, ARTE_OPACO = 1, ARTE_ALFA = 2 };   /* cómo se dibuja la casilla */

typedef struct ArteImg {
    const uint32_t *px;
    int w, h;
} ArteImg;

/** atlas: 512x512 ARGB (1024 tiles de 16x16); sprites: 768x384 ARGB (celdas de 48x48) o NULL. 0 = bien. */
int  arte_iniciar(const uint32_t *atlas, const uint32_t *sprites);
void arte_fin(void);
/** Suelta la caché de un zoom (para ahorrar memoria al cambiar de zoom). */
void arte_soltar_zoom(int z);

int arte_clase(int tile);
int arte_tipo(int tile);
/** Tile de lado arte_lado[z] (NULL si es natural: lo pinta el terreno). */
const uint32_t *arte_tile(int z, int tile);
/** Tile dual del terreno para las clases de sus cuatro esquinas (arriba-izq, arriba-der, abajo-izq, abajo-der); par es
 *  la paridad de la esquina en el mundo (bit 0: x impar, bit 1: y impar): las texturas tienen periodo de 2 casillas. */
const uint32_t *arte_dual(int z, int c00, int c10, int c01, int c11, int par);
/** Fotograma de sprite (tipo 1..8, fotograma 1..16), a escala arte_lado[z] / 16 de la celda de 48x48. 0 = bien. */
int arte_sprite(int z, int tipo, int frame, ArteImg *out);
/** Color medio del tile (para el minimapa). */
uint32_t arte_color_medio(int tile);

#endif /* MP_ARTE_H */
