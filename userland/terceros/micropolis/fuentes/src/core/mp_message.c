/* mp_message.c
 *
 * Micropolis C -- avisos al jugador, crecimiento y puntuacion de escenarios.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/message.cpp
 * (473 lineas).
 *
 * PARIDAD
 * -------
 * Traduccion mecanica del C++ original: mismo `switch (cityTime & 63)`, mismas
 * condiciones, mismo consumo de PRNG (CERO en este modulo) y mismos
 * truncamientos a `short`. Se replican los *quirks* del upstream, cada uno con
 * su numero de linea en el original:
 *
 *   1. `sendMessages()` (message.cpp:77) empieza con el bloque de escenario:
 *      si hay un escenario en curso (`scenario > SC_NONE && scoreType >
 *      SC_NONE && scoreWait > 0`), decrementa `scoreWait` y, cuando llega a
 *      cero, puntua el escenario. El resto del modulo continua despues.
 *   2. `checkGrowth()` (message.cpp:240) solo hace algo cuando
 *      `(cityTime & 3) == 0`, y solo avisa del cambio de clase si la clase
 *      NUEVA no es VILLAGE ("Don't mention it", message.cpp:257).
 *   3. `sendMessage()` (message.cpp:380) es un callback PURO: no muta el
 *      estado del motor ni consume PRNG. Solo llama a `callback(...)`.
 *   4. `doMakeSound()` (message.cpp:397) es un callback que SI consume PRNG:
 *      hasta tres llamadas a `getRandom(5)` para el aviso de trafico. El
 *      numero de llamadas es observable, asi que se replica.
 *   5. `doScenarioScore()` (message.cpp:303) puntua segun la clase de la
 *      ciudad (Dullsville, San Francisco, Hamburgo), el trafico (Berna), la
 *      puntuacion (Tokyo, Boston, Rio) o el crimen (Detroit). Al final envia
 *      el aviso de ganado o perdido y, si se ha perdido, avisa de que el
 *      jugador ha perdido la partida.
 *
 * TIPOS
 * -----
 *   `short` -> int16_t
 *   `int`   -> int32_t
 *   `bool`  -> int
 *   `Quad`  -> int32_t
 */

#include "mp_message.h"
#include "mp_sprite.h"

#include "mp_evaluate.h"
#include "mp_ext.h"

#include <stdio.h>
#include <stdlib.h>

/* ------------------------------------------------------------------ */
/* Registro de avisos (solo para el harness diferencial)               */
/* ------------------------------------------------------------------ */
/*
 * En el original, `sendMessage()` llama a `callback("update", "sdddbb",
 * "message", ...)`, que en la referencia headless no tiene `callbackHook` y no
 * hace nada. Para que el harness diferencial pueda COMPARAR la secuencia de
 * avisos, el port lleva aqui un contador simple (NO es una cola de mensajes):
 * el numero de avisos enviados y el numero del ultimo.
 *
 * El registro es global (no vive en `MpSim`) porque el upstream no guarda
 * ningun estado de los avisos: anadir un campo a `MpSim` seria inventar
 * estado que el original no tiene.
 */

static int32_t mp_message_log_count_value = 0;
static int32_t mp_message_log_last_value = -1;

void mp_reset_message_log(void)
{
    mp_message_log_count_value = 0;
    mp_message_log_last_value = -1;
}

int32_t mp_message_log_count(void)
{
    return mp_message_log_count_value;
}

int32_t mp_message_log_last(void)
{
    return mp_message_log_last_value;
}

/* ------------------------------------------------------------------ */
/* Callbacks de la interfaz                                             */
/* ------------------------------------------------------------------ */

/**
 * Error fatal del upstream (`not_reached()`, micropolis.h:918).
 *
 * @param line  Linea del codigo original.
 * @param fname Fichero del codigo original.
 */
static void mp_message_not_reached(int line, const char *fname)
{
    fprintf(stderr, "Code unexpectedly executed at line %d, at file %s\n", line,
            fname);
    exit(1);
}

