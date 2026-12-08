// SPDX-License-Identifier: GPL-3.0-or-later
/* arara_mosaico.h - un diagrama grande en varias hojas (D539): se reparte la página en un mosaico de hojas A4, A3 o Carta a escala real
 * (1 unidad del lienzo = 0,75 pt), con un solape entre hojas vecinas, marcas de corte en las esquinas, las líneas donde empieza el solape
 * y un rótulo «Hoja fila,columna» con las hojas que se unen a cada lado. Cada hoja lleva la trama de su trozo (como el PDF normal). */
#ifndef ARARA_MOSAICO_H
#define ARARA_MOSAICO_H

enum { PAPEL_A4, PAPEL_A3, PAPEL_CARTA, PAPEL_N };
static const char *const PAPEL_CLAVES[PAPEL_N] = { "a4", "a3", "carta" };
static const char *const PAPEL_NOMBRES[PAPEL_N] = { "A4", "A3", "Carta" };

#define MOS_MARGEN 567       /* 10 mm en twips */
#define MOS_SOLAPE 38        /* unidades del lienzo (unos 10 mm) que se repiten entre hojas vecinas */
#define TWIPS_UNIDAD 15      /* una unidad del lienzo son 15 twips (0,75 pt) */

typedef struct {
    int cols, filas;         /* hojas en horizontal y en vertical */
    int hl, ha;              /* tamaño de la hoja en twips (ya girada) */
    int tl, ta;              /* lo que cabe de lienzo en cada hoja (unidades) */
    int x0, y0;              /* esquina del contenido (con margen) */
    int paso_x, paso_y;      /* avance de una hoja a la siguiente (tl o ta menos el solape) */
} mosaico_t;

static void papel_twips(int papel, int *l, int *a)
{
    if (papel == PAPEL_A3) { *l = 16838; *a = 23811; }
    else if (papel == PAPEL_CARTA) { *l = 12240; *a = 15840; }
    else { *l = 11906; *a = 16838; }
}

static int cuantas_hojas(int largo, int cabe, int paso)
{
    if (largo <= cabe) return 1;
    return 1 + (largo - cabe + paso - 1) / paso;
}

/* Calcula el mosaico de una página. false si la página está vacía. */
/* apaisada: 1 = hojas apaisadas, 0 = verticales, -1 = según la forma de la página. Todo el PDF usa la misma orientación (el tamaño de hoja es único). */
static bool mosaico_planear(const pag_t *p, int papel, int apaisada, mosaico_t *m)
{
    int x0, y0, x1, y1;
    if (!pag_limites(p, &x0, &y0, &x1, &y1)) return false;
    x0 -= 16; y0 -= 16; x1 += 16; y1 += 16;
    int w = x1 - x0, h = y1 - y0, pl, pa;
    papel_twips(papel, &pl, &pa);
    if (apaisada < 0) apaisada = w > h;
    m->hl = apaisada ? pa : pl; m->ha = apaisada ? pl : pa;
    m->tl = (m->hl - 2 * MOS_MARGEN) / TWIPS_UNIDAD; m->ta = (m->ha - 2 * MOS_MARGEN) / TWIPS_UNIDAD;
    m->paso_x = m->tl - MOS_SOLAPE; m->paso_y = m->ta - MOS_SOLAPE;
    m->cols = cuantas_hojas(w, m->tl, m->paso_x); m->filas = cuantas_hojas(h, m->ta, m->paso_y);
    m->x0 = x0; m->y0 = y0;
    return true;
}

static void mos_texto(pdfw_t *w, int x, int y, int tam, const char *t, bool centro)
{
    int n = (int)tam_texto(t);
    int ancho = pdfw_largura_texto(PDFW_SANS, 0, tam, t, n);
    pdfw_texto(w, centro ? x - ancho / 2 : x, y, PDFW_SANS, 0, tam, 0x606060, t, n, 0);
}

