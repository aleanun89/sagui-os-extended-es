/* pintura.c
 *
 * Micropolis para SaguiOS (D660) -- dibujo vectorial suavizado sobre un lienzo ARGB (ver pintura.h).
 *
 * Cada figura recorre su caja y, para cada píxel, calcula la distancia con signo d al borde (negativa dentro);
 * la cobertura es clamp(0,5 - d): un píxel de borde suave, sin muestreo múltiple.
 */

#include "pintura.h"

#include <math.h>
#include <stddef.h>

float lz_seno(float a) { return sinf(a); }
float lz_coseno(float a) { return cosf(a); }

uint32_t lz_mezcla(uint32_t a, uint32_t b, int t)
{
    uint32_t r = 0;
    int s;
    if (t <= 0) return a;
    if (t >= 255) return b;
    for (s = 0; s < 32; s += 8) {
        int x = (int)((a >> s) & 255u), y = (int)((b >> s) & 255u);
        r |= (uint32_t)(x + ((y - x) * t + 127) / 255) << s;
    }
    return r;
}

uint32_t lz_escala(uint32_t c, int pct)
{
    uint32_t r = c & 0xff000000u;
    int s;
    for (s = 0; s < 24; s += 8) {
        int v = (int)((c >> s) & 255u);
        v = pct <= 100 ? v * pct / 100 : v + (255 - v) * (pct - 100) / 100;
        if (v > 255) v = 255;
        if (v < 0) v = 0;
        r |= (uint32_t)v << s;
    }
    return r;
}

void lz_limpiar(Lienzo *l, uint32_t c)
{
    int i, n = l->w * l->h;
    for (i = 0; i < n; i++) l->px[i] = c;
}

void lz_punto(Lienzo *l, int x, int y, uint32_t col, int cob)
{
    uint32_t *p, d;
    unsigned sa, da, oa;
    unsigned r, g, b;

    if (x < 0 || y < 0 || x >= l->w || y >= l->h || cob <= 0) return;
    sa = ((col >> 24) * (unsigned)(cob > 255 ? 255 : cob) + 127) / 255;
    if (sa == 0) return;
    p = &l->px[y * l->w + x];
    d = *p;
    if (sa >= 255) { *p = col | 0xff000000u; return; }
    da = d >> 24;
    oa = sa + (da * (255 - sa) + 127) / 255;
    if (oa == 0) { *p = 0; return; }
    /* «sobre» sin premultiplicar: c = (cs*as + cd*ad*(1-as)) / ao */
    {
        unsigned kd = da * (255 - sa) / 255;
        r = (((col >> 16) & 255) * sa + ((d >> 16) & 255) * kd) / oa;
        g = (((col >> 8) & 255) * sa + ((d >> 8) & 255) * kd) / oa;
        b = ((col & 255) * sa + (d & 255) * kd) / oa;
    }
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    *p = (oa << 24) | (r << 16) | (g << 8) | b;
}

static int cobertura(float d)
{
    float c = 0.5f - d;
    if (c <= 0.0f) return 0;
    if (c >= 1.0f) return 255;
    return (int)(c * 255.0f + 0.5f);
}

/* Recorre la caja [x0,x1)x[y0,y1) (recortada al lienzo) con una función de distancia. */
typedef float (*FnDist)(const void *ctx, float x, float y);

static void rellenar(Lienzo *l, float fx0, float fy0, float fx1, float fy1, FnDist fn, const void *ctx, uint32_t col)
{
    int x0 = (int)floorf(fx0) - 1, y0 = (int)floorf(fy0) - 1, x1 = (int)ceilf(fx1) + 1, y1 = (int)ceilf(fy1) + 1;
    int x, y;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > l->w) x1 = l->w;
    if (y1 > l->h) y1 = l->h;
    for (y = y0; y < y1; y++) {
        for (x = x0; x < x1; x++) {
            int c = cobertura(fn(ctx, x + 0.5f, y + 0.5f));
            if (c) lz_punto(l, x, y, col, c);
        }
    }
}

/* ---- figuras ---- */

typedef struct { float cx, cy, r, g; } Circ;

static float d_circulo(const void *c, float x, float y)
{
    const Circ *k = c;
    return sqrtf((x - k->cx) * (x - k->cx) + (y - k->cy) * (y - k->cy)) - k->r;
}

