/* SPDX-License-Identifier: GPL-3.0-only */
/* mp_ext_superficie.c
 *
 * Micropolis para SaguiOS (D669) -- lo que los edificios del subsuelo ocupan en la superficie, los avisos de los
 * módulos al jugador y los consejos sobre lo que falta en las redes.
 *
 * Presencia en la superficie (ver MPX_S_SUPERF en mp_ext.h): la bomba, el depósito, la depuradora y la estación de
 * metro llevan en el mapa del motor una casilla propia (MPX_T_AGUA, MPX_T_METRO) que el motor trata como cualquier
 * edificio. En cada ciclo (fase 11, antes de calcular las redes) se mira que siga ahí: si la excavadora, el fuego, una
 * inundación o un desastre la han cambiado, el edificio de abajo se pierde y se avisa. Sin calle al lado no funcionan
 * (como las zonas sin acceso). Los edificios de ficheros anteriores (sin la marca) siguen como estaban hasta que su
 * casilla está libre y con calle: entonces se adoptan.
 *
 * Nada de esto usa el generador del motor (los escombros salen del propio, `mp_ext_azar`).
 */

#include "mp_ext.h"
#include "mp_idioma.h"
#include "mp_tool.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IDX(x, y) ((x) * MP_WORLD_H + (y))
#define N_CASILLAS (MP_WORLD_W * MP_WORLD_H)

/* Medio año de la ciudad (city_time avanza 4 por mes): lo mínimo entre dos avisos de estado iguales. */
#define AVISO_PAUSA 24

static int es_carretera(const MpSim *sim, int x, int y)
{
    int t;
    if (!mp_test_bounds(x, y)) return 0;
    t = sim->map[x][y] & MP_LOMASK;
    /* cualquier carretera: calle, avenida y autovía (D665), puentes, cruces con el tendido y pasos a nivel con el tren */
    return (t >= MP_ROADBASE && t <= MP_LASTROAD) || t == MP_HRAILROAD || t == MP_VRAILROAD;
}

int mp_ext_acceso(const MpSim *sim, int x, int y)
{
    return es_carretera(sim, x, y) || es_carretera(sim, x, y - 1) || es_carretera(sim, x + 1, y) ||
           es_carretera(sim, x, y + 1) || es_carretera(sim, x - 1, y);
}

int mp_ext_edificio_funciona(const MpSim *sim, int i)
{
    const MpExt *e = mp_ext(sim);
    if (e == NULL || !(e->sub[i] & MPX_S_EDIF)) return 0;
    if (!(e->sub[i] & MPX_S_SUPERF)) return 1;           /* de un fichero anterior: como antes */
    return mp_ext_acceso(sim, i / MP_WORLD_H, i % MP_WORLD_H);
}

int mpx_casilla_libre(const MpSim *sim, int x, int y, int *coste)
{
    MapValue v;
    int t;
    if (!mp_test_bounds(x, y)) return MP_TOOLRESULT_FAILED;
    v = sim->map[x][y];
    t = v & MP_LOMASK;
    if (t >= MP_WATER_LOW && t <= MP_WATER_HIGH) return MP_TOOLRESULT_FAILED;
    if (v == MP_DIRT || t == MP_DIRT) return (v & MP_ZONEBIT) ? MP_TOOLRESULT_NEED_BULLDOZE : MP_TOOLRESULT_OK;
    /* lo mismo que la nivelación automática del motor (árboles, escombros, restos de explosiones) */
    if (sim->auto_bulldoze && !(v & MP_ZONEBIT) && mp_tally((MpSim *)sim, t)) {
        if (coste) *coste += 1;
        return MP_TOOLRESULT_OK;
    }
    return MP_TOOLRESULT_NEED_BULLDOZE;
}

/* ------------------------------------------------------------------ */
/* Avisos                                                               */
/* ------------------------------------------------------------------ */

