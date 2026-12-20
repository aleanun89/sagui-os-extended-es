// SPDX-License-Identifier: GPL-2.0-or-later
/* imagem_sse2.c - rutas SSE2 de los decodificadores de imagen (D684).
 *
 * Este fichero se compila con -msse2 (regla propia del Makefile), pero el resto de libsagui no: sus
 * funciones solo se llaman cuando cpu_tem_sse2() dice que la CPU las tiene y imagem_simd_ativo() no
 * las ha apagado (la prueba h682 y «imgbench --escalar» las apagan para comparar). Cada función da
 * EXACTAMENTE los mismos resultados que la escalar del mismo nombre sin «_sse2»: las pruebas
 * comparan píxel a píxel. Las entradas que no caben en 16 bits (que en un JPEG válido no ocurren)
 * se rechazan devolviendo false y quien llama usa la ruta escalar.
 *
 * Sin <emmintrin.h> de verdad: trae mm_malloc.h y este con <stdlib.h>, que aquí no existe; con la
 * guarda de abajo vale. */
#define _MM_MALLOC_H_INCLUDED
#include <emmintrin.h>
#include "imagem.h"

extern const int16_t imagem_idct_cos[8][8];

/* true si cada int32 de v cabe en int16 con signo. */
static inline int cabe16(__m128i v)
{
    __m128i e = _mm_srai_epi32(_mm_slli_epi32(v, 16), 16);
    return _mm_movemask_epi8(_mm_cmpeq_epi32(e, v)) == 0xFFFF;
}

/* IDCT entera de imagem_idct() de un bloque 8x8 + «meio» (el DC/8 + 128) y recorte a 0..255, a dst
 * (paso en int32). false: algún coeficiente o intermedio no cabe en 16 bits (no se ha escrito nada). */
bool imagem_idct_amostra_sse2(const int32_t *coef, int32_t meio, int32_t *dst, int passo)
{
    __m128i fil[8], lo[4], hi[4], P[8];
    int ok = 1;
    for (int v = 0; v < 8; v++) {
        __m128i a = _mm_loadu_si128((const __m128i *)(coef + v * 8));
        __m128i b = _mm_loadu_si128((const __m128i *)(coef + v * 8 + 4));
        ok &= cabe16(a) & cabe16(b);
        fil[v] = _mm_packs_epi32(a, b);   /* coef[v][u], u = 0..7 */
    }
    if (!ok) return false;
    for (int k = 0; k < 4; k++) {   /* parejas de filas (2k, 2k+1) intercaladas: para pmaddwd */
        lo[k] = _mm_unpacklo_epi16(fil[2 * k], fil[2 * k + 1]);
        hi[k] = _mm_unpackhi_epi16(fil[2 * k], fil[2 * k + 1]);
    }
    /* Columnas: p[y][u] = (suma_v coef[v][u] * cos[v][y]) >> 12, con la suma en 32 bits (como la escalar). */
    for (int y = 0; y < 8; y++) {
        __m128i sl = _mm_setzero_si128(), sh = _mm_setzero_si128();
        for (int k = 0; k < 4; k++) {
            __m128i c = _mm_set1_epi32((int)(((uint32_t)(uint16_t)imagem_idct_cos[2 * k + 1][y] << 16) |
                                            (uint16_t)imagem_idct_cos[2 * k][y]));
            sl = _mm_add_epi32(sl, _mm_madd_epi16(lo[k], c));
            sh = _mm_add_epi32(sh, _mm_madd_epi16(hi[k], c));
        }
        sl = _mm_srai_epi32(sl, 12);
        sh = _mm_srai_epi32(sh, 12);
        ok &= cabe16(sl) & cabe16(sh);
        P[y] = _mm_packs_epi32(sl, sh);
    }
    if (!ok) return false;
    /* Filas: t[y][x] = suma_u ((p[y][u] * cos[u][x]) >> 2), cada producto en 32 bits con su desplazamiento. */
    __m128i cf[8];
    for (int u = 0; u < 8; u++) cf[u] = _mm_loadu_si128((const __m128i *)imagem_idct_cos[u]);
    const __m128i r512 = _mm_set1_epi32(512), vmeio = _mm_set1_epi32(meio);
    const __m128i cero = _mm_setzero_si128(), m255 = _mm_set1_epi16(255);
    for (int y = 0; y < 8; y++) {
        __m128i tl = _mm_setzero_si128(), th = _mm_setzero_si128();
        __m128i p = P[y];
        __m128i b0 = _mm_shuffle_epi32(_mm_shufflelo_epi16(p, 0x00), 0x00);   /* u = 0 */
        __m128i b1 = _mm_shuffle_epi32(_mm_shufflelo_epi16(p, 0x55), 0x00);
        __m128i b2 = _mm_shuffle_epi32(_mm_shufflelo_epi16(p, 0xAA), 0x00);
        __m128i b3 = _mm_shuffle_epi32(_mm_shufflelo_epi16(p, 0xFF), 0x00);
        __m128i b4 = _mm_shuffle_epi32(_mm_shufflehi_epi16(p, 0x00), 0xFF);
        __m128i b5 = _mm_shuffle_epi32(_mm_shufflehi_epi16(p, 0x55), 0xFF);
        __m128i b6 = _mm_shuffle_epi32(_mm_shufflehi_epi16(p, 0xAA), 0xFF);
        __m128i b7 = _mm_shuffle_epi32(_mm_shufflehi_epi16(p, 0xFF), 0xFF);
        __m128i bc[8] = { b0, b1, b2, b3, b4, b5, b6, b7 };
        for (int u = 0; u < 8; u++) {
            __m128i m = _mm_mullo_epi16(bc[u], cf[u]), h = _mm_mulhi_epi16(bc[u], cf[u]);
            tl = _mm_add_epi32(tl, _mm_srai_epi32(_mm_unpacklo_epi16(m, h), 2));
            th = _mm_add_epi32(th, _mm_srai_epi32(_mm_unpackhi_epi16(m, h), 2));
        }
        tl = _mm_add_epi32(_mm_srai_epi32(_mm_add_epi32(tl, r512), 10), vmeio);
        th = _mm_add_epi32(_mm_srai_epi32(_mm_add_epi32(th, r512), 10), vmeio);
        /* packs satura a int16 y luego se recorta a 0..255: igual que recortar en int32 */
        __m128i w = _mm_min_epi16(_mm_max_epi16(_mm_packs_epi32(tl, th), cero), m255);
        _mm_storeu_si128((__m128i *)(dst + y * passo), _mm_unpacklo_epi16(w, cero));
        _mm_storeu_si128((__m128i *)(dst + y * passo + 4), _mm_unpackhi_epi16(w, cero));
    }
    return true;
}

