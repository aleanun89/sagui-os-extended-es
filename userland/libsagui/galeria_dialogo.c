// SPDX-License-Identifier: GPL-3.0-or-later
/* galeria_dialogo.c - el selector de la galería de formas, iconos e ilustraciones (D538). Ver galeria_gui.h. */
#include "galeria_gui.h"

#define GD_L 600
#define GD_A 470
#define GD_CW 88                       /* celda de la rejilla */
#define GD_CH 78
#define GD_X0 8
#define GD_Y0 44
#define GD_BARRA 14
#define GD_COLS ((GD_L - 2 * GD_X0 - GD_BARRA) / GD_CW)
#define GD_FILAS ((GD_A - GD_Y0 - 50) / GD_CH)
#define GD_RES 2000

typedef struct {
    int bibs[GAL_BIB_MAX], nbib;       /* bibliotecas permitidas */
    const char *nombres[GAL_BIB_MAX + 1];
    combo_t cb;
    campo_busca_t busca;
    gal_ref_t res[GD_RES];
    int nres, fila0, sel, hover;
    uint32_t rel, lin;
} gd_t;

static void gd_buscar(gd_t *d)
{
    int k = d->cb.sel;
    d->nres = 0;
    if (d->nbib == 0) return;
    if (k >= d->nbib || d->nbib == 1) {                      /* todas las permitidas */
        for (int i = 0; i < d->nbib && d->nres < GD_RES; i++)
            d->nres += gal_buscar(d->busca.c.texto, d->bibs[i], d->res + d->nres, GD_RES - d->nres);
    } else d->nres = gal_buscar(d->busca.c.texto, d->bibs[k], d->res, GD_RES);
    d->fila0 = 0; d->sel = d->nres ? 0 : -1; d->hover = -1;
    registrar("galeria: dialogo \"%s\" %d resultados\n", d->busca.c.texto, d->nres);
}

static int gd_tope(const gd_t *d)
{
    int filas = (d->nres + GD_COLS - 1) / GD_COLS;
    return filas > GD_FILAS ? filas - GD_FILAS : 0;
}

static int gd_en(const gd_t *d, int x, int y)
{
    if (x < GD_X0 || y < GD_Y0) return -1;
    int c = (x - GD_X0) / GD_CW, f = (y - GD_Y0) / GD_CH;
    if (c >= GD_COLS || f >= GD_FILAS) return -1;
    int i = (d->fila0 + f) * GD_COLS + c;
    return i < d->nres ? i : -1;
}

