// SPDX-License-Identifier: GPL-3.0-or-later
/* quati_modelo.h - el documento de Quati (D496): páginas con cuadros, historias de texto enlazables, estilos, recursos
 * (imágenes), páginas maestras, guías, historial por copias, formato `.quati` (JSON) y combinar correspondencia.
 *
 * Unidades: las medidas del documento van en **décimas de milímetro** (dmm); el texto se maqueta en **twips** (1/20 de punto),
 * como el escritor de PDF de la libsagui. 1 dmm = 720/127 twips. Todo en enteros (D076). El texto es Latin-1; el `.quati`, UTF-8. */
#ifndef QUATI_MODELO_H
#define QUATI_MODELO_H
#include "json_mini.h"

#define MAXP     64          /* páginas */
#define MAXC     120         /* cuadros por página */
#define MAXHIS   96          /* historias (textos) */
#define MAXEST   250         /* estilos de carácter distintos */
#define MAXRES   48          /* imágenes */
#define MAXMAE   6           /* páginas maestras */
#define MAXGUIA  24
#define TXT_WA   64
#define TXT_TABLA 480
#define TXT_TABX 240
#define COLS_MAX 6

enum { Q_TEXTO, Q_IMAGEN, Q_FORMA, Q_LINEA, Q_WORDART, Q_TABLA, Q_GAL, Q_N };      /* Q_GAL: elemento de la galería (D538) */
enum { F_RECT, F_REDOND, F_ELIPSE, F_TRIANGULO, F_ROMBO, F_ESTRELLA, F_FLECHA, F_N };
enum { AJ_RELLENAR, AJ_AJUSTAR, AJ_ESTIRAR };                 /* imagen: cómo se acomoda en su cuadro */
enum { AL_IZQ, AL_CEN, AL_DER, AL_JUST };
#define TOKEN_PAG '\x01'                                      /* el número de página automático en una historia */

static const char *const FORMA_CLAVE[F_N] = { "rect", "redond", "elipse", "triangulo", "rombo", "estrella", "flecha" };
static const char *const TIPO_CLAVE[Q_N] = { "texto", "imagen", "forma", "linea", "wordart", "tabla", "galeria" };

typedef struct {
    int id, tipo, sub;              /* sub: forma (F_*), ajuste de imagen (AJ_*) o línea (0 baja, 1 sube) */
    int x, y, l, a, rot;            /* dmm y grados (sentido horario) */
    uint32_t relleno, linea;        /* 0xAARRGGBB */
    int grosor, guiones;            /* grosor del borde en dmm; 0 continua, 1 rayas, 2 puntos */
    int grupo;                      /* los cuadros con el mismo grupo se mueven juntos (0 = suelto) */
    bool sel, flecha_ini, flecha_fin, bloqueado;
    int his, sig;                   /* texto: historia y siguiente cuadro enlazado (id) */
    int cols, canal, margen;        /* texto: columnas, hueco entre ellas y margen interior (dmm) */
    int res, rx, ry, rl, ra;        /* imagen: recurso y recorte en milésimas de la imagen */
    char wtxt[TXT_WA];              /* WordArt: texto */
    int west, wfam, wsty;           /* WordArt: estilo de la galería, familia y estilo (negrita/cursiva) */
    int nf, nc, tam;                /* tabla: filas, columnas y cuerpo en puntos */
    bool cabecera;                  /* tabla: la primera fila en negrita y con fondo */
    char celdas[TXT_TABLA];         /* tabla: texto por filas (\n) y columnas (\t); \v = salto de línea dentro de la celda */
    char tabx[TXT_TABX];            /* tabla: celdas unidas, fondos y bordes por celda (ver quati_dibujo.h) */
} cuadro_t;

typedef struct { cuadro_t *c; int n, cap; int maestra; char nombre[24]; } pagina_t;

typedef struct { char fam[40]; uint8_t est, sub; int tam; uint32_t color; int famid; int cest; } estilo_t;     /* famid: lo resuelve el sistema (no se guarda); cest: estilo de carácter con nombre (k + 1) */
/* Formato de un párrafo (D537). Todo a cero = «el de la historia». Medidas en dmm. */
#define MAXTAB 6
enum { TAB_IZQ, TAB_CEN, TAB_DER, TAB_DEC };                  /* tipos de tabulador */
enum { REL_NADA, REL_PUNTOS, REL_GUIONES, REL_LINEA };        /* relleno (guía) del tabulador */
enum { LI_NADA, LI_DISCO, LI_CIRCULO, LI_CUADRADO, LI_GUION, LI_FLECHA, LI_NUM, LI_NUMPAR, LI_ALFA, LI_ALFA_M, LI_ROMANO, LI_ROMANO_M, LI_N };
typedef struct { int pos; uint8_t tipo, rell; } tab_t;
typedef struct {
    uint8_t alin1;                  /* 0 = la de la historia; 1 + AL_* */
    uint8_t lista, nivel, ntab;     /* viñeta o numeración (LI_*), nivel 0..3 y tabuladores */
    int inter;                      /* % (0 = el de la historia) */
    int antes, desp;                /* espacio antes y después (dmm) */
    int sang1, sangi, sangd;        /* sangría de primera línea (relativa), izquierda y derecha (dmm) */
    int estilo;                     /* estilo de párrafo con nombre: 0 ninguno, k + 1 = D.pest[k] */
    tab_t tab[MAXTAB];              /* ordenados por posición (dmm, desde el borde izquierdo de la columna) */
} par_t;
typedef struct { char *t; uint8_t *s; int n, cap; int alin, inter; par_t *par; int npar, parcap; } historia_t;     /* inter: interlineado en % */
typedef struct { char nombre[64]; uint8_t *datos; int n; int formato, ancho, alto; char ruta[160]; bool incrustar; } recurso_t;
enum { RF_JPEG, RF_PNG, RF_GIF, RF_BMP, RF_OTRO };

#define MAXPEST 24           /* estilos de párrafo con nombre */
#define MAXCEST 16           /* estilos de carácter con nombre */
typedef struct { char nombre[32]; par_t p; estilo_t e; } pestilo_t;     /* p y e: lo que fija el estilo (tamaño, fuente, color, alineación...) */
typedef struct { char nombre[32]; estilo_t e; } cestilo_t;
typedef struct {
    char titulo[80], autor[48];
    int ancho, alto, mt, mb, mi, md;            /* hoja y márgenes en dmm */
    bool doble;                                 /* páginas enfrentadas */
    int sangrado;                               /* dmm */
    pagina_t pag[MAXP]; int npag;
    pagina_t mae[MAXMAE]; int nmae;
    historia_t his[MAXHIS]; int nhis;
    estilo_t est[MAXEST]; int nest;
    pestilo_t pest[MAXPEST]; int npest;         /* estilos con nombre (D537) */
    cestilo_t cest[MAXCEST]; int ncest;
    recurso_t res[MAXRES]; int nres;            /* solo crece: los datos se comparten entre copias del historial */
    int gv[MAXGUIA], ngv, gh[MAXGUIA], ngh;    /* guías (dmm) */
    int sig_id;
} doc_t;

static doc_t D;

/* ------------------------------------------------------------ unidades */
static int dmm_tw(int d) { return (int)(((long long)d * 720 + (d < 0 ? -63 : 63)) / 127); }
static int tw_dmm(int t) { return (int)(((long long)t * 127 + (t < 0 ? -360 : 360)) / 720); }
static unsigned raiz_u(unsigned n)                  /* raíz cuadrada entera */
{
    unsigned r = 0, bit = 1u << 30;
    while (bit > n) bit >>= 2;
    while (bit) { if (n >= r + bit) { n -= r + bit; r = (r >> 1) + bit; } else r >>= 1; bit >>= 2; }
    return r;
}
static int limitar_i(int v, int a, int b) { return v < a ? a : v > b ? b : v; }

typedef struct { const char *nombre; int l, a; } papel_t;
static const papel_t PAPELES[] = {
    { "A4", 2100, 2970 }, { "A5", 1480, 2100 }, { "A3", 2970, 4200 }, { "A6", 1050, 1480 }, { "Carta", 2159, 2794 },
    { "Tarjeta de visita", 850, 550 }, { "Cuadrado 20", 2000, 2000 }, { "Personalizado", 2100, 2970 },
};
#define PAPELES_N 8

/* ------------------------------------------------------------ búfer propio: un alias de jbuf */
typedef jbuf_t buf_t;
#define buf_c jbuf_c
#define buf_s jbuf_s
#define buf_f jbuf_f

/* ------------------------------------------------------------ fuentes */
static int fam_resolver(const char *nombre)
{
    const fuentes_prov_t *p = fuentes_prov_obter();
    if (p && p->resolver && nombre[0]) {
        int f = p->resolver(nombre);
        if (f >= 0) return f;
    }
    if (comeca_com(nombre, "Times") || comeca_com(nombre, "Serif")) return PDFW_SERIF;
    if (comeca_com(nombre, "Courier") || comeca_com(nombre, "Mono")) return PDFW_MONO;
    return PDFW_SANS;
}