void mpx_avisar(MpSim *sim, int codigo, int x, int y, int dato, int estado)
{
    MpExt *e = mp_ext(sim);
    MpxAviso *a;
    if (e == NULL || codigo <= 0 || codigo >= MPX_AV_N) return;
    if (estado) {
        /* aviso de estado: como mucho uno cada medio año (y ninguno en pausa repetido) */
        if (e->aviso_cuando[codigo] != 0 && sim->city_time - e->aviso_cuando[codigo] < AVISO_PAUSA) return;
        e->aviso_cuando[codigo] = sim->city_time ? sim->city_time : 1;
    }
    if (e->n_avisos >= MPX_MAX_AVISOS) {               /* llena: se pierde el más antiguo */
        memmove(&e->avisos[0], &e->avisos[1], sizeof(e->avisos[0]) * (MPX_MAX_AVISOS - 1));
        e->n_avisos = MPX_MAX_AVISOS - 1;
    }
    a = &e->avisos[e->n_avisos++];
    a->codigo = (int16_t)codigo;
    a->x = (int16_t)x;
    a->y = (int16_t)y;
    a->dato = (int16_t)dato;
}

int mp_ext_aviso(MpSim *sim, MpxAviso *a)
{
    MpExt *e = mp_ext(sim);
    if (e == NULL || e->n_avisos <= 0) return 0;
    *a = e->avisos[0];
    e->n_avisos--;
    memmove(&e->avisos[0], &e->avisos[1], sizeof(e->avisos[0]) * (size_t)e->n_avisos);
    return 1;
}

/* ------------------------------------------------------------------ */
/* Vigilancia de la superficie (fase 11, desde el núcleo)               */
/* ------------------------------------------------------------------ */

static int perdido_por_fuego(int t)
{
    return (t >= MP_FIREBASE && t <= MP_LASTFIRE) || (t >= MP_FLOOD && t <= MP_LASTFLOOD) ||
           (t >= MP_RUBBLE && t <= MP_LASTRUBBLE) || t == MP_RADTILE || (t >= MP_TINYEXP && t <= MP_LASTTINYEXP);
}

void mpx_vigilar_superficie(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int i, sin_calle = -1, sin_calle_ed = 0;

    for (i = 0; i < N_CASILLAS; i++) {
        uint8_t *s = &e->sub[i];
        int ed = (*s & MPX_S_EDIF) >> MPX_S_EDIF_SH, x, y, t, propia;
        if (ed == MPX_E_NADA) {
            *s &= (uint8_t)~MPX_S_SUPERF;
            continue;
        }
        x = i / MP_WORLD_H;
        y = i % MP_WORLD_H;
        t = sim->map[x][y] & MP_LOMASK;
        propia = ed == MPX_E_ESTACION ? (t == MPX_T_METRO || (es_carretera(sim, x, y) && t >= MP_ROADS)) : t == MPX_T_AGUA;
        if (*s & MPX_S_SUPERF) {
            if (!propia) {
                /* la casilla de arriba ya no es la suya: se pierde lo de abajo (las tuberías y túneles quedan) */
                mpx_avisar(sim, perdido_por_fuego(t) ? MPX_AV_QUEMADO : MPX_AV_DERRIBADO, x, y, ed, 0);
                *s &= (uint8_t)~(MPX_S_EDIF | MPX_S_SUPERF);
                continue;
            }
            if (!mp_ext_acceso(sim, x, y) && sin_calle < 0) {
                sin_calle = i;
                sin_calle_ed = ed;
            }
        } else if (mp_ext_acceso(sim, x, y)) {
            /* de un fichero anterior: se adopta si su casilla está libre (o es una calle, la estación) */
            if (sim->map[x][y] == MP_DIRT) {
                mp_map_set_tile(sim, x, y, (MapValue)((ed == MPX_E_ESTACION ? MPX_T_METRO : MPX_T_AGUA) | MPX_T_BITS));
                *s |= MPX_S_SUPERF;
            } else if (ed == MPX_E_ESTACION && propia) {
                *s |= MPX_S_SUPERF;
            }
        }
    }
    if (sin_calle >= 0) mpx_avisar(sim, MPX_AV_SIN_CALLE, sin_calle / MP_WORLD_H, sin_calle % MP_WORLD_H, sin_calle_ed, 1);
}

