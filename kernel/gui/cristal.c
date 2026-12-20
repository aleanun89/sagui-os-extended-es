// SPDX-License-Identifier: GPL-3.0-only
/* cristal.c - el estilo de ventanas «Cristal» (D662).
 *
 * La barra de título, los bordes y la barra de tareas dejan ver lo que hay detrás (el escritorio y las ventanas de
 * más abajo) desenfocado, teñido con el color del título y con un reflejo suave arriba. Es todo por la CPU, en
 * enteros, y solo en las zonas de cristal:
 *
 *   1. Lo de detrás del rectángulo, con un margen del alcance del desenfoque, se compone aparte (janelas.c:
 *      fondo listo del escritorio y contenido de las ventanas de abajo; sus marcos, de un color liso).
 *   2. Se reduce a media resolución (media de 2x2) y se desenfoca con dos pasadas de caja separables (horizontal y
 *      vertical), que se parecen a una gaussiana. Radio 2, 4 o 6 píxeles de media resolución según el nivel.
 *   3. El bloque desenfocado se guarda por hueco (uno por ventana y otro para la barra) con una clave de todo lo que
 *      influye (geometría, versión del fondo y del esquema, y las ventanas de debajo con su versión de contenido): si
 *      no cambió, repintar el título (un menú que se cierra encima, el foco que va y viene) no vuelve a desenfocar.
 *   4. Al pintar, cada píxel toma el bloque (interpolando entre dos vecinos de media resolución), se mezcla con el
 *      tinte y se aclara con el reflejo de la fila. Solo dentro del recorte de la pantalla.
 *
 * Sin transparencia (equipos lentos) el cristal es un degradado opaco del tinte con el mismo reflejo: no se compone
 * ni se desenfoca nada. Si falta memoria para un bloque, ese cristal sale opaco: nunca se deja de pintar. */
#include "cristal.h"
#include "aparencia.h"
#include "memoria.h"
#include "texto.h"

typedef struct {
    bool      ok;
    uint32_t  chave;
    int       bx, by, hl, ha;   /* el bloque desenfocado (media resolución); su (0,0) es (bx, by) de la pantalla */
    uint32_t *meio;
    uint32_t  cap;              /* píxeles reservados en meio */
} bloque_t;

static bloque_t bloques[CRISTAL_HUECOS];
static uint32_t *fonte_buf, *tmp_buf;   /* lo de detrás a resolución completa y el intermedio de las pasadas */
static uint32_t fonte_cap, tmp_cap;
static uint32_t n_rehechos, n_cache;

bool cristal_ativo(void) { return esquema()->marco == ESQ_MARCO_CRISTAL; }
bool cristal_transparente(void)
{
    const esquema_t *q = esquema();
    return q->marco == ESQ_MARCO_CRISTAL && q->transparencia;
}

void cristal_contadores(uint32_t *rehechos, uint32_t *cache)
{
    *rehechos = n_rehechos;
    *cache = n_cache;
}

static int imin(int a, int b) { return a < b ? a : b; }
static int imax(int a, int b) { return a > b ? a : b; }

/* Esquinas redondeadas: píxeles que se salta cada fila de arriba (círculo de radio r, redondeado). */
static const unsigned char cantos[7][6] = {
    { 0 }, { 1 }, { 1, 0 }, { 2, 1, 0 }, { 2, 1, 0, 0 }, { 3, 1, 1, 0, 0 }, { 4, 2, 1, 1, 0, 0 },
};
int cristal_canto(int raio, int dy)
{
    if (raio <= 0 || dy < 0 || dy >= raio) return 0;
    if (raio > 6) raio = 6;
    return cantos[raio][dy];
}

/* p con a/256 de c (a de 0 a 256), canal a canal sin desbordar: rojo y azul juntos, verde aparte. */
static inline uint32_t mesclar(uint32_t p, uint32_t c, uint32_t a)
{
    uint32_t b = 256 - a;
    uint32_t rb = (((p & 0xFF00FF) * b + (c & 0xFF00FF) * a) >> 8) & 0xFF00FF;
    uint32_t g = (((p & 0x00FF00) * b + (c & 0x00FF00) * a) >> 8) & 0x00FF00;
    return rb | g;
}

/* Media de cuatro píxeles (sin el byte alto). */
static inline uint32_t media4(uint32_t a, uint32_t b, uint32_t c, uint32_t d)
{
    uint32_t rb = (((a & 0xFF00FF) + (b & 0xFF00FF) + (c & 0xFF00FF) + (d & 0xFF00FF) + 0x020002) >> 2) & 0xFF00FF;
    uint32_t g = (((a & 0x00FF00) + (b & 0x00FF00) + (c & 0x00FF00) + (d & 0x00FF00) + 0x000200) >> 2) & 0x00FF00;
    return rb | g;
}

static bool reservar(uint32_t **p, uint32_t *cap, uint32_t n)
{
    if (*p && *cap >= n) return true;
    if (*p) kfree(*p);
    *p = kmalloc(n * 4);
    *cap = *p ? n : 0;
    return *p != NULL;
}

