// SPDX-License-Identifier: GPL-3.0-only
/* i2c_hid.h - paneles táctiles (y otros HID) por I2C en los portátiles desde ~2017 (D514): el
 * dispositivo PNP0C50 de ACPI, el controlador I2C DesignWare del LPSS de Intel (PCI 0:15.x) y el
 * protocolo HID over I2C. */
#ifndef SAGUI_I2C_HID_H
#define SAGUI_I2C_HID_H
#include "tipos.h"

/* Desde la tarea de uACPI, después de los _INI: busca los PNP0C50, lee su _CRS y su _DSM, enciende el
 * controlador (_PS0) y, si hay alguno usable, crea la tarea «i2c-hid» que hace el resto. */
void i2c_hid_acpi(void);

/* Estado para el registro y la configuración (texto corto). */
const char *i2c_hid_estado(void);

#endif
