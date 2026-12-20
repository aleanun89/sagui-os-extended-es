/* SPDX-License-Identifier: GPL-3.0-only */
/* mp_ext_agua.c
 *
 * Micropolis para SaguiOS (D664) -- módulo de agua: la red de tuberías del subsuelo.
 *
 * Modelo (se recalcula en cada ciclo de 16 fases, en la fase 11, tras el escaneo eléctrico):
 *
 *   - La red son las casillas del subsuelo con tubería o con un edificio (bomba, depósito o depuradora), unidas por
 *     sus cuatro lados. Cada trozo conexo es una red independiente.
 *   - Una bomba da agua si tiene corriente cerca (alguna casilla con corriente a 2 o menos): 48 unidades si tiene
 *     agua en la superficie a 2 o menos (río, lago, mar) y 20 si es un pozo.
 *   - Cada zona R, C o I pide 4 unidades y se conecta a la red si hay tubería bajo ella o en la casilla de al lado
 *     (a 2 o menos de su centro). Se sirven por orden de distancia (por la tubería) a la bomba más cercana: si falta
 *     agua, se quedan sin ella las más lejanas.
 *   - Los depósitos guardan lo que sobra (200 unidades cada uno) y lo dan cuando falta en una red que tenga depósito.
 *   - Las depuradoras tratan 80 unidades: lo que se sirve de más sale sin depurar y contamina la zona (+6).
 *   - Las zonas sin agua crecen menos (mp_ext_ajuste_zona).
 *   - D669: los edificios ocupan su casilla en la superficie y sin calle al lado no funcionan (mp_ext_superficie.c);
 *     una bomba sin corriente, un tramo de tubería sin bomba y la falta de agua se avisan al jugador.
 */

#include "mp_ext.h"
#include "mp_idioma.h"

#include <stdlib.h>
#include <string.h>

#define IDX(x, y) ((x) * MP_WORLD_H + (y))
#define N_CASILLAS (MP_WORLD_W * MP_WORLD_H)

#define AGUA_ZONA       4
#define AGUA_BOMBA_RIO  48
#define AGUA_BOMBA_POZO 20
#define AGUA_DEPOSITO   200
#define AGUA_DEPURA     80
#define MAX_REDES       512

typedef struct ZonaAgua {
    int16_t x, y;
    int16_t red;
    int16_t dist;
} ZonaAgua;

static int16_t g_red[MP_WORLD_MAX_TILES];      /* componente de cada casilla de la red (-1 fuera) */
static int16_t g_dist[MP_WORLD_MAX_TILES];     /* distancia por la tubería a una bomba con agua (32767 = sin bomba) */
static int32_t g_cola[MP_WORLD_MAX_TILES];   /* D666: índices de hasta 256 x 256 */
static ZonaAgua g_zonas[MP_WORLD_MAX_TILES / 9 + 16];

static int en_red(const MpExt *e, int i)
{
    uint8_t s = e->sub[i];
    int ed = (s & MPX_S_EDIF) >> MPX_S_EDIF_SH;
    return (s & MPX_S_TUBO) || ed == MPX_E_BOMBA || ed == MPX_E_DEPOSITO || ed == MPX_E_DEPURADORA;
}

int mpx_corriente_cerca(const MpSim *sim, int x, int y)
{
    int dx, dy;
    for (dx = -2; dx <= 2; dx++) {
        for (dy = -2; dy <= 2; dy++) {
            if (mp_test_bounds(x + dx, y + dy) && mp_map_world_get(&sim->power_grid_map, x + dx, y + dy)) return 1;
        }
    }
    return 0;
}

static int agua_superficie_cerca(const MpSim *sim, int x, int y)
{
    int dx, dy;
    for (dx = -2; dx <= 2; dx++) {
        for (dy = -2; dy <= 2; dy++) {
            if (mp_test_bounds(x + dx, y + dy)) {
                int t = sim->map[x + dx][y + dy] & MP_LOMASK;
                if (t >= MP_WATER_LOW && t <= MP_WATER_HIGH) return 1;
            }
        }
    }
    return 0;
}

