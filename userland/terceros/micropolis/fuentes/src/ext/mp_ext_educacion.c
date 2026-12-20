/* SPDX-License-Identifier: GPL-3.0-only */
/* mp_ext_educacion.c
 *
 * Micropolis para SaguiOS (D674) -- dos módulos de ampliación con edificios de varias casillas en la superficie:
 *
 *   EDUCACIÓN (MPX_EDUCACION)
 *     Colegio (3x2), instituto (3x2), universidad (4x3), biblioteca (2x2) y pistas deportivas (2x2). Cada uno funciona
 *     si tiene calle al lado (cualquier carretera, también un paso a nivel) y corriente (como la bomba de agua: la red
 *     llega a sus casillas, que son conductoras, o a 2 casillas o menos de ellas). Los que funcionan cubren un radio:
 *       - en las zonas residenciales del radio, más crecimiento (término en el zscore) y más valor del suelo;
 *       - la «educación media» de la ciudad (0..100) mide qué parte de los residentes tiene plaza en cada nivel
 *         (colegio 35 %, instituto 30 %, universidad 20 %, biblioteca 15 %), con la capacidad de cada edificio como tope;
 *       - con educación media alta (de 40 en adelante) llega industria limpia: más demanda industrial (gancho en
 *         setValves) y menos contaminación alrededor de las zonas industriales (tras el barrido de contaminación);
 *       - las pistas deportivas suman atractivo al turismo (mp_ext_turismo.c, `mp_ext_pistas`).
 *     Cada edificio tiene su mantenimiento anual (con el resto de los módulos, en `mp_ext_mantenimiento`).
 *
 *   APARCAMIENTOS (MPX_APARCAMIENTOS)
 *     Aparcamiento de 3x2 con calle al lado (no necesita corriente). Los viajes que salen de una zona comercial o
 *     industrial a 8 casillas o menos de uno suman a las calles la mitad de tráfico: la gente no da vueltas
 *     buscando sitio (`mpx_aparcamiento_viaje` y `mpx_aparcamiento_trafico`, desde los ganchos del tráfico).
 *
 * Las casillas de estos edificios son del motor, como las de la central solar (D669): MPX_T_EDIF con los bits de
 * nivelable, inflamable y conductor. El motor no construye encima, la excavadora y el fuego las alcanzan y la corriente
 * pasa. Si falta alguna, el edificio se pierde entero (tierra si se derribó, escombros si fue el fuego) y se avisa.
 * En el mapa, (x, y) es la esquina noroeste; la herramienta se aplica con el clic en el centro (como las zonas).
 *
 * Secciones del fichero: «EDUC» v1 (los edificios de la educación) y «APAR» v1 (los aparcamientos), las dos con u16
 * número y, por cada edificio, x e y en 16 bits, tipo y un byte a 0. Una ciudad de antes no las tiene (y se carga
 * igual); una versión anterior del juego las salta.
 *
 * Nada de esto usa el generador del motor (los escombros salen del propio, `mp_ext_azar`).
 */

#include "mp_ext.h"
#include "mp_idioma.h"
#include "mp_budget.h"
#include "mp_tool.h"
#include "mp_zone.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define IDX(x, y) ((x) * MP_WORLD_H + (y))

/* ------------------------------------------------------------------ */
/* Tabla de edificios                                                   */
/* ------------------------------------------------------------------ */

typedef struct EdifDef {
    int w, h;               /* huella en casillas */
    int coste;              /* construir (más lo que haya que nivelar) */
    int mantenimiento;      /* al año */
    int radio;              /* casillas que cubre desde su centro (distancia de Chebyshev) */
    int capacidad;          /* residentes a los que da plaza (0: no cuenta en la educación media) */
    int peso;               /* % de la educación media */
    int zona;               /* zscore que suma a las zonas residenciales del radio */
    int suelo;              /* valor del suelo que suma junto al edificio (baja con la distancia) */
    int corriente;          /* necesita corriente */
    uint32_t modulo;
    const char *nombre;
} EdifDef;

static const EdifDef k_edif[MPX_ED_N] = {
    { 3, 2,  700,  50, 12, 12000, 35, 150, 12, 1, MPX_EDUCACION, N_("Colegio") },
    { 3, 2, 1200,  80, 16, 25000, 30, 120, 14, 1, MPX_EDUCACION, N_("Instituto") },
    { 4, 3, 4000, 200, 24, 80000, 20, 100, 20, 1, MPX_EDUCACION, N_("Universidad") },
    { 2, 2,  500,  30, 12, 20000, 15,  60,  8, 1, MPX_EDUCACION, N_("Biblioteca") },
    { 2, 2,  300,  20,  8,     0,  0,  60, 10, 1, MPX_EDUCACION, N_("Pistas deportivas") },
    { 3, 2,  250,  15,  8,     0,  0,   0,  0, 0, MPX_APARCAMIENTOS, N_("Aparcamiento") },
};