/* n píxeles (múltiplo de 8) de YCbCr (muestras 0..255 en int32) a 0x00RRGGBB, con la misma aritmética
 * en punto fijo que imagem_ycbcr(): r = y + (91881*cr)>>16, g = y - (22554*cb + 46802*cr)>>16,
 * b = y + (116130*cb)>>16, con cb y cr menos 128. 91881 = 65536 + 26345 y 116130 = 2*65536 - 14942:
 * así la parte entera sale sumando y la fraccionaria con pmulhw, exacta; 46802 = 65536 - 18734 (no cabe
 * en 16 bits con signo): g = y - cr - ((22554*cb - 18734*cr) >> 16). */
void imagem_ycbcr_sse2(const int32_t *y, const int32_t *cb, const int32_t *cr, uint32_t *dst, int n)
{
    const __m128i c128 = _mm_set1_epi16(128), cero = _mm_setzero_si128();
    const __m128i kr = _mm_set1_epi16(26345), kb = _mm_set1_epi16(-14942);
    const __m128i kg = _mm_set1_epi32((int)(((uint32_t)(uint16_t)-18734 << 16) | 22554));
    for (int i = 0; i < n; i += 8) {
        __m128i Y = _mm_packs_epi32(_mm_loadu_si128((const __m128i *)(y + i)), _mm_loadu_si128((const __m128i *)(y + i + 4)));
        __m128i B = _mm_sub_epi16(_mm_packs_epi32(_mm_loadu_si128((const __m128i *)(cb + i)), _mm_loadu_si128((const __m128i *)(cb + i + 4))), c128);
        __m128i R = _mm_sub_epi16(_mm_packs_epi32(_mm_loadu_si128((const __m128i *)(cr + i)), _mm_loadu_si128((const __m128i *)(cr + i + 4))), c128);
        __m128i r = _mm_add_epi16(_mm_add_epi16(Y, R), _mm_mulhi_epi16(R, kr));
        __m128i b = _mm_add_epi16(_mm_add_epi16(Y, _mm_add_epi16(B, B)), _mm_mulhi_epi16(B, kb));
        __m128i gl = _mm_srai_epi32(_mm_madd_epi16(_mm_unpacklo_epi16(B, R), kg), 16);
        __m128i gh = _mm_srai_epi32(_mm_madd_epi16(_mm_unpackhi_epi16(B, R), kg), 16);
        __m128i g = _mm_sub_epi16(_mm_sub_epi16(Y, R), _mm_packs_epi32(gl, gh));
        __m128i r8 = _mm_packus_epi16(r, cero), g8 = _mm_packus_epi16(g, cero), b8 = _mm_packus_epi16(b, cero);
        __m128i bg = _mm_unpacklo_epi8(b8, g8), r0 = _mm_unpacklo_epi8(r8, cero);
        _mm_storeu_si128((__m128i *)(dst + i), _mm_unpacklo_epi16(bg, r0));
        _mm_storeu_si128((__m128i *)(dst + i + 4), _mm_unpackhi_epi16(bg, r0));
    }
}

