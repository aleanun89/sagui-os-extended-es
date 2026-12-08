/* wchar.h - mínimo para miniaudio en SaguiOS (D639): la libc del sistema no trae <wchar.h>. miniaudio solo lo pide para el
 * nombre de los dispositivos de algunos backends, que aquí están desactivados; basta con los tipos y declaraciones. */
#ifndef SAGUIOS_RAYLIB_WCHAR_H
#define SAGUIOS_RAYLIB_WCHAR_H
#include <stddef.h>
typedef struct { int __n; } mbstate_t;
size_t wcslen(const wchar_t *s);
size_t wcsrtombs(char *dst, const wchar_t **src, size_t len, mbstate_t *ps);
#endif
