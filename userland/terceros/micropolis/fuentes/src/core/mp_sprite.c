/* mp_sprite.c
 *
 * Micropolis C -- sprites y cola de avisos.
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/sprite.cpp (GPL-3.0).
 * Se conservan las tablas, el orden de las llamadas al PRNG y los quirks
 * del original (por ejemplo, la condicion `dispY * 2 < dispY` de getDir()
 * que nunca se cumple).
 */

#include "mp_sprite.h"
#include "mp_message.h"
#include "mp_simulate.h"
#include "mp_tool.h"

#include <stdlib.h>
#include <string.h>

#define TRA_GROOVE_X (-39)
#define TRA_GROOVE_Y 6

MpAux *mp_aux(MpSim *sim)
{
    MpAux *a;
    int i;

    if (sim->aux != NULL) {
        return (MpAux *)sim->aux;
    }
    a = (MpAux *)calloc(1, sizeof(MpAux));
    if (a == NULL) {
        return NULL;
    }
    for (i = 0; i < MP_SPRITE_POOL; i++) {
        a->pool[i].next = a->free_list;
        a->free_list = &a->pool[i];
    }
    sim->aux = a;
    return a;
}

void mp_aux_free(MpSim *sim)
{
    free(sim->aux);
    sim->aux = NULL;
}

static int absi(int v) { return v < 0 ? -v : v; }

/* ------------------------------------------------------------------ */
/* Reserva y ciclo de vida                                              */
/* ------------------------------------------------------------------ */

static void init_sprite(MpSim *sim, MpAux *a, MpSprite *s, int x, int y)
{
    s->x = x;
    s->y = y;
    s->frame = 0;
    s->orig_x = s->orig_y = s->dest_x = s->dest_y = 0;
    s->count = 0;
    s->sound_count = 0;
    s->dir = 0;
    s->new_dir = 0;
    s->step = 0;
    s->flag = 0;
    s->control = -1;
    s->turn = 0;
    s->accel = 0;
    s->speed = 100;

    if (a->global[s->type] == NULL) {
        a->global[s->type] = s;
    }

    switch (s->type) {
        case MP_SPRITE_TRAIN:
            s->width = 32; s->height = 32;
            s->x_offset = 32; s->y_offset = -16;
            s->x_hot = 40; s->y_hot = -8;
            s->frame = 1;
            s->dir = 4;
            break;
        case MP_SPRITE_SHIP:
            s->width = 48; s->height = 48;
            s->x_offset = 32; s->y_offset = -16;
            s->x_hot = 48; s->y_hot = 0;
            if (x < (4 << 4)) {
                s->frame = 3;
            } else if (x >= ((MP_WORLD_W - 4) << 4)) {
                s->frame = 7;
            } else if (y < (4 << 4)) {
                s->frame = 5;
            } else if (y >= ((MP_WORLD_H - 4) << 4)) {
                s->frame = 1;
            } else {
                s->frame = 3;
            }
            s->new_dir = s->frame;
            s->dir = 10;
            s->count = 1;
            break;
        case MP_SPRITE_MONSTER:
            s->width = 48; s->height = 48;
            s->x_offset = 24; s->y_offset = 0;
            s->x_hot = 40; s->y_hot = 16;
            if (x > ((MP_WORLD_W << 4) / 2)) {
                s->frame = (y > ((MP_WORLD_H << 4) / 2)) ? 10 : 7;
            } else {
                s->frame = (y > ((MP_WORLD_H << 4) / 2)) ? 1 : 4;
            }
            s->count = 1000;
            s->dest_x = sim->pollution_max_x << 4;
            s->dest_y = sim->pollution_max_y << 4;
            s->orig_x = s->x;
            s->orig_y = s->y;
            break;
        case MP_SPRITE_HELICOPTER:
            s->width = 32; s->height = 32;
            s->x_offset = 32; s->y_offset = -16;
            s->x_hot = 40; s->y_hot = -8;
            s->frame = 5;
            s->count = 1500;
            s->dest_x = mp_get_random(sim, (MP_WORLD_W << 4) - 1);
            s->dest_y = mp_get_random(sim, (MP_WORLD_H << 4) - 1);
            s->orig_x = x - 30;
            s->orig_y = y;
            break;
        case MP_SPRITE_AIRPLANE:
            s->width = 48; s->height = 48;
            s->x_offset = 24; s->y_offset = 0;
            s->x_hot = 48; s->y_hot = 16;
            if (x > ((MP_WORLD_W - 20) << 4)) {
                s->x -= 100 + 48;
                s->dest_x = s->x - 200;
                s->frame = 7;
            } else {
                s->dest_x = s->x + 200;
                s->frame = 11;
            }
            s->dest_y = s->y;
            break;
        case MP_SPRITE_TORNADO:
            s->width = 48; s->height = 48;
            s->x_offset = 24; s->y_offset = 0;
            s->x_hot = 40; s->y_hot = 36;
            s->frame = 1;
            s->count = 200;
            break;
        case MP_SPRITE_EXPLOSION:
            s->width = 48; s->height = 48;
            s->x_offset = 24; s->y_offset = 0;
            s->x_hot = 40; s->y_hot = 16;
            s->frame = 1;
            break;
        default:
            break;
    }
}

