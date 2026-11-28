// SPDX-License-Identifier: GPL-2.0-or-later
/* json_mini.h - lector y escritor de JSON pequeños para los formatos propios de las aplicaciones (D496).
 *
 * Sale de Arara (D465): un analizador de árbol en memoria (enteros, cadenas, objetos, arrays; un decimal se trunca) y un
 * búfer de texto que crece. El texto de los programas es Latin-1 y el archivo UTF-8: el lector convierte las cadenas a
 * Latin-1 (lo que no cabe se queda en «?») y el escritor las pasa a UTF-8. Las cadenas pueden ser tan largas como la memoria.
 * Sin coma flotante (la libsagui no la usa, D076). */
#ifndef SAGUI_JSON_MINI_H
#define SAGUI_JSON_MINI_H
#include "sagui.h"

/* ---- escritor ---- */
typedef struct { char *p; int n, cap; bool err; } jbuf_t;
void jbuf_c(jbuf_t *b, const char *s, int n);
void jbuf_s(jbuf_t *b, const char *s);
void jbuf_f(jbuf_t *b, const char *fmt, ...);                        /* formato corto (hasta 512 bytes por llamada) */
void jbuf_cadena(jbuf_t *b, const char *latin1, bool json);          /* Latin-1 -> UTF-8 con las escapadas de JSON (true) o XML (false); sin comillas */
void jbuf_cadena_n(jbuf_t *b, const char *latin1, int n, bool json);

/* ---- lector ---- */
enum { JM_NULO, JM_BOOL, JM_INT, JM_CAD, JM_OBJ, JM_ARR };
typedef struct { int tipo, v, hijo, sig, clave; } jm_nodo_t;          /* v: valor, o desplazamiento en el pozo de texto */
typedef struct { jm_nodo_t *n; int nn, cap; char *pozo; int np, cpozo; const char *s; int i, prof; bool err; int raiz; } jm_t;
/* Analiza el texto (que debe seguir vivo mientras se analiza, no después). false = JSON roto; hay que llamar siempre a jm_liberar. */
bool        jm_leer(jm_t *j, const char *texto);
void        jm_liberar(jm_t *j);
int         jm_buscar(const jm_t *j, int obj, const char *clave);     /* nodo del campo o -1 */
int         jm_int(const jm_t *j, int obj, const char *clave, int defecto);
const char *jm_cad(const jm_t *j, int obj, const char *clave, const char *defecto);
uint32_t    jm_color(const jm_t *j, int obj, const char *clave, uint32_t defecto);   /* "#RRGGBB" (opaco) o "#AARRGGBB" */
int         jm_tipo(const jm_t *j, int n);
int         jm_hijo(const jm_t *j, int n);                            /* primer hijo de un objeto o array, -1 si no hay */
int         jm_sig(const jm_t *j, int n);                             /* siguiente hermano, -1 si no hay */
const char *jm_texto(const jm_t *j, int n);                           /* el texto de un nodo cadena (o "") */
int         jm_valor(const jm_t *j, int n);                           /* el entero o booleano de un nodo */
void        jbuf_color(jbuf_t *b, uint32_t c);                        /* escribe "#RRGGBB" o "#AARRGGBB" */

#endif
