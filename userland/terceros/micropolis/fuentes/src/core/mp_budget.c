/* mp_budget.c
 *
 * Micropolis C -- presupuesto de la ciudad.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/budget.cpp.
 *
 * PARIDAD
 * -------
 * Traduccion mecanica del C++ original. Se conservan deliberadamente las
 * rarezas del upstream:
 *
 *   - El `goto noMoney;` de la rama "no hay dinero" salta al principio del
 *     bloque final (`if (!autoBudget || fromMenu)`), de modo que el reparto
 *     se vuelve a evaluar con `autoBudget` ya desactivado.
 *   - En la rama de automatico, los `*Spend` se llenan con los FONDOS
 *     (`fireFund`, `policeFund`, `roadFund`), no con los valores.
 *   - La rama "todo funded" no resta lo gastado de `yumDuckets`.
 *
 * CALLBACKS DE LA INTERFAZ
 * ------------------------
 * En el original varias funciones son callbacks a la interfaz. En el port se
 * sustituyen por banderas de estado del simulador:
 *
 *   - `showBudgetWindowAndStartWaiting()` -> nada (el bloque final ya
 *     marca `must_draw_budget`).
 *   - `updateBudget()` -> `callback("update", "s", "budget")`: se marca
 *     `must_draw_budget`.
 *   - `setCityTax(short)` -> `callback("update", "s", "taxRate")`: solo
 *     guarda el impuesto.
 *   - `spend(int)` / `setFunds(int)` -> `totalFunds = ...` y
 *     `updateFunds()`: se marca `must_update_funds`.
 *   - `setAutoBudget(bool)` -> `autoBudget = ...` y
 *     `mustUpdateOptions = true`: se marca `must_update_options`.
 *   - `sendMessage(MESSAGE_NO_MONEY, ...)` -> solo `callback(...)`
 *     (verificado en message.cpp:380): no muta el estado ni consume PRNG, de
 *     modo que aqui no hace nada. NO se inventa un sistema de colas de
 *     mensajes.
 *
 * TIPOS
 * -----
 *   `short` -> int16_t
 *   `int`   -> int32_t
 *   `bool`  -> int
 *   `Quad`  -> int32_t
 */

#include "mp_budget.h"

#include "mp_update.h"

/* ------------------------------------------------------------------ */
/* Funciones auxiliares                                                */
/* ------------------------------------------------------------------ */

/**
 * Activa o desactiva el presupuesto automatico (port de
 * `Micropolis::setAutoBudget`).
 *
 * @param sim   Simulador.
 * @param value Valor nuevo (distinto de 0 = activado).
 */
static void mp_budget_set_auto_budget(MpSim *sim, int value)
{
    sim->auto_budget = value;
    sim->must_update_options = 1;
}

/* ------------------------------------------------------------------ */
/* Nivel de financiacion                                               */
/* ------------------------------------------------------------------ */

/**
 * Inicializa el nivel de financiacion (port de
 * `Micropolis::initFundingLevel`).
 */
void mp_init_funding_level(MpSim *sim)
{
    sim->fire_percent = 1.0f;
    sim->fire_value = 0;
    sim->police_percent = 1.0f;
    sim->police_value = 0;
    sim->road_percent = 1.0f;
    sim->road_value = 0;
    sim->must_draw_budget = 1;
}

/* ------------------------------------------------------------------ */
/* Reparto del presupuesto                                              */
/* ------------------------------------------------------------------ */

/**
 * El juego decide mostrar la ventana de presupuesto (port de
 * `Micropolis::doBudget`).
 */
void mp_do_budget(MpSim *sim)
{
    mp_do_budget_now(sim, 0);
}

/**
 * El usuario pide la ventana de presupuesto (port de
 * `Micropolis::doBudgetFromMenu`).
 */
void mp_do_budget_from_menu(MpSim *sim)
{
    mp_do_budget_now(sim, 1);
}

/**
 * Reparte el presupuesto (port de `Micropolis::doBudgetNow`).
 *
 * @param sim       Simulador.
 * @param from_menu Distinto de 0 si la peticion viene del menu.
 */