/* ¿El tile es el centro de una zona R, C o I? */
static int centro_rci(MapValue v)
{
    int t = v & MP_LOMASK;
    if (!(v & MP_ZONEBIT)) return 0;
    return (t >= MP_RESBASE && t < MP_HOSPITAL) || (t >= MP_COMBASE && t < MP_PORTBASE);
}

static int cmp_zonas(const void *a, const void *b)
{
    const ZonaAgua *p = (const ZonaAgua *)a, *q = (const ZonaAgua *)b;
    if (p->red != q->red) return p->red - q->red;
    if (p->dist != q->dist) return p->dist - q->dist;
    if (p->x != q->x) return p->x - q->x;
    return p->y - q->y;
}

void mp_ext_redes_agua(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    static int32_t prod[MAX_REDES], depu[MAX_REDES], servido[MAX_REDES];
    static uint8_t con_deposito[MAX_REDES];
    int i, x, y, nredes = 0, nz = 0, cab, fin;
    int32_t sobra = 0, cap = 0;
    int bomba_sin_luz = -1, cortado = 0, falta = 0, cx0 = 0, cy0 = 0, fx0 = 0, fy0 = 0;

    if (e == NULL) return;
    memset(e->agua, 0, sizeof(e->agua));
    memset(e->zona_agua, 0, sizeof(e->zona_agua));
    e->agua_produccion = e->agua_demanda = e->agua_servida = e->agua_depurada = 0;
    e->deposito_cap = 0;
    e->zonas_con_agua = e->zonas_sin_agua = 0;
    if (!(e->modulos & MPX_AGUA)) return;

    /* 1. componentes de la red */
    for (i = 0; i < N_CASILLAS; i++) {
        g_red[i] = -1;
        g_dist[i] = 32767;
    }
    for (i = 0; i < N_CASILLAS; i++) {
        if (g_red[i] >= 0 || !en_red(e, i) || nredes >= MAX_REDES) continue;
        prod[nredes] = depu[nredes] = servido[nredes] = 0;
        con_deposito[nredes] = 0;
        cab = fin = 0;
        g_cola[fin++] = i;   /* D669: sin recortar a 16 bits (mapas de más de 32767 casillas) */
        g_red[i] = (int16_t)nredes;
        while (cab < fin) {
            int c = g_cola[cab++], cx = c / MP_WORLD_H, cy = c % MP_WORLD_H, d;
            int ed = (e->sub[c] & MPX_S_EDIF) >> MPX_S_EDIF_SH;
            static const int8_t ddx[4] = { 0, 1, 0, -1 }, ddy[4] = { -1, 0, 1, 0 };
            int va = ed != MPX_E_NADA && mp_ext_edificio_funciona(sim, c);   /* D669: sin calle al lado no funciona */
            if (ed == MPX_E_BOMBA && va && mpx_corriente_cerca(sim, cx, cy)) {
                prod[nredes] += agua_superficie_cerca(sim, cx, cy) ? AGUA_BOMBA_RIO : AGUA_BOMBA_POZO;
            } else if (ed == MPX_E_BOMBA && va && bomba_sin_luz < 0) {
                bomba_sin_luz = c;
            } else if (ed == MPX_E_DEPOSITO && va) {
                con_deposito[nredes] = 1;
                cap += AGUA_DEPOSITO;
            } else if (ed == MPX_E_DEPURADORA && va) {
                depu[nredes] += AGUA_DEPURA;
            }
            for (d = 0; d < 4; d++) {
                int nx = cx + ddx[d], ny = cy + ddy[d], n;
                if (!mp_test_bounds(nx, ny)) continue;
                n = IDX(nx, ny);
                if (g_red[n] < 0 && en_red(e, n)) {
                    g_red[n] = (int16_t)nredes;
                    g_cola[fin++] = n;
                }
            }
        }
        nredes++;
    }

    /* 2. distancia por la tubería desde las bombas con agua (todas a la vez) */
    cab = fin = 0;
    for (i = 0; i < N_CASILLAS; i++) {
        if (g_red[i] >= 0 && ((e->sub[i] & MPX_S_EDIF) >> MPX_S_EDIF_SH) == MPX_E_BOMBA &&
            mp_ext_edificio_funciona(sim, i) && mpx_corriente_cerca(sim, i / MP_WORLD_H, i % MP_WORLD_H)) {
            g_dist[i] = 0;
            g_cola[fin++] = i;   /* D669: sin recortar a 16 bits (mapas de más de 32767 casillas) */
        }
    }
    while (cab < fin) {
        int c = g_cola[cab++], cx = c / MP_WORLD_H, cy = c % MP_WORLD_H, d;
        static const int8_t ddx[4] = { 0, 1, 0, -1 }, ddy[4] = { -1, 0, 1, 0 };
        for (d = 0; d < 4; d++) {
            int nx = cx + ddx[d], ny = cy + ddy[d], n;
            if (!mp_test_bounds(nx, ny)) continue;
            n = IDX(nx, ny);
            if (g_red[n] >= 0 && g_dist[n] == 32767) {
                g_dist[n] = (int16_t)(g_dist[c] + 1);
                g_cola[fin++] = n;
            }
        }
    }

    /* 3. las zonas y la tubería más cercana a cada una */
    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            int dx, dy, mejor = -1, md = 32767;
            if (!centro_rci(sim->map[x][y])) continue;
            for (dx = -2; dx <= 2; dx++) {
                for (dy = -2; dy <= 2; dy++) {
                    int n;
                    if (!mp_test_bounds(x + dx, y + dy)) continue;
                    n = IDX(x + dx, y + dy);
                    if (g_red[n] >= 0 && (mejor < 0 || g_dist[n] < md)) {
                        mejor = n;
                        md = g_dist[n];
                    }
                }
            }
            if (mejor < 0 || md == 32767) {
                e->zonas_sin_agua++;                     /* sin tubería o en una red sin bomba */
                if (mejor >= 0) {                        /* D669: tiene tubería, pero el tramo no llega a una bomba */
                    if (cortado++ == 0) { cx0 = x; cy0 = y; }
                }
                continue;
            }
            g_zonas[nz].x = (int16_t)x;
            g_zonas[nz].y = (int16_t)y;
            g_zonas[nz].red = g_red[mejor];
            g_zonas[nz].dist = (int16_t)md;
            nz++;
        }
    }
    qsort(g_zonas, (size_t)nz, sizeof(g_zonas[0]), cmp_zonas);

    /* 4. reparto: cada red da lo que producen sus bombas; si tiene depósito, lo que falta sale de los depósitos */
    for (i = 0; i < nredes; i++) e->agua_produccion += prod[i];
    for (i = 0; i < nz; i++) {
        ZonaAgua *z = &g_zonas[i];
        int r = z->red, ok = 0;
        e->agua_demanda += AGUA_ZONA;
        if (servido[r] + AGUA_ZONA <= prod[r]) {
            ok = 1;
        } else if (con_deposito[r] && e->deposito_nivel >= AGUA_ZONA) {
            e->deposito_nivel -= AGUA_ZONA;
            ok = 1;
            prod[r] += AGUA_ZONA;                        /* se cuenta como producido para lo que sigue */
        }
        if (ok) {
            servido[r] += AGUA_ZONA;
            e->agua_servida += AGUA_ZONA;
            e->zonas_con_agua++;
            /* 1 depurada, 2 sin depurar */
            e->zona_agua[IDX(z->x, z->y)] = (uint8_t)(servido[r] <= depu[r] ? 1 : 2);
        } else {
            e->zonas_sin_agua++;
            if (falta++ == 0) { fx0 = z->x; fy0 = z->y; }
        }
    }
    for (i = 0; i < nredes; i++) {
        if (prod[i] > servido[i]) sobra += prod[i] - servido[i];
        e->agua_depurada += depu[i];
    }
    e->deposito_cap = cap;
    if (cap > 0) {
        e->deposito_nivel += sobra;
        if (e->deposito_nivel > cap) e->deposito_nivel = cap;
    } else {
        e->deposito_nivel = 0;
    }

    /* D669: avisos al jugador (de estado: como mucho uno cada medio año de cada clase) */
    if (sim->city_time > 0) {
        if (bomba_sin_luz >= 0) mpx_avisar(sim, MPX_AV_BOMBA_SIN_LUZ, bomba_sin_luz / MP_WORLD_H, bomba_sin_luz % MP_WORLD_H, 0, 1);
        if (cortado > 0) mpx_avisar(sim, MPX_AV_RED_SIN_BOMBA, cx0, cy0, cortado, 1);
        if (falta > 0) mpx_avisar(sim, MPX_AV_FALTA_AGUA, fx0, fy0, falta, 1);
    }

    /* 5. para la vista: la red con agua (1), sin agua (3) y lo regado alrededor (2) */
    for (i = 0; i < N_CASILLAS; i++) {
        if (g_red[i] < 0) continue;
        e->agua[i] = (uint8_t)(g_dist[i] != 32767 ? 1 : 3);
    }
    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            int dx, dy;
            if (e->agua[IDX(x, y)] != 1) continue;
            for (dx = -1; dx <= 1; dx++) {
                for (dy = -1; dy <= 1; dy++) {
                    if (mp_test_bounds(x + dx, y + dy) && e->agua[IDX(x + dx, y + dy)] == 0) {
                        e->agua[IDX(x + dx, y + dy)] = 2;
                    }
                }
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Registro                                                             */
/* ------------------------------------------------------------------ */

static void agua_fase(MpSim *sim, int fase)
{
    if (fase == 11) mp_ext_redes_agua(sim);
}

/* Las aguas que se sirven sin depurar contaminan la zona. */
static void agua_suelo(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int x, y;
    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            if (e->zona_agua[IDX(x, y)] == 2) {
                int p = mp_map_world_get(&sim->pollution_density_map, x, y) + 6;
                mp_map_world_set(&sim->pollution_density_map, x, y, (int16_t)(p > 255 ? 255 : p));
            }
        }
    }
}

