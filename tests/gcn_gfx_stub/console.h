/* SPDX-License-Identifier: GPL-2.0-or-later */
/* console.h de prueba (h623, D625): klog al registro de la prueba y snformatar = snprintf. */
#ifndef SAGUI_CONSOLE_H
#define SAGUI_CONSOLE_H
#include <stdio.h>
#include "tipos.h"
void klog(const char *fmt, ...);
#define snformatar snprintf
#endif