/* ------------------------------------------------------------ estilos de carácter */
static int est_buscar(const estilo_t *e)       /* busca o crea; devuelve el índice */
{
    for (int i = 0; i < D.nest; i++) {
        const estilo_t *o = &D.est[i];
        if (o->est == e->est && o->sub == e->sub && o->tam == e->tam && o->color == e->color && o->cest == e->cest && compara_texto(o->fam, e->fam) == 0) return i;
    }
    if (D.nest >= MAXEST) return 0;
    estilo_t *n = &D.est[D.nest];
    *n = *e;
    n->famid = fam_resolver(n->fam);
    return D.nest++;
}
static void est_resolver_todos(void) { for (int i = 0; i < D.nest; i++) D.est[i].famid = fam_resolver(D.est[i].fam); }
static const char *FAM_DEFECTO = "DejaVu Sans";
static estilo_t est_defecto(void)
{
    estilo_t e;
    memset(&e, 0, sizeof e);
    copia_texto(e.fam, FAM_DEFECTO, sizeof e.fam);
    e.tam = 12; e.color = 0x000000;
    return e;
}

/* Cambios que se aplican a un trozo de texto (-1 / NULL = no tocar). */
typedef struct { const char *fam; int tam; int pon, quita; int sub; int color; } fmt_t;     /* color -1 = no */
static estilo_t est_aplicar(const estilo_t *o, const fmt_t *f)
{
    estilo_t e = *o;
    e.cest = 0;                                  /* un cambio local deja de ser «el estilo de carácter» */
    if (f->fam && f->fam[0]) copia_texto(e.fam, f->fam, sizeof e.fam);
    if (f->tam > 0) e.tam = f->tam;
    e.est = (uint8_t)((e.est | f->pon) & ~f->quita);
    if (f->sub >= 0) e.sub = (uint8_t)f->sub;
    if (f->color >= 0) e.color = (uint32_t)f->color & 0xFFFFFF;
    return e;
}

/* ------------------------------------------------------------ historias */
static void lay_invalidar(void);
/* Quita las historias que ya no usa ningún cuadro (los cuadros borrados las dejan huérfanas) y renumera. */
static void his_limpiar(void)
{
    bool usada[MAXHIS];
    memset(usada, 0, sizeof usada);
    for (int k = 0; k < D.npag; k++) for (int i = 0; i < D.pag[k].n; i++) { const cuadro_t *c = &D.pag[k].c[i]; if (c->tipo == Q_TEXTO && c->his >= 0 && c->his < D.nhis) usada[c->his] = true; }
    for (int k = 0; k < D.nmae; k++) for (int i = 0; i < D.mae[k].n; i++) { const cuadro_t *c = &D.mae[k].c[i]; if (c->tipo == Q_TEXTO && c->his >= 0 && c->his < D.nhis) usada[c->his] = true; }
    int nuevo[MAXHIS], m = 0;
    for (int i = 0; i < D.nhis; i++) {
        if (usada[i]) { nuevo[i] = m; if (m != i) D.his[m] = D.his[i]; m++; }
        else { nuevo[i] = -1; libera(D.his[i].t); libera(D.his[i].s); libera(D.his[i].par); }
    }
    for (int i = m; i < D.nhis; i++) memset(&D.his[i], 0, sizeof D.his[0]);
    for (int k = 0; k < D.npag; k++) for (int i = 0; i < D.pag[k].n; i++) { cuadro_t *c = &D.pag[k].c[i]; if (c->tipo == Q_TEXTO && c->his >= 0 && c->his < D.nhis) c->his = nuevo[c->his]; }
    for (int k = 0; k < D.nmae; k++) for (int i = 0; i < D.mae[k].n; i++) { cuadro_t *c = &D.mae[k].c[i]; if (c->tipo == Q_TEXTO && c->his >= 0 && c->his < D.nhis) c->his = nuevo[c->his]; }
    D.nhis = m;
    lay_invalidar();
}
static int his_nueva(const char *texto)
{
    if (D.nhis >= MAXHIS) his_limpiar();
    if (D.nhis >= MAXHIS) return -1;
    historia_t *h = &D.his[D.nhis];
    memset(h, 0, sizeof *h);
    h->inter = 100;
    int n = (int)tam_texto(texto);
    h->cap = n + 64;
    h->t = aloca((size_t)h->cap);
    h->s = aloca((size_t)h->cap);
    if (!h->t || !h->s) { libera(h->t); libera(h->s); memset(h, 0, sizeof *h); return -1; }
    estilo_t e = est_defecto();
    int st = est_buscar(&e);
    memcpy(h->t, texto, (size_t)n);
    memset(h->s, st, (size_t)n);
    h->t[n] = 0; h->n = n;
    return D.nhis++;
}
/* ---- formato por párrafo: el párrafo k es el que va tras k saltos de línea (\n). Los que no están en h->par tienen el formato por defecto. */
static const par_t PAR_VACIO;
static int his_saltos(const historia_t *h, int a, int b)         /* número de \n en [a, b) */
{
    int n = 0;
    if (a < 0) a = 0;
    if (b > h->n) b = h->n;
    for (int i = a; i < b; i++) if (h->t[i] == '\n') n++;
    return n;
}
static int his_par_de(const historia_t *h, int off) { return his_saltos(h, 0, off); }
static int his_npar(const historia_t *h) { return his_saltos(h, 0, h->n) + 1; }
static const par_t *par_ver(const historia_t *h, int k) { return k >= 0 && k < h->npar ? &h->par[k] : &PAR_VACIO; }
static par_t *par_mod(historia_t *h, int k)                       /* crece la tabla hasta k */
{
    if (k < 0) return NULL;
    if (k >= h->parcap) {
        int nc = k + 16;
        par_t *np = realoca(h->par, sizeof(par_t) * (size_t)nc);
        if (!np) return NULL;
        h->par = np; h->parcap = nc;
    }
    while (h->npar <= k) memset(&h->par[h->npar++], 0, sizeof(par_t));
    return &h->par[k];
}
static void par_tabs_ordenar(par_t *p)
{
    for (int i = 1; i < p->ntab; i++) for (int j = i; j > 0 && p->tab[j].pos < p->tab[j - 1].pos; j--) { tab_t t = p->tab[j]; p->tab[j] = p->tab[j - 1]; p->tab[j - 1] = t; }
}
/* Tras sustituir [a, b) por un texto con ni saltos y nr saltos quitados: los párrafos que se unen desaparecen y los nuevos heredan el del punto de corte. */
static void par_ajustar(historia_t *h, int p0, int nr, int ni)
{
    if (h->npar <= p0 || (nr == 0 && ni == 0)) return;
    if (p0 + 1 + nr <= h->npar) { memmove(&h->par[p0 + 1], &h->par[p0 + 1 + nr], sizeof(par_t) * (size_t)(h->npar - (p0 + 1 + nr))); h->npar -= nr; }
    else h->npar = p0 + 1;
    if (ni > 0) {
        if (h->npar + ni > h->parcap) {
            int nc = h->npar + ni + 16;
            par_t *np = realoca(h->par, sizeof(par_t) * (size_t)nc);
            if (!np) return;
            h->par = np; h->parcap = nc;
        }
        memmove(&h->par[p0 + 1 + ni], &h->par[p0 + 1], sizeof(par_t) * (size_t)(h->npar - (p0 + 1)));
        for (int i = 0; i < ni; i++) h->par[p0 + 1 + i] = h->par[p0];
        h->npar += ni;
    }
}
static bool his_asegurar(historia_t *h, int mas)
{
    if (h->n + mas + 1 <= h->cap) return true;
    int nc = (h->n + mas + 1) * 2;
    char *t = realoca(h->t, (size_t)nc);
    if (t) h->t = t;
    uint8_t *s = realoca(h->s, (size_t)nc);
    if (s) h->s = s;
    if (!t || !s) return false;
    h->cap = nc;
    return true;
}
/* Sustituye [a, b) por n caracteres con el estilo st. */
static bool his_reemplazar(historia_t *h, int a, int b, const char *t, int n, int st)
{
    if (a < 0) a = 0;
    if (b > h->n) b = h->n;
    if (a > b) a = b;
    if (!his_asegurar(h, n)) return false;
    if (h->npar > 0) {
        int nr = his_saltos(h, a, b), ni = 0;
        for (int i = 0; i < n; i++) if (t[i] == '\n') ni++;
        if (nr || ni) par_ajustar(h, his_par_de(h, a), nr, ni);
    }
    memmove(h->t + a + n, h->t + b, (size_t)(h->n - b + 1));
    memmove(h->s + a + n, h->s + b, (size_t)(h->n - b));
    memcpy(h->t + a, t, (size_t)n);
    memset(h->s + a, st, (size_t)n);
    h->n += n - (b - a);
    return true;
}
static void his_formato(historia_t *h, int a, int b, const fmt_t *f)
{
    if (a < 0) a = 0;
    if (b > h->n) b = h->n;
    for (int i = a; i < b; i++) {
        estilo_t e = est_aplicar(&D.est[h->s[i]], f);
        h->s[i] = (uint8_t)est_buscar(&e);
    }
}
static void his_liberar(historia_t *h) { libera(h->t); libera(h->s); libera(h->par); memset(h, 0, sizeof *h); }

