// SPDX-License-Identifier: GPL-3.0-or-later
// escala_sdl.h - quién aplica la escala de la ventana de OpenRCT2 en SaguiOS (D682).
//
// Lo incluyen, bajo __SAGUIOS__, los ficheros del juego que usan la escala para la geometría (tamaño de la ventana,
// ratón, textura): UiContext, MouseInput, Context y el motor de dibujo.
#pragma once

#include <cstdlib>
#include <cstring>

namespace SaguiOrct
{
    // D682: quién aplica la escala de la ventana (window_scale). Por defecto la SDL del sistema, al presentar: el motor
    // pinta un lienzo menor y la SDL lo amplía. Con SAGUI_ORCT_ESCALA=motor, el modo de antes (el motor amplía por su
    // cuenta, con SDL_RenderCopy a una ventana del tamaño entero): sirve de comparación en las mediciones.
    inline bool EscalaEnSdl()
    {
        static const bool v = [] {
            const char* e = getenv("SAGUI_ORCT_ESCALA");
            return e == nullptr || std::strcmp(e, "motor") != 0;
        }();
        return v;
    }
} // namespace SaguiOrct

// La escala (window_scale) para el motor: con la SDL aplicándola, el lienzo que ve el motor ya llega dividido, así que
// para él es 1; con SAGUI_ORCT_ESCALA=motor, la del config.ini (el modo de antes).
#define ORCT_ESCALA_GEOM (SaguiOrct::EscalaEnSdl() ? 1.0f : ::OpenRCT2::Config::Get().general.windowScale)
