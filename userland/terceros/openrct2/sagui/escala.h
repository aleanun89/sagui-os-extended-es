// SPDX-License-Identifier: GPL-3.0-or-later
// escala.h - la escala por defecto de OpenRCT2 según la máquina (D682). Sin dependencias: la prueba h680 la compila en
// el PC (tests/h680_unidad.cpp) y la usa también el juego (sagui/escala.cpp).
//
// OpenRCT2 pinta con la CPU un búfer de 8 bits del tamaño de la ventana entre la escala (window_scale) y la SDL del
// sistema lo amplía al presentar. En una máquina lenta o con una pantalla grande conviene una escala mayor (menos píxeles
// que pintar). Cuánto, lo dice un banco de pruebas corto (convertir de paleta a 32 bits, lo que hace el motor en cada
// fotograma) y la proporción medida entre lo que cuesta repintar la pantalla entera y ese banco.
#pragma once

namespace SaguiOrct
{
    // Cuánto cuesta un fotograma entero (con la imagen cambiando entera, SAGUI_ORCT_DESPLAZAR=1, a escala 1) en veces
    // lo que tarda el banco en convertir los mismos píxeles (D682, 2026-12-20):
    //   QEMU con KVM (CPU actual): 4,5 ms a 1024x768, 6,2 ms a 1360x768, 10,1 ms a 1920x1080; el banco, 0,32 / 0,43 / 0,85 ms
    //   (2438 Mpx/s): de 12 a 14 veces.
    //   QEMU sin KVM (TCG, lo más parecido a una CPU lenta que hay aquí): 78 ms a 1024x768; el banco, 1,33 ms (590 Mpx/s): 58.
    // En una CPU antigua de verdad (cachés pequeñas, memoria lenta) el motor sufre más que el banco, que cabe en caché
    // de sobra: se toma 25, entre las dos (la media geométrica es 28), para no quedarse corto.
    constexpr double kVecesRepintadoSobreBanco = 25.0;
    // Presupuesto de dibujo por fotograma con la pantalla entera repintada (desplazando la vista): 25 ms = 40 fotogramas
    // por segundo, los tics del juego.
    constexpr double kPresupuestoMs = 25.0;

    // La escala (de las que ofrece el juego: pasos de 0,25) más pequeña con la que un repintado completo cabe en el
    // presupuesto; la mayor (3) si ni así. mpxPorSegundo: lo que mide el banco; pantL x pantA: la pantalla.
    inline float EscalaPorDefecto(double mpxPorSegundo, int pantL, int pantA)
    {
        if (mpxPorSegundo <= 0.0 || pantL <= 0 || pantA <= 0)
            return 1.0f;
        const double mpx = double(pantL) * double(pantA) / 1e6;
        const double ms1 = mpx / mpxPorSegundo * 1000.0 * kVecesRepintadoSobreBanco; // coste a escala 1
        static const float opciones[] = { 1.0f, 1.5f, 2.0f, 3.0f };
        for (float o : opciones)
        {
            if (ms1 / (double(o) * double(o)) <= kPresupuestoMs)
                return o;
        }
        return 3.0f;
    }
} // namespace SaguiOrct
