/* mp_anim.h
 *
 * Micropolis C -- animacion de tiles.
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/animate.cpp.
 */

#ifndef MP_ANIM_H
#define MP_ANIM_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Avanza un paso la animacion de todos los tiles marcados como animados.
 *
 * Reproduce `Micropolis::animateTiles()`: recorre el buffer del mapa en
 * memoria (que esta en modo columna-mayor) y, para cada tile con el bit
 * ANIMBIT, sustituye el caracter por el siguiente de su secuencia.
 */
void mp_animate_tiles(MpSim *sim);

/**
 * Devuelve el siguiente tile de la secuencia de animacion.
 *
 * @param index Tile actual (0..1023).
 * @return Tile siguiente, o -1 si el indice esta fuera de rango.
 */
int mp_get_next_animated_tile(int index);

#ifdef __cplusplus
}
#endif

#endif /* MP_ANIM_H */
