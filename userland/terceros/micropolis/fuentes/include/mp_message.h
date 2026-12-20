/* mp_message.h
 *
 * Micropolis C -- avisos al jugador, crecimiento y puntuacion de escenarios.
 *
 * Port exacto de MicropolisCore/src/MicropolisEngine/src/message.cpp
 * (473 lineas).
 *
 * PARIDAD
 * -------
 * Traduccion mecanica del C++ original: mismo `switch (cityTime & 63)`, mismas
 * condiciones y mismo consumo de PRNG (que en este modulo es CERO: ni
 * `sendMessages()` ni `checkGrowth()` ni `doScenarioScore()` llaman al
 * generador). Los *quirks* del upstream se replican documentados con su
 * numero de linea (ver los comentarios en mp_message.c).
 *
 * CALLBACKS
 * ---------
 * En el original, `sendMessage()`, `doMakeSound()`, `doAutoGoto()`,
 * `doLoseGame()` y `doWinGame()` son llamadas a la interfaz (`callback(...)`).
 * NO mutan el estado del motor. En el port no hay interfaz, asi que:
 *
 *   - `mp_send_message()` solo anota el numero de aviso en un contador simple
 *     (sin cola de mensajes) para que el harness diferencial pueda comparar
 *     la SECUENCIA de avisos con la referencia C++.
 *   - El resto son no-ops documentados.
 *
 * `mp_make_sound()` SI consume PRNG (hasta tres llamadas a `getRandom(5)`), y
 * eso es observable, de modo que se replica exactamente.
 */

#ifndef MP_MESSAGE_H
#define MP_MESSAGE_H

#include "mp_sim.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------------ */
/* Constantes                                                           */
/* ------------------------------------------------------------------ */

/**
 * Posicion "en ninguna parte" (`NOWHERE` del original, micropolis.h:228).
 *
 * Se usa como coordenada de los avisos que nooccuren en un punto concreto.
 */
#define MP_NOWHERE (-1)

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

/**
 * Revisa el progreso de la ciudad y envia los avisos correspondientes.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::sendMessages()` (message.cpp:77).
 */
void mp_send_messages(MpSim *sim);

/**
 * Detecta un cambio de clase de ciudad y produce el aviso correspondiente.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::checkGrowth()` (message.cpp:240).
 */
void mp_check_growth(MpSim *sim);

/**
 * Calcula la puntuacion de un escenario.
 *
 * @param sim  Simulador.
 * @param type Escenario evaluado (ver MpScenario).
 *
 * Equivalente a `Micropolis::doScenarioScore()` (message.cpp:303).
 */
void mp_do_scenario_score(MpSim *sim, int32_t type);

/**
 * Envia un aviso al jugador.
 *
 * @param sim        Simulador.
 * @param mesg_num   Numero del aviso (ver MpMessageNumber).
 * @param x          Coordenada X del aviso (MP_NOWHERE si no aplica).
 * @param y          Coordenada Y del aviso (MP_NOWHERE si no aplica).
 * @param picture    1 si el aviso debe mostrar una imagen.
 * @param important  1 si el aviso es importante.
 *
 * Equivalente a `Micropolis::sendMessage()` (message.cpp:380), que es un
 * callback PURO: no muta el estado ni consume PRNG.
 */
void mp_send_message(MpSim *sim, int32_t mesg_num, int32_t x, int32_t y,
                     int picture, int important);

/**
 * Reproduce el sonido que corresponde a un aviso.
 *
 * @param sim      Simulador.
 * @param mesg_num Numero del aviso (ver MpMessageNumber).
 * @param x        Coordenada X del sonido.
 * @param y        Coordenada Y del sonido.
 *
 * Equivalente a `Micropolis::doMakeSound()` (message.cpp:397). Aunque el
 * sonido no se toque, el CONSUMO DE PRNG es observable y se replica.
 */
void mp_make_sound(MpSim *sim, int32_t mesg_num, int32_t x, int32_t y);

/**
 * Pide a la interfaz que haga un "auto goto" a una posicion.
 *
 * @param sim Simulador.
 * @param x   Coordenada X.
 * @param y   Coordenada Y.
 * @param msg Mensaje (el upstream no lo usa).
 *
 * Equivalente a `Micropolis::doAutoGoto()` (message.cpp:453).
 */
void mp_do_auto_goto(MpSim *sim, int32_t x, int32_t y, const char *msg);

/**
 * Avisa a la interfaz de que el jugador ha perdido la partida.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::doLoseGame()` (message.cpp:460).
 */
void mp_do_lose_game(MpSim *sim);

/**
 * Avisa a la interfaz de que el jugador ha ganado la partida.
 *
 * @param sim Simulador.
 *
 * Equivalente a `Micropolis::doWinGame()` (message.cpp:467).
 */
void mp_do_win_game(MpSim *sim);

/* ------------------------------------------------------------------ */
/* Registro de avisos (solo para el harness diferencial)               */
/* ------------------------------------------------------------------ */

/**
 * Reinicia el registro de avisos.
 *
 * El registro es un CONTADOR SIMPLE (no una cola): solo existen para que el
 * harness diferencial pueda comparar la secuencia de avisos con la referencia
 * C++, que los captura con un `callbackHook`.
 */
void mp_reset_message_log(void);

/**
 * Numero de avisos enviados desde el ultimo `mp_reset_message_log()`.
 *
 * @return Numero de avisos.
 */
int32_t mp_message_log_count(void);

/**
 * Numero del ultimo aviso enviado (o -1 si no se ha enviado ninguno).
 *
 * @return Numero del aviso.
 */
int32_t mp_message_log_last(void);

#ifdef __cplusplus
}
#endif

#endif /* MP_MESSAGE_H */