/* Media resolución: cada píxel, la media de su cuadrado de 2x2. */
static void reduzir(const uint32_t *o, int ol, uint32_t *d, int hl, int ha)
{
    for (int y = 0; y < ha; y++) {
        const uint32_t *l0 = o + (2 * y) * ol, *l1 = l0 + ol;
        uint32_t *ld = d + y * hl;
        for (int x = 0; x < hl; x++) ld[x] = media4(l0[2 * x], l0[2 * x + 1], l1[2 * x], l1[2 * x + 1]);
    }
}

/* Una pasada de caja de radio r a lo largo de n píxeles separados por paso (las filas o las columnas): suma móvil por
 * canal, con el borde repetido fuera. inv = 65536 / (2r + 1) redondeado. */
static void caixa_linha(const uint32_t *o, uint32_t *d, int n, int paso, int r, uint32_t inv)
{
    int sr = 0, sg = 0, sb = 0;
    for (int k = -r; k <= r; k++) {
        uint32_t p = o[(k < 0 ? 0 : k >= n ? n - 1 : k) * paso];
        sr += (int)((p >> 16) & 255); sg += (int)((p >> 8) & 255); sb += (int)(p & 255);
    }
    for (int i = 0; i < n; i++) {
        uint32_t vr = ((uint32_t)sr * inv + 32768) >> 16, vg = ((uint32_t)sg * inv + 32768) >> 16, vb = ((uint32_t)sb * inv + 32768) >> 16;
        if (vr > 255) vr = 255;
        if (vg > 255) vg = 255;
        if (vb > 255) vb = 255;
        d[i * paso] = vr << 16 | vg << 8 | vb;
        int sai = i - r, entra = i + r + 1;
        uint32_t ps = o[(sai < 0 ? 0 : sai) * paso], pe = o[(entra >= n ? n - 1 : entra) * paso];
        sr += (int)((pe >> 16) & 255) - (int)((ps >> 16) & 255);
        sg += (int)((pe >> 8) & 255) - (int)((ps >> 8) & 255);
        sb += (int)(pe & 255) - (int)(ps & 255);
    }
}

static void desfocar(uint32_t *px, uint32_t *tmp, int l, int a, int r)
{
    uint32_t n = (uint32_t)(2 * r + 1), inv = (65536u + n / 2) / n;
    for (int pasada = 0; pasada < 2; pasada++) {
        for (int y = 0; y < a; y++) caixa_linha(px + y * l, tmp + y * l, l, 1, r, inv);
        for (int x = 0; x < l; x++) caixa_linha(tmp + x, px + x, a, l, r, inv);
    }
}

static uint32_t mezclar_clave(uint32_t h, uint32_t v)
{
    h ^= v;
    h *= 16777619u;
    return h ^ (h >> 15);
}

/* El bloque desenfocado de lo que hay detrás de (x, y, l, a), de la caché o rehecho; NULL si no hay memoria. */
static bloque_t *preparar(int hueco, uint32_t dono, int x, int y, int l, int a, int abaixo, int W, int H)
{
    const esquema_t *q = esquema();
    int r = q->desenfoque == 1 ? 2 : q->desenfoque == 3 ? 6 : 4;
    int m = 4 * r + 2;   /* dos pasadas de radio r a media resolución = 4r píxeles de la pantalla */
    int tx0 = imax(x, 0), ty0 = imax(y, 0), tx1 = imin(x + l, W), ty1 = imin(y + a, H);
    if (tx0 >= tx1 || ty0 >= ty1) return NULL;
    int bx = imax(tx0 - m, 0) & ~1, by = imax(ty0 - m, 0) & ~1;
    int bw = (imin(tx1 + m, W) - bx) & ~1, bh = (imin(ty1 + m, H) - by) & ~1;
    if (bw < 2 || bh < 2) return NULL;
    int hl = bw / 2, ha = bh / 2;
    uint32_t chave = 2166136261u;
    chave = mezclar_clave(chave, dono);
    chave = mezclar_clave(chave, (uint32_t)bx << 16 ^ (uint32_t)by);
    chave = mezclar_clave(chave, (uint32_t)bw << 16 ^ (uint32_t)bh);
    chave = mezclar_clave(chave, (uint32_t)r ^ (uint32_t)W << 8 ^ (uint32_t)H << 20);
    chave = mezclar_clave(chave, area_fundo_versao());
    chave = mezclar_clave(chave, q->versao);
    chave = mezclar_clave(chave, janelas_chave_abaixo(abaixo, bx, by, bw, bh));
    bloque_t *b = &bloques[hueco];
    if (b->ok && b->chave == chave && b->bx == bx && b->by == by && b->hl == hl && b->ha == ha) { n_cache++; return b; }
    b->ok = false;
    if (!reservar(&fonte_buf, &fonte_cap, (uint32_t)(bw * bh)) || !reservar(&tmp_buf, &tmp_cap, (uint32_t)(hl * ha)) ||
        !reservar(&b->meio, &b->cap, (uint32_t)(hl * ha)))
        return NULL;
    janelas_compor_abaixo(abaixo, fonte_buf, bx, by, bw, bh);
    reduzir(fonte_buf, bw, b->meio, hl, ha);
    desfocar(b->meio, tmp_buf, hl, ha, r);
    b->ok = true; b->chave = chave; b->bx = bx; b->by = by; b->hl = hl; b->ha = ha;
    n_rehechos++;
    return b;
}

