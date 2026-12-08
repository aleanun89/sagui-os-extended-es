// SPDX-License-Identifier: GPL-2.0-or-later
/* acel_modo.h - la elección del modo del 2D tras la autoprueba y la medida de velocidad del arranque (D195, D434,
 * D608). Lógica pura, sin dependencias: la usa kernel/gui/acel2d.c y la prueba en el PC (tests/gcn_sdma_unidad.c).
 *
 *   ACEL_MODO_GPU       la GPU copia y rellena (las copias de la medida no son más de 1,5 veces más lentas que la CPU);
 *   ACEL_MODO_VOLCADO   D434: copias y rellenos por la CPU, el motor queda solo para el volcado del búfer de atrás;
 *   ACEL_MODO_RELLENOS  D608 (modo mixto, 745 G3): las copias por la CPU y los rellenos de la pantalla por la GPU,
 *                       porque en la medida del arranque el relleno de la GPU no tarda más que lo que la CPU tarda en
 *                       escribir ese mismo rectángulo en la pantalla (lo que haría sin acelerador);
 *   ACEL_MODO_CPU       todo por la CPU (se suelta la tarjeta). */
#ifndef SAGUI_ACEL_MODO_H
#define SAGUI_ACEL_MODO_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { ACEL_MODO_GPU, ACEL_MODO_VOLCADO, ACEL_MODO_RELLENOS, ACEL_MODO_CPU } acel_modo_t;

/* ¿La GPU es más lenta que la CPU en las copias? (con 1,5 veces de margen: la GPU no ocupa a la CPU) */
static inline bool acel_copias_lentas(uint32_t us_gpu, uint32_t us_cpu) { return us_gpu > us_cpu + us_cpu / 2; }

/* «volcado»: el driver sabe volcar y no está apagado en las opciones. «rellenos»: se midieron los rellenos de la GPU
 * (us_rel) frente a us_cpu, lo que tarda la CPU en escribir el mismo rectángulo en la pantalla. */
static inline acel_modo_t acel_decidir_modo(uint32_t us_gpu, uint32_t us_cpu, bool volcado, bool rellenos, uint32_t us_rel)
{
    if (!acel_copias_lentas(us_gpu, us_cpu)) return ACEL_MODO_GPU;
    if (volcado) return ACEL_MODO_VOLCADO;
    if (rellenos && us_rel <= us_cpu) return ACEL_MODO_RELLENOS;
    return ACEL_MODO_CPU;
}

#endif
