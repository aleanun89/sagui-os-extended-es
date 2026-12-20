/* SPDX-License-Identifier: GPL-3.0-only */
/* mp_idioma.c
 *
 * Micropolis para SaguiOS (D670) -- búsqueda de las traducciones (mp_idioma.h). Las tablas (mp_idioma_tablas.c) son
 * pares español -> traducción ordenados por el texto en español: se busca por bisección. El último texto pedido se
 * recuerda, que la interfaz pide el mismo muchas veces seguidas en cada cuadro.
 */

#include "mp_idioma.h"

#include <string.h>

typedef struct MpTraduccion { const char *es, *tr; } MpTraduccion;

extern const MpTraduccion *const mp_idioma_tablas[MP_IDIOMA_N];
extern const int mp_idioma_tablas_n[MP_IDIOMA_N];

static int actual = MP_IDIOMA_ES;

static const char *const k_codigo[MP_IDIOMA_N] = { "es", "en", "pt", "fr", "it" };
static const char *const k_nombre[MP_IDIOMA_N] = { "Español", "English", "Português", "Français", "Italiano" };

const char *mp_tr(const char *es)
{
    static const char *ult_es, *ult_tr;
    static int ult_idioma = -1;
    const MpTraduccion *t;
    int lo, hi;

    if (es == NULL || actual == MP_IDIOMA_ES || !es[0]) return es;
    if (es == ult_es && ult_idioma == actual) return ult_tr;
    t = mp_idioma_tablas[actual];
    lo = 0;
    hi = mp_idioma_tablas_n[actual] - 1;
    while (lo <= hi) {
        int m = (lo + hi) / 2, c = strcmp(es, t[m].es);
        if (c == 0) {
            ult_es = es; ult_tr = t[m].tr; ult_idioma = actual;
            return t[m].tr;
        }
        if (c < 0) hi = m - 1;
        else lo = m + 1;
    }
    return es;
}

int mp_idioma_de_codigo(const char *c)
{
    int i;
    if (c == NULL) return -1;
    for (i = 0; i < MP_IDIOMA_N; i++) {
        /* «pt_BR», «fr_FR.UTF-8», «it-IT»: cuentan las dos primeras letras */
        if (!strncmp(c, k_codigo[i], 2) && (c[2] == 0 || c[2] == '_' || c[2] == '-' || c[2] == '.' || c[2] == '@')) return i;
    }
    return -1;
}

int mp_idioma_poner_codigo(const char *c)
{
    int i = mp_idioma_de_codigo(c);
    if (i >= 0) actual = i;
    return i;
}

void mp_idioma_poner(int i)
{
    if (i >= 0 && i < MP_IDIOMA_N) actual = i;
}

int mp_idioma_actual(void) { return actual; }

const char *mp_idioma_codigo(int i) { return (i >= 0 && i < MP_IDIOMA_N) ? k_codigo[i] : ""; }

const char *mp_idioma_nombre(int i) { return (i >= 0 && i < MP_IDIOMA_N) ? k_nombre[i] : ""; }