/* Añade al PDF las hojas de una página. Devuelve cuántas añadió, o -1. */
static int mosaico_paginas(pdfw_t *w, const pag_t *p, int papel, int apaisada)
{
    mosaico_t m;
    if (!mosaico_planear(p, papel, apaisada, &m)) return 0;
    int hojas = 0;
    for (int f = 0; f < m.filas; f++)
        for (int c = 0; c < m.cols; c++) {
            if (!pdfw_pagina(w)) return -1;
            int ox = m.x0 + c * m.paso_x, oy = m.y0 + f * m.paso_y;
            imagem_t img;
            if (!imagem_criar(&img, m.tl * 2, m.ta * 2, 0xFFFFFF)) return -1;
            rd_t r = { img.px, img.larg, 0, 0, img.larg, img.alt, -ox * 2, -oy * 2, 2000, 2 };
            sink_t s = rd_sink(&r);
            dib_pagina(&s, p);
            bool ok = pdfw_imagem_rgb(w, MOS_MARGEN, MOS_MARGEN, m.tl * TWIPS_UNIDAD, m.ta * TWIPS_UNIDAD, img.px, img.larg, img.alt);
            imagem_liberar(&img);
            if (!ok) return -1;
            int x0 = MOS_MARGEN, y0 = MOS_MARGEN, x1 = MOS_MARGEN + m.tl * TWIPS_UNIDAD, y1 = MOS_MARGEN + m.ta * TWIPS_UNIDAD;
            /* marcas de corte en las cuatro esquinas del área de trazado */
            int mk = 220, gx[2] = { x0, x1 }, gy[2] = { y0, y1 };
            for (int i = 0; i < 2; i++)
                for (int j = 0; j < 2; j++) {
                    pdfw_linha(w, gx[i] - mk, gy[j], gx[i] + mk, gy[j], 8, 0x000000);
                    pdfw_linha(w, gx[i], gy[j] - mk, gx[i], gy[j] + mk, 8, 0x000000);
                }
            /* donde empieza el solape con cada vecina: línea fina de puntos (se pegan las hojas haciendo coincidir estas líneas) */
            int sol = MOS_SOLAPE * TWIPS_UNIDAD;
            if (c > 0) pdfw_linha(w, x0 + sol, y0, x0 + sol, y1, 4, 0x909090);
            if (c + 1 < m.cols) pdfw_linha(w, x1 - sol, y0, x1 - sol, y1, 4, 0x909090);
            if (f > 0) pdfw_linha(w, x0, y0 + sol, x1, y0 + sol, 4, 0x909090);
            if (f + 1 < m.filas) pdfw_linha(w, x0, y1 - sol, x1, y1 - sol, 4, 0x909090);
            /* rótulos: la hoja y las que se unen a cada lado */
            char t[96];
            formatar_texto(t, sizeof t, "%s %d,%d (%d/%d)", _("Hoja"), f + 1, c + 1, f * m.cols + c + 1, m.cols * m.filas);
            mos_texto(w, (x0 + x1) / 2, y0 - 260, 160, t, true);
            if (c > 0) { formatar_texto(t, sizeof t, "< %d,%d", f + 1, c); mos_texto(w, x0 + 60, (y0 + y1) / 2, 140, t, false); }
            if (c + 1 < m.cols) { formatar_texto(t, sizeof t, "%d,%d >", f + 1, c + 2); mos_texto(w, x1 - 60 - pdfw_largura_texto(PDFW_SANS, 0, 140, t, (int)tam_texto(t)), (y0 + y1) / 2, 140, t, false); }
            if (f > 0) { formatar_texto(t, sizeof t, "^ %d,%d", f, c + 1); mos_texto(w, (x0 + x1) / 2, y0 + 200, 140, t, true); }
            if (f + 1 < m.filas) { formatar_texto(t, sizeof t, "v %d,%d", f + 2, c + 1); mos_texto(w, (x0 + x1) / 2, y1 - 100, 140, t, true); }
            hojas++;
        }
    return hojas;
}

/* Todas las páginas del documento en hojas sueltas. Devuelve el PDF en un búfer nuevo (n bytes) y el número de hojas; false si falla. */
static bool mosaico_pdf(int papel, uint8_t **dados, int *n, int *hojas)
{
    pdfw_t *w = pdfw_criar(papel == PAPEL_CARTA ? PDFW_CARTA : PDFW_A4);
    if (!w) return false;
    pdfw_titulo(w, "Arara");
    int apaisada = 0, total = 0;
    for (int k = 0; k < npag; k++) {                                          /* la forma de la primera página con contenido decide la orientación */
        mosaico_t m0;
        if (mosaico_planear(&pag[k], papel, -1, &m0)) { apaisada = m0.hl > m0.ha; break; }
    }
    {
        int pl, pa;
        papel_twips(papel, &pl, &pa);
        pdfw_tamanho(w, apaisada ? pa : pl, apaisada ? pl : pa);
    }
    for (int k = 0; k < npag; k++) {
        int h = mosaico_paginas(w, &pag[k], papel, apaisada);
        if (h < 0) { pdfw_liberar(w); return false; }
        total += h;
    }
    if (total == 0) {                                                          /* un documento vacío: una hoja en blanco para que el PDF sea válido */
        pdfw_pagina(w);
        total = 1;
    }
    bool ok = pdfw_finalizar(w, dados, n);
    *hojas = pdfw_paginas(w);
    pdfw_liberar(w);
    return ok;
}

#endif
