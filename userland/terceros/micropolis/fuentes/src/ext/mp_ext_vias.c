/* SPDX-License-Identifier: GPL-3.0-only */
/* mp_ext_vias.c
 *
 * Micropolis para SaguiOS (D664) -- módulos de carreteras (tipos de vía) y de control de tráfico.
 *
 * Tipos de vía (sobre las carreteras del motor; el tile sigue siendo el de la calle):
 *
 *   tipo      construir  mantener/año  cada coche suma  velocidad                 contaminación
 *   calle       $10          0              50          normal                    la del motor
 *   avenida    +$25          1              30          1 paso gratis de cada 4    igual
 *   autovía    +$60          3              20          1 paso gratis de cada 2    + tráfico / 6
 *
 *   Las zonas no salen directamente a una autovía (findPerimeterRoad la salta): hacen falta calles o avenidas de
 *   acceso. «Paso gratis» quiere decir que tryDrive no lo cuenta en su límite de 30: los viajes llegan más lejos.
 *
 * Control de tráfico (en los cruces: carreteras con tres o cuatro vecinas):
 *
 *   cruce sin control  +15 por coche (atasco)      semáforo  -10 ($50, 4/año, -5 de contaminación)
 *                                                  rotonda   -20 ($150, 2/año, -15 de contaminación; no en puentes)
 *
 * Con cualquiera de los módulos de tráfico, la densidad de tráfico alrededor de una zona por encima de 120 le resta
 * atractivo (mp_ext_ajuste_zona, en mp_ext.c).
 */

#include "mp_ext.h"
#include "mp_idioma.h"

#define IDX(x, y) ((x) * MP_WORLD_H + (y))

int mp_ext_sin_acceso(const MpSim *sim, int x, int y)
{
    /* a una autovía no se sale desde las zonas */
    return mp_ext_tipo_via(sim, x, y) == MPX_AUTOVIA;
}

int mp_ext_paso(MpSim *sim, const MpPosition *pos)
{
    MpExt *e = mp_ext(sim);
    int tipo = mp_ext_tipo_via(sim, pos->pos_x, pos->pos_y);

    e->credito_paso += tipo == MPX_AUTOVIA ? 2 : (tipo == MPX_AVENIDA ? 1 : 0);
    if (e->credito_paso >= 4) {
        e->credito_paso -= 4;
        return 1;
    }
    return 0;
}

/* D665: elección de salida en la autovía (tryGo, con varias salidas posibles). dirs[] trae las direcciones válidas
 * (las demás, MP_DIR2_INVALID); dir_last es por donde se llegó. Devuelve MP_DIR2_INVALID para dejar el dado del motor. */
int32_t mp_ext_direccion(MpSim *sim, const MpPosition *pos, int32_t dir_last, const int32_t dirs[4])
{
    MpExt *e = mp_ext(sim);
    int32_t recto = MP_DIR2_INVALID, salidas[4];
    int i, ns = 0;

    if (dir_last == MP_DIR2_INVALID || mp_ext_tipo_via(sim, pos->pos_x, pos->pos_y) != MPX_AUTOVIA) {
        return MP_DIR2_INVALID;
    }
    for (i = 0; i < 4; i++) {
        MpPosition p = *pos;
        if (dirs[i] == MP_DIR2_INVALID) continue;
        mp_position_move(&p, dirs[i]);
        if (dirs[i] == ((dir_last - 1 + 4) & 7) + 1) {          /* el contrario de por donde se llegó */
            recto = dirs[i];
        } else if (mp_ext_tipo_via(sim, p.pos_x, p.pos_y) != MPX_AUTOVIA) {
            salidas[ns++] = dirs[i];                    /* a una calle o avenida */
        }
    }
    if (ns > 0 && (recto == MP_DIR2_INVALID || (mp_ext_azar(e) & 1))) {
        return salidas[mp_ext_azar(e) % (uint32_t)ns];
    }
    return recto;       /* recto por el carril; al final de la franja (sin recto ni salidas), el dado */
}

