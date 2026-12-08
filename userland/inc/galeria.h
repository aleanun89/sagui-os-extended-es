// SPDX-License-Identifier: GPL-3.0-or-later
/* galeria.h - galería común de formas, iconos e ilustraciones vectoriales (D538).
 *
 * Una biblioteca son dos archivos en /apps/galeria (o la carpeta que se pase a gal_cargar):
 *   <id>.gal  índice en texto Latin-1 (nombre, categoría y palabras clave de cada elemento),
 *   <id>.gad  los trazados, que se leen a demanda (un elemento = unos cientos de bytes).
 * Los generan tools/galeria_formas.py (formas propias) y tools/galeria_datos.sh (iconos e ilustraciones libres); el formato
 * lo documenta tools/galeria_svg.py. Cada elemento se identifica por «biblioteca:id» (p. ej. «tabler:home»): ese texto es
 * lo que guardan Arara y Quati, y el dibujo se rehace a cualquier tamaño.
 *
 * Todo es entero (la libsagui no usa coma flotante). Los trazados son M, L, C y Z con relleno y/o línea. Los colores de la
 * figura («f» relleno, «l» línea) los pone quien dibuja; los fijos van en el elemento.
 *
 *   gal_cargar("/apps/galeria");
 *   gal_ref_t r[40]; int n = gal_buscar("casa", -1, r, 40);
 *   const gal_item_t *it = gal_item_de(&r[0]);
 *   gal_pintar(it, px, stride, w, h, 0, 0, 64, 64, 0xFFDDEEFF, 0xFF224466, 1, false);   // directo a una trama
 *   gal_ruta(it, x, y, l, a, rel, lin, 2, 0, &pincel, ctx);                          // a cualquier destino vectorial (PDF, SVG)
 */
#ifndef SAGUI_GALERIA_H
#define SAGUI_GALERIA_H
#include "sagui.h"

#define GAL_BIB_MAX 24

typedef struct {
    const char *id, *cat, *nombre, *claves;   /* texto Latin-1; id es único dentro de la biblioteca */
    int w, h;                                 /* tamaño propio (unidades del elemento, el lado mayor es 1000 o más) */
    int tx0, ty0, tx1, ty1;                   /* rectángulo del texto, en milésimas de w y h */
    unsigned off, len;                        /* dónde están sus trazados en el .gad */
    int bib, orden;                           /* biblioteca y posición dentro de ella */
} gal_item_t;

typedef struct {
    char id[24], nombre[48], licencia[64], credito[200];
    int n;                                    /* elementos */
    gal_item_t *items;
    char ruta_gad[160];
    char *crudo;                              /* el .gal en memoria (los textos de los elementos viven aquí) */
} gal_bib_t;

typedef struct { short bib; int item; } gal_ref_t;

/* Lee los índices de todas las bibliotecas de la carpeta; devuelve cuántas hay. Se puede llamar otra vez (recarga). */
int  gal_cargar(const char *carpeta);
int  gal_n_bibliotecas(void);
const gal_bib_t *gal_biblioteca(int i);
int  gal_biblioteca_por_id(const char *id);              /* índice o -1 */
/* «biblioteca:id» -> elemento (NULL si no existe); gal_id_texto hace lo contrario. */
const gal_item_t *gal_por_id(const char *id);
void gal_id_texto(const gal_item_t *it, char *dst, int max);
const gal_item_t *gal_item_de(const gal_ref_t *r);
/* Elementos que contienen todas las palabras de la consulta (sin mayúsculas ni acentos), en el nombre, la categoría o las
 * palabras clave; primero los que empiezan por ella. bib < 0: todas las bibliotecas. Devuelve cuántos puso en res. */
int  gal_buscar(const char *consulta, int bib, gal_ref_t *res, int max);
/* Categorías de una biblioteca, en orden de aparición; devuelve cuántas puso (cada una como índice del primer elemento). */
int  gal_categorias(int bib, int *primero, int max);

/* Un destino vectorial recibe la ruta con curvas de Bézier cúbicas (coordenadas con «sub» bits de fracción). */
typedef struct {
    void (*mover)(void *ctx, int x, int y);
    void (*linea)(void *ctx, int x, int y);
    void (*curva)(void *ctx, int x1, int y1, int x2, int y2, int x, int y);
    void (*cerrar)(void *ctx);
    /* tras cada <path>: colores 0xAARRGGBB (alfa 0 = no se pinta), grosor de la línea en las mismas unidades que las coordenadas */
    void (*pintar)(void *ctx, uint32_t relleno, uint32_t linea, int grosor, bool parimpar);
} gal_pincel_t;
/* Dibuja el elemento estirado al rectángulo x,y,l,a. rel y lin son los colores de la figura y grosor el de su línea (los trazos del
 * elemento que no traen grosor propio, las formas, usan ese; los iconos llevan el suyo y se escala con el tamaño). sub: bits de fracción de las
 * coordenadas que recibe el pincel (0 = enteras). */
void gal_ruta(const gal_item_t *it, int x, int y, int l, int a, uint32_t rel, uint32_t lin, int grosor, int sub, const gal_pincel_t *p, void *ctx);

/* Pinta en una trama 0x00RRGGBB (con_alfa = false) o ARGB sin premultiplicar (con_alfa = true), suavizado 4x4. (x, y, l, a)
 * en píxeles de la trama; lo que sale de ella se recorta. */
void gal_pintar(const gal_item_t *it, uint32_t *px, int stride, int bw, int bh, int x, int y, int l, int a,
                uint32_t rel, uint32_t lin, int grosor, bool con_alfa);
/* Miniatura en caché de lado x lado (ARGB sin premultiplicar, el elemento centrado y con su proporción). */
const uint32_t *gal_miniatura(const gal_item_t *it, int lado, uint32_t rel, uint32_t lin);   /* línea de 1 píxel en las formas */
/* Mezcla una trama ARGB (como la de gal_miniatura) sobre otra 0x00RRGGBB. */
void gal_mezclar(uint32_t *dst, int dstride, int dw, int dh, int x, int y, const uint32_t *src, int sl, int sa);
/* Tamaño del elemento ajustado a una caja máxima, manteniendo la proporción. */
void gal_ajustar(const gal_item_t *it, int max_l, int max_a, int *l, int *a);
/* Carpeta por defecto de las bibliotecas. */
#define GAL_CARPETA "/apps/galeria"

#endif