/* ------------------------------------------------------------ cuadros y páginas */
static int pag_iniciar(pagina_t *p, const char *nombre)
{
    memset(p, 0, sizeof *p);
    p->maestra = -1;
    p->cap = 16;
    p->c = aloca_zerado(sizeof(cuadro_t) * (size_t)p->cap);
    copia_texto(p->nombre, nombre, sizeof p->nombre);
    return p->c != NULL;
}
static void pag_liberar(pagina_t *p) { libera(p->c); memset(p, 0, sizeof *p); }
static cuadro_t *pag_nuevo_cuadro(pagina_t *p)
{
    if (p->n >= MAXC) return NULL;
    if (p->n >= p->cap) {
        cuadro_t *nc = realoca(p->c, sizeof(cuadro_t) * (size_t)p->cap * 2);
        if (!nc) return NULL;
        p->c = nc; p->cap *= 2;
    }
    cuadro_t *c = &p->c[p->n++];
    memset(c, 0, sizeof *c);
    c->id = D.sig_id++;
    c->cols = 1; c->canal = 40; c->margen = 20;
    c->grosor = 0; c->relleno = 0; c->linea = 0xFF000000;
    c->rl = 1000; c->ra = 1000;
    c->nf = 3; c->nc = 3; c->tam = 11; c->cabecera = true;
    return c;
}

/* Cuadro por id en páginas y maestras; devuelve la página (índice; las maestras con -1 - índice) y el cuadro. */
static cuadro_t *cuadro_por_id(int id, int *donde)
{
    for (int k = 0; k < D.npag; k++) for (int i = 0; i < D.pag[k].n; i++) if (D.pag[k].c[i].id == id) { if (donde) *donde = k; return &D.pag[k].c[i]; }
    for (int k = 0; k < D.nmae; k++) for (int i = 0; i < D.mae[k].n; i++) if (D.mae[k].c[i].id == id) { if (donde) *donde = -1 - k; return &D.mae[k].c[i]; }
    return NULL;
}

static void cuadro_borrar_en(pagina_t *p, int i)
{
    cuadro_t *c = &p->c[i];
    for (int k = 0; k < D.npag; k++) for (int j = 0; j < D.pag[k].n; j++) if (D.pag[k].c[j].sig == c->id) D.pag[k].c[j].sig = c->sig;
    memmove(&p->c[i], &p->c[i + 1], sizeof(cuadro_t) * (size_t)(p->n - i - 1));
    p->n--;
}

/* Cuadros de una historia en el orden de la cadena. */
static int cadena_de(int his, cuadro_t **fr, int max)
{
    int n = 0;
    for (int dd = 0; dd < 2; dd++) {
        int np = dd ? D.nmae : D.npag;
        for (int k = 0; k < np; k++) {
            pagina_t *p = dd ? &D.mae[k] : &D.pag[k];
            for (int i = 0; i < p->n; i++) {
                cuadro_t *c = &p->c[i];
                if (c->tipo != Q_TEXTO || c->his != his) continue;
                bool tiene_prev = false;
                for (int kk = 0; kk < (dd ? D.nmae : D.npag) && !tiene_prev; kk++) {
                    pagina_t *q = dd ? &D.mae[kk] : &D.pag[kk];
                    for (int j = 0; j < q->n; j++) if (q->c[j].tipo == Q_TEXTO && q->c[j].his == his && q->c[j].sig == c->id) { tiene_prev = true; break; }
                }
                if (tiene_prev) continue;
                for (cuadro_t *f = c; f && n < max; f = f->sig ? cuadro_por_id(f->sig, NULL) : NULL) {
                    bool dup = false;
                    for (int q = 0; q < n; q++) if (fr[q] == f) dup = true;
                    if (dup) break;
                    fr[n++] = f;
                }
            }
        }
    }
    return n;
}

/* ------------------------------------------------------------ recursos (imágenes) */
static int formato_de(const uint8_t *d, int n)
{
    if (n > 3 && d[0] == 0xFF && d[1] == 0xD8) return RF_JPEG;
    if (n > 8 && d[0] == 0x89 && d[1] == 'P') return RF_PNG;
    if (n > 6 && d[0] == 'G' && d[1] == 'I' && d[2] == 'F') return RF_GIF;
    if (n > 2 && d[0] == 'B' && d[1] == 'M') return RF_BMP;
    return RF_OTRO;
}
/* Tamaño y número de componentes de un JPEG leyendo su cabecera SOF. Devuelve el tipo de SOF (0 = no hay) y 0 en *progresivo si es baseline. */
static int jpeg_info(const uint8_t *d, int n, int *w, int *h, int *nc)
{
    int i = 2;
    while (i + 9 < n) {
        if (d[i] != 0xFF) { i++; continue; }
        int m = d[i + 1];
        if (m == 0xFF) { i++; continue; }
        if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) { i += 2; continue; }
        int len = (d[i + 2] << 8) | d[i + 3];
        if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
            *h = (d[i + 5] << 8) | d[i + 6]; *w = (d[i + 7] << 8) | d[i + 8]; *nc = d[i + 9];
            return m;
        }
        i += 2 + len;
    }
    return 0;
}
static uint8_t *leer_archivo_bytes(const char *c, int *n)
{
    int fd = abrir(c, ABRIR_LER);
    if (fd < 0) return NULL;
    int cap = 65536, tam = 0, r;
    uint8_t *b = aloca((size_t)cap);
    while (b && (r = ler(fd, b + tam, (unsigned)(cap - tam - 1))) > 0) {
        tam += r;
        if (tam >= cap - 1) { uint8_t *nb = realoca(b, (size_t)cap * 2); if (!nb) { libera(b); b = NULL; break; } b = nb; cap *= 2; }
    }
    fechar(fd);
    if (b) b[tam] = 0;
    *n = tam;
    return b;
}
static bool escribir_bytes(const char *c, const void *d, int n)
{
    int fd = abrir(c, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd < 0) return false;
    int r = escrever_tudo(fd, d, (unsigned)n);
    fechar(fd);
    return r == n;
}
/* Añade una imagen desde sus bytes (los toma: se liberan con el documento). Devuelve el recurso o -1. */
static int res_agregar(uint8_t *datos, int n, const char *nombre, const char *ruta)
{
    if (D.nres >= MAXRES) { libera(datos); return -1; }
    imagem_t img;
    if (imagem_decodificar(datos, n, &img) != 0) { libera(datos); return -1; }
    recurso_t *r = &D.res[D.nres];
    memset(r, 0, sizeof *r);
    r->datos = datos; r->n = n; r->formato = formato_de(datos, n); r->ancho = img.larg; r->alto = img.alt;
    imagem_liberar(&img);
    copia_texto(r->nombre, nombre, sizeof r->nombre);
    copia_texto(r->ruta, ruta, sizeof r->ruta);
    r->incrustar = true;
    return D.nres++;
}
static int res_desde_archivo(const char *ruta)
{
    int n;
    uint8_t *d = leer_archivo_bytes(ruta, &n);
    if (!d) return -1;
    const char *b = acha_ultimo_char(ruta, '/');
    return res_agregar(d, n, b ? b + 1 : ruta, ruta);
}

/* base64 (RFC 4648) */
static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static void b64_escribir(buf_t *b, const uint8_t *d, int n)
{
    char t[77];
    int k = 0;
    for (int i = 0; i < n; i += 3) {
        int v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
        t[k++] = B64[v >> 18 & 63]; t[k++] = B64[v >> 12 & 63];
        t[k++] = i + 1 < n ? B64[v >> 6 & 63] : '='; t[k++] = i + 2 < n ? B64[v & 63] : '=';
        if (k >= 76) { buf_c(b, t, k); k = 0; }
    }
    if (k) buf_c(b, t, k);
}
static uint8_t *b64_leer(const char *s, int *n)
{
    int ls = (int)tam_texto(s);
    uint8_t *o = aloca((size_t)ls * 3 / 4 + 4);
    if (!o) return NULL;
    int acc = 0, bits = 0, k = 0;
    for (int i = 0; i < ls; i++) {
        const char *p = acha_char(B64, s[i]);
        if (!p || !s[i]) continue;
        acc = (acc << 6) | (int)(p - B64); bits += 6;
        if (bits >= 8) { bits -= 8; o[k++] = (uint8_t)(acc >> bits); acc &= (1 << bits) - 1; }
    }
    *n = k;
    return o;
}