static MpSprite *new_sprite(MpSim *sim, int type, int x, int y)
{
    MpAux *a = mp_aux(sim);
    MpSprite *s;

    if (a == NULL || a->free_list == NULL) {
        return NULL;
    }
    s = a->free_list;
    a->free_list = s->next;
    s->type = type;
    init_sprite(sim, a, s, x, y);
    s->next = a->list;
    a->list = s;
    return s;
}

static void destroy_sprite(MpAux *a, MpSprite *s)
{
    MpSprite **sp;

    if (a->global[s->type] == s) {
        a->global[s->type] = NULL;
    }
    for (sp = &a->list; *sp != NULL; sp = &(*sp)->next) {
        if (*sp == s) {
            *sp = s->next;
            break;
        }
    }
    s->next = a->free_list;
    a->free_list = s;
}

static MpSprite *get_sprite(MpAux *a, int type)
{
    MpSprite *s = a->global[type];
    return (s == NULL || s->frame == 0) ? NULL : s;
}

static MpSprite *make_sprite(MpSim *sim, int type, int x, int y)
{
    MpAux *a = mp_aux(sim);
    MpSprite *s;

    if (a == NULL) {
        return NULL;
    }
    s = a->global[type];
    if (s == NULL) {
        return new_sprite(sim, type, x, y);
    }
    init_sprite(sim, a, s, x, y);
    return s;
}

void mp_sprite_destroy_all(MpSim *sim)
{
    MpAux *a = (MpAux *)sim->aux;
    int i;

    sim->train_sprite_active = 0;
    sim->ship_sprite_active = 0;
    sim->monster_sprite_active = 0;
    sim->tornado_sprite_active = 0;
    if (a == NULL) {
        return;
    }
    a->list = NULL;
    a->free_list = NULL;
    memset(a->global, 0, sizeof(a->global));
    for (i = 0; i < MP_SPRITE_POOL; i++) {
        a->pool[i].next = a->free_list;
        a->free_list = &a->pool[i];
    }
    a->q_head = a->q_tail = 0;
}

const MpSprite *mp_sprites_first(MpSim *sim)
{
    return sim->aux ? ((MpAux *)sim->aux)->list : NULL;
}

/* ------------------------------------------------------------------ */
/* Cola de avisos                                                       */
/* ------------------------------------------------------------------ */

void mp_msg_push(MpSim *sim, int32_t num, int32_t x, int32_t y, int picture,
                 int important)
{
    MpAux *a = mp_aux(sim);
    MpMsg *m;

    if (a == NULL) {
        return;
    }
    if (a->q_head - a->q_tail >= MP_MSG_QUEUE) {
        a->q_tail++; /* se pierde el mas antiguo */
    }
    m = &a->queue[a->q_head % MP_MSG_QUEUE];
    m->num = (int16_t)num;
    m->x = (int16_t)x;
    m->y = (int16_t)y;
    m->picture = (uint8_t)picture;
    m->important = (uint8_t)important;
    a->q_head++;
}

int mp_msg_pop(MpSim *sim, MpMsg *out)
{
    MpAux *a = (MpAux *)sim->aux;

    if (a == NULL || a->q_tail == a->q_head) {
        return 0;
    }
    *out = a->queue[a->q_tail % MP_MSG_QUEUE];
    a->q_tail++;
    return 1;
}

