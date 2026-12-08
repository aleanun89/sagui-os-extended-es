// SPDX-License-Identifier: GPL-2.0-or-later
/* pdf_escribir.c - escritor de PDF mínimo (mejora 116, D291). Ver pdf_escribir.h. */
#include "pdf_escribir.h"
#include "compressao.h"
#include "pdf_metricas.h"
#include "imagem.h"
#include "sagui.h"

#define MAX_PAGINAS 2000
#define MAX_IMAGENES 256
#define MAX_USOS 4096
#define MAX_GS 48

/* Una imagen del documento (D296): RGB comprimido con Flate o un JPEG tal cual (DCTDecode). */
typedef struct { uint8_t *d; int n, pw, ph, ncomp; bool jpeg; int pag; uint32_t hash; uint8_t *sm; int smn; } imgpdf_t;

typedef struct { char *d; int n, cap; } bufer_t;

#define MAX_EMB 32      /* fuentes del sistema incrustadas por documento (familia x estilo) */
typedef struct { int fam, est; bool oblicua; uint8_t usadas[32]; } emb_t;

static const fuentes_prov_t *prov;
void fuentes_prov_instalar(const fuentes_prov_t *p) { prov = p; }
const fuentes_prov_t *fuentes_prov_obter(void) { return prov; }
const char *pdfw_nombre_familia(int fam)
{
    static const char *const cl[3] = { "Arial", "Times New Roman", "Courier New" };
    if (fam >= 0 && fam < 3) return cl[fam];
    const char *n = prov && prov->nombre ? prov->nombre(fam) : NULL;
    return n ? n : cl[0];
}

struct pdfw {
    int      papel, larg, alt;
    char     titulo[128];
    bufer_t  pag[MAX_PAGINAS];
    int      npag;
    bool     fuente_usada[12];
    bool     fallo;
    imgpdf_t img[MAX_IMAGENES];
    int      nimg;
    struct { int pag, img; } uso[MAX_USOS];     /* qué imagen usa cada página (una imagen repetida se guarda una vez) */
    int      nuso;
    uint8_t  gs[MAX_GS][2];                     /* estados gráficos de transparencia: (ca, CA) */
    int      ngs;
    char     autor[128], productor[64];
    bool     cajas;
    int      caja[4], sangrado;
    int      pdfx;                              /* PDFW_X_*: perfil de PDF/X (D498) */
    bool     cmyk;                              /* X-1a: todo el color sale en DeviceCMYK */
    int      tac;                               /* límite de tinta total en % (0 = sin límite) */
    bool     negro_rico;                        /* el negro puro sale enriquecido con CMY */
    uint8_t *icc_sal, *icc_rgb;                 /* perfil de salida (CMYK) y perfil del espacio RGB por defecto (X-4) */
    int      n_icc_sal, n_icc_rgb;
    char     cond_id[64], cond_txt[128], cond_reg[64];
    bool     negro_sobre, op_usado;             /* sobreimpresión del negro (K 100 %) y si se usó */
    uint32_t fecha;                             /* segundos UTC de creación (0 = ahora) */                 /* TrimBox (x, y, l, a en twips, arriba a la izquierda) y sangrado */
    emb_t    emb[MAX_EMB];
    int      nemb;
    /* Estado gráfico de la página en curso: evita repetir fuente y color. */
    int      f_actual, tam_actual;
    uint32_t cor_actual;
};

static void b_poner(bufer_t *b, const char *s, int n, bool *fallo)
{
    if (b->n + n + 1 > b->cap) {
        int nc = b->cap ? b->cap * 2 : 4096;
        while (nc < b->n + n + 1) nc *= 2;
        char *p = realoca(b->d, (size_t)nc);
        if (!p) { *fallo = true; return; }
        b->d = p; b->cap = nc;
    }
    memcpy(b->d + b->n, s, (size_t)n);
    b->n += n;
    b->d[b->n] = 0;
}

static void b_texto(bufer_t *b, const char *s, bool *fallo) { b_poner(b, s, (int)tam_texto(s), fallo); }

/* Número con 2 decimales a partir de centésimas. */
static int fmt_cent(char *d, long v)
{
    int n = 0;
    if (v < 0) { d[n++] = '-'; v = -v; }
    n += formatar_texto(d + n, 20, "%d.%02d", (int)(v / 100), (int)(v % 100));
    return n;
}

/* twips -> puntos con 2 decimales (twips / 20 = twips * 5 centésimas). */
static int fmt_tw(char *d, long tw) { return fmt_cent(d, tw * 5); }

/* RGB (0..255) -> CMYK (0..1000) con un GCR sencillo: K = 1 - max(r, g, b) y el resto proporcional. Los neutros salen solo con K y el negro puro es K 100 %.
 * Es la conversión que describe el perfil CMYK propio de Quati (tools/gerar_icc.py); no es una conversión medida (D498). */
void pdfw_rgb_a_cmyk(int r, int g, int b, int *c, int *m, int *y, int *k)
{
    int mx = r > g ? r : g;
    if (b > mx) mx = b;
    int kk = 1000 - mx * 1000 / 255;
    if (kk >= 1000) { *c = *m = *y = 0; *k = 1000; return; }
    *k = kk;
    int den = 1000 - kk;
    *c = (1000 - r * 1000 / 255 - kk) * 1000 / den;
    *m = (1000 - g * 1000 / 255 - kk) * 1000 / den;
    *y = (1000 - b * 1000 / 255 - kk) * 1000 / den;
    if (*c < 0) *c = 0;
    if (*m < 0) *m = 0;
    if (*y < 0) *y = 0;
}

/* Conversión con las opciones de imprenta: negro enriquecido (K 100 % con CMY 60/40/40) y límite de tinta total (TAC, D537): si C + M + Y + K pasa
 * del límite se quita tinta a CMY en proporción (el negro de K no se toca); si ni así cabe, se baja K. Valores 0..1000. */
static void cmyk_conv(const pdfw_t *w, int r, int g, int b, int *c, int *m, int *y, int *k)
{
    pdfw_rgb_a_cmyk(r, g, b, c, m, y, k);
    if (w->negro_rico && *k >= 1000 && *c == 0 && *m == 0 && *y == 0) { *c = 600; *m = 400; *y = 400; }
    if (w->tac > 0) {
        int lim = w->tac * 10, tot = *c + *m + *y + *k;
        if (tot > lim) {
            int cmy = *c + *m + *y, exceso = tot - lim;
            if (cmy > exceso) { int q = cmy - exceso; *c = *c * q / cmy; *m = *m * q / cmy; *y = *y * q / cmy; }
            else { *c = *m = *y = 0; *k = lim < *k ? lim : *k; }
        }
    }
}
void pdfw_tinta(pdfw_t *w, int tac_pct, bool negro_rico) { w->tac = tac_pct < 0 ? 0 : tac_pct > 400 ? 400 : tac_pct; w->negro_rico = negro_rico; }

static int fmt_cor_cmyk_t(char *d, const pdfw_t *w, uint32_t c)
{
    int cc, mm, yy, kk;
    cmyk_conv(w, (int)((c >> 16) & 255), (int)((c >> 8) & 255), (int)(c & 255), &cc, &mm, &yy, &kk);
    return formatar_texto(d, 60, "%d.%03d %d.%03d %d.%03d %d.%03d", cc / 1000, cc % 1000, mm / 1000, mm % 1000, yy / 1000, yy % 1000, kk / 1000, kk % 1000);
}

static int fmt_cor(char *d, uint32_t c)
{
    int r = (int)((c >> 16) & 255) * 1000 / 255, g = (int)((c >> 8) & 255) * 1000 / 255, b = (int)(c & 255) * 1000 / 255;
    return formatar_texto(d, 40, "%d.%03d %d.%03d %d.%03d", r / 1000, r % 1000, g / 1000, g % 1000, b / 1000, b % 1000);
}

void pdfw_papel_tamanho(int papel, int *l, int *a)
{
    if (papel == PDFW_CARTA) { *l = 12240; *a = 15840; }
    else { *l = 11906; *a = 16838; }
}

