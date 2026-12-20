/* arte.c
 *
 * Micropolis para SaguiOS (D660) -- el aspecto del mapa (ver arte.h). Código nuestro; el arte de partida es el atlas
 * de 16x16 del original (GPL-3.0, Electronic Arts) y la hoja de sprites de MicropolisJ (GPL-3.0).
 *
 * Todo se hace en un «maestro» de 64x64 por tile y se reduce con un filtro de área al lado de cada zoom, así los
 * bordes salen suavizados en todos. Los colores son 0xAARRGGBB sin premultiplicar.
 */

#include "arte.h"
#include "pintura.h"
#include "mp_types.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

const int arte_base[ARTE_NZOOM] = { 16, 24, 32, 48, 64 };
int arte_lado[ARTE_NZOOM] = { 16, 24, 32, 48, 64 };

#define M ARTE_MAESTRO

static uint32_t *g_atlas;                       /* 512x512 */
static uint32_t *g_spr;                         /* 768x384 o NULL */
static uint32_t *g_tile[ARTE_NZOOM][MP_TILE_COUNT];
static uint32_t *g_dual[ARTE_NZOOM][81 * 4];
static uint32_t *g_sprc[ARTE_NZOOM][8 * 16];
static uint32_t g_medio[MP_TILE_COUNT];
static uint8_t g_medio_ok[MP_TILE_COUNT];

/* ------------------------------------------------------------------ */
/* Paleta                                                               */
/* ------------------------------------------------------------------ */

#define P_CESPED_A   0x6c9550u
#define P_CESPED_B   0x7aa25au
#define P_BOSQUE_SU  0x355f33u
#define P_COPA_OSC   0x2c5229u
#define P_COPA       0x467d3cu
#define P_COPA_LUZ   0x6aa252u
#define P_AGUA_HONDA 0x2b5a88u
#define P_AGUA       0x3a6f9fu
#define P_AGUA_BAJA  0x5895bdu
#define P_ESPUMA     0xd3e8eeu
#define P_ARENA      0xd8c99au
#define P_ARENA_MOJ  0xb9ab80u
#define P_ASFALTO    0x4a4f57u
#define P_BORDILLO   0x393c42u
#define P_ACERA      0xbab5a9u
#define P_RAYA       0xe6dcb2u
#define P_PASO       0xe4e3dcu
#define P_BALASTO    0x8a8073u
#define P_TRAVIESA   0x6b5644u
#define P_RIEL       0xc8ced4u
#define P_CABLE      0x24272bu
#define P_POSTE      0x7b6a54u
#define P_LOTE_COM   0xb6b1a5u
#define P_LOTE_IND   0xa39b8au
#define P_LOTE_CIV   0xb2ada1u
#define P_CESPED_PAR 0x7cab5bu
#define C_ZONA_R     0x4fae5fu
#define C_ZONA_C     0x4a8fd6u
#define C_ZONA_I     0xe0a53au

static uint32_t argb(uint32_t c) { return 0xff000000u | c; }

/* Los 15 colores del arte original y su versión suavizada (el suelo, cc7f66, depende del tile: ver lote()). */
static const uint32_t k_pal_orig[] = { 0x3f3f3f, 0x7f7f7f, 0x00e600, 0x000000, 0x6666e6, 0xbfbfbf, 0x007f00,
                                       0x997f4c, 0xffffff, 0x0000e6, 0xffff00, 0xff0000, 0xff7f00, 0xc0c000 };
static const uint32_t k_pal_nueva[] = { 0x464a51, 0x8a8f96, 0x6ea24f, 0x272a2f, 0x6b8dbd, 0xc4c7cb, 0x3e7036,
                                        0x9a8559, 0xf0f1ec, 0x3d5c9c, 0xe6cb57, 0xc94a41, 0xdc893d, 0xb3a84a };
#define SUELO_ORIG 0xcc7f66u

/* Color del suelo («solar») de un tile del arte: césped en las residencias y lo natural, pavimento en el resto. */
static uint32_t lote(int t)
{
    if (t >= MP_RESBASE && t < MP_HOSPITALBASE) return P_CESPED_A;
    if (t >= MP_HOSPITALBASE && t < MP_COMBASE) return P_LOTE_CIV;
    if (t >= MP_COMBASE && t < MP_INDBASE) return P_LOTE_COM;
    if (t >= MP_INDBASE && t < MP_PORTBASE) return P_LOTE_IND;
    if (t >= MP_PORTBASE && t <= MP_LASTZONE) return P_LOTE_CIV;
    if (t >= MP_INDBASE2 && t < MP_TINYEXP) return P_LOTE_IND;             /* animaciones de la industria */
    if (t >= MP_TINYEXP && t <= MP_LASTTINYEXP) return P_CESPED_A;
    if (t > MP_LASTTINYEXP && t < MP_FOOTBALLGAME1) return P_LOTE_IND;     /* humos */
    if (t >= MP_FOOTBALLGAME1 && t < MP_VBRDG0) return P_LOTE_CIV;
    if (t >= MP_RADAR0 && t < MP_FOUNTAIN) return P_LOTE_CIV;
    if (t >= MP_NUKESWIRL1) return P_LOTE_CIV;
    return P_CESPED_A;
}

static uint32_t graduar(uint32_t c, int t)
{
    uint32_t rgb = c & 0xffffffu;
    unsigned i;
    if ((c >> 24) == 0) return 0;
    if (rgb == SUELO_ORIG) return argb(lote(t));
    for (i = 0; i < sizeof(k_pal_orig) / sizeof(k_pal_orig[0]); i++) {
        if (rgb == k_pal_orig[i]) return argb(k_pal_nueva[i]);
    }
    /* el resto (grises suavizados de unos pocos tiles y los sprites): un poco menos saturado */
    {
        int r = (int)((c >> 16) & 255), g = (int)((c >> 8) & 255), b = (int)(c & 255);
        int y = (r * 77 + g * 150 + b * 29) >> 8;
        r = r + (y - r) * 18 / 100; g = g + (y - g) * 18 / 100; b = b + (y - b) * 18 / 100;
        return (c & 0xff000000u) | ((uint32_t)r << 16) | ((uint32_t)g << 8) | (uint32_t)b;
    }
}

/* ------------------------------------------------------------------ */
/* Ruido periódico (el periodo es un tile del maestro: las texturas casan de una casilla a otra)            */
/* ------------------------------------------------------------------ */

static uint32_t hash3(int x, int y, int s)
{
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)s * 2246822519u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static float valor(int x, int y, int per, int s)
{
    x = ((x % per) + per) % per;
    y = ((y % per) + per) % per;
    return (float)(hash3(x, y, s) & 0xffffu) / 65535.0f;
}

static float suave(float t) { return t * t * (3.0f - 2.0f * t); }

static float ruido(float x, float y, int celda, int s)
{
    int per = 2 * M / celda;            /* periodo de dos casillas */
    float fx = x / celda, fy = y / celda;
    int ix = (int)floorf(fx), iy = (int)floorf(fy);
    float tx = suave(fx - ix), ty = suave(fy - iy);
    float a = valor(ix, iy, per, s), b = valor(ix + 1, iy, per, s), c = valor(ix, iy + 1, per, s), d = valor(ix + 1, iy + 1, per, s);
    return (a + (b - a) * tx) * (1 - ty) + (c + (d - c) * tx) * ty;
}

static float fbm(float x, float y, int s)
{
    return 0.55f * ruido(x, y, 16, s) + 0.3f * ruido(x, y, 8, s + 11) + 0.15f * ruido(x, y, 4, s + 23);
}

static float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }

