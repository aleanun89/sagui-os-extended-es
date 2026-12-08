/* SPDX-License-Identifier: GPL-2.0-or-later */
/* acel2d.h de prueba (h623, D625): solo los plazos, que en la prueba hacen avanzar el CP simulado. */
#ifndef SAGUI_ACEL2D_H
#define SAGUI_ACEL2D_H
#include "tipos.h"
typedef struct { uint32_t restante; } acel_prazo_t;
void acel_prazo(acel_prazo_t *p, uint32_t ms);
bool acel_prazo_esgotado(acel_prazo_t *p);
#endif
