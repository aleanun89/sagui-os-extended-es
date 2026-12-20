/* SPDX-License-Identifier: GPL-3.0-or-later */
/* stdint.h - para el C++ completo (D671): la libc común no trae stdint.h y usa el de GCC en modo
 * «freestanding»; la libstdc++ se compila «hosted» y el stdint.h de GCC haría #include_next de uno
 * de la libc. Este, solo en el camino de la libstdc++, va directo a las definiciones de GCC. */
#ifndef SAGUI_STDCXX_STDINT_H
#define SAGUI_STDCXX_STDINT_H
#if defined __cplusplus && __cplusplus >= 201103L
# undef __STDC_LIMIT_MACROS
# define __STDC_LIMIT_MACROS
# undef __STDC_CONSTANT_MACROS
# define __STDC_CONSTANT_MACROS
#endif
#include <stdint-gcc.h>
#endif
