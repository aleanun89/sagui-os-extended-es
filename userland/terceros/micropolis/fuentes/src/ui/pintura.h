/* pintura.h
 *
 * Micropolis para SaguiOS (D660) -- dibujo vectorial con suavizado sobre un lienzo ARGB de 32 bits (sin SDL).
 * Lo usan el arte del mapa (arte.c), los iconos (iconos.c) y las gráficas. Las figuras se rellenan por su
 * distancia con signo: el borde sale suavizado sin muestreo múltiple.
 */

#ifndef MP_PINTURA_H
#define MP_PINTURA_H

#include <stdint.h>

typedef struct Lienzo {
    uint32_t *px;   /**< ARGB sin premultiplicar, fila a fila. */
    int w, h;
} Lienzo;

/* Colores: 0xAARRGGBB. */
#define LZ_RGB(c) (0xff000000u | (uint32_t)(c))

uint32_t lz_mezcla(uint32_t a, uint32_t b, int t);             /* a + (b - a) * t / 255, por canal (también alfa) */
uint32_t lz_escala(uint32_t c, int pct);                      /* oscurece (<100) o aclara (>100) el color */
void lz_limpiar(Lienzo *l, uint32_t c);
/** Pone col (con su alfa) sobre el píxel con cobertura cob 0..255 (operador «sobre»). */
void lz_punto(Lienzo *l, int x, int y, uint32_t col, int cob);

void lz_circulo(Lienzo *l, float cx, float cy, float r, uint32_t col);
void lz_anillo(Lienzo *l, float cx, float cy, float r, float grosor, uint32_t col);
void lz_rect(Lienzo *l, float x0, float y0, float x1, float y1, float radio, uint32_t col);
void lz_marco(Lienzo *l, float x0, float y0, float x1, float y1, float radio, float grosor, uint32_t col);
void lz_linea(Lienzo *l, float x0, float y0, float x1, float y1, float grosor, uint32_t col);
/** Polígono cualquiera (regla par-impar), xy con n vértices. */
void lz_poligono(Lienzo *l, const float *xy, int n, uint32_t col);
/** Arco de circunferencia de a0 a a1 (radianes, sentido horario en pantalla) con extremos redondos. */
void lz_arco(Lienzo *l, float cx, float cy, float r, float a0, float a1, float grosor, uint32_t col);

/** Letra de trazo (R, C, I, ? o $) centrada en (cx, cy) de alto h. */
void lz_letra(Lienzo *l, char ch, float cx, float cy, float h, uint32_t col);

/** Copia src (sw x sh) sobre l en (x, y) con mezcla alfa. */
void lz_pegar(Lienzo *l, const uint32_t *src, int sw, int sh, int x, int y);

float lz_seno(float a);
float lz_coseno(float a);

#endif /* MP_PINTURA_H */