/* Índice de fuente: familia*4 + estilo (sans: 0..3, serif: 4..7, mono: 8..11). */
static int idx_fonte(int fam, int est) { return (fam < 0 || fam > 2 ? 0 : fam) * 4 + (est & 3); }

static const char *const nomes_fonte[12] = {
    "Helvetica", "Helvetica-Bold", "Helvetica-Oblique", "Helvetica-BoldOblique",
    "Times-Roman", "Times-Bold", "Times-Italic", "Times-BoldItalic",
    "Courier", "Courier-Bold", "Courier-Oblique", "Courier-BoldOblique",
};

int pdfw_largura_char(int fam, int est, unsigned char c)
{
    if (c < 32) return 0;
    if (fam >= PDFW_FAM_SIS) {
        int v = prov && prov->ancho ? prov->ancho(fam, est & 3, c) : -1;
        if (v >= 0) return v;
        fam = PDFW_SANS;
    }
    int tab;
    if (fam == PDFW_MONO) tab = 6;
    else if (fam == PDFW_SERIF) tab = 2 + (est & 3);
    else tab = (est & PDFW_NEGRITA) ? 1 : 0;
    return pdf_larguras[tab][c - 32];
}

int pdfw_largura_texto(int fam, int est, int tam, const char *t, int n)
{
    long s = 0;
    for (int i = 0; i < n; i++) s += pdfw_largura_char(fam, est, (unsigned char)t[i]);
    return (int)((s * tam + 500) / 1000);
}

pdfw_t *pdfw_criar(int papel)
{
    pdfw_t *w = aloca_zerado(sizeof *w);
    if (!w) return NULL;
    w->papel = papel;
    pdfw_papel_tamanho(papel, &w->larg, &w->alt);
    return w;
}

void pdfw_tamanho(pdfw_t *w, int l, int a) { if (l > 1000 && a > 1000) { w->larg = l; w->alt = a; } }

void pdfw_liberar(pdfw_t *w)
{
    if (!w) return;
    for (int i = 0; i < w->npag; i++) libera(w->pag[i].d);
    for (int i = 0; i < w->nimg; i++) { libera(w->img[i].d); libera(w->img[i].sm); }
    libera(w->icc_sal); libera(w->icc_rgb);
    libera(w);
}

void pdfw_titulo(pdfw_t *w, const char *t) { copia_texto(w->titulo, t ? t : "", sizeof w->titulo); }
int  pdfw_paginas(const pdfw_t *w) { return w->npag; }

bool pdfw_pagina(pdfw_t *w)
{
    if (w->npag >= MAX_PAGINAS) return false;
    w->npag++;
    w->f_actual = -1; w->tam_actual = -1; w->cor_actual = 0xFFFFFFFFu;
    return true;
}

static void cor_rellenar(pdfw_t *w, bufer_t *b, uint32_t cor, bool trazo)
{
    char t[64];
    int n = w->cmyk ? fmt_cor_cmyk_t(t, w, cor) : fmt_cor(t, cor);
    b_poner(b, t, n, &w->fallo);
    b_texto(b, w->cmyk ? (trazo ? " K\n" : " k\n") : (trazo ? " RG\n" : " rg\n"), &w->fallo);
}

/* Casilla de la fuente del sistema (fam, est) o -1 si no se puede incrustar (se usa la clásica parecida). */
static int emb_slot(pdfw_t *w, int fam, int est)
{
    for (int i = 0; i < w->nemb; i++) if (w->emb[i].fam == fam && w->emb[i].est == est) return i;
    pdfw_finfo_t inf;
    if (!prov || !prov->info || !prov->archivo || w->nemb >= MAX_EMB || !prov->info(fam, est, &inf)) return -1;
    emb_t *e = &w->emb[w->nemb];
    memset(e, 0, sizeof *e);
    e->fam = fam; e->est = est; e->oblicua = inf.oblicua;
    return w->nemb++;
}

void pdfw_texto(pdfw_t *w, int x, int y, int fam, int est, int tam, uint32_t cor,
                const char *t, int n, int extra)
{
    if (w->npag == 0 || n <= 0) return;
    bufer_t *b = &w->pag[w->npag - 1];
    int f, e = -1;
    if (fam >= PDFW_FAM_SIS) {
        e = emb_slot(w, fam, est & 3);
        if (e < 0) { fam = prov && prov->clase ? prov->clase(fam) : 0; if (fam < 0 || fam > 2) fam = 0; }
    }
    if (e >= 0) {
        f = 12 + e;
        for (int i = 0; i < n; i++) { unsigned char c = (unsigned char)t[i]; w->emb[e].usadas[c >> 3] |= (uint8_t)(1u << (c & 7)); }
    } else {
        f = idx_fonte(fam, est);
        w->fuente_usada[f] = true;
    }
    char num[48];
    bool sobre = w->cmyk && w->negro_sobre && (cor & 0xFFFFFF) == 0;      /* texto negro: K 100 % sobreimpreso */
    if (sobre) { b_texto(b, "q /GSOP gs\n", &w->fallo); w->op_usado = true; w->cor_actual = 0xFFFFFFFFu; }
    b_texto(b, "BT\n", &w->fallo);
    if (cor != w->cor_actual) { cor_rellenar(w, b, cor, false); w->cor_actual = cor; }
    int k = formatar_texto(num, sizeof num, "/F%d ", f + 1);
    b_poner(b, num, k, &w->fallo);
    k = fmt_tw(num, tam); b_poner(b, num, k, &w->fallo);
    b_texto(b, " Tf\n", &w->fallo);
    k = fmt_tw(num, extra); b_poner(b, num, k, &w->fallo);
    b_texto(b, e >= 0 && w->emb[e].oblicua ? " Tw\n1 0 0.2126 1 " : " Tw\n1 0 0 1 ", &w->fallo);
    k = fmt_tw(num, x); b_poner(b, num, k, &w->fallo);
    b_poner(b, " ", 1, &w->fallo);
    k = fmt_tw(num, w->alt - y); b_poner(b, num, k, &w->fallo);
    b_texto(b, " Tm\n(", &w->fallo);
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)t[i];
        if (c == '(' || c == ')' || c == '\\') { char e[2] = { '\\', (char)c }; b_poner(b, e, 2, &w->fallo); }
        else if (c < 32 || c >= 127) {
            if (c < 32) continue;
            char e[4] = { '\\', (char)('0' + (c >> 6)), (char)('0' + ((c >> 3) & 7)), (char)('0' + (c & 7)) };
            b_poner(b, e, 4, &w->fallo);
        } else b_poner(b, (const char *)&c, 1, &w->fallo);
    }
    b_texto(b, ") Tj\nET\n", &w->fallo);
    if (sobre) { b_texto(b, "Q\n", &w->fallo); w->cor_actual = 0xFFFFFFFFu; }
}

void pdfw_retangulo(pdfw_t *w, int x, int y, int l, int a, uint32_t cor)
{
    if (w->npag == 0) return;
    bufer_t *b = &w->pag[w->npag - 1];
    char num[48];
    if (cor != w->cor_actual) { cor_rellenar(w, b, cor, false); w->cor_actual = cor; }
    int k = fmt_tw(num, x); b_poner(b, num, k, &w->fallo); b_poner(b, " ", 1, &w->fallo);
    k = fmt_tw(num, w->alt - y - a); b_poner(b, num, k, &w->fallo); b_poner(b, " ", 1, &w->fallo);
    k = fmt_tw(num, l); b_poner(b, num, k, &w->fallo); b_poner(b, " ", 1, &w->fallo);
    k = fmt_tw(num, a); b_poner(b, num, k, &w->fallo);
    b_texto(b, " re f\n", &w->fallo);
}