/* ------------------------------------------------------------------ */
/* Consejos                                                             */
/* ------------------------------------------------------------------ */

static int centro_rci(MapValue v)
{
    int t = v & MP_LOMASK;
    if (!(v & MP_ZONEBIT)) return 0;
    return (t >= MP_RESBASE && t < MP_HOSPITAL) || (t >= MP_COMBASE && t < MP_PORTBASE);
}

static int hay_tubo_cerca(const MpExt *e, int x, int y)
{
    int dx, dy;
    for (dx = -2; dx <= 2; dx++)
        for (dy = -2; dy <= 2; dy++)
            if (mp_test_bounds(x + dx, y + dy) && e->agua[IDX(x + dx, y + dy)] != 0 && e->agua[IDX(x + dx, y + dy)] != 2)
                return 1;
    return 0;
}

/* La zona sin agua con más zonas sin agua alrededor (radio 6): ahí es donde más se nota una tubería. */
static int peor_zona_sin_agua(const MpSim *sim, int *bx, int *by, int *cuantas)
{
    const MpExt *e = mp_ext(sim);
    int x, y, mejor = 0;
    for (x = 0; x < MP_WORLD_W; x++)
        for (y = 0; y < MP_WORLD_H; y++) {
            int dx, dy, n = 0;
            if (!centro_rci(sim->map[x][y]) || e->zona_agua[IDX(x, y)]) continue;
            for (dx = -6; dx <= 6; dx++)
                for (dy = -6; dy <= 6; dy++)
                    if ((dx || dy) && mp_test_bounds(x + dx, y + dy) && centro_rci(sim->map[x + dx][y + dy]) &&
                        !e->zona_agua[IDX(x + dx, y + dy)]) n++;
            if (n + 1 > mejor) {
                mejor = n + 1;
                *bx = x;
                *by = y;
            }
        }
    *cuantas = mejor;
    return mejor > 0;
}

/* La zona sin transporte público con más tráfico alrededor. */
static int peor_zona_sin_transporte(const MpSim *sim, int *bx, int *by)
{
    const MpExt *e = mp_ext(sim);
    int x, y, mejor = 0;
    for (x = 0; x < MP_WORLD_W; x++)
        for (y = 0; y < MP_WORLD_H; y++) {
            int t;
            if (!centro_rci(sim->map[x][y]) || e->cob[IDX(x, y)] >= 0) continue;
            t = mp_map_world_get(&sim->traffic_density_map, x, y);
            if (t > mejor) {
                mejor = t;
                *bx = x;
                *by = y;
            }
        }
    return mejor >= 100;           /* solo si hay atasco de verdad */
}

