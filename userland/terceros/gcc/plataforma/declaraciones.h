/* SPDX-License-Identifier: GPL-3.0-or-later */
/* declaraciones.h - los prototipos de lo de compat.c (D647), para compilar (no para el configure: con ellos
 * delante, sus pruebas «char f();» no compilarían). gcc.mk lo pone con -include solo al compilar patch y pkgconf. */
#ifndef SAGUI_GCC_DECLARACIONES_H
#define SAGUI_GCC_DECLARACIONES_H
#include <stddef.h>
const char *getprogname(void);
long pathconf(const char *ruta, int nome);
long fpathconf(int fd, int nome);
#include <sys/types.h>
gid_t getegid(void);
size_t mbstowcs(wchar_t *dst, const char *src, size_t n);
size_t wcstombs(char *dst, const wchar_t *src, size_t n);
int mbtowc(wchar_t *dst, const char *src, size_t n);
int wctomb(char *dst, wchar_t c);
int mblen(const char *s, size_t n);
#endif
