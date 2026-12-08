// SPDX-License-Identifier: GPL-3.0-or-later
/* quati_galeria.h - formas, iconos e imágenes prediseñadas de la galería común de la libsagui dentro de Quati (D538).
 *
 * Un cuadro de tipo Q_GAL guarda el identificador «biblioteca:elemento» (en wtxt) y su rectángulo; el dibujo se rehace a
 * cualquier tamaño. En el PDF van como trazados vectoriales con sus curvas (nunca rasterizados); en pantalla y en el PNG se
 * dibujan con el rasterizador suavizado de la galería a una resolución de 200 ppp y se pasan por el sumidero rgba. */
#ifndef QUATI_GALERIA_H
#define QUATI_GALERIA_H
#include "galeria.h"

static bool gq_listo;
static void gq_asegurar(void)
{
    if (gq_listo) return;
    gal_cargar(GAL_CARPETA);
    gq_listo = true;
}

#define GQ_N 12
typedef struct { bool vivo; char id[64]; int l, a, gr; uint32_t rel, lin; imagem_t img; uint8_t *alfa; unsigned uso; } gq_cache_t;
static gq_cache_t GQ[GQ_N];
static unsigned gq_reloj;

/* La trama RGBA del elemento a pl x pa píxeles (con su caché). */
static const gq_cache_t *gq_obtener(const cuadro_t *c, const gal_item_t *it, int pl, int pa, int gr)
{
    gq_cache_t *libre = &GQ[0];
    for (int i = 0; i < GQ_N; i++) {
        gq_cache_t *g = &GQ[i];
        if (g->vivo && g->l == pl && g->a == pa && g->gr == gr && g->rel == c->relleno && g->lin == c->linea && compara_texto(g->id, c->wtxt) == 0) { g->uso = ++gq_reloj; return g; }
        if (!g->vivo) libre = g;
        else if (libre->vivo && g->uso < libre->uso) libre = g;
    }
    if (libre->vivo) { imagem_liberar(&libre->img); libera(libre->alfa); libre->vivo = false; }
    uint32_t *t = aloca_zerado(sizeof(uint32_t) * (size_t)pl * (size_t)pa);
    if (!t) return NULL;
    gal_pintar(it, t, pl, pl, pa, 0, 0, pl, pa, c->relleno, c->linea, gr, true);
    if (!imagem_criar(&libre->img, pl, pa, 0xFFFFFF)) { libera(t); return NULL; }
    libre->alfa = aloca((size_t)pl * (size_t)pa);
    if (!libre->alfa) { imagem_liberar(&libre->img); libera(t); return NULL; }
    for (int i = 0; i < pl * pa; i++) { libre->img.px[i] = t[i] & 0xFFFFFF; libre->alfa[i] = (uint8_t)(t[i] >> 24); }
    libera(t);
    libre->vivo = true; libre->l = pl; libre->a = pa; libre->gr = gr; libre->rel = c->relleno; libre->lin = c->linea;
    copia_texto(libre->id, c->wtxt, sizeof libre->id);
    libre->uso = ++gq_reloj;
    return libre;
}

/* El pincel vectorial del PDF: las curvas pasan tal cual a pdfw_ruta_curva. */
typedef struct { pdfw_t *w; } gq_pdf_t;
static void gqp_m(void *c, int x, int y) { pdfw_ruta_mover(((gq_pdf_t *)c)->w, x, y); }
static void gqp_l(void *c, int x, int y) { pdfw_ruta_linea(((gq_pdf_t *)c)->w, x, y); }
static void gqp_c(void *c, int a, int b, int d, int e, int x, int y) { pdfw_ruta_curva(((gq_pdf_t *)c)->w, a, b, d, e, x, y); }
static void gqp_z(void *c) { pdfw_ruta_cerrar(((gq_pdf_t *)c)->w); }
static void gqp_p(void *c, uint32_t rel, uint32_t lin, int g, bool eo)
{
    (void)eo;
    pdfw_ruta_pintar(((gq_pdf_t *)c)->w, rel, lin, g, 0);
}
static void gq_a_pdf(pdfw_t *w, const gal_item_t *it, int x, int y, int l, int a, uint32_t rel, uint32_t lin, int gr)
{
    gq_pdf_t p = { w };
    gal_pincel_t pc = { gqp_m, gqp_l, gqp_c, gqp_z, gqp_p };
    gal_ruta(it, x, y, l, a, rel, lin, gr, 0, &pc, &p);
}

#endif