/* ------------------------------------------------------------ PNG: deshacer los filtros de una línea */

static inline uint32_t ld32(const uint8_t *p) { uint32_t v; __builtin_memcpy(&v, p, 4); return v; }

static int png_paeth_e(int a, int b, int c)
{
    int p = a + b - c;
    int pa = p > a ? p - a : a - p, pb = p > b ? p - b : b - p, pc = p > c ? p - c : c - p;
    if (pa <= pb && pa <= pc) return a;
    return pb <= pc ? b : c;
}

/* El resto de una línea, byte a byte (la misma cuenta que desfiltrar() de imagem.c). */
static void png_cola(uint8_t *lin, const uint8_t *ant, int x0, int nb, int bpp, int f)
{
    for (int x = x0; x < nb; x++) {
        int esq = x >= bpp ? lin[x - bpp] : 0, cima = ant ? ant[x] : 0;
        int diag = ant && x >= bpp ? ant[x - bpp] : 0;
        switch (f) {
        case 1: lin[x] = (uint8_t)(lin[x] + esq); break;
        case 3: lin[x] = (uint8_t)(lin[x] + ((esq + cima) >> 1)); break;
        case 4: lin[x] = (uint8_t)(lin[x] + png_paeth_e(esq, cima, diag)); break;
        default: break;
        }
    }
}

/* Un píxel de bpp (3 o 4) bytes: se carga como 32 bits (con bpp 3 el cuarto byte es basura que no
 * contamina: cada byte va por su carril) y se guarda solo lo suyo. */
static inline void png_poe(uint8_t *p, __m128i v, int bpp)
{
    uint32_t w = (uint32_t)_mm_cvtsi128_si32(v);
    if (bpp == 4) { __builtin_memcpy(p, &w, 4); return; }
    p[0] = (uint8_t)w; p[1] = (uint8_t)(w >> 8); p[2] = (uint8_t)(w >> 16);
}

static inline __m128i png_abs(__m128i x) { return _mm_max_epi16(x, _mm_sub_epi16(_mm_setzero_si128(), x)); }

static inline void png_filtro_pix(uint8_t *lin, const uint8_t *ant, int nb, int bpp, int f)
{
    const __m128i cero = _mm_setzero_si128(), todo = _mm_set1_epi32(-1);
    __m128i esq = cero, dig = cero;   /* el píxel de la izquierda y el de arriba a la izquierda */
    int x = 0;
    for (; x + 4 <= nb; x += bpp) {
        __m128i cru = _mm_cvtsi32_si128((int)ld32(lin + x));
        __m128i cima = ant ? _mm_cvtsi32_si128((int)ld32(ant + x)) : cero;
        __m128i pred;
        {
            __m128i a = _mm_unpacklo_epi8(esq, cero), b = _mm_unpacklo_epi8(cima, cero), c = _mm_unpacklo_epi8(dig, cero);
            __m128i pa = png_abs(_mm_sub_epi16(b, c)), pb = png_abs(_mm_sub_epi16(a, c));
            __m128i pc = png_abs(_mm_sub_epi16(_mm_add_epi16(a, b), _mm_add_epi16(c, c)));
            __m128i ma = _mm_andnot_si128(_mm_or_si128(_mm_cmpgt_epi16(pa, pb), _mm_cmpgt_epi16(pa, pc)), todo);
            __m128i mb = _mm_andnot_si128(_mm_cmpgt_epi16(pb, pc), todo);
            __m128i r = _mm_or_si128(_mm_and_si128(mb, b), _mm_andnot_si128(mb, c));
            r = _mm_or_si128(_mm_and_si128(ma, a), _mm_andnot_si128(ma, r));
            pred = _mm_packus_epi16(r, cero);
        }
        __m128i nuevo = _mm_add_epi8(cru, pred);
        png_poe(lin + x, nuevo, bpp);
        esq = nuevo;
        dig = cima;
    }
    /* los píxeles del final (con bpp 3, el último) siguen por la cuenta escalar, con lo ya escrito */
    png_cola(lin, ant, x, nb, bpp, f);
}