/* ------------------------------------------------------------------ */
/* Ganchos del motor                                                    */
/* ------------------------------------------------------------------ */

void mp_sprite_make_train(MpSim *sim, int32_t x, int32_t y)
{
    sim->train_sprite_active = 1;
    make_sprite(sim, MP_SPRITE_TRAIN, (x << 4) + TRA_GROOVE_X,
                (y << 4) + TRA_GROOVE_Y);
}

void mp_sprite_make_ship_here(MpSim *sim, int32_t x, int32_t y)
{
    sim->ship_sprite_active = 1;
    make_sprite(sim, MP_SPRITE_SHIP, (x << 4) - (48 - 1), (y << 4));
}

void mp_sprite_make_monster_at(MpSim *sim, int32_t x, int32_t y)
{
    sim->monster_sprite_active = 1;
    make_sprite(sim, MP_SPRITE_MONSTER, (x << 4) + 48, (y << 4));
}

void mp_sprite_retarget_monster(MpSim *sim)
{
    MpAux *a = mp_aux(sim);
    MpSprite *s = a ? get_sprite(a, MP_SPRITE_MONSTER) : NULL;

    if (s != NULL) {
        s->sound_count = 1;
        s->count = 1000;
        s->dest_x = sim->pollution_max_x << 4;
        s->dest_y = sim->pollution_max_y << 4;
    }
}

void mp_sprite_make_tornado_at(MpSim *sim, int32_t x, int32_t y)
{
    sim->tornado_sprite_active = 1;
    make_sprite(sim, MP_SPRITE_TORNADO, x, y);
}

void mp_sprite_retarget_tornado(MpSim *sim)
{
    MpAux *a = mp_aux(sim);
    MpSprite *s = a ? get_sprite(a, MP_SPRITE_TORNADO) : NULL;

    if (s != NULL) {
        s->count = 200;
    }
}

void mp_sprite_make_explosion_at(MpSim *sim, int32_t x, int32_t y)
{
    new_sprite(sim, MP_SPRITE_EXPLOSION, x - 40, y - 16);
}

void mp_sprite_make_copter(MpSim *sim, const MpPosition *pos)
{
    MpAux *a = mp_aux(sim);

    if (a == NULL || get_sprite(a, MP_SPRITE_HELICOPTER) != NULL) {
        return;
    }
    make_sprite(sim, MP_SPRITE_HELICOPTER, pos->pos_x << 4,
                (pos->pos_y << 4) + 30);
}

void mp_sprite_make_plane(MpSim *sim, const MpPosition *pos)
{
    MpAux *a = mp_aux(sim);

    if (a == NULL || get_sprite(a, MP_SPRITE_AIRPLANE) != NULL) {
        return;
    }
    make_sprite(sim, MP_SPRITE_AIRPLANE, (pos->pos_x << 4) + 48,
                (pos->pos_y << 4) + 12);
}

/* ------------------------------------------------------------------ */
/* Utilidades del original                                              */
/* ------------------------------------------------------------------ */

static int get_char(MpSim *sim, int x, int y)
{
    x >>= 4;
    y >>= 4;
    if (!mp_test_bounds(x, y)) {
        return -1;
    }
    return sim->map[x][y] & MP_LOMASK;
}

static int turn_to(int p, int d)
{
    if (p == d) {
        return p;
    }
    if (p < d) {
        p += (d - p < 4) ? 1 : -1;
    } else {
        p += (p - d < 4) ? -1 : 1;
    }
    if (p > 8) {
        p = 1;
    }
    if (p < 1) {
        p = 8;
    }
    return p;
}

static int try_other(int tpoo, int told, int tnew)
{
    int z = told + 4;

    if (z > 8) {
        z -= 8;
    }
    if (tnew != z) {
        return 0;
    }
    return tpoo == MP_POWERBASE || tpoo == MP_POWERBASE + 1 ||
           tpoo == MP_RAILBASE || tpoo == MP_RAILBASE + 1;
}

static int sprite_not_in_bounds(const MpSprite *s)
{
    int x = s->x + s->x_hot;
    int y = s->y + s->y_hot;

    return x < 0 || y < 0 || x >= (MP_WORLD_W << 4) || y >= (MP_WORLD_H << 4);
}

