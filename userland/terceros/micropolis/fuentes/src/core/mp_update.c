/* mp_update.c
 *
 * Micropolis C -- actualizacion de los "cabeceras" de la interfaz.
 *
 * Port de MicropolisCore/src/MicropolisEngine/src/update.cpp: la parte que
 * necesita el modulo de presupuesto, es decir `doUpdateHeads()` y sus
 * ayudantes.
 *
 * PARIDAD
 * -------
 * El original notifica a la interfaz con `callback("update", ...)`. En el
 * port esas notificaciones se reducen a banderas de estado del simulador
 * (`must_update_funds`, `must_update_options`), de modo que el cliente lee
 * el estado cuando le conviene. Ninguna de esas notificaciones consumia
 * PRNG ni modificaba el estado observable, de modo que la paridad se
 * mantiene.
 *
 * TIPOS
 * -----
 *   `short` -> int16_t
 *   `int`   -> int32_t
 *   `bool`  -> int
 *   `Quad`  -> int32_t
 */

#include "mp_update.h"

/* ------------------------------------------------------------------ */
/* Constantes locales                                                  */
/* ------------------------------------------------------------------ */

/**
 * Anio en el que la ciudad entra en megalinium (`updateDate`).
 */
#define MP_MEGALINIUM_YEAR 1000000

/**
 * Unidades de tiempo por ano (`updateDate`).
 */
#define MP_TIME_UNITS_PER_YEAR 48

/**
 * Desplazamiento para pasar de unidades de tiempo a meses
 * (`updateDate`): 48 unidades por ano y 4 por mes, asi que el mes es
 * `tiempo >> 2`.
 */
#define MP_TIME_SHIFT_TO_MONTH 2

/**
 * Limite de las valvulas de demanda (`drawValve`).
 */
#define MP_VALVE_LIMIT 1500.0f

/* ------------------------------------------------------------------ */
/* Fondos                                                               */
/* ------------------------------------------------------------------ */

/**
 * Marca los fondos como desactualizados (port de
 * `Micropolis::updateFunds`).
 */
void mp_update_funds(MpSim *sim)
{
    sim->must_update_funds = 1;
}

/**
 * Actualiza los fondos si estaban marcados (port de
 * `Micropolis::reallyUpdateFunds`).
 */
void mp_really_update_funds(MpSim *sim)
{
    if (!sim->must_update_funds) {
        return;
    }

    sim->must_update_funds = 0;

    if (sim->total_funds != sim->total_funds_last) {
        sim->total_funds_last = sim->total_funds;
        /* Upstream: `callback("update", "s", "funds")`. */
    }
}

/* ------------------------------------------------------------------ */
/* Reloj                                                                */
/* ------------------------------------------------------------------ */

/**
 * Actualiza la fecha de la ciudad (port de `Micropolis::updateDate`).
 */
void mp_update_date(MpSim *sim)
{
    sim->city_time_last = sim->city_time >> MP_TIME_SHIFT_TO_MONTH;

    sim->city_year = ((int32_t)sim->city_time / MP_TIME_UNITS_PER_YEAR) +
                     (int32_t)sim->starting_year;
    sim->city_month = ((int32_t)sim->city_time % MP_TIME_UNITS_PER_YEAR) >>
                      MP_TIME_SHIFT_TO_MONTH;

    if (sim->city_year >= MP_MEGALINIUM_YEAR) {
        mp_set_year(sim, sim->starting_year);
        sim->city_year = sim->starting_year;
        /* Upstream: `sendMessage(MESSAGE_NOT_ENOUGH_POWER, ...)`, que solo
         * notifica a la interfaz (no consume PRNG ni cambia el estado). */
    }

    if ((sim->city_year_last != sim->city_year) ||
        (sim->city_month_last != sim->city_month)) {

        sim->city_year_last = sim->city_year;
        sim->city_month_last = sim->city_month;
        /* Upstream: `callback("update", "s", "date")`. */
    }
}

/**
 * Actualiza el reloj de la ciudad (port de `Micropolis::doTimeStuff`).
 */
void mp_do_time_stuff(MpSim *sim)
{
    mp_update_date(sim);
}

/**
 * Fija el ano actual de la ciudad (port de `Micropolis::setYear`).
 *
 * `cityTime` es `Quad` (int32_t aqui) y `cityTime / 48` es division
 * entera.
 */
void mp_set_year(MpSim *sim, int32_t year)
{
    /* Hay que impedir que el ano baje de cero, porque rompe la aritmetica
     * del modulo sin suelo. */
    if (year < sim->starting_year) {
        year = sim->starting_year;
    }

    year = (year - sim->starting_year) - (sim->city_time / MP_TIME_UNITS_PER_YEAR);
    sim->city_time += year * MP_TIME_UNITS_PER_YEAR;

    mp_do_time_stuff(sim);
}

/* ------------------------------------------------------------------ */
/* Valvulas de demanda                                                 */
/* ------------------------------------------------------------------ */

/**
 * Dibuja las valvulas de demanda (port de `Micropolis::drawValve`).
 *
 * Upstream: `float r, c, i;` y las comparaciones `r != resLast` convierte
 * el `Quad` a `float`. Por eso aqui tambien se comparan en `float`.
 */
void mp_draw_valve(MpSim *sim)
{
    float r;
    float c;
    float i;

    r = (float)sim->res_valve;

    if (r < -MP_VALVE_LIMIT) {
        r = -MP_VALVE_LIMIT;
    }

    if (r > MP_VALVE_LIMIT) {
        r = MP_VALVE_LIMIT;
    }

    c = (float)sim->com_valve;

    if (c < -MP_VALVE_LIMIT) {
        c = -MP_VALVE_LIMIT;
    }

    if (c > MP_VALVE_LIMIT) {
        c = MP_VALVE_LIMIT;
    }

    i = (float)sim->ind_valve;

    if (i < -MP_VALVE_LIMIT) {
        i = -MP_VALVE_LIMIT;
    }

    if (i > MP_VALVE_LIMIT) {
        i = MP_VALVE_LIMIT;
    }

    if ((r != (float)sim->res_last) ||
        (c != (float)sim->com_last) ||
        (i != (float)sim->ind_last)) {

        sim->res_last = (int32_t)r;
        sim->com_last = (int32_t)c;
        sim->ind_last = (int32_t)i;

        /* Upstream: `setDemand(r, c, i)`, que solo notifica a la interfaz
         * (`callback("update", "s", "demand")`). */
    }
}

/**
 * Dibuja las valvulas si estaban marcadas (port de
 * `Micropolis::showValves`).
 */
void mp_show_valves(MpSim *sim)
{
    if (sim->valve_flag) {
        mp_draw_valve(sim);
        sim->valve_flag = 0;
    }
}

/* ------------------------------------------------------------------ */
/* Opciones                                                             */
/* ------------------------------------------------------------------ */

/**
 * Actualiza las opciones mostradas al usuario (port de
 * `Micropolis::updateOptions`).
 */
void mp_update_options(MpSim *sim)
{
    if (sim->must_update_options) {
        sim->must_update_options = 0;
        /* Upstream: `callback("update", "s", "options")`. */
    }
}

/* ------------------------------------------------------------------ */
/* Cabeceras                                                            */
/* ------------------------------------------------------------------ */

/**
 * Actualiza todo lo que la interfaz necesita saber (port de
 * `Micropolis::doUpdateHeads`).
 */
void mp_do_update_heads(MpSim *sim)
{
    mp_show_valves(sim);
    mp_do_time_stuff(sim);
    mp_really_update_funds(sim);
    mp_update_options(sim);
}