/* Deshace el filtro Paeth (4) de la línea lin (nb bytes; ant = la anterior ya deshecha, o NULL en la primera)
 * con píxeles de 3 o 4 bytes. true = hecho; false = no es un caso de esta función (lo hace la escalar de
 * imagem.c, con el mismo resultado). Medido (D684): Paeth gana un 30 %; Sub, Up y Avg con SSE2 ganan
 * menos del 5 % (el tiempo se va en el inflate y en convertir los píxeles) y se quedaron fuera. */
bool imagem_png_linha_sse2(uint8_t *lin, const uint8_t *ant, int nb, int bpp, int f)
{
    if (f != 4 || (bpp != 3 && bpp != 4)) return false;
    if (bpp == 4) png_filtro_pix(lin, ant, nb, 4, f); else png_filtro_pix(lin, ant, nb, 3, f);
    return true;
}

/* ------------------------------------------------------------ WebP (VP8): el filtro de bucle */

static inline __m128i abd8(__m128i a, __m128i b) { return _mm_or_si128(_mm_subs_epu8(a, b), _mm_subs_epu8(b, a)); }

/* Los cálculos de filtro2/filtro4/filtro6 de imagem_webp.c con 8 carriles de 16 bits (valores 0..255
 * sin signo en las entradas). Salen los nuevos p2..q2 ya sin recortar (en 16 bits); quien llama
 * recorta con packus, que es el recorte a 0..255 de la escalar. */
static inline __m128i clamp16(__m128i v, int lo, int hi) { return _mm_min_epi16(_mm_max_epi16(v, _mm_set1_epi16((short)lo)), _mm_set1_epi16((short)hi)); }

typedef struct { __m128i p2, p1, p0, q0, q1, q2; } vf6_t;

static inline vf6_t filtro_ocho(__m128i P2, __m128i P1, __m128i P0, __m128i Q0, __m128i Q1, __m128i Q2,
                                __m128i msk, __m128i hev, int borda)
{
    /* msk y hev: máscaras de 16 bits (0xFFFF = sí). */
    __m128i d = _mm_sub_epi16(Q0, P0), d3 = _mm_add_epi16(_mm_add_epi16(d, d), d);
    __m128i sp = clamp16(_mm_sub_epi16(P1, Q1), -128, 127);
    const __m128i c4 = _mm_set1_epi16(4), c3 = _mm_set1_epi16(3);
    /* filtro2 (con hev): a = 3d + sclip1(p1-q1) */
    __m128i a = _mm_add_epi16(d3, sp);
    __m128i a1 = clamp16(_mm_srai_epi16(_mm_add_epi16(a, c4), 3), -16, 15);
    __m128i a2 = clamp16(_mm_srai_epi16(_mm_add_epi16(a, c3), 3), -16, 15);
    __m128i n2_p0 = _mm_add_epi16(P0, a2), n2_q0 = _mm_sub_epi16(Q0, a1);
    vf6_t r;
    __m128i nsel = _mm_andnot_si128(hev, msk);   /* filtra con 4 o 6 */
    /* el resultado por defecto es la entrada */
    r.p2 = P2; r.p1 = P1; r.p0 = P0; r.q0 = Q0; r.q1 = Q1; r.q2 = Q2;
    /* con hev: solo p0 y q0 (filtro2) */
    __m128i mh = _mm_and_si128(hev, msk);
    r.p0 = _mm_or_si128(_mm_and_si128(mh, n2_p0), _mm_andnot_si128(mh, r.p0));
    r.q0 = _mm_or_si128(_mm_and_si128(mh, n2_q0), _mm_andnot_si128(mh, r.q0));
    if (borda == 6) {
        __m128i s = clamp16(_mm_add_epi16(d3, sp), -128, 127);
        const __m128i c63 = _mm_set1_epi16(63);
        __m128i b1 = _mm_srai_epi16(_mm_add_epi16(_mm_mullo_epi16(s, _mm_set1_epi16(27)), c63), 7);
        __m128i b2 = _mm_srai_epi16(_mm_add_epi16(_mm_mullo_epi16(s, _mm_set1_epi16(18)), c63), 7);
        __m128i b3 = _mm_srai_epi16(_mm_add_epi16(_mm_mullo_epi16(s, _mm_set1_epi16(9)), c63), 7);
#define SEL(campo, valor) r.campo = _mm_or_si128(_mm_and_si128(nsel, valor), _mm_andnot_si128(nsel, r.campo))
        SEL(p2, _mm_add_epi16(P2, b3)); SEL(p1, _mm_add_epi16(P1, b2)); SEL(p0, _mm_add_epi16(P0, b1));
        SEL(q0, _mm_sub_epi16(Q0, b1)); SEL(q1, _mm_sub_epi16(Q1, b2)); SEL(q2, _mm_sub_epi16(Q2, b3));
    } else {
        __m128i f1 = clamp16(_mm_srai_epi16(_mm_add_epi16(d3, c4), 3), -16, 15);
        __m128i f2 = clamp16(_mm_srai_epi16(_mm_add_epi16(d3, c3), 3), -16, 15);
        __m128i f3 = _mm_srai_epi16(_mm_add_epi16(f1, _mm_set1_epi16(1)), 1);
        SEL(p1, _mm_add_epi16(P1, f3)); SEL(p0, _mm_add_epi16(P0, f2));
        SEL(q0, _mm_sub_epi16(Q0, f1)); SEL(q1, _mm_sub_epi16(Q1, f3));
#undef SEL
    }
    return r;
}