void pdfw_linha(pdfw_t *w, int x0, int y0, int x1, int y1, int esp, uint32_t cor)
{
    if (w->npag == 0) return;
    bufer_t *b = &w->pag[w->npag - 1];
    char num[48];
    cor_rellenar(w, b, cor, true);
    int k = fmt_tw(num, esp); b_poner(b, num, k, &w->fallo); b_texto(b, " w\n", &w->fallo);
    int v[4] = { x0, w->alt - y0, x1, w->alt - y1 };
    static const char *const sep[4] = { " ", " m ", " ", " l\nS\n" };
    for (int i = 0; i < 4; i++) {
        k = fmt_tw(num, v[i]); b_poner(b, num, k, &w->fallo);
        b_texto(b, sep[i], &w->fallo);
    }
}


/* Número con 5 decimales a partir de cienmilésimas (para las matrices de giro). */
static int fmt_5(char *d, long v)
{
    int n = 0;
    if (v < 0) { d[n++] = '-'; v = -v; }
    n += formatar_texto(d + n, 24, "%d.%05d", (int)(v / 100000), (int)(v % 100000));
    return n;
}

/* seno de 0 a 90 grados por cienmilésimas */
static const int32_t sen_tab[91] = {
    0, 1745, 3490, 5234, 6976, 8716, 10453, 12187, 13917, 15643, 17365, 19081, 20791, 22495, 24192, 25882, 27564, 29237,
    30902, 32557, 34202, 35837, 37461, 39073, 40674, 42262, 43837, 45399, 46947, 48481, 50000, 51504, 52992, 54464, 55919,
    57358, 58779, 60182, 61566, 62932, 64279, 65606, 66913, 68200, 69466, 70711, 71934, 73135, 74314, 75471, 76604, 77715,
    78801, 79864, 80902, 81915, 82904, 83867, 84805, 85717, 86603, 87462, 88295, 89101, 89879, 90631, 91355, 92050, 92718,
    93358, 93969, 94552, 95106, 95630, 96126, 96593, 97030, 97437, 97815, 98163, 98481, 98769, 99027, 99255, 99452, 99619,
    99756, 99863, 99939, 99985, 100000 };
static int sen5(int g)
{
    g %= 360; if (g < 0) g += 360;
    int q = g / 90, r = g % 90;
    int v = q & 1 ? sen_tab[90 - r] : sen_tab[r];
    return q >= 2 ? -v : v;
}

static uint32_t hash_datos(const void *d, long n)
{
    const uint8_t *p = d;
    uint32_t h = 2166136261u;
    for (long i = 0; i < n; i++) h = (h ^ p[i]) * 16777619u;
    return h ^ (uint32_t)n;
}

/* Un flujo zlib (Flate) de d; *nz = tamaño; NULL = sin memoria. */
static uint8_t *zlib_comprimir(const uint8_t *d, int n, int *nz)
{
    int lim = deflar_limite(n) + 16;
    uint8_t *z = aloca((size_t)lim);
    if (!z) return NULL;
    z[0] = 0x78; z[1] = 0x9C;
    int r = deflar(d, n, z + 2, lim - 6, 6);
    if (r < 0) { libera(z); return NULL; }
    int k = 2 + r;
    uint32_t ad = adler32_somar(1, d, (size_t)n);
    z[k++] = (uint8_t)(ad >> 24); z[k++] = (uint8_t)(ad >> 16); z[k++] = (uint8_t)(ad >> 8); z[k++] = (uint8_t)ad;
    *nz = k;
    return z;
}

/* Coloca la imagen k en la página actual: x, y (arriba a la izquierda), l, a en twips. */
static bool img_colocar(pdfw_t *w, int x, int y, int l, int a, int k)
{
    bufer_t *b = &w->pag[w->npag - 1];
    char num[48];
    bool ya = false;
    for (int i = 0; i < w->nuso; i++) if (w->uso[i].pag == w->npag - 1 && w->uso[i].img == k) ya = true;
    if (!ya) {
        if (w->nuso >= MAX_USOS) return false;
        w->uso[w->nuso].pag = w->npag - 1; w->uso[w->nuso].img = k; w->nuso++;
    }
    b_texto(b, "q\n", &w->fallo);
    /* matriz: l 0 0 a x y cm (el origen del PDF está abajo a la izquierda) */
    int n = fmt_tw(num, l); b_poner(b, num, n, &w->fallo); b_texto(b, " 0 0 ", &w->fallo);
    n = fmt_tw(num, a); b_poner(b, num, n, &w->fallo); b_texto(b, " ", &w->fallo);
    n = fmt_tw(num, x); b_poner(b, num, n, &w->fallo); b_texto(b, " ", &w->fallo);
    n = fmt_tw(num, w->alt - y - a); b_poner(b, num, n, &w->fallo); b_texto(b, " cm\n", &w->fallo);
    n = formatar_texto(num, sizeof num, "/Im%d Do\nQ\n", k + 1);
    b_poner(b, num, n, &w->fallo);
    return !w->fallo;
}

/* Busca una imagen igual (mismos bytes y tamaño) ya guardada. */
static int img_buscar(pdfw_t *w, uint32_t h, int n, int pw, int ph, bool jpeg)
{
    for (int i = 0; i < w->nimg; i++)
        if (w->img[i].hash == h && w->img[i].pw == pw && w->img[i].ph == ph && w->img[i].jpeg == jpeg && w->img[i].n >= 0 && w->img[i].smn == 0 && (!jpeg || w->img[i].n == n)) return i;
    return -1;
}

bool pdfw_imagem_rgb(pdfw_t *w, int x, int y, int l, int a, const uint32_t *px, int pw, int ph)
{
    if (w->npag == 0 || w->nimg >= MAX_IMAGENES || pw <= 0 || ph <= 0 || !px || l <= 0 || a <= 0) return false;
    int nc = w->cmyk ? 4 : 3;                           /* X-1a: la imagen se convierte a CMYK píxel a píxel */
    long bruto = (long)nc * pw * ph;
    if (bruto > 0x3FFFFFFF) return false;
    uint32_t h = hash_datos(px, 4L * pw * ph);
    int e = img_buscar(w, h, 0, pw, ph, false);
    if (e >= 0) return img_colocar(w, x, y, l, a, e);
    if (w->nimg >= MAX_IMAGENES) return false;
    uint8_t *raw = aloca((size_t)bruto);
    if (!raw) return false;
    if (w->cmyk) {
        for (long i = 0, k = 0; i < (long)pw * ph; i++) {
            int c, m, yy, kk;
            cmyk_conv(w, (int)((px[i] >> 16) & 255), (int)((px[i] >> 8) & 255), (int)(px[i] & 255), &c, &m, &yy, &kk);
            raw[k++] = (uint8_t)((c * 255 + 500) / 1000); raw[k++] = (uint8_t)((m * 255 + 500) / 1000);
            raw[k++] = (uint8_t)((yy * 255 + 500) / 1000); raw[k++] = (uint8_t)((kk * 255 + 500) / 1000);
        }
    } else {
        for (long i = 0, k = 0; i < (long)pw * ph; i++) {
            raw[k++] = (uint8_t)(px[i] >> 16); raw[k++] = (uint8_t)(px[i] >> 8); raw[k++] = (uint8_t)px[i];
        }
    }
    int nz;
    uint8_t *z = zlib_comprimir(raw, (int)bruto, &nz);
    libera(raw);
    if (!z) return false;
    imgpdf_t *im = &w->img[w->nimg];
    memset(im, 0, sizeof *im);
    im->d = z; im->n = nz; im->pw = pw; im->ph = ph; im->ncomp = nc; im->jpeg = false; im->pag = w->npag - 1; im->hash = h;
    return img_colocar(w, x, y, l, a, w->nimg++);
}