static uint32_t mezf(uint32_t a, uint32_t b, float t) { return lz_mezcla(a, b, (int)(clampf(t, 0, 1) * 255.0f + 0.5f)); }

/* ------------------------------------------------------------------ */
/* Texturas del terreno                                                 */
/* ------------------------------------------------------------------ */

static uint32_t cesped(int wx, int wy)
{
    float n = fbm((float)wx, (float)wy, 3);
    uint32_t c = mezf(argb(P_CESPED_A), argb(P_CESPED_B), n * 1.25f - 0.1f);
    /* briznas: puntitos muy suaves */
    uint32_t h = hash3(wx, wy, 41);
    if ((h & 31u) == 0) c = lz_escala(c, 92);
    else if ((h & 31u) == 1) c = lz_escala(c, 106);
    return c;
}

/* Copas del bosque: una por celda de 16x16 de una rejilla periódica de 128x128 (dos casillas), con su posición, radio
 * y tono al azar. Las de abajo tapan a las de arriba. */
#define P2 (2 * M)
#define REJ 16
#define NREJ (P2 / REJ)

typedef struct { float x, y, r; int tono; } Arbol;
static Arbol g_arboles[NREJ][NREJ];
static int g_arboles_ok;

static void preparar_arboles(void)
{
    int i, j;
    for (j = 0; j < NREJ; j++) {
        for (i = 0; i < NREJ; i++) {
            uint32_t h = hash3(i, j, 91);
            g_arboles[j][i].x = i * REJ + REJ / 2 + (float)((int)(h % 11u) - 5);
            g_arboles[j][i].y = j * REJ + REJ / 2 + (float)((int)((h >> 8) % 11u) - 5);
            g_arboles[j][i].r = 8.0f + (float)((h >> 16) % 9u) * 0.5f;
            g_arboles[j][i].tono = (int)((h >> 24) % 5u);
        }
    }
    g_arboles_ok = 1;
}

/* Árbol que cubre el punto (wx, wy) del periodo de 128 (desplazado dx, dy para las sombras), o NULL. */
static const Arbol *arbol_en(float x, float y, float dxe, float dye, float *ndx, float *ndy, float *acx, float *acy)
{
    int ci = (int)floorf(x / REJ), cj = (int)floorf(y / REJ), i, j;
    const Arbol *mejor = NULL;
    float my = -1e9f;
    if (!g_arboles_ok) preparar_arboles();
    for (j = cj - 1; j <= cj + 1; j++) {
        for (i = ci - 1; i <= ci + 1; i++) {
            int wi = ((i % NREJ) + NREJ) % NREJ, wj = ((j % NREJ) + NREJ) % NREJ;
            const Arbol *a = &g_arboles[wj][wi];
            float cx = a->x + (float)(i - wi) * REJ + dxe, cy = a->y + (float)(j - wj) * REJ + dye;
            float dx = x - cx, dy = y - cy;
            if (dx * dx + dy * dy < a->r * a->r && cy > my) {
                my = cy;
                mejor = a;
                if (ndx) { *ndx = dx / a->r; *ndy = dy / a->r; }
                if (acx) { *acx = cx; *acy = cy; }
            }
        }
    }
    return mejor;
}

static const uint32_t k_tono_copa[5][3] = {
    { 0x2c5229u, 0x467d3cu, 0x6aa252u }, { 0x2a4f2eu, 0x3f7444u, 0x5f9a5cu }, { 0x34552au, 0x50803eu, 0x78a556u },
    { 0x274a27u, 0x3c6e37u, 0x5a924au }, { 0x30562fu, 0x4a8343u, 0x6fab5cu },
};

static uint32_t copa(int tono, float dx, float dy, int wx, int wy)
{
    float l = -(dx * 0.62f + dy * 0.78f);                  /* luz de arriba a la izquierda */
    float d2 = dx * dx + dy * dy;
    const uint32_t *k = k_tono_copa[tono % 5];
    uint32_t c = l > 0 ? mezf(argb(k[1]), argb(k[2]), l) : mezf(argb(k[1]), argb(k[0]), -l * 0.9f);
    float n = ruido((float)wx, (float)wy, 4, 50);
    c = lz_escala(c, 93 + (int)(n * 14));
    if (d2 > 0.8f) c = mezf(c, argb(k[0]), (d2 - 0.8f) * 3.0f);
    return c;
}

static uint32_t agua(float wt, int wx, int wy)
{
    float k = clampf((wt - 0.5f) / 0.28f, 0, 1);
    uint32_t c = mezf(argb(P_AGUA_BAJA), argb(P_AGUA), k);
    float n = fbm((float)wx, (float)wy, 7);
    c = mezf(c, argb(P_AGUA_HONDA), clampf((wt - 0.72f) * 2.2f, 0, 1) * (0.55f + 0.45f * n));
    /* reflejos: rayitas claras muy sutiles */
    {
        float o = lz_seno((wx * 0.19f + wy * 0.05f) + n * 6.0f);
        if (o > 0.93f) c = lz_escala(c, 108);
    }
    if (wt < 0.524f) c = mezf(c, argb(P_ESPUMA), 0.6f * (1.0f - (wt - 0.5f) / 0.024f));
    return c;
}

/* Campo bilineal de una clase en el tile dual (las esquinas son los centros de las cuatro casillas). */
static float campo(int c00, int c10, int c01, int c11, int cl, float fu, float fv)
{
    fu = clampf(fu, 0, 1);
    fv = clampf(fv, 0, 1);
    return (c00 == cl) * (1 - fu) * (1 - fv) + (c10 == cl) * fu * (1 - fv) + (c01 == cl) * (1 - fu) * fv + (c11 == cl) * fu * fv;
}

/* Tile dual del terreno en el maestro. par: paridad de la esquina (bit 0 x, bit 1 y), para el periodo de 128. */
static void gen_dual(int c00, int c10, int c01, int c11, int par, uint32_t *out)
{
    int u, v;
    int bx = M / 2 + (par & 1) * M, by = M / 2 + ((par >> 1) & 1) * M;
    for (v = 0; v < M; v++) {
        for (u = 0; u < M; u++) {
            float fu = (u + 0.5f) / M, fv = (v + 0.5f) / M;
            float w = campo(c00, c10, c01, c11, ARTE_AGUA, fu, fv);
            float f = campo(c00, c10, c01, c11, ARTE_BOSQUE, fu, fv);
            int wx = (u + bx) & (2 * M - 1), wy = (v + by) & (2 * M - 1);
            float wt = w + 0.11f * (fbm((float)wx, (float)wy, 1) * 2 - 1);
            float ft = f + 0.10f * (fbm((float)wx, (float)wy, 2) * 2 - 1);
            uint32_t c;

            if (w > 0.0f && wt > 0.5f) {
                c = agua(wt, wx, wy);
            } else if (w > 0.0f && wt > 0.43f) {
                c = mezf(argb(P_ARENA), argb(P_ARENA_MOJ), (wt - 0.43f) / 0.07f);
            } else if (f > 0.0f) {
                float dx = 0, dy = 0, ax = 0, ay = 0;
                const Arbol *a = arbol_en((float)wx, (float)wy, 0, 0, &dx, &dy, &ax, &ay);
                int dentro = 0;
                if (a != NULL) {
                    /* el árbol entero si su centro cae en el bosque: la linde sale con copas redondas */
                    float cu = fu + (ax - (float)wx) / M, cv = fv + (ay - (float)wy) / M;
                    float fc = campo(c00, c10, c01, c11, ARTE_BOSQUE, cu, cv) + 0.10f * (fbm(ax, ay, 2) * 2 - 1);
                    float wc = campo(c00, c10, c01, c11, ARTE_AGUA, cu, cv);
                    dentro = fc > 0.5f && wc < 0.4f;
                }
                if (dentro) {
                    c = copa(a->tono, dx, dy, wx, wy);
                } else if (ft > 0.5f) {
                    c = argb(P_BOSQUE_SU);
                    if (arbol_en((float)wx, (float)wy, 3, 4, NULL, NULL, NULL, NULL) != NULL) c = lz_escala(c, 80);
                } else {
                    c = cesped(wx, wy);
                    if (ft > 0.32f) c = lz_escala(c, 100 - (int)((ft - 0.32f) * 70));
                    if (ft > 0.25f && arbol_en((float)wx, (float)wy, 3, 4, NULL, NULL, NULL, NULL) != NULL) c = lz_escala(c, 80);
                }
            } else {
                c = cesped(wx, wy);
            }
            out[v * M + u] = c;
        }
    }
}

