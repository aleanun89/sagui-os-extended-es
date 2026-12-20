/* sdl2_rwops.c - SDL_RWops de ficheros (stdio) y de memoria (D374). */
#include "SDL_rwops.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { Uint8 *base, *aqui, *fin; } mem_t;

static Sint64 f_size(SDL_RWops *c) { FILE *f = c->hidden.unknown.data1; long p = ftell(f); fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, p, SEEK_SET); return n; }
static Sint64 f_seek(SDL_RWops *c, Sint64 o, int w) { FILE *f = c->hidden.unknown.data1; if (fseek(f, (long)o, w == RW_SEEK_SET ? SEEK_SET : w == RW_SEEK_CUR ? SEEK_CUR : SEEK_END)) return -1; return ftell(f); }
static size_t f_read(SDL_RWops *c, void *p, size_t s, size_t n) { return fread(p, s, n, c->hidden.unknown.data1); }
static size_t f_write(SDL_RWops *c, const void *p, size_t s, size_t n) { return fwrite(p, s, n, c->hidden.unknown.data1); }
static int f_close(SDL_RWops *c) { int r = fclose(c->hidden.unknown.data1); SDL_FreeRW(c); return r; }

static Sint64 m_size(SDL_RWops *c) { mem_t *m = c->hidden.unknown.data1; return m->fin - m->base; }
static Sint64 m_seek(SDL_RWops *c, Sint64 o, int w)
{
    mem_t *m = c->hidden.unknown.data1;
    Uint8 *p = w == RW_SEEK_SET ? m->base + o : w == RW_SEEK_CUR ? m->aqui + o : m->fin + o;
    if (p < m->base || p > m->fin) return -1;
    m->aqui = p;
    return m->aqui - m->base;
}
static size_t m_read(SDL_RWops *c, void *p, size_t s, size_t n)
{
    mem_t *m = c->hidden.unknown.data1;
    if (!s) return 0;
    size_t disp = (size_t)(m->fin - m->aqui) / s;
    if (n > disp) n = disp;
    memcpy(p, m->aqui, n * s);
    m->aqui += n * s;
    return n;
}
static size_t m_write(SDL_RWops *c, const void *p, size_t s, size_t n)
{
    mem_t *m = c->hidden.unknown.data1;
    if (!s) return 0;
    size_t disp = (size_t)(m->fin - m->aqui) / s;
    if (n > disp) n = disp;
    memcpy(m->aqui, p, n * s);
    m->aqui += n * s;
    return n;
}
static int m_close(SDL_RWops *c) { free(c->hidden.unknown.data1); SDL_FreeRW(c); return 0; }

SDL_RWops *SDL_AllocRW(void) { return calloc(1, sizeof(SDL_RWops)); }
void SDL_FreeRW(SDL_RWops *a) { free(a); }

SDL_RWops *SDL_RWFromFile(const char *file, const char *mode)
{
    FILE *f = fopen(file, mode);
    if (!f) { SDL_SetError("no se puede abrir %s", file); return NULL; }
    SDL_RWops *c = SDL_AllocRW();
    if (!c) { fclose(f); return NULL; }
    c->type = SDL_RWOPS_STDFILE;
    c->size = f_size; c->seek = f_seek; c->read = f_read; c->write = f_write; c->close = f_close;
    c->hidden.unknown.data1 = f;
    return c;
}

SDL_RWops *SDL_RWFromMem(void *mem, int size)
{
    SDL_RWops *c = SDL_AllocRW();
    mem_t *m = malloc(sizeof *m);
    if (!c || !m) { free(c); free(m); return NULL; }
    m->base = m->aqui = mem; m->fin = m->base + size;
    c->type = SDL_RWOPS_MEMORY;
    c->size = m_size; c->seek = m_seek; c->read = m_read; c->write = m_write; c->close = m_close;
    c->hidden.unknown.data1 = m;
    return c;
}
SDL_RWops *SDL_RWFromConstMem(const void *mem, int size) { return SDL_RWFromMem((void *)mem, size); }

Sint64 SDL_RWsize(SDL_RWops *c) { return c->size(c); }
Sint64 SDL_RWseek(SDL_RWops *c, Sint64 o, int w) { return c->seek(c, o, w); }
Sint64 SDL_RWtell(SDL_RWops *c) { return c->seek(c, 0, RW_SEEK_CUR); }
size_t SDL_RWread(SDL_RWops *c, void *p, size_t s, size_t n) { return c->read(c, p, s, n); }
size_t SDL_RWwrite(SDL_RWops *c, const void *p, size_t s, size_t n) { return c->write(c, p, s, n); }
int SDL_RWclose(SDL_RWops *c) { return c->close(c); }

void *SDL_LoadFile_RW(SDL_RWops *src, size_t *n, int cerrar)
{
    size_t cap = 65536, len = 0;
    unsigned char *b = malloc(cap);
    while (b) {
        size_t r = src->read(src, b + len, 1, cap - len);
        len += r;
        if (len < cap) break;
        cap *= 2;
        unsigned char *nb = realloc(b, cap);
        if (!nb) { free(b); b = NULL; }
        else b = nb;
    }
    if (cerrar) src->close(src);
    if (n) *n = len;
    return b;
}