/* Los viajes de las zonas comerciales e industriales junto a un aparcamiento suman este % del tráfico. */
#define APARCA_PCT 50

void mp_ext_edif_medida(int tipo, int *w, int *h)
{
    if (tipo < 0 || tipo >= MPX_ED_N) { *w = *h = 1; return; }
    *w = k_edif[tipo].w;
    *h = k_edif[tipo].h;
}

int mp_ext_edif_tipo(int tool)
{
    switch (tool) {
        case MPX_H_COLEGIO: return MPX_ED_COLEGIO;
        case MPX_H_INSTITUTO: return MPX_ED_INSTITUTO;
        case MPX_H_UNIVERSIDAD: return MPX_ED_UNIVERSIDAD;
        case MPX_H_BIBLIOTECA: return MPX_ED_BIBLIOTECA;
        case MPX_H_PISTAS: return MPX_ED_PISTAS;
        case MPX_H_APARCAMIENTO: return MPX_ED_APARCAMIENTO;
        default: return -1;
    }
}

const char *mp_ext_nombre_edif(int tipo)
{
    return tipo >= 0 && tipo < MPX_ED_N ? TR(k_edif[tipo].nombre) : "";
}

int mp_ext_edif_coste(int tipo)
{
    return tipo >= 0 && tipo < MPX_ED_N ? k_edif[tipo].coste : 0;
}

int mp_ext_edif_radio(int tipo)
{
    return tipo >= 0 && tipo < MPX_ED_N ? k_edif[tipo].radio : 0;
}

static int activo_tipo(const MpExt *e, int tipo)
{
    return (e->modulos & k_edif[tipo].modulo) != 0;
}

/* ------------------------------------------------------------------ */
/* Colocar, buscar, vigilar                                             */
/* ------------------------------------------------------------------ */

int mp_ext_edif_de(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    int i;
    if (e == NULL || !(e->modulos & (MPX_EDUCACION | MPX_APARCAMIENTOS))) return -1;
    for (i = 0; i < e->n_edif; i++) {
        const MpxEdif *b = &e->edif[i];
        if (x >= b->x && y >= b->y && x < b->x + k_edif[b->tipo].w && y < b->y + k_edif[b->tipo].h) return i;
    }
    return -1;
}

/* ¿Tiene calle al lado alguna de sus casillas? (mp_ext_acceso mira la casilla y sus cuatro vecinas) */
static int con_calle(const MpSim *sim, int x0, int y0, int w, int h)
{
    int x, y;
    for (x = x0; x < x0 + w; x++)
        for (y = y0; y < y0 + h; y++)
            if (mp_ext_acceso(sim, x, y)) return 1;
    return 0;
}

/* ¿Hay corriente en sus casillas o a 2 o menos de ellas? (como la bomba de agua, D669: la red llega por sus casillas,
 * que son conductoras, o por las de al lado) */
static int con_corriente(const MpSim *sim, const MpxEdif *b)
{
    int x, y;
    for (x = b->x - 2; x < b->x + k_edif[b->tipo].w + 2; x++)
        for (y = b->y - 2; y < b->y + k_edif[b->tipo].h + 2; y++)
            if (mp_test_bounds(x, y) && mp_map_world_get(&sim->power_grid_map, x, y)) return 1;
    return 0;
}

/* Como mpx_casilla_libre (tierra, o árboles y escombros si la nivelación automática está puesta), pero sin quitar
 * cables: la nivelación automática del motor también se los lleva, y un colegio o un aparcamiento puestos encima de un
 * tendido dejaban sin corriente media ciudad sin que se notara. */
static int libre(const MpSim *sim, int x, int y, int *coste)
{
    int t;
    if (!mp_test_bounds(x, y)) return MP_TOOLRESULT_FAILED;
    t = sim->map[x][y] & MP_LOMASK;
    if (t >= MP_POWERBASE && t <= MP_LASTPOWER) return MP_TOOLRESULT_NEED_BULLDOZE;
    return mpx_casilla_libre(sim, x, y, coste);
}