/* ------------------------------------------------------------ estilos de párrafo y de carácter con nombre (D537) */
/* Límites del párrafo k de la historia: [ini, fin) sin el \n final. */
static void par_limites(const historia_t *h, int k, int *ini, int *fin)
{
    int p = 0, i = 0;
    while (p < k && i < h->n) { if (h->t[i] == '\n') p++; i++; }
    int j = i;
    while (j < h->n && h->t[j] != '\n') j++;
    *ini = i; *fin = j;
}
static int pest_buscar(const char *nombre)
{
    for (int i = 0; i < D.npest; i++) if (compara_texto(D.pest[i].nombre, nombre) == 0) return i;
    return -1;
}
static int cest_buscar(const char *nombre)
{
    for (int i = 0; i < D.ncest; i++) if (compara_texto(D.cest[i].nombre, nombre) == 0) return i;
    return -1;
}
/* Pone en el párrafo k el estilo idx: su formato de párrafo y el de carácter de todo el texto del párrafo. */
static void pest_aplicar(historia_t *h, int k, int idx)
{
    if (idx < 0 || idx >= D.npest) return;
    par_t *p = par_mod(h, k);
    if (!p) return;
    *p = D.pest[idx].p;
    p->estilo = idx + 1;
    estilo_t e = D.pest[idx].e;
    e.cest = 0;
    int st = est_buscar(&e), a, b;
    par_limites(h, k, &a, &b);
    for (int i = a; i < b; i++) h->s[i] = (uint8_t)st;
}
/* Define el estilo desde un párrafo (formato de párrafo y el carácter con el que empieza). Devuelve el índice o -1. */
static int pest_definir(const char *nombre, const par_t *p, const estilo_t *e)
{
    int i = pest_buscar(nombre);
    if (i < 0) {
        if (D.npest >= MAXPEST) return -1;
        i = D.npest++;
        memset(&D.pest[i], 0, sizeof D.pest[i]);
        copia_texto(D.pest[i].nombre, nombre, sizeof D.pest[i].nombre);
    }
    D.pest[i].p = *p; D.pest[i].p.estilo = 0; D.pest[i].p.alin1 = p->alin1 ? p->alin1 : 1;     /* un estilo siempre fija la alineación */
    D.pest[i].e = *e; D.pest[i].e.cest = 0;
    return i;
}
/* Cambia el estilo idx y vuelve a aplicarlo a todos los párrafos del documento que lo usan. Devuelve cuántos. */
static int pest_propagar(int idx)
{
    int n = 0;
    for (int i = 0; i < D.nhis; i++) {
        historia_t *h = &D.his[i];
        for (int k = 0; k < h->npar; k++) if (h->par[k].estilo == idx + 1) { pest_aplicar(h, k, idx); n++; }
    }
    lay_invalidar();
    return n;
}
static void pest_borrar(int idx)
{
    if (idx < 0 || idx >= D.npest) return;
    for (int i = 0; i < D.nhis; i++) for (int k = 0; k < D.his[i].npar; k++) {
        par_t *p = &D.his[i].par[k];
        if (p->estilo == idx + 1) p->estilo = 0; else if (p->estilo > idx + 1) p->estilo--;
    }
    memmove(&D.pest[idx], &D.pest[idx + 1], sizeof(pestilo_t) * (size_t)(D.npest - idx - 1));
    D.npest--;
}
static int cest_definir(const char *nombre, const estilo_t *e)
{
    int i = cest_buscar(nombre);
    if (i < 0) {
        if (D.ncest >= MAXCEST) return -1;
        i = D.ncest++;
        memset(&D.cest[i], 0, sizeof D.cest[i]);
        copia_texto(D.cest[i].nombre, nombre, sizeof D.cest[i].nombre);
    }
    D.cest[i].e = *e; D.cest[i].e.cest = 0;
    return i;
}
/* Aplica el estilo de carácter idx a [a, b) de la historia. */
static void cest_aplicar(historia_t *h, int a, int b, int idx)
{
    if (idx < 0 || idx >= D.ncest) return;
    if (a < 0) a = 0;
    if (b > h->n) b = h->n;
    estilo_t e = D.cest[idx].e;
    e.cest = idx + 1;
    int st = est_buscar(&e);
    for (int i = a; i < b; i++) h->s[i] = (uint8_t)st;
}
/* Cambia el estilo de carácter idx: todo el texto que lo usa cambia a la vez (las entradas de la tabla de estilos que lo llevan). */
static int cest_propagar(int idx)
{
    int n = 0;
    for (int i = 0; i < D.nest; i++) if (D.est[i].cest == idx + 1) {
        const estilo_t *e = &D.cest[idx].e;
        copia_texto(D.est[i].fam, e->fam, sizeof D.est[i].fam);
        D.est[i].est = e->est; D.est[i].sub = e->sub; D.est[i].tam = e->tam; D.est[i].color = e->color;
        D.est[i].famid = fam_resolver(D.est[i].fam);
        n++;
    }
    lay_invalidar();
    return n;
}
static void cest_borrar(int idx)
{
    if (idx < 0 || idx >= D.ncest) return;
    for (int i = 0; i < D.nest; i++) { if (D.est[i].cest == idx + 1) D.est[i].cest = 0; else if (D.est[i].cest > idx + 1) D.est[i].cest--; }
    memmove(&D.cest[idx], &D.cest[idx + 1], sizeof(cestilo_t) * (size_t)(D.ncest - idx - 1));
    D.ncest--;
}
/* Los estilos con que nace un documento (y todas las plantillas). */
static void estilos_base(void)
{
    static const struct { const char *n; const char *fam; int tam, est; uint32_t col; int alin, inter, antes, desp, si, sd, lista; } B[] = {
        { "Título",     "DejaVu Sans",  28, 1, 0x1f4e79, 0, 100, 0, 150, 0, 0, 0 },
        { "Subtítulo",  "DejaVu Sans",  18, 2, 0x4f81bd, 0, 100, 0, 100, 0, 0, 0 },
        { "Cuerpo",     "DejaVu Sans",  11, 0, 0x000000, 0, 115, 0, 80, 0, 0, 0 },
        { "Pie de foto", "DejaVu Sans",  9, 2, 0x595959, 1, 100, 30, 80, 0, 0, 0 },
        { "Cita",       "DejaVu Serif", 13, 2, 0x404040, 0, 115, 80, 80, 150, 150, 0 },
        { "Viñetas",    "DejaVu Sans",  11, 0, 0x000000, 0, 115, 0, 30, 0, 0, LI_DISCO },
    };
    for (unsigned i = 0; i < sizeof B / sizeof B[0]; i++) {
        if (pest_buscar(B[i].n) >= 0) continue;
        par_t p;
        memset(&p, 0, sizeof p);
        p.alin1 = (uint8_t)(B[i].alin + 1); p.inter = B[i].inter; p.antes = B[i].antes; p.desp = B[i].desp; p.sangi = B[i].si; p.sangd = B[i].sd; p.lista = (uint8_t)B[i].lista;
        estilo_t e = est_defecto();
        copia_texto(e.fam, B[i].fam, sizeof e.fam);
        e.tam = B[i].tam; e.est = (uint8_t)B[i].est; e.color = B[i].col;
        pest_definir(B[i].n, &p, &e);
    }
    if (D.ncest == 0) {
        estilo_t e = est_defecto();
        e.est = 1; cest_definir("Énfasis", &e);
        e = est_defecto(); e.est = 1; e.color = 0xaa0000; cest_definir("Importante", &e);
        e = est_defecto(); copia_texto(e.fam, "DejaVu Sans Mono", sizeof e.fam); e.tam = 10; cest_definir("Código", &e);
    }
}

/* ------------------------------------------------------------ documento nuevo y vaciado */
static void doc_vaciar(void)
{
    for (int i = 0; i < D.npag; i++) pag_liberar(&D.pag[i]);
    for (int i = 0; i < D.nmae; i++) pag_liberar(&D.mae[i]);
    for (int i = 0; i < D.nhis; i++) his_liberar(&D.his[i]);
    for (int i = 0; i < D.nres; i++) libera(D.res[i].datos);
    memset(&D, 0, sizeof D);
}
static void doc_param(int papel, bool horizontal)
{
    int l = PAPELES[papel].l, a = PAPELES[papel].a;
    if (horizontal && l < a) { int t = l; l = a; a = t; }
    if (!horizontal && l > a && papel < 5) { int t = l; l = a; a = t; }
    D.ancho = l; D.alto = a;
}
static bool doc_nuevo_con(int papel, bool horizontal, int margen)
{
    doc_vaciar();
    D.sig_id = 1;
    doc_param(papel, horizontal);
    D.mt = D.mb = D.mi = D.md = margen;
    estilo_t e = est_defecto();
    est_buscar(&e);
    estilos_base();
    if (!pag_iniciar(&D.pag[0], "1")) return false;
    D.npag = 1;
    return true;
}