static void gd_dibujar(jan_t *j, gd_t *d, botao_t *ok, botao_t *can)
{
    g_retangulo(j, 0, 0, GD_L, GD_A, mod_tema.barra);
    combo_desenhar(j, &d->cb);
    campo_busca_desenhar(j, &d->busca);
    g_retangulo(j, GD_X0, GD_Y0, GD_COLS * GD_CW, GD_FILAS * GD_CH, mod_tema.campo);
    for (int f = 0; f < GD_FILAS; f++)
        for (int c = 0; c < GD_COLS; c++) {
            int i = (d->fila0 + f) * GD_COLS + c;
            if (i >= d->nres) break;
            const gal_item_t *it = gal_item_de(&d->res[i]);
            if (!it) continue;
            int x = GD_X0 + c * GD_CW, y = GD_Y0 + f * GD_CH;
            if (i == d->sel) g_caixa_red(j, x + 2, y + 2, GD_CW - 4, GD_CH - 4, 4, mod_tema.acento_suave, mod_tema.acento);
            else if (i == d->hover) g_caixa_red(j, x + 2, y + 2, GD_CW - 4, GD_CH - 4, 4, mod_tema.hover, mod_tema.borde);
            const uint32_t *m = gal_miniatura(it, 48, d->rel, d->lin);
            if (m) gal_mezclar(j->px, j->larg, j->larg, j->alt, x + (GD_CW - 48) / 2, y + 6, m, 48, 48);
            int n = (int)tam_texto(it->nombre);
            if (n > (GD_CW - 6) / LETRA_L) n = (GD_CW - 6) / LETRA_L;
            g_texto_n(j, x + (GD_CW - n * LETRA_L) / 2, y + 56, it->nombre, n, mod_tema.texto);
        }
    int tope = gd_tope(d);                                    /* barra de desplazamiento */
    int bx = GD_X0 + GD_COLS * GD_CW + 2, ba = GD_FILAS * GD_CH;
    g_retangulo(j, bx, GD_Y0, GD_BARRA - 2, ba, mod_tema.pista);
    if (tope > 0) {
        int filas = (d->nres + GD_COLS - 1) / GD_COLS;
        int th = ba * GD_FILAS / filas;
        if (th < 16) th = 16;
        g_retangulo(j, bx, GD_Y0 + (ba - th) * d->fila0 / tope, GD_BARRA - 2, th, mod_tema.acento);
    }
    int yb = GD_Y0 + GD_FILAS * GD_CH + 6;
    const gal_item_t *s = d->sel >= 0 ? gal_item_de(&d->res[d->sel]) : NULL;
    char t[200];
    if (s) {
        formatar_texto(t, sizeof t, "%s  -  %s", s->nombre, gal_biblioteca(s->bib)->nombre);
        g_texto(j, GD_X0, yb, t, mod_tema.texto);
        formatar_texto(t, sizeof t, "%s: %s", _("Licencia"), gal_biblioteca(s->bib)->licencia);
        g_texto(j, GD_X0, yb + 16, t, mod_tema.texto_fraco);
    } else g_texto(j, GD_X0, yb, d->nres ? _("Elige un elemento") : _("Sin resultados"), mod_tema.texto_fraco);
    boton98(j, ok);
    boton98(j, can);
    jan_mostrar(j);
}

