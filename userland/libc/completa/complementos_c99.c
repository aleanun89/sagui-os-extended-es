/* complementos_c99.c - lo de C99 fuera de <math.h> que faltaba en la libc común (D671).
 *
 * Parte de la libc común (userland/libc). Lo pide la libstdc++ (std::lldiv, std::vfscanf, std::imaxdiv,
 * std::quick_exit) y lo ve quien compila con SAGUI_LIBC_COMPLETA (las declaraciones de stdlib.h, stdio.h
 * e inttypes.h). Débiles, como el resto de lo añadido para ports.
 */
#define SAGUI_LIBC_COMPLETA 1
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <inttypes.h>
#include <string.h>

#define FRACA __attribute__((weak))

FRACA lldiv_t lldiv(long long a, long long b)
{
    lldiv_t r = { a / b, a % b };
    return r;
}

FRACA intmax_t imaxabs(intmax_t v) { return v < 0 ? -v : v; }

FRACA imaxdiv_t imaxdiv(intmax_t a, intmax_t b)
{
    imaxdiv_t r = { a / b, a % b };
    return r;
}

/* Como fscanf (es.c): una línea cada vez, analizada con vsscanf (basta para ficheros de texto y opciones). */
FRACA int vfscanf(FILE *f, const char *fmt, va_list ap)
{
    char linha[1024];
    if (!fgets(linha, sizeof linha, f)) return EOF;
    return vsscanf(linha, fmt, ap);
}

FRACA int vscanf(const char *fmt, va_list ap) { return vfscanf(stdin, fmt, ap); }

FRACA int scanf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vscanf(fmt, ap);
    va_end(ap);
    return r;
}

/* La posición de un FILE es su desplazamiento (no hay estado de conversión multibyte). */
FRACA int fgetpos(FILE *f, fpos_t *pos)
{
    long p = ftell(f);
    if (p < 0) return -1;
    *pos = p;
    return 0;
}

FRACA int fsetpos(FILE *f, const fpos_t *pos) { return fseek(f, (long)*pos, SEEK_SET); }

/* Solo el «locale» C: la clave de ordenación es la propia cadena (strcoll es strcmp, texto.c). */
FRACA size_t strxfrm(char *dst, const char *src, size_t n)
{
    size_t l = strlen(src);
    if (n > 0) {
        size_t c = l < n - 1 ? l : n - 1;
        memcpy(dst, src, c);
        dst[c] = 0;
    }
    return l;
}

/* quick_exit: las funciones de at_quick_exit en orden inverso y _Exit (sin destructores ni vaciar FILE). */
#define MAX_RAPIDAS 32
static void (*rapidas[MAX_RAPIDAS])(void);
static int n_rapidas;

FRACA int at_quick_exit(void (*f)(void))
{
    if (n_rapidas >= MAX_RAPIDAS) return -1;
    rapidas[n_rapidas++] = f;
    return 0;
}

FRACA void quick_exit(int codigo)
{
    while (n_rapidas > 0) rapidas[--n_rapidas]();
    _Exit(codigo);
}
