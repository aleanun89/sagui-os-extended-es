/* SPDX-License-Identifier: GPL-3.0-only */
/* mp_idioma.h
 *
 * Micropolis para SaguiOS (D670) -- idiomas de la interfaz: español (el original), inglés, portugués, francés e italiano.
 *
 * El texto en español del código es la clave: TR("texto") lo traduce en el momento y N_("texto") solo lo marca (tablas
 * estáticas, que se traducen al usarlas con TR(variable)). Las traducciones están en userland/terceros/micropolis/idiomas/
 * <idioma>.po y tools/micropolis_idiomas.py las convierte en src/ext/mp_idioma_tablas.c (va compilado dentro del programa:
 * así funciona igual en SaguiOS, en el PC y en Android, sin ficheros aparte). Lo que no está traducido sale en español.
 */

#ifndef MP_IDIOMA_H
#define MP_IDIOMA_H

#ifndef N_
#define N_(s) s   /* la misma que la de sagui.h */
#endif
#define TR(s) mp_tr(s)

enum { MP_IDIOMA_ES, MP_IDIOMA_EN, MP_IDIOMA_PT, MP_IDIOMA_FR, MP_IDIOMA_IT, MP_IDIOMA_N };

/** El texto en el idioma actual (el mismo puntero si es español o si falta la traducción). */
const char *mp_tr(const char *es);

/** Cambia el idioma: «es», «en», «pt», «pt_BR», «fr», «it», o «en_US.UTF-8» y parecidos. Devuelve el índice o -1. */
int mp_idioma_poner_codigo(const char *codigo);
void mp_idioma_poner(int i);
int mp_idioma_actual(void);
const char *mp_idioma_codigo(int i);      /**< «es», «en», «pt», «fr», «it» */
const char *mp_idioma_nombre(int i);      /**< el nombre del idioma en ese idioma: «Español», «English»... */

/** Índice de un código de idioma («fr_FR.UTF-8» da francés) o -1 si no es ninguno de los cinco. */
int mp_idioma_de_codigo(const char *codigo);

#endif /* MP_IDIOMA_H */