/* El reflejo de la fila dy de un cristal de a filas: fuerte arriba, se apaga hacia la mitad (0-256). */
static int reflejo(int brilho, int dy, int a)
{
    int h = a / 2;
    if (h < 1 || dy >= h) return 0;
    return brilho / 4 + (brilho * 3 / 4) * (h - dy) / h;
}

void cristal_pintar(superficie_t *s, int hueco, uint32_t dono, int x, int y, int l, int a, int abaixo, const cristal_tinte_t *t)
{
    int x0 = imax(x, s->cx0), x1 = imin(x + l, s->cx1), y0 = imax(y, s->cy0), y1 = imin(y + a, s->cy1);
    if (x0 >= x1 || y0 >= y1 || a <= 0) return;
    const esquema_t *q = esquema();
    bloque_t *b = NULL;
    if (q->transparencia && hueco >= 0 && hueco < CRISTAL_HUECOS) b = preparar(hueco, dono, x, y, l, a, abaixo, s->larg, s->alt);
    int raio = t->raio < 0 ? 0 : t->raio > 6 ? 6 : t->raio;
    uint32_t alfa = (uint32_t)(t->alfa < 0 ? 0 : t->alfa > 256 ? 256 : t->alfa);
    for (int yy = y0; yy < y1; yy++) {
        int dy = yy - y;
        int ins = cristal_canto(raio, dy);
        int xa = imax(x0, x + ins), xb = imin(x1, x + l - ins);
        if (xa >= xb) continue;
        uint32_t gl = (uint32_t)reflejo(t->brilho, dy, a);
        uint32_t *p = s->px + yy * s->larg;
        if (!b) {   /* cristal opaco: el tinte, más claro arriba, con el mismo reflejo */
            uint32_t c = mesclar(t->cor, 0xFFFFFF, (uint32_t)(48 * (a - dy) / a));
            if (gl) c = mesclar(c, 0xFFFFFF, gl);
            for (int xx = xa; xx < xb; xx++) p[xx] = c;
            continue;
        }
        int v = yy - b->by, j0 = v >> 1, j1 = (v & 1) ? j0 + 1 : j0;
        if (j0 < 0) j0 = 0;
        if (j0 >= b->ha) j0 = b->ha - 1;
        if (j1 >= b->ha) j1 = b->ha - 1;
        if (j1 < 0) j1 = 0;
        const uint32_t *f0 = b->meio + j0 * b->hl, *f1 = b->meio + j1 * b->hl;
        for (int xx = xa; xx < xb; xx++) {
            int u = xx - b->bx, i0 = u >> 1, i1 = (u & 1) ? i0 + 1 : i0;
            if (i0 < 0) i0 = 0;
            if (i0 >= b->hl) i0 = b->hl - 1;
            if (i1 >= b->hl) i1 = b->hl - 1;
            if (i1 < 0) i1 = 0;
            uint32_t c = media4(f0[i0], f0[i1], f1[i0], f1[i1]);
            c = mesclar(c, t->cor, alfa);
            if (gl) c = mesclar(c, 0xFFFFFF, gl);
            p[xx] = c;
        }
    }
}

void cristal_misturar(superficie_t *s, int x, int y, int l, int a, uint32_t cor, int alfa)
{
    int x0 = imax(x, s->cx0), x1 = imin(x + l, s->cx1), y0 = imax(y, s->cy0), y1 = imin(y + a, s->cy1);
    if (x0 >= x1 || alfa <= 0) return;
    uint32_t al = (uint32_t)(alfa > 256 ? 256 : alfa);
    for (int yy = y0; yy < y1; yy++) {
        uint32_t *p = s->px + yy * s->larg;
        for (int xx = x0; xx < x1; xx++) p[xx] = mesclar(p[xx], cor, al);
    }
}

void cristal_tema_mudou(void)
{
    bool soltar = !cristal_ativo();
    for (int i = 0; i < CRISTAL_HUECOS; i++) {
        bloques[i].ok = false;
        if (soltar && bloques[i].meio) { kfree(bloques[i].meio); bloques[i].meio = NULL; bloques[i].cap = 0; }
    }
    if (soltar) {
        if (fonte_buf) kfree(fonte_buf);
        if (tmp_buf) kfree(tmp_buf);
        fonte_buf = tmp_buf = NULL;
        fonte_cap = tmp_cap = 0;
    }
}