bool pdfw_imagem_rgba(pdfw_t *w, int x, int y, int l, int a, const uint32_t *px, const uint8_t *alfa, int pw, int ph)
{
    if (!alfa) return pdfw_imagem_rgb(w, x, y, l, a, px, pw, ph);
    if (w->cmyk && pw > 0 && ph > 0 && px) {              /* X-1a no admite máscaras suaves: se mezcla con blanco (Quati aplana antes, con lo que haya debajo) */
        uint32_t *mz = aloca(4 * (size_t)pw * (size_t)ph);
        if (!mz) return false;
        for (long i = 0; i < (long)pw * ph; i++) {
            int al = alfa[i];
            uint32_t c = px[i], r = 0;
            for (int sh = 0; sh <= 16; sh += 8) r |= (uint32_t)((((c >> sh) & 255) * al + 255 * (255 - al)) / 255) << sh;
            mz[i] = r;
        }
        bool ok = pdfw_imagem_rgb(w, x, y, l, a, mz, pw, ph);
        libera(mz);
        return ok;
    }
    if (w->npag == 0 || w->nimg >= MAX_IMAGENES || pw <= 0 || ph <= 0 || !px || l <= 0 || a <= 0) return false;
    long bruto = 3L * pw * ph;
    if (bruto > 0x3FFFFFFF) return false;
    uint8_t *raw = aloca((size_t)bruto);
    if (!raw) return false;
    for (long i = 0, k = 0; i < (long)pw * ph; i++) {
        raw[k++] = (uint8_t)(px[i] >> 16); raw[k++] = (uint8_t)(px[i] >> 8); raw[k++] = (uint8_t)px[i];
    }
    int nz, ns;
    uint8_t *z = zlib_comprimir(raw, (int)bruto, &nz);
    libera(raw);
    uint8_t *sm = z ? zlib_comprimir(alfa, pw * ph, &ns) : NULL;
    if (!z || !sm) { libera(z); libera(sm); return false; }
    imgpdf_t *im = &w->img[w->nimg];
    memset(im, 0, sizeof *im);
    im->d = z; im->n = nz; im->pw = pw; im->ph = ph; im->ncomp = 3; im->jpeg = false; im->pag = w->npag - 1;
    im->sm = sm; im->smn = ns;
    return img_colocar(w, x, y, l, a, w->nimg++);
}

bool pdfw_imagem_jpeg(pdfw_t *w, int x, int y, int l, int a, const uint8_t *jpg, int n, int pw, int ph, int ncomp)
{
    if (w->npag == 0 || n <= 0 || !jpg || l <= 0 || a <= 0) return false;
    if (ncomp != 1 && ncomp != 3) return false;
    if (w->cmyk && ncomp == 3) {                          /* X-1a: un JPEG en RGB no vale; se decodifica y se convierte a CMYK */
        imagem_t im;
        if (imagem_decodificar(jpg, n, &im) != 0) return false;
        bool ok = pdfw_imagem_rgb(w, x, y, l, a, im.px, im.larg, im.alt);
        imagem_liberar(&im);
        return ok;
    }
    uint32_t h = hash_datos(jpg, n);
    int e = img_buscar(w, h, n, pw, ph, true);
    if (e >= 0) return img_colocar(w, x, y, l, a, e);
    if (w->nimg >= MAX_IMAGENES) return false;
    uint8_t *c = aloca((size_t)n);
    if (!c) return false;
    memcpy(c, jpg, (size_t)n);
    imgpdf_t *im = &w->img[w->nimg];
    memset(im, 0, sizeof *im);
    im->d = c; im->n = n; im->pw = pw; im->ph = ph; im->ncomp = ncomp; im->jpeg = true; im->pag = w->npag - 1; im->hash = h;
    return img_colocar(w, x, y, l, a, w->nimg++);
}

/* ---------------------------------------------------------------- gráficos vectoriales (D496) */

void pdfw_autor(pdfw_t *w, const char *s) { copia_texto(w->autor, s ? s : "", sizeof w->autor); }
void pdfw_productor(pdfw_t *w, const char *s) { copia_texto(w->productor, s ? s : "", sizeof w->productor); }
void pdfw_cajas(pdfw_t *w, int tx, int ty, int tl, int ta, int sangrado)
{
    w->cajas = true; w->caja[0] = tx; w->caja[1] = ty; w->caja[2] = tl; w->caja[3] = ta; w->sangrado = sangrado;
}

static void emitir(pdfw_t *w, const char *s) { if (w->npag) b_texto(&w->pag[w->npag - 1], s, &w->fallo); }
static void emitir_xy(pdfw_t *w, int x, int y, const char *op)
{
    if (!w->npag) return;
    bufer_t *b = &w->pag[w->npag - 1];
    char num[48];
    int k = fmt_tw(num, x); b_poner(b, num, k, &w->fallo); b_poner(b, " ", 1, &w->fallo);
    k = fmt_tw(num, w->alt - y); b_poner(b, num, k, &w->fallo);
    b_poner(b, " ", 1, &w->fallo); b_texto(b, op, &w->fallo);
}

void pdfw_guardar(pdfw_t *w) { emitir(w, "q\n"); w->cor_actual = 0xFFFFFFFFu; }
void pdfw_restaurar(pdfw_t *w) { emitir(w, "Q\n"); w->cor_actual = 0xFFFFFFFFu; }

void pdfw_girar(pdfw_t *w, int cx, int cy, int grados)
{
    if (!w->npag) return;
    int c = sen5(grados + 90), s = sen5(grados), Y = w->alt - cy;
    /* (cos, -sen, sen, cos) del ángulo: giro horario en pantalla; e y f dejan fijo el centro */
    long long e = (long long)cx * 100000 - (long long)c * cx - (long long)s * Y;       /* en cienmilésimas de twip */
    long long f = (long long)Y * 100000 + (long long)s * cx - (long long)c * Y;
    bufer_t *b = &w->pag[w->npag - 1];
    char num[48];
    int k = fmt_5(num, c); b_poner(b, num, k, &w->fallo); b_poner(b, " ", 1, &w->fallo);
    k = fmt_5(num, -s); b_poner(b, num, k, &w->fallo); b_poner(b, " ", 1, &w->fallo);
    k = fmt_5(num, s); b_poner(b, num, k, &w->fallo); b_poner(b, " ", 1, &w->fallo);
    k = fmt_5(num, c); b_poner(b, num, k, &w->fallo); b_poner(b, " ", 1, &w->fallo);
    /* e y f: cienmilésimas de twip -> centésimas de punto (entre 20000) */
    k = fmt_cent(num, (long)(e / 20000)); b_poner(b, num, k, &w->fallo); b_poner(b, " ", 1, &w->fallo);
    k = fmt_cent(num, (long)(f / 20000)); b_poner(b, num, k, &w->fallo);
    b_texto(b, " cm\n", &w->fallo);
}

void pdfw_recorte(pdfw_t *w, int x, int y, int l, int a)
{
    if (!w->npag) return;
    bufer_t *b = &w->pag[w->npag - 1];
    char num[48];
    int k = fmt_tw(num, x); b_poner(b, num, k, &w->fallo); b_poner(b, " ", 1, &w->fallo);
    k = fmt_tw(num, w->alt - y - a); b_poner(b, num, k, &w->fallo); b_poner(b, " ", 1, &w->fallo);
    k = fmt_tw(num, l); b_poner(b, num, k, &w->fallo); b_poner(b, " ", 1, &w->fallo);
    k = fmt_tw(num, a); b_poner(b, num, k, &w->fallo);
    b_texto(b, " re W n\n", &w->fallo);
}

void pdfw_ruta_mover(pdfw_t *w, int x, int y) { emitir_xy(w, x, y, "m\n"); }
void pdfw_ruta_linea(pdfw_t *w, int x, int y) { emitir_xy(w, x, y, "l\n"); }
void pdfw_ruta_curva(pdfw_t *w, int x1, int y1, int x2, int y2, int x3, int y3)
{
    emitir_xy(w, x1, y1, ""); emitir_xy(w, x2, y2, ""); emitir_xy(w, x3, y3, "c\n");
}
void pdfw_ruta_cerrar(pdfw_t *w) { emitir(w, "h\n"); }

