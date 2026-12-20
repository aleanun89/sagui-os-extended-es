// SPDX-License-Identifier: GPL-3.0-or-later
// h680_unidad.cpp - la cuenta de la escala de presentación de la SDL y la escala por defecto de OpenRCT2 (D682), en el PC.
// Lo compila y lo ejecuta tests/h680_openrct2_escala.py (parte «unidad»).
#include "../userland/libsdl2/escala.h"
#include "../userland/terceros/openrct2/sagui/escala.h"

#include <cstdio>

static int fallos = 0;
#define COMPROBAR(c, ...) do { if (!(c)) { fallos++; std::printf("FALLO: " __VA_ARGS__); std::printf("\n"); } } while (0)

int main()
{
    int l, a, dl, da;
    // el lienzo es la ventana entre la escala
    sdlesc_lienzo(200, 1024, 768, &l, &a);
    COMPROBAR(l == 512 && a == 384, "200%% de 1024x768 = %dx%d", l, a);
    sdlesc_lienzo(150, 1360, 768, &l, &a);
    COMPROBAR(l == 906 && a == 512, "150%% de 1360x768 = %dx%d", l, a);
    sdlesc_lienzo(300, 1920, 1080, &l, &a);
    COMPROBAR(l == 640 && a == 360, "300%% de 1920x1080 = %dx%d", l, a);
    sdlesc_lienzo(400, 200, 100, &l, &a);
    COMPROBAR(l == 64 && a == 48, "el mínimo es 64x48: %dx%d", l, a);
    // la escala entera deja k x k exactos (ruta rápida del x2); la fraccionaria llena la ventana
    sdlesc_destino(200, 512, 384, 1024, 768, &dl, &da);
    COMPROBAR(dl == 1024 && da == 768, "x2 exacto: %dx%d", dl, da);
    sdlesc_lienzo(200, 1001, 701, &l, &a);
    sdlesc_destino(200, l, a, 1001, 701, &dl, &da);
    COMPROBAR(l == 500 && a == 350 && dl == 1000 && da == 700, "ventana impar: lienzo %dx%d en %dx%d (bandas de 1 px)", l, a, dl, da);
    sdlesc_destino(150, 906, 512, 1360, 768, &dl, &da);
    COMPROBAR(dl == 1360 && da == 768, "1,5: estirado a la ventana: %dx%d", dl, da);
    sdlesc_destino(300, 640, 360, 1920, 1080, &dl, &da);
    COMPROBAR(dl == 1920 && da == 1080, "x3 exacto: %dx%d", dl, da);
    // el lienzo ampliado nunca se sale de la ventana
    for (int pct = 125; pct <= 400; pct += 25)
        for (int jl = 640; jl <= 1920; jl += 37)
        {
            sdlesc_lienzo(pct, jl, jl * 9 / 16, &l, &a);
            sdlesc_destino(pct, l, a, jl, jl * 9 / 16, &dl, &da);
            COMPROBAR(dl <= jl && da <= jl * 9 / 16 && dl >= 1 && da >= 1, "%d%% en %d: %dx%d", pct, jl, dl, da);
        }

    // la escala por defecto: más lenta la máquina o mayor la pantalla, mayor la escala; nunca menos de 1
    using SaguiOrct::EscalaPorDefecto;
    COMPROBAR(EscalaPorDefecto(0.0, 1024, 768) == 1.0f, "sin banco, 1");
    COMPROBAR(EscalaPorDefecto(3000.0, 0, 0) == 1.0f, "sin pantalla, 1");
    COMPROBAR(EscalaPorDefecto(4000.0, 1024, 768) == 1.0f, "un PC moderno a 1024x768: 1 (%.2f)", EscalaPorDefecto(4000.0, 1024, 768));
    COMPROBAR(EscalaPorDefecto(4000.0, 1920, 1080) == 1.0f, "un PC moderno a 1920x1080: 1 (%.2f)", EscalaPorDefecto(4000.0, 1920, 1080));
    COMPROBAR(EscalaPorDefecto(400.0, 1024, 768) > 1.0f, "una máquina lenta a 1024x768 pide escala (%.2f)", EscalaPorDefecto(400.0, 1024, 768));
    COMPROBAR(EscalaPorDefecto(100.0, 1024, 768) >= 2.0f, "una muy lenta, 2 o más (%.2f)", EscalaPorDefecto(100.0, 1024, 768));
    for (double v = 50.0; v <= 6000.0; v *= 1.7)
    {
        float a1 = EscalaPorDefecto(v, 1024, 768), a2 = EscalaPorDefecto(v, 1920, 1080), a3 = EscalaPorDefecto(v * 2.0, 1024, 768);
        COMPROBAR(a2 >= a1, "pantalla mayor, escala no menor (%.0f Mpx/s: %.2f y %.2f)", v, a1, a2);
        COMPROBAR(a3 <= a1, "máquina más rápida, escala no mayor (%.0f Mpx/s: %.2f y %.2f)", v, a1, a3);
        COMPROBAR(a1 >= 1.0f && a1 <= 3.0f && a2 <= 3.0f, "dentro de 1 a 3");
        // la elegida cabe en el presupuesto (salvo el tope de 3)
        const double ms = 1024.0 * 768.0 / 1e6 / v * 1000.0 * SaguiOrct::kVecesRepintadoSobreBanco / (double(a1) * a1);
        COMPROBAR(a1 == 3.0f || ms <= SaguiOrct::kPresupuestoMs + 1e-9, "presupuesto: %.1f ms con escala %.2f", ms, a1);
    }
    if (fallos == 0)
        std::printf("h680_unidad: todo bien\n");
    return fallos ? 1 : 0;
}
