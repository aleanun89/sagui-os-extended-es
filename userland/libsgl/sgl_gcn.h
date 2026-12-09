// SPDX-License-Identifier: GPL-3.0-only
/* sgl_gcn.h - la RI de SaguiGL 2.0 a la ISA de las Radeon GCN de gfx8 (Carrizo; D642). */
#ifndef SAGUI_SGL_GCN_H
#define SAGUI_SGL_GCN_H
#include "sgl_ri.h"
#include "../../kernel/inc/gcn_v4.h"

/* Traduce un sombreador (vértices o fragmentos) al formato de gcn_v4.h: cabecera + código + una palabra 0.
 * gen[r]: el varying (0..7) de la salida r (vértices) o de la entrada r (fragmentos), -1 si no empareja con nada
 * (como en sgl_tgsi_gerar). caps: gpu3d_v4_caps_t.formato_info (G4V4_SEM_*: lo que no se puede usar).
 * Devuelve los bytes escritos o -1 con el motivo en «erro» (el programa va entonces por la CPU). */
int sgl_gcn_gerar(const ri_prog_t *p, const int *gen, unsigned caps, void *saida, int max, char *erro, int max_erro);

/* Estadísticas del último programa traducido (pruebas y diagnóstico). */
typedef struct { int palavras, vgpr, temps, cargas, amostras, saltos, cadeias; } sgl_gcn_est_t;
void sgl_gcn_estatisticas(sgl_gcn_est_t *e);

#endif