bool gal_dialogo(const char *titulo, const char *bibs, uint32_t rel, uint32_t lin, char *id, int max)
{
    static gd_t d;
    memset(&d, 0, sizeof d);
    if (gal_n_bibliotecas() == 0) gal_cargar(GAL_CARPETA);
    for (int i = 0; i < gal_n_bibliotecas() && d.nbib < GAL_BIB_MAX; i++) {
        const gal_bib_t *b = gal_biblioteca(i);
        bool ok = !bibs || !bibs[0];
        for (const char *p = bibs; p && *p && !ok;) {
            int k = 0;
            while (p[k] && p[k] != ',') k++;
            if ((int)tam_texto(b->id) == k && compara_texto_n(b->id, p, (size_t)k) == 0) ok = true;
            p += k + (p[k] == ',' ? 1 : 0);
        }
        if (ok) { d.nombres[d.nbib] = b->nombre; d.bibs[d.nbib++] = i; }
    }
    if (d.nbib == 0) { mensagem(titulo ? titulo : "Galeria", _("La galería no está instalada.")); return false; }
    int nombres = d.nbib;
    if (d.nbib > 1) d.nombres[nombres++] = _("Todas");
    d.rel = rel; d.lin = lin;
    jan_t *j = jan_abrir(titulo && titulo[0] ? titulo : "Galeria", GD_L, GD_A);
    if (!j) return false;
    jan_estilo(j, JAN_DIALOGO, 0, 0);
    combo_iniciar(&d.cb, GD_X0, 10, 200, d.nombres, nombres, false, 7538);
    d.cb.sel = nombres - 1;
    combo_definir(&d.cb, d.nombres[d.cb.sel]);
    d.busca.c.x = GD_X0 + 210; d.busca.c.y = 8; d.busca.c.l = GD_L - GD_X0 * 2 - 210; d.busca.a = 26;
    d.busca.dica = _("Buscar por nombre o palabra clave");
    d.busca.fundo = mod_tema.barra;
    d.busca.c.foco = true;
    botao_t ok = { GD_L - 2 * 120 - 20, GD_A - 40, 112, 26, "Insertar", false }, can = { GD_L - 120 - 8, GD_A - 40, 112, 26, "Cancelar", false };
    gd_buscar(&d);
    registrar("galeria: dialogo abierto %d bibliotecas\n", d.nbib);
    bool aceptar = false, redib = true;
    unsigned ult_clic = 0;
    int ult_i = -1;
    evento_t e;
    for (;;) {
        if (redib) { gd_dibujar(j, &d, &ok, &can); redib = false; }
        if (proximo_evento(j->id, &e, true) != 1) continue;
        if (e.tipo == EV_FECHAR) break;
        if (e.tipo == EV_TECLA && e.tecla == TECLA_ESC) break;
        if (e.tipo == EV_TECLA && e.tecla == '\n') { aceptar = d.sel >= 0; if (aceptar) break; continue; }
        if (boton98_tratar(j, &ok, &e)) { aceptar = d.sel >= 0; if (aceptar) break; continue; }
        if (boton98_tratar(j, &can, &e)) break;
        if (combo_tratar(j, &d.cb, &e) == COMBO_SELECIONOU) { gd_buscar(&d); redib = true; continue; }
        if (e.tipo == EV_RODA) {
            int antes = d.fila0;
            d.fila0 += (int)e.cliques;
            if (d.fila0 > gd_tope(&d)) d.fila0 = gd_tope(&d);
            if (d.fila0 < 0) d.fila0 = 0;
            if (d.fila0 != antes) redib = true;
            continue;
        }
        if (e.tipo == EV_TECLA && (e.tecla == TECLA_CIMA || e.tecla == TECLA_BAIXO || e.tecla == TECLA_ESQUERDA || e.tecla == TECLA_DIREITA) && d.sel >= 0) {
            int s = d.sel + (e.tecla == TECLA_DIREITA ? 1 : e.tecla == TECLA_ESQUERDA ? -1 : e.tecla == TECLA_BAIXO ? GD_COLS : -GD_COLS);
            if (s >= 0 && s < d.nres) {
                d.sel = s;
                int f = s / GD_COLS;
                if (f < d.fila0) d.fila0 = f;
                if (f >= d.fila0 + GD_FILAS) d.fila0 = f - GD_FILAS + 1;
                redib = true;
            }
            continue;
        }
        if (e.tipo == EV_MOVER) {
            int h = gd_en(&d, e.x, e.y);
            if (h != d.hover) { d.hover = h; redib = true; }
            continue;
        }
        if (e.tipo == EV_CLIQUE && (e.botoes & 1)) {
            int bx = GD_X0 + GD_COLS * GD_CW;
            if (e.x >= bx && e.x < bx + GD_BARRA && e.y >= GD_Y0 && e.y < GD_Y0 + GD_FILAS * GD_CH && gd_tope(&d) > 0) {   /* barra */
                d.fila0 = (e.y - GD_Y0) * gd_tope(&d) / (GD_FILAS * GD_CH);
                redib = true;
                continue;
            }
            int i = gd_en(&d, e.x, e.y);
            if (i >= 0) {
                d.sel = i; redib = true;
                if (e.cliques == 2 && ult_i == i) { aceptar = true; break; }
                ult_i = i; ult_clic = e.cliques;
                continue;
            }
            d.busca.c.foco = true;
        }
        int r = campo_busca_tratar(j, &d.busca, &e);
        if (r == BUSCA_MUDOU || r == BUSCA_LIMPOU) { gd_buscar(&d); redib = true; }
        else if (r != BUSCA_NADA || e.tipo == EV_TECLA) redib = true;
    }
    (void)ult_clic;
    if (aceptar && d.sel >= 0) {
        const gal_item_t *s = gal_item_de(&d.res[d.sel]);
        if (s) { gal_id_texto(s, id, max); registrar("galeria: dialogo elegido %s\n", id); }
        else aceptar = false;
    } else aceptar = false;
    jan_fechar(j);
    return aceptar;
}