static int get_dir(MpAux *a, int org_x, int org_y, int des_x, int des_y)
{
    static const short gdtab[13] = { 0, 3, 2, 1, 3, 4, 5, 7, 6, 5, 7, 8, 1 };
    int dx = des_x - org_x;
    int dy = des_y - org_y;
    int z;

    if (dx < 0) {
        z = (dy < 0) ? 11 : 8;
    } else {
        z = (dy < 0) ? 2 : 5;
    }
    dx = absi(dx);
    dy = absi(dy);
    a->abs_dist = dx + dy;
    if (dx * 2 < dy) {
        z++;
    } else if (dy * 2 < dy) { /* quirk del original: nunca se cumple */
        z--;
    }
    if (z < 0 || z > 12) {
        z = 0;
    }
    return gdtab[z];
}

static int check_collision(const MpSprite *s1, const MpSprite *s2)
{
    return s1->frame != 0 && s2->frame != 0 &&
           absi(s1->x + s1->x_hot - (s2->x + s2->x_hot)) +
           absi(s1->y + s1->y_hot - (s2->y + s2->y_hot)) < 30;
}

static void start_fire(MpSim *sim, int x, int y)
{
    int t, z;

    x >>= 4;
    y >>= 4;
    if (!mp_test_bounds(x, y)) {
        return;
    }
    z = sim->map[x][y];
    t = z & MP_LOMASK;
    if (!(z & MP_BURNBIT) && t != MP_DIRT) {
        return;
    }
    if (z & MP_ZONEBIT) {
        return;
    }
    sim->map[x][y] = mp_random_fire(sim);
}

static void start_fire_in_zone(MpSim *sim, int xloc, int yloc, int ch)
{
    int xmax, x, y, xt, yt;
    int value = mp_map_world_get(&sim->rate_of_growth_map, xloc, yloc);

    value = mp_clamp32(value - 20, -200, 200);
    mp_map_world_set(&sim->rate_of_growth_map, xloc, yloc, (int16_t)value);

    ch &= MP_LOMASK;
    if (ch < MP_PORTBASE) {
        xmax = 2;
    } else if (ch == MP_AIRPORT) {
        xmax = 5;
    } else {
        xmax = 4;
    }
    for (x = -1; x < xmax; x++) {
        for (y = -1; y < xmax; y++) {
            xt = xloc + x;
            yt = yloc + y;
            if (mp_test_bounds(xt, yt) &&
                (sim->map[xt][yt] & MP_LOMASK) >= MP_ROADBASE) {
                sim->map[xt][yt] |= MP_BULLBIT;
            }
        }
    }
}

static void make_explosion_at(MpSim *sim, int x, int y)
{
    mp_sprite_make_explosion_at(sim, x, y);
}

static int check_wet(int x)
{
    return x == MP_HPOWER || x == MP_VPOWER || x == MP_HRAIL ||
           x == MP_VRAIL || x == MP_BRWH || x == MP_BRWV;
}

static void destroy_map_tile(MpSim *sim, int ox, int oy)
{
    int x = ox >> 4;
    int y = oy >> 4;
    int z, t;

    if (!mp_test_bounds(x, y)) {
        return;
    }
    z = sim->map[x][y];
    t = z & MP_LOMASK;
    if (t >= MP_TREEBASE) {
        if (!(z & MP_BURNBIT)) {
            if (t >= MP_ROADBASE && t <= MP_LASTROAD) {
                sim->map[x][y] = MP_RIVER;
            }
            return;
        }
        if (z & MP_ZONEBIT) {
            start_fire_in_zone(sim, x, y, z);
            if (t > MP_RZB) {
                make_explosion_at(sim, ox, oy);
            }
        }
        if (check_wet(t)) {
            sim->map[x][y] = MP_RIVER;
        } else {
            sim->map[x][y] = (uint16_t)((sim->do_animation ? MP_TINYEXP
                                         : (MP_LASTTINYEXP - 3)) |
                                        MP_BULLBIT | MP_ANIMBIT);
        }
    }
}

