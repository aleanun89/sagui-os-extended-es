/* layout_test.c - prueba en el PC de la escala de la interfaz y del reparto de la pantalla (D674c).
 *
 *   gcc -std=c11 -Wall -Isrc/ui -o layout_test tests/layout_test.c src/ui/layout.c && ./layout_test
 *
 * Para varias pantallas (4:3, 16:9, 16:10, 21:9, la ventana pequeña) comprueba que: la escala está entre 100 % y 300 %, el tamaño
 * lógico no baja del mínimo, los paneles y la vista del mapa cubren la pantalla lógica sin huecos ni solapes (sin bandas), el
 * espacio sobrante va entero a la vista del mapa y las fuentes crecen con la pantalla.
 */
#include "layout.h"
#include <stdio.h>
#include <stdlib.h>

#define TOP_H 50
#define BOT_H 26
#define IZQ_W 152
#define DER_W 236

static int fallos;
#define PRUEBA(c, ...) do { if (!(c)) { fallos++; printf("FALLO: "); printf(__VA_ARGS__); printf("\n"); } } while (0)

typedef struct { int w, h; const char *nombre; } Pantalla;

int main(void)
{
    static const Pantalla p[] = {
        { 900, 600, "ventana pequena" }, { 1024, 768, "4:3" }, { 1280, 720, "16:9 HD" }, { 1366, 768, "16:9 portatil" },
        { 1600, 1000, "16:10" }, { 1920, 1080, "16:9 FullHD" }, { 1920, 1200, "16:10 WUXGA" }, { 2560, 1080, "21:9 UWFHD" },
        { 2560, 1440, "16:9 QHD" }, { 3440, 1440, "21:9 UWQHD" }, { 3840, 2160, "16:9 4K" },
    };
    static const int cfgs[] = { 0, 100, 125, 150, 200 };
    int i, c, vista_ancha_prev = 0, pt_prev = 0;

    for (i = 0; i < (int)(sizeof p / sizeof p[0]); i++) {
        for (c = 0; c < 5; c++) {
            int k4 = layout_escala(p[i].w, p[i].h, cfgs[c]), lw, lh;
            LayoutRect iz, de, vi, inf;
            layout_logico(p[i].w, p[i].h, k4, &lw, &lh);
            layout_zonas(lw, lh, TOP_H, BOT_H, IZQ_W, DER_W, &iz, &de, &vi, &inf);
            PRUEBA(k4 >= 4 && k4 <= 12, "%s cfg %d: k4 %d fuera de 4..12", p[i].nombre, cfgs[c], k4);
            if (p[i].w >= LAYOUT_MIN_W && p[i].h >= LAYOUT_MIN_H)
                PRUEBA(lw >= LAYOUT_MIN_W && lh >= LAYOUT_MIN_H, "%s cfg %d: logico %dx%d bajo el minimo", p[i].nombre, cfgs[c], lw, lh);
            PRUEBA(iz.x == 0 && iz.x + iz.w == vi.x && vi.x + vi.w == de.x && de.x + de.w == lw,
                   "%s cfg %d: huecos o solapes en horizontal (%d %d %d)", p[i].nombre, cfgs[c], iz.w, vi.w, de.w);
            PRUEBA(iz.y == TOP_H && vi.y == TOP_H && de.y == TOP_H && vi.y + vi.h == inf.y && inf.y + inf.h == lh,
                   "%s cfg %d: huecos en vertical", p[i].nombre, cfgs[c]);
            PRUEBA(vi.w == lw - IZQ_W - DER_W, "%s cfg %d: la vista no se queda el ancho sobrante", p[i].nombre, cfgs[c]);
            /* lo que se ve de verdad: la vista en pixeles reales no puede pasarse de la pantalla */
            PRUEBA(vi.w * k4 / 4 <= p[i].w && vi.h * k4 / 4 <= p[i].h, "%s cfg %d: la vista se pasa de la pantalla", p[i].nombre, cfgs[c]);
            if (cfgs[c] == 0)
                printf("%-16s %4dx%-4d auto: %3d %%  logico %4dx%-4d  vista %4dx%-3d (real %4dx%-4d)  fuente 13 -> %2d px\n", p[i].nombre,
                       p[i].w, p[i].h, k4 * 25, lw, lh, vi.w, vi.h, vi.w * k4 / 4, vi.h * k4 / 4, layout_pt(k4, 13));
        }
    }
    /* el texto crece con la pantalla (automatica): 768 < 1080 < 1440 < 2160 */
    {
        static const int alturas[] = { 768, 1080, 1440, 2160 };
        for (i = 0; i < 4; i++) {
            int k4 = layout_escala(alturas[i] * 16 / 9, alturas[i], 0), pt = layout_pt(k4, 13);
            PRUEBA(pt > pt_prev, "la fuente no crece con la pantalla (%d: %d px)", alturas[i], pt);
            pt_prev = pt;
        }
    }
    /* el espacio extra va al mapa: la vista logica de 2560x1080 es mayor en ancho real que la de 1024x768 */
    {
        int k1 = layout_escala(1024, 768, 0), k2 = layout_escala(2560, 1080, 0), lw1, lh1, lw2, lh2;
        layout_logico(1024, 768, k1, &lw1, &lh1);
        layout_logico(2560, 1080, k2, &lw2, &lh2);
        vista_ancha_prev = (lw1 - IZQ_W - DER_W) * k1 / 4;
        PRUEBA((lw2 - IZQ_W - DER_W) * k2 / 4 > 2 * vista_ancha_prev, "el mapa de 2560x1080 no aprovecha el ancho extra");
        PRUEBA(lw2 * 9 > lh2 * 16 + 1, "el 21:9 no queda panoramico en logico (%dx%d)", lw2, lh2);
    }
    /* 1024x768 y las ventanas: a 100 %, como siempre (sin tamano logico) */
    PRUEBA(layout_escala(1024, 768, 0) == 4 && layout_escala(900, 600, 0) == 4, "la ventana pequena y 4:3 deben quedar al 100 %%");
    /* un ajuste que no cabe se rebaja */
    PRUEBA(layout_escala(1024, 768, 200) < 8, "200 %% en 1024x768 no cabe y debe rebajarse");
    printf(fallos ? "LAYOUT FALLOS %d\n" : "LAYOUT OK\n", fallos);
    return fallos != 0;
}