static int agua_guardar(MpSim *sim, MpxEscritor *w)
{
    MpExt *e = mp_ext(sim);
    uint8_t b[4] = { (uint8_t)e->deposito_nivel, (uint8_t)(e->deposito_nivel >> 8), (uint8_t)(e->deposito_nivel >> 16),
                     (uint8_t)(e->deposito_nivel >> 24) };
    return mpx_seccion(w, "AGUA", 1, b, 4);
}

static int agua_cargar(MpSim *sim, const char *et, uint16_t ver, const uint8_t *d, uint32_t len)
{
    if (memcmp(et, "AGUA", 4) != 0) return 0;
    if (ver == 1 && len >= 4) mp_ext(sim)->deposito_nivel = (int32_t)mpx_u32(d);
    return 1;
}

/* Capa del minimapa: dónde llega el agua (rojo: tubería sin agua). */
static int capa_agua(const MpSim *sim, int x, int y)
{
    int a = mp_ext_agua(sim, x, y);
    MapValue v = sim->map[x][y];
    if ((v & MP_ZONEBIT) && mp_ext(sim)->zona_agua[IDX(x, y)] == 0 &&
        (v & MP_LOMASK) >= MP_RESBASE && (v & MP_LOMASK) < MP_PORTBASE) return 0;
    return a == 1 ? 255 : (a == 2 ? 170 : (a == 3 ? 40 : -1));
}

static const MpxCapa k_capas_agua[] = {
    { N_("Agua"), N_("sin agua"), N_("con agua"), 0xe85d55u, 0x3c9fb8u, 0x8fe3ffu, capa_agua },
    { NULL, NULL, NULL, 0, 0, 0, NULL }
};

const MpxModulo mpx_mod_agua = {
    MPX_AGUA, "agua", N_("Red de agua"),
    N_("Tuberías, bombas, depósitos y depuradoras; sin agua las zonas crecen menos"),
    NULL, agua_fase, agua_suelo, agua_guardar, agua_cargar, k_capas_agua
};
