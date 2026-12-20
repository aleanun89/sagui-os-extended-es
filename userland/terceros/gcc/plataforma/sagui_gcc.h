/* SPDX-License-Identifier: GPL-3.0-or-later */
/* sagui_gcc.h - lo que las binutils y GCC piden al sistema y la libc común no tiene (D647).
 *
 * cruzado.sh lo incluye delante de todo (-include) al compilar las binutils, GCC, patch y pkgconf para el
 * SaguiOS; las funciones están en compat.c. Va aparte de la libc a propósito: así la libc (y los configure de
 * los demás ports, que miran qué funciones hay) no cambia por esto.
 *
 * Aquí solo van macros, NUNCA prototipos de funciones: los configure prueban si existe una función declarándola
 * ellos con otro tipo («char f();») y, con el prototipo delante, la prueba no compila y la dan por ausente. Las
 * funciones de compat.c (pathconf, mbstowcs, wcstombs, mbtowc, wctomb, mblen, getprogname, getegid) las encuentran por el
 * enlace y las declaran ellos (o el C las usa sin declarar, con aviso).
 */
#ifndef SAGUI_GCC_H
#define SAGUI_GCC_H

/* pathconf: el SaguiOS no tiene límites por sistema de ficheros; se dan los de <limits.h>. */
#ifndef _PC_PATH_MAX
#define _PC_LINK_MAX     0
#define _PC_MAX_CANON    1
#define _PC_MAX_INPUT    2
#define _PC_NAME_MAX     3
#define _PC_PATH_MAX     4
#define _PC_PIPE_BUF     5
#endif

/* Los PRI de <inttypes.h> que faltan en la libc común (los de 64 bits en octal, los X de 8/16 y PTR/MAX). */
#ifndef PRIo8
#define PRIo8 "o"
#endif
#ifndef PRIo16
#define PRIo16 "o"
#endif
#ifndef PRIo64
#define PRIo64 "llo"
#endif
#ifndef PRIX8
#define PRIX8 "X"
#endif
#ifndef PRIX16
#define PRIX16 "X"
#endif
#ifndef PRIoPTR
#define PRIoPTR "o"
#endif
#ifndef PRIXPTR
#define PRIXPTR "X"
#endif
#ifndef PRIiMAX
#define PRIiMAX "lli"
#endif
#ifndef PRIoMAX
#define PRIoMAX "llo"
#endif
#ifndef PRIXMAX
#define PRIXMAX "llX"
#endif

#endif
