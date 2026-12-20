/* layout.c
 *
 * Micropolis para SaguiOS (D674c) -- la escala de la interfaz y el reparto de la pantalla (ver layout.h).
 */

#include "layout.h"

void layout_logico(int pw, int ph, int k4, int *lw, int *lh)
{
    if (k4 < 4) k4 = 4;
    *lw = pw * 4 / k4;
    *lh = ph * 4 / k4;
}

int layout_escala(int pw, int ph, int cfg)
{
    int k4;
    if (cfg == 100) k4 = 4;
    else if (cfg == 125) k4 = 5;
    else if (cfg == 150) k4 = 6;
    else if (cfg == 200) k4 = 8;
    else k4 = (ph * 4 + 360) / 720;      /* automática: k = alto / 720, al cuarto más cercano */
    if (k4 < 4) k4 = 4;
    if (k4 > 12) k4 = 12;
    /* que quepa la interfaz: el tamaño lógico no baja del mínimo */
    while (k4 > 4 && (pw * 4 / k4 < LAYOUT_MIN_W || ph * 4 / k4 < LAYOUT_MIN_H)) k4--;
    return k4;
}

int layout_pt(int k4, int pt)
{
    if (k4 < 4) k4 = 4;
    return (pt * k4 + 2) / 4;
}

void layout_zonas(int lw, int lh, int top_h, int bot_h, int iw, int dw,
                  LayoutRect *izq, LayoutRect *der, LayoutRect *vista, LayoutRect *inf)
{
    int alto = lh - top_h - bot_h;
    if (iw > lw / 3) iw = lw / 3;
    *izq = (LayoutRect){ 0, top_h, iw, alto };
    *der = (LayoutRect){ lw - dw, top_h, dw, alto };
    *vista = (LayoutRect){ iw, top_h, lw - iw - dw, alto };
    *inf = (LayoutRect){ 0, lh - bot_h, lw, bot_h };
}
