// SPDX-License-Identifier: GPL-3.0-or-later
/* galeria.c - galería común de formas, iconos e ilustraciones vectoriales (D538). Ver galeria.h.
 *
 * Tres partes: el catálogo (índices .gal en memoria, búsqueda), los trazados (se leen del .gad a demanda y se guardan
 * compilados en una caché pequeña) y el dibujo: gal_ruta los entrega a cualquier destino vectorial y gal_pintar los rasteriza
 * con suavizado 4x4 (relleno por barrido con regla del cero o par-impar, líneas como cuadriláteros y discos). Solo enteros. */
#include "galeria.h"

/* ------------------------------------------------------------ texto: sin mayúsculas ni acentos */

static int plegar(int c)
{
    c &= 255;
    if (c >= 'A' && c <= 'Z') return c + 32;
    if (c < 0xC0) return c;
    if (c <= 0xC5 || (c >= 0xE0 && c <= 0xE5)) return 'a';
    if (c == 0xC7 || c == 0xE7) return 'c';
    if ((c >= 0xC8 && c <= 0xCB) || (c >= 0xE8 && c <= 0xEB)) return 'e';
    if ((c >= 0xCC && c <= 0xCF) || (c >= 0xEC && c <= 0xEF)) return 'i';
    if (c == 0xD1 || c == 0xF1) return 'n';
    if ((c >= 0xD2 && c <= 0xD6) || c == 0xD8 || (c >= 0xF2 && c <= 0xF6) || c == 0xF8) return 'o';
    if ((c >= 0xD9 && c <= 0xDC) || (c >= 0xF9 && c <= 0xFC)) return 'u';
    if (c == 0xDD || c == 0xFD || c == 0xFF) return 'y';
    return c;
}

/* ¿Está la palabra w (ya plegada) dentro de s? Devuelve 0 no, 1 en algún sitio, 2 al principio de s o de una palabra. */
static int contiene(const char *s, const char *w)
{
    int mejor = 0;
    for (int i = 0; s[i]; i++) {
        int k = 0;
        while (w[k] && s[i + k] && plegar((unsigned char)s[i + k]) == (unsigned char)w[k]) k++;
        if (!w[k]) {
            if (i == 0 || s[i - 1] == ' ' || s[i - 1] == '-' || s[i - 1] == '_') return 2;
            mejor = 1;
        }
    }
    return mejor;
}

/* ------------------------------------------------------------ catálogo */

static gal_bib_t bib[GAL_BIB_MAX];
static int nbib;
static int *tabla;                 /* id completo -> (bib << 20 | orden) + 1 ; 0 = vacío */
static int tabla_n;