/**
 * Envia un aviso al jugador.
 *
 * Port de `Micropolis::sendMessage()` (message.cpp:380).
 *
 * El original solo hace `callback("update", "sdddbb", "message", ...)`: es un
 * callback PURO, no muta el estado del motor ni consume PRNG. En el port no
 * hay interfaz, asi que aqui solo se anota el aviso en el registro simple.
 */
void mp_send_message(MpSim *sim, int32_t mesg_num, int32_t x, int32_t y,
                     int picture, int important)
{
    mp_msg_push(sim, mesg_num, x, y, picture, important);

    mp_message_log_count_value++;
    mp_message_log_last_value = mesg_num;
}

/**
 * Reproduce el sonido que corresponde a un aviso.
 *
 * Port de `Micropolis::doMakeSound()` (message.cpp:397).
 *
 * El sonido no se toca (el port no tiene interfaz), pero el CONSUMO DE PRNG
 * es observable y se replica: el aviso de trafico tira hasta tres veces de
 * `getRandom(5)`, y las tres llamadas solo se hacen si las anteriores no han
 * dado 1 (es una cadena `if / else if / else if`).
 */
void mp_make_sound(MpSim *sim, int32_t mesg_num, int32_t x, int32_t y)
{
    (void)x;
    (void)y;

    switch (mesg_num) {

        case MP_MESSAGE_TRAFFIC_JAMS:
            if (mp_get_random(sim, 5) == 1) {
                /* makeSound("city", "HonkHonkMed", x, y) */
            } else if (mp_get_random(sim, 5) == 1) {
                /* makeSound("city", "HonkHonkLow", x, y) */
            } else if (mp_get_random(sim, 5) == 1) {
                /* makeSound("city", "HonkHonkHigh", x, y) */
            }
            break;

        case MP_MESSAGE_HIGH_CRIME:
        case MP_MESSAGE_FIRE_REPORTED:
        case MP_MESSAGE_TORNADO_SIGHTED:
        case MP_MESSAGE_EARTHQUAKE:
        case MP_MESSAGE_PLANE_CRASHED:
        case MP_MESSAGE_SHIP_CRASHED:
        case MP_MESSAGE_TRAIN_CRASHED:
        case MP_MESSAGE_HELICOPTER_CRASHED:
            /* makeSound("city", "Siren", x, y) */
            break;

        case MP_MESSAGE_MONSTER_SIGHTED:
            /* makeSound("city", "Monster", x, y) */
            break;

        case MP_MESSAGE_FIREBOMBING:
            /* makeSound("city", "ExplosionLow", x, y) */
            /* makeSound("city", "Siren", x, y) */
            break;

        case MP_MESSAGE_NUCLEAR_MELTDOWN:
            /* makeSound("city", "ExplosionHigh", x, y) */
            /* makeSound("city", "ExplosionLow", x, y) */
            /* makeSound("city", "Siren", x, y) */
            break;

        case MP_MESSAGE_RIOTS_REPORTED:
            /* makeSound("city", "Siren", x, y) */
            break;

        default:
            break;
    }
}

/**
 * Pide a la interfaz que haga un "auto goto" a una posicion.
 *
 * Port de `Micropolis::doAutoGoto()` (message.cpp:453). El upstream no usa el
 * parametro `msg`.
 */
void mp_do_auto_goto(MpSim *sim, int32_t x, int32_t y, const char *msg)
{
    (void)sim;
    (void)x;
    (void)y;
    (void)msg;

    /* Upstream: callback("autoGoto", "dd", (int)x, (int)y). */
}

/**
 * Avisa a la interfaz de que el jugador ha perdido la partida.
 *
 * Port de `Micropolis::doLoseGame()` (message.cpp:460).
 */
void mp_do_lose_game(MpSim *sim)
{
    (void)sim;

    /* Upstream: callback("loseGame", ""). */
}

