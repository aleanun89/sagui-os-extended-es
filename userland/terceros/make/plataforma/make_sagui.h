/* SPDX-License-Identifier: GPL-3.0-only */
/* make_sagui.h - adaptación para compilar GNU make con la libc de SaguiOS (se incluye con -include).
 * SaguiOS no tiene bloqueos de ficheros con fcntl: --output-sync (-O) funciona sin ellos, porque la
 * salida de cada receta se junta en un fichero temporal y se vuelca de una vez (osync_acquire/release
 * no hacen nada). */
#ifndef MAKE_SAGUI_H
#define MAKE_SAGUI_H
#include <sys/types.h>
#include <fcntl.h>
/* D648: la libc ya tiene struct flock y F_*, pero contesta ENOSYS a F_SETLKW y make -O avisaría en cada receta. Con un
 * número que fcntl no conoce no se queja, y -O sigue como siempre (sin bloqueo entre varios make). */
#undef F_SETLKW
#define F_SETLKW 1000
#define fcntl_bloqueo(fd, op, fl) (0)
/* GCC 14 y 15: declarar una función sin prototipo es un error (D464). compat.c las implementa. */
#include <stddef.h>
void *mempcpy(void *d, const void *s, size_t n);
char *getlogin(void);
#endif