static unsigned hash_id(const char *b, const char *i)
{
    unsigned h = 2166136261u;
    for (const char *p = b; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
    h = (h ^ ':') * 16777619u;
    for (const char *p = i; *p; p++) h = (h ^ (unsigned char)*p) * 16777619u;
    return h;
}

static void bib_liberar(gal_bib_t *b)
{
    libera(b->items);
    libera(b->crudo);
    memset(b, 0, sizeof *b);
}

static char *campo(char **p)       /* parte «a|b|c»: devuelve a y deja p en b */
{
    char *s = *p, *q = s;
    while (*q && *q != '|' && *q != '\n') q++;
    if (*q == '|') { *q = 0; *p = q + 1; }
    else { if (*q) *q++ = 0; *p = q; }
    return s;
}
static int entero(const char *s)
{
    int v = 0, n = 0;
    if (*s == '-') { n = 1; s++; }
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    return n ? -v : v;
}

static bool bib_leer(gal_bib_t *b, const char *carpeta, const char *nombre_gal)
{
    char ruta[200];
    caminho_juntar(ruta, sizeof ruta, carpeta, nombre_gal);
    int fd = abrir(ruta, ABRIR_LER);
    if (fd < 0) return false;
    info_arquivo_t inf;
    int tam = info_arquivo(ruta, &inf) == 0 ? (int)inf.tamanho : -1;
    if (tam <= 0 || tam > 16 * 1024 * 1024) { fechar(fd); return false; }
    char *c = aloca((size_t)tam + 1);
    if (!c) { fechar(fd); return false; }
    int got = 0, r;
    while (got < tam && (r = ler(fd, c + got, (unsigned)(tam - got))) > 0) got += r;
    fechar(fd);
    c[got] = 0;
    if (!comeca_com(c, "GAL1|")) { libera(c); return false; }
    int lineas = 0;
    for (int i = 0; i < got; i++) if (c[i] == '\n') lineas++;
    gal_item_t *items = aloca_zerado(sizeof(gal_item_t) * (size_t)(lineas + 1));
    if (!items) { libera(c); return false; }
    memset(b, 0, sizeof *b);
    b->crudo = c; b->items = items;
    char *p = c + 5;
    copia_texto(b->id, campo(&p), sizeof b->id);
    copia_texto(b->nombre, campo(&p), sizeof b->nombre);
    copia_texto(b->licencia, campo(&p), sizeof b->licencia);
    copia_texto(b->credito, campo(&p), sizeof b->credito);
    campo(&p);                                  /* n (el recuento propio manda) */
    caminho_juntar(b->ruta_gad, sizeof b->ruta_gad, carpeta, nombre_gal);
    int ln = (int)tam_texto(b->ruta_gad);
    if (ln > 4) { b->ruta_gad[ln - 1] = 'd'; b->ruta_gad[ln - 2] = 'a'; b->ruta_gad[ln - 3] = 'g'; }
    while (*p) {
        if (p[0] != 'I' || p[1] != '|') { while (*p && *p != '\n') p++; if (*p) p++; continue; }
        p += 2;
        gal_item_t *it = &items[b->n];
        it->id = campo(&p); it->cat = campo(&p); it->nombre = campo(&p); it->claves = campo(&p);
        it->w = entero(campo(&p)); it->h = entero(campo(&p));
        char *t = campo(&p);
        it->tx0 = entero(t); while (*t && *t != ',') t++; if (*t) t++;
        it->ty0 = entero(t); while (*t && *t != ',') t++; if (*t) t++;
        it->tx1 = entero(t); while (*t && *t != ',') t++; if (*t) t++;
        it->ty1 = entero(t);
        it->off = (unsigned)entero(campo(&p)); it->len = (unsigned)entero(campo(&p));
        if (it->w < 1 || it->h < 1 || !it->id[0]) continue;
        it->orden = b->n;
        b->n++;
    }
    return b->n > 0;
}

static void tabla_rehacer(void)
{
    libera(tabla); tabla = NULL; tabla_n = 0;
    int total = 0;
    for (int i = 0; i < nbib; i++) total += bib[i].n;
    int cap = 64;
    while (cap < total * 2) cap *= 2;
    tabla = aloca_zerado(sizeof(int) * (size_t)cap);
    if (!tabla) return;
    tabla_n = cap;
    for (int i = 0; i < nbib; i++)
        for (int k = 0; k < bib[i].n; k++) {
            unsigned h = hash_id(bib[i].id, bib[i].items[k].id) & (unsigned)(cap - 1);
            while (tabla[h]) h = (h + 1) & (unsigned)(cap - 1);
            tabla[h] = ((i << 20) | k) + 1;
        }
}

static void cache_vaciar(void);
static void mini_vaciar(void);

int gal_cargar(const char *carpeta)
{
    cache_vaciar(); mini_vaciar();
    for (int i = 0; i < nbib; i++) bib_liberar(&bib[i]);
    nbib = 0;
    entrada_pasta_t *v = NULL;
    int n = listar_tudo(carpeta, &v);
    for (int i = 0; i < n && nbib < GAL_BIB_MAX; i++) {
        int l = (int)tam_texto(v[i].nome);
        if (l < 5 || compara_texto(v[i].nome + l - 4, ".gal") != 0) continue;
        gal_bib_t t;
        if (bib_leer(&t, carpeta, v[i].nome)) bib[nbib++] = t;
    }
    libera(v);
    /* orden estable por el identificador de la biblioteca (el listado ya viene ordenado por nombre de archivo) */
    for (int i = 0; i < nbib; i++) for (int k = 0; k < bib[i].n; k++) bib[i].items[k].bib = i;
    tabla_rehacer();
    return nbib;
}

int gal_n_bibliotecas(void) { return nbib; }
const gal_bib_t *gal_biblioteca(int i) { return i >= 0 && i < nbib ? &bib[i] : NULL; }
int gal_biblioteca_por_id(const char *id)
{
    for (int i = 0; i < nbib; i++) if (compara_texto(bib[i].id, id) == 0) return i;
    return -1;
}

const gal_item_t *gal_por_id(const char *id)
{
    if (!id || !tabla) return NULL;
    char b[24];
    int k = 0;
    while (id[k] && id[k] != ':' && k < 23) { b[k] = id[k]; k++; }
    b[k] = 0;
    if (id[k] != ':') return NULL;
    const char *it = id + k + 1;
    unsigned h = hash_id(b, it) & (unsigned)(tabla_n - 1);
    while (tabla[h]) {
        int v = tabla[h] - 1;
        const gal_bib_t *bb = &bib[v >> 20];
        const gal_item_t *x = &bb->items[v & 0xFFFFF];
        if (compara_texto(bb->id, b) == 0 && compara_texto(x->id, it) == 0) return x;
        h = (h + 1) & (unsigned)(tabla_n - 1);
    }
    return NULL;
}

void gal_id_texto(const gal_item_t *it, char *dst, int max)
{
    formatar_texto(dst, (size_t)max, "%s:%s", bib[it->bib].id, it->id);
}

const gal_item_t *gal_item_de(const gal_ref_t *r)
{
    if (r->bib < 0 || r->bib >= nbib || r->item < 0 || r->item >= bib[r->bib].n) return NULL;
    return &bib[r->bib].items[r->item];
}

int gal_buscar(const char *consulta, int b, gal_ref_t *res, int max)
{
    char pal[6][40];
    int np = 0;
    for (const char *q = consulta; *q && np < 6;) {
        while (*q == ' ') q++;
        int k = 0;
        while (*q && *q != ' ' && k < 39) pal[np][k++] = (char)plegar((unsigned char)*q++);
        while (*q && *q != ' ') q++;
        if (k) { pal[np][k] = 0; np++; }
    }
    int n = 0;
    int b0 = b < 0 ? 0 : b, b1 = b < 0 ? nbib : b + 1;
    for (int nivel = 2; nivel >= 0; nivel--) {          /* 2 = palabra al principio del nombre, 1 = en el nombre o el id, 0 = categoría o palabras clave */
        for (int i = b0; i < b1 && i < nbib; i++)
            for (int k = 0; k < bib[i].n && n < max; k++) {
                const gal_item_t *it = &bib[i].items[k];
                int sc = 2;
                bool ok = true;
                for (int w = 0; w < np && ok; w++) {
                    int s, en = contiene(it->nombre, pal[w]);
                    if (en == 2) s = 2;
                    else if (en == 1 || contiene(it->id, pal[w])) s = 1;
                    else if (contiene(it->claves, pal[w]) || contiene(it->cat, pal[w])) s = 0;
                    else { ok = false; break; }
                    if (s < sc) sc = s;
                }
                if (!ok || sc != nivel) continue;
                res[n].bib = (short)i; res[n].item = k; n++;
            }
    }
    return n;
}

int gal_categorias(int b, int *primero, int max)
{
    if (b < 0 || b >= nbib) return 0;
    int n = 0;
    for (int k = 0; k < bib[b].n && n < max; k++) {
        bool nueva = true;
        for (int j = 0; j < n; j++) if (compara_texto(bib[b].items[primero[j]].cat, bib[b].items[k].cat) == 0) { nueva = false; break; }
        if (nueva) primero[n++] = k;
    }
    return n;
}

void gal_ajustar(const gal_item_t *it, int max_l, int max_a, int *l, int *a)
{
    int ll = max_l, aa = it->h * max_l / it->w;
    if (aa > max_a) { aa = max_a; ll = it->w * max_a / it->h; }
    if (ll < 1) ll = 1;
    if (aa < 1) aa = 1;
    *l = ll; *a = aa;
}

/* ------------------------------------------------------------ trazados compilados (caché) */

typedef struct {
    uint32_t rc, tc;           /* colores fijos 0xAARRGGBB */
    char rk, tk;               /* '-' ninguno, 'f' relleno de la figura, 'l' línea de la figura, 'c' fijo */
    int sw;
    bool eo;
    int *v, nv;                /* códigos: 0 M x y, 1 L x y, 2 C x1 y1 x2 y2 x y, 3 Z */
} ruta_t;
typedef struct { int clave, n; ruta_t *r; unsigned uso; } celda_t;
#define CACHE_N 64
static celda_t cache[CACHE_N];
static unsigned reloj;

static void celda_liberar(celda_t *c)
{
    for (int i = 0; i < c->n; i++) libera(c->r[i].v);
    libera(c->r);
    memset(c, 0, sizeof *c);
}
static void cache_vaciar(void) { for (int i = 0; i < CACHE_N; i++) celda_liberar(&cache[i]); }

static int hexv(int c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1; }

/* «-», «f», «l» o #rrggbb[aa] hasta la coma; avanza p. */
static char color_spec(const char **pp, uint32_t *c)
{
    const char *p = *pp;
    char k;
    if (*p == '-' || *p == 'f' || *p == 'l') { k = *p == '-' ? '-' : *p; p++; *c = 0; }
    else {
        uint32_t v = 0; int n = 0;
        if (*p == '#') p++;
        while (hexv((unsigned char)*p) >= 0) { v = v * 16 + (uint32_t)hexv((unsigned char)*p); p++; n++; }
        if (n == 8) *c = ((v & 255) << 24) | (v >> 8); else *c = 0xFF000000u | v;
        k = 'c';
    }
    *pp = p;
    return k;
}

static bool ruta_leer(ruta_t *r, const char *s)       /* «P rel,tra,grosor,flags d» */
{
    s += 2;
    memset(r, 0, sizeof *r);
    r->rk = color_spec(&s, &r->rc);
    if (*s == ',') s++;
    r->tk = color_spec(&s, &r->tc);
    if (*s == ',') s++;
    while (*s >= '0' && *s <= '9') r->sw = r->sw * 10 + (*s++ - '0');
    if (*s == ',') s++;
    while (*s && *s != ' ') { if (*s == 'e') r->eo = true; s++; }
    int cap = 64, n = 0;
    int *v = aloca(sizeof(int) * (size_t)cap);
    if (!v) return false;
    int code = -1;
    while (*s && *s != '\n') {
        while (*s == ' ') s++;
        if (!*s || *s == '\n') break;
        int need = 0;
        if (*s == 'M') { code = 0; need = 2; s++; }
        else if (*s == 'L') { code = 1; need = 2; s++; }
        else if (*s == 'C') { code = 2; need = 6; s++; }
        else if (*s == 'Z') { code = 3; need = 0; s++; }
        else { libera(v); return false; }
        if (n + 1 + need > cap) {
            while (n + 1 + need > cap) cap *= 2;
            int *nv = realoca(v, sizeof(int) * (size_t)cap);
            if (!nv) { libera(v); return false; }
            v = nv;
        }
        v[n++] = code;
        for (int k = 0; k < need; k++) {
            while (*s == ' ') s++;
            int neg = 0, x = 0;
            if (*s == '-') { neg = 1; s++; }
            while (*s >= '0' && *s <= '9') x = x * 10 + (*s++ - '0');
            v[n++] = neg ? -x : x;
        }
    }
    r->v = v; r->nv = n;
    return n > 0;
}

static celda_t *compilado(const gal_item_t *it)
{
    int clave = ((it->bib << 20) | it->orden) + 1;
    celda_t *libre = &cache[0];
    for (int i = 0; i < CACHE_N; i++) {
        if (cache[i].clave == clave) { cache[i].uso = ++reloj; return &cache[i]; }
        if (cache[i].uso < libre->uso || !cache[i].clave) libre = &cache[i];
        if (!cache[i].clave) break;
    }
    for (int i = 0; i < CACHE_N; i++) if (!cache[i].clave) { libre = &cache[i]; break; }
    celda_liberar(libre);
    if (it->len == 0 || it->len > 8 * 1024 * 1024) return NULL;
    char *blob = aloca((size_t)it->len + 1);
    if (!blob) return NULL;
    int fd = abrir(bib[it->bib].ruta_gad, ABRIR_LER);
    if (fd < 0) { libera(blob); return NULL; }
    posicionar(fd, (int)it->off, POS_INICIO);
    unsigned got = 0;
    int r;
    while (got < it->len && (r = ler(fd, blob + got, it->len - got)) > 0) got += (unsigned)r;
    fechar(fd);
    blob[got] = 0;
    int np = 0;
    for (unsigned i = 0; i < got; i++) if (blob[i] == '\n') np++;
    libre->r = aloca_zerado(sizeof(ruta_t) * (size_t)(np + 1));
    if (!libre->r) { libera(blob); return NULL; }
    for (char *p = blob; *p;) {
        char *fin = p;
        while (*fin && *fin != '\n') fin++;
        char sv = *fin;
        *fin = 0;
        if (p[0] == 'P' && p[1] == ' ' && libre->n < np + 1 && ruta_leer(&libre->r[libre->n], p)) libre->n++;
        *fin = sv;
        p = sv ? fin + 1 : fin;
    }
    libera(blob);
    libre->clave = clave; libre->uso = ++reloj;
    if (libre->n == 0) { celda_liberar(libre); return NULL; }
    return libre;
}

/* ------------------------------------------------------------ gal_ruta */

static uint32_t color_de(char k, uint32_t fijo, uint32_t rel, uint32_t lin)
{
    return k == '-' ? 0 : k == 'f' ? rel : k == 'l' ? lin : fijo;
}

void gal_ruta(const gal_item_t *it, int x, int y, int l, int a, uint32_t rel, uint32_t lin, int grosor, int sub, const gal_pincel_t *p, void *ctx)
{
    celda_t *c = compilado(it);
    if (!c) return;
    int W = it->w, H = it->h;
    int un = 1 << sub;
    #define MX(v) ((int)(((long long)(v) * l * un + (W / 2)) / W) + (x << sub))
    #define MY(v) ((int)(((long long)(v) * a * un + (H / 2)) / H) + (y << sub))
    for (int i = 0; i < c->n; i++) {
        const ruta_t *r = &c->r[i];
        uint32_t cr = color_de(r->rk, r->rc, rel, lin), ct = color_de(r->tk, r->tc, rel, lin);
        if (!(cr >> 24) && !(ct >> 24)) continue;
        const int *v = r->v;
        for (int k = 0; k < r->nv;) {
            switch (v[k]) {
            case 0: p->mover(ctx, MX(v[k + 1]), MY(v[k + 2])); k += 3; break;
            case 1: p->linea(ctx, MX(v[k + 1]), MY(v[k + 2])); k += 3; break;
            case 2: p->curva(ctx, MX(v[k + 1]), MY(v[k + 2]), MX(v[k + 3]), MY(v[k + 4]), MX(v[k + 5]), MY(v[k + 6])); k += 7; break;
            default: p->cerrar(ctx); k += 1; break;
            }
        }
        int g = 0;
        if (r->sw > 0 && (ct >> 24)) {
            g = (int)(((long long)r->sw * (l + a) * un + (W + H) / 2) / (W + H));
            if (g < 1) g = 1;
        } else if (r->sw == 0 && (ct >> 24)) g = grosor > 0 ? grosor * un : un;
        p->pintar(ctx, cr, ct, g, r->eo);
    }
    #undef MX
    #undef MY
}

/* ------------------------------------------------------------ rasterizador */

typedef struct { int x0, y0, x1, y1, dir; } arista_t;
typedef struct { arista_t *a; int n, cap; bool err; } aristas_t;

static void ar_linea(aristas_t *e, int x0, int y0, int x1, int y1)
{
    if (y0 == y1 || e->err) return;
    if (e->n >= e->cap) {
        int nc = e->cap ? e->cap * 2 : 256;
        arista_t *na = realoca(e->a, sizeof(arista_t) * (size_t)nc);
        if (!na) { e->err = true; return; }
        e->a = na; e->cap = nc;
    }
    arista_t *r = &e->a[e->n++];
    if (y0 < y1) { r->x0 = x0; r->y0 = y0; r->x1 = x1; r->y1 = y1; r->dir = 1; }
    else { r->x0 = x1; r->y0 = y1; r->x1 = x0; r->y1 = y0; r->dir = -1; }
}

/* Ordena por y0 (ordenación de Shell). */
static void ar_ordenar(arista_t *a, int n)
{
    for (int gap = n / 2; gap > 0; gap /= 2)
        for (int i = gap; i < n; i++) {
            arista_t t = a[i];
            int j = i;
            while (j >= gap && a[j - gap].y0 > t.y0) { a[j] = a[j - gap]; j -= gap; }
            a[j] = t;
        }
}

typedef struct { uint32_t *px; int stride, bw, bh; bool alfa; int *acc; int *xs, *ds, nxs_cap; arista_t **act; int act_cap; } dest_t;

static void mezclar_pixel(const dest_t *d, int x, int y, uint32_t color, int cob)       /* cob 0..16 */
{
    int al = (int)(color >> 24) * cob / 16;
    if (al <= 0) return;
    uint32_t *o = &d->px[y * d->stride + x];
    uint32_t cr = (color >> 16) & 255, cg = (color >> 8) & 255, cb = color & 255;
    if (!d->alfa) {
        if (al >= 255) { *o = (cr << 16) | (cg << 8) | cb; return; }
        uint32_t u = *o;
        uint32_t rr = (cr * (uint32_t)al + ((u >> 16) & 255) * (uint32_t)(255 - al)) / 255;
        uint32_t gg = (cg * (uint32_t)al + ((u >> 8) & 255) * (uint32_t)(255 - al)) / 255;
        uint32_t bb = (cb * (uint32_t)al + (u & 255) * (uint32_t)(255 - al)) / 255;
        *o = (rr << 16) | (gg << 8) | bb;
        return;
    }
    uint32_t u = *o, ua = u >> 24;
    if (ua == 0) { *o = ((uint32_t)al << 24) | (cr << 16) | (cg << 8) | cb; return; }
    uint32_t sa = (uint32_t)al, oa = sa + ua * (255 - sa) / 255;       /* alfa resultante */
    if (oa == 0) return;
    uint32_t wu = ua * (255 - sa) / 255;                                  /* peso del fondo */
    uint32_t rr = (cr * sa + ((u >> 16) & 255) * wu) / oa;
    uint32_t gg = (cg * sa + ((u >> 8) & 255) * wu) / oa;
    uint32_t bb = (cb * sa + (u & 255) * wu) / oa;
    *o = (oa << 24) | (rr << 16) | (gg << 8) | bb;
}

/* Rellena las aristas (coordenadas en cuartos de píxel). */
static void rellenar(dest_t *d, aristas_t *e, uint32_t color, bool pi)
{
    if (e->err || e->n == 0 || !(color >> 24)) return;
    ar_ordenar(e->a, e->n);
    int ymin = e->a[0].y0, ymax = e->a[0].y1;
    for (int i = 1; i < e->n; i++) if (e->a[i].y1 > ymax) ymax = e->a[i].y1;
    int fy0 = ymin >= 0 ? ymin >> 2 : -((-ymin + 3) >> 2), fy1 = (ymax - 1) >> 2;
    if (ymax - 1 < 0) return;
    if (fy0 < 0) fy0 = 0;
    if (fy1 >= d->bh) fy1 = d->bh - 1;
    if (fy0 > fy1) return;
    int nact = 0, sig = 0;
    for (int y = fy0; y <= fy1; y++) {
        bool algo = false;
        for (int s = 0; s < 4; s++) {
            int yq = y * 4 + s;
            while (sig < e->n && e->a[sig].y0 <= yq) {
                if (nact >= d->act_cap) {
                    int nc = d->act_cap ? d->act_cap * 2 : 64;
                    arista_t **na = realoca(d->act, sizeof(arista_t *) * (size_t)nc);
                    if (!na) return;
                    d->act = na; d->act_cap = nc;
                }
                d->act[nact++] = &e->a[sig++];
            }
            int nx = 0;
            for (int i = 0; i < nact;) {
                arista_t *r = d->act[i];
                if (r->y1 <= yq) { d->act[i] = d->act[--nact]; continue; }
                if (nx >= d->nxs_cap) {
                    int nc = d->nxs_cap ? d->nxs_cap * 2 : 128;
                    int *a1 = realoca(d->xs, sizeof(int) * (size_t)nc), *a2;
                    if (a1) d->xs = a1;
                    a2 = realoca(d->ds, sizeof(int) * (size_t)nc);
                    if (!a1 || !a2) return;
                    d->ds = a2; d->nxs_cap = nc;
                }
                long long num = (long long)(yq - r->y0) * (r->x1 - r->x0);
                int den = r->y1 - r->y0;
                d->xs[nx] = r->x0 + (int)(num >= 0 ? (num + den / 2) / den : -((-num + den / 2) / den));
                d->ds[nx] = r->dir;
                nx++; i++;
            }
            for (int i = 1; i < nx; i++) {          /* inserción */
                int vx = d->xs[i], vd = d->ds[i], j = i - 1;
                while (j >= 0 && d->xs[j] > vx) { d->xs[j + 1] = d->xs[j]; d->ds[j + 1] = d->ds[j]; j--; }
                d->xs[j + 1] = vx; d->ds[j + 1] = vd;
            }
            int wind = 0, lim = d->bw * 4;
            for (int i = 0; i + 1 < nx; i++) {
                wind += d->ds[i];
                bool dentro = pi ? ((wind & 1) != 0) : (wind != 0);
                if (!dentro) continue;
                int xa = d->xs[i], xb = d->xs[i + 1];
                if (xa < 0) xa = 0;
                if (xb > lim) xb = lim;
                if (xb <= xa) continue;
                algo = true;
                int pa = xa >> 2, pb = (xb - 1) >> 2;
                if (pa == pb) d->acc[pa] += xb - xa;
                else {
                    d->acc[pa] += 4 - (xa & 3);
                    for (int px = pa + 1; px < pb; px++) d->acc[px] += 4;
                    d->acc[pb] += ((xb - 1) & 3) + 1;
                }
            }
        }
        if (!algo) continue;
        for (int x = 0; x < d->bw; x++) {
            if (d->acc[x]) { mezclar_pixel(d, x, y, color, d->acc[x]); d->acc[x] = 0; }
        }
    }
}

/* ---- el pincel de la trama: recoge los subtrazados y al pintar rellena y traza ---- */

typedef struct {
    dest_t d;
    int *pts, npts, cap;          /* pares x,y en cuartos de píxel */
    int *ini, *cer, ns, capns;    /* inicio de cada subtrazado en pts (en puntos) y si está cerrado */
    bool err;
} trama_t;

static void tr_punto(trama_t *t, int x, int y)
{
    if (t->err) return;
    if (t->npts >= t->cap) {
        int nc = t->cap ? t->cap * 2 : 512;
        int *np = realoca(t->pts, sizeof(int) * 2 * (size_t)nc);
        if (!np) { t->err = true; return; }
        t->pts = np; t->cap = nc;
    }
    if (x > (1 << 22)) x = 1 << 22;
    if (x < -(1 << 22)) x = -(1 << 22);
    if (y > (1 << 22)) y = 1 << 22;
    if (y < -(1 << 22)) y = -(1 << 22);
    t->pts[2 * t->npts] = x; t->pts[2 * t->npts + 1] = y; t->npts++;
}
static void tr_sub(trama_t *t)
{
    if (t->err) return;
    if (t->ns >= t->capns) {
        int nc = t->capns ? t->capns * 2 : 16;
        int *a = realoca(t->ini, sizeof(int) * (size_t)nc), *b;
        if (a) t->ini = a;
        b = realoca(t->cer, sizeof(int) * (size_t)nc);
        if (!a || !b) { t->err = true; return; }
        t->cer = b; t->capns = nc;
    }
    t->ini[t->ns] = t->npts; t->cer[t->ns] = 0; t->ns++;
}
static void tr_mover(void *c, int x, int y) { trama_t *t = c; tr_sub(t); tr_punto(t, x, y); }
static void tr_reabrir(trama_t *t)        /* tras Z, un trazado sin M sigue desde el inicio del subtrazado */
{
    if (t->ns == 0) { tr_sub(t); return; }
    if (t->cer[t->ns - 1]) {
        int p = t->ini[t->ns - 1], x = t->pts[2 * p], y = t->pts[2 * p + 1];
        tr_sub(t);
        tr_punto(t, x, y);
    }
}
static void tr_linea(void *c, int x, int y)
{
    trama_t *t = c;
    tr_reabrir(t);
    tr_punto(t, x, y);
}
/* Curva cúbica aplanada por subdivisión en el punto medio (coordenadas con 2 bits de fracción: el error se mide en cuartos). */
static void tr_curva_rec(trama_t *t, int x0, int y0, int x1, int y1, int x2, int y2, int x3, int y3, int prof)
{
    /* distancia de los puntos de control a la cuerda (aprox. con |cruz| / |cuerda|) */
    long long dx = x3 - x0, dy = y3 - y0;
    long long c1 = (x1 - x0) * dy - (y1 - y0) * dx, c2 = (x2 - x0) * dy - (y2 - y0) * dx;
    if (c1 < 0) c1 = -c1;
    if (c2 < 0) c2 = -c2;
    long long len = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
    bool plana = len == 0 ? (((x1 - x0) < 0 ? x0 - x1 : x1 - x0) + ((y1 - y0) < 0 ? y0 - y1 : y1 - y0) <= 2)
                          : (c1 + c2) * 1 <= len * 1;
    if (plana || prof >= 8) { tr_punto(t, x3, y3); return; }
    int x01 = (x0 + x1) / 2, y01 = (y0 + y1) / 2, x12 = (x1 + x2) / 2, y12 = (y1 + y2) / 2, x23 = (x2 + x3) / 2, y23 = (y2 + y3) / 2;
    int xa = (x01 + x12) / 2, ya = (y01 + y12) / 2, xb = (x12 + x23) / 2, yb = (y12 + y23) / 2;
    int xm = (xa + xb) / 2, ym = (ya + yb) / 2;
    tr_curva_rec(t, x0, y0, x01, y01, xa, ya, xm, ym, prof + 1);
    tr_curva_rec(t, xm, ym, xb, yb, x23, y23, x3, y3, prof + 1);
}
static void tr_curva(void *c, int x1, int y1, int x2, int y2, int x, int y)
{
    trama_t *t = c;
    tr_reabrir(t);
    if (t->err) return;
    if (t->npts == 0) tr_punto(t, x1, y1);
    int x0 = t->pts[2 * (t->npts - 1)], y0 = t->pts[2 * (t->npts - 1) + 1];
    tr_curva_rec(t, x0, y0, x1, y1, x2, y2, x, y, 0);
}
static void tr_cerrar(void *c)
{
    trama_t *t = c;
    if (t->ns) t->cer[t->ns - 1] = 1;
}

static unsigned isqrt64(unsigned long long n)
{
    unsigned long long r = 0, b = 1ULL << 62;
    while (b > n) b >>= 2;
    while (b) {
        if (n >= r + b) { n -= r + b; r = (r >> 1) + b; } else r >>= 1;
        b >>= 2;
    }
    return (unsigned)r;
}

static void poli_a_aristas(aristas_t *e, const int *xy, int n)        /* orientación positiva para la regla del cero */
{
    long long area = 0;
    for (int i = 0, j = n - 1; i < n; j = i++) area += (long long)xy[2 * j] * xy[2 * i + 1] - (long long)xy[2 * i] * xy[2 * j + 1];
    if (area >= 0) for (int i = 0, j = n - 1; i < n; j = i++) ar_linea(e, xy[2 * j], xy[2 * j + 1], xy[2 * i], xy[2 * i + 1]);
    else for (int i = 0, j = n - 1; i < n; j = i++) ar_linea(e, xy[2 * i], xy[2 * i + 1], xy[2 * j], xy[2 * j + 1]);
}

static const short DISCO[12][2] = { { 1024, 0 }, { 887, 512 }, { 512, 887 }, { 0, 1024 }, { -512, 887 }, { -887, 512 },
                                    { -1024, 0 }, { -887, -512 }, { -512, -887 }, { 0, -1024 }, { 512, -887 }, { 887, -512 } };

static void traza_aristas(aristas_t *e, const int *xy, int n, bool cerrado, int w)       /* línea de grosor w (cuartos) */
{
    int half = w / 2;
    if (half < 2) half = 2;                              /* mínimo medio píxel de ancho total */
    int nseg = cerrado ? n : n - 1;
    for (int i = 0; i < nseg; i++) {
        int x0 = xy[2 * i], y0 = xy[2 * i + 1], x1 = xy[2 * ((i + 1) % n)], y1 = xy[2 * ((i + 1) % n) + 1];
        long long dx = x1 - x0, dy = y1 - y0;
        unsigned len = isqrt64((unsigned long long)(dx * dx + dy * dy));
        if (len == 0) continue;
        int nx = (int)(-dy * half / (long long)len), ny = (int)(dx * half / (long long)len);
        int q[8] = { x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny };
        poli_a_aristas(e, q, 4);
    }
    if (half >= 4) {                                      /* uniones y extremos redondos */
        for (int i = 0; i < n; i++) {
            if (!cerrado && false) continue;
            int cx = xy[2 * i], cy = xy[2 * i + 1], q[24];
            for (int k = 0; k < 12; k++) { q[2 * k] = cx + DISCO[k][0] * half / 1024; q[2 * k + 1] = cy + DISCO[k][1] * half / 1024; }
            poli_a_aristas(e, q, 12);
        }
    }
}

static void tr_pintar(void *c, uint32_t rel, uint32_t lin, int grosor, bool eo)
{
    trama_t *t = c;
    if (!t->err) {
        if (t->ns && t->ns > 0 && (rel >> 24)) {
            aristas_t e = { 0 };
            for (int k = 0; k < t->ns; k++) {
                int a = t->ini[k], b = k + 1 < t->ns ? t->ini[k + 1] : t->npts;
                if (b - a < 2) continue;
                int n = b - a;
                for (int i = 0, j = n - 1; i < n; j = i++)
                    ar_linea(&e, t->pts[2 * (a + j)], t->pts[2 * (a + j) + 1], t->pts[2 * (a + i)], t->pts[2 * (a + i) + 1]);
            }
            rellenar(&t->d, &e, rel, eo);
            libera(e.a);
        }
        if (t->ns && (lin >> 24) && grosor > 0) {
            aristas_t e = { 0 };
            for (int k = 0; k < t->ns; k++) {
                int a = t->ini[k], b = k + 1 < t->ns ? t->ini[k + 1] : t->npts;
                if (b - a < 2) continue;
                traza_aristas(&e, t->pts + 2 * a, b - a, t->cer[k] != 0, grosor);
            }
            rellenar(&t->d, &e, lin, false);
            libera(e.a);
        }
    }
    t->npts = 0; t->ns = 0;
}

void gal_pintar(const gal_item_t *it, uint32_t *px, int stride, int bw, int bh, int x, int y, int l, int a,
                uint32_t rel, uint32_t lin, int grosor, bool con_alfa)
{
    if (l < 1 || a < 1 || bw < 1 || bh < 1) return;
    trama_t t;
    memset(&t, 0, sizeof t);
    t.d.px = px; t.d.stride = stride; t.d.bw = bw; t.d.bh = bh; t.d.alfa = con_alfa;
    t.d.acc = aloca_zerado(sizeof(int) * (size_t)(bw + 1));
    if (!t.d.acc) return;
    gal_pincel_t p = { tr_mover, tr_linea, tr_curva, tr_cerrar, tr_pintar };
    gal_ruta(it, x, y, l, a, rel, lin, grosor, 2, &p, &t);
    libera(t.d.acc); libera(t.d.xs); libera(t.d.ds); libera(t.d.act);
    libera(t.pts); libera(t.ini); libera(t.cer);
}

/* ------------------------------------------------------------ miniaturas */

#define MINI_N 160
typedef struct { int clave, lado; uint32_t rel, lin; uint32_t *px; unsigned uso; } mini_t;
static mini_t mini[MINI_N];
static unsigned mini_reloj;

static void mini_vaciar(void) { for (int i = 0; i < MINI_N; i++) { libera(mini[i].px); memset(&mini[i], 0, sizeof mini[i]); } }

const uint32_t *gal_miniatura(const gal_item_t *it, int lado, uint32_t rel, uint32_t lin)
{
    if (lado < 4 || lado > 512) return NULL;
    int clave = ((it->bib << 20) | it->orden) + 1;
    mini_t *libre = &mini[0];
    for (int i = 0; i < MINI_N; i++) {
        if (mini[i].clave == clave && mini[i].lado == lado && mini[i].rel == rel && mini[i].lin == lin) { mini[i].uso = ++mini_reloj; return mini[i].px; }
        if (mini[i].uso < libre->uso) libre = &mini[i];
    }
    libera(libre->px);
    memset(libre, 0, sizeof *libre);
    libre->px = aloca_zerado(sizeof(uint32_t) * (size_t)lado * (size_t)lado);
    if (!libre->px) return NULL;
    int l, a;
    gal_ajustar(it, lado - 2, lado - 2, &l, &a);
    gal_pintar(it, libre->px, lado, lado, lado, (lado - l) / 2, (lado - a) / 2, l, a, rel, lin, 1, true);
    libre->clave = clave; libre->lado = lado; libre->rel = rel; libre->lin = lin; libre->uso = ++mini_reloj;
    return libre->px;
}

void gal_mezclar(uint32_t *dst, int dstride, int dw, int dh, int x, int y, const uint32_t *src, int sl, int sa)
{
    for (int j = 0; j < sa; j++) {
        int yy = y + j;
        if (yy < 0 || yy >= dh) continue;
        for (int i = 0; i < sl; i++) {
            int xx = x + i;
            if (xx < 0 || xx >= dw) continue;
            uint32_t s = src[j * sl + i], al = s >> 24;
            if (!al) continue;
            uint32_t *o = &dst[yy * dstride + xx];
            if (al >= 255) { *o = s & 0xFFFFFF; continue; }
            uint32_t u = *o;
            uint32_t rr = (((s >> 16) & 255) * al + ((u >> 16) & 255) * (255 - al)) / 255;
            uint32_t gg = (((s >> 8) & 255) * al + ((u >> 8) & 255) * (255 - al)) / 255;
            uint32_t bb = ((s & 255) * al + (u & 255) * (255 - al)) / 255;
            *o = (rr << 16) | (gg << 8) | bb;
        }
    }
}
