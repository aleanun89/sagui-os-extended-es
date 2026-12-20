/* SPDX-License-Identifier: GPL-3.0-only */
/* mp_ext_solar.c
 *
 * Micropolis para SaguiOS (D669) -- módulo de energía solar: centrales solares de 3x3 casillas.
 *
 *   - Cuesta 1.300 $ (más lo que haya que nivelar) y 25 $ al año de mantenimiento; no contamina.
 *   - Da electricidad para unas 180 casillas de media (una de carbón, 700; una nuclear, 2.000), más en verano que en
 *     invierno: Micropolis no tiene día y noche, pero sí meses (`city_time` avanza 4 por mes), así que la producción
 *     sigue la estación (55 % en diciembre, 125 % en julio; tabla `k_mes`).
 *   - Sus nueve casillas son del motor (MPX_T_SOLAR, nivelables, inflamables y conductoras): no se construye encima,
 *     la corriente pasa por ellas, la excavadora y el fuego las alcanzan. Si falta alguna, la central se pierde (las
 *     que quedan pasan a escombros) y se avisa.
 *   - Entra en la red en `mp_do_power_scan` (gancho `mp_ext_energia`): su centro va a la pila eléctrica como una
 *     central más y su producción se suma a la de carbón y nuclear. Para los avisos del motor cuenta como central
 *     (`mp_ext_centrales`).
 *
 * Sección «SOLA» v1: u16 número de centrales y, por cada una, x e y en 16 bits.
 */

#include "mp_ext.h"
#include "mp_idioma.h"
#include "mp_power.h"
#include "mp_tool.h"
#include "mp_budget.h"

#include <string.h>

#define SOLAR_BASE 180

/* % de la producción media por mes (enero..diciembre). */
static const int k_mes[12] = { 60, 70, 85, 100, 115, 122, 125, 118, 102, 82, 64, 55 };

int mp_ext_solar_mes(int mes)
{
    if (mes < 0 || mes > 11) mes = 0;
    return SOLAR_BASE * k_mes[mes] / 100;
}

static int mes_de(const MpSim *sim)
{
    return (int)((sim->city_time % 48) / 4);
}

static int entera(const MpSim *sim, const MpxSolar *p)
{
    int dx, dy;
    for (dx = -1; dx <= 1; dx++)
        for (dy = -1; dy <= 1; dy++)
            if (!mp_test_bounds(p->x + dx, p->y + dy) || (sim->map[p->x + dx][p->y + dy] & MP_LOMASK) != MPX_T_SOLAR) return 0;
    return 1;
}

int mp_ext_solar_de(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    int i;
    if (e == NULL || !(e->modulos & MPX_SOLAR)) return -1;
    for (i = 0; i < e->n_solares; i++) {
        int dx = x - e->solares[i].x, dy = y - e->solares[i].y;
        if (dx >= -1 && dx <= 1 && dy >= -1 && dy <= 1) return i;
    }
    return -1;
}

int mp_ext_poner_solar(MpSim *sim, int x, int y, int coste)
{
    MpExt *e = mp_ext(sim);
    int dx, dy, r;

    if (e == NULL || !(e->modulos & MPX_SOLAR)) return MP_TOOLRESULT_FAILED;
    if (e->n_solares >= MPX_MAX_SOLARES) return MP_TOOLRESULT_FAILED;
    if (x < 1 || y < 1 || x >= MP_WORLD_W - 1 || y >= MP_WORLD_H - 1) return MP_TOOLRESULT_FAILED;
    for (dx = -1; dx <= 1; dx++)
        for (dy = -1; dy <= 1; dy++)
            if ((r = mpx_casilla_libre(sim, x + dx, y + dy, &coste)) != MP_TOOLRESULT_OK) return r;
    if (coste > sim->total_funds) return MP_TOOLRESULT_NO_MONEY;
    mp_spend(sim, coste);
    for (dx = -1; dx <= 1; dx++)
        for (dy = -1; dy <= 1; dy++) mp_map_set_tile(sim, x + dx, y + dy, (MapValue)(MPX_T_SOLAR | MPX_T_BITS));
    memset(&e->solares[e->n_solares], 0, sizeof(e->solares[0]));
    e->solares[e->n_solares].x = (int16_t)x;
    e->solares[e->n_solares].y = (int16_t)y;
    e->n_solares++;
    return MP_TOOLRESULT_OK;
}