/* ------------------------------------------------------------------ */
/* Escalado: xBR 2x (Hyllian, nivel 2) y reducción por área              */
/* ------------------------------------------------------------------ */

static int dif(uint32_t a, uint32_t b)
{
    int dr, dg, db, da, y, u, v;
    if (a == b) return 0;
    dr = (int)((a >> 16) & 255) - (int)((b >> 16) & 255);
    dg = (int)((a >> 8) & 255) - (int)((b >> 8) & 255);
    db = (int)(a & 255) - (int)(b & 255);
    da = (int)(a >> 24) - (int)(b >> 24);
    y = abs(dr * 77 + dg * 150 + db * 29) >> 8;
    u = abs(-dr * 43 - dg * 85 + db * 128) >> 8;
    v = abs(dr * 128 - dg * 107 - db * 21) >> 8;
    return 48 * y + 7 * u + 6 * v + 64 * abs(da);
}

static uint32_t mez256(uint32_t a, uint32_t b, int w)
{
    uint32_t r = 0;
    int s;
    for (s = 0; s < 32; s += 8) {
        int x = (int)((a >> s) & 255u), y = (int)((b >> s) & 255u);
        r |= (uint32_t)(x + (((y - x) * w) >> 8)) << s;
    }
    return r;
}

/* Desplazamientos (a, b) de la orientación canónica (la esquina de abajo a la derecha) girados rot cuartos. */
static void girar(int rot, int a, int b, int *x, int *y)
{
    switch (rot) {
        case 0: *x = a; *y = b; break;
        case 1: *x = -b; *y = a; break;
        case 2: *x = -a; *y = -b; break;
        default: *x = b; *y = -a; break;
    }
}

static void xbr2x(const uint32_t *s, int w, int h, uint32_t *d)
{
    int x, y, rot;
    for (y = 0; y < h; y++) {
        for (x = 0; x < w; x++) {
            uint32_t E = s[y * w + x], o[4];
            o[0] = o[1] = o[2] = o[3] = E;
            for (rot = 0; rot < 4; rot++) {
                uint32_t B, C, D, F, G, H, I, F4, I4, H5, I5;
                int ibr, itr, ibl, gx, gy;
#define Q(a, b) (girar(rot, (a), (b), &gx, &gy), \
                 s[(y + gy < 0 ? 0 : (y + gy >= h ? h - 1 : y + gy)) * w + (x + gx < 0 ? 0 : (x + gx >= w ? w - 1 : x + gx))])
                F = Q(1, 0); H = Q(0, 1);
                if (E == F || E == H) continue;
                B = Q(0, -1); C = Q(1, -1); D = Q(-1, 0); G = Q(-1, 1); I = Q(1, 1);
                F4 = Q(2, 0); I4 = Q(2, 1); H5 = Q(0, 2); I5 = Q(1, 2);
#undef Q
                /* subpíxeles de salida de la orientación girada: BR, TR y BL canónicos */
                girar(rot, 1, 1, &gx, &gy); ibr = (gy > 0) * 2 + (gx > 0);
                girar(rot, 1, -1, &gx, &gy); itr = (gy > 0) * 2 + (gx > 0);
                girar(rot, -1, 1, &gx, &gy); ibl = (gy > 0) * 2 + (gx > 0);
                {
                    int e = dif(E, C) + dif(E, G) + dif(I, H5) + dif(I, F4) + 4 * dif(H, F);
                    int i = dif(H, D) + dif(H, I5) + dif(F, I4) + dif(F, B) + 4 * dif(E, I);
                    if (e <= i) {
                        uint32_t px = dif(E, F) <= dif(E, H) ? F : H;
                        if (e < i && ((F != B && H != D) || (E == I && F != I4 && H != I5) || E == G || E == C)) {
                            int ke = dif(F, G), ki = dif(H, C);
                            int izq = ke * 2 <= ki && E != G && D != G;
                            int arr = ke >= ki * 2 && E != C && B != C;
                            if (izq && arr) {
                                o[ibr] = mez256(o[ibr], px, 224);
                                o[ibl] = mez256(o[ibl], px, 64);
                                o[itr] = mez256(o[itr], px, 64);
                            } else if (izq) {
                                o[ibr] = mez256(o[ibr], px, 192);
                                o[ibl] = mez256(o[ibl], px, 64);
                            } else if (arr) {
                                o[ibr] = mez256(o[ibr], px, 192);
                                o[itr] = mez256(o[itr], px, 64);
                            } else {
                                o[ibr] = mez256(o[ibr], px, 128);
                            }
                        } else {
                            o[ibr] = mez256(o[ibr], px, 128);
                        }
                    }
                }
            }
            d[(2 * y) * (2 * w) + 2 * x] = o[0];
            d[(2 * y) * (2 * w) + 2 * x + 1] = o[1];
            d[(2 * y + 1) * (2 * w) + 2 * x] = o[2];
            d[(2 * y + 1) * (2 * w) + 2 * x + 1] = o[3];
        }
    }
}

/* Reducción por área (alfa premultiplicado) de sw x sh a dw x dh. */
static void reducir(const uint32_t *src, int sw, int sh, uint32_t *dst, int dw, int dh)
{
    float *tmp = malloc(sizeof(float) * 4 * (size_t)dw * (size_t)sh);
    int x, y, c;
    if (tmp == NULL) {
        memset(dst, 0, (size_t)dw * dh * 4);
        return;
    }
    for (y = 0; y < sh; y++) {
        for (x = 0; x < dw; x++) {
            float a0 = (float)x * sw / dw, a1 = (float)(x + 1) * sw / dw, acc[4] = { 0, 0, 0, 0 };
            int i;
            for (i = (int)a0; i < (int)ceilf(a1) && i < sw; i++) {
                float wgt = (i + 1 < a1 ? i + 1 : a1) - (i > a0 ? i : a0);
                uint32_t p = src[y * sw + i];
                float al = (float)(p >> 24) / 255.0f;
                acc[0] += wgt * al * (float)((p >> 16) & 255);
                acc[1] += wgt * al * (float)((p >> 8) & 255);
                acc[2] += wgt * al * (float)(p & 255);
                acc[3] += wgt * al;
            }
            for (c = 0; c < 4; c++) tmp[(y * dw + x) * 4 + c] = acc[c] / (a1 - a0);
        }
    }
    for (y = 0; y < dh; y++) {
        float b0 = (float)y * sh / dh, b1 = (float)(y + 1) * sh / dh;
        for (x = 0; x < dw; x++) {
            float acc[4] = { 0, 0, 0, 0 };
            int j;
            for (j = (int)b0; j < (int)ceilf(b1) && j < sh; j++) {
                float wgt = (j + 1 < b1 ? j + 1 : b1) - (j > b0 ? j : b0);
                for (c = 0; c < 4; c++) acc[c] += wgt * tmp[(j * dw + x) * 4 + c];
            }
            for (c = 0; c < 4; c++) acc[c] /= (b1 - b0);
            if (acc[3] <= 0.002f) {
                dst[y * dw + x] = 0;
            } else {
                unsigned r = (unsigned)clampf(acc[0] / acc[3] + 0.5f, 0, 255), g = (unsigned)clampf(acc[1] / acc[3] + 0.5f, 0, 255);
                unsigned b = (unsigned)clampf(acc[2] / acc[3] + 0.5f, 0, 255), a = (unsigned)clampf(acc[3] * 255.0f + 0.5f, 0, 255);
                dst[y * dw + x] = (a << 24) | (r << 16) | (g << 8) | b;
            }
        }
    }
    free(tmp);
}

