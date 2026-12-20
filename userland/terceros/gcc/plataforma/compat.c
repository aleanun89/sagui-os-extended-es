/* SPDX-License-Identifier: GPL-3.0-or-later */
/* compat.c - lo de sagui_gcc.h (D647): lo que las binutils y GCC piden y la libc común no tiene. */
#include <limits.h>
#include <errno.h>
#include <stddef.h>

long pathconf(const char *ruta, int nome)
{
    (void)ruta;
    switch (nome) {
    case _PC_LINK_MAX:  return 1;
    case _PC_MAX_CANON:
    case _PC_MAX_INPUT: return 255;
    case _PC_NAME_MAX:  return NAME_MAX;
    case _PC_PATH_MAX:  return PATH_MAX;
    case _PC_PIPE_BUF:  return 4096;
    }
    errno = EINVAL;
    return -1;
}

long fpathconf(int fd, int nome)
{
    (void)fd;
    return pathconf("/", nome);
}

/* ---- multibyte: un byte = un carácter ---- */

size_t mbstowcs(wchar_t *dst, const char *src, size_t n)
{
    size_t i = 0;
    if (!dst) {
        while (src[i]) i++;
        return i;
    }
    for (; i < n; i++) {
        dst[i] = (unsigned char)src[i];
        if (!src[i]) return i;
    }
    return n;
}

size_t wcstombs(char *dst, const wchar_t *src, size_t n)
{
    size_t i = 0;
    if (!dst) {
        while (src[i]) i++;
        return i;
    }
    for (; i < n; i++) {
        if ((unsigned)src[i] > 0xFF) { errno = EILSEQ; return (size_t)-1; }
        dst[i] = (char)src[i];
        if (!src[i]) return i;
    }
    return n;
}

int mbtowc(wchar_t *dst, const char *src, size_t n)
{
    if (!src) return 0;
    if (n == 0) return -1;
    if (dst) *dst = (unsigned char)*src;
    return *src ? 1 : 0;
}

int wctomb(char *dst, wchar_t c)
{
    if (!dst) return 0;
    if ((unsigned)c > 0xFF) { errno = EILSEQ; return -1; }
    *dst = (char)c;
    return 1;
}

int mblen(const char *s, size_t n)
{
    if (!s) return 0;
    if (n == 0) return -1;
    return *s ? 1 : 0;
}

/* ---- getprogname: argv[0] (inicio.asm lo guarda en __argv_inicial) sin la carpeta ---- */
extern char **__argv_inicial;

const char *getprogname(void)
{
    const char *n = (__argv_inicial && __argv_inicial[0]) ? __argv_inicial[0] : "programa";
    const char *b = n;
    for (const char *p = n; *p; p++)
        if (*p == '/') b = p + 1;
    return b;
}

/* ---- getegid: el SaguiOS no separa el grupo efectivo del real ---- */
#include <unistd.h>
gid_t getegid(void)
{
    return getgid();
}

/* Para la libarchive de CMake (D648). */
size_t wcslen(const wchar_t *s)
{
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

wchar_t *wcschr(const wchar_t *s, wchar_t c)
{
    for (; *s != c; s++) if (!*s) return NULL;
    return (wchar_t *)s;
}
