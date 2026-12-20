/* layout.h
 *
 * Micropolis para SaguiOS (D674c) -- la escala de la interfaz y el reparto de la pantalla, sin SDL (se prueba en el PC).
 *
 * La interfaz está dibujada para unos 1024x768 «lógicos». En pantallas grandes se amplía con un factor k (en cuartos:
 * k4 = 4 es 100 %, 5 es 125 %, 6 es 150 %, 8 es 200 %): el tamaño lógico es la pantalla dividida por k, las fuentes y el mapa
 * se abren al tamaño real (nítidos) y el espacio sobrante va entero a la vista del mapa.
 */

#ifndef MP_LAYOUT_H
#define MP_LAYOUT_H

/** Tamaño mínimo lógico: por debajo, la interfaz no cabe (la ventana pequeña de 900x600 queda a 100 %). */
#define LAYOUT_MIN_W 800
#define LAYOUT_MIN_H 540

/**
 * Escala (en cuartos) para una pantalla de pw x ph píxeles. cfg: 0 automática o 100/125/150/200 (por ciento).
 * Automática: la que deja un alto lógico de unos 720 (768 -> 100 %, 1080 -> 150 %, 1440 -> 200 %, 2160 -> 300 %).
 * Siempre entre 4 y 12 y sin que el tamaño lógico baje de LAYOUT_MIN_W x LAYOUT_MIN_H.
 */
int layout_escala(int pw, int ph, int cfg);

/** Tamaño lógico (pantalla / k, redondeado hacia abajo). */
void layout_logico(int pw, int ph, int k4, int *lw, int *lh);

/** Tamaño real (píxeles) de una fuente o un icono de pt puntos lógicos con la escala k4. */
int layout_pt(int k4, int pt);

typedef struct LayoutRect { int x, y, w, h; } LayoutRect;

/** Reparto de la pantalla lógica lw x lh: izquierda (herramientas, ancho iw), derecha (dw) y la vista del mapa, que se queda el resto. */
void layout_zonas(int lw, int lh, int top_h, int bot_h, int iw, int dw,
                  LayoutRect *izq, LayoutRect *der, LayoutRect *vista, LayoutRect *inf);

#endif /* MP_LAYOUT_H */
