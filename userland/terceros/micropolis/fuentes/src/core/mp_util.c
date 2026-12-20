/* mp_util.c
 *
 * Micropolis C -- utilidades (utilities.cpp / stubs.cpp).
 *
 * Port de las pequeñas funciones de ajuste que el port aun no tenia.
 *
 * QUIRKS
 * ------
 *   1. `setAutoBulldoze()`, `setAutoBudget()`, `setAutoGoto()` y
 *      `setEnableSound()` ponen `mustUpdateOptions = true` para que la
 *      interfaz se redibuje. Ese flag lo consume `updateOptions()`
 *      (update.cpp), que es lo que lo deja a false.
 *   2. `setPasses()` hace `simPasses = passes; simPass = 0;` (el puntero de
 *      pasada vuelve a cero).
 *   3. `invalidateMaps()` incrementa `mapSerial` (el cliente lo usa para
 *      saber que el mapa cambio).
 *   4. `setGameLevel()` NO comprueba el rango: el upstream tiene un `assert`
 *      (desactivado en release). El port acepta cualquier valor.
 */

#include "mp_util.h"

#include <string.h>

void mp_set_auto_bulldoze(MpSim *sim, int value)
{
    sim->auto_bulldoze = value;
    sim->must_update_options = 1;
}

void mp_set_auto_budget(MpSim *sim, int value)
{
    sim->auto_budget = value;
    sim->must_update_options = 1;
}

void mp_set_auto_goto(MpSim *sim, int value)
{
    sim->auto_goto = value;
    sim->must_update_options = 1;
}

void mp_set_enable_sound(MpSim *sim, int value)
{
    sim->enable_sound = value;
    sim->must_update_options = 1;
}

void mp_set_passes(MpSim *sim, int32_t passes)
{
    sim->sim_passes = passes;
    sim->sim_pass = 0;
    /* Upstream: `callback("update", "s", "passes")`. */
}

void mp_change_census(MpSim *sim)
{
    sim->census_changed = 1;
}

void mp_invalidate_maps(MpSim *sim)
{
    sim->map_serial++;
    /* Upstream: `callback("update", "s", "map")`. */
}

void mp_set_game_level(MpSim *sim, int32_t level)
{
    sim->game_level = level;
    /* Upstream: `updateGameLevel()` -> `callback("update", "s", "gameLevel")`. */
}

void mp_set_clean_city_name(MpSim *sim, const char *name)
{
    if (name == NULL) {
        sim->city_name[0] = '\0';
        return;
    }

    strncpy(sim->city_name, name, sizeof(sim->city_name) - 1);
    sim->city_name[sizeof(sim->city_name) - 1] = '\0';

    /* Upstream: `callback("update", "s", "cityName")`. */
}