int mp_ext_poner_edif(MpSim *sim, int tipo, int cx, int cy)
{
    MpExt *e = mp_ext(sim);
    int w, h, x0, y0, x, y, r, coste;
    MpxEdif *b;

    if (e == NULL || tipo < 0 || tipo >= MPX_ED_N || !activo_tipo(e, tipo)) return MP_TOOLRESULT_FAILED;
    if (e->n_edif >= MPX_MAX_EDIF) return MP_TOOLRESULT_FAILED;
    w = k_edif[tipo].w;
    h = k_edif[tipo].h;
    x0 = cx - (w - 1) / 2;          /* el clic, en el centro (como las zonas del motor y la silueta del cliente) */
    y0 = cy - (h - 1) / 2;
    if (x0 < 0 || y0 < 0 || x0 + w > MP_WORLD_W || y0 + h > MP_WORLD_H) return MP_TOOLRESULT_FAILED;
    coste = k_edif[tipo].coste;
    for (x = x0; x < x0 + w; x++)
        for (y = y0; y < y0 + h; y++)
            if ((r = libre(sim, x, y, &coste)) != MP_TOOLRESULT_OK) return r;
    if (!con_calle(sim, x0, y0, w, h)) return MP_TOOLRESULT_FAILED;          /* sin calle al lado no se pone */
    if (coste > sim->total_funds) return MP_TOOLRESULT_NO_MONEY;
    mp_spend(sim, coste);
    for (x = x0; x < x0 + w; x++)
        for (y = y0; y < y0 + h; y++) mp_map_set_tile(sim, x, y, (MapValue)(MPX_T_EDIF | MPX_T_BITS));
    b = &e->edif[e->n_edif++];
    memset(b, 0, sizeof(*b));
    b->x = (int16_t)x0;
    b->y = (int16_t)y0;
    b->tipo = (uint8_t)tipo;
    return MP_TOOLRESULT_OK;
}

static int entero(const MpSim *sim, const MpxEdif *b)
{
    int x, y;
    for (x = b->x; x < b->x + k_edif[b->tipo].w; x++)
        for (y = b->y; y < b->y + k_edif[b->tipo].h; y++)
            if (!mp_test_bounds(x, y) || (sim->map[x][y] & MP_LOMASK) != MPX_T_EDIF) return 0;
    return 1;
}

/* Quita los edificios a los que les falta alguna casilla (los restos: tierra si se derribó, escombros si no). */
static void repasar(MpSim *sim, MpExt *e)
{
    int i = 0;
    while (i < e->n_edif) {
        MpxEdif *b = &e->edif[i];
        int x, y, w = k_edif[b->tipo].w, h = k_edif[b->tipo].h, derribado = 0;
        if (entero(sim, b)) {
            i++;
            continue;
        }
        for (x = b->x; x < b->x + w; x++)
            for (y = b->y; y < b->y + h; y++)
                if (mp_test_bounds(x, y) && sim->map[x][y] == MP_DIRT) derribado = 1;
        for (x = b->x; x < b->x + w; x++)
            for (y = b->y; y < b->y + h; y++)
                if (mp_test_bounds(x, y) && (sim->map[x][y] & MP_LOMASK) == MPX_T_EDIF) {
                    mp_map_set_tile(sim, x, y, derribado ? (MapValue)MP_DIRT :
                                                (MapValue)((MP_RUBBLE + (mp_ext_azar(e) & 3)) | MP_BULLBIT));
                }
        mpx_avisar(sim, MPX_AV_EDIF_PERDIDO, b->x + (w - 1) / 2, b->y + (h - 1) / 2, b->tipo | (derribado << 8), 0);
        e->edif[i] = e->edif[e->n_edif - 1];
        e->n_edif--;
    }
}

/* ------------------------------------------------------------------ */
/* Cobertura y educación media (fase 11)                                */
/* ------------------------------------------------------------------ */

static int centro_res(MapValue v)
{
    int t = v & MP_LOMASK;
    return (v & MP_ZONEBIT) && t >= MP_RESBASE && t < MP_HOSPITALBASE;
}

static int centro_ind(MapValue v)
{
    int t = v & MP_LOMASK;
    return (v & MP_ZONEBIT) && t >= MP_INDBASE && t < MP_PORTBASE;
}

/* Residentes de una zona residencial (centro en x, y), en las unidades del motor (población = res_pop * 20). */
static int32_t pob_res(const MpSim *sim, int x, int y)
{
    int t = sim->map[x][y] & MP_LOMASK;
    if (t == MP_FREEZ) {
        MpPosition p;
        p.pos_x = x;
        p.pos_y = y;
        return mp_do_free_pop(sim, &p);
    }
    return t >= MP_RZB ? mp_get_res_zone_pop((MapTile)t) : 0;
}

