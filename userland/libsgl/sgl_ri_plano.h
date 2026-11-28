// SPDX-License-Identifier: GPL-3.0-only
/* sgl_ri_plano.h - la RI «aplanada» de SaguiGL 2.0 (D490): sin control de flujo, para las GPU que no tienen saltos (o que
 * no queremos usar: el control de flujo de la R500 no se puede probar sin la tarjeta).
 *
 * ri_aplanar() recorre el programa como lo haría la CPU, pero de forma simbólica: lo que solo depende de inmediatos se
 * calcula (los contadores de los bucles, los índices de los arrays), los bucles se desenrollan, los IF con una condición que
 * varía de un píxel a otro se convierten en selecciones (CMP con una máscara de ±1) y los «discard» en KILL con condición.
 * Con los valores de los uniformes (uni != NULL), las condiciones que dependen de ellos (un bucle hasta un uniforme, como
 * hace glmark2) también se deciden aquí; el resultado vale para esos valores y quien lo usa guarda «dep» para traducir otra
 * vez si cambian (cada variante es otro programa en la GPU).
 *
 * Lo que sale (ri_plano_t.ins) son instrucciones de la RI con estas reglas:
 *   - solo operaciones de ALU, TEX/TXB/TXL y KILL; ni IF, ni bucles, ni ARL, ni índices dinámicos (rel = 0);
 *   - KILL lleva una fuente: descarta las vías donde f[0].x > 0 (la máscara de la vía, +1 o -1);
 *   - SAI se escribe solo al final (una MOV por registro de salida, con todas las componentes que el programa toca);
 *   - los temporales son los del programa más los nuevos (ntemp); los inmediatos, una copia de los del programa más los
 *     nuevos (los valores conocidos se pasan como inmediatos);
 *   - sin código muerto (y con las máscaras de escritura recortadas a lo que se lee).
 * Si algo no se puede (un bucle sin final conocido, un índice que varía por píxel, demasiadas instrucciones), devuelve 0 con
 * el motivo: ese programa va por la CPU. */
#ifndef SAGUI_SGL_RI_PLANO_H
#define SAGUI_SGL_RI_PLANO_H
#include "sgl_ri.h"

typedef struct {
    ri_ins_t  *ins; int nins, cins;
    float    (*imed)[4]; int nimed, cimed;
    int        ntemp;
    uint32_t   dep[8];            /* bit r: el registro de uniformes r (módulo 256) decidió un salto o un índice */
    int        ndep;              /* cuántos bits */
    int        predicado;         /* hubo escrituras o descartes con una máscara que cambia de una vía a otra */
    char       motivo[96];        /* si falló */
} ri_plano_t;

/* max_ins: tope de instrucciones que se emiten (antes de quitar el código muerto); uni: los valores de los uniformes de esta
 * etapa (p->nuni registros) o NULL. Devuelve 1 si se pudo. */
int  ri_aplanar(const ri_prog_t *p, const float (*uni)[4], int max_ins, ri_plano_t *o);
void ri_plano_liberar(ri_plano_t *o);

/* Utilidades sobre código lineal (las usan también los backends tras sus bajadas). */
int  ri_lin_nfontes(int op);
/* qué componentes de la fuente k lee la instrucción con su máscara (bits x, y, z, w del registro) */
int  ri_lin_le(const ri_ins_t *I, int k);
/* quita el código muerto y recorta las máscaras (SAI y KILL se quedan) */
void ri_lin_morto(ri_ins_t *ins, int *nins, int ntemp);

#endif
