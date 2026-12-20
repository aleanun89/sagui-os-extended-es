/* mp_evaluate.h
 *
 * Micropolis C -- evaluacion de la ciudad (puntuacion y quejas).
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/evaluate.cpp.
 *
 * PARIDAD
 * -------
 * Traduccion mecanica del original: mismas constantes, mismos truncamientos
 * a `short` y el mismo consumo de PRNG. Se replican tambien los *quirks* del
 * upstream (la lectura fuera de limites de `problemTable[PROBNUM]`), que
 * estan documentados en mp_evaluate.c.
 *
 * TIPOS
 * -----
 *   `short` -> int16_t
 *   `int`   -> int32_t
 *   `bool`  -> int
 *   `Quad`  -> int32_t
 */

#ifndef MP_EVALUATE_H
#define MP_EVALUATE_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/**
 * Inicializa las variables de evaluacion (`Micropolis::evalInit`).
 *
 * @param sim Simulador.
 */
void mp_eval_init(MpSim *sim);

/**
 * Evalua la ciudad (`Micropolis::cityEvaluation`).
 *
 * Si la poblacion total es mayor que cero calcula la puntuacion y los votos;
 * si no, reinicia la evaluacion y deja la aprobacion en 50. *
 * @param sim Simulador.
 */
void mp_city_evaluation(MpSim *sim);

/**
 * Calcula el valor tasado de la ciudad (`Micropolis::getAssessedValue`).
 *
 * @param sim Simulador.
 */
void mp_get_assessed_value(MpSim *sim);

/**
 * Calcula la poblacion de la ciudad y su clasificacion
 * (`Micropolis::doPopNum`).
 *
 * @param sim Simulador.
 */
void mp_do_pop_num(MpSim *sim);

/**
 * Poblacion de la ciudad (`Micropolis::getPopulation`).
 *
 * @param sim Simulador.
 * @return Poblacion calculada a partir de la poblacion de las tres zonas.
 */
int32_t mp_get_population(const MpSim *sim);

/** D674b: guarda el censo completo (al terminar el recorrido del mapa, antes del siguiente mp_clear_census). */
void mp_censo_guardar(MpSim *sim);

/** D674b: poblacion de la ciudad con la copia del censo (la misma formula que mp_get_population). */
int32_t mp_poblacion_censada(const MpSim *sim);

/** D674b: 1 si el censo en curso es parcial (se esta recorriendo el mapa): ahi no se debe evaluar la ciudad. */
int mp_censo_parcial(const MpSim *sim);

/**
 * Clasifica la ciudad segun su poblacion (`Micropolis::getCityClass`).
 *
 * @param city_population Poblacion de la ciudad.
 * @return Clase de la ciudad (enum MpCityClass).
 */
int32_t mp_get_city_class(int32_t city_population);

/**
 * Evalua los problemas de la ciudad y decide cuales son los mas graves
 * (`Micropolis::doProblems`).
 *
 * @param sim            Simulador.
 * @param problem_table  Tabla de gravedad de cada problema (PROBNUM + 1
 *                       elementos: el ultimo es el indice "fuera de rango"
 *                       que el upstream tambien toca).
 */
void mp_do_problems(MpSim *sim, int16_t problem_table[MP_PROBNUM + 1]);

/**
 * Registra los votos de los ciudadanos sobre los problemas
 * (`Micropolis::voteProblems`).
 *
 * @param sim            Simulador.
 * @param problem_table  Tabla de gravedad de cada problema.
 */
void mp_vote_problems(MpSim *sim, const int16_t problem_table[MP_PROBNUM + 1]);

/**
 * Trafico medio de la ciudad (`Micropolis::getTrafficAverage`).
 *
 * @param sim Simulador.
 * @return Valor que representa la gravedad del problema de trafico.
 */
int16_t mp_get_traffic_average(MpSim *sim);

/**
 * Gravedad del desempleo (`Micropolis::getUnemployment`).
 *
 * @param sim Simulador.
 * @return Valor que representa la gravedad del problema de desempleo.
 */
int16_t mp_get_unemployment(const MpSim *sim);

/**
 * Gravedad de los incendios (`Micropolis::getFireSeverity`).
 *
 * @param sim Simulador.
 * @return Valor que representa la gravedad del problema de incendios.
 */
int16_t mp_get_fire_severity(const MpSim *sim);

/**
 * Calcula la puntuacion total de la ciudad (`Micropolis::getScore`).
 *
 * @param sim           Simulador.
 * @param problem_table Tabla de gravedad de cada problema.
 */
void mp_get_score(MpSim *sim, const int16_t problem_table[MP_PROBNUM + 1]);

/**
 * Vota si el alcalde esta haciendo bien su trabajo
 * (`Micropolis::doVotes`).
 *
 * @param sim Simulador.
 */
void mp_do_votes(MpSim *sim);

/**
 * Prepara la tarjeta de puntuacion (`Micropolis::doScoreCard`).
 *
 * En el original solo notifica a la interfaz; en el port deja el estado
 * listo para que el cliente lo lea.
 *
 * @param sim Simulador.
 */
void mp_do_score_card(MpSim *sim);

/**
 * Pide que se muestre la nueva evaluacion (`Micropolis::changeEval`).
 *
 * @param sim Simulador.
 */
void mp_change_eval(MpSim *sim);

/**
 * Actualiza la puntuacion si estaba pendiente (`Micropolis::scoreDoer`).
 *
 * @param sim Simulador.
 */
void mp_score_doer(MpSim *sim);

/**
 * Numero de problemas de los que se queja el ciudadano
 * (`Micropolis::countProblems`).
 *
 * @param sim Simulador.
 * @return Numero de problemas.
 */
int mp_count_problems(const MpSim *sim);

/**
 * Indice del i-esimo problema mas grave (`Micropolis::getProblemNumber`).
 *
 * @param sim Simulador.
 * @param i   Numero del problema.
 * @return Indice en la tabla de problemas, o -1 si no existe.
 */
int mp_get_problem_number(const MpSim *sim, int i);

/**
 * Votos del i-esimo problema mas grave (`Micropolis::getProblemVotes`).
 *
 * @param sim Simulador.
 * @param i   Numero del problema.
 * @return Numero de votos, o -1 si el problema no existe.
 */
int mp_get_problem_votes(const MpSim *sim, int i);

#ifdef __cplusplus
}
#endif

#endif /* MP_EVALUATE_H */