static void explode_sprite(MpSim *sim, MpSprite *s)
{
    int x, y;

    s->frame = 0;
    x = s->x + s->x_hot;
    y = s->y + s->y_hot;
    make_explosion_at(sim, x, y);
    x >>= 4;
    y >>= 4;
    switch (s->type) {
        case MP_SPRITE_AIRPLANE:
            mp_send_message(sim, MP_MESSAGE_PLANE_CRASHED, x, y, 1, 0);
            break;
        case MP_SPRITE_SHIP:
            mp_send_message(sim, MP_MESSAGE_SHIP_CRASHED, x, y, 1, 0);
            break;
        case MP_SPRITE_TRAIN:
            mp_send_message(sim, MP_MESSAGE_TRAIN_CRASHED, x, y, 1, 0);
            break;
        case MP_SPRITE_HELICOPTER:
            mp_send_message(sim, MP_MESSAGE_HELICOPTER_CRASHED, x, y, 1, 0);
            break;
        default:
            break;
    }
}

/* ------------------------------------------------------------------ */
/* Comportamiento de cada sprite                                        */
/* ------------------------------------------------------------------ */

static void do_train(MpSim *sim, MpAux *a, MpSprite *s)
{
    static const short cx[4] = { 0, 16, 0, -16 };
    static const short cy[4] = { -16, 0, 16, 0 };
    static const short dx[5] = { 0, 4, 0, -4, 0 };
    static const short dy[5] = { -4, 0, 4, 0, 0 };
    static const short pic2[5] = { 1, 2, 1, 2, 5 };
    int z, dir, dir2, c;

    (void)a;
    if (s->frame == 3 || s->frame == 4) {
        s->frame = pic2[s->dir];
    }
    s->x += dx[s->dir];
    s->y += dy[s->dir];

    if ((sim->sprite_cycle & 3) == 0) {
        dir = mp_get_random16(sim) & 3;
        for (z = dir; z < dir + 4; z++) {
            dir2 = z & 3;
            if (s->dir != 4 && dir2 == ((s->dir + 2) & 3)) {
                continue;
            }
            c = get_char(sim, s->x + cx[dir2] + 48, s->y + cy[dir2]);
            if ((c >= MP_RAILBASE && c <= MP_LASTRAIL) ||
                c == MP_RAILVPOWERH || c == MP_RAILHPOWERV) {
                if (s->dir != dir2 && s->dir != 4) {
                    s->frame = (s->dir + dir2 == 3) ? 3 : 4;
                } else {
                    s->frame = pic2[dir2];
                }
                if (c == MP_HRAIL || c == MP_VRAIL) {
                    s->frame = 5;
                }
                s->dir = dir2;
                return;
            }
        }
        if (s->dir == 4) {
            s->frame = 0;
            return;
        }
        s->dir = 4;
    }
}

static void do_copter(MpSim *sim, MpAux *a, MpSprite *s)
{
    static const short cdx[9] = { 0, 0, 3, 5, 3, 0, -3, -5, -3 };
    static const short cdy[9] = { 0, -5, -3, 0, 3, 5, 3, 0, -3 };
    int z;

    if (s->sound_count > 0) {
        s->sound_count--;
    }
    if (s->control < 0) {
        if (s->count > 0) {
            s->count--;
        }
        if (s->count == 0) {
            MpSprite *o = get_sprite(a, MP_SPRITE_MONSTER);
            if (o != NULL) {
                s->dest_x = o->x;
                s->dest_y = o->y;
            } else {
                o = get_sprite(a, MP_SPRITE_TORNADO);
                if (o != NULL) {
                    s->dest_x = o->x;
                    s->dest_y = o->y;
                } else {
                    s->dest_x = s->orig_x;
                    s->dest_y = s->orig_y;
                }
            }
        }
        if (s->count == 0) {
            get_dir(a, s->x, s->y, s->orig_x, s->orig_y);
            if (a->abs_dist < 30) {
                s->frame = 0;
                return;
            }
        }
    } else {
        get_dir(a, s->x, s->y, s->dest_x, s->dest_y);
        if (a->abs_dist < 16) {
            s->dest_x = s->orig_x;
            s->dest_y = s->orig_y;
            s->control = -1;
        }
    }

    if (s->sound_count == 0) {
        int x = (s->x + 48) / 16;
        int y = s->y / 16;

        if (x >= 0 && x < MP_WORLD_W && y >= 0 && y < MP_WORLD_H) {
            if (mp_map_world_get(&sim->traffic_density_map, x, y) > 170 &&
                (mp_get_random16(sim) & 7) == 0) {
                mp_send_message(sim, MP_MESSAGE_HEAVY_TRAFFIC, x + 1, y + 1,
                                1, 0);
                s->sound_count = 200;
            }
        }
    }

    z = s->frame;
    if ((sim->sprite_cycle & 3) == 0) {
        int d = get_dir(a, s->x, s->y, s->dest_x, s->dest_y);
        z = turn_to(z, d);
        s->frame = z;
    }
    s->x += cdx[z];
    s->y += cdy[z];
}