/* ------------------------------------------------------------------ */
/* Arte original escalado                                               */
/* ------------------------------------------------------------------ */

typedef struct { int primero, ultimo, lado; } Grupo;

/* Bloques de varias casillas que se escalan juntos (para que el filtro vea a los vecinos de dentro del edificio). */
static const Grupo k_grupos[] = {
    { 261, 404, 3 },               /* residencias */
    { MP_HOSPITALBASE, 413, 3 }, { MP_CHURCHBASE, 422, 3 },
    { 432, 611, 3 },               /* comercios */
    { 621, 692, 3 },               /* industrias */
    { MP_PORTBASE, 708, 4 }, { MP_AIRPORTBASE, 744, 6 }, { MP_COALBASE, 760, 4 },
    { MP_FIRESTBASE, 769, 3 }, { MP_POLICESTBASE, 778, 3 }, { MP_STADIUMBASE, 794, 4 }, { 795, 810, 4 },
    { MP_NUCLEARBASE, 826, 4 }, { MP_CHURCH1BASE, MP_CHURCH7LAST, 3 },
};

static uint32_t atlas_px(int t, int x, int y)
{
    return g_atlas[((t / 32) * 16 + y) * 512 + (t % 32) * 16 + x];
}

#define CTX 4                       /* píxeles de contexto alrededor del tile */
#define CTXL (16 + 2 * CTX)

static int es_suelo(uint32_t c, int t)
{
    uint32_t rgb = c & 0xffffffu;
    return rgb == lote(t) || rgb == 0x6ea24fu || rgb == 0x3e7036u;
}

static void contexto(int t, uint32_t *ctx)
{
    int x, y, base = t, lado = 1, tx = 0, ty = 0;
    unsigned g;
    uint32_t *tmp = ctx;

    for (g = 0; g < sizeof(k_grupos) / sizeof(k_grupos[0]); g++) {
        if (t >= k_grupos[g].primero && t <= k_grupos[g].ultimo) {
            int k = t - k_grupos[g].primero, n = k_grupos[g].lado * k_grupos[g].lado;
            lado = k_grupos[g].lado;
            base = k_grupos[g].primero + (k / n) * n;
            tx = (k % n) % lado;
            ty = (k % n) / lado;
            break;
        }
    }
    for (y = 0; y < CTXL; y++) {
        for (x = 0; x < CTXL; x++) {
            int bx = tx * 16 + x - CTX, by = ty * 16 + y - CTX;
            if (bx < 0) bx = 0;
            if (by < 0) by = 0;
            if (bx >= lado * 16) bx = lado * 16 - 1;
            if (by >= lado * 16) by = lado * 16 - 1;
            tmp[y * CTXL + x] = graduar(atlas_px(base + (by / 16) * lado + bx / 16, bx % 16, by % 16), t);
        }
    }
    /* sin moteado: un punto suelto rodeado de suelo pasa a ser suelo */
    for (y = 1; y < CTXL - 1; y++) {
        for (x = 1; x < CTXL - 1; x++) {
            uint32_t n = tmp[(y - 1) * CTXL + x];
            if (tmp[y * CTXL + x] != n && es_suelo(n, t) && tmp[(y + 1) * CTXL + x] == n &&
                tmp[y * CTXL + x - 1] == n && tmp[y * CTXL + x + 1] == n) {
                tmp[y * CTXL + x] = n;
            }
        }
    }
}

static void escalar_arte(int t, uint32_t *out)
{
    static uint32_t c16[CTXL * CTXL], c32[4 * CTXL * CTXL], c64[16 * CTXL * CTXL];
    int y;
    contexto(t, c16);
    xbr2x(c16, CTXL, CTXL, c32);
    xbr2x(c32, 2 * CTXL, 2 * CTXL, c64);
    for (y = 0; y < M; y++) {
        memcpy(&out[y * M], &c64[(y + 4 * CTX) * 4 * CTXL + 4 * CTX], M * 4);
    }
}

/* ------------------------------------------------------------------ */
/* Carreteras, vías y cables                                            */
/* ------------------------------------------------------------------ */

enum { NORTE = 1, ESTE = 2, SUR = 4, OESTE = 8 };

static float smin(float a, float b, float k)
{
    float h = k - fabsf(a - b);
    if (h < 0) h = 0;
    h /= k;
    return (a < b ? a : b) - h * h * k * 0.25f;
}

/* Geometría de una vía de forma m en (x, y): distancia al eje (d >= 0), desplazamiento con signo (sd), coordenada a lo
 * largo (s) y si está dentro del cruce de un tile de tres o cuatro brazos. */
typedef struct { float d, sd, s; int cruce, brazo; } Geo;

static int bits(int m) { return (m & 1) + ((m >> 1) & 1) + ((m >> 2) & 1) + ((m >> 3) & 1); }

static Geo geo(int m, float x, float y, float radio_cruce)
{
    Geo g;
    float c = M / 2.0f;
    memset(&g, 0, sizeof(g));
    if (m == (ESTE | OESTE) || m == 0) {
        g.sd = y - c; g.d = fabsf(g.sd); g.s = x; g.brazo = ESTE;
    } else if (m == (NORTE | SUR)) {
        g.sd = x - c; g.d = fabsf(g.sd); g.s = y; g.brazo = SUR;
    } else if (bits(m) == 2) {
        float ex = (m & ESTE) ? (float)M : 0.0f, ey = (m & SUR) ? (float)M : 0.0f;
        float r = sqrtf((x - ex) * (x - ex) + (y - ey) * (y - ey));
        g.sd = r - c; g.d = fabsf(g.sd);
        g.s = atan2f(fabsf(y - ey), fabsf(x - ex)) * c;
        g.brazo = -1;
    } else {
        /* tres o cuatro brazos: unión suave de los segmentos del centro a cada borde */
        float dmin = 1e9f, best = 1e9f;
        int b;
        for (b = 0; b < 4; b++) {
            float dd, sd, s;
            int bit = 1 << b;
            if (!(m & bit)) continue;
            if (bit == NORTE) { sd = x - c; s = c - y; }
            else if (bit == SUR) { sd = c - x; s = y - c; }
            else if (bit == ESTE) { sd = y - c; s = x - c; }
            else { sd = c - y; s = c - x; }
            dd = s < 0 ? sqrtf(sd * sd + s * s) : fabsf(sd);
            if (dd < best) { best = dd; g.sd = sd; g.s = s; g.brazo = bit; }
            dmin = dmin > 1e8f ? dd : smin(dmin, dd, 10.0f);
        }
        g.d = dmin;
        g.cruce = fabsf(x - c) < radio_cruce && fabsf(y - c) < radio_cruce;
    }
    return g;
}

#define ANCHO_CALZADA 17.0f
#define ANCHO_ACERA 5.0f