const char *mp_ext_consejo(MpSim *sim, int i, int *cx, int *cy)
{
    static char texto[160];
    MpExt *e = mp_ext(sim);
    int k = 0, x = 0, y = 0, n, j;

    if (e == NULL) return NULL;
    /* 1. edificios del subsuelo que no funcionan */
    for (j = 0; j < N_CASILLAS; j++) {
        int ed = (e->sub[j] & MPX_S_EDIF) >> MPX_S_EDIF_SH;
        static const char *const nombre[MPX_E_N] = { "", N_("La bomba"), N_("El depósito"), N_("La depuradora"), N_("La estación") };
        if (ed == MPX_E_NADA || mp_ext_edificio_funciona(sim, j)) continue;
        if (k++ == i) {
            *cx = j / MP_WORLD_H;
            *cy = j % MP_WORLD_H;
            snprintf(texto, sizeof(texto), TR("%s de (%d, %d) no tiene calle al lado y no funciona"), TR(nombre[ed]), *cx, *cy);
            return texto;
        }
        break;                                           /* uno basta: los demás salen en la vista */
    }
    if (e->modulos & MPX_AGUA) {
        /* 2. bombas sin corriente */
        for (j = 0; j < N_CASILLAS; j++) {
            if (((e->sub[j] & MPX_S_EDIF) >> MPX_S_EDIF_SH) != MPX_E_BOMBA || !mp_ext_edificio_funciona(sim, j)) continue;
            if (!mpx_corriente_cerca(sim, j / MP_WORLD_H, j % MP_WORLD_H)) {
                if (k++ == i) {
                    *cx = j / MP_WORLD_H;
                    *cy = j % MP_WORLD_H;
                    snprintf(texto, sizeof(texto), TR("La bomba de (%d, %d) no da agua: le falta corriente cerca"), *cx, *cy);
                    return texto;
                }
                break;
            }
        }
        /* 3. falta producción o faltan tuberías */
        if (e->zonas_sin_agua > 0 && peor_zona_sin_agua(sim, &x, &y, &n)) {
            if (k++ == i) {
                *cx = x;
                *cy = y;
                if (hay_tubo_cerca(e, x, y) && e->agua_demanda >= e->agua_produccion) {
                    snprintf(texto, sizeof(texto), TR("Las bombas no dan para todos (%d de %d): otra bomba, mejor junto al agua"),
                             e->agua_produccion, e->agua_demanda + 4 * e->zonas_sin_agua);
                } else if (hay_tubo_cerca(e, x, y)) {
                    snprintf(texto, sizeof(texto), TR("Tramo cortado: la tubería de (%d, %d) no llega a ninguna bomba"), x, y);
                } else {
                    if (n == 1) snprintf(texto, sizeof(texto), TR("Una zona sin agua en (%d, %d): lleva allí una tubería"), x, y);
                    else snprintf(texto, sizeof(texto), TR("%d zonas sin agua cerca de (%d, %d): lleva allí una tubería"), n, x, y);
                }
                return texto;
            }
        }
    }
    if (e->modulos & MPX_TRANSPORTE) {
        /* 4. estaciones de metro solas */
        for (j = 0; j < e->n_paradas[MPX_METRO]; j++) {
            const MpxParada *p = &e->paradas[MPX_METRO][j];
            int otra = 0, m;
            for (m = 0; m < e->n_paradas[MPX_METRO]; m++) otra |= m != j && e->paradas[MPX_METRO][m].comp == p->comp;
            if (otra) continue;
            if (k++ == i) {
                *cx = p->x;
                *cy = p->y;
                snprintf(texto, sizeof(texto), TR("La estación de (%d, %d) está sola: únela con un túnel a otra"), p->x, p->y);
                return texto;
            }
            break;
        }
        /* 5. paradas que no están en ninguna línea */
        for (n = 0, j = 0; j < MPX_NMODOS; j++) {
            int m;
            for (m = 0; m < e->n_paradas[j]; m++) {
                if (e->paradas[j][m].linea >= 0) continue;
                if (n++ == 0) { x = e->paradas[j][m].x; y = e->paradas[j][m].y; }
            }
        }
        if (n > 0 && k++ == i) {
            *cx = x;
            *cy = y;
            snprintf(texto, sizeof(texto), TR("%d paradas sin línea que funcione: créala en la ventana de Transporte"), n);
            return texto;
        }
        /* 6. donde más falta: la zona con más atasco sin transporte */
        if (peor_zona_sin_transporte(sim, &x, &y) && k++ == i) {
            *cx = x;
            *cy = y;
            snprintf(texto, sizeof(texto), TR("Atascos sin transporte público en (%d, %d): una parada o una estación ahí"), x, y);
            return texto;
        }
        /* 7. viajes que no encuentran su destino en la línea */
        if (e->sin_destino_mes > 50 && k++ == i) {
            *cx = *cy = -1;
            snprintf(texto, sizeof(texto), "%s", TR("Las líneas no llegan a donde va la gente: alárgalas hasta comercios e industrias"));
            return texto;
        }
    }
    if (e->modulos & (MPX_EDUCACION | MPX_APARCAMIENTOS)) {      /* D674 */
        return mpx_consejo_educacion(sim, i, &k, cx, cy, texto, (int)sizeof(texto));
    }
    return NULL;
}