/* Estado gráfico con la transparencia (ca, CA); devuelve su índice o -1. */
static int gs_buscar(pdfw_t *w, int ca, int CA)
{
    for (int i = 0; i < w->ngs; i++) if (w->gs[i][0] == ca && w->gs[i][1] == CA) return i;
    if (w->ngs >= MAX_GS) return -1;
    w->gs[w->ngs][0] = (uint8_t)ca; w->gs[w->ngs][1] = (uint8_t)CA;
    return w->ngs++;
}

void pdfw_opacidad(pdfw_t *w, int relleno, int linea)
{
    if (!w->npag || w->cmyk) return;                      /* X-1a no tiene transparencia */
    int g = gs_buscar(w, relleno, linea);
    if (g < 0) return;
    char t[24];
    int n = formatar_texto(t, sizeof t, "/GS%d gs\n", g + 1);
    b_poner(&w->pag[w->npag - 1], t, n, &w->fallo);
}

void pdfw_ruta_pintar(pdfw_t *w, uint32_t rel, uint32_t lin, int grosor, int guiones)
{
    if (!w->npag) return;
    bufer_t *b = &w->pag[w->npag - 1];
    bool r = (rel >> 24) != 0, l = (lin >> 24) != 0 && grosor > 0;
    if (!r && !l) { b_texto(b, "n\n", &w->fallo); return; }
    if (w->cmyk) {                                        /* sin transparencia: el color se mezcla con el blanco (Quati aplana antes lo que tenga algo debajo) */
        if (r && (rel >> 24) < 255) { int al = (int)(rel >> 24); uint32_t c = rel, q = 0; for (int sh = 0; sh <= 16; sh += 8) q |= (uint32_t)((((c >> sh) & 255) * al + 255 * (255 - al)) / 255) << sh; rel = 0xFF000000u | q; }
        if (l && (lin >> 24) < 255) { int al = (int)(lin >> 24); uint32_t c = lin, q = 0; for (int sh = 0; sh <= 16; sh += 8) q |= (uint32_t)((((c >> sh) & 255) * al + 255 * (255 - al)) / 255) << sh; lin = 0xFF000000u | q; }
    }
    bool tr = !w->cmyk && ((r && (rel >> 24) < 255) || (l && (lin >> 24) < 255));
    if (tr) { b_texto(b, "q\n", &w->fallo); pdfw_opacidad(w, r ? (int)(rel >> 24) : 255, l ? (int)(lin >> 24) : 255); }
    if (r) cor_rellenar(w, b, rel & 0xFFFFFF, false);
    if (l) {
        char num[48];
        cor_rellenar(w, b, lin & 0xFFFFFF, true);
        int k = fmt_tw(num, grosor); b_poner(b, num, k, &w->fallo); b_texto(b, " w\n1 j\n", &w->fallo);
        if (guiones == 1) { k = formatar_texto(num, sizeof num, "[%d %d] 0 d\n", grosor * 3 / 20 + 1, grosor * 2 / 20 + 1); b_poner(b, num, k, &w->fallo); }
        else if (guiones == 2) { k = formatar_texto(num, sizeof num, "[1 %d] 0 d\n1 J\n", grosor * 2 / 20 + 1); b_poner(b, num, k, &w->fallo); }
    }
    b_texto(b, r && l ? "B\n" : r ? "f\n" : "S\n", &w->fallo);
    if (tr) b_texto(b, "Q\n", &w->fallo);
    else if (l && guiones) b_texto(b, "[] 0 d\n0 J\n", &w->fallo);
    w->cor_actual = 0xFFFFFFFFu;
}

/* Una cadena PDF (Latin-1) con las escapadas: lo de fuera del ASCII va en octal. */
static void pdf_cadena(bufer_t *o, const char *t, bool *f)
{
    for (const char *p = t; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c == '(' || c == ')' || c == '\\') b_poner(o, "\\", 1, f);
        if (c >= 32 && c < 127) b_poner(o, (const char *)&c, 1, f);
        else if (c >= 127) { char e[4] = { '\\', (char)('0' + (c >> 6)), (char)('0' + ((c >> 3) & 7)), (char)('0' + (c & 7)) }; b_poner(o, e, 4, f); }
    }
}

/* Escribe un objeto "N 0 obj ... endobj" y apunta su posición. */
static void obj_ini(bufer_t *o, int *pos, int num, bool *fallo)
{
    char t[40];
    pos[num] = o->n;
    int k = formatar_texto(t, sizeof t, "%d 0 obj\n", num);
    b_poner(o, t, k, fallo);
}

/* Un flujo comprimido con Flate: "N 0 obj << extra /Length n /Filter /FlateDecode >> stream ...". */
static void flujo_flate(bufer_t *o, int *pos, int num, const char *extra, const uint8_t *d, int n, bool *f)
{
    int lim = deflar_limite(n) + 16;
    uint8_t *z = aloca((size_t)lim);
    if (!z) { *f = true; return; }
    z[0] = 0x78; z[1] = 0x9C;
    int r = deflar(d, n, z + 2, lim - 6, 6);
    if (r < 0) { libera(z); *f = true; return; }
    int nz = 2 + r;
    uint32_t ad = adler32_somar(1, d, (size_t)n);
    z[nz++] = (uint8_t)(ad >> 24); z[nz++] = (uint8_t)(ad >> 16); z[nz++] = (uint8_t)(ad >> 8); z[nz++] = (uint8_t)ad;
    char t[160];
    obj_ini(o, pos, num, f);
    int k = formatar_texto(t, sizeof t, "<< %s/Length %d /Filter /FlateDecode >>\nstream\n", extra, nz);
    b_poner(o, t, k, f);
    b_poner(o, (const char *)z, nz, f);
    b_texto(o, "\nendstream\nendobj\n", f);
    libera(z);
}

/* La fuente incrustada n (D319): diccionario (num), descriptor (num+1) y archivo (num+2). TrueType:
 * subconjunto en FontFile2; OpenType CFF: la fuente entera en FontFile3 /OpenType. WinAnsi y Widths de 32 a 255. */
static void emb_escribir(pdfw_t *w, bufer_t *o, int *pos, int num, const emb_t *e)
{
    bool *f = &w->fallo;
    pdfw_finfo_t inf;
    int n = 0, original = 0;
    uint8_t *arq = NULL;
    if (prov && prov->info && prov->info(e->fam, e->est, &inf)) arq = prov->archivo(e->fam, e->est, e->usadas, &n, &original);
    if (!arq) { *f = true; return; }
    char t[400], base[80];
    /* nombre con prefijo de subconjunto (seis letras fijas por familia/estilo) en TrueType */
    if (!inf.cff) {
        unsigned h = (unsigned)(e->fam * 2654435761u + (unsigned)e->est * 40503u);
        for (int i = 0; i < 6; i++) { base[i] = (char)('A' + (h % 26)); h = h / 26 + (unsigned)i * 7919u; }
        base[6] = '+';
        copia_texto(base + 7, inf.psname, sizeof base - 7);
    } else copia_texto(base, inf.psname, sizeof base);
    obj_ini(o, pos, num, f);
    int k = formatar_texto(t, sizeof t, "<< /Type /Font /Subtype /%s /BaseFont /%s /FirstChar 32 /LastChar 255 /Encoding /WinAnsiEncoding /FontDescriptor %d 0 R /Widths [",
                           inf.cff ? "Type1" : "TrueType", base, num + 1);
    b_poner(o, t, k, f);
    for (int c = 32; c < 256; c++) {
        int a = prov->ancho ? prov->ancho(e->fam, e->est, (unsigned char)c) : 0;
        k = formatar_texto(t, sizeof t, "%d ", a < 0 ? 0 : a);
        b_poner(o, t, k, f);
    }
    b_texto(o, "] >>\nendobj\n", f);
    obj_ini(o, pos, num + 1, f);
    k = formatar_texto(t, sizeof t, "<< /Type /FontDescriptor /FontName /%s /Flags %d /FontBBox [%d %d %d %d] /ItalicAngle %d /Ascent %d /Descent %d /CapHeight %d /StemV %d /%s %d 0 R >>\nendobj\n",
                       base, inf.flags, inf.bbox[0], inf.bbox[1], inf.bbox[2], inf.bbox[3], inf.angulo, inf.ascent, inf.descent, inf.capheight, inf.stemv,
                       inf.cff ? "FontFile3" : "FontFile2", num + 2);
    b_poner(o, t, k, f);
    char ex[64];
    if (inf.cff) copia_texto(ex, "/Subtype /OpenType ", sizeof ex);
    else formatar_texto(ex, sizeof ex, "/Length1 %d ", original ? original : n);
    flujo_flate(o, pos, num + 2, ex, arq, n, f);
    libera(arq);
}

