/* vista.c
 *
 * Micropolis para SaguiOS (D660) -- composición de la vista del mapa (ver vista.h).
 *
 * Cada casilla se pinta así: si su tile no es opaco, primero los cuatro cuartos de terreno que le tocan de los tiles
 * duales de sus cuatro esquinas; encima, el tile de la casilla (copiado si es opaco, con mezcla alfa si lleva alfa).
 */

#include "vista.h"
#include "arte.h"
#include "mp_sprite.h"

#include <stdlib.h>
#include <string.h>

#define C_VACIO 0xff10151cu        /* fuera del mapa */

int vista_crear(Vista *v, int w, int h)
{
    memset(v, 0, sizeof(*v));
    v->px = malloc((size_t)w * h * 4);
    if (v->px == NULL) return -1;
    v->w = w;
    v->h = h;
    return 0;
}

void vista_liberar(Vista *v)
{
    free(v->px);
    v->px = NULL;
}

void vista_invalidar(Vista *v)
{
    v->valida = 0;
}

static inline uint32_t sobre(uint32_t s, uint32_t d)
{
    uint32_t a = s >> 24, ia = 255 - a;
    uint32_t rb = ((s & 0xff00ffu) * a + (d & 0xff00ffu) * ia + 0x800080u) >> 8;
    uint32_t g = ((s & 0x00ff00u) * a + (d & 0x00ff00u) * ia + 0x008000u) >> 8;
    return 0xff000000u | (rb & 0xff00ffu) | (g & 0x00ff00u);
}

/* Copia el rectángulo (sx, sy, w, h) de src (lado sw) a (dx, dy) del búfer, recortado al rectángulo de recorte. */
static void copiar(Vista *v, const uint32_t *src, int sw, int sx, int sy, int w, int h, int dx, int dy,
                   int rx0, int ry0, int rx1, int ry1, int alfa)
{
    int y, x;
    if (dx < rx0) { sx += rx0 - dx; w -= rx0 - dx; dx = rx0; }
    if (dy < ry0) { sy += ry0 - dy; h -= ry0 - dy; dy = ry0; }
    if (dx + w > rx1) w = rx1 - dx;
    if (dy + h > ry1) h = ry1 - dy;
    if (w <= 0 || h <= 0) return;
    for (y = 0; y < h; y++) {
        const uint32_t *s = src + (size_t)(sy + y) * sw + sx;
        uint32_t *d = v->px + (size_t)(dy + y) * v->w + dx;
        if (!alfa) {
            memcpy(d, s, (size_t)w * 4);
            continue;
        }
        for (x = 0; x < w; x++) {
            uint32_t p = s[x], a = p >> 24;
            if (a == 0) continue;
            d[x] = a == 255 ? p : sobre(p, d[x]);
        }
    }
}

static int clase(MpSim *sim, int x, int y)
{
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x >= MP_WORLD_W) x = MP_WORLD_W - 1;
    if (y >= MP_WORLD_H) y = MP_WORLD_H - 1;
    return arte_clase(sim->map[x][y] & MP_LOMASK);
}

static void pintar_casilla(Vista *v, MpSim *sim, int z, int x, int y, int ox, int oy)
{
    int s = arte_lado[z], m = s / 2;
    int px = x * s - ox, py = y * s - oy;
    int rx0 = px < 0 ? 0 : px, ry0 = py < 0 ? 0 : py;
    int rx1 = px + s > v->w ? v->w : px + s, ry1 = py + s > v->h ? v->h : py + s;
    int t, tipo;

    if (rx0 >= rx1 || ry0 >= ry1) return;
    if (x < 0 || y < 0 || x >= MP_WORLD_W || y >= MP_WORLD_H) {
        int yy, xx;
        for (yy = ry0; yy < ry1; yy++) {
            for (xx = rx0; xx < rx1; xx++) v->px[(size_t)yy * v->w + xx] = C_VACIO;
        }
        return;
    }
    t = sim->map[x][y] & MP_LOMASK;
    tipo = arte_tipo(t);
    if (tipo != ARTE_OPACO) {
        int c = clase(sim, x, y);
        int cn = clase(sim, x, y - 1), cs = clase(sim, x, y + 1), co = clase(sim, x - 1, y), ce = clase(sim, x + 1, y);
        int cno = clase(sim, x - 1, y - 1), cne = clase(sim, x + 1, y - 1), cso = clase(sim, x - 1, y + 1), cse = clase(sim, x + 1, y + 1);
        const uint32_t *d;
        /* esquina de arriba a la izquierda: su cuarto de abajo a la derecha */
        d = arte_dual(z, cno, cn, co, c, (x & 1) | ((y & 1) << 1));
        if (d) copiar(v, d, s, m, m, m, m, px, py, rx0, ry0, rx1, ry1, 0);
        d = arte_dual(z, cn, cne, c, ce, ((x + 1) & 1) | ((y & 1) << 1));
        if (d) copiar(v, d, s, 0, m, m, m, px + m, py, rx0, ry0, rx1, ry1, 0);
        d = arte_dual(z, co, c, cso, cs, (x & 1) | (((y + 1) & 1) << 1));
        if (d) copiar(v, d, s, m, 0, m, m, px, py + m, rx0, ry0, rx1, ry1, 0);
        d = arte_dual(z, c, ce, cs, cse, ((x + 1) & 1) | (((y + 1) & 1) << 1));
        if (d) copiar(v, d, s, 0, 0, m, m, px + m, py + m, rx0, ry0, rx1, ry1, 0);
    }
    if (tipo != ARTE_NATURAL) {
        const uint32_t *p = arte_tile(z, t);
        if (p) copiar(v, p, s, 0, 0, s, s, px, py, rx0, ry0, rx1, ry1, tipo == ARTE_ALFA);
    }
    v->pintadas++;
}