static void calcular(MpSim *sim, MpExt *e)
{
    int i, x, y, k;
    int32_t cubiertos[4] = { 0, 0, 0, 0 }, capacidad[4] = { 0, 0, 0, 0 }, total = 0, indice = 0;

    memset(e->edu, 0, sizeof(e->edu[0]) * (size_t)(MP_WORLD_W * MP_WORLD_H));
    e->edu_funcionan = 0;
    e->edu_pistas = 0;
    e->n_aparca = 0;
    for (i = 0; i < e->n_edif; i++) {
        MpxEdif *b = &e->edif[i];
        const EdifDef *d = &k_edif[b->tipo];
        int cx = b->x + d->w / 2, cy = b->y + d->h / 2, x0, x1, y0, y1;
        b->estado = 0;
        if (con_calle(sim, b->x, b->y, d->w, d->h)) b->estado |= MPX_EDIF_CALLE;
        if (!d->corriente || con_corriente(sim, b)) b->estado |= MPX_EDIF_LUZ;
        if (b->estado != (MPX_EDIF_CALLE | MPX_EDIF_LUZ) || !activo_tipo(e, b->tipo)) continue;
        b->estado |= MPX_EDIF_FUNCIONA;
        if (b->tipo == MPX_ED_APARCAMIENTO) e->n_aparca++;
        else e->edu_funcionan++;
        if (b->tipo == MPX_ED_PISTAS) e->edu_pistas++;
        if (b->tipo < 4) capacidad[b->tipo] += d->capacidad / 20;      /* a unidades de res_pop */
        x0 = cx - d->radio; x1 = cx + d->radio;
        y0 = cy - d->radio; y1 = cy + d->radio;
        if (x0 < 0) x0 = 0;
        if (y0 < 0) y0 = 0;
        if (x1 >= MP_WORLD_W) x1 = MP_WORLD_W - 1;
        if (y1 >= MP_WORLD_H) y1 = MP_WORLD_H - 1;
        for (x = x0; x <= x1; x++)
            for (y = y0; y <= y1; y++) e->edu[IDX(x, y)] |= (uint8_t)(1u << b->tipo);
    }
    /* qué residentes tienen cada nivel cerca (con la capacidad de los edificios como tope) */
    for (x = 0; x < MP_WORLD_W; x++)
        for (y = 0; y < MP_WORLD_H; y++) {
            int32_t p;
            uint8_t m;
            if (!centro_res(sim->map[x][y])) continue;
            p = pob_res(sim, x, y);
            total += p;
            m = e->edu[IDX(x, y)];
            for (k = 0; k < 4; k++)
                if (m & (1u << k)) cubiertos[k] += p;
        }
    for (k = 0; k < 4; k++) {
        int32_t s = cubiertos[k] < capacidad[k] ? cubiertos[k] : capacidad[k];
        e->edu_cob[k] = (int16_t)(total > 0 ? s * 100 / total : 0);
        indice += e->edu_cob[k] * k_edif[k].peso;
    }
    e->edu_residentes = total * 20;
    e->edu_indice = (int16_t)(e->modulos & MPX_EDUCACION ? indice / 100 : 0);
    /* industria limpia: de 40 en adelante */
    if (e->edu_indice > 40) {
        e->edu_mas_industria = (int16_t)((e->edu_indice - 40) * 4 / 3);
        e->edu_menos_humo = (int16_t)((e->edu_indice - 40) / 2);
    } else {
        e->edu_mas_industria = 0;
        e->edu_menos_humo = 0;
    }
}

int mp_ext_demanda_industria(const MpSim *sim)
{
    const MpExt *e = mp_ext(sim);
    return (e != NULL && (e->modulos & MPX_EDUCACION)) ? e->edu_mas_industria : 0;
}

int mp_ext_pistas(const MpSim *sim)
{
    const MpExt *e = mp_ext(sim);
    return (e != NULL && (e->modulos & MPX_EDUCACION)) ? e->edu_pistas : 0;
}

/* Gancho de las zonas (desde mp_ext_ajuste_zona): las residenciales con educación y pistas cerca crecen más. */
int16_t mpx_educacion_zona(MpSim *sim, const MpPosition *pos, int16_t zscore, int tipo)
{
    MpExt *e = mp_ext(sim);
    int32_t z = zscore;
    uint8_t m;
    int k;
    if (tipo != MP_ZT_RESIDENTIAL || z <= -500) return zscore;     /* sin corriente, como cualquier zona */
    m = e->edu[IDX(pos->pos_x, pos->pos_y)];
    for (k = 0; k < MPX_ED_APARCAMIENTO; k++)
        if (m & (1u << k)) z += k_edif[k].zona;
    if (z > 32000) z = 32000;
    return (int16_t)z;
}

/* ------------------------------------------------------------------ */
/* Tras el barrido del suelo: valor del suelo y humo de la industria    */
/* ------------------------------------------------------------------ */

static void suelo(MpSim *sim, MpExt *e)
{
    int i, dx, dy, x, y, b = sim->land_value_map.block, cambia = 0;
    int32_t tot = 0, num = 0;
    for (i = 0; i < e->n_edif; i++) {
        const MpxEdif *b = &e->edif[i];
        const EdifDef *d = &k_edif[b->tipo];
        int cx = b->x + d->w / 2, cy = b->y + d->h / 2, r = d->radio;
        if (!(b->estado & MPX_EDIF_FUNCIONA) || d->suelo == 0) continue;
        for (dx = -r; dx <= r; dx += 2)
            for (dy = -r; dy <= r; dy += 2) {
                int dist = abs(dx) > abs(dy) ? abs(dx) : abs(dy), v;
                x = cx + dx;
                y = cy + dy;
                if (!mp_test_bounds(x, y)) continue;
                v = mp_map_world_get(&sim->land_value_map, x, y);
                if (v <= 0) continue;                    /* sin urbanizar */
                v += d->suelo * (r + 2 - dist) / (r + 2);
                mp_map_world_set(&sim->land_value_map, x, y, (int16_t)(v > 250 ? 250 : v));
                cambia = 1;
            }
    }
    /* la media de la ciudad (impuestos, evaluación) con lo sumado: como la del motor, sobre los bloques con valor */
    if (!cambia || b <= 0) return;
    for (x = 0; x < MP_WORLD_W; x += b)
        for (y = 0; y < MP_WORLD_H; y += b) {
            int v = mp_map_world_get(&sim->land_value_map, x, y);
            if (v > 0) {
                tot += v;
                num++;
            }
        }
    if (num > 0) sim->land_value_average = (int16_t)(tot / num);
}

