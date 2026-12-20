/* SPDX-License-Identifier: GPL-3.0-or-later */
/* escala.h - la cuenta de la escala de presentación de la SDL (D682), aparte para probarla en el PC (tests/h680_unidad.cpp).
 *
 * pct: porcentaje de ampliación (100 = ninguna). Con él, el lienzo que ve el programa es la ventana del sistema entre
 * pct/100 y la SDL lo amplía al presentar, por vecino más próximo. */
#ifndef SAGUI_SDL2_ESCALA_H
#define SAGUI_SDL2_ESCALA_H

/* El lienzo de una ventana del sistema de jl x ja (no baja de 64 x 48). */
static inline void sdlesc_lienzo(int pct, int jl, int ja, int *l, int *a)
{
    *l = (int)((long long)jl * 100 / pct);
    *a = (int)((long long)ja * 100 / pct);
    if (*l < 64) *l = 64;
    if (*a < 48) *a = 48;
}

/* Lo que ocupa el lienzo l x a ampliado dentro de la ventana jl x ja. Con una escala entera (200 %, 300 %) cada píxel pasa
 * a ser k x k exactos (la ruta rápida del x2) y lo que sobra, un par de píxeles, son bandas negras; con una fraccionaria se
 * estira a toda la ventana. */
static inline void sdlesc_destino(int pct, int l, int a, int jl, int ja, int *dl, int *da)
{
    int k = pct / 100;
    if (pct % 100 == 0 && l * k <= jl && a * k <= ja) {
        *dl = l * k;
        *da = a * k;
    } else {
        *dl = jl;
        *da = ja;
    }
}

#endif