static void do_airplane(MpSim *sim, MpAux *a, MpSprite *s)
{
    static const short cdx[12] = { 0, 0, 6, 8, 6, 0, -6, -8, -6, 8, 8, 8 };
    static const short cdy[12] = { 0, -8, -6, 0, 6, 8, 6, 0, -6, 0, 0, 0 };
    int z = s->frame;

    if ((sim->sprite_cycle % 5) == 0) {
        if (z > 8) { /* despegue */
            z--;
            if (z < 9) {
                z = 3;
            }
            s->frame = z;
        } else {
            int d = get_dir(a, s->x, s->y, s->dest_x, s->dest_y);
            z = turn_to(z, d);
            s->frame = z;
        }
    }
    if (a->abs_dist < 50) {
        s->dest_x = mp_get_random(sim, (MP_WORLD_W * 16) + 100) - 50;
        s->dest_y = mp_get_random(sim, (MP_WORLD_H * 16) + 100) - 50;
    }
    if (sim->enable_disasters) {
        MpSprite *o;
        int explode = 0;

        for (o = a->list; o != NULL; o = o->next) {
            if (o->frame == 0 || o == s) {
                continue;
            }
            if ((o->type == MP_SPRITE_HELICOPTER ||
                 o->type == MP_SPRITE_AIRPLANE) && check_collision(s, o)) {
                explode_sprite(sim, o);
                explode = 1;
            }
        }
        if (explode) {
            explode_sprite(sim, s);
        }
    }
    s->x += cdx[z];
    s->y += cdy[z];
    if (sprite_not_in_bounds(s)) {
        s->frame = 0;
    }
}

static void do_ship(MpSim *sim, MpAux *a, MpSprite *s)
{
    static const short bdx[9] = { 0, 0, 1, 1, 1, 0, -1, -1, -1 };
    static const short bdy[9] = { 0, -1, -1, 0, 1, 1, 1, 0, -1 };
    static const short bpx[9] = { 0, 0, 2, 2, 2, 0, -2, -2, -2 };
    static const short bpy[9] = { 0, -2, -2, 0, 2, 2, 2, 0, -2 };
    static const short clr[8] = { MP_RIVER, MP_CHANNEL, MP_POWERBASE,
                                  MP_POWERBASE + 1, MP_RAILBASE,
                                  MP_RAILBASE + 1, MP_BRWH, MP_BRWV };
    int x, y, z, t = MP_RIVER, tem, pem;

    (void)a;
    if (s->sound_count > 0) {
        s->sound_count--;
    }
    if (!s->sound_count) {
        if ((mp_get_random16(sim) & 3) == 1) {
            if (sim->scenario == MP_SC_SAN_FRANCISCO &&
                mp_get_random(sim, 10) < 5) {
                /* sirena de niebla */
            }
        }
        s->sound_count = 200;
    }
    if (s->count > 0) {
        s->count--;
    }
    if (s->count == 0) {
        s->count = 9;
        if (s->frame != s->new_dir) {
            s->frame = turn_to(s->frame, s->new_dir);
            return;
        }
        tem = mp_get_random16(sim) & 7;
        for (pem = tem; pem < (tem + 8); pem++) {
            z = (pem & 7) + 1;
            if (z == s->dir) {
                continue;
            }
            x = ((s->x + (48 - 1)) >> 4) + bdx[z];
            y = (s->y >> 4) + bdy[z];
            if (mp_test_bounds(x, y)) {
                t = sim->map[x][y] & MP_LOMASK;
                if (t == MP_CHANNEL || t == MP_BRWH || t == MP_BRWV ||
                    try_other(t, s->dir, z)) {
                    s->new_dir = z;
                    s->frame = turn_to(s->frame, s->new_dir);
                    s->dir = z + 4;
                    if (s->dir > 8) {
                        s->dir -= 8;
                    }
                    break;
                }
            }
        }
        if (pem == (tem + 8)) {
            s->dir = 10;
            s->new_dir = (mp_get_random16(sim) & 7) + 1;
        }
    } else {
        z = s->frame;
        if (z == s->new_dir) {
            s->x += bpx[z];
            s->y += bpy[z];
        }
    }
    if (sprite_not_in_bounds(s)) {
        s->frame = 0;
        return;
    }
    for (z = 0; z < 8; z++) {
        if (t == clr[z]) {
            break;
        }
        if (z == 7) {
            explode_sprite(sim, s);
            destroy_map_tile(sim, s->x + 48, s->y);
        }
    }
}