/* Menos humo alrededor de las zonas industriales (cada bloque de contaminación una vez) y la media rehecha. */
static void humo(MpSim *sim, MpExt *e)
{
    static uint8_t marca[MP_WORLD_MAX_TILES / 4 + 256];
    int x, y, dx, dy, b = sim->pollution_density_map.block, bw, bh;
    int32_t ptot = 0, pnum = 0, antes = 0, despues = 0;

    if (e->edu_menos_humo <= 0 || b <= 0) {
        e->edu_humo_quitado = 0;
        return;
    }
    bw = (MP_WORLD_W + b - 1) / b;
    bh = (MP_WORLD_H + b - 1) / b;
    if ((size_t)(bw * bh) > sizeof(marca)) return;
    memset(marca, 0, (size_t)(bw * bh));
    for (x = 0; x < MP_WORLD_W; x++)
        for (y = 0; y < MP_WORLD_H; y++) {
            if (!centro_ind(sim->map[x][y])) continue;
            for (dx = -4; dx <= 4; dx += b)
                for (dy = -4; dy <= 4; dy += b)
                    if (mp_test_bounds(x + dx, y + dy)) marca[((x + dx) / b) * bh + (y + dy) / b] = 1;
        }
    for (x = 0; x < MP_WORLD_W; x += b)
        for (y = 0; y < MP_WORLD_H; y += b) {
            int p = mp_map_world_get(&sim->pollution_density_map, x, y);
            if (marca[(x / b) * bh + y / b] && p > 0) {
                int n = p - p * e->edu_menos_humo / 100;
                antes += p;
                despues += n;
                p = n;
                mp_map_world_set(&sim->pollution_density_map, x, y, (int16_t)p);
            }
            if (p) {
                pnum++;
                ptot += p;
            }
        }
    sim->pollution_average = (int16_t)(pnum ? ptot / pnum : 0);
    e->edu_humo_quitado = (int16_t)(antes > 0 ? (antes - despues) * 100 / antes : 0);
}

/* Avisos de estado (solo en el ciclo del motor, cuando la red eléctrica ya está calculada). */
static void avisar(MpSim *sim, MpExt *e)
{
    int i;
    for (i = 0; i < e->n_edif; i++) {
        const MpxEdif *b = &e->edif[i];
        int cx = b->x + (k_edif[b->tipo].w - 1) / 2, cy = b->y + (k_edif[b->tipo].h - 1) / 2;
        if (!(b->estado & MPX_EDIF_CALLE)) {
            mpx_avisar(sim, MPX_AV_EDIF_SIN_CALLE, cx, cy, b->tipo, 1);
            break;
        }
        if (!(b->estado & MPX_EDIF_LUZ)) {
            mpx_avisar(sim, MPX_AV_EDIF_SIN_LUZ, cx, cy, b->tipo, 1);
            break;
        }
    }
    /* una ciudad ya hecha (más de 2.000 residentes) con poca educación; D674 (mantenedor): solo si ya hay algún
     * edificio de educación (los aparcamientos no cuentan), para no insistir en las ciudades que no la usan */
    int con_educacion = 0;
    for (i = 0; i < e->n_edif && !con_educacion; i++) con_educacion = e->edif[i].tipo != MPX_ED_APARCAMIENTO;
    if ((e->modulos & MPX_EDUCACION) && con_educacion && e->edu_residentes > 2000 && e->edu_indice < 25) {
        int x, y, falta;
        /* D674b: qué conviene construir, por orden (colegio, instituto, biblioteca, universidad), con los mismos umbrales
         * que los consejos de la ventana: dato = índice | (tipo + 1) << 8, o solo el índice si todo está cubierto */
        if (e->edu_cob[MPX_ED_COLEGIO] < 70) falta = MPX_ED_COLEGIO;
        else if (e->edu_residentes > 6000 && e->edu_cob[MPX_ED_INSTITUTO] < 50) falta = MPX_ED_INSTITUTO;
        else if (e->edu_residentes > 4000 && e->edu_cob[MPX_ED_BIBLIOTECA] < 40) falta = MPX_ED_BIBLIOTECA;
        else if (e->edu_residentes > 20000 && e->edu_cob[MPX_ED_UNIVERSIDAD] < 30) falta = MPX_ED_UNIVERSIDAD;
        else falta = -1;
        if (mpx_falta_colegio(sim, &x, &y) && falta == MPX_ED_COLEGIO) mpx_avisar(sim, MPX_AV_EDU_BAJA, x, y, e->edu_indice | (falta + 1) << 8, 1);
        else mpx_avisar(sim, MPX_AV_EDU_BAJA, -1, -1, e->edu_indice | (falta + 1) << 8, 1);
    }
}