/* ---------------------------------------------------------------- PDF/X (D498) */

void pdfw_pdfx(pdfw_t *w, int perfil) { w->pdfx = perfil; w->cmyk = perfil == PDFW_X1A; }
void pdfw_negro_sobreimpreso(pdfw_t *w, bool si) { w->negro_sobre = si; }
void pdfw_fecha(pdfw_t *w, uint32_t utc) { w->fecha = utc; }
static uint8_t *copiar_bytes(const uint8_t *d, int n)
{
    uint8_t *c = n > 0 ? aloca((size_t)n) : NULL;
    if (c) memcpy(c, d, (size_t)n);
    return c;
}
void pdfw_intencion(pdfw_t *w, const uint8_t *icc, int n, const char *id, const char *condicion, const char *registro)
{
    libera(w->icc_sal);
    w->icc_sal = copiar_bytes(icc, n);
    w->n_icc_sal = w->icc_sal ? n : 0;
    copia_texto(w->cond_id, id ? id : "", sizeof w->cond_id);
    copia_texto(w->cond_txt, condicion ? condicion : "", sizeof w->cond_txt);
    copia_texto(w->cond_reg, registro ? registro : "", sizeof w->cond_reg);
}
void pdfw_perfil_rgb(pdfw_t *w, const uint8_t *icc, int n)
{
    libera(w->icc_rgb);
    w->icc_rgb = copiar_bytes(icc, n);
    w->n_icc_rgb = w->icc_rgb ? n : 0;
}

/* Fecha civil UTC a partir de segundos desde 1970. */
static void fecha_civil(uint32_t utc, int *an, int *me, int *di, int *ho, int *mi, int *se)
{
    uint32_t dias = utc / 86400u, r = utc % 86400u;
    *ho = (int)(r / 3600); *mi = (int)(r % 3600 / 60); *se = (int)(r % 60);
    long z = (long)dias + 719468;
    long era = z / 146097, doe = z - era * 146097;
    long yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365, y = yoe + era * 400;
    long doy = doe - (365 * yoe + yoe / 4 - yoe / 100), mp = (5 * doy + 2) / 153;
    *di = (int)(doy - (153 * mp + 2) / 5 + 1);
    *me = (int)(mp < 10 ? mp + 3 : mp - 9);
    *an = (int)(y + (*me <= 2));
}

/* Texto Latin-1 como XML en UTF-8 (para el XMP). */
static void xmp_cadena(bufer_t *o, const char *t, bool *f)
{
    for (; *t; t++) {
        unsigned char c = (unsigned char)*t;
        if (c == '&') b_texto(o, "&amp;", f);
        else if (c == '<') b_texto(o, "&lt;", f);
        else if (c == '>') b_texto(o, "&gt;", f);
        else if (c == '"') b_texto(o, "&quot;", f);
        else if (c < 32) b_poner(o, " ", 1, f);
        else if (c < 128) b_poner(o, (const char *)&c, 1, f);
        else { char u[2] = { (char)(0xC0 | (c >> 6)), (char)(0x80 | (c & 0x3F)) }; b_poner(o, u, 2, f); }
    }
}

/* Cuatro palabras de FNV-1a con semillas distintas: el identificador del documento (16 bytes en hexadecimal). */
static void id_documento(const char *d, int n, char *hex)
{
    static const uint32_t semilla[4] = { 2166136261u, 0x9E3779B9u, 0x85EBCA6Bu, 0xC2B2AE35u };
    static const char H[] = "0123456789ABCDEF";
    for (int k = 0; k < 4; k++) {
        uint32_t h = semilla[k];
        for (int i = 0; i < n; i++) h = (h ^ (uint8_t)d[i]) * 16777619u;
        for (int j = 0; j < 8; j++) hex[8 * k + j] = H[(h >> (28 - 4 * j)) & 15];
    }
    hex[32] = 0;
}
/* Un identificador de 32 cifras como «xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx». */
static void id_uuid(const char *hex, char *u)
{
    int k = 0;
    for (int i = 0; i < 32; i++) { if (i == 8 || i == 12 || i == 16 || i == 20) u[k++] = '-'; u[k++] = hex[i]; }
    u[k] = 0;
}

