// SPDX-License-Identifier: GPL-2.0-or-later
/* teclados.h - nombres y códigos de las distribuciones de teclado (D645), compartido por
 * `teclado`, Configuración e Instalar. Los valores son los TECLADO_* del ABI (0 = ES y 1 = ABNT2
 * siguen igual que siempre); el código corto es lo que se guarda en `teclado=` de la configuración.
 * Los textos salen en Latin-1 (-fexec-charset): el € no existe ahí, ver kernel/dispositivos/teclado.c. */
#ifndef SAGUI_TECLADOS_H
#define SAGUI_TECLADOS_H
#include "sagui.h"

typedef struct { int id; const char *codigo; const char *nome; const char *alias; } teclado_info_t;

/* alias: nombres alternativos separados por comas (ca = catalán: mismo teclado que el español). */
static const teclado_info_t TECLADOS[TECLADO_N] = {
    { TECLADO_ES,     "es",      "Español (España)",                 "ca,esp,spanish" },
    { TECLADO_ABNT2,  "abnt2",   "Portugués de Brasil (ABNT2)",      "br,pt-br,ptbr" },
    { TECLADO_LA,     "la",      "Español de Latinoamérica",         "latam,es-la,latin" },
    { TECLADO_PT,     "pt",      "Portugués de Portugal",            "pt-pt" },
    { TECLADO_US,     "us",      "Inglés (EE. UU.)",                 "en,en-us" },
    { TECLADO_USINTL, "us-intl", "Inglés (EE. UU., internacional)",  "usintl,us-int,intl" },
    { TECLADO_UK,     "uk",      "Inglés (Reino Unido)",             "gb,en-gb" },
    { TECLADO_FR,     "fr",      "Francés (AZERTY)",                 "azerty,fr-fr" },
    { TECLADO_DE,     "de",      "Alemán (QWERTZ)",                  "qwertz,de-de" },
    { TECLADO_IT,     "it",      "Italiano",                         "it-it" },
};

/* Distribución por su código o un alias (sin distinguir mayúsculas); -1 si no existe. */
__attribute__((unused)) static int teclado_por_nome(const char *n)
{
    char m[16];
    int k = 0;
    for (; n[k] && k < 15; k++) m[k] = (n[k] >= 'A' && n[k] <= 'Z') ? (char)(n[k] + 32) : n[k];
    m[k] = 0;
    if (!n[0] || n[k]) return -1;
    for (int i = 0; i < TECLADO_N; i++) {
        if (compara_texto(m, TECLADOS[i].codigo) == 0) return TECLADOS[i].id;
        const char *a = TECLADOS[i].alias;
        while (*a) {
            const char *f = a;
            int l = 0;
            while (f[l] && f[l] != ',') l++;
            if ((int)tam_texto(m) == l && compara_texto_n(m, a, (size_t)l) == 0) return TECLADOS[i].id;
            a += l;
            if (*a == ',') a++;
        }
    }
    return -1;
}

__attribute__((unused)) static const char *teclado_codigo(int id) { return id >= 0 && id < TECLADO_N ? TECLADOS[id].codigo : "es"; }

#endif