/* Pinta la carretera de forma m en la capa (alfa). puente: tablero sobre el agua. */
static void pintar_carretera(uint32_t *out, int m, int puente)
{
    int x, y;
    int multi = bits(m) >= 3;
    for (y = 0; y < M; y++) {
        for (x = 0; x < M; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            Geo g = geo(m, px, py, ANCHO_CALZADA + 1);
            uint32_t c;
            float borde = puente ? ANCHO_CALZADA + 3.5f : ANCHO_CALZADA + ANCHO_ACERA;
            float cob = clampf(borde + 0.5f - g.d, 0, 1);
            if (cob <= 0) {
                /* sombra del puente sobre el agua */
                if (puente && g.d < borde + 6) out[y * M + x] = 0x55000000u | 0x0b1a2a;
                continue;
            }
            if (g.d < ANCHO_CALZADA - 0.5f) {
                float n = ruido(px, py, 4, 77);
                c = lz_escala(argb(P_ASFALTO), 94 + (int)(n * 12));
                if (!multi || !g.cruce) {
                    /* eje discontinuo (no dentro del cruce) */
                    float s = g.s;
                    if (multi) s = g.s;          /* a lo largo del brazo */
                    if (fabsf(g.sd) < 1.1f && fmodf(s + 640.0f, 16.0f) < 9.0f && (!multi || g.s > ANCHO_CALZADA + 9))
                        c = argb(P_RAYA);
                }
                if (multi && !g.cruce && g.s > ANCHO_CALZADA + 1.5f && g.s < ANCHO_CALZADA + 7.5f &&
                    fabsf(g.sd) < ANCHO_CALZADA - 2.5f && fmodf(g.sd + 64.0f, 5.0f) < 2.6f)
                    c = argb(P_PASO);                               /* paso de cebra */
            } else if (g.d < ANCHO_CALZADA + 0.8f) {
                c = argb(puente ? 0x8e8a80u : P_BORDILLO);
            } else {
                c = argb(puente ? 0xcfcabdu : P_ACERA);
                if (!puente && fmodf(g.s + 640.0f, 8.0f) < 0.9f) c = lz_escala(c, 90);
            }
            out[y * M + x] = (c & 0xffffffu) | ((uint32_t)(cob * 255.0f + 0.5f) << 24);
        }
    }
}

static const uint32_t k_coches[] = { 0xd2493fu, 0xe9e7e0u, 0x3e6db3u, 0xe0b53au, 0x98a1aau, 0x30343au, 0x58a067u, 0xb05ca0u };

/* Un coche centrado en (cx, cy) mirando en (dx, dy). */
static void coche(Lienzo *l, float cx, float cy, float dx, float dy, uint32_t col)
{
    float lx = dx * 6.5f, ly = dy * 6.5f, wx = -dy * 3.6f, wy = dx * 3.6f;
    float p[8], q[8];
    p[0] = cx - lx - wx; p[1] = cy - ly - wy; p[2] = cx + lx - wx; p[3] = cy + ly - wy;
    p[4] = cx + lx + wx; p[5] = cy + ly + wy; p[6] = cx - lx + wx; p[7] = cy - ly + wy;
    {
        int i;
        for (i = 0; i < 8; i += 2) { q[i] = p[i] + 1.5f; q[i + 1] = p[i + 1] + 2.0f; }
    }
    lz_poligono(l, q, 4, 0x50000000u);                     /* sombra */
    lz_poligono(l, p, 4, argb(col));
    /* parabrisas y techo */
    lz_linea(l, cx + dx * 2.6f - wx * 0.75f, cy + dy * 2.6f - wy * 0.75f, cx + dx * 2.6f + wx * 0.75f,
             cy + dy * 2.6f + wy * 0.75f, 2.0f, 0xff1f2a36u);
    lz_linea(l, cx - dx * 3.2f - wx * 0.7f, cy - dy * 3.2f - wy * 0.7f, cx - dx * 3.2f + wx * 0.7f,
             cy - dy * 3.2f + wy * 0.7f, 1.4f, 0xc01f2a36u);
}

/* Coches de un tile de tráfico: f fotograma 0..3, dens 1 poco, 2 mucho. */
static void pintar_trafico(uint32_t *out, int m, int f, int dens, int semilla)
{
    Lienzo l = { out, M, M };
    float c = M / 2.0f, carril = 8.5f;
    int k, n = dens == 2 ? 2 : 1;

    if (m == (ESTE | OESTE) || m == (NORTE | SUR)) {
        int h = m == (ESTE | OESTE);
        for (k = 0; k < n; k++) {
            float base = (float)((hash3(semilla, k, 1) % 64u)) + k * 32.0f;
            float a = fmodf(base + f * 16.0f, 64.0f), b = fmodf(base + 24.0f + 64.0f - f * 16.0f, 64.0f);
            int o;
            for (o = -1; o <= 1; o++) {
                uint32_t c1 = k_coches[hash3(semilla, k, 2) % 8u], c2 = k_coches[hash3(semilla, k, 3) % 8u];
                if (h) {
                    coche(&l, a + o * 64.0f, c + carril, 1, 0, c1);
                    coche(&l, b + o * 64.0f, c - carril, -1, 0, c2);
                } else {
                    coche(&l, c - carril, a + o * 64.0f, 0, 1, c1);
                    coche(&l, c + carril, b + o * 64.0f, 0, -1, c2);
                }
            }
        }
    } else if (bits(m) == 2) {
        float ex = (m & ESTE) ? (float)M : 0.0f, ey = (m & SUR) ? (float)M : 0.0f;
        for (k = 0; k < n; k++) {
            int lado;
            for (lado = 0; lado < 2; lado++) {
                float r = c + (lado ? carril : -carril);
                float t = fmodf(0.25f + k * 0.5f + (lado ? f : 4 - f) * 0.25f, 1.0f) * 1.5707963f;
                float sx = ex == 0 ? 1.0f : -1.0f, sy = ey == 0 ? 1.0f : -1.0f;
                float px = ex + sx * r * lz_coseno(t), py = ey + sy * r * lz_seno(t);
                float tx = -sx * lz_seno(t), ty = sy * lz_coseno(t);
                coche(&l, px, py, tx, ty, k_coches[hash3(semilla, k * 2 + lado, 4) % 8u]);
            }
        }
    } else {
        int b;
        for (b = 0; b < 4; b++) {
            int bit = 1 << b;
            float dx, dy, d;
            if (!(m & bit)) continue;
            dx = bit == ESTE ? 1.0f : (bit == OESTE ? -1.0f : 0.0f);
            dy = bit == SUR ? 1.0f : (bit == NORTE ? -1.0f : 0.0f);
            /* entrando al cruce por su carril derecho, parado antes del paso de cebra */
            d = 32.0f - (float)((f + b) & 1) * 2.5f;
            coche(&l, c + dx * d + dy * carril, c + dy * d - dx * carril, -dx, -dy, k_coches[hash3(semilla, b, 5) % 8u]);
            if (dens == 2) {
                d = 22.0f + (float)((f * 9 + b * 5) % 12);
                coche(&l, c + dx * d - dy * carril, c + dy * d + dx * carril, dx, dy, k_coches[hash3(semilla, b, 6) % 8u]);
            }
        }
    }
}