/* Filtra 16 (o 8) píxeles del borde: v[0..7] = p3 p2 p1 p0 q0 q1 q2 q3, cada uno con los píxeles a lo largo
 * del borde en sus carriles. Deja en v los valores nuevos. */
static void filtro_lazo_vectores(__m128i *v, int lim, int il, int ht, int borda)
{
    const __m128i cero = _mm_setzero_si128();
    int t2 = 2 * lim + 1;
    __m128i A = abd8(v[3], v[4]), B = abd8(v[2], v[5]);
    __m128i tv = _mm_set1_epi16((short)t2);
    __m128i sl = _mm_add_epi16(_mm_slli_epi16(_mm_unpacklo_epi8(A, cero), 2), _mm_unpacklo_epi8(B, cero));
    __m128i sh = _mm_add_epi16(_mm_slli_epi16(_mm_unpackhi_epi8(A, cero), 2), _mm_unpackhi_epi8(B, cero));
    /* mal = 4|p0-q0| + |p1-q1| > t2 */
    __m128i mal = _mm_packs_epi16(_mm_cmpgt_epi16(sl, tv), _mm_cmpgt_epi16(sh, tv));
    __m128i m = _mm_max_epu8(_mm_max_epu8(abd8(v[0], v[1]), abd8(v[1], v[2])), _mm_max_epu8(abd8(v[2], v[3]), abd8(v[5], v[6])));
    m = _mm_max_epu8(m, _mm_max_epu8(abd8(v[6], v[7]), abd8(v[4], v[5])));
    m = _mm_max_epu8(m, _mm_setzero_si128());
    __m128i ilv = _mm_set1_epi8((char)il), htv = _mm_set1_epi8((char)ht);
    __m128i malint = _mm_xor_si128(_mm_cmpeq_epi8(_mm_subs_epu8(m, ilv), cero), _mm_set1_epi8(-1));
    __m128i ok = _mm_andnot_si128(_mm_or_si128(mal, malint), _mm_set1_epi8(-1));
    __m128i hm = _mm_max_epu8(abd8(v[2], v[3]), abd8(v[4], v[5]));
    __m128i hev = _mm_xor_si128(_mm_cmpeq_epi8(_mm_subs_epu8(hm, htv), cero), _mm_set1_epi8(-1));
    __m128i okl = _mm_unpacklo_epi8(ok, ok), okh = _mm_unpackhi_epi8(ok, ok);
    __m128i hl = _mm_unpacklo_epi8(hev, hev), hh = _mm_unpackhi_epi8(hev, hev);
    vf6_t lo = filtro_ocho(_mm_unpacklo_epi8(v[1], cero), _mm_unpacklo_epi8(v[2], cero), _mm_unpacklo_epi8(v[3], cero),
                           _mm_unpacklo_epi8(v[4], cero), _mm_unpacklo_epi8(v[5], cero), _mm_unpacklo_epi8(v[6], cero), okl, hl, borda);
    vf6_t hi = filtro_ocho(_mm_unpackhi_epi8(v[1], cero), _mm_unpackhi_epi8(v[2], cero), _mm_unpackhi_epi8(v[3], cero),
                           _mm_unpackhi_epi8(v[4], cero), _mm_unpackhi_epi8(v[5], cero), _mm_unpackhi_epi8(v[6], cero), okh, hh, borda);
    v[1] = _mm_packus_epi16(lo.p2, hi.p2); v[2] = _mm_packus_epi16(lo.p1, hi.p1); v[3] = _mm_packus_epi16(lo.p0, hi.p0);
    v[4] = _mm_packus_epi16(lo.q0, hi.q0); v[5] = _mm_packus_epi16(lo.q1, hi.q1); v[6] = _mm_packus_epi16(lo.q2, hi.q2);
}