void mp_do_budget_now(MpSim *sim, int from_menu)
{
    /* Upstream: `Quad fireInt = (int)(fireFund * firePercent);`
     * `fireFund` es `Quad` y `firePercent` es `float`: el producto se
     * evalua en `float` y se trunca al convertirlo a `int`. */
    int32_t fire_int = (int32_t)(sim->fire_fund * sim->fire_percent);
    int32_t police_int = (int32_t)(sim->police_fund * sim->police_percent);
    int32_t road_int = (int32_t)(sim->road_fund * sim->road_percent);

    int32_t total = fire_int + police_int + road_int;

    int32_t yum_duckets = sim->tax_fund + sim->total_funds;

    if (yum_duckets > total) {

        /* Dinero suficiente para financiar todo: bomberos, policia y
         * carreteras. */
        sim->fire_value = fire_int;
        sim->police_value = police_int;
        sim->road_value = road_int;

        /* Upstream (FIXME): no se resta de `yumDuckets` lo gastado. */

    } else if (total > 0) {

        /* No alcanza: primero carreteras, luego bomberos, luego policia. */

        if (yum_duckets > road_int) {

            /* Alcanza para financiar las carreteras. */
            sim->road_value = road_int;
            yum_duckets -= road_int;

            if (yum_duckets > fire_int) {

                /* Alcanza para financiar los bomberos. */
                sim->fire_value = fire_int;
                yum_duckets -= fire_int;

                if (yum_duckets > police_int) {

                    /* Alcanza para financiar la policia. Upstream: "no
                     * deberia pasar nunca" (ya se ha comprobado que
                     * `yumDuckets <= total` mas arriba). */
                    sim->police_value = police_int;
                    yum_duckets -= police_int;

                } else {

                    /* Carreteras y bomberos financiados; policia a medias. */
                    sim->police_value = yum_duckets;

                    if (yum_duckets > 0) {
                        /* Recorta el porcentaje de policia al dinero
                         * disponible. */
                        sim->police_percent =
                            ((float)yum_duckets) / ((float)sim->police_fund);
                    } else {
                        /* No queda nada: porcentaje de policia a cero. */
                        sim->police_percent = 0.0f;
                    }
                }

            } else {

                /* No alcanza para financiar los bomberos. */
                sim->fire_value = yum_duckets;

                /* Sin policia tras financiar carreteras y bomberos. */
                sim->police_value = 0;
                sim->police_percent = 0.0f;

                if (yum_duckets > 0) {
                    /* Recorta el porcentaje de bomberos al dinero
                     * disponible. */
                    sim->fire_percent =
                        ((float)yum_duckets) / ((float)sim->fire_fund);
                } else {
                    /* No queda nada: porcentaje de bomberos a cero. */
                    sim->fire_percent = 0.0f;
                }
            }

        } else {

            /* No alcanza para financiar las carreteras. */
            sim->road_value = yum_duckets;

            /* Sin bomberos ni policia tras financiar las carreteras. */
            sim->fire_value = 0;
            sim->police_value = 0;
            sim->fire_percent = 0.0f;
            sim->police_percent = 0.0f;

            if (yum_duckets > 0) {
                /* Recorta el porcentaje de carreteras al dinero
                 * disponible. */
                sim->road_percent =
                    ((float)yum_duckets) / ((float)sim->road_fund);
            } else {
                /* No queda nada: porcentaje de carreteras a cero. */
                sim->road_percent = 0.0f;
            }
        }

    } else {

        /* Financiacion cero: sin valores pero con porcentajes completos.
         *
         * Upstream: `assert(yumDuckets == total); assert(total == 0);`
         * El port no aborta: documenta la precondicion y sigue, que es lo
         * que hace el original cuando las aserciones estan desactivadas. */
        sim->fire_value = 0;
        sim->police_value = 0;
        sim->road_value = 0;
        sim->fire_percent = 1.0f;
        sim->police_percent = 1.0f;
        sim->road_percent = 1.0f;
    }

no_money:

    if (!sim->auto_budget || from_menu) {

        /* Upstream: `showBudgetWindowAndStartWaiting()` (callback a la
         * interfaz). En el port no hay callback: el bloque final ya marca
         * `must_draw_budget`. */

        if (!from_menu) {

            sim->fire_spend = sim->fire_value;
            sim->police_spend = sim->police_value;
            sim->road_spend = sim->road_value;

            total = sim->fire_spend + sim->police_spend + sim->road_spend;

            /* Upstream: `Quad moreDough = (Quad)(taxFund - total);
             * spend(-moreDough);` -> `spend` RESTA, de modo que el jugador
             * acaba con `totalFunds + taxFund - total`. */
            {
                int32_t more_dough = (int32_t)(sim->tax_fund - total);
                mp_spend(sim, -more_dough);
            }
        }

        sim->must_draw_budget = 1;
        mp_do_update_heads(sim);

    } else { /* autoBudget && !fromMenu */

        /* Upstream (FIXME): `yumDuckets` aqui ya no es el valor original
         * (taxFund + totalFunds) en todos los casos. */

        if (yum_duckets > total) {

            {
                int32_t more_dough = (int32_t)(sim->tax_fund - total);
                mp_spend(sim, -more_dough);
            }

            /* OJO: aqui se llenan los `*Spend` con los FONDOS, no con los
             * valores. Es un quirk del upstream y se replica. */
            sim->fire_spend = sim->fire_fund;
            sim->police_spend = sim->police_fund;
            sim->road_spend = sim->road_fund;

            sim->must_draw_budget = 1;
            mp_do_update_heads(sim);

        } else {

            mp_budget_set_auto_budget(sim, 0); /* fuerza el autobudget */
            sim->must_update_options = 1;
            /* Upstream: `sendMessage(MESSAGE_NO_MONEY, NOWHERE, NOWHERE,
             * false, true)`, que solo notifica a la interfaz. */

            /* Upstream: `goto noMoney;` -> salta al principio del bloque
             * final, que se vuelve a evaluar con `autoBudget` ya
             * desactivado. */
            goto no_money;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Notificaciones                                                      */
/* ------------------------------------------------------------------ */

/**
 * Avisa a la interfaz de que el presupuesto ha cambiado (port de
 * `Micropolis::updateBudget`).
 */
void mp_update_budget(MpSim *sim)
{
    if (sim->must_draw_budget) {
        /* Upstream: `callback("update", "s", "budget")`. */
        sim->must_draw_budget = 0;
    }
}

/**
 * Fija el impuesto municipal (port de `Micropolis::setCityTax`).
 */
void mp_set_city_tax(MpSim *sim, int16_t tax)
{
    sim->city_tax = tax;
    /* Upstream: `callback("update", "s", "taxRate")`. */
}

/**
 * Gasta dinero (port de `Micropolis::spend`).
 */
void mp_spend(MpSim *sim, int32_t dollars)
{
    mp_set_funds(sim, sim->total_funds - dollars);
}

/**
 * Fija los fondos del jugador (port de `Micropolis::setFunds`).
 */
void mp_set_funds(MpSim *sim, int32_t dollars)
{
    sim->total_funds = dollars;
    mp_update_funds(sim);
}