/* Vía de tren de forma m. sobre_calzada: sin balasto (cruce con carretera). puente: tablero de acero. */
static void pintar_via(uint32_t *out, int m, int sobre_calzada, int puente)
{
    int x, y;
    Lienzo l = { out, M, M };
    for (y = 0; y < M; y++) {
        for (x = 0; x < M; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            Geo g = geo(m, px, py, 0);
            float ancho = puente ? 14.0f : 12.5f, cob = clampf(ancho + 0.5f - g.d, 0, 1);
            uint32_t c;
            if (sobre_calzada || cob <= 0) {
                if (puente && cob <= 0 && g.d < ancho + 6) lz_punto(&l, x, y, 0xff0b1a2au, 80);
                continue;
            }
            if (puente) {
                c = g.d > ancho - 2.0f ? argb(0x9aa0a6u) : argb(0x55595fu);
            } else {
                uint32_t h = hash3(x / 2, y / 2, 9);
                c = lz_escala(argb(P_BALASTO), 88 + (int)(h % 24u));
            }
            lz_punto(&l, x, y, c, (int)(cob * 255.0f));
        }
    }
    /* traviesas y carriles */
    for (y = 0; y < M; y++) {
        for (x = 0; x < M; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            Geo g = geo(m, px, py, 0);
            if (g.d < 10.5f && fmodf(g.s + 640.0f, 8.0f) < 3.4f) lz_punto(&l, x, y, argb(P_TRAVIESA), (int)(clampf(10.5f - g.d, 0, 1) * 255));
        }
    }
    for (y = 0; y < M; y++) {
        for (x = 0; x < M; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            Geo g = geo(m, px, py, 0);
            float r1 = fabsf(g.sd - 5.5f), r2 = fabsf(g.sd + 5.5f), r = r1 < r2 ? r1 : r2;
            if (r < 1.6f) {
                uint32_t c = r < 0.6f ? argb(P_RIEL) : argb(0x6d737au);
                lz_punto(&l, x, y, c, (int)(clampf(1.6f - r, 0, 1) * 255));
            }
        }
    }
}

/* Cable eléctrico de forma m: dos hilos por brazo y un poste en el centro (si poste). */
static void pintar_cable(uint32_t *out, int m, int poste, int sobre_agua)
{
    Lienzo l = { out, M, M };
    float c = M / 2.0f;
    int b, sombra;
    if (m == 0) m = ESTE | OESTE;
    for (sombra = 1; sombra >= 0; sombra--) {
        float o = sombra ? 4.0f : 0.0f;
        uint32_t col = sombra ? 0x38000000u : 0xe0000000u | P_CABLE;
        if (bits(m) == 2 && m != (ESTE | OESTE) && m != (NORTE | SUR)) {
            /* esquina: los hilos hacen la curva */
            float ex = (m & ESTE) ? (float)M : 0.0f, ey = (m & SUR) ? (float)M : 0.0f;
            float a0 = ex > 0 ? (ey > 0 ? 3.14159f : 1.5708f) : (ey > 0 ? -1.5708f : 0.0f);
            lz_arco(&l, ex + o, ey + o, c - 4.5f, a0, a0 + 1.5708f, 1.4f, col);
            lz_arco(&l, ex + o, ey + o, c + 4.5f, a0, a0 + 1.5708f, 1.4f, col);
        } else {
            for (b = 0; b < 4; b++) {
                int bit = 1 << b;
                float dx, dy;
                if (!(m & bit)) continue;
                dx = bit == ESTE ? 1.0f : (bit == OESTE ? -1.0f : 0.0f);
                dy = bit == SUR ? 1.0f : (bit == NORTE ? -1.0f : 0.0f);
                lz_linea(&l, c - dy * 4.5f + o, c + dx * 4.5f + o, c + dx * c - dy * 4.5f + o, c + dy * c + dx * 4.5f + o, 1.4f, col);
                lz_linea(&l, c + dy * 4.5f + o, c - dx * 4.5f + o, c + dx * c + dy * 4.5f + o, c + dy * c - dx * 4.5f + o, 1.4f, col);
            }
        }
        if (poste) {
            if (sombra) {
                lz_rect(&l, c - 3.5f + 5, c - 3.5f + 6, c + 3.5f + 5, c + 3.5f + 6, 2.0f, 0x50000000u);
            } else {
                if (sobre_agua) lz_circulo(&l, c, c, 7.0f, 0xff9c9a90u);
                lz_rect(&l, c - 3.5f, c - 3.5f, c + 3.5f, c + 3.5f, 2.0f, argb(P_POSTE));
                lz_rect(&l, c - 2.0f, c - 3.0f, c + 1.0f, c, 1.0f, argb(0x9c8a70u));
            }
        }
    }
}

/* ------------------------------------------------------------------ */
/* Solares de zona, parques y fuentes                                    */
/* ------------------------------------------------------------------ */

static void pintar_solar(uint32_t *out, int t, int base, uint32_t fondo, uint32_t zona, char ch)
{
    Lienzo l = { out, M, M };
    int k = t - base, i = k % 3, j = k / 3, x, y;
    for (y = 0; y < M; y++) {
        for (x = 0; x < M; x++) {
            uint32_t c = fondo == P_CESPED_A ? cesped(x, y) : lz_escala(argb(fondo), 96 + (int)(ruido((float)x, (float)y, 8, 5) * 8));
            out[y * M + x] = c;
        }
    }
    /* contorno discontinuo de la zona por fuera del bloque de 3x3 */
    {
        float in = 5.0f, g = 2.6f;
        uint32_t col = 0xe0000000u | zona;
        for (x = 0; x < M; x += 12) {
            if (j == 0) lz_linea(&l, (float)x + 1, in, (float)x + 7, in, g, col);
            if (j == 2) lz_linea(&l, (float)x + 1, M - in, (float)x + 7, M - in, g, col);
        }
        for (y = 0; y < M; y += 12) {
            if (i == 0) lz_linea(&l, in, (float)y + 1, in, (float)y + 7, g, col);
            if (i == 2) lz_linea(&l, M - in, (float)y + 1, M - in, (float)y + 7, g, col);
        }
    }
    if (i == 1 && j == 1) {
        lz_circulo(&l, 33.5f, 34.5f, 17.0f, 0x40000000u);
        lz_circulo(&l, 32, 32, 17.0f, argb(zona));
        lz_anillo(&l, 32, 32, 17.0f, 2.0f, argb(lz_escala(argb(zona), 125)));
        lz_letra(&l, ch, 32, 32, 17.0f, 0xffffffffu);
    }
}

static void arbol_suelto(Lienzo *l, float x, float y, float r)
{
    int py, px;
    lz_circulo(l, x + r * 0.35f, y + r * 0.45f, r, 0x48000000u);
    for (py = (int)(y - r) - 1; py <= (int)(y + r) + 1; py++) {
        for (px = (int)(x - r) - 1; px <= (int)(x + r) + 1; px++) {
            float dx = (px + 0.5f - x) / r, dy = (py + 0.5f - y) / r, d = dx * dx + dy * dy;
            if (d < 1.0f) {
                int cob = (int)(clampf((1.0f - sqrtf(d)) * r + 0.5f, 0, 1) * 255);
                lz_punto(l, px, py, copa(0, dx, dy, px & (M - 1), py & (M - 1)), cob);
            }
        }
    }
}