/* Transpone 8 vectores con 8 bytes útiles cada uno (matriz 8x8 de bytes); salida: fila i en el byte bajo 8. */
static inline void trans8(__m128i *r)
{
    __m128i a0 = _mm_unpacklo_epi8(r[0], r[1]), a1 = _mm_unpacklo_epi8(r[2], r[3]);
    __m128i a2 = _mm_unpacklo_epi8(r[4], r[5]), a3 = _mm_unpacklo_epi8(r[6], r[7]);
    __m128i b0 = _mm_unpacklo_epi16(a0, a1), b1 = _mm_unpackhi_epi16(a0, a1);
    __m128i b2 = _mm_unpacklo_epi16(a2, a3), b3 = _mm_unpackhi_epi16(a2, a3);
    __m128i c0 = _mm_unpacklo_epi32(b0, b2), c1 = _mm_unpackhi_epi32(b0, b2);
    __m128i c2 = _mm_unpacklo_epi32(b1, b3), c3 = _mm_unpackhi_epi32(b1, b3);
    r[0] = c0; r[1] = _mm_srli_si128(c0, 8); r[2] = c1; r[3] = _mm_srli_si128(c1, 8);
    r[4] = c2; r[5] = _mm_srli_si128(c2, 8); r[6] = c3; r[7] = _mm_srli_si128(c3, 8);
}

/* Igual que filtro_laco() de imagem_webp.c: hs = paso a través del borde, vs = paso a lo largo (uno de los
 * dos vale 1), tam = 16 u 8 píxeles del borde. */
void imagem_webp_filtro_sse2(uint8_t *p, int hs, int vs, int tam, int lim, int il, int ht, int borda)
{
    __m128i v[8];
    if (vs == 1) {   /* borde horizontal: las 8 líneas son filas contiguas */
        for (int k = 0; k < 8; k++) {
            const uint8_t *q = p + (k - 4) * hs;
            v[k] = tam == 16 ? _mm_loadu_si128((const __m128i *)q) : _mm_loadl_epi64((const __m128i *)q);
        }
        filtro_lazo_vectores(v, lim, il, ht, borda);
        for (int k = 1; k < 7; k++) {
            uint8_t *q = p + (k - 4) * hs;
            if (tam == 16) _mm_storeu_si128((__m128i *)q, v[k]); else _mm_storel_epi64((__m128i *)q, v[k]);
        }
        return;
    }
    /* borde vertical (hs = 1): se leen 8 bytes (p3..q3) de cada fila y se transpone */
    __m128i f[16], t0[8], t1[8];
    for (int i = 0; i < tam; i++) f[i] = _mm_loadl_epi64((const __m128i *)(p - 4 + (size_t)i * vs));
    for (int i = 0; i < 8; i++) { t0[i] = f[i]; t1[i] = tam == 16 ? f[8 + i] : _mm_setzero_si128(); }
    trans8(t0); trans8(t1);   /* t0[c] = columna c de las filas 0..7; t1[c], de las 8..15 */
    for (int c = 0; c < 8; c++) v[c] = _mm_unpacklo_epi64(t0[c], t1[c]);
    filtro_lazo_vectores(v, lim, il, ht, borda);
    for (int c = 0; c < 8; c++) { t0[c] = v[c]; t1[c] = _mm_srli_si128(v[c], 8); }
    trans8(t0); trans8(t1);   /* t0[i] = fila i (8 bytes) */
    for (int i = 0; i < tam; i++) _mm_storel_epi64((__m128i *)(p - 4 + (size_t)i * vs), i < 8 ? t0[i] : t1[i - 8]);
}