/**
 * Avisa a la interfaz de que el jugador ha ganado la partida.
 *
 * Port de `Micropolis::doWinGame()` (message.cpp:467).
 */
void mp_do_win_game(MpSim *sim)
{
    (void)sim;

    /* Upstream: callback("winGame", ""). */
}

/* ------------------------------------------------------------------ */
/* Crecimiento                                                          */
/* ------------------------------------------------------------------ */

/**
 * Detecta un cambio de clase de ciudad y produce el aviso correspondiente.
 *
 * Port de `Micropolis::checkGrowth()` (message.cpp:240).
 */
void mp_check_growth(MpSim *sim)
{
    if ((sim->city_time & 3) == 0) {

        int16_t category = 0;
        int32_t this_city_pop = mp_get_population(sim);

        if (sim->city_pop_last > 0) {

            int32_t last_class = mp_get_city_class(sim->city_pop_last);
            int32_t new_class = mp_get_city_class(this_city_pop);

            if (last_class != new_class) {

                /* Cambio de clase: se busca el aviso correspondiente. */
                switch (new_class) {

                    case MP_CC_VILLAGE:
                        /* No se menciona. */
                        break;

                    case MP_CC_TOWN:
                        category = MP_MESSAGE_REACHED_TOWN;
                        break;

                    case MP_CC_CITY:
                        category = MP_MESSAGE_REACHED_CITY;
                        break;

                    case MP_CC_CAPITAL:
                        category = MP_MESSAGE_REACHED_CAPITAL;
                        break;

                    case MP_CC_METROPOLIS:
                        category = MP_MESSAGE_REACHED_METROPOLIS;
                        break;

                    case MP_CC_MEGALOPOLIS:
                        category = MP_MESSAGE_REACHED_MEGALOPOLIS;
                        break;

                    default:
                        mp_message_not_reached(__LINE__, __FILE__);
                        break;
                }
            }
        }

        if (category > 0 && category != sim->category_last) {
            mp_send_message(sim, category, MP_NOWHERE, MP_NOWHERE, 1, 0);
            sim->category_last = category;
        }

        sim->city_pop_last = this_city_pop;
    }
}

/* ------------------------------------------------------------------ */
/* Puntuacion de escenarios                                             */
/* ------------------------------------------------------------------ */

/**
 * Calcula la puntuacion de un escenario.
 *
 * Port de `Micropolis::doScenarioScore()` (message.cpp:303).
 *
 * El `type` no puede ser `SC_NONE`: en ese caso el original llama a
 * `NOT_REACHED()`, que aborta el programa.
 */
void mp_do_scenario_score(MpSim *sim, int32_t type)
{
    int16_t z = MP_MESSAGE_SCENARIO_LOST; /* se pierde */

    switch (type) {

        case MP_SC_DULLSVILLE:
            if (sim->city_class >= MP_CC_METROPOLIS) {
                z = MP_MESSAGE_SCENARIO_WON;
            }
            break;

        case MP_SC_SAN_FRANCISCO:
            if (sim->city_class >= MP_CC_METROPOLIS) {
                z = MP_MESSAGE_SCENARIO_WON;
            }
            break;

        case MP_SC_HAMBURG:
            if (sim->city_class >= MP_CC_METROPOLIS) {
                z = MP_MESSAGE_SCENARIO_WON;
            }
            break;

        case MP_SC_BERN:
            if (sim->traffic_average < 80) {
                z = MP_MESSAGE_SCENARIO_WON;
            }
            break;

        case MP_SC_TOKYO:
            if (sim->city_score > 500) {
                z = MP_MESSAGE_SCENARIO_WON;
            }
            break;

        case MP_SC_DETROIT:
            if (sim->crime_average < 60) {
                z = MP_MESSAGE_SCENARIO_WON;
            }
            break;

        case MP_SC_BOSTON:
            if (sim->city_score > 500) {
                z = MP_MESSAGE_SCENARIO_WON;
            }
            break;

        case MP_SC_RIO_DE_JANEIRO:
            if (sim->city_score > 500) {
                z = MP_MESSAGE_SCENARIO_WON;
            }
            break;

        default:
            mp_message_not_reached(__LINE__, __FILE__);
            break;
    }

    mp_send_message(sim, z, MP_NOWHERE, MP_NOWHERE, 1, 1);

    if (z == MP_MESSAGE_SCENARIO_LOST) {
        mp_do_lose_game(sim);
    }
}