static float d_anillo(const void *c, float x, float y)
{
    const Circ *k = c;
    return fabsf(sqrtf((x - k->cx) * (x - k->cx) + (y - k->cy) * (y - k->cy)) - k->r) - k->g * 0.5f;
}

void lz_circulo(Lienzo *l, float cx, float cy, float r, uint32_t col)
{
    Circ k = { cx, cy, r, 0 };
    rellenar(l, cx - r, cy - r, cx + r, cy + r, d_circulo, &k, col);
}

void lz_anillo(Lienzo *l, float cx, float cy, float r, float grosor, uint32_t col)
{
    Circ k = { cx, cy, r, grosor };
    float e = r + grosor;
    rellenar(l, cx - e, cy - e, cx + e, cy + e, d_anillo, &k, col);
}

typedef struct { float cx, cy, hx, hy, r, g; } RectR;

static float d_rect(const void *c, float x, float y)
{
    const RectR *k = c;
    float qx = fabsf(x - k->cx) - (k->hx - k->r), qy = fabsf(y - k->cy) - (k->hy - k->r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    float dentro = qx > qy ? qx : qy;
    if (dentro > 0) dentro = 0;
    return sqrtf(ox * ox + oy * oy) + dentro - k->r;
}

static float d_marco(const void *c, float x, float y)
{
    const RectR *k = c;
    return fabsf(d_rect(c, x, y) + k->g * 0.5f) - k->g * 0.5f;
}

void lz_rect(Lienzo *l, float x0, float y0, float x1, float y1, float radio, uint32_t col)
{
    RectR k;
    k.cx = (x0 + x1) * 0.5f; k.cy = (y0 + y1) * 0.5f;
    k.hx = (x1 - x0) * 0.5f; k.hy = (y1 - y0) * 0.5f;
    if (radio > k.hx) radio = k.hx;
    if (radio > k.hy) radio = k.hy;
    k.r = radio < 0 ? 0 : radio; k.g = 0;
    rellenar(l, x0, y0, x1, y1, d_rect, &k, col);
}

void lz_marco(Lienzo *l, float x0, float y0, float x1, float y1, float radio, float grosor, uint32_t col)
{
    RectR k;
    k.cx = (x0 + x1) * 0.5f; k.cy = (y0 + y1) * 0.5f;
    k.hx = (x1 - x0) * 0.5f; k.hy = (y1 - y0) * 0.5f;
    if (radio > k.hx) radio = k.hx;
    if (radio > k.hy) radio = k.hy;
    k.r = radio < 0 ? 0 : radio; k.g = grosor;
    rellenar(l, x0, y0, x1, y1, d_marco, &k, col);
}

typedef struct { float ax, ay, bx, by, r; } Seg;

static float d_seg(const void *c, float x, float y)
{
    const Seg *k = c;
    float px = x - k->ax, py = y - k->ay, dx = k->bx - k->ax, dy = k->by - k->ay;
    float ll = dx * dx + dy * dy, t = ll > 0 ? (px * dx + py * dy) / ll : 0;
    if (t < 0) t = 0;
    if (t > 1) t = 1;
    px -= dx * t; py -= dy * t;
    return sqrtf(px * px + py * py) - k->r;
}

void lz_linea(Lienzo *l, float x0, float y0, float x1, float y1, float grosor, uint32_t col)
{
    Seg k = { x0, y0, x1, y1, grosor * 0.5f };
    float e = k.r + 1;
    rellenar(l, (x0 < x1 ? x0 : x1) - e, (y0 < y1 ? y0 : y1) - e, (x0 > x1 ? x0 : x1) + e, (y0 > y1 ? y0 : y1) + e,
             d_seg, &k, col);
}

typedef struct { const float *xy; int n; } Pol;

static float d_pol(const void *c, float x, float y)
{
    const Pol *k = c;
    float dmin = 1e9f;
    int i, j, dentro = 0;
    for (i = 0, j = k->n - 1; i < k->n; j = i++) {
        float xi = k->xy[2 * i], yi = k->xy[2 * i + 1], xj = k->xy[2 * j], yj = k->xy[2 * j + 1];
        float dx = xi - xj, dy = yi - yj, px = x - xj, py = y - yj;
        float ll = dx * dx + dy * dy, t = ll > 0 ? (px * dx + py * dy) / ll : 0, d;
        if (t < 0) t = 0;
        if (t > 1) t = 1;
        px -= dx * t; py -= dy * t;
        d = px * px + py * py;
        if (d < dmin) dmin = d;
        if (((yi > y) != (yj > y)) && (x < (xj - xi) * (y - yi) / (yj - yi) + xi)) dentro = !dentro;
    }
    dmin = sqrtf(dmin);
    return dentro ? -dmin : dmin;
}

void lz_poligono(Lienzo *l, const float *xy, int n, uint32_t col)
{
    Pol k = { xy, n };
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    int i;
    for (i = 0; i < n; i++) {
        if (xy[2 * i] < x0) x0 = xy[2 * i];
        if (xy[2 * i] > x1) x1 = xy[2 * i];
        if (xy[2 * i + 1] < y0) y0 = xy[2 * i + 1];
        if (xy[2 * i + 1] > y1) y1 = xy[2 * i + 1];
    }
    rellenar(l, x0, y0, x1, y1, d_pol, &k, col);
}

void lz_arco(Lienzo *l, float cx, float cy, float r, float a0, float a1, float grosor, uint32_t col)
{
    int i, n = (int)(fabsf(a1 - a0) * r / 3.0f) + 2;
    float px = cx + r * cosf(a0), py = cy + r * sinf(a0);
    /* segmentos cortos con extremos redondos: el solape no se nota porque la tinta es opaca o se pinta una vez */
    for (i = 1; i <= n; i++) {
        float a = a0 + (a1 - a0) * i / n;
        float qx = cx + r * cosf(a), qy = cy + r * sinf(a);
        lz_linea(l, px, py, qx, qy, grosor, col);
        px = qx; py = qy;
    }
}

void lz_pegar(Lienzo *l, const uint32_t *src, int sw, int sh, int x, int y)
{
    int i, j;
    for (j = 0; j < sh; j++) {
        for (i = 0; i < sw; i++) {
            uint32_t c = src[j * sw + i];
            if (c >> 24) lz_punto(l, x + i, y + j, c | 0xff000000u, (int)(c >> 24));
        }
    }
}

void lz_letra(Lienzo *l, char ch, float cx, float cy, float h, uint32_t col)
{
    float g = h * 0.17f, w = h * 0.36f, t = cy - h / 2, b = cy + h / 2;
    if (ch == 'I') {
        lz_linea(l, cx, t, cx, b, g, col);
        lz_linea(l, cx - w * 0.6f, t, cx + w * 0.6f, t, g, col);
        lz_linea(l, cx - w * 0.6f, b, cx + w * 0.6f, b, g, col);
    } else if (ch == 'C') {
        lz_arco(l, cx + w * 0.15f, cy, h * 0.42f, 0.75f, 5.53f, g, col);
    } else if (ch == 'R') {
        float x0 = cx - w * 0.7f;
        lz_linea(l, x0, t, x0, b, g, col);
        lz_linea(l, x0, t, cx + w * 0.05f, t, g, col);
        lz_linea(l, x0, cy, cx + w * 0.05f, cy, g, col);
        lz_arco(l, cx + w * 0.05f, t + h * 0.25f, h * 0.25f, -1.5708f, 1.5708f, g, col);
        lz_linea(l, cx - w * 0.1f, cy, cx + w * 0.75f, b, g, col);
    } else if (ch == 'P') {               /* D674: la del aparcamiento (la R sin la pata) */
        float x0 = cx - w * 0.6f;
        lz_linea(l, x0, t, x0, b, g, col);
        lz_linea(l, x0, t, cx + w * 0.1f, t, g, col);
        lz_linea(l, x0, cy + h * 0.05f, cx + w * 0.1f, cy + h * 0.05f, g, col);
        lz_arco(l, cx + w * 0.1f, t + h * 0.275f, h * 0.275f, -1.5708f, 1.5708f, g, col);
    } else if (ch == '?') {
        lz_arco(l, cx, t + h * 0.27f, h * 0.27f, 3.4f, 7.1f, g, col);
        lz_linea(l, cx, t + h * 0.55f, cx, t + h * 0.68f, g, col);
        lz_circulo(l, cx, b - g * 0.5f, g * 0.62f, col);
    } else if (ch == '$') {
        lz_arco(l, cx, t + h * 0.3f, h * 0.22f, 1.2f, 4.71f, g * 0.9f, col);
        lz_arco(l, cx, b - h * 0.3f, h * 0.22f, -1.94f, 1.57f, g * 0.9f, col);
        lz_linea(l, cx, t - h * 0.08f, cx, b + h * 0.08f, g * 0.8f, col);
    }
}