int mp_ext_incremento_trafico(MpSim *sim, const MpPosition *pos)
{
    MpExt *e = mp_ext(sim);
    int inc = 50, x = pos->pos_x, y = pos->pos_y;

    if (e->modulos & MPX_CARRETERAS) {
        int tipo = mp_ext_tipo_via(sim, x, y);
        inc = tipo == MPX_AUTOVIA ? 20 : (tipo == MPX_AVENIDA ? 30 : 50);   /* más carriles, menos densidad */
    }
    if (e->modulos & MPX_CONTROL) {
        /* el cruce más cercano (la pila de tryDrive guarda una casilla de cada dos) */
        int dx, dy, cruce = 0, ctl = 0;
        for (dx = -1; dx <= 1 && !cruce; dx++) {
            for (dy = -1; dy <= 1 && !cruce; dy++) {
                if ((dx == 0 || dy == 0) && mp_ext_es_carretera(sim, x + dx, y + dy) &&
                    mp_ext_vecinas(sim, x + dx, y + dy, NULL) >= 3) {
                    cruce = 1;
                    ctl = e->via[IDX(x + dx, y + dy)] & MPX_V_CONTROL;
                }
            }
        }
        if (cruce) {
            inc += ctl == MPX_V_ROTONDA ? -20 : (ctl == MPX_V_SEMAFORO ? -10 : 15);   /* D665: sin control, +15 (era +25) */
        }
    }
    if (e->modulos & MPX_APARCAMIENTOS) inc = mpx_aparcamiento_trafico(sim, inc);   /* D674 */
    return inc < 5 ? 5 : inc;
}

/* Suma d a la contaminación del bloque de (x, y), entre 0 y 255. */
static void contaminar(MpSim *sim, int x, int y, int d)
{
    int p = mp_map_world_get(&sim->pollution_density_map, x, y) + d;
    mp_map_world_set(&sim->pollution_density_map, x, y, (int16_t)(p < 0 ? 0 : (p > 255 ? 255 : p)));
}

static void carreteras_suelo(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int x, y;
    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            if ((e->via[IDX(x, y)] & MPX_V_TIPO) == MPX_AUTOVIA) {
                contaminar(sim, x, y, mp_map_world_get(&sim->traffic_density_map, x, y) / 6);
            }
        }
    }
}

static void control_suelo(MpSim *sim)
{
    MpExt *e = mp_ext(sim);
    int x, y;
    for (x = 0; x < MP_WORLD_W; x++) {
        for (y = 0; y < MP_WORLD_H; y++) {
            uint8_t v = e->via[IDX(x, y)];
            if (v & MPX_V_ROTONDA) contaminar(sim, x, y, -15);
            else if (v & MPX_V_SEMAFORO) contaminar(sim, x, y, -5);
        }
    }
}

/* Capa del minimapa: las vías por tipo. */
static int capa_vias(const MpSim *sim, int x, int y)
{
    if (!mp_ext_es_carretera(sim, x, y)) return -1;
    return mp_ext_tipo_via(sim, x, y) * 120 + 15;
}

static const MpxCapa k_capas_vias[] = {
    { N_("Vías"), N_("calle"), N_("autovía"), 0x6d7a88u, 0x4f97e6u, 0xf2c14eu, capa_vias },
    { NULL, NULL, NULL, 0, 0, 0, NULL }
};

const MpxModulo mpx_mod_carreteras = {
    MPX_CARRETERAS, "carreteras", N_("Tipos de vía"),
    N_("Avenidas y autovías: más capacidad y velocidad, otro coste y contaminación"),
    NULL, NULL, carreteras_suelo, NULL, NULL, k_capas_vias
};

const MpxModulo mpx_mod_control = {
    MPX_CONTROL, "control", N_("Control de tráfico"),
    N_("Semáforos y rotondas en los cruces: menos atascos y contaminación"),
    NULL, NULL, control_suelo, NULL, NULL, NULL
};