static void pintar_parque(uint32_t *out, int t)
{
    Lienzo l = { out, M, M };
    int x, y;
    for (y = 0; y < M; y++) {
        for (x = 0; x < M; x++) {
            out[y * M + x] = lz_mezcla(cesped(x, y), argb(P_CESPED_PAR), 150);
        }
    }
    switch (t & 3) {
        case 0:
            arbol_suelto(&l, 20, 20, 12); arbol_suelto(&l, 45, 42, 13);
            break;
        case 1:
            lz_linea(&l, -2, 40, 66, 26, 6.0f, argb(0xd6cdb4u));
            arbol_suelto(&l, 18, 16, 11); arbol_suelto(&l, 46, 50, 11);
            break;
        case 2:
            for (x = 0; x < 9; x++) {
                uint32_t h = hash3(x, t, 3);
                lz_circulo(&l, 8.0f + (float)(h % 48u), 8.0f + (float)((h >> 8) % 48u), 2.2f,
                           argb((h >> 16) & 1 ? 0xe9d36au : 0xe78fa8u));
            }
            arbol_suelto(&l, 40, 22, 13);
            break;
        default:
            arbol_suelto(&l, 16, 44, 11); arbol_suelto(&l, 34, 18, 12); arbol_suelto(&l, 50, 46, 10);
            break;
    }
}

static void pintar_fuente(uint32_t *out, int f)
{
    Lienzo l = { out, M, M };
    int x, y;
    for (y = 0; y < M; y++) {
        for (x = 0; x < M; x++) out[y * M + x] = lz_mezcla(cesped(x, y), argb(P_CESPED_PAR), 150);
    }
    lz_circulo(&l, 32, 32, 26, argb(0xd5cdb8u));
    lz_circulo(&l, 33, 34, 17, 0x40000000u);
    lz_circulo(&l, 32, 32, 16, argb(0x9fb3bfu));
    lz_circulo(&l, 32, 32, 13.5f, argb(0x5e9cc6u));
    lz_circulo(&l, 32, 32, 3.0f + (f & 3) * 1.5f, 0xd0eaf4f8u);
    lz_anillo(&l, 32, 32, 7.0f + (f & 3) * 1.5f, 1.2f, 0x90eaf4f8u);
}

/* ------------------------------------------------------------------ */
/* Clasificación                                                        */
/* ------------------------------------------------------------------ */

int arte_clase(int t)
{
    if (t >= MP_RIVER && t <= MP_LASTRIVEDGE) return ARTE_AGUA;
    if (t >= MP_TREEBASE && t <= MP_UNUSED_TRASH2) return ARTE_BOSQUE;
    if (t >= MP_HBRIDGE && t <= MP_LASTROAD + 1) {
        int f = (t - MP_HBRIDGE) & 15;
        return (f == 0 || f == 1 || f == 15) ? ARTE_AGUA : ARTE_TIERRA;
    }
    if (t == MP_HPOWER || t == MP_VPOWER || t == MP_HRAIL || t == MP_VRAIL) return ARTE_AGUA;
    if ((t >= MP_HBRDG0 && t <= MP_HBRDG3) || (t >= MP_VBRDG0 && t <= MP_VBRDG3)) return ARTE_AGUA;
    return ARTE_TIERRA;
}

int arte_tipo(int t)
{
    if (t <= MP_UNUSED_TRASH2) return ARTE_NATURAL;
    if (t >= MP_HBRIDGE && t <= MP_LASTROAD + 1) return ARTE_ALFA;
    if (t >= MP_HPOWER && t <= MP_LASTRAIL) return t == MP_UNUSED_TRASH6 ? ARTE_OPACO : ARTE_ALFA;
    if (t == MP_ROADVPOWERH) return ARTE_ALFA;
    if ((t >= MP_HBRDG0 && t <= MP_HBRDG3) || (t >= MP_VBRDG0 && t <= MP_VBRDG3)) return ARTE_ALFA;
    return ARTE_OPACO;
}

/* Forma (bits de brazos) de cada uno de los 16 tiles de un bloque de carretera y de los cables/vías. */
static const int k_forma_carretera[16] = { 10, 5, 10, 5, 3, 6, 12, 9, 11, 7, 14, 13, 15, 10, 5, 0 };
static const int k_forma_linea[11] = { 10, 5, 3, 6, 12, 9, 11, 7, 14, 13, 15 };   /* LH.., LV.., ... LV..10 */

/* El maestro de 64x64 de un tile (no natural). */
static void maestro(int t, uint32_t *out)
{
    memset(out, 0, M * M * 4);
    if (t >= MP_WOODS2 && t <= MP_WOODS5) { pintar_parque(out, t); return; }
    if (t >= MP_HBRIDGE && t <= MP_LASTROAD + 1) {
        int f = (t - MP_HBRIDGE) & 15, blq = (t - MP_HBRIDGE) >> 4, m = k_forma_carretera[f];
        if (f == 15) return;                                   /* puente levadizo abierto: solo agua */
        pintar_carretera(out, m, f <= 1);
        if (f == 13) pintar_cable(out, NORTE | SUR, 0, 0);
        if (f == 14) pintar_cable(out, ESTE | OESTE, 0, 0);
        if (blq >= 1 && blq <= 8) pintar_trafico(out, m, (blq - 1) & 3, blq >= 5 ? 2 : 1, f + 1);
        return;
    }
    if (t == MP_ROADVPOWERH) { pintar_carretera(out, NORTE | SUR, 0); pintar_cable(out, ESTE | OESTE, 0, 0); return; }
    /* sobre el agua el motor pone VPOWER si el vecino que conduce está a los lados (cable horizontal) y HPOWER si está
     * arriba o abajo (cable vertical) */
    if (t == MP_HPOWER || t == MP_VPOWER) { pintar_cable(out, t == MP_VPOWER ? 10 : 5, 1, 1); return; }
    if (t >= MP_LHPOWER && t <= MP_LVPOWER10) { pintar_cable(out, k_forma_linea[t - MP_LHPOWER], 1, 0); return; }
    if (t == MP_RAILHPOWERV) { pintar_via(out, ESTE | OESTE, 0, 0); pintar_cable(out, NORTE | SUR, 0, 0); return; }
    if (t == MP_RAILVPOWERH) { pintar_via(out, NORTE | SUR, 0, 0); pintar_cable(out, ESTE | OESTE, 0, 0); return; }
    if (t == MP_HRAIL || t == MP_VRAIL) { pintar_via(out, t == MP_HRAIL ? 10 : 5, 0, 1); return; }
    if (t >= MP_LHRAIL && t <= MP_LVRAIL10) { pintar_via(out, k_forma_linea[t - MP_LHRAIL], 0, 0); return; }
    if (t == MP_HRAILROAD) { pintar_carretera(out, NORTE | SUR, 0); pintar_via(out, ESTE | OESTE, 1, 0); return; }
    if (t == MP_VRAILROAD) { pintar_carretera(out, ESTE | OESTE, 0); pintar_via(out, NORTE | SUR, 1, 0); return; }
    if ((t >= MP_HBRDG0 && t <= MP_HBRDG3) || (t >= MP_VBRDG0 && t <= MP_VBRDG3)) {
        int h = t <= MP_HBRDG3, f = h ? t - MP_HBRDG0 : t - MP_VBRDG0;
        if (f == 0) pintar_carretera(out, h ? 10 : 5, 1);
        else {
            Lienzo l = { out, M, M };
            lz_rect(&l, 26, 26, 38, 38, 3, argb(0x8e8a80u));   /* pilar del puente levadizo, abierto */
        }
        return;
    }
    if (t >= MP_RESBASE && t < MP_RESBASE + 9) { pintar_solar(out, t, MP_RESBASE, P_CESPED_A, C_ZONA_R, 'R'); return; }
    if (t >= MP_COMBASE && t < MP_COMBASE + 9) { pintar_solar(out, t, MP_COMBASE, P_LOTE_COM, C_ZONA_C, 'C'); return; }
    if (t >= MP_INDBASE && t < MP_INDBASE + 9) { pintar_solar(out, t, MP_INDBASE, P_LOTE_IND, C_ZONA_I, 'I'); return; }
    if (t >= MP_FOUNTAIN && t < MP_FOUNTAIN + 4) { pintar_fuente(out, t - MP_FOUNTAIN); return; }
    escalar_arte(t, out);
}

