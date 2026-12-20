/* SPDX-License-Identifier: GPL-3.0-or-later */
/* stdio.h - la <stdio.h> de la libc común con la guarda de la de glibc (D647).
 * GMP y MPFR declaran sus funciones con FILE solo si ven la guarda de alguna libc conocida (_STDIO_H de glibc);
 * la nuestra es NS_STDIO_H. Solo lo ve lo que compila cruzado.sh (va delante de la libc, con -isystem). */
#include_next <stdio.h>
#ifndef _STDIO_H
#define _STDIO_H 1
#endif
