/* mp_budget.h
 *
 * Micropolis C -- presupuesto de la ciudad.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/budget.cpp.
 *
 * PARIDAD
 * -------
 * En el original varias funciones son callbacks a la interfaz de usuario.
 * En el port se sustituyen por banderas de estado del simulador
 * (`must_draw_budget`, `must_update_funds`, `must_update_options`), tal y
 * como se describe en mp_budget.c.
 *
 * TIPOS
 * -----
 *   `short` -> int16_t
 *   `int`   -> int32_t
 *   `bool`  -> int
 *   `Quad`  -> int32_t
 */

#ifndef MP_BUDGET_H
#define MP_BUDGET_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/**
 * Inicializa el nivel de financiacion (`Micropolis::initFundingLevel`).
 *
 * @param sim Simulador.
 */
void mp_init_funding_level(MpSim *sim);

/**
 * El juego decide mostrar la ventana de presupuesto
 * (`Micropolis::doBudget`).
 *
 * @param sim Simulador.
 */
void mp_do_budget(MpSim *sim);

/**
 * El usuario pide la ventana de presupuesto
 * (`Micropolis::doBudgetFromMenu`).
 *
 * @param sim Simulador.
 */
void mp_do_budget_from_menu(MpSim *sim);

/**
 * Reparte el presupuesto (`Micropolis::doBudgetNow`).
 *
 * @param sim       Simulador.
 * @param from_menu Distinto de 0 si la peticion viene del menu (en ese caso
 *                  no se gastan fondos). */
void mp_do_budget_now(MpSim *sim, int from_menu);

/**
 * Avisa a la interfaz de que el presupuesto ha cambiado
 * (`Micropolis::updateBudget`).
 *
 * @param sim Simulador.
 */
void mp_update_budget(MpSim *sim);

/**
 * Fija el impuesto municipal (`Micropolis::setCityTax`).
 *
 * @param sim Simulador.
 * @param tax Tipo impositivo.
 */
void mp_set_city_tax(MpSim *sim, int16_t tax);

/**
 * Gasta dinero (`Micropolis::spend`).
 *
 * @param sim     Simulador.
 * @param dollars Cantidad a gastar.
 */
void mp_spend(MpSim *sim, int32_t dollars);

/**
 * Fija los fondos del jugador (`Micropolis::setFunds`).
 *
 * @param sim     Simulador.
 * @param dollars Nuevos fondos.
 */
void mp_set_funds(MpSim *sim, int32_t dollars);

#ifdef __cplusplus
}
#endif

#endif /* MP_BUDGET_H */