/* Copia profunda de las páginas y las historias (el historial guarda copias del documento). */
typedef struct snap { doc_t d; int refs; } snap_t;
static void pag_clonar(pagina_t *dst, const pagina_t *src)
{
    *dst = *src;
    dst->c = aloca(sizeof(cuadro_t) * (size_t)(src->cap ? src->cap : 1));
    if (dst->c) memcpy(dst->c, src->c, sizeof(cuadro_t) * (size_t)src->n); else dst->n = dst->cap = 0;
}
static void par_copiar(historia_t *dst, const historia_t *src)      /* dst ya es copia de src: duplica la tabla de párrafos */
{
    dst->par = NULL; dst->parcap = 0;
    if (src->npar > 0) {
        dst->par = aloca(sizeof(par_t) * (size_t)src->npar);
        if (dst->par) { memcpy(dst->par, src->par, sizeof(par_t) * (size_t)src->npar); dst->parcap = src->npar; }
        else dst->npar = 0;
    } else dst->npar = 0;
}
static snap_t *snap_tomar(void)
{
    snap_t *s = aloca(sizeof *s);
    if (!s) return NULL;
    s->d = D; s->refs = 1;
    for (int i = 0; i < D.npag; i++) pag_clonar(&s->d.pag[i], &D.pag[i]);
    for (int i = 0; i < D.nmae; i++) pag_clonar(&s->d.mae[i], &D.mae[i]);
    for (int i = 0; i < D.nhis; i++) {
        s->d.his[i].t = aloca((size_t)D.his[i].cap + 1); s->d.his[i].s = aloca((size_t)D.his[i].cap + 1);
        if (s->d.his[i].t && s->d.his[i].s) { memcpy(s->d.his[i].t, D.his[i].t, (size_t)D.his[i].n + 1); memcpy(s->d.his[i].s, D.his[i].s, (size_t)D.his[i].n); }
        else s->d.his[i].n = 0;
        par_copiar(&s->d.his[i], &D.his[i]);
    }
    return s;
}
static snap_t *snap_ref(snap_t *s) { if (s) s->refs++; return s; }
static void snap_soltar(snap_t *s)
{
    if (!s || --s->refs > 0) return;
    for (int i = 0; i < s->d.npag; i++) libera(s->d.pag[i].c);
    for (int i = 0; i < s->d.nmae; i++) libera(s->d.mae[i].c);
    for (int i = 0; i < s->d.nhis; i++) { libera(s->d.his[i].t); libera(s->d.his[i].s); libera(s->d.his[i].par); }
    libera(s);
}
/* Restaura el documento desde una copia (se queda con copias propias para poder seguir usando s). */
static void snap_aplicar(const snap_t *s)
{
    for (int i = 0; i < D.npag; i++) libera(D.pag[i].c);
    for (int i = 0; i < D.nmae; i++) libera(D.mae[i].c);
    for (int i = 0; i < D.nhis; i++) { libera(D.his[i].t); libera(D.his[i].s); libera(D.his[i].par); }
    recurso_t res[MAXRES];                     /* los recursos nunca retroceden: se conservan los actuales */
    int nres = D.nres;
    memcpy(res, D.res, sizeof res);
    D = s->d;
    memcpy(D.res, res, sizeof res); D.nres = nres;
    for (int i = 0; i < D.npag; i++) pag_clonar(&D.pag[i], &s->d.pag[i]);
    for (int i = 0; i < D.nmae; i++) pag_clonar(&D.mae[i], &s->d.mae[i]);
    for (int i = 0; i < D.nhis; i++) {
        D.his[i].t = aloca((size_t)s->d.his[i].cap + 1); D.his[i].s = aloca((size_t)s->d.his[i].cap + 1);
        if (D.his[i].t && D.his[i].s) { memcpy(D.his[i].t, s->d.his[i].t, (size_t)s->d.his[i].n + 1); memcpy(D.his[i].s, s->d.his[i].s, (size_t)s->d.his[i].n); }
        else { D.his[i].n = 0; D.his[i].cap = 0; }
        par_copiar(&D.his[i], &s->d.his[i]);
    }
    est_resolver_todos();
}

/* ------------------------------------------------------------ formato .quati (JSON) */
static void json_cuadro(buf_t *b, const cuadro_t *c, bool ultimo)
{
    buf_f(b, "      { \"id\": %d, \"tipo\": \"%s\", \"x\": %d, \"y\": %d, \"l\": %d, \"a\": %d, \"rot\": %d, \"relleno\": ", c->id, TIPO_CLAVE[c->tipo], c->x, c->y, c->l, c->a, c->rot);
    jbuf_color(b, c->relleno);
    buf_s(b, ", \"linea\": "); jbuf_color(b, c->linea);
    buf_f(b, ", \"grosor\": %d, \"guiones\": %d, \"grupo\": %d, \"bloqueado\": %d", c->grosor, c->guiones, c->grupo, c->bloqueado);
    switch (c->tipo) {
    case Q_TEXTO: buf_f(b, ", \"historia\": %d, \"sig\": %d, \"cols\": %d, \"canal\": %d, \"margen\": %d", c->his, c->sig, c->cols, c->canal, c->margen); break;
    case Q_FORMA: buf_f(b, ", \"forma\": \"%s\"", FORMA_CLAVE[c->sub]); break;
    case Q_LINEA: buf_f(b, ", \"sube\": %d, \"flecha_ini\": %d, \"flecha_fin\": %d", c->sub, c->flecha_ini, c->flecha_fin); break;
    case Q_IMAGEN: buf_f(b, ", \"recurso\": %d, \"ajuste\": %d, \"rx\": %d, \"ry\": %d, \"rl\": %d, \"ra\": %d", c->res, c->sub, c->rx, c->ry, c->rl, c->ra); break;
    case Q_WORDART:
        buf_s(b, ", \"texto\": \""); jbuf_cadena(b, c->wtxt, true);
        buf_f(b, "\", \"estilo\": %d, \"fam\": %d, \"est\": %d", c->west, c->wfam, c->wsty); break;
    case Q_GAL: buf_s(b, ", \"galeria\": \""); jbuf_cadena(b, c->wtxt, true); buf_s(b, "\""); break;
    case Q_TABLA:
        buf_f(b, ", \"filas\": %d, \"columnas\": %d, \"cuerpo\": %d, \"cabecera\": %d, \"celdas\": \"", c->nf, c->nc, c->tam, c->cabecera);
        jbuf_cadena(b, c->celdas, true); buf_s(b, "\"");
        if (c->tabx[0]) { buf_s(b, ", \"formato_celdas\": \""); jbuf_cadena(b, c->tabx, true); buf_s(b, "\""); }
        break;
    }
    buf_s(b, ultimo ? " }\n" : " },\n");
}
static void json_pagina(buf_t *b, const pagina_t *p, bool es_maestra, bool ultima)
{
    buf_s(b, "    { \"nombre\": \""); jbuf_cadena(b, p->nombre, true);
    if (!es_maestra) buf_f(b, "\", \"maestra\": %d", p->maestra); else buf_s(b, "\"");
    buf_s(b, ", \"cuadros\": [\n");
    for (int i = 0; i < p->n; i++) json_cuadro(b, &p->c[i], i + 1 == p->n);
    buf_s(b, ultima ? "    ] }\n" : "    ] },\n");
}
static void json_par(buf_t *b, const par_t *p)
{
    buf_f(b, "{ \"al\": %d, \"inter\": %d, \"antes\": %d, \"desp\": %d, \"s1\": %d, \"si\": %d, \"sd\": %d, \"lista\": %d, \"nivel\": %d, \"estilo\": %d, \"tabs\": \"",
          p->alin1, p->inter, p->antes, p->desp, p->sang1, p->sangi, p->sangd, p->lista, p->nivel, p->estilo);
    for (int i = 0; i < p->ntab; i++) buf_f(b, "%s%d:%d:%d", i ? ";" : "", p->tab[i].pos, p->tab[i].tipo, p->tab[i].rell);
    buf_s(b, "\" }");
}
static void par_leer(const jm_t *j, int q, par_t *p)
{
    memset(p, 0, sizeof *p);
    p->alin1 = (uint8_t)limitar_i(jm_int(j, q, "al", 0), 0, 4);
    p->inter = jm_int(j, q, "inter", 0); if (p->inter) p->inter = limitar_i(p->inter, 50, 400);
    p->antes = limitar_i(jm_int(j, q, "antes", 0), 0, 2000); p->desp = limitar_i(jm_int(j, q, "desp", 0), 0, 2000);
    p->sang1 = limitar_i(jm_int(j, q, "s1", 0), -2000, 2000); p->sangi = limitar_i(jm_int(j, q, "si", 0), 0, 4000); p->sangd = limitar_i(jm_int(j, q, "sd", 0), 0, 4000);
    p->lista = (uint8_t)limitar_i(jm_int(j, q, "lista", 0), 0, LI_N - 1); p->nivel = (uint8_t)limitar_i(jm_int(j, q, "nivel", 0), 0, 3);
    p->estilo = jm_int(j, q, "estilo", 0);
    const char *t = jm_cad(j, q, "tabs", "");
    while (*t && p->ntab < MAXTAB) {
        int v[3] = { 0, 0, 0 }, k = 0;
        while (*t && *t != ';') {
            if (*t == ':') { if (k < 2) k++; }
            else if (*t >= '0' && *t <= '9') v[k] = v[k] * 10 + (*t - '0');
            t++;
        }
        if (*t == ';') t++;
        p->tab[p->ntab].pos = v[0]; p->tab[p->ntab].tipo = (uint8_t)limitar_i(v[1], 0, 3); p->tab[p->ntab].rell = (uint8_t)limitar_i(v[2], 0, 3);
        p->ntab++;
    }
    par_tabs_ordenar(p);
}
static void json_estilo(buf_t *b, const estilo_t *e)
{
    buf_s(b, "\"fam\": \""); jbuf_cadena(b, e->fam, true);
    buf_f(b, "\", \"est\": %d, \"sub\": %d, \"tam\": %d, \"color\": \"#%06x\"", e->est, e->sub, e->tam, e->color & 0xFFFFFF);
}
static void estilo_leer(const jm_t *j, int q, estilo_t *e)
{
    memset(e, 0, sizeof *e);
    copia_texto(e->fam, jm_cad(j, q, "fam", FAM_DEFECTO), sizeof e->fam);
    e->est = (uint8_t)jm_int(j, q, "est", 0); e->sub = (uint8_t)jm_int(j, q, "sub", 0); e->tam = limitar_i(jm_int(j, q, "tam", 12), 1, 500);
    e->color = jm_color(j, q, "color", 0xFF000000) & 0xFFFFFF;
    e->famid = fam_resolver(e->fam);
}
/* El documento entero. */
static void quati_serializar(buf_t *b)
{
    buf_s(b, "{\n  \"quati\": 2,\n  \"titulo\": \""); jbuf_cadena(b, D.titulo, true);
    buf_s(b, "\",\n  \"autor\": \""); jbuf_cadena(b, D.autor, true);
    buf_f(b, "\",\n  \"hoja\": { \"ancho\": %d, \"alto\": %d, \"mt\": %d, \"mb\": %d, \"mi\": %d, \"md\": %d, \"doble\": %d, \"sangrado\": %d, \"sig_id\": %d },\n",
          D.ancho, D.alto, D.mt, D.mb, D.mi, D.md, D.doble, D.sangrado, D.sig_id);
    buf_s(b, "  \"guias_v\": [");
    for (int i = 0; i < D.ngv; i++) buf_f(b, "%s%d", i ? ", " : "", D.gv[i]);
    buf_s(b, "],\n  \"guias_h\": [");
    for (int i = 0; i < D.ngh; i++) buf_f(b, "%s%d", i ? ", " : "", D.gh[i]);
    buf_s(b, "],\n  \"estilos\": [\n");
    for (int i = 0; i < D.nest; i++) {
        const estilo_t *e = &D.est[i];
        buf_s(b, "    { \"fam\": \""); jbuf_cadena(b, e->fam, true);
        buf_f(b, "\", \"est\": %d, \"sub\": %d, \"tam\": %d, \"color\": \"#%06x\", \"cest\": %d }%s\n", e->est, e->sub, e->tam, e->color & 0xFFFFFF, e->cest, i + 1 < D.nest ? "," : "");
    }
    buf_s(b, "  ],\n  \"estilos_parrafo\": [\n");
    for (int i = 0; i < D.npest; i++) {
        const pestilo_t *e = &D.pest[i];
        buf_s(b, "    { \"nombre\": \""); jbuf_cadena(b, e->nombre, true); buf_s(b, "\", \"par\": "); json_par(b, &e->p);
        buf_s(b, ", \"car\": { "); json_estilo(b, &e->e); buf_s(b, i + 1 < D.npest ? " } },\n" : " } }\n");
    }
    buf_s(b, "  ],\n  \"estilos_caracter\": [\n");
    for (int i = 0; i < D.ncest; i++) {
        const cestilo_t *e = &D.cest[i];
        buf_s(b, "    { \"nombre\": \""); jbuf_cadena(b, e->nombre, true); buf_s(b, "\", "); json_estilo(b, &e->e);
        buf_s(b, i + 1 < D.ncest ? " },\n" : " }\n");
    }
    buf_s(b, "  ],\n  \"historias\": [\n");
    for (int i = 0; i < D.nhis; i++) {
        const historia_t *h = &D.his[i];
        buf_f(b, "    { \"alin\": %d, \"inter\": %d, \"texto\": \"", h->alin, h->inter);
        jbuf_cadena_n(b, h->t, h->n, true);
        buf_s(b, "\", \"estilos\": \"");
        for (int k = 0; k < h->n;) {              /* estilo*cuenta, separados por comas */
            int j = k;
            while (j < h->n && h->s[j] == h->s[k]) j++;
            buf_f(b, "%s%d*%d", k ? "," : "", h->s[k], j - k);
            k = j;
        }
        buf_s(b, "\"");
        if (h->npar > 0) {
            buf_s(b, ", \"parrafos\": [\n");
            for (int k = 0; k < h->npar; k++) { buf_s(b, "      "); json_par(b, &h->par[k]); buf_s(b, k + 1 < h->npar ? ",\n" : "\n"); }
            buf_s(b, "    ]");
        }
        buf_s(b, i + 1 < D.nhis ? " },\n" : " }\n");
    }
    buf_s(b, "  ],\n  \"recursos\": [\n");
    for (int i = 0; i < D.nres; i++) {
        const recurso_t *r = &D.res[i];
        buf_s(b, "    { \"nombre\": \""); jbuf_cadena(b, r->nombre, true);
        buf_s(b, "\", \"ruta\": \""); jbuf_cadena(b, r->ruta, true);
        buf_f(b, "\", \"incrustada\": %d", r->incrustar);
        if (r->incrustar) { buf_s(b, ", \"datos\": \""); b64_escribir(b, r->datos, r->n); buf_s(b, "\""); }
        buf_s(b, i + 1 < D.nres ? " },\n" : " }\n");
    }
    buf_s(b, "  ],\n  \"maestras\": [\n");
    for (int i = 0; i < D.nmae; i++) json_pagina(b, &D.mae[i], true, i + 1 == D.nmae);
    buf_s(b, "  ],\n  \"paginas\": [\n");
    for (int i = 0; i < D.npag; i++) json_pagina(b, &D.pag[i], false, i + 1 == D.npag);
    buf_s(b, "  ]\n}\n");
}

