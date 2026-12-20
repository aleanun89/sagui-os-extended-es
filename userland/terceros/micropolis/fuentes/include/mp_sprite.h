/* mp_sprite.h
 *
 * Micropolis C -- sprites (tren, helicoptero, avion, barco, monstruo,
 * tornado, explosion) y cola de avisos para la interfaz.
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/sprite.cpp.
 *
 * PARIDAD: el original mueve los sprites desde el cliente (`moveObjects()`),
 * no desde el motor. Aqui pasa igual: el motor solo CREA sprites (ganchos
 * `mp_sprite_make_*`, que ademas mantienen las banderas `*_sprite_active`
 * de `MpSim`) y es el cliente quien llama a `mp_sprites_move()` cada
 * fotograma. El banco diferencial no mueve sprites, asi que la huella del
 * estado no cambia.
 */

#ifndef MP_SPRITE_H
#define MP_SPRITE_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Tipos de sprite (enum del original, micropolis.h:318). */
enum MpSpriteType {
    MP_SPRITE_NOTUSED = 0,
    MP_SPRITE_TRAIN,
    MP_SPRITE_HELICOPTER,
    MP_SPRITE_AIRPLANE,
    MP_SPRITE_SHIP,
    MP_SPRITE_MONSTER,
    MP_SPRITE_TORNADO,
    MP_SPRITE_EXPLOSION,
    MP_SPRITE_BUS,
    MP_SPRITE_COUNT
};

#define MP_SPRITE_POOL 48
#define MP_MSG_QUEUE 32

/** Un sprite. Las coordenadas son pixeles de mundo (16 por tile). */
typedef struct MpSprite {
    struct MpSprite *next;
    int type;
    int frame;          /**< 0 = muerto. */
    int x, y;
    int width, height;
    int x_offset, y_offset;
    int x_hot, y_hot;
    int orig_x, orig_y, dest_x, dest_y;
    int count, sound_count, dir, new_dir, step, flag, control;
    int turn, accel, speed;
} MpSprite;

/** Un aviso pendiente para la interfaz. */
typedef struct MpMsg {
    int16_t num;        /**< MpMessageNumber. */
    int16_t x, y;       /**< Tile del suceso o MP_NOWHERE. */
    uint8_t picture;
    uint8_t important;
} MpMsg;

/** Datos del cliente colgados del simulador (sprites y avisos). */
typedef struct MpAux {
    MpSprite pool[MP_SPRITE_POOL];
    MpSprite *list;                  /**< Lista viva (los nuevos delante). */
    MpSprite *global[MP_SPRITE_COUNT];
    MpSprite *free_list;
    int abs_dist;                    /**< `absDist` del original. */
    MpMsg queue[MP_MSG_QUEUE];
    unsigned q_head, q_tail;         /**< Cola circular. */
} MpAux;

/** Devuelve los datos del cliente (los crea si hacen falta). */
MpAux *mp_aux(MpSim *sim);

/** Libera los datos del cliente. */
void mp_aux_free(MpSim *sim);

/** Mata todos los sprites y apaga las banderas del motor. */
void mp_sprite_destroy_all(MpSim *sim);

/** Mueve todos los sprites un paso (`moveObjects()`). */
void mp_sprites_move(MpSim *sim);

/** Primer sprite vivo (para dibujar) o NULL. */
const MpSprite *mp_sprites_first(MpSim *sim);

/** Saca un aviso de la cola. Devuelve 0 si esta vacia. */
int mp_msg_pop(MpSim *sim, MpMsg *out);

/** Encola un aviso (lo llama mp_send_message). */
void mp_msg_push(MpSim *sim, int32_t num, int32_t x, int32_t y, int picture,
                 int important);

/* Ganchos que llama el motor al crear sprites (no consumen PRNG). */
void mp_sprite_make_train(MpSim *sim, int32_t x, int32_t y);
void mp_sprite_make_ship_here(MpSim *sim, int32_t x, int32_t y);
void mp_sprite_make_monster_at(MpSim *sim, int32_t x, int32_t y);
void mp_sprite_retarget_monster(MpSim *sim);
void mp_sprite_make_tornado_at(MpSim *sim, int32_t x, int32_t y);
void mp_sprite_retarget_tornado(MpSim *sim);
void mp_sprite_make_explosion_at(MpSim *sim, int32_t x, int32_t y);
void mp_sprite_make_copter(MpSim *sim, const MpPosition *pos);
void mp_sprite_make_plane(MpSim *sim, const MpPosition *pos);

#ifdef __cplusplus
}
#endif

#endif /* MP_SPRITE_H */
