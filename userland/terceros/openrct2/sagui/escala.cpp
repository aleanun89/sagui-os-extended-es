// SPDX-License-Identifier: GPL-3.0-or-later
// escala.cpp - el banco de pruebas y la pantalla para elegir la escala por defecto de OpenRCT2 (D682).
#include "escala.h"

#include "sagui_orct.h"

#include <SDL.h>
#include <cstdint>
#include <cstdlib>
#include <ctime>

namespace
{
    // Lo que hace el motor con cada fotograma: de los índices de paleta de 8 bits a píxeles de 32 (CopyBitsToTexture).
    // Mide Mpx/s de esa conversión con un búfer de 1024x768 (como el juego) en unos 20 ms (una pasada en una CPU muy lenta).
    double MedirBanco()
    {
        constexpr int kPixeles = 1024 * 768;
        static uint8_t origen[kPixeles];
        static uint32_t destino[kPixeles];
        uint32_t paleta[256];
        uint32_t semilla = 12345;
        for (int i = 0; i < 256; i++)
            paleta[i] = 0xFF000000u | (uint32_t(i) * 0x010203u);
        for (int i = 0; i < kPixeles; i++)
        {
            semilla = semilla * 1664525u + 1013904223u;
            origen[i] = uint8_t(semilla >> 24);
        }
        uint32_t suma = 0;
        const uint32_t t0 = SDL_GetTicks();
        uint32_t pasadas = 0;
        uint32_t t1 = t0;
        do
        {
            const uint8_t* s = origen;
            uint32_t* d = destino;
            for (int i = kPixeles; i > 0; i--)
                *d++ = paleta[*s++];
            suma += destino[pasadas & 1023];
            pasadas++;
            t1 = SDL_GetTicks();
        } while (t1 - t0 < 20 && pasadas < 4000);
        if (suma == 0xFFFFFFFFu)
            SaguiOrct::Registro("banco: suma inesperada");
        const double ms = double(t1 - t0 > 0 ? t1 - t0 : 1);
        return double(pasadas) * kPixeles / 1e6 / (ms / 1000.0);
    }
} // namespace

namespace SaguiOrct
{
    // SAGUI_ORCT_VELOCIDAD=<Mpx/s> sustituye al banco (las pruebas, y quien quiera ver qué elegiría en otra máquina).
    float EscalaPorDefectoDeLaMaquina()
    {
        static float cache = 0.0f;
        if (cache > 0.0f)
            return cache;
        double mpxs = 0.0;
        if (const char* e = getenv("SAGUI_ORCT_VELOCIDAD"))
            mpxs = atof(e);
        if (mpxs <= 0.0)
            mpxs = MedirBanco();
        int pl = 0, pa = 0;
        sagui_sdl2_tamanio_pantalla(&pl, &pa);
        cache = EscalaPorDefecto(mpxs, pl, pa);
        Registro("escala por defecto %.2f (banco %.0f Mpx/s, pantalla %dx%d)", double(cache), mpxs, pl, pa);
        return cache;
    }
} // namespace SaguiOrct
