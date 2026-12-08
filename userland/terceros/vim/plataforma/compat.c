/* SPDX-License-Identifier: GPL-3.0-only */
/* compat.c - lo que Vim espera de su biblioteca de termcap y aquí no hay (D627). */
#include "vim.h"

/* Sin termcap del sistema (solo los incorporados), no hay «cambiar el tamaño de la terminal» (t_WS): no se llama. */
void term_set_winsize(int height, int width)
{
    (void)height;
    (void)width;
}
