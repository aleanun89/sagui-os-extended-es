/* sprite_test.c - prueba unitaria de los sprites y la cola de avisos (D660), sin SDL. */
#include "mp_sim.h"
#include "mp_sprite.h"
#include "mp_generate.h"
#include "mp_message.h"

#include <stdio.h>

static int fallos;
#define COMPROBAR(c, msg) do { if (!(c)) { printf("FALLO: %s\n", msg); fallos++; } else printf("ok: %s\n", msg); } while (0)

static int contar(MpSim *s, int tipo)
{
    int n = 0;
    const MpSprite *p;
    for (p = mp_sprites_first(s); p; p = p->next) if (p->type == tipo && p->frame > 0) n++;
    return n;
}

int main(void)
{
    MpSim *s = mp_sim_new();
    MpPosition pos = { 30, 30 };
    MpMsg m;
    int i;

    mp_sim_seed(s, 12345);
    mp_generate_map(s, 12345);
    mp_sim_set_speed(s, 2);

    /* helicoptero: se crea, se mueve y no hay dos a la vez */
    mp_sprite_make_copter(s, &pos);
    mp_sprite_make_copter(s, &pos);
    COMPROBAR(contar(s, MP_SPRITE_HELICOPTER) == 1, "un solo helicoptero");
    {
        int x0 = mp_sprites_first(s)->x, y0 = mp_sprites_first(s)->y;
        mp_sprites_move(s);
        mp_sprites_move(s);
        COMPROBAR(mp_sprites_first(s)->x != x0 || mp_sprites_first(s)->y != y0 || mp_sprites_first(s)->frame != 5,
                  "el helicoptero se mueve");
    }

    /* explosion: dura unos pasos, termina y deja de existir */
    mp_sprite_make_explosion_at(s, 500, 500);
    COMPROBAR(contar(s, MP_SPRITE_EXPLOSION) == 1, "explosion creada");
    for (i = 0; i < 40; i++) mp_sprites_move(s);
    COMPROBAR(contar(s, MP_SPRITE_EXPLOSION) == 0, "la explosion termina");
    COMPROBAR(mp_msg_pop(s, &m) && m.num == MP_MESSAGE_EXPLOSION_REPORTED, "la explosion avisa por la cola");

    /* monstruo y tornado: banderas del motor y muerte */
    mp_sprite_make_tornado_at(s, 800, 800);
    COMPROBAR(s->tornado_sprite_active == 1 && contar(s, MP_SPRITE_TORNADO) == 1, "tornado creado y bandera puesta");
    for (i = 0; i < 4000 && s->tornado_sprite_active; i++) mp_sprites_move(s);
    COMPROBAR(s->tornado_sprite_active == 0, "el tornado muere y apaga la bandera");

    mp_sprite_make_monster_at(s, 40, 40);
    COMPROBAR(s->monster_sprite_active == 1, "monstruo creado");
    for (i = 0; i < 6000 && s->monster_sprite_active; i++) mp_sprites_move(s);
    COMPROBAR(s->monster_sprite_active == 0, "el monstruo termina y apaga la bandera");

    /* barco: bandera y posicion del motor */
    mp_sprite_make_ship_here(s, 10, 0);
    COMPROBAR(s->ship_sprite_active == 1 && contar(s, MP_SPRITE_SHIP) == 1, "barco creado");

    /* destruir todo lo apaga */
    mp_sprite_destroy_all(s);
    COMPROBAR(mp_sprites_first(s) == NULL && !s->ship_sprite_active, "destroy_all limpia sprites y banderas");

    /* cola de avisos: orden y desbordamiento */
    for (i = 0; i < 40; i++) mp_send_message(s, MP_MESSAGE_FIRE_REPORTED, i, i, 1, 1);
    {
        int n = 0, primero = -1;
        while (mp_msg_pop(s, &m)) { if (n == 0) primero = m.x; n++; }
        COMPROBAR(n == MP_MSG_QUEUE && primero == 40 - MP_MSG_QUEUE, "la cola conserva los 32 avisos mas recientes");
    }

    /* mil pasos de simulacion con sprites no rompen nada */
    mp_sim_seed(s, 777);
    mp_generate_map(s, 777);
    for (i = 0; i < 3000; i++) { mp_sim_frame(s); mp_sprites_move(s); }
    COMPROBAR(1, "3000 pasos de simulacion con sprites sin caerse");

    mp_sim_free(s);
    printf(fallos ? "SPRITES FALLOS %d\n" : "SPRITES OK\n", fallos);
    return fallos != 0;
}
