// SPDX-License-Identifier: GPL-3.0-only
/* sgl_r600.h - la RI de SaguiGL 2.0 al código de las Radeon R6xx/R7xx (D491). */
#ifndef SAGUI_SGL_R600_H
#define SAGUI_SGL_R600_H
#include "sgl_ri.h"
#include "../../kernel/inc/r600_v4.h"

/* Traduce un sombreador (vértices o fragmentos) al formato de r600_v4.h: cabecera + código + una palabra 0.
 * gen[r]: el varying (0..7) de la salida r (vértices) o de la entrada r (fragmentos), -1 si no empareja con nada
 * (como en sgl_tgsi_gerar). caps: gpu3d_v4_caps_t.formato_info (familia y generación, R6V4_CAPS_*).
 * Devuelve los bytes escritos o -1 con el motivo en «erro» (el programa va entonces por la CPU). */
int sgl_r600_gerar(const ri_prog_t *p, const int *gen, unsigned caps, void *saida, int max, char *erro, int max_erro);

/* Estadísticas del último programa traducido (pruebas y diagnóstico). */
typedef struct { int grupos, ranuras, clausulas_alu, clausulas_tex, cf, literais, gpr, pilha, palavras; } sgl_r600_est_t;
void sgl_r600_estatisticas(sgl_r600_est_t *e);

#endif