static int clave_de(const char *const *tab, int n, const char *c, int defecto)
{
    for (int i = 0; i < n; i++) if (compara_texto(tab[i], c) == 0) return i;
    return defecto;
}
static void cuadro_leer(const jm_t *j, int h, cuadro_t *c)
{
    c->tipo = clave_de(TIPO_CLAVE, Q_N, jm_cad(j, h, "tipo", "forma"), Q_FORMA);
    c->id = jm_int(j, h, "id", c->id);
    c->x = jm_int(j, h, "x", 0); c->y = jm_int(j, h, "y", 0); c->l = limitar_i(jm_int(j, h, "l", 100), 0, 20000); c->a = limitar_i(jm_int(j, h, "a", 100), 0, 20000);
    c->rot = ((jm_int(j, h, "rot", 0) % 360) + 360) % 360;
    c->relleno = jm_color(j, h, "relleno", 0); c->linea = jm_color(j, h, "linea", 0xFF000000);
    c->grosor = jm_int(j, h, "grosor", 0); c->guiones = jm_int(j, h, "guiones", 0); c->grupo = jm_int(j, h, "grupo", 0);
    c->bloqueado = jm_int(j, h, "bloqueado", 0) != 0;
    switch (c->tipo) {
    case Q_TEXTO:
        c->his = limitar_i(jm_int(j, h, "historia", 0), 0, MAXHIS - 1); c->sig = jm_int(j, h, "sig", 0);
        c->cols = limitar_i(jm_int(j, h, "cols", 1), 1, COLS_MAX); c->canal = jm_int(j, h, "canal", 40); c->margen = jm_int(j, h, "margen", 20);
        break;
    case Q_FORMA: c->sub = clave_de(FORMA_CLAVE, F_N, jm_cad(j, h, "forma", "rect"), 0); break;
    case Q_LINEA: c->sub = jm_int(j, h, "sube", 0); c->flecha_ini = jm_int(j, h, "flecha_ini", 0) != 0; c->flecha_fin = jm_int(j, h, "flecha_fin", 0) != 0; break;
    case Q_IMAGEN:
        c->res = jm_int(j, h, "recurso", 0); c->sub = jm_int(j, h, "ajuste", AJ_RELLENAR);
        c->rx = jm_int(j, h, "rx", 0); c->ry = jm_int(j, h, "ry", 0); c->rl = jm_int(j, h, "rl", 1000); c->ra = jm_int(j, h, "ra", 1000);
        break;
    case Q_WORDART:
        copia_texto(c->wtxt, jm_cad(j, h, "texto", ""), sizeof c->wtxt);
        c->west = jm_int(j, h, "estilo", 0); c->wfam = jm_int(j, h, "fam", 0); c->wsty = jm_int(j, h, "est", 1);
        break;
    case Q_GAL: copia_texto(c->wtxt, jm_cad(j, h, "galeria", ""), sizeof c->wtxt); break;
    case Q_TABLA:
        c->nf = limitar_i(jm_int(j, h, "filas", 3), 1, 12); c->nc = limitar_i(jm_int(j, h, "columnas", 3), 1, 8);
        c->tam = jm_int(j, h, "cuerpo", 11); c->cabecera = jm_int(j, h, "cabecera", 1) != 0;
        copia_texto(c->celdas, jm_cad(j, h, "celdas", ""), sizeof c->celdas);
        copia_texto(c->tabx, jm_cad(j, h, "formato_celdas", ""), sizeof c->tabx);
        break;
    }
}
static bool pagina_leer(const jm_t *j, int h, pagina_t *p, bool es_maestra)
{
    if (!pag_iniciar(p, jm_cad(j, h, "nombre", "?"))) return false;
    if (!es_maestra) p->maestra = jm_int(j, h, "maestra", -1);
    int cu = jm_buscar(j, h, "cuadros");
    for (int q = jm_hijo(j, cu); q >= 0; q = jm_sig(j, q)) {
        cuadro_t *c = pag_nuevo_cuadro(p);
        if (!c) break;
        int idk = c->id;
        cuadro_leer(j, q, c);
        if (c->id <= 0) c->id = idk;
    }
    return true;
}