static void marcar(Vista *v, int x0, int y0, int x1, int y1)
{
    int x, y;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= MP_WORLD_W) x1 = MP_WORLD_W - 1;
    if (y1 >= MP_WORLD_H) y1 = MP_WORLD_H - 1;
    for (y = y0; y <= y1; y++) {
        for (x = x0; x <= x1; x++) v->sucia[x * MP_WORLD_H + y] = 1;
    }
}

/* Sprite con su sombra. Devuelve en r el rectángulo de casillas que toca. */
static void pintar_sprite(Vista *v, const MpSprite *sp, int z, int ox, int oy, int *r)
{
    ArteImg im;
    int s = arte_lado[z], sx, sy, x, y, so;
    int vuela = sp->type == MP_SPRITE_HELICOPTER || sp->type == MP_SPRITE_AIRPLANE;

    r[0] = r[1] = 0; r[2] = r[3] = -1;
    if (sp->frame <= 0 || sp->type < 1 || sp->type > 8) return;
    if (arte_sprite(z, sp->type, sp->frame, &im) != 0) return;
    sx = (sp->x + sp->x_offset) * s / 16 - ox;
    sy = (sp->y + sp->y_offset) * s / 16 - oy;
    so = sp->type == MP_SPRITE_TORNADO || sp->type == MP_SPRITE_EXPLOSION ? 0 : (vuela ? s * 3 / 5 : s / 8);
    r[0] = (sx + ox) / s - 1; r[1] = (sy + oy) / s - 1;
    r[2] = (sx + ox + im.w + so) / s + 1; r[3] = (sy + oy + im.h + so) / s + 1;
    /* sombra: el alfa del sprite en negro translúcido, desplazado */
    if (so > 0) {
        for (y = 0; y < im.h; y++) {
            int dy = sy + so + y;
            if (dy < 0 || dy >= v->h) continue;
            for (x = 0; x < im.w; x++) {
                int dx = sx + so + x;
                uint32_t a = im.px[y * im.w + x] >> 24;
                if (dx < 0 || dx >= v->w || a == 0) continue;
                v->px[(size_t)dy * v->w + dx] = sobre((a * (vuela ? 70u : 95u) / 255u) << 24, v->px[(size_t)dy * v->w + dx]);
            }
        }
    }
    copiar(v, im.px, im.w, 0, 0, im.w, im.h, sx, sy, 0, 0, v->w, v->h, 1);
}

void vista_pintar(Vista *v, MpSim *sim, int z, int ox, int oy)
{
    int s = arte_lado[z];
    int x0 = (ox >= 0 ? ox / s : -((-ox + s - 1) / s)), y0 = (oy >= 0 ? oy / s : -((-oy + s - 1) / s));
    int x1 = (ox + v->w + s - 1) / s, y1 = (oy + v->h + s - 1) / s;
    int x, y, i, todo = !v->valida || v->z != z || v->ox != ox || v->oy != oy;
    const MpSprite *sp;

    v->pintadas = 0;
    if (todo) {
        for (i = 0; i < v->w * v->h; i++) v->px[i] = C_VACIO;
        memset(v->sucia, 1, sizeof(v->sucia));
        memset(v->ant, 0xff, sizeof(v->ant));
    } else {
        /* lo que cambió desde el fotograma anterior (y sus vecinas si cambió la clase del terreno) */
        int cx0 = x0 < 0 ? 0 : x0, cy0 = y0 < 0 ? 0 : y0, cx1 = x1 > MP_WORLD_W ? MP_WORLD_W : x1, cy1 = y1 > MP_WORLD_H ? MP_WORLD_H : y1;
        for (x = cx0; x < cx1; x++) {
            for (y = cy0; y < cy1; y++) {
                uint16_t t = sim->map[x][y] & MP_LOMASK, a = v->ant[x * MP_WORLD_H + y];
                if (t != a) {
                    if (a == 0xffff || arte_clase(a) != arte_clase(t)) marcar(v, x - 1, y - 1, x + 1, y + 1);
                    else v->sucia[x * MP_WORLD_H + y] = 1;
                }
            }
        }
        for (i = 0; i < v->spr_n; i++) marcar(v, v->spr_r[i][0], v->spr_r[i][1], v->spr_r[i][2], v->spr_r[i][3]);
    }
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            int dentro = x >= 0 && y >= 0 && x < MP_WORLD_W && y < MP_WORLD_H;
            if (dentro && !v->sucia[x * MP_WORLD_H + y]) continue;
            if (!dentro && !todo) continue;
            pintar_casilla(v, sim, z, x, y, ox, oy);
            if (dentro) {
                v->sucia[x * MP_WORLD_H + y] = 0;
                v->ant[x * MP_WORLD_H + y] = sim->map[x][y] & MP_LOMASK;
            }
        }
    }
    /* sprites (los que vuelan, al final) */
    v->spr_n = 0;
    for (i = 0; i < 2; i++) {
        for (sp = mp_sprites_first(sim); sp != NULL && v->spr_n < 48; sp = sp->next) {
            int vuela = sp->type == MP_SPRITE_HELICOPTER || sp->type == MP_SPRITE_AIRPLANE;
            if (vuela != i) continue;
            pintar_sprite(v, sp, z, ox, oy, v->spr_r[v->spr_n]);
            if (v->spr_r[v->spr_n][2] >= v->spr_r[v->spr_n][0]) v->spr_n++;
        }
    }
    v->z = z; v->ox = ox; v->oy = oy; v->valida = 1;
}