/* Quita las centrales a las que les falta alguna casilla (las que quedan, a escombros) y calcula la producción. */
static void repasar(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int i = 0, prod = mp_ext_solar_mes(mes_de(sim));

    e->solar_produccion = 0;
    while (i < e->n_solares) {
        MpxSolar *p = &e->solares[i];
        if (!entera(sim, p)) {
            int dx, dy, derribada = 0;
            /* con la excavadora queda tierra (se derriba entera, como una zona); con fuego o agua, escombros */
            for (dx = -1; dx <= 1; dx++)
                for (dy = -1; dy <= 1; dy++)
                    if (mp_test_bounds(p->x + dx, p->y + dy) && sim->map[p->x + dx][p->y + dy] == MP_DIRT) derribada = 1;
            for (dx = -1; dx <= 1; dx++)
                for (dy = -1; dy <= 1; dy++) {
                    int x = p->x + dx, y = p->y + dy;
                    if (mp_test_bounds(x, y) && (sim->map[x][y] & MP_LOMASK) == MPX_T_SOLAR) {
                        mp_map_set_tile(sim, x, y, derribada ? (MapValue)MP_DIRT :
                                                    (MapValue)((MP_RUBBLE + (mp_ext_azar(e) & 3)) | MP_BULLBIT));
                    }
                }
            mpx_avisar(sim, MPX_AV_SOLAR_PERDIDA, p->x, p->y, derribada, 0);
            e->solares[i] = e->solares[e->n_solares - 1];
            e->n_solares--;
            continue;
        }
        p->produccion = (int16_t)prod;
        e->solar_produccion += prod;
        i++;
    }
}

int32_t mp_ext_energia(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int i;
    int32_t total = 0;

    if (e == NULL || !(e->modulos & MPX_SOLAR)) return 0;
    for (i = 0; i < e->n_solares; i++) {
        MpPosition pos;
        if (!entera(sim, &e->solares[i])) continue;      /* se quitará en la fase 11 */
        pos.pos_x = e->solares[i].x;
        pos.pos_y = e->solares[i].y;
        mp_push_power_stack(sim, &pos);
        total += mp_ext_solar_mes(mes_de(sim));
    }
    return total;
}

int mp_ext_centrales(const MpSim *sim)
{
    const MpExt *e = mp_ext(sim);
    int i, n = 0;
    if (e == NULL || !(e->modulos & MPX_SOLAR)) return 0;
    for (i = 0; i < e->n_solares; i++) n += entera(sim, &e->solares[i]);
    return n;
}

/* ------------------------------------------------------------------ */
/* Registro                                                             */
/* ------------------------------------------------------------------ */

static void solar_fase(MpSim *sim, int fase)
{
    if (fase == 11) repasar(sim);
}

static int solar_guardar(MpSim *sim, MpxEscritor *w)
{
    MpExt *e = mp_ext(sim);
    uint8_t b[2 + MPX_MAX_SOLARES * 4];
    int i;
    b[0] = (uint8_t)e->n_solares;
    b[1] = (uint8_t)(e->n_solares >> 8);
    for (i = 0; i < e->n_solares; i++) {
        b[2 + i * 4] = (uint8_t)e->solares[i].x;
        b[3 + i * 4] = (uint8_t)(e->solares[i].x >> 8);
        b[4 + i * 4] = (uint8_t)e->solares[i].y;
        b[5 + i * 4] = (uint8_t)(e->solares[i].y >> 8);
    }
    return mpx_seccion(w, "SOLA", 1, b, (uint32_t)(2 + e->n_solares * 4));
}

static int solar_cargar(MpSim *sim, const char *et, uint16_t ver, const uint8_t *d, uint32_t len)
{
    MpExt *e = mp_ext(sim);
    int i, n;
    if (memcmp(et, "SOLA", 4) != 0) return 0;
    if (ver != 1 || len < 2) return 1;
    n = d[0] | (d[1] << 8);
    if (n > MPX_MAX_SOLARES) n = MPX_MAX_SOLARES;
    e->n_solares = 0;
    for (i = 0; i < n && (uint32_t)(2 + i * 4 + 4) <= len; i++) {
        int x = (int16_t)(d[2 + i * 4] | (d[3 + i * 4] << 8)), y = (int16_t)(d[4 + i * 4] | (d[5 + i * 4] << 8));
        if (x < 1 || y < 1 || x >= MP_WORLD_W - 1 || y >= MP_WORLD_H - 1) continue;
        e->solares[e->n_solares].x = (int16_t)x;
        e->solares[e->n_solares].y = (int16_t)y;
        e->solares[e->n_solares].produccion = 0;
        e->n_solares++;
    }
    return 1;
}

/* Capa del minimapa: las centrales solares y la casilla que alimentan (la red eléctrica, atenuada). */
static int capa_solar(const MpSim *sim, int x, int y)
{
    if ((sim->map[x][y] & MP_LOMASK) == MPX_T_SOLAR) return 255;
    return mp_map_world_get(&sim->power_grid_map, x, y) ? 90 : -1;
}

static const MpxCapa k_capas_solar[] = {
    { N_("Solar"), N_("red eléctrica"), N_("centrales solares"), 0x6b5a2au, 0xd9a33au, 0x58b8ffu, capa_solar },
    { NULL, NULL, NULL, 0, 0, 0, NULL }
};

const MpxModulo mpx_mod_solar = {
    MPX_SOLAR, "solar", N_("Energía solar"),
    N_("Centrales solares de 3x3: corriente sin humo, menos que el carbón y más en verano"),
    NULL, solar_fase, NULL, solar_guardar, solar_cargar, k_capas_solar
};