/* Carga un documento desde texto JSON. 0 = bien; en caso de error el documento anterior queda como estaba. */
static int quati_cargar(const char *texto)
{
    jm_t j;
    int rc = 0;
    if (!jm_leer(&j, texto) || jm_int(&j, j.raiz, "quati", 0) < 1 || jm_int(&j, j.raiz, "quati", 0) > 2 || jm_buscar(&j, j.raiz, "paginas") < 0) { jm_liberar(&j); return -1; }
    snap_t *respaldo = snap_tomar();
    if (!respaldo) { jm_liberar(&j); return -2; }
    recurso_t viejos[MAXRES];
    int nviejos = D.nres;
    memcpy(viejos, D.res, sizeof viejos);
    for (int i = 0; i < D.npag; i++) pag_liberar(&D.pag[i]);
    for (int i = 0; i < D.nmae; i++) pag_liberar(&D.mae[i]);
    for (int i = 0; i < D.nhis; i++) his_liberar(&D.his[i]);
    memset(&D, 0, sizeof D);
    int r = j.raiz;
    copia_texto(D.titulo, jm_cad(&j, r, "titulo", ""), sizeof D.titulo);
    copia_texto(D.autor, jm_cad(&j, r, "autor", ""), sizeof D.autor);
    int hh = jm_buscar(&j, r, "hoja");
    D.ancho = limitar_i(jm_int(&j, hh, "ancho", 2100), 200, 12000); D.alto = limitar_i(jm_int(&j, hh, "alto", 2970), 200, 12000);
    D.mt = jm_int(&j, hh, "mt", 150); D.mb = jm_int(&j, hh, "mb", 150); D.mi = jm_int(&j, hh, "mi", 150); D.md = jm_int(&j, hh, "md", 150);
    D.doble = jm_int(&j, hh, "doble", 0) != 0; D.sangrado = jm_int(&j, hh, "sangrado", 0);
    int sig_guardado = jm_int(&j, hh, "sig_id", 1);
    D.sig_id = 1;
    for (int q = jm_hijo(&j, jm_buscar(&j, r, "guias_v")); q >= 0 && D.ngv < MAXGUIA; q = jm_sig(&j, q)) D.gv[D.ngv++] = jm_valor(&j, q);
    for (int q = jm_hijo(&j, jm_buscar(&j, r, "guias_h")); q >= 0 && D.ngh < MAXGUIA; q = jm_sig(&j, q)) D.gh[D.ngh++] = jm_valor(&j, q);
    for (int q = jm_hijo(&j, jm_buscar(&j, r, "estilos")); q >= 0 && D.nest < MAXEST; q = jm_sig(&j, q)) {
        estilo_t e;
        estilo_leer(&j, q, &e);
        e.cest = limitar_i(jm_int(&j, q, "cest", 0), 0, MAXCEST);
        D.est[D.nest++] = e;                       /* sin buscar duplicados: los índices del archivo mandan */
    }
    if (D.nest == 0) { estilo_t e = est_defecto(); est_buscar(&e); }
    for (int q = jm_hijo(&j, jm_buscar(&j, r, "estilos_parrafo")); q >= 0 && D.npest < MAXPEST; q = jm_sig(&j, q)) {
        pestilo_t *e = &D.pest[D.npest++];
        memset(e, 0, sizeof *e);
        copia_texto(e->nombre, jm_cad(&j, q, "nombre", "?"), sizeof e->nombre);
        par_leer(&j, jm_buscar(&j, q, "par"), &e->p);
        estilo_leer(&j, jm_buscar(&j, q, "car"), &e->e);
    }
    for (int q = jm_hijo(&j, jm_buscar(&j, r, "estilos_caracter")); q >= 0 && D.ncest < MAXCEST; q = jm_sig(&j, q)) {
        cestilo_t *e = &D.cest[D.ncest++];
        memset(e, 0, sizeof *e);
        copia_texto(e->nombre, jm_cad(&j, q, "nombre", "?"), sizeof e->nombre);
        estilo_leer(&j, q, &e->e);
    }
    for (int q = jm_hijo(&j, jm_buscar(&j, r, "historias")); q >= 0 && D.nhis < MAXHIS; q = jm_sig(&j, q)) {
        const char *t = jm_cad(&j, q, "texto", "");
        int ih = his_nueva("");
        if (ih < 0) break;
        historia_t *h = &D.his[ih];
        int n = (int)tam_texto(t);
        if (!his_asegurar(h, n)) break;
        memcpy(h->t, t, (size_t)n + 1); h->n = n;
        h->alin = jm_int(&j, q, "alin", 0); h->inter = limitar_i(jm_int(&j, q, "inter", 100), 50, 400);
        const char *es = jm_cad(&j, q, "estilos", "");
        int k = 0;
        while (*es && k < n) {
            int st = 0, cnt = 0;
            while (*es >= '0' && *es <= '9') st = st * 10 + (*es++ - '0');
            if (*es == '*') es++;
            while (*es >= '0' && *es <= '9') cnt = cnt * 10 + (*es++ - '0');
            if (*es == ',') es++;
            if (st >= D.nest) st = 0;
            while (cnt-- > 0 && k < n) h->s[k++] = (uint8_t)st;
        }
        while (k < n) h->s[k++] = 0;
        int pr = jm_buscar(&j, q, "parrafos"), kp = 0;
        for (int w = jm_hijo(&j, pr); w >= 0 && kp < 4000; w = jm_sig(&j, w), kp++) {
            par_t *pp = par_mod(h, kp);
            if (!pp) break;
            par_leer(&j, w, pp);
            if (pp->estilo > D.npest) pp->estilo = 0;
        }
    }
    for (int q = jm_hijo(&j, jm_buscar(&j, r, "recursos")); q >= 0 && D.nres < MAXRES; q = jm_sig(&j, q)) {
        const char *b64 = jm_cad(&j, q, "datos", NULL), *ruta = jm_cad(&j, q, "ruta", "");
        uint8_t *d = NULL;
        int n = 0;
        if (b64) d = b64_leer(b64, &n);
        else if (ruta[0]) d = leer_archivo_bytes(ruta, &n);
        int idx = d ? res_agregar(d, n, jm_cad(&j, q, "nombre", "imagen"), ruta) : -1;
        if (idx < 0) {                              /* imagen perdida: queda un hueco para que los índices no se muevan */
            recurso_t *rr = &D.res[D.nres++];
            memset(rr, 0, sizeof *rr);
            copia_texto(rr->nombre, jm_cad(&j, q, "nombre", "?"), sizeof rr->nombre);
            copia_texto(rr->ruta, ruta, sizeof rr->ruta);
        } else D.res[idx].incrustar = jm_int(&j, q, "incrustada", 1) != 0;
    }
    for (int q = jm_hijo(&j, jm_buscar(&j, r, "maestras")); q >= 0 && D.nmae < MAXMAE; q = jm_sig(&j, q)) {
        if (!pagina_leer(&j, q, &D.mae[D.nmae], true)) { rc = -2; break; }
        D.nmae++;
    }
    for (int q = jm_hijo(&j, jm_buscar(&j, r, "paginas")); rc == 0 && q >= 0 && D.npag < MAXP; q = jm_sig(&j, q)) {
        if (!pagina_leer(&j, q, &D.pag[D.npag], false)) { rc = -2; break; }
        D.npag++;
    }
    if (D.npest == 0 && D.ncest == 0 && jm_int(&j, r, "quati", 1) < 2) estilos_base();      /* un .quati anterior a los estilos con nombre: se ofrecen los básicos */
    if (rc == 0 && D.npag == 0) { if (pag_iniciar(&D.pag[0], "1")) D.npag = 1; else rc = -2; }
    int maxid = 0;                                   /* los identificadores nuevos nunca repiten uno del archivo */
    for (int k = 0; k < D.npag; k++) for (int i = 0; i < D.pag[k].n; i++) if (D.pag[k].c[i].id > maxid) maxid = D.pag[k].c[i].id;
    for (int k = 0; k < D.nmae; k++) for (int i = 0; i < D.mae[k].n; i++) if (D.mae[k].c[i].id > maxid) maxid = D.mae[k].c[i].id;
    D.sig_id = sig_guardado > maxid ? sig_guardado : maxid + 1;
    jm_liberar(&j);
    if (rc != 0) {                                  /* algo falló: se vuelve al documento anterior */
        for (int i = 0; i < D.npag; i++) pag_liberar(&D.pag[i]);
        for (int i = 0; i < D.nmae; i++) pag_liberar(&D.mae[i]);
        for (int i = 0; i < D.nhis; i++) his_liberar(&D.his[i]);
        for (int i = 0; i < D.nres; i++) libera(D.res[i].datos);
        memcpy(D.res, viejos, sizeof viejos); D.nres = nviejos;
        snap_aplicar(respaldo);
    } else for (int i = 0; i < nviejos; i++) libera(viejos[i].datos);
    snap_soltar(respaldo);
    return rc;
}