/* Enteros con orden de bytes (D671). */
static int ler_n(SDL_RWops *c, Uint8 *b, int n) { return c && SDL_RWread(c, b, 1, (size_t)n) == (size_t)n; }
Uint8 SDL_ReadU8(SDL_RWops *c) { Uint8 b[1] = { 0 }; ler_n(c, b, 1); return b[0]; }
Uint16 SDL_ReadLE16(SDL_RWops *c) { Uint8 b[2] = { 0 }; ler_n(c, b, 2); return (Uint16)(b[0] | (b[1] << 8)); }
Uint16 SDL_ReadBE16(SDL_RWops *c) { Uint8 b[2] = { 0 }; ler_n(c, b, 2); return (Uint16)(b[1] | (b[0] << 8)); }
Uint32 SDL_ReadLE32(SDL_RWops *c) { Uint8 b[4] = { 0 }; ler_n(c, b, 4); return b[0] | (b[1] << 8) | (b[2] << 16) | ((Uint32)b[3] << 24); }
Uint32 SDL_ReadBE32(SDL_RWops *c) { Uint8 b[4] = { 0 }; ler_n(c, b, 4); return b[3] | (b[2] << 8) | (b[1] << 16) | ((Uint32)b[0] << 24); }
Uint64 SDL_ReadLE64(SDL_RWops *c) { Uint64 lo = SDL_ReadLE32(c); return lo | ((Uint64)SDL_ReadLE32(c) << 32); }
Uint64 SDL_ReadBE64(SDL_RWops *c) { Uint64 hi = SDL_ReadBE32(c); return (hi << 32) | SDL_ReadBE32(c); }
static size_t escr_n(SDL_RWops *c, const Uint8 *b, int n) { return c && SDL_RWwrite(c, b, 1, (size_t)n) == (size_t)n; }
size_t SDL_WriteU8(SDL_RWops *c, Uint8 v) { return escr_n(c, &v, 1); }
size_t SDL_WriteLE16(SDL_RWops *c, Uint16 v) { Uint8 b[2] = { (Uint8)v, (Uint8)(v >> 8) }; return escr_n(c, b, 2); }
size_t SDL_WriteBE16(SDL_RWops *c, Uint16 v) { Uint8 b[2] = { (Uint8)(v >> 8), (Uint8)v }; return escr_n(c, b, 2); }
size_t SDL_WriteLE32(SDL_RWops *c, Uint32 v) { Uint8 b[4] = { (Uint8)v, (Uint8)(v >> 8), (Uint8)(v >> 16), (Uint8)(v >> 24) }; return escr_n(c, b, 4); }
size_t SDL_WriteBE32(SDL_RWops *c, Uint32 v) { Uint8 b[4] = { (Uint8)(v >> 24), (Uint8)(v >> 16), (Uint8)(v >> 8), (Uint8)v }; return escr_n(c, b, 4); }
size_t SDL_WriteLE64(SDL_RWops *c, Uint64 v) { return SDL_WriteLE32(c, (Uint32)v) && SDL_WriteLE32(c, (Uint32)(v >> 32)); }
size_t SDL_WriteBE64(SDL_RWops *c, Uint64 v) { return SDL_WriteBE32(c, (Uint32)(v >> 32)) && SDL_WriteBE32(c, (Uint32)v); }

/* BMP sin comprimir (BI_RGB) de 8 (con paleta), 24 o 32 bits, de abajo arriba o de arriba abajo, a una
 * superficie de 32 bits (SDL_PIXELFORMAT_RGB888: B, G, R, X en memoria) (D671). */
SDL_Surface *SDL_LoadBMP_RW(SDL_RWops *src, int freesrc)
{
    SDL_Surface *s = NULL;
    Uint8 *d = NULL;
    size_t n = 0;
    if (!src) { SDL_SetError("SDL_LoadBMP_RW: sin flujo"); return NULL; }
    d = SDL_LoadFile_RW(src, &n, freesrc);
    if (!d || n < 54 || d[0] != 'B' || d[1] != 'M') { SDL_SetError("no es un BMP"); goto fim; }
    Uint32 desl = d[10] | (d[11] << 8) | (d[12] << 16) | ((Uint32)d[13] << 24);
    Uint32 tamcab = d[14] | (d[15] << 8) | (d[16] << 16) | ((Uint32)d[17] << 24);
    Sint32 l = (Sint32)(d[18] | (d[19] << 8) | (d[20] << 16) | ((Uint32)d[21] << 24));
    Sint32 a = (Sint32)(d[22] | (d[23] << 8) | (d[24] << 16) | ((Uint32)d[25] << 24));
    int bits = d[28] | (d[29] << 8);
    Uint32 comp = d[30] | (d[31] << 8) | (d[32] << 16) | ((Uint32)d[33] << 24);
    int deCima = a < 0;
    if (deCima) a = -a;
    if (l <= 0 || a <= 0 || l > 16384 || a > 16384 || (comp != 0 && !(comp == 3 && bits == 32)) ||
        (bits != 8 && bits != 24 && bits != 32)) { SDL_SetError("BMP no soportado"); goto fim; }
    size_t linha = (((size_t)l * bits + 31) / 32) * 4;
    if (desl > n || linha * (size_t)a > n - desl) { SDL_SetError("BMP cortado"); goto fim; }
    const Uint8 *pal = d + 14 + tamcab;
    s = SDL_CreateRGBSurface(0, l, a, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0);
    if (!s) goto fim;
    for (Sint32 y = 0; y < a; y++) {
        const Uint8 *o = d + desl + linha * (size_t)(deCima ? y : a - 1 - y);
        Uint8 *q = (Uint8 *)s->pixels + (size_t)y * (size_t)s->pitch;
        for (Sint32 x = 0; x < l; x++, q += 4) {
            if (bits == 8) {
                const Uint8 *c = pal + 4 * o[x];
                if (c + 3 > d + n) { q[0] = q[1] = q[2] = 0; }
                else { q[0] = c[0]; q[1] = c[1]; q[2] = c[2]; }
            } else {
                const Uint8 *c = o + (size_t)x * (size_t)(bits / 8);
                q[0] = c[0]; q[1] = c[1]; q[2] = c[2];
            }
            q[3] = 0xFF;
        }
    }
fim:
    free(d);
    return s;
}
