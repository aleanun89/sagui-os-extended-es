// SPDX-License-Identifier: GPL-2.0-or-later
/* tareas_freq.h - el texto de frecuencia de cada núcleo lógico del Administrador de tareas (D636).
 *
 * Función pura (sin llamadas al sistema) para poder probarla en el anfitrión con gcc -DSAGUI_HOST.
 * Antes el texto salía solo del estado P (nombre y frecuencia nominal del estado) y se perdía si el estado no
 * se podía leer; en AMD (familia 15h, Carrizo) el hardware sube por encima de P0 con el boost y la
 * frecuencia que importa es la efectiva (APERF/MPERF) que ya calcula el kernel (D613, real_khz). */
#ifndef TAREAS_FREQ_H
#define TAREAS_FREQ_H

#ifdef SAGUI_HOST
#include <stdio.h>
#include <string.h>
#define tf_formatar snprintf
#else
#define tf_formatar formatar_texto
#endif

/* Texto de una CPU: «P0 2607 MHz turbo», «P2 1200 MHz», «2498 MHz»... "" si no hay nada que decir.
 *   nome     nombre del estado P (NULL = no se pudo leer)
 *   khz      frecuencia nominal del estado (0 = n/d)
 *   real_khz frecuencia efectiva con APERF/MPERF (0 = n/d): si existe, manda sobre la del estado
 *   nominal  la frecuencia sin turbo (P0 o el TSC; 0 = n/d): por encima (más de un 5 %) se añade «turbo» */
static inline void tareas_freq_texto(const char *nome, unsigned khz, unsigned real_khz, unsigned nominal, char *b, int max)
{
    b[0] = 0;
    unsigned f = real_khz ? real_khz : khz;
    if (!nome && !f) return;
    int n = 0;
    if (nome) n = tf_formatar(b, (unsigned)max, "%s", nome);
    if (f && n < max - 1) {
        n += tf_formatar(b + n, (unsigned)(max - n), "%s%u MHz", n ? " " : "", (f + 500) / 1000);
        if (real_khz && nominal && real_khz > nominal + nominal / 20 && n < max - 1)
            tf_formatar(b + n, (unsigned)(max - n), " turbo");
    }
}

#endif