/* ------------------------------------------------------------------ */
/* API                                                                  */
/* ------------------------------------------------------------------ */

int arte_iniciar(const uint32_t *atlas, const uint32_t *sprites)
{
    arte_fin();
    g_atlas = malloc(512 * 512 * 4);
    if (g_atlas == NULL) return -1;
    memcpy(g_atlas, atlas, 512 * 512 * 4);
    if (sprites != NULL) {
        g_spr = malloc(768 * 384 * 4);
        if (g_spr != NULL) memcpy(g_spr, sprites, 768 * 384 * 4);
    }
    memset(g_medio_ok, 0, sizeof(g_medio_ok));
    return 0;
}

void arte_soltar_zoom(int z)
{
    int i;
    if (z < 0 || z >= ARTE_NZOOM) return;
    for (i = 0; i < MP_TILE_COUNT; i++) { free(g_tile[z][i]); g_tile[z][i] = NULL; }
    for (i = 0; i < 81 * 4; i++) { free(g_dual[z][i]); g_dual[z][i] = NULL; }
    for (i = 0; i < 8 * 16; i++) { free(g_sprc[z][i]); g_sprc[z][i] = NULL; }
}

/* D674c: con la interfaz ampliada (pantallas grandes) la casilla de 32 px lógicos mide 32 * k reales, para que el mapa salga
 * nítido y no escalado por la SDL. Los lados siguen siendo pares (los tiles duales se parten en cuartos). Tope: 128 px. */
void arte_escala(int k4)
{
    int z;
    if (k4 < 4) k4 = 4;
    for (z = 0; z < ARTE_NZOOM; z++) {
        int l = arte_base[z] * k4 / 4;
        if (l > 128) l = 128;
        l &= ~1;
        if (l != arte_lado[z]) {
            arte_soltar_zoom(z);
            arte_lado[z] = l;
        }
    }
}

void arte_fin(void)
{
    int z;
    for (z = 0; z < ARTE_NZOOM; z++) arte_soltar_zoom(z);
    free(g_atlas); g_atlas = NULL;
    free(g_spr); g_spr = NULL;
}

static uint32_t *a_zoom(int z, const uint32_t *m64)
{
    int s = arte_lado[z];
    uint32_t *p = malloc((size_t)s * s * 4);
    if (p == NULL) return NULL;
    if (s == M) memcpy(p, m64, M * M * 4);
    else reducir(m64, M, M, p, s, s);
    return p;
}

const uint32_t *arte_tile(int z, int t)
{
    static uint32_t m64[M * M];
    t &= MP_LOMASK;
    if (z < 0 || z >= ARTE_NZOOM || g_atlas == NULL || arte_tipo(t) == ARTE_NATURAL) return NULL;
    if (g_tile[z][t] == NULL) {
        maestro(t, m64);
        g_tile[z][t] = a_zoom(z, m64);
    }
    return g_tile[z][t];
}

const uint32_t *arte_dual(int z, int c00, int c10, int c01, int c11, int par)
{
    static uint32_t m64[M * M];
    int k = (c00 + 3 * c10 + 9 * c01 + 27 * c11) * 4 + (par & 3);
    if (z < 0 || z >= ARTE_NZOOM || k < 0 || k >= 81 * 4) return NULL;
    if (g_dual[z][k] == NULL) {
        gen_dual(c00, c10, c01, c11, par & 3, m64);
        g_dual[z][k] = a_zoom(z, m64);
    }
    return g_dual[z][k];
}

int arte_sprite(int z, int tipo, int frame, ArteImg *o)
{
    int k = (tipo - 1) * 16 + (frame - 1), s;
    if (z < 0 || z >= ARTE_NZOOM || tipo < 1 || tipo > 8 || frame < 1 || frame > 16 || g_spr == NULL) return -1;
    s = arte_lado[z] * 3;
    if (g_sprc[z][k] == NULL) {
        static uint32_t c48[48 * 48], c96[96 * 96], c192[192 * 192];
        int x, y, ox = (frame - 1) * 48, oy = (tipo - 1) * 48;
        for (y = 0; y < 48; y++) {
            for (x = 0; x < 48; x++) c48[y * 48 + x] = graduar(g_spr[(oy + y) * 768 + ox + x], -1);
        }
        /* el color de los píxeles transparentes, de sus vecinos (sin halo oscuro al mezclar) */
        for (y = 0; y < 48; y++) {
            for (x = 0; x < 48; x++) {
                if ((c48[y * 48 + x] >> 24) == 0) {
                    int dx, dy, n = 0;
                    unsigned r = 0, g = 0, b = 0;
                    for (dy = -1; dy <= 1; dy++) {
                        for (dx = -1; dx <= 1; dx++) {
                            int xx = x + dx, yy = y + dy;
                            uint32_t p;
                            if (xx < 0 || yy < 0 || xx >= 48 || yy >= 48) continue;
                            p = c48[yy * 48 + xx];
                            if ((p >> 24) == 255) { r += (p >> 16) & 255; g += (p >> 8) & 255; b += p & 255; n++; }
                        }
                    }
                    if (n) c48[y * 48 + x] = ((r / n) << 16) | ((g / n) << 8) | (b / n);
                }
            }
        }
        xbr2x(c48, 48, 48, c96);
        xbr2x(c96, 96, 96, c192);
        g_sprc[z][k] = malloc((size_t)s * s * 4);
        if (g_sprc[z][k] == NULL) return -1;
        if (s == 192) memcpy(g_sprc[z][k], c192, sizeof(c192));
        else reducir(c192, 192, 192, g_sprc[z][k], s, s);
    }
    o->px = g_sprc[z][k];
    o->w = o->h = s;
    return 0;
}

uint32_t arte_color_medio(int t)
{
    t &= MP_LOMASK;
    if (g_atlas == NULL) return 0xff000000u;
    if (!g_medio_ok[t]) {
        uint32_t c;
        int cl = arte_clase(t), tipo = arte_tipo(t);
        if (tipo == ARTE_NATURAL) {
            c = cl == ARTE_AGUA ? P_AGUA : (cl == ARTE_BOSQUE ? P_COPA : P_CESPED_A);
        } else if ((t >= MP_HBRIDGE && t <= MP_LASTROAD) || t == MP_ROADVPOWERH || t == MP_HRAILROAD || t == MP_VRAILROAD) {
            c = cl == ARTE_AGUA && ((t - MP_HBRIDGE) & 15) == 15 ? P_AGUA : 0x6d7078u;
        } else if (t >= MP_HPOWER && t <= MP_RAILVPOWERH) {
            c = cl == ARTE_AGUA ? P_AGUA : 0x8a9a6au;
        } else if (t >= MP_HRAIL && t <= MP_LASTRAIL) {
            c = 0x8e7a66u;
        } else if (t >= MP_WOODS2 && t <= MP_WOODS5) {
            c = P_CESPED_PAR;
        } else {
            unsigned r = 0, g = 0, b = 0;
            int x, y;
            for (y = 0; y < 16; y++) {
                for (x = 0; x < 16; x++) {
                    uint32_t p = graduar(atlas_px(t, x, y), t);
                    r += (p >> 16) & 255; g += (p >> 8) & 255; b += p & 255;
                }
            }
            c = ((r / 256) << 16) | ((g / 256) << 8) | (b / 256);
        }
        g_medio[t] = argb(c);
        g_medio_ok[t] = 1;
    }
    return g_medio[t];
}