/* La zona residencial sin colegio con más residentes sin colegio alrededor (radio 8). */
int mpx_falta_colegio(const MpSim *sim, int *bx, int *by)
{
    const MpExt *e = mp_ext(sim);
    int x, y, dx, dy;
    int32_t mejor = 0;
    if (e == NULL) return 0;
    for (x = 0; x < MP_WORLD_W; x++)
        for (y = 0; y < MP_WORLD_H; y++) {
            int32_t n = 0;
            if (!centro_res(sim->map[x][y]) || (e->edu[IDX(x, y)] & (1u << MPX_ED_COLEGIO))) continue;
            for (dx = -8; dx <= 8; dx++)
                for (dy = -8; dy <= 8; dy++)
                    if (mp_test_bounds(x + dx, y + dy) && centro_res(sim->map[x + dx][y + dy]) &&
                        !(e->edu[IDX(x + dx, y + dy)] & (1u << MPX_ED_COLEGIO))) n += pob_res(sim, x + dx, y + dy);
            if (n > mejor) {
                mejor = n;
                *bx = x;
                *by = y;
            }
        }
    return mejor > 0;
}

/* La zona comercial o industrial con más tráfico alrededor y sin aparcamiento cerca. */
static int falta_aparcamiento(const MpSim *sim, int *bx, int *by)
{
    const MpExt *e = mp_ext(sim);
    int x, y, mejor = 0;
    for (x = 0; x < MP_WORLD_W; x++)
        for (y = 0; y < MP_WORLD_H; y++) {
            MapValue v = sim->map[x][y];
            int t = v & MP_LOMASK, tr;
            if (!(v & MP_ZONEBIT) || !((t >= MP_COMBASE && t <= MP_COMLAST) || (t >= MP_INDBASE && t < MP_PORTBASE))) continue;
            if (e->edu[IDX(x, y)] & (1u << MPX_ED_APARCAMIENTO)) continue;
            tr = mp_map_world_get(&sim->traffic_density_map, x, y);
            if (tr > mejor) {
                mejor = tr;
                *bx = x;
                *by = y;
            }
        }
    return mejor >= 120;
}

const char *mpx_consejo_educacion(MpSim *sim, int i, int *k, int *cx, int *cy, char *texto, int n)
{
    MpExt *e = mp_ext(sim);
    int j, x = 0, y = 0;

    /* edificios que no funcionan: el primero basta */
    for (j = 0; j < e->n_edif; j++) {
        const MpxEdif *b = &e->edif[j];
        if (!activo_tipo(e, b->tipo) || (b->estado & MPX_EDIF_FUNCIONA)) continue;
        if ((*k)++ == i) {
            *cx = b->x + (k_edif[b->tipo].w - 1) / 2;
            *cy = b->y + (k_edif[b->tipo].h - 1) / 2;
            if (!(b->estado & MPX_EDIF_CALLE))
                snprintf(texto, (size_t)n, TR("%s de (%d, %d) no tiene calle al lado y no funciona"),
                         mp_ext_nombre_edif(b->tipo), *cx, *cy);
            else
                snprintf(texto, (size_t)n, TR("%s de (%d, %d) no tiene corriente: llévale un cable"),
                         mp_ext_nombre_edif(b->tipo), *cx, *cy);
            return texto;
        }
        break;
    }
    if ((e->modulos & MPX_EDUCACION) && e->edu_residentes > 2000) {
        /* barrios sin colegio */
        if (e->edu_cob[MPX_ED_COLEGIO] < 70 && mpx_falta_colegio(sim, &x, &y) && (*k)++ == i) {
            *cx = x;
            *cy = y;
            snprintf(texto, (size_t)n, TR("Barrio sin colegio cerca de (%d, %d): ponle uno al lado"), x, y);
            return texto;
        }
        /* niveles que faltan, por orden */
        if (e->edu_residentes > 6000 && e->edu_cob[MPX_ED_INSTITUTO] < 50 && (*k)++ == i) {
            *cx = *cy = -1;
            snprintf(texto, (size_t)n, TR("Solo %d %% de los vecinos tiene instituto cerca: construye uno"),
                     e->edu_cob[MPX_ED_INSTITUTO]);
            return texto;
        }
        if (e->edu_residentes > 20000 && e->edu_cob[MPX_ED_UNIVERSIDAD] < 30 && (*k)++ == i) {
            *cx = *cy = -1;
            snprintf(texto, (size_t)n, "%s", TR("Una universidad subiría la educación y atraería industria limpia"));
            return texto;
        }
        if (e->edu_residentes > 4000 && e->edu_cob[MPX_ED_BIBLIOTECA] < 40 && (*k)++ == i) {
            *cx = *cy = -1;
            snprintf(texto, (size_t)n, "%s", TR("Faltan bibliotecas: suben la educación media y son baratas"));
            return texto;
        }
    }
    if ((e->modulos & MPX_APARCAMIENTOS) && falta_aparcamiento(sim, &x, &y) && (*k)++ == i) {
        *cx = x;
        *cy = y;
        snprintf(texto, (size_t)n, TR("Atascos junto a comercios o industrias en (%d, %d): un aparcamiento ahí"), x, y);
        return texto;
    }
    return NULL;
}