/* ------------------------------------------------------------ combinar correspondencia */
typedef struct { char *buf; char **cel; int nf, nc; } datos_t;     /* fila 0 = nombres de campo */
static void datos_liberar(datos_t *d) { libera(d->buf); libera(d->cel); memset(d, 0, sizeof *d); }
/* CSV con coma, punto y coma o tabulador (se detecta en la primera línea), comillas dobles y UTF-8 o Latin-1. */
static bool csv_leer(const char *texto, datos_t *d)
{
    memset(d, 0, sizeof *d);
    int n = (int)tam_texto(texto);
    d->buf = aloca((size_t)n + 2);
    if (!d->buf) return false;
    if ((unsigned char)texto[0] == 0xEF && (unsigned char)texto[1] == 0xBB) { texto += 3; n -= 3; }
    int sep = ',', cc = 0, cp = 0, ct = 0;
    for (int i = 0; i < n && texto[i] != '\n'; i++) { if (texto[i] == ',') cc++; else if (texto[i] == ';') cp++; else if (texto[i] == '\t') ct++; }
    if (cp > cc && cp >= ct) sep = ';'; else if (ct > cc) sep = '\t';
    int cap = 256;
    d->cel = aloca(sizeof(char *) * (size_t)cap);
    if (!d->cel) return false;
    int k = 0, nc_fila = 0, nceldas = 0;
    bool utf8 = false;
    for (int i = 0; i < n; i++) if ((unsigned char)texto[i] >= 0xC2 && (unsigned char)texto[i] < 0xE0 && (texto[i + 1] & 0xC0) == 0x80) utf8 = true;
    int i = 0;
    while (i < n) {
        char *ini = d->buf + k;
        bool com = false;
        for (; i < n; i++) {
            unsigned char c = (unsigned char)texto[i];
            if (utf8 && c >= 0xC2 && c < 0xE0 && (texto[i + 1] & 0xC0) == 0x80) {       /* UTF-8 de dos bytes -> Latin-1 (lo que no cabe, «?») */
                int cp = ((c & 0x1F) << 6) | (texto[i + 1] & 0x3F);
                d->buf[k++] = cp <= 0xFF ? (char)cp : '?';
                i++;
                continue;
            }
            if (com) {
                if (c == '"') { if (texto[i + 1] == '"') { d->buf[k++] = '"'; i++; } else com = false; }
                else d->buf[k++] = (char)c;
                continue;
            }
            if (c == '"' && k == (int)(ini - d->buf)) { com = true; continue; }
            if (c == (unsigned char)sep || c == '\n' || c == '\r') break;
            d->buf[k++] = (char)c;
        }
        d->buf[k++] = 0;
        if (nceldas >= cap) { cap *= 2; char **nn = realoca(d->cel, sizeof(char *) * (size_t)cap); if (!nn) return false; d->cel = nn; }
        d->cel[nceldas++] = ini;
        nc_fila++;
        if (i >= n || texto[i] == '\n' || texto[i] == '\r') {
            if (i < n && texto[i] == '\r' && texto[i + 1] == '\n') i++;
            i++;
            if (d->nf == 0) d->nc = nc_fila;
            else if (nc_fila < d->nc) { while (nc_fila < d->nc) { if (nceldas >= cap) { cap *= 2; char **nn = realoca(d->cel, sizeof(char *) * (size_t)cap); if (!nn) return false; d->cel = nn; } d->cel[nceldas++] = d->buf + k - 1; nc_fila++; } }
            else if (nc_fila > d->nc) nceldas -= nc_fila - d->nc;
            d->nf++;
            nc_fila = 0;
        } else i++;
    }
    if (nc_fila > 0) d->nf++;
    /* una línea vacía al final no cuenta */
    while (d->nf > 1 && d->nc == 1 && d->cel[(d->nf - 1) * d->nc][0] == 0) d->nf--;
    return d->nf >= 1 && d->nc >= 1;
}
/* Valor del campo de la fila fila (1 = primer registro); NULL si no existe el campo. */
static const char *datos_campo(const datos_t *d, int fila, const char *campo, int len)
{
    for (int c = 0; c < d->nc; c++) {
        const char *h = d->cel[c];
        while (*h == ' ') h++;
        int lh = (int)tam_texto(h);
        while (lh > 0 && h[lh - 1] == ' ') lh--;
        if (lh != len) continue;
        bool ig = true;
        for (int i = 0; i < len; i++) if ((h[i] | 32) != (campo[i] | 32)) ig = false;
        if (ig) return d->cel[fila * d->nc + c];
    }
    return NULL;
}

/* Sustituye {{campo}} en un texto plano con valores; ordinal = cuántas ocurrencias de ese campo se vieron ya (sirve al modo «hoja»). */
typedef struct { const datos_t *d; int fila0; bool hoja; int ocurr[64]; char nombres[64][24]; int nnom; int total_hoja; } comb_t;
static const char *comb_valor(comb_t *c, const char *campo, int len)
{
    int ord = 0;
    if (c->hoja) {
        int k = -1;
        for (int i = 0; i < c->nnom; i++) if ((int)tam_texto(c->nombres[i]) == len && comeca_com(c->nombres[i], "") && memcmp(c->nombres[i], campo, (size_t)len) == 0) k = i;
        if (k < 0 && c->nnom < 64 && len < 24) { memcpy(c->nombres[c->nnom], campo, (size_t)len); c->nombres[c->nnom][len] = 0; k = c->nnom++; }
        if (k >= 0) ord = c->ocurr[k]++;
    }
    int fila = c->fila0 + ord;
    if (fila >= c->d->nf) return "";                  /* ranuras de la hoja sin registro: en blanco */
    const char *v = datos_campo(c->d, fila, campo, len);
    return v;                                          /* NULL: el campo no existe, se deja el {{...}} */
}
static bool es_campo(const char *t, int n, int i, int *fin)    /* ¿hay «{{» en i? fin = índice tras «}}» */
{
    if (t[i] != '{' || i + 1 >= n || t[i + 1] != '{') return false;
    for (int k = i + 2; k + 1 < n && k < i + 40; k++) if (t[k] == '}' && t[k + 1] == '}') { *fin = k + 2; return true; }
    return false;
}
static void comb_historia(comb_t *c, historia_t *h)
{
    for (int i = 0; i < h->n; i++) {
        int fin;
        if (!es_campo(h->t, h->n, i, &fin)) continue;
        const char *v = comb_valor(c, h->t + i + 2, fin - i - 4);
        if (!v) { i = fin - 1; continue; }
        int st = h->s[i], lv = (int)tam_texto(v);
        his_reemplazar(h, i, fin, v, lv, st);
        i += lv - 1;
    }
}
static void comb_cadena(comb_t *c, char *t, int max)
{
    char tmp[TXT_TABLA * 2];
    int k = 0, n = (int)tam_texto(t);
    for (int i = 0; i < n && k < (int)sizeof tmp - 2; i++) {
        int fin;
        if (es_campo(t, n, i, &fin)) {
            const char *v = comb_valor(c, t + i + 2, fin - i - 4);
            if (v) { for (; *v && k < (int)sizeof tmp - 2; v++) tmp[k++] = *v; i = fin - 1; continue; }
        }
        tmp[k++] = t[i];
    }
    tmp[k] = 0;
    copia_texto(t, tmp, max);
}
/* Aplica un registro (o, en modo hoja, un grupo de registros) a todo el documento: historias, tablas y WordArt. */
static void doc_combinar(comb_t *c)
{
    for (int i = 0; i < D.nhis; i++) comb_historia(c, &D.his[i]);
    for (int k = 0; k < D.npag; k++) for (int i = 0; i < D.pag[k].n; i++) {
        cuadro_t *q = &D.pag[k].c[i];
        if (q->tipo == Q_WORDART) comb_cadena(c, q->wtxt, sizeof q->wtxt);
        else if (q->tipo == Q_TABLA) comb_cadena(c, q->celdas, sizeof q->celdas);
    }
}
/* Cuántas ocurrencias de campos hay en la primera historia con campos (las ranuras de una hoja de etiquetas). */
static int doc_ranuras(void)
{
    int cnt = 0;
    char primero[24] = "";
    for (int i = 0; i < D.nhis; i++) {
        const historia_t *h = &D.his[i];
        for (int k = 0; k < h->n; k++) {
            int fin;
            if (!es_campo(h->t, h->n, k, &fin)) continue;
            int len = fin - k - 4;
            if (len <= 0 || len >= 24) { k = fin - 1; continue; }
            if (!primero[0]) { memcpy(primero, h->t + k + 2, (size_t)len); primero[len] = 0; }
            if ((int)tam_texto(primero) == len && memcmp(primero, h->t + k + 2, (size_t)len) == 0) cnt++;
            k = fin - 1;
        }
    }
    return cnt;
}

#endif
