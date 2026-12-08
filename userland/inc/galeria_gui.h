// SPDX-License-Identifier: GPL-3.0-or-later
/* galeria_gui.h - el selector de la galería (formas, iconos e ilustraciones) como diálogo modal (D538).
 *
 * Lo usa Quati (Insertar > Formas, Iconos e Imágenes prediseñadas). Un buscador, el selector de biblioteca y una rejilla de
 * miniaturas con barra de desplazamiento; doble clic, Intro o «Insertar» aceptan. */
#ifndef SAGUI_GALERIA_GUI_H
#define SAGUI_GALERIA_GUI_H
#include "gui.h"
#include "galeria.h"

/* bibs: identificadores de las bibliotecas que se ofrecen (separados por comas, p. ej. "formas,flujo,uml"); NULL = todas.
 * rel y lin: colores con que se dibujan las miniaturas. Devuelve true y deja «biblioteca:id» en id si se eligió algo. */
bool gal_dialogo(const char *titulo, const char *bibs, uint32_t rel, uint32_t lin, char *id, int max);
#endif