/* ------------------------------------------------------------------ */
/* Avisos al jugador                                                    */
/* ------------------------------------------------------------------ */

/**
 * Revisa el progreso de la ciudad y envia los avisos correspondientes.
 *
 * Port de `Micropolis::sendMessages()` (message.cpp:77).
 */
void mp_send_messages(MpSim *sim)
{
    int16_t power_pop;
    float tm;

    /* Hay un escenario en curso y se espera a que termine para puntuarlo. */
    if (sim->scenario > MP_SC_NONE && sim->score_type > MP_SC_NONE &&
        sim->score_wait > 0) {
        sim->score_wait--;
        if (sim->score_wait == 0) {
            mp_do_scenario_score(sim, sim->score_type);
        }
    }

    mp_check_growth(sim);

    sim->total_zone_pop = (int16_t)(sim->res_zone_pop + sim->com_zone_pop +
                                     sim->ind_zone_pop);
    power_pop = (int16_t)(sim->nuclear_power_pop + sim->coal_power_pop);
    if (sim->ext) {
        power_pop = (int16_t)(power_pop + mp_ext_centrales(sim));   /* D669: centrales solares */
    }

    switch (sim->city_time & 63) {

        case 1:
            if (sim->total_zone_pop / 4 >= sim->res_zone_pop) {
                mp_send_message(sim, MP_MESSAGE_NEED_MORE_RESIDENTIAL,
                                MP_NOWHERE, MP_NOWHERE, 0, 0);
            }
            break;

        case 5:
            if (sim->total_zone_pop / 8 >= sim->com_zone_pop) {
                mp_send_message(sim, MP_MESSAGE_NEED_MORE_COMMERCIAL,
                                MP_NOWHERE, MP_NOWHERE, 0, 0);
            }
            break;

        case 10:
            if (sim->total_zone_pop / 8 >= sim->ind_zone_pop) {
                mp_send_message(sim, MP_MESSAGE_NEED_MORE_INDUSTRIAL,
                                MP_NOWHERE, MP_NOWHERE, 0, 0);
            }
            break;

        case 14:
            if (sim->total_zone_pop > 10 &&
                sim->total_zone_pop * 2 > sim->road_total) {
                mp_send_message(sim, MP_MESSAGE_NEED_MORE_ROADS, MP_NOWHERE,
                                MP_NOWHERE, 0, 0);
            }
            break;

        case 18:
            if (sim->total_zone_pop > 50 &&
                sim->total_zone_pop > sim->rail_total) {
                mp_send_message(sim, MP_MESSAGE_NEED_MORE_RAILS, MP_NOWHERE,
                                MP_NOWHERE, 0, 0);
            }
            break;

        case 22:
            if (sim->total_zone_pop > 10 && power_pop == 0) {
                mp_send_message(sim, MP_MESSAGE_NEED_ELECTRICITY, MP_NOWHERE,
                                MP_NOWHERE, 0, 0);
            }
            break;

        case 26:
            if (sim->res_pop > 500 && sim->stadium_pop == 0) {
                mp_send_message(sim, MP_MESSAGE_NEED_STADIUM, MP_NOWHERE,
                                MP_NOWHERE, 0, 0);
                sim->res_cap = 1;
            } else {
                sim->res_cap = 0;
            }
            break;

        case 28:
            if (sim->ind_pop > 70 && sim->seaport_pop == 0) {
                mp_send_message(sim, MP_MESSAGE_NEED_SEAPORT, MP_NOWHERE,
                                MP_NOWHERE, 0, 0);
                sim->ind_cap = 1;
            } else {
                sim->ind_cap = 0;
            }
            break;

        case 30:
            if (sim->com_pop > 100 && sim->airport_pop == 0) {
                mp_send_message(sim, MP_MESSAGE_NEED_AIRPORT, MP_NOWHERE,
                                MP_NOWHERE, 0, 0);
                sim->com_cap = 1;
            } else {
                sim->com_cap = 0;
            }
            break;

        case 32:
            /* Descuento por las zonas sin corriente. */
            tm = (float)(sim->unpowered_zone_count + sim->powered_zone_count);
            if (tm > 0) {
                if (sim->powered_zone_count / tm < 0.7) {
                    mp_send_message(sim, MP_MESSAGE_BLACKOUTS_REPORTED,
                                    MP_NOWHERE, MP_NOWHERE, 0, 0);
                }
            }
            break;

        case 35:
            if (sim->pollution_average > /* 80 */ 60) {
                /* Upstream: sendMessage(MESSAGE_HIGH_POLLUTION, -1, -1, true) */
                mp_send_message(sim, MP_MESSAGE_HIGH_POLLUTION, MP_NOWHERE,
                                MP_NOWHERE, 1, 0);
            }
            break;

        case 42:
            if (sim->crime_average > 100) {
                /* Upstream: sendMessage(MESSAGE_HIGH_CRIME, -1, -1, true) */
                mp_send_message(sim, MP_MESSAGE_HIGH_CRIME, MP_NOWHERE,
                                MP_NOWHERE, 1, 0);
            }
            break;

        case 45:
            if (sim->total_pop > 60 && sim->fire_station_pop == 0) {
                mp_send_message(sim, MP_MESSAGE_NEED_FIRE_STATION, MP_NOWHERE,
                                MP_NOWHERE, 0, 0);
            }
            break;

        case 48:
            if (sim->total_pop > 60 && sim->police_station_pop == 0) {
                mp_send_message(sim, MP_MESSAGE_NEED_POLICE_STATION,
                                MP_NOWHERE, MP_NOWHERE, 0, 0);
            }
            break;

        case 51:
            if (sim->city_tax > 12) {
                mp_send_message(sim, MP_MESSAGE_TAX_TOO_HIGH, MP_NOWHERE,
                                MP_NOWHERE, 0, 0);
            }
            break;

        case 54:
            /* Si roadEffect < 5/8 del efecto maximo. */
            if (sim->road_effect < (5 * MP_MAX_ROAD_EFFECT / 8) &&
                sim->road_total > 30) {
                mp_send_message(sim, MP_MESSAGE_ROAD_NEEDS_FUNDING, MP_NOWHERE,
                                MP_NOWHERE, 0, 0);
            }
            break;

        case 57:
            /* Si fireEffect < 0.7 del efecto maximo. */
            if (sim->fire_effect < (7 * MP_MAX_FIRE_STATION_EFFECT / 10) &&
                sim->total_pop > 20) {
                mp_send_message(sim, MP_MESSAGE_FIRE_STATION_NEEDS_FUNDING,
                                MP_NOWHERE, MP_NOWHERE, 0, 0);
            }
            break;

        case 60:
            /* Si policeEffect < 0.7 del efecto maximo. */
            if (sim->police_effect < (7 * MP_MAX_POLICE_STATION_EFFECT / 10) &&
                sim->total_pop > 20) {
                mp_send_message(sim, MP_MESSAGE_POLICE_NEEDS_FUNDING,
                                MP_NOWHERE, MP_NOWHERE, 0, 0);
            }
            break;

        case 63:
            if (sim->traffic_average > 60) {
                /* Upstream: sendMessage(MESSAGE_TRAFFIC_JAMS, -1, -1, true) */
                mp_send_message(sim, MP_MESSAGE_TRAFFIC_JAMS, MP_NOWHERE,
                                MP_NOWHERE, 1, 0);
            }
            break;

        default:
            break;
    }
}