static void do_monster(MpSim *sim, MpAux *a, MpSprite *s)
{
    static const short gx[5] = { 2, 2, -2, -2, 0 };
    static const short gy[5] = { -2, 2, 2, -2, 0 };
    static const short nd1[4] = { 0, 1, 2, 3 };
    static const short nd2[4] = { 1, 2, 3, 0 };
    static const short nn1[4] = { 2, 5, 8, 11 };
    static const short nn2[4] = { 11, 2, 5, 8 };
    int d, z, c;
    MpSprite *o;

    if (s->sound_count > 0) {
        s->sound_count--;
    }
    if (s->control < 0) {
        if (s->control == -2) {
            d = (s->frame - 1) / 3;
            z = (s->frame - 1) % 3;
            if (z == 2) {
                s->step = 0;
            }
            if (z == 0) {
                s->step = 1;
            }
            z += s->step ? 1 : -1;
            c = get_dir(a, s->x, s->y, s->dest_x, s->dest_y);
            if (a->abs_dist < 18) {
                s->control = -1;
                s->count = 1000;
                s->flag = 1;
                s->dest_x = s->orig_x;
                s->dest_y = s->orig_y;
            } else {
                c = (c - 1) / 2;
                if ((c != d && mp_get_random(sim, 5) == 0) ||
                    mp_get_random(sim, 20) == 0) {
                    int diff = (c - d) & 3;
                    if (diff == 1 || diff == 3) {
                        d = c;
                    } else {
                        d += (mp_get_random16(sim) & 1) ? 1 : -1;
                        d &= 3;
                    }
                } else if (mp_get_random(sim, 20) == 0) {
                    d += (mp_get_random16(sim) & 1) ? 1 : -1;
                    d &= 3;
                }
            }
        } else {
            d = (s->frame - 1) / 3;
            if (d < 4) {
                z = (s->frame - 1) % 3;
                if (z == 2) {
                    s->step = 0;
                }
                if (z == 0) {
                    s->step = 1;
                }
                z += s->step ? 1 : -1;
                get_dir(a, s->x, s->y, s->dest_x, s->dest_y);
                if (a->abs_dist < 60) {
                    if (s->flag == 0) {
                        s->flag = 1;
                        s->dest_x = s->orig_x;
                        s->dest_y = s->orig_y;
                    } else {
                        s->frame = 0;
                        return;
                    }
                }
                c = get_dir(a, s->x, s->y, s->dest_x, s->dest_y);
                c = (c - 1) / 2;
                if (c != d && !mp_get_random(sim, 10)) {
                    z = (mp_get_random16(sim) & 1) ? nd1[d] : nd2[d];
                    d = 4;
                    if (!s->sound_count) {
                        s->sound_count = 50 + mp_get_random(sim, 100);
                    }
                }
            } else {
                d = 4;
                c = s->frame;
                z = (c - 13) & 3;
                if (!(mp_get_random16(sim) & 3)) {
                    z = (mp_get_random16(sim) & 1) ? nn1[z] : nn2[z];
                    d = (z - 1) / 3;
                    z = (z - 1) % 3;
                }
            }
        }
    } else {
        d = s->control;
        z = (s->frame - 1) % 3;
        if (z == 2) {
            s->step = 0;
        }
        if (z == 0) {
            s->step = 1;
        }
        z += s->step ? 1 : -1;
    }

    z = d * 3 + z + 1;
    if (z > 16) {
        z = 16;
    }
    s->frame = z;
    s->x += gx[d];
    s->y += gy[d];
    if (s->count > 0) {
        s->count--;
    }
    c = get_char(sim, s->x + s->x_hot, s->y + s->y_hot);
    if (c == -1 || (c == MP_RIVER && s->count != 0 && s->control == -1)) {
        s->frame = 0;
    }
    for (o = a->list; o != NULL; o = o->next) {
        if (o->frame != 0 &&
            (o->type == MP_SPRITE_AIRPLANE || o->type == MP_SPRITE_HELICOPTER ||
             o->type == MP_SPRITE_SHIP || o->type == MP_SPRITE_TRAIN) &&
            check_collision(s, o)) {
            explode_sprite(sim, o);
        }
    }
    destroy_map_tile(sim, s->x + 48, s->y + 16);
}

