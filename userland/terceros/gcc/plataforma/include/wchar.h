/* SPDX-License-Identifier: GPL-3.0-or-later */
/* wchar.h - lo mínimo de <wchar.h> para las binutils (D647): la libc común no tiene caracteres anchos.
 * Solo los tipos (la lectura de recursos PE de bfd, peXXigen.c, compara nombres UTF-16 con towlower). No va en
 * la libc: solo lo ve lo que compila cruzado.sh (plataforma/include, con -idirafter). */
#ifndef SAGUI_GCC_WCHAR_H
#define SAGUI_GCC_WCHAR_H
#include <stddef.h>
#ifndef WEOF
typedef unsigned int wint_t;
#define WEOF ((wint_t)-1)
#endif
#endif