/* ------------------------------------------------------------------ */
/* Aparcamientos: menos tráfico de los comercios e industrias cercanos  */
/* ------------------------------------------------------------------ */

void mpx_aparcamiento_viaje(MpSim *sim, const MpPosition *zona)
{
    MpExt *e = mp_ext(sim);
    MapValue v;
    int t;
    e->aparca_pct = 100;
    if (!(e->modulos & MPX_APARCAMIENTOS) || e->n_aparca == 0 || !mp_test_bounds(zona->pos_x, zona->pos_y)) return;
    v = sim->map[zona->pos_x][zona->pos_y];
    t = v & MP_LOMASK;
    if (!((t >= MP_COMBASE && t <= MP_COMLAST) || (t >= MP_INDBASE && t < MP_PORTBASE))) return;
    if (e->edu[IDX(zona->pos_x, zona->pos_y)] & (1u << MPX_ED_APARCAMIENTO)) {
        e->aparca_pct = APARCA_PCT;
        e->aparca_viajes++;
    }
}

int mpx_aparcamiento_trafico(const MpSim *sim, int inc)
{
    const MpExt *e = mp_ext(sim);
    if (e->aparca_pct <= 0 || e->aparca_pct >= 100) return inc;
    inc = inc * e->aparca_pct / 100;
    return inc < 5 ? 5 : inc;
}

/* ------------------------------------------------------------------ */
/* Mantenimiento                                                        */
/* ------------------------------------------------------------------ */

int mp_ext_edif_mantenimiento(const MpSim *sim)
{
    const MpExt *e = mp_ext(sim);
    int i, total = 0;
    if (e == NULL) return 0;
    for (i = 0; i < e->n_edif; i++) total += k_edif[e->edif[i].tipo].mantenimiento;
    return total;
}

/* ------------------------------------------------------------------ */
/* Registro                                                             */
/* ------------------------------------------------------------------ */

static void edu_fase(MpSim *sim, int fase)
{
    MpExt *e = mp_ext(sim);
    if (fase == 0) {
        int mes = (int)((sim->city_time / 4) & 0x7fff);
        if (mes != e->edu_mes_ant) {
            e->aparca_mes = e->aparca_viajes;
            e->aparca_viajes = 0;
            e->edu_mes_ant = (int16_t)mes;
        }
    } else if (fase == 11) {
        repasar(sim, e);
        calcular(sim, e);
    }
}

static void edu_suelo(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    calcular(sim, e);               /* la red eléctrica, ya al día */
    suelo(sim, e);
    humo(sim, e);
    avisar(sim, e);
}

/* Las dos secciones son iguales; cada módulo guarda los suyos. */
static int guardar_tipos(MpSim *sim, MpxEscritor *w, const char *et, uint32_t modulo)
{
    MpExt *e = mp_ext(sim);
    uint8_t b[2 + MPX_MAX_EDIF * 6];
    int i, n = 0;
    for (i = 0; i < e->n_edif; i++) {
        const MpxEdif *d = &e->edif[i];
        uint8_t *p = b + 2 + n * 6;
        if (k_edif[d->tipo].modulo != modulo) continue;
        p[0] = (uint8_t)d->x;
        p[1] = (uint8_t)(d->x >> 8);
        p[2] = (uint8_t)d->y;
        p[3] = (uint8_t)(d->y >> 8);
        p[4] = d->tipo;
        p[5] = 0;
        n++;
    }
    b[0] = (uint8_t)n;
    b[1] = (uint8_t)(n >> 8);
    return mpx_seccion(w, et, 1, b, (uint32_t)(2 + n * 6));
}

