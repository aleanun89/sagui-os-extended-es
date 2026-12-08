// SPDX-License-Identifier: GPL-3.0-or-later
/* arara_galeria.h - las paletas de la galería de formas e iconos en Arara (D538).
 *
 * Después de las cuatro paletas clásicas, el selector de bibliotecas lista las de la galería común de la libsagui
 * (formas, flujo, UML, BPMN, red, planos, eléctrico, organigrama, mapas mentales, iconos e ilustraciones) y una última
 * entrada «Todas» que busca en todas. Arriba un buscador (nombre, categoría y palabras clave, en español o inglés);
 * debajo, una rejilla de miniaturas con rueda del ratón. Un clic arma el elemento (se coloca con otro clic en el lienzo)
 * y arrastrarlo lo suelta donde se quiera. Va incluido en arara.c tras las variables de estado. */
#ifndef ARARA_GALERIA_H
#define ARARA_GALERIA_H

#define GP_COLS   3
#define GP_CELDA  53
#define GP_MINI   44
#define GP_RES    600
#define GP_BUSCA_A 24

static campo_busca_t gbusca;
static gal_ref_t gres[GP_RES];
static int gnres, gfila0, ghover = -1;
static char armada_gal[32];                       /* elemento armado (armada == T_GAL) */
static bool gal_hay_pal;                          /* hay bibliotecas cargadas */

static int cat_total(void) { return CAT_N + (gal_n_bibliotecas() ? gal_n_bibliotecas() + 1 : 0); }
static bool gal_modo(void) { return cat_sel >= CAT_N && cat_sel < cat_total(); }
static int gal_bib_sel(void) { return cat_sel - CAT_N < gal_n_bibliotecas() ? cat_sel - CAT_N : -1; }     /* -1 = todas */

static void gal_buscar_ahora(void)
{
    gnres = gal_buscar(gbusca.c.texto, gal_bib_sel(), gres, GP_RES);
    gfila0 = 0; ghover = -1;
    registrar("arara: galeria %s \"%s\" %d resultados\n", gal_bib_sel() < 0 ? "todas" : gal_biblioteca(gal_bib_sel())->id, gbusca.c.texto, gnres);
}
static void gal_cambio_cat(void)
{
    if (!gal_modo()) return;
    gbusca.c.texto[0] = 0; gbusca.c.cursor = 0;
    gal_buscar_ahora();
}

static void galeria_iniciar(void)
{
    int n = gal_cargar(GAL_CARPETA);
    gal_hay_pal = n > 0;
    memset(&gbusca, 0, sizeof gbusca);
    gbusca.dica = _("Buscar formas e iconos");
    registrar("arara: galeria %d bibliotecas\n", n);
}

static int gal_filas_visibles(void)
{
    int top = cb_cat.y + cb_cat.a + 4 + GP_BUSCA_A + 6;
    return (jn->alt - EST_A - 34 - top) / GP_CELDA;
}
static int gal_tope_fila(void)
{
    int filas = (gnres + GP_COLS - 1) / GP_COLS, vis = gal_filas_visibles();
    return filas > vis ? filas - vis : 0;
}
static void gal_celda_pos(int k, int *x, int *y)              /* k = posición visible */
{
    *x = 3 + (k % GP_COLS) * GP_CELDA;
    *y = cb_cat.y + cb_cat.a + 4 + GP_BUSCA_A + 6 + (k / GP_COLS) * GP_CELDA;
}
static int gal_celda_en(int px, int py)                       /* índice en gres o -1 */
{
    int vis = gal_filas_visibles() * GP_COLS;
    for (int k = 0; k < vis; k++) {
        int x, y;
        gal_celda_pos(k, &x, &y);
        int i = gfila0 * GP_COLS + k;
        if (i >= gnres) break;
        if (px >= x && px < x + GP_CELDA - 2 && py >= y && py < y + GP_CELDA - 2) return i;
    }
    return -1;
}

