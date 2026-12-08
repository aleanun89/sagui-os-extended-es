// SPDX-License-Identifier: GPL-3.0-only
/* depurar_arranque.h - interruptores para bisecar un cuelgue del arranque en una máquina real y el registro del
 * kernel guardado en disco durante el primer minuto (D514).
 *
 * /sistema/conf/acpi-depurar.conf (una clave por línea, «clave valor», # comentarios), leído una vez antes de
 * acpi_iniciar (la raíz y el fstab ya están montados):
 *   modo_acpi    si|no   pasar al modo ACPI para uACPI cuando el firmware deja SCI_EN = 0 (D514; si)
 *   uacpi        si|no   arrancar uACPI aunque la imagen lo lleve (si)
 *   uacpi_hasta  tablas|nombres|ec|ini|prt|bateria|wmi|portatil|todo   dónde se para la carga de uACPI (todo)
 *   prt          si|no   el enrutado PCI por _PRT tras los _INI (si)
 *   ec           si|no   el controlador embebido (si)
 *   i2c_hid      si|no   el panel táctil por I2C-HID (si)
 *   pit_parado   si|no   (prueba) tratar el PIT como parado tras el paso al modo ACPI: el tic de la CPU 0 por
 *                        su APIC local (no)
 *   registro     si|no   guardar el registro del kernel en /home/arranque-kernel.txt cada 2 s durante 60 s y
 *                        en cada paso de uACPI (no; si el fichero existe y no lo dice, si)
 *   d614_justo, d614_giro, d614_trozos   si|no   las tres piezas de la D614 (trava.h; si)
 * Sin el fichero todo es como siempre (y no se guarda nada). Se cambia desde un kernel que arranca (por SSH) y
 * vale para el siguiente arranque, también el de la ranura de prueba. */
#ifndef SAGUI_DEPURAR_ARRANQUE_H
#define SAGUI_DEPURAR_ARRANQUE_H
#include "tipos.h"

void depurar_arranque_ler(void);
bool depurar_arranque_sim(const char *clave, bool padrao);   /* «si»/«no» de la clave, o padrao */
const char *depurar_arranque_valor(const char *clave);        /* el texto, o NULL */
/* Un paso del arranque: al registro y, con «registro», el registro al disco ahora (puede tardar). */
void depurar_arranque_passo(const char *passo);
/* La tarea que guarda el registro cada 2 s durante 60 s (si «registro»). */
void depurar_arranque_iniciar_tarefa(void);

#endif