bool pdfw_finalizar(pdfw_t *w, uint8_t **dados, int *tam)
{
    if (w->npag == 0 || w->fallo) return false;
    int img_base = 16 + 2 * w->npag;       /* las imágenes van después de las páginas */
    int emb_base = img_base + w->nimg;       /* luego, 3 objetos por fuente incrustada: diccionario, descriptor y archivo */
    int gs_base = emb_base + 3 * w->nemb;      /* luego los estados de transparencia y las máscaras de las imágenes con alfa */
    int nsm = 0;
    for (int q = 0; q < w->nimg; q++) if (w->img[q].smn) nsm++;
    int sm_base = gs_base + w->ngs;
    int x_base = sm_base + nsm;                /* PDF/X: perfil de salida, OutputIntent, XMP y (X-4) el perfil RGB; después el estado de sobreimpresión */
    bool x = w->pdfx != PDFW_X_NINGUNO;
    if (x && (!w->icc_sal || (w->pdfx == PDFW_X4 && !w->icc_rgb))) return false;     /* PDF/X sin su perfil ICC no es PDF/X */
    int nx = x ? (w->pdfx == PDFW_X4 ? 4 : 3) : 0;
    int op_base = x_base + nx;
    int nobj = 3 + 12 + 2 * w->npag + w->nimg + 3 * w->nemb + w->ngs + nsm + nx + (w->op_usado ? 1 : 0);   /* 1 catálogo, 2 páginas, 3 info, 4..15 fuentes, luego contenido+página */
    uint32_t utc = w->fecha ? w->fecha : (x ? hora_utc(NULL) : 0);
    char fch[24] = "", fch_xmp[32] = "";
    if (utc) {
        int an, me, di, ho, mi, se;
        fecha_civil(utc, &an, &me, &di, &ho, &mi, &se);
        formatar_texto(fch, sizeof fch, "D:%04d%02d%02d%02d%02d%02dZ", an, me, di, ho, mi, se);
        formatar_texto(fch_xmp, sizeof fch_xmp, "%04d-%02d-%02dT%02d:%02d:%02dZ", an, me, di, ho, mi, se);
    }
    const char *vers_x = w->pdfx == PDFW_X4 ? "PDF/X-4" : "PDF/X-1a:2003";
    if (x && !w->cajas) { w->cajas = true; w->caja[0] = w->caja[1] = 0; w->caja[2] = w->larg; w->caja[3] = w->alt; w->sangrado = 0; }
    int *pos = aloca_zerado(sizeof(int) * (size_t)(nobj + 1));
    if (!pos) return false;
    bufer_t o = { 0, 0, 0 };
    bool *f = &w->fallo;
    char t[256];
    b_texto(&o, w->pdfx == PDFW_X4 ? "%PDF-1.6\n%\xE2\xE3\xCF\xD3\n" : "%PDF-1.4\n%\xE2\xE3\xCF\xD3\n", f);
    int k;
    obj_ini(&o, pos, 1, f);
    b_texto(&o, "<< /Type /Catalog /Pages 2 0 R", f);
    if (x) {
        k = formatar_texto(t, sizeof t, " /Metadata %d 0 R /OutputIntents [%d 0 R]", x_base + 2, x_base + 1);
        b_poner(&o, t, k, f);
    }
    b_texto(&o, " >>\nendobj\n", f);
    obj_ini(&o, pos, 2, f);
    b_texto(&o, "<< /Type /Pages /Kids [", f);
    for (int i = 0; i < w->npag; i++) {
        int k = formatar_texto(t, sizeof t, "%d 0 R ", 17 + 2 * i);
        b_poner(&o, t, k, f);
    }
    k = formatar_texto(t, sizeof t, "] /Count %d >>\nendobj\n", w->npag);
    b_poner(&o, t, k, f);
    obj_ini(&o, pos, 3, f);
    b_texto(&o, "<< /Producer (", f);
    pdf_cadena(&o, w->productor[0] ? w->productor : "SaguiOS Pluma", f);
    b_texto(&o, ") /Title (", f);
    pdf_cadena(&o, w->titulo, f);
    b_texto(&o, ")", f);
    if (w->autor[0]) { b_texto(&o, " /Author (", f); pdf_cadena(&o, w->autor, f); b_texto(&o, ")", f); }
    if (x) {
        k = formatar_texto(t, sizeof t, " /CreationDate (%s) /ModDate (%s) /Trapped /False /GTS_PDFXVersion (%s)", fch, fch, vers_x);
        b_poner(&o, t, k, f);
        if (w->pdfx == PDFW_X1A) { k = formatar_texto(t, sizeof t, " /GTS_PDFXConformance (%s)", vers_x); b_poner(&o, t, k, f); }
    }
    b_texto(&o, " >>\nendobj\n", f);
    for (int i = 0; i < 12; i++) {
        obj_ini(&o, pos, 4 + i, f);
        k = formatar_texto(t, sizeof t, "<< /Type /Font /Subtype /Type1 /BaseFont /%s /Encoding /WinAnsiEncoding >>\nendobj\n", nomes_fonte[i]);
        b_poner(&o, t, k, f);
    }
    for (int p = 0; p < w->npag && !*f; p++) {
        bufer_t *c = &w->pag[p];
        int lim = deflar_limite(c->n) + 16;
        uint8_t *z = aloca((size_t)lim);
        if (!z) { *f = true; break; }
        int nz = 2;
        z[0] = 0x78; z[1] = 0x9C;
        int r = deflar((const uint8_t *)c->d, c->n, z + 2, lim - 6, 6);
        if (r < 0) { libera(z); *f = true; break; }
        nz += r;
        uint32_t ad = adler32_somar(1, c->d, (size_t)c->n);
        z[nz++] = (uint8_t)(ad >> 24); z[nz++] = (uint8_t)(ad >> 16); z[nz++] = (uint8_t)(ad >> 8); z[nz++] = (uint8_t)ad;
        obj_ini(&o, pos, 16 + 2 * p, f);
        k = formatar_texto(t, sizeof t, "<< /Length %d /Filter /FlateDecode >>\nstream\n", nz);
        b_poner(&o, t, k, f);
        b_poner(&o, (const char *)z, nz, f);
        b_texto(&o, "\nendstream\nendobj\n", f);
        libera(z);
        obj_ini(&o, pos, 17 + 2 * p, f);
        b_texto(&o, "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 ", f);
        char a[24];
        k = fmt_tw(a, w->larg); b_poner(&o, a, k, f); b_poner(&o, " ", 1, f);
        k = fmt_tw(a, w->alt); b_poner(&o, a, k, f);
        b_texto(&o, "]", f);
        if (w->cajas) {            /* TrimBox (el corte) y BleedBox (corte más sangrado), con el origen del PDF abajo */
            static const char *const nombres[2] = { " /TrimBox [", " /BleedBox [" };
            for (int bx = 0; bx < 2; bx++) {
                int sg = bx ? w->sangrado : 0;
                int x0 = w->caja[0] - sg, x1 = w->caja[0] + w->caja[2] + sg;
                int y0 = w->alt - (w->caja[1] + w->caja[3] + sg), y1 = w->alt - (w->caja[1] - sg);
                if (x0 < 0) x0 = 0;
                if (y0 < 0) y0 = 0;
                if (x1 > w->larg) x1 = w->larg;
                if (y1 > w->alt) y1 = w->alt;
                b_texto(&o, nombres[bx], f);
                int vv[4] = { x0, y0, x1, y1 };
                for (int q = 0; q < 4; q++) { k = fmt_tw(a, vv[q]); b_poner(&o, a, k, f); b_poner(&o, q < 3 ? " " : "]", 1, f); }
            }
        }
        if (w->pdfx == PDFW_X4) b_texto(&o, " /Group << /Type /Group /S /Transparency /CS /DeviceRGB >>", f);
        b_texto(&o, " /Resources << /Font << ", f);
        for (int i = 0; i < 12; i++) {
            if (!w->fuente_usada[i]) continue;         /* solo las estándar que el documento usa: pdffonts no lista las demás */
            k = formatar_texto(t, sizeof t, "/F%d %d 0 R ", i + 1, 4 + i);
            b_poner(&o, t, k, f);
        }
        for (int i = 0; i < w->nemb; i++) {
            k = formatar_texto(t, sizeof t, "/F%d %d 0 R ", 13 + i, emb_base + 3 * i);
            b_poner(&o, t, k, f);
        }
        b_texto(&o, ">> ", f);
        bool hay_img = false;
        for (int q = 0; q < w->nuso; q++) if (w->uso[q].pag == p) hay_img = true;
        if (hay_img) {
            b_texto(&o, "/XObject << ", f);
            for (int q = 0; q < w->nuso; q++) if (w->uso[q].pag == p) {
                k = formatar_texto(t, sizeof t, "/Im%d %d 0 R ", w->uso[q].img + 1, img_base + w->uso[q].img);
                b_poner(&o, t, k, f);
            }
            b_texto(&o, ">> ", f);
        }
        if (w->ngs || w->op_usado) {
            b_texto(&o, "/ExtGState << ", f);
            for (int q = 0; q < w->ngs; q++) { k = formatar_texto(t, sizeof t, "/GS%d %d 0 R ", q + 1, gs_base + q); b_poner(&o, t, k, f); }
            if (w->op_usado) { k = formatar_texto(t, sizeof t, "/GSOP %d 0 R ", op_base); b_poner(&o, t, k, f); }
            b_texto(&o, ">> ", f);
        }
        if (w->pdfx == PDFW_X4) {                       /* el RGB sin perfil se interpreta como sRGB (perfil propio incrustado) */
            k = formatar_texto(t, sizeof t, "/ColorSpace << /DefaultRGB [/ICCBased %d 0 R] >> ", x_base + 3);
            b_poner(&o, t, k, f);
        }
        k = formatar_texto(t, sizeof t, ">> /Contents %d 0 R >>\nendobj\n", 16 + 2 * p);
        b_poner(&o, t, k, f);
    }
    for (int q = 0; q < w->nimg && !*f; q++) {
        const imgpdf_t *im = &w->img[q];
        obj_ini(&o, pos, img_base + q, f);
        char sm[40] = "";
        if (im->smn) { int idx = 0; for (int r = 0; r < q; r++) if (w->img[r].smn) idx++; formatar_texto(sm, sizeof sm, "/SMask %d 0 R ", sm_base + idx); }
        k = formatar_texto(t, sizeof t, "<< /Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace /%s /BitsPerComponent 8 %s/Filter /%s /Length %d >>\nstream\n",
                           im->pw, im->ph, im->ncomp == 1 ? "DeviceGray" : im->ncomp == 4 ? "DeviceCMYK" : "DeviceRGB", sm, im->jpeg ? "DCTDecode" : "FlateDecode", im->n);
        b_poner(&o, t, k, f);
        b_poner(&o, (const char *)im->d, im->n, f);
        b_texto(&o, "\nendstream\nendobj\n", f);
    }
    for (int q = 0; q < w->nemb && !*f; q++) emb_escribir(w, &o, pos, emb_base + 3 * q, &w->emb[q]);
    for (int q = 0; q < w->ngs && !*f; q++) {
        obj_ini(&o, pos, gs_base + q, f);
        k = formatar_texto(t, sizeof t, "<< /Type /ExtGState /ca %d.%02d /CA %d.%02d >>\nendobj\n", w->gs[q][0] * 100 / 255 / 100, w->gs[q][0] * 100 / 255 % 100,
                           w->gs[q][1] * 100 / 255 / 100, w->gs[q][1] * 100 / 255 % 100);
        b_poner(&o, t, k, f);
    }
    for (int q = 0, idx = 0; q < w->nimg && !*f; q++) {
        const imgpdf_t *im = &w->img[q];
        if (!im->smn) continue;
        obj_ini(&o, pos, sm_base + idx++, f);
        k = formatar_texto(t, sizeof t, "<< /Type /XObject /Subtype /Image /Width %d /Height %d /ColorSpace /DeviceGray /BitsPerComponent 8 /Filter /FlateDecode /Length %d >>\nstream\n", im->pw, im->ph, im->smn);
        b_poner(&o, t, k, f);
        b_poner(&o, (const char *)im->sm, im->smn, f);
        b_texto(&o, "\nendstream\nendobj\n", f);
    }
    if (x && !*f) {
        /* el perfil de salida (CMYK) y el del RGB por defecto (X-4): flujos ICC con Flate */
        for (int q = 0; q < (w->pdfx == PDFW_X4 ? 2 : 1); q++) {
            const uint8_t *icc = q ? w->icc_rgb : w->icc_sal;
            int ni = q ? w->n_icc_rgb : w->n_icc_sal, num = q ? x_base + 3 : x_base;
            flujo_flate(&o, pos, num, q ? "/N 3 /Alternate /DeviceRGB " : "/N 4 /Alternate /DeviceCMYK ", icc, ni, f);
        }
        obj_ini(&o, pos, x_base + 1, f);
        b_texto(&o, "<< /Type /OutputIntent /S /GTS_PDFX /OutputConditionIdentifier (", f);
        pdf_cadena(&o, w->cond_id, f);
        b_texto(&o, ") /OutputCondition (", f);
        pdf_cadena(&o, w->cond_txt, f);
        b_texto(&o, ")", f);
        if (w->cond_reg[0]) { b_texto(&o, " /RegistryName (", f); pdf_cadena(&o, w->cond_reg, f); b_texto(&o, ")", f); }
        k = formatar_texto(t, sizeof t, " /Info (%s) /DestOutputProfile %d 0 R >>\nendobj\n", w->cond_id, x_base);
        b_poner(&o, t, k, f);
        /* XMP sin comprimir (los metadatos no llevan filtro) */
        bufer_t xm = { 0, 0, 0 };
        char id1[40], id2[40];
        id_documento(o.d, o.n, id1);
        id_documento(w->titulo, (int)tam_texto(w->titulo), id2);
        b_texto(&xm, "<?xpacket begin=\"\xEF\xBB\xBF\" id=\"W5M0MpCehiHzreSzNTczkc9d\"?>\n<x:xmpmeta xmlns:x=\"adobe:ns:meta/\">\n <rdf:RDF xmlns:rdf=\"http://www.w3.org/1999/02/22-rdf-syntax-ns#\">\n", f);
        b_texto(&xm, "  <rdf:Description rdf:about=\"\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\">\n   <dc:format>application/pdf</dc:format>\n   <dc:title><rdf:Alt><rdf:li xml:lang=\"x-default\">", f);
        xmp_cadena(&xm, w->titulo, f);
        b_texto(&xm, "</rdf:li></rdf:Alt></dc:title>\n", f);
        if (w->autor[0]) { b_texto(&xm, "   <dc:creator><rdf:Seq><rdf:li>", f); xmp_cadena(&xm, w->autor, f); b_texto(&xm, "</rdf:li></rdf:Seq></dc:creator>\n", f); }
        b_texto(&xm, "  </rdf:Description>\n  <rdf:Description rdf:about=\"\" xmlns:xmp=\"http://ns.adobe.com/xap/1.0/\">\n", f);
        k = formatar_texto(t, sizeof t, "   <xmp:CreateDate>%s</xmp:CreateDate>\n   <xmp:ModifyDate>%s</xmp:ModifyDate>\n   <xmp:MetadataDate>%s</xmp:MetadataDate>\n", fch_xmp, fch_xmp, fch_xmp);
        b_poner(&xm, t, k, f);
        b_texto(&xm, "   <xmp:CreatorTool>", f);
        xmp_cadena(&xm, w->productor[0] ? w->productor : "SaguiOS", f);
        b_texto(&xm, "</xmp:CreatorTool>\n  </rdf:Description>\n  <rdf:Description rdf:about=\"\" xmlns:pdf=\"http://ns.adobe.com/pdf/1.3/\">\n   <pdf:Producer>", f);
        xmp_cadena(&xm, w->productor[0] ? w->productor : "SaguiOS", f);
        b_texto(&xm, "</pdf:Producer>\n   <pdf:Trapped>False</pdf:Trapped>\n  </rdf:Description>\n  <rdf:Description rdf:about=\"\" xmlns:xmpMM=\"http://ns.adobe.com/xap/1.0/mm/\">\n", f);
        char u1[40], u2[40];
        id_uuid(id1, u1); id_uuid(id2, u2);
        k = formatar_texto(t, sizeof t, "   <xmpMM:DocumentID>uuid:%s</xmpMM:DocumentID>\n   <xmpMM:InstanceID>uuid:%s</xmpMM:InstanceID>\n", u1, u2);
        b_poner(&xm, t, k, f);
        b_texto(&xm, "   <xmpMM:VersionID>1</xmpMM:VersionID>\n   <xmpMM:RenditionClass>default</xmpMM:RenditionClass>\n  </rdf:Description>\n  <rdf:Description rdf:about=\"\" xmlns:pdfxid=\"http://www.npes.org/pdfx/ns/id/\">\n", f);
        k = formatar_texto(t, sizeof t, "   <pdfxid:GTS_PDFXVersion>%s</pdfxid:GTS_PDFXVersion>\n", vers_x);
        b_poner(&xm, t, k, f);
        b_texto(&xm, "  </rdf:Description>\n </rdf:RDF>\n</x:xmpmeta>\n<?xpacket end=\"w\"?>", f);
        obj_ini(&o, pos, x_base + 2, f);
        k = formatar_texto(t, sizeof t, "<< /Type /Metadata /Subtype /XML /Length %d >>\nstream\n", xm.n);
        b_poner(&o, t, k, f);
        b_poner(&o, xm.d, xm.n, f);
        b_texto(&o, "\nendstream\nendobj\n", f);
        libera(xm.d);
    }
    if (w->op_usado && !*f) {
        obj_ini(&o, pos, op_base, f);
        b_texto(&o, "<< /Type /ExtGState /OP true /op true /OPM 1 >>\nendobj\n", f);
    }
    int xref = o.n;
    char idh[40];
    id_documento(o.d, o.n, idh);
    k = formatar_texto(t, sizeof t, "xref\n0 %d\n0000000000 65535 f \n", nobj + 1);
    b_poner(&o, t, k, f);
    for (int i = 1; i <= nobj; i++) {
        k = formatar_texto(t, sizeof t, "%010d 00000 n \n", pos[i]);
        b_poner(&o, t, k, f);
    }
    if (x) k = formatar_texto(t, sizeof t, "trailer\n<< /Size %d /Root 1 0 R /Info 3 0 R /ID [<%s> <%s>] >>\nstartxref\n%d\n%%%%EOF\n", nobj + 1, idh, idh, xref);
    else k = formatar_texto(t, sizeof t, "trailer\n<< /Size %d /Root 1 0 R /Info 3 0 R >>\nstartxref\n%d\n%%%%EOF\n", nobj + 1, xref);
    b_poner(&o, t, k, f);
    libera(pos);
    if (*f) { libera(o.d); return false; }
    *dados = (uint8_t *)o.d;
    *tam = o.n;
    return true;
}