static int cargar_tipos(MpSim *sim, const uint8_t *d, uint32_t len, uint32_t modulo)
{
    MpExt *e = mp_ext(sim);
    int i, n;
    if (len < 2) return 1;
    n = d[0] | (d[1] << 8);
    for (i = 0; i < n && (uint32_t)(2 + i * 6 + 6) <= len && e->n_edif < MPX_MAX_EDIF; i++) {
        const uint8_t *p = d + 2 + i * 6;
        int x = (int16_t)(p[0] | (p[1] << 8)), y = (int16_t)(p[2] | (p[3] << 8)), t = p[4];
        MpxEdif *b;
        if (t >= MPX_ED_N || k_edif[t].modulo != modulo) continue;
        if (x < 0 || y < 0 || x + k_edif[t].w > MP_WORLD_W || y + k_edif[t].h > MP_WORLD_H) continue;
        b = &e->edif[e->n_edif++];
        memset(b, 0, sizeof(*b));
        b->x = (int16_t)x;
        b->y = (int16_t)y;
        b->tipo = (uint8_t)t;
    }
    return 1;
}

static int edu_guardar(MpSim *sim, MpxEscritor *w) { return guardar_tipos(sim, w, "EDUC", MPX_EDUCACION); }
static int apar_guardar(MpSim *sim, MpxEscritor *w) { return guardar_tipos(sim, w, "APAR", MPX_APARCAMIENTOS); }

static int edu_cargar(MpSim *sim, const char *et, uint16_t ver, const uint8_t *d, uint32_t len)
{
    if (memcmp(et, "EDUC", 4) != 0) return 0;
    if (ver == 1) cargar_tipos(sim, d, len, MPX_EDUCACION);
    return 1;
}

static int apar_cargar(MpSim *sim, const char *et, uint16_t ver, const uint8_t *d, uint32_t len)
{
    if (memcmp(et, "APAR", 4) != 0) return 0;
    if (ver == 1) cargar_tipos(sim, d, len, MPX_APARCAMIENTOS);
    return 1;
}

/* Si solo uno de los dos módulos está activo, su fase hace el trabajo de los dos (son la misma lista). */
static void apar_fase(MpSim *sim, int fase)
{
    if (!(mp_ext(sim)->modulos & MPX_EDUCACION)) edu_fase(sim, fase);
}

static void apar_suelo(MpSim *sim)
{
    if (!(mp_ext(sim)->modulos & MPX_EDUCACION)) edu_suelo(sim);
}

/* Capa del minimapa: los edificios en blanco y, en las zonas residenciales, cuántos niveles tienen cerca. */
static int capa_educacion(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    MapValue v = sim->map[x][y];
    int t = v & MP_LOMASK, k, n = 0;
    uint8_t m;
    if (t == MPX_T_EDIF) {
        int i = mp_ext_edif_de(sim, x, y);
        return i >= 0 && e->edif[i].tipo != MPX_ED_APARCAMIENTO ? 255 : -1;
    }
    if (!(t >= MP_RESBASE && t < MP_HOSPITALBASE)) return -1;
    m = e->edu[IDX(x, y)];
    for (k = 0; k < 4; k++) n += (m >> k) & 1;
    return n * 60;
}

static int capa_aparcamientos(const MpSim *sim, int x, int y)
{
    const MpExt *e = mp_ext(sim);
    MapValue v = sim->map[x][y];
    int t = v & MP_LOMASK;
    if (t == MPX_T_EDIF) {
        int i = mp_ext_edif_de(sim, x, y);
        return i >= 0 && e->edif[i].tipo == MPX_ED_APARCAMIENTO ? 255 : -1;
    }
    if (!((t >= MP_COMBASE && t <= MP_COMLAST) || (t >= MP_INDBASE && t <= MP_LASTIND))) return -1;
    return (e->edu[IDX(x, y)] & (1u << MPX_ED_APARCAMIENTO)) ? 170 : 20;
}

static const MpxCapa k_capas_edu[] = {
    { N_("Educación"), N_("sin escuelas"), N_("todos los niveles"), 0xe2553du, 0xf2c14eu, 0x58b8ffu, capa_educacion },
    { NULL, NULL, NULL, 0, 0, 0, NULL }
};

static const MpxCapa k_capas_apar[] = {
    { N_("Aparcamientos"), N_("sin aparcamiento"), N_("con aparcamiento"), 0xe2553du, 0xf2c14eu, 0x3fd08cu, capa_aparcamientos },
    { NULL, NULL, NULL, 0, 0, 0, NULL }
};

const MpxModulo mpx_mod_educacion = {
    MPX_EDUCACION, "educacion", N_("Educación"),
    N_("Colegios, institutos, universidad, bibliotecas y pistas: más población e industria limpia"),
    NULL, edu_fase, edu_suelo, edu_guardar, edu_cargar, k_capas_edu
};

const MpxModulo mpx_mod_aparcamientos = {
    MPX_APARCAMIENTOS, "aparcamientos", N_("Aparcamientos"),
    N_("Aparcamientos junto a comercios e industrias: menos tráfico a su alrededor"),
    NULL, apar_fase, apar_suelo, apar_guardar, apar_cargar, k_capas_apar
};
