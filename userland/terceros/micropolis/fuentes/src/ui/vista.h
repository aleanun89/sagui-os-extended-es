/* vista.h
 *
 * Micropolis para SaguiOS (D660) -- compone la vista del mapa en un búfer ARGB propio (sin SDL): terreno dual,
 * casillas, sprites con sombra. Solo se pinta lo visible y, si la cámara no se ha movido, solo las casillas que
 * cambiaron desde el fotograma anterior (y las que tapaban los sprites).
 */

#ifndef MP_VISTA_H
#define MP_VISTA_H

#include <stdint.h>
#include "mp_sim.h"

typedef struct Vista {
    uint32_t *px;
    int w, h;
    /* estado del último fotograma */
    int z, ox, oy, valida;
    uint16_t ant[MP_WORLD_MAX_TILES];     /* tile pintado en cada casilla (0xffff = nada) */
    uint8_t sucia[MP_WORLD_MAX_TILES];
    int spr_n;
    int spr_r[48][4];                          /* rectángulos (casillas) que ocupaban los sprites */
    int pintadas;                              /* casillas repintadas en el último fotograma (para medir) */
} Vista;

int  vista_crear(Vista *v, int w, int h);
void vista_liberar(Vista *v);
/** Pinta la vista con zoom z y la esquina superior izquierda en el píxel (ox, oy) del mundo a ese zoom. */
void vista_pintar(Vista *v, MpSim *sim, int z, int ox, int oy);
/** Fuerza a repintar todo en el próximo fotograma. */
void vista_invalidar(Vista *v);

#endif /* MP_VISTA_H */