static void gal_dibujar_paleta(void)
{
    gbusca.c.x = 4; gbusca.c.y = cb_cat.y + cb_cat.a + 4; gbusca.c.l = PAL_L - 8; gbusca.a = GP_BUSCA_A;
    gbusca.fundo = mod_tema.barra;
    campo_busca_desenhar(jn, &gbusca);
    int vis = gal_filas_visibles() * GP_COLS;
    for (int k = 0; k < vis; k++) {
        int i = gfila0 * GP_COLS + k;
        if (i >= gnres) break;
        const gal_item_t *it = gal_item_de(&gres[i]);
        if (!it) continue;
        int x, y;
        gal_celda_pos(k, &x, &y);
        char id[40];
        gal_id_texto(it, id, sizeof id);
        bool sel = armada == T_GAL && compara_texto(armada_gal, id) == 0;
        g_caixa_red(jn, x, y, GP_CELDA - 2, GP_CELDA - 2, 4, sel ? mod_tema.acento_suave : i == ghover ? mod_tema.hover : mod_tema.superficie, sel ? mod_tema.acento : mod_tema.borde);
        const uint32_t *m = gal_miniatura(it, GP_MINI, TIPOS[T_GAL].relleno, TIPOS[T_GAL].linea);
        if (m) gal_mezclar(jn->px, jn->larg, jn->larg, jn->alt, x + (GP_CELDA - 2 - GP_MINI) / 2, y + (GP_CELDA - 2 - GP_MINI) / 2, m, GP_MINI, GP_MINI);
    }
    int yb = jn->alt - EST_A - 32;
    g_retangulo(jn, 0, yb - 2, PAL_L - 1, 1, mod_tema.borde);
    char t[96];
    if (gnres == 0) copia_texto(t, _("Sin resultados"), sizeof t);
    else if (ghover >= 0 && gal_item_de(&gres[ghover])) {
        const gal_item_t *it = gal_item_de(&gres[ghover]);
        formatar_texto(t, sizeof t, "%s", it->nombre);
        g_texto(jn, 6, yb + 16, gal_biblioteca(it->bib)->nombre, mod_tema.texto_fraco);
    } else formatar_texto(t, sizeof t, "%d %s", gnres, _("elementos"));
    g_texto(jn, 6, yb, t, mod_tema.texto);
}

/* true = el evento se ha tratado aquí (rueda, clic o movimiento sobre la paleta de la galería). */
static bool gal_evento(const evento_t *e)
{
    if (!gal_modo()) return false;
    bool en_pal = e->x < PAL_L && e->y >= MENU_A + TB_A;
    if (e->tipo == EV_RODA && en_pal) {
        int antes = gfila0;
        gfila0 += (int)e->cliques;
        if (gfila0 > gal_tope_fila()) gfila0 = gal_tope_fila();
        if (gfila0 < 0) gfila0 = 0;
        if (gfila0 != antes) redibujar();
        return true;
    }
    if (e->tipo == EV_MOVER && en_pal) {
        int h = gal_celda_en(e->x, e->y);
        if (h != ghover) { ghover = h; redibujar(); }
        return true;
    }
    if (e->tipo == EV_TECLA && gbusca.c.foco) {
        int r = campo_busca_tratar(jn, &gbusca, e);
        if (r == BUSCA_MUDOU || r == BUSCA_LIMPOU) gal_buscar_ahora();
        redibujar();
        return true;
    }
    if (e->tipo == EV_CLIQUE && (e->botoes & 1) && en_pal) {
        if (e->y >= gbusca.c.y && e->y < gbusca.c.y + GP_BUSCA_A) {
            gbusca.c.foco = true;
            int r = campo_busca_tratar(jn, &gbusca, e);
            if (r == BUSCA_LIMPOU) gal_buscar_ahora();
            redibujar();
            return true;
        }
        gbusca.c.foco = false;
        int i = gal_celda_en(e->x, e->y);
        if (i >= 0) {
            const gal_item_t *it = gal_item_de(&gres[i]);
            if (it) {
                armada = T_GAL; herr = H_SEL;
                gal_id_texto(it, armada_gal, sizeof armada_gal);
                registrar("arara: paleta galeria %s\n", armada_gal);
                arrsol_item_t ai;
                memset(&ai, 0, sizeof ai);
                ai.tipo = 2; ai.n = 1;
                copia_texto((char *)ai.dados, armada_gal, sizeof ai.dados);
                copia_texto(ai.rotulo, it->nombre, sizeof ai.rotulo);
                arrsol_preparar(&ai, e->x, e->y);
            }
        }
        redibujar();
        return true;
    }
    return false;
}

#endif
