/* SPDX-License-Identifier: GPL-3.0-only */
/* Prueba de unidad del cristal (D662): kernel/gui/cristal.c en el anfitrión, con lo de detrás inventado (un tablero de
 * 8x8 blanco y negro). Rectángulos en los bordes y fuera de la pantalla, en 1366x768, 1024x768, 1360x768 y 801x601, con los
 * tres desenfoques y la caché; compilada con ASan/UBSan no puede salirse de nada. El tablero desenfocado tiene que quedar gris.
 *   gcc -fsanitize=address,undefined -fno-builtin -I kernel/inc tests/cristal_unidad.c kernel/gui/cristal.c kernel/gui/desenho.c */
#include "cristal.h"
#include "aparencia.h"
void *malloc(unsigned long); void free(void *); int printf(const char *, ...);
void *memcpy(void *d, const void *s, size_t n) { char *a = d; const char *b = s; while (n--) *a++ = *b++; return d; }
void *memset(void *d, int v, size_t n) { char *a = d; while (n--) *a++ = (char)v; return d; }
static esquema_t q;
const esquema_t *esquema(void) { return &q; }
void *kmalloc(size_t n) { return malloc(n); }
void kfree(void *p) { free(p); }
static int W = 1366, H = 768;
void janelas_compor_abaixo(int abaixo, uint32_t *dst, int bx, int by, int bw, int bh)
{
    (void)abaixo;
    if (bx < 0 || by < 0 || bx + bw > W || by + bh > H) { printf("FALLO bloque fuera %d %d %d %d\n", bx, by, bw, bh); }
    for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) dst[y * bw + x] = ((x + bx) / 8 + (y + by) / 8) & 1 ? 0xFFFFFF : 0x000000;
}
uint32_t janelas_chave_abaixo(int a, int b, int c, int d, int e) { return (uint32_t)(a ^ b ^ c ^ d ^ e); }
int janelas_qtd_ordem(void) { return 0; }
uint32_t area_fundo_versao(void) { return 1; }
const uint32_t *area_fundo_px(int *l, int *a) { *l = W; *a = H; return 0; }
int main(void)
{
    esq_cristal(&q, 0x0B7A3E);
    static const int res[][2] = { { 1366, 768 }, { 1024, 768 }, { 1360, 768 }, { 801, 601 } };
    int fallos = 0;
    for (int r = 0; r < 4; r++) {
        W = res[r][0]; H = res[r][1];
        uint32_t *px = malloc((unsigned long)W * H * 4);
        superficie_t s;
        sup_iniciar(&s, px, W, H);
        for (int d = 1; d <= 3; d++) {
            q.desenfoque = (uint32_t)d;
            q.versao++;
            const int ret[8][4] = { { -50, -10, 400, 24 }, { W - 100, H - 10, 400, 24 }, { 0, 0, W, 32 }, { 0, H - 32, W, 32 },
                                          { 10, 10, 1, 1 }, { W - 1, H - 1, 5, 5 }, { -500, 100, 300, 24 }, { 300, 200, 641, 24 } };
            for (int i = 0; i < 8; i++) {
                cristal_tinte_t t = { 0x0B7A3E, 150, 120, 6 };
                sup_recorte(&s, 0, 0, 0, 0);
                cristal_pintar(&s, i, 1, ret[i][0], ret[i][1], ret[i][2], ret[i][3], 0, &t);
                cristal_pintar(&s, i, 1, ret[i][0], ret[i][1], ret[i][2], ret[i][3], 0, &t);   /* de la caché */
                cristal_misturar(&s, ret[i][0], ret[i][1], ret[i][2], ret[i][3], 0xFF0000, 100);
            }
        }
        /* el desenfoque de un tablero blanco y negro de 8x8: dentro de una franja, todo gris medio (ni negro ni blanco) */
        q.desenfoque = 2; q.versao++;
        cristal_tinte_t t0 = { 0, 0, 0, 0 };
        sup_recorte(&s, 0, 0, 0, 0);
        cristal_pintar(&s, 9 % CRISTAL_HUECOS, 7, 200, 300, 400, 24, 0, &t0);
        int mn = 255, mx = 0;
        for (int x = 210; x < 590; x++) { int v = (int)(px[310 * W + x] & 255); if (v < mn) mn = v; if (v > mx) mx = v; }
        printf("%dx%d tablero desenfocado: min %d max %d\n", W, H, mn, mx);
        if (mn < 60 || mx > 195) fallos++;
        free(px);
    }
    uint32_t a, b;
    cristal_contadores(&a, &b);
    printf("rehechos %u cache %u fallos %d\n", a, b, fallos);
    return fallos != 0 || b == 0;
}
void rapido_preencher32(uint32_t *d, uint32_t c, size_t n) { while (n--) *d++ = c; }
void rapido_copiar(void *d, const void *s, size_t n) { memcpy(d, s, n); }
const unsigned char fonte_sagui[256][16];
bool arte_cor(char l, uint32_t *c) { (void)l; *c = 0; return false; }
