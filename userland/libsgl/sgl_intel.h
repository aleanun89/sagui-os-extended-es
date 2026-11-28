// SPDX-License-Identifier: GPL-3.0-only
/* sgl_intel.h - la RI de SaguiGL 2.0 a la ISA de las EU de Intel Gen9 y Gen12 (D518). */
#ifndef SAGUI_SGL_INTEL_H
#define SAGUI_SGL_INTEL_H
#include "sgl_ri.h"
#include "../../kernel/inc/intel_v4.h"

/* Traduce un sombreador (vértices o fragmentos) al formato de intel_v4.h: cabecera + instrucciones + una palabra 0.
 * gen[r]: el varying (0..7) de la salida r (vértices) o de la entrada r (fragmentos), -1 si no empareja con nada
 * (como en sgl_tgsi_gerar). caps: gpu3d_v4_caps_t.formato_info (la generación, I4V4_CAPS_GEN).
 * Devuelve los bytes escritos o -1 con el motivo en «erro» (el programa va entonces por la CPU). */
int sgl_intel_gerar(const ri_prog_t *p, const int *gen, unsigned caps, void *saida, int max, char *erro, int max_erro);

/* Estadísticas del último programa traducido (pruebas y diagnóstico). */
typedef struct { int inst, grf, temps_grf, envios, maths, saltos, cadeias; } sgl_intel_est_t;
void sgl_intel_estatisticas(sgl_intel_est_t *e);

#endif