static void do_tornado(MpSim *sim, MpAux *a, MpSprite *s)
{
    static const short cdx[6] = { 2, 3, 2, 0, -2, -3 };
    static const short cdy[6] = { -2, 0, 2, 3, 2, 0 };
    int z = s->frame;
    MpSprite *o;

    if (z == 2) {
        z = s->flag ? 3 : 1;
    } else {
        s->flag = (z == 1) ? 1 : 0;
        z = 2;
    }
    if (s->count > 0) {
        s->count--;
    }
    s->frame = z;
    for (o = a->list; o != NULL; o = o->next) {
        if (o->frame != 0 &&
            (o->type == MP_SPRITE_AIRPLANE || o->type == MP_SPRITE_HELICOPTER ||
             o->type == MP_SPRITE_SHIP || o->type == MP_SPRITE_TRAIN) &&
            check_collision(s, o)) {
            explode_sprite(sim, o);
        }
    }
    z = mp_get_random(sim, 5);
    s->x += cdx[z];
    s->y += cdy[z];
    if (sprite_not_in_bounds(s)) {
        s->frame = 0;
    }
    if (s->count != 0 && mp_get_random(sim, 500) == 0) {
        s->frame = 0;
    }
    destroy_map_tile(sim, s->x + 48, s->y + 40);
}

static void do_explosion(MpSim *sim, MpAux *a, MpSprite *s)
{
    (void)a;
    if ((sim->sprite_cycle & 1) == 0) {
        if (s->frame == 1) {
            mp_send_message(sim, MP_MESSAGE_EXPLOSION_REPORTED,
                            (s->x >> 4) + 3, s->y >> 4, 0, 0);
        }
        s->frame++;
    }
    if (s->frame > 6) {
        s->frame = 0;
        start_fire(sim, s->x + 48 - 8, s->y + 16);
        start_fire(sim, s->x + 48 - 24, s->y);
        start_fire(sim, s->x + 48 + 8, s->y);
        start_fire(sim, s->x + 48 - 24, s->y + 32);
        start_fire(sim, s->x + 48 + 8, s->y + 32);
    }
}

void mp_sprites_move(MpSim *sim)
{
    MpAux *a = (MpAux *)sim->aux;
    MpSprite *s, *next;

    if (a == NULL || sim->sim_speed == 0) {
        return;
    }
    sim->sprite_cycle++;
    for (s = a->list; s != NULL; s = next) {
        next = s->next;
        if (s->frame > 0) {
            switch (s->type) {
                case MP_SPRITE_TRAIN: do_train(sim, a, s); break;
                case MP_SPRITE_HELICOPTER: do_copter(sim, a, s); break;
                case MP_SPRITE_AIRPLANE: do_airplane(sim, a, s); break;
                case MP_SPRITE_SHIP: do_ship(sim, a, s); break;
                case MP_SPRITE_MONSTER: do_monster(sim, a, s); break;
                case MP_SPRITE_TORNADO: do_tornado(sim, a, s); break;
                case MP_SPRITE_EXPLOSION: do_explosion(sim, a, s); break;
                default: break;
            }
            if (s->type == MP_SPRITE_SHIP && s->frame > 0) {
                /* getBoatDistance() del motor usa estos tiles. */
                sim->ship_sprite_x = (s->x + 47) >> 4;
                sim->ship_sprite_y = s->y >> 4;
            }
        }
        if (s->frame == 0) {
            switch (s->type) {
                case MP_SPRITE_TRAIN: sim->train_sprite_active = 0; break;
                case MP_SPRITE_SHIP: sim->ship_sprite_active = 0; break;
                case MP_SPRITE_MONSTER: sim->monster_sprite_active = 0; break;
                case MP_SPRITE_TORNADO: sim->tornado_sprite_active = 0; break;
                default: break;
            }
            destroy_sprite(a, s);
        }
    }
}
