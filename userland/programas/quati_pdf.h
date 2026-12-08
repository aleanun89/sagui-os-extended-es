// SPDX-License-Identifier: GPL-3.0-or-later
/* quati_pdf.h - exportar a PDF de calidad, PNG por página, combinar correspondencia y el modo sin ventana de Quati (D496). */
#ifndef QUATI_PDF_H
#define QUATI_PDF_H

#include "quati_icc.h"

typedef struct {
    bool marcas;                 /* marcas de corte y de sangrado */
    bool sangrado;               /* usa el sangrado del documento (si no, se recorta a la hoja) */
    int desde, hasta;            /* páginas (0 = todas) */
    int pdfx;                    /* PDFW_X_NINGUNO, PDFW_X4 o PDFW_X1A (D498) */
    const uint8_t *icc;          /* perfil ICC CMYK de salida (NULL = el propio de Quati) */
    int n_icc;
    char cond_id[64];            /* OutputConditionIdentifier cuando se da un perfil propio (p. ej. «FOGRA39»); vacío = «Custom» */
    bool sobre;                  /* sobreimprimir el texto en negro (X-1a) */
    int tac;                     /* límite de tinta total en % (X-1a); 0 = el de serie (300) */
    bool rico;                   /* negro enriquecido: el K 100 % puro sale con CMY 60/40/40 (X-1a) */
} opc_pdf_t;

/* ------------------------------------------------------------ PDF/X: aplanar la transparencia (X-1a) */
typedef struct { const cuadro_t *c; dopc_t o; } sec_t;

static bool alfa_parcial(uint32_t c) { int a = (int)(c >> 24); return a > 0 && a < 255; }
/* ¿Un cuadro necesita transparencia para dibujarse? */
static bool cuadro_transparente(const cuadro_t *c)
{
    if (c->tipo == Q_WORDART) return c->wtxt[0] != 0;
    if (c->tipo == Q_LINEA) return alfa_parcial(c->linea);
    return alfa_parcial(c->relleno) || (c->grosor > 0 && alfa_parcial(c->linea));
}
/* Caja de un cuadro en la hoja (twips), con el giro y el grosor del borde. */
static void caja_cuadro(const cuadro_t *c, int *x0, int *y0, int *x1, int *y1)
{
    int fx = dmm_tw(c->x), fy = dmm_tw(c->y), W = dmm_tw(c->l), H = dmm_tw(c->a), g = dmm_tw(c->grosor) / 2 + 20;
    if (c->rot % 360 == 0) { *x0 = fx - g; *y0 = fy - g; *x1 = fx + W + g; *y1 = fy + H + g; return; }
    int cx = fx + W / 2, cy = fy + H / 2, sn = qsen(c->rot), cs = qsen(c->rot + 90);
    int mnx = 0x7FFFFFFF, mny = 0x7FFFFFFF, mxx = -0x7FFFFFFF, mxy = -0x7FFFFFFF;
    for (int k = 0; k < 4; k++) {
        int ux = (k & 1 ? W : 0) - W / 2, uy = (k & 2 ? H : 0) - H / 2;
        int px = cx + (ux * cs - uy * sn) / 1000, py = cy + (ux * sn + uy * cs) / 1000;
        if (px < mnx) mnx = px;
        if (px > mxx) mxx = px;
        if (py < mny) mny = py;
        if (py > mxy) mxy = py;
    }
    *x0 = mnx - g; *y0 = mny - g; *x1 = mxx + g; *y1 = mxy + g;
}
/* Aplana el cuadro seq[j]: se dibuja todo lo anterior en su caja a 300 ppp (menos si es enorme) y encima el cuadro, y se pone como una sola imagen. */
static void aplanar_caja(pdfs_t *ps, const sec_t *seq, int j, int x0, int y0, int x1, int y1, int minx, int miny, int maxx, int maxy)
{
    if (x0 < minx) x0 = minx;
    if (y0 < miny) y0 = miny;
    if (x1 > maxx) x1 = maxx;
    if (y1 > maxy) y1 = maxy;
    if (x1 <= x0 || y1 <= y0) return;
    int dpi = 300;
    imagem_t img;
    rd_t r;
    for (;; dpi = dpi * 2 / 3) {
        memset(&r, 0, sizeof r);
        r.zoom = dpi * 1000 / 254;
        int pl = rd_tw(&r, x1 - x0) + 2, pa = rd_tw(&r, y1 - y0) + 2;
        if ((long long)pl * pa > 12000000 && dpi > 60) continue;
        if (pl < 2 || pa < 2 || !imagem_criar(&img, pl, pa, 0xFFFFFF)) return;
        break;
    }
    r.px = img.px; r.stride = img.larg; r.cx1 = img.larg; r.cy1 = img.alt;
    r.ox = -rd_tw(&r, x0); r.oy = -rd_tw(&r, y0);
    sink_t rs = rd_sink(&r);
    for (int i = 0; i <= j; i++) dib_cuadro(&rs, seq[i].c, &seq[i].o);
    pdfw_imagem_rgb(ps->w, x0 + ps->ox, y0 + ps->oy, x1 - x0, y1 - y0, img.px, img.larg, img.alt);
    imagem_liberar(&img);
}
/* Solo se aplana la zona transparente que tiene algo debajo (D537): el cuadro sale como vector (la transparencia sin nada debajo es el color mezclado con el papel
 * blanco, que el escritor ya hace) y encima se pone, como imagen, cada solape con los cuadros de abajo (un parche por solape). Devuelve el área aplanada (twips^2). */
static long long aplanar_cuadro(const sink_t *s, pdfs_t *ps, const sec_t *seq, int j, int minx, int miny, int maxx, int maxy)
{
    int x0, y0, x1, y1;
    caja_cuadro(seq[j].c, &x0, &y0, &x1, &y1);
    int r[8][4], nr = 0;                                           /* un parche por cada solape (el que queda dentro de otro no hace falta) */
    for (int i = 0; i < j; i++) {
        int a0, b0, a1, b1;
        caja_cuadro(seq[i].c, &a0, &b0, &a1, &b1);
        if (a0 < x0) a0 = x0;
        if (b0 < y0) b0 = y0;
        if (a1 > x1) a1 = x1;
        if (b1 > y1) b1 = y1;
        if (a1 <= a0 || b1 <= b0) continue;
        bool dentro = false;
        for (int q = 0; q < nr; q++) if (a0 >= r[q][0] && b0 >= r[q][1] && a1 <= r[q][2] && b1 <= r[q][3]) dentro = true;
        if (dentro) continue;
        for (int q = 0; q < nr;) {                                 /* los parches que quedan dentro del nuevo se quitan */
            if (r[q][0] >= a0 && r[q][1] >= b0 && r[q][2] <= a1 && r[q][3] <= b1) { memmove(r[q], r[q + 1], sizeof r[0] * (size_t)(nr - q - 1)); nr--; }
            else q++;
        }
        if (nr == 8) {                                             /* demasiados: uno solo con la caja que los une */
            for (int q = 0; q < nr; q++) { if (r[q][0] < a0) a0 = r[q][0]; if (r[q][1] < b0) b0 = r[q][1]; if (r[q][2] > a1) a1 = r[q][2]; if (r[q][3] > b1) b1 = r[q][3]; }
            nr = 0;
        }
        r[nr][0] = a0; r[nr][1] = b0; r[nr][2] = a1; r[nr][3] = b1; nr++;
    }
    dib_cuadro(s, seq[j].c, &seq[j].o);
    long long area = 0;
    for (int q = 0; q < nr; q++) {
        aplanar_caja(ps, seq, j, r[q][0], r[q][1], r[q][2], r[q][3], minx, miny, maxx, maxy);
        area += (long long)(r[q][2] - r[q][0]) * (r[q][3] - r[q][1]);
    }
    return area;
}
/* Una página para X-1a: lo opaco sale como vectores y lo que tiene transparencia, aplanado. */
static void dib_pagina_aplanada(const sink_t *s, pdfs_t *ps, int k, int minx, int miny, int maxx, int maxy)
{
    sec_t seq[2 * MAXC];
    int n = 0;
    const pagina_t *p = &D.pag[k];
    if (p->maestra >= 0 && p->maestra < D.nmae)
        for (int i = 0; i < D.mae[p->maestra].n && n < MAXC; i++) { seq[n].c = &D.mae[p->maestra].c[i]; seq[n].o.pagnum = k + 1; seq[n].o.maestra = true; seq[n].o.vista = false; n++; }
    for (int i = 0; i < p->n && n < 2 * MAXC; i++) { seq[n].c = &p->c[i]; seq[n].o.pagnum = k + 1; seq[n].o.maestra = false; seq[n].o.vista = false; n++; }
    for (int i = 0; i < n; i++) {
        if (cuadro_transparente(seq[i].c)) aplanar_cuadro(s, ps, seq, i, minx, miny, maxx, maxy);
        else dib_cuadro(s, seq[i].c, &seq[i].o);
    }
}

/* Añade al PDF las páginas del documento actual. */
static bool pdf_anadir_paginas(pdfw_t *w, const opc_pdf_t *o)
{
    int W = dmm_tw(D.ancho), H = dmm_tw(D.alto);
    int sg = o->sangrado ? dmm_tw(D.sangrado) : 0;
    int slug = o->marcas ? dmm_tw(120) : sg;
    if (o->marcas && slug < sg + dmm_tw(70)) slug = sg + dmm_tw(70);
    pdfw_tamanho(w, W + 2 * slug, H + 2 * slug);
    if (slug > 0 || o->pdfx) pdfw_cajas(w, slug, slug, W, H, sg);
    lay_todo();
    int d = o->desde > 0 ? o->desde : 1, h = o->hasta > 0 && o->hasta <= D.npag ? o->hasta : D.npag;
    for (int k = d - 1; k < h; k++) {
        if (!pdfw_pagina(w)) return false;
        pdfs_t ps = { w, slug, slug, o->pdfx };
        sink_t s = pdf_sink(&ps);
        pdfw_guardar(w);
        pdfw_recorte(w, slug - sg, slug - sg, W + 2 * sg, H + 2 * sg);
        if (o->pdfx == PDFW_X1A) dib_pagina_aplanada(&s, &ps, k, -sg, -sg, W + sg, H + sg);
        else dib_pagina(&s, k, false);
        pdfw_restaurar(w);
        if (o->marcas) {                                   /* marcas de corte: fuera de la sangría, en cada esquina */
            int hueco = sg + dmm_tw(10), largo = dmm_tw(50), gr = 5;
            for (int cx = 0; cx < 2; cx++) for (int cy = 0; cy < 2; cy++) {
                int ex = slug + (cx ? W : 0), ey = slug + (cy ? H : 0), sx = cx ? 1 : -1, sy = cy ? 1 : -1;
                pdfw_linha(w, ex + sx * hueco, ey, ex + sx * (hueco + largo), ey, gr, 0x000000);
                pdfw_linha(w, ex, ey + sy * hueco, ex, ey + sy * (hueco + largo), gr, 0x000000);
            }
        }
    }
    return true;
}
static pdfw_t *pdf_nuevo(const opc_pdf_t *o)
{
    pdfw_t *w = pdfw_criar(PDFW_A4);
    if (!w) return NULL;
    pdfw_titulo(w, D.titulo[0] ? D.titulo : "Quati");
    pdfw_autor(w, D.autor);
    pdfw_productor(w, "Quati (SaguiOS)");
    if (o->pdfx) {
        pdfw_pdfx(w, o->pdfx);
        if (o->icc) {
            bool reg = o->cond_id[0] && compara_texto(o->cond_id, "Custom") != 0;
            pdfw_intencion(w, o->icc, o->n_icc, o->cond_id[0] ? o->cond_id : "Custom", o->cond_id[0] ? o->cond_id : "Perfil CMYK de salida", reg ? "http://www.color.org" : "");
        } else pdfw_intencion(w, QUATI_ICC_CMYK, (int)sizeof QUATI_ICC_CMYK, "Quati CMYK", "Quati CMYK sencillo (aproximacion a papel estucado)", "");
        pdfw_perfil_rgb(w, QUATI_ICC_RGB, (int)sizeof QUATI_ICC_RGB);
        pdfw_negro_sobreimpreso(w, o->sobre);
        pdfw_tinta(w, o->tac > 0 ? o->tac : 300, o->rico);
    }
    return w;
}
static int pdf_guardar_w(pdfw_t *w, const char *ruta, int *np)
{
    uint8_t *d;
    int n;
    bool ok = pdfw_finalizar(w, &d, &n);
    if (np) *np = pdfw_paginas(w);
    pdfw_liberar(w);
    if (!ok) return -1;
    ok = escribir_bytes(ruta, d, n);
    libera(d);
    if (ok) registrar("quati: pdf %s %d bytes\n", ruta, n);
    return ok ? 0 : -1;
}
static int exportar_pdf(const char *ruta, const opc_pdf_t *o)
{
    res_cache_vaciar();
    pdfw_t *w = pdf_nuevo(o);
    if (!w) return -1;
    if (!pdf_anadir_paginas(w, o)) { pdfw_liberar(w); return -1; }
    return pdf_guardar_w(w, ruta, NULL);
}

/* PNG de la página k (1 = primera) a los dpi dados; el nombre va completo. */
static int exportar_png(const char *ruta, int k, int dpi)
{
    imagem_t img;
    if (k < 1 || k > D.npag || !pagina_a_imagen(k - 1, dpi, &img, false)) return -1;
    uint8_t *d = NULL;
    int n = 0;
    int rc = imagem_codificar_png(&img, &d, &n);
    imagem_liberar(&img);
    if (rc < 0 || !d) return -1;
    bool ok = escribir_bytes(ruta, d, n);
    libera(d);
    if (ok) registrar("quati: png %s %d bytes\n", ruta, n);
    return ok ? 0 : -1;
}

/* Combinar correspondencia: un PDF con todas las variantes. hoja = false: una copia del documento por registro; hoja = true: cada hoja
 * lleva tantos registros como ocurrencias del primer campo tenga (etiquetas, tarjetas). Devuelve las variantes hechas o -1. */
static int combinar_pdf(const datos_t *dt, bool hoja, const opc_pdf_t *o, const char *ruta, int *npag)
{
    if (dt->nf < 2) return -1;
    res_cache_vaciar();
    pdfw_t *w = pdf_nuevo(o);
    if (!w) return -1;
    snap_t *base = snap_tomar();
    if (!base) { pdfw_liberar(w); return -1; }
    int ranuras = hoja ? doc_ranuras() : 1;
    if (ranuras < 1) ranuras = 1;
    int variantes = 0;
    for (int f = 1; f < dt->nf; f += ranuras) {
        comb_t c;
        memset(&c, 0, sizeof c);
        c.d = dt; c.fila0 = f; c.hoja = hoja;
        doc_combinar(&c);
        lay_invalidar();
        bool ok = pdf_anadir_paginas(w, o);
        snap_aplicar(base);
        lay_invalidar();
        if (!ok) { snap_soltar(base); pdfw_liberar(w); return -1; }
        variantes++;
    }
    snap_soltar(base);
    if (pdf_guardar_w(w, ruta, npag) != 0) return -1;
    return variantes;
}

/* Un archivo de datos: CSV (o texto) o un libro de Macaco (.mxs), que se convierte antes a CSV con «macaco --convertir» (ya calcula las fórmulas). */
static bool datos_desde_archivo(const char *ruta, datos_t *d)
{
    char csv[260];
    copia_texto(csv, ruta, sizeof csv);
    int nr = (int)tam_texto(ruta);
    if (nr > 4 && compara_texto(ruta + nr - 4, ".mxs") == 0) {
        copia_texto(csv, "/tmp/quati-datos.csv", sizeof csv);
        char *args[5] = { "macaco", "--convertir", (char *)ruta, csv, NULL };
        int pid = executar("/apps/bin/macaco", args);
        int st = 0;
        if (pid < 0 || esperar_pid(pid, &st, 0) < 0) return false;
    }
    int n;
    uint8_t *t = leer_archivo_bytes(csv, &n);
    if (!t) return false;
    bool ok = csv_leer((const char *)t, d);
    libera(t);
    return ok;
}

/* ------------------------------------------------------------ comprobador previo (preflight) para PDF/X */
enum { PF_INFO, PF_AVISO, PF_ERROR };
typedef struct { int nivel; char txt[200]; } pf_msg_t;
#define PF_MAX 48
static int pf_poner(pf_msg_t *m, int n, int nivel, const char *fmt, ...)
{
    if (n >= PF_MAX) return n;
    va_list ap;
    va_start(ap, fmt);
    formatar_lista(m[n].txt, sizeof m[n].txt, fmt, ap);
    va_end(ap);
    m[n].nivel = nivel;
    return n + 1;
}
/* Mira el documento antes de exportar con el perfil pdfx y devuelve los avisos y errores que impedirían un PDF/X o un buen resultado en imprenta. */
static int preflight(int pdfx, const opc_pdf_t *o, pf_msg_t *m)
{
    int n = 0;
    int sg = o->sangrado ? D.sangrado : 0;
    bool x1a = pdfx == PDFW_X1A;
    if (!D.titulo[0]) n = pf_poner(m, n, PF_AVISO, _("El documento no tiene título (PDF/X lo pide en los metadatos): ponlo en Propiedades del documento"));
    if (pdfx && sg == 0) n = pf_poner(m, n, PF_AVISO, _("Sin sangrado: los fondos y las fotos que llegan al borde dejarán un filo blanco al cortar (suelen pedirse 3 mm)"));
    /* fuentes: solo las del sistema se incrustan */
    bool fam_vista[256];
    memset(fam_vista, 0, sizeof fam_vista);
    int pequeno = 0, minimo = 0, cuatri = 0, fino = 0, transp = 0, fuera = 0, borde = 0, perdidas = 0, rgb_jpg = 0, bajas = 0, tdesb = 0;
    int tam_min = 1000, tam_min_color = 1000;
    for (int i = 0; i < D.nhis; i++) {
        const historia_t *h = &D.his[i];
        bool usada = false;
        for (int kk = 0; kk < D.npag && !usada; kk++) for (int q = 0; q < D.pag[kk].n; q++) if (D.pag[kk].c[q].tipo == Q_TEXTO && D.pag[kk].c[q].his == i) { usada = true; break; }
        for (int kk = 0; kk < D.nmae && !usada; kk++) for (int q = 0; q < D.mae[kk].n; q++) if (D.mae[kk].c[q].tipo == Q_TEXTO && D.mae[kk].c[q].his == i) { usada = true; break; }
        if (!usada || h->n == 0) continue;
        bool st_vista[MAXEST];
        memset(st_vista, 0, sizeof st_vista);
        for (int q = 0; q < h->n; q++) {
            int st = h->s[q];
            if (st_vista[st] || h->t[q] == ' ' || h->t[q] == '\n') continue;
            st_vista[st] = true;
            const estilo_t *e = &D.est[st];
            if (e->famid < PDFW_FAM_SIS && !fam_vista[e->famid & 255]) {
                fam_vista[e->famid & 255] = true;
                n = pf_poner(m, n, PF_ERROR, _("La fuente «%s» no es una fuente del sistema y no se puede incrustar (PDF/X exige todas las fuentes incrustadas)"), e->fam);
            }
            if (e->tam < tam_min) tam_min = e->tam;
            bool k_solo = ((e->color >> 16) & 255) == ((e->color >> 8) & 255) && ((e->color >> 8) & 255) == (e->color & 255);
            if (e->tam < 5) pequeno++;
            else if (e->tam < 8 && !k_solo) { cuatri++; if (e->tam < tam_min_color) tam_min_color = e->tam; }
        }
    }
    (void)minimo;
    for (int kk = 0; kk < D.npag; kk++) {
        const pagina_t *p = &D.pag[kk];
        for (int q = 0; q < p->n; q++) {
            const cuadro_t *c = &p->c[q];
            int x0, y0, x1, y1;
            caja_cuadro(c, &x0, &y0, &x1, &y1);
            int W = dmm_tw(D.ancho), H = dmm_tw(D.alto), sgt = dmm_tw(sg);
            if (x1 < 0 || y1 < 0 || x0 > W || y0 > H) {
                n = pf_poner(m, n, PF_AVISO, _("Página %d: un cuadro está fuera de la hoja y no se imprimirá"), kk + 1);
                fuera++;
            } else if (x0 < -sgt - 40 || y0 < -sgt - 40 || x1 > W + sgt + 40 || y1 > H + sgt + 40) {
                if (fuera < 3) n = pf_poner(m, n, PF_AVISO, _("Página %d: un cuadro sobresale del sangrado y se recortará"), kk + 1);
                fuera++;
            }
            bool pinta = c->tipo == Q_IMAGEN || c->tipo == Q_FORMA || (c->relleno >> 24) != 0;
            if (pdfx && sg < 30 && pinta && (c->x <= 0 || c->y <= 0 || c->x + c->l >= D.ancho || c->y + c->a >= D.alto) && c->rot % 360 == 0) borde++;
            if (c->tipo != Q_LINEA && c->grosor > 0 && c->grosor < 1 && (c->linea >> 24)) fino++;
            if (c->tipo == Q_LINEA && c->grosor < 1) fino++;
            if (x1a && cuadro_transparente(c)) transp++;
            if (c->tipo == Q_IMAGEN) {
                const recurso_t *rc = c->res >= 0 && c->res < D.nres ? &D.res[c->res] : NULL;
                int dx, dy, dl, da, sx, sy, sl, sa;
                if (!rc || !rc->datos || !img_geom(c, &dx, &dy, &dl, &da, &sx, &sy, &sl, &sa)) { perdidas++; continue; }
                int ppi = dl > 0 ? (int)((long long)sl * 1440 / dl) : 0;
                if (ppi < 150) { n = pf_poner(m, n, PF_AVISO, _("Página %d: la imagen «%s» tiene solo %d ppp efectivos (mínimo recomendado 150, ideal 300)"), kk + 1, rc->nombre, ppi); bajas++; }
                int jw, jh, nc;
                if (rc->formato == RF_JPEG) { int sof = jpeg_info(rc->datos, rc->n, &jw, &jh, &nc); if (x1a && !(nc == 1)) rgb_jpg++; (void)sof; }
                else if (x1a) rgb_jpg++;
            }
            if (c->tipo == Q_TABLA) { if (c->tam < 5) pequeno++; else if (c->tam < 8 && x1a) cuatri++; if (tabla_desborda(c)) tdesb++; }
        }
    }
    if (tdesb) n = pf_poner(m, n, PF_AVISO, _("%d tabla(s) son más altas que su cuadro: sobresalen y pueden salirse de la página"), tdesb);
    if (perdidas) n = pf_poner(m, n, PF_ERROR, _("%d imagen(es) del documento no se encuentran: salen como un aspa gris"), perdidas);
    if (pequeno) n = pf_poner(m, n, PF_AVISO, _("Hay texto de menos de 5 pt (el más pequeño, %d pt): puede no leerse al imprimir"), tam_min);
    if (cuatri) n = pf_poner(m, n, PF_AVISO, _("Hay texto pequeño (menos de 8 pt, hasta %d pt) en color de cuatricromía: un fallo de registro lo desenfoca; ponlo en negro"), tam_min_color);
    if (fino) n = pf_poner(m, n, PF_AVISO, _("%d línea(s) más finas de 0,1 mm: pueden no salir en imprenta"), fino);
    if (borde) n = pf_poner(m, n, PF_AVISO, _("%d cuadro(s) con fondo o imagen llegan al borde de la hoja y el sangrado es menor de 3 mm"), borde);
    if (transp) n = pf_poner(m, n, PF_INFO, _("PDF/X-1a no admite transparencia: %d objeto(s) se aplanarán (se rasterizan a 300 ppp junto con lo que tengan debajo)"), transp);
    if (x1a && rgb_jpg) n = pf_poner(m, n, PF_INFO, _("PDF/X-1a es solo CMYK: %d imagen(es) se convertirán a CMYK (los JPEG se recomprimen)"), rgb_jpg);
    if (x1a) n = pf_poner(m, n, PF_INFO, _("Los colores RGB se convierten a CMYK con la conversión sencilla de Quati (el negro puro sale como K 100 %%)"));
    if (pdfx == PDFW_X4) n = pf_poner(m, n, PF_INFO, _("PDF/X-4: el color RGB queda como sRGB con su perfil y el perfil de salida describe la impresión"));
    if (pdfx && o->icc == NULL) n = pf_poner(m, n, PF_INFO, _("Perfil de salida: «Quati CMYK sencillo» (aproximación propia, no FOGRA39); para una imprenta concreta, usa el perfil que te den"));
    (void)bajas;
    return n;
}
static int pf_errores(const pf_msg_t *m, int n) { int e = 0; for (int i = 0; i < n; i++) if (m[i].nivel == PF_ERROR) e++; return e; }
static const char *pf_etiqueta(int nivel) { return nivel == PF_ERROR ? "error" : nivel == PF_AVISO ? "aviso" : "info"; }

/* ------------------------------------------------------------ comprobar el PDF ya escrito (D537) */
/* La misma comprobación que hace tests/pdf_validar.py sobre el fichero (estructura, xref, Length, fuentes, y en PDF/X el OutputIntent, XMP, cajas y, en X-1a,
 * ni RGB ni transparencia). Devuelve el número de mensajes; perfil: PDFW_X_NINGUNO, PDFW_X4 o PDFW_X1A. */
static const uint8_t *mem_buscar(const uint8_t *d, long n, const char *a, long desde)
{
    long la = (long)tam_texto(a);
    for (long i = desde < 0 ? 0 : desde; i + la <= n; i++) if (d[i] == (uint8_t)a[0] && memcmp(d + i, a, (size_t)la) == 0) return d + i;
    return NULL;
}
static bool mem_tiene(const uint8_t *d, long n, const char *a) { return mem_buscar(d, n, a, 0) != NULL; }
static long num_en(const uint8_t *d, long n, long i)
{
    long v = 0;
    while (i < n && d[i] >= '0' && d[i] <= '9') v = v * 10 + (d[i++] - '0');
    return v;
}
static int pdf_comprobar(const uint8_t *d, long n, int perfil, pf_msg_t *m)
{
    int k = 0;
    bool x = perfil != PDFW_X_NINGUNO, x1a = perfil == PDFW_X1A;
    if (n < 64 || memcmp(d, "%PDF-1.", 7) != 0) return pf_poner(m, k, PF_ERROR, _("No es un PDF (falta la cabecera)"));
    if (x && d[7] != (x1a ? '4' : '6')) k = pf_poner(m, k, PF_ERROR, _("La versión del PDF no es la de %s"), x1a ? "PDF/X-1a (1.4)" : "PDF/X-4 (1.6)");
    const uint8_t *sx = NULL, *q = d;
    while ((q = mem_buscar(d, n, "startxref", q - d)) != NULL) { sx = q; q += 9; }
    if (!sx) return pf_poner(m, k, PF_ERROR, _("Falta startxref: el PDF está cortado"));
    long ox = num_en(d, n, (sx - d) + 10);
    if (ox <= 0 || ox + 4 > n || memcmp(d + ox, "xref", 4) != 0) return pf_poner(m, k, PF_ERROR, _("startxref no apunta a la tabla de referencias"));
    long i = ox + 5;
    while (i < n && d[i] != '\n') i++;
    i++;
    long nobj = 0;
    { long j = ox + 5; j += 0; while (j < n && d[j] >= '0' && d[j] <= '9') j++; j++; nobj = num_en(d, n, j); }
    int mal = 0;
    for (long o = 0; o < nobj && i + 20 <= n; o++, i += 20) {
        if (d[i + 17] != 'n') continue;
        long off = num_en(d, n, i);
        long num = o;
        const uint8_t *e = d + off;
        char t[24];
        int ln = formatar_texto(t, sizeof t, "%ld 0 obj", num);
        if (off <= 0 || off + ln > n || memcmp(e, t, (size_t)ln) != 0) mal++;
    }
    if (mal) k = pf_poner(m, k, PF_ERROR, _("%d entrada(s) de la tabla xref no apuntan a su objeto"), mal);
    const uint8_t *tr = mem_buscar(d, n, "trailer", ox);
    if (!tr || !mem_buscar(tr, n - (tr - d), "/Root", 0)) k = pf_poner(m, k, PF_ERROR, _("El trailer no tiene /Root"));
    if (x && (!tr || !mem_buscar(tr, n - (tr - d), "/ID [", 0))) k = pf_poner(m, k, PF_ERROR, _("PDF/X pide /ID en el trailer"));
    int len_mal = 0, rgb = 0;
    long pos = 0;
    const uint8_t *st;
    while ((st = mem_buscar(d, n, "stream\n", pos)) != NULL) {
        long sp = st - d;
        if (sp >= 3 && memcmp(d + sp - 3, "end", 3) == 0) { pos = sp + 7; continue; }          /* es «endstream» */
        long ob = sp;                                                        /* el principio del diccionario del objeto */
        while (ob > 4 && memcmp(d + ob, " obj", 4) != 0) ob--;
        const uint8_t *lp = mem_buscar(d + ob, sp - ob, "/Length ", 0);
        bool es_img = mem_buscar(d + ob, sp - ob, "/Subtype /Image", 0) != NULL;
        if (lp) {
            long li = (lp - d) + 8, L = num_en(d, n, li);
            long fin = sp + 7 + L;
            bool indirecta = d[li + 0] >= '0' && d[li + 0] <= '9' && mem_buscar(d + li, 14, " 0 R", 0) != NULL;
            if (!indirecta && (fin + 9 > n || memcmp(d + fin, "\nendstream", 10) != 0)) len_mal++;
            if (x1a && !es_img && !indirecta && L > 2 && fin <= n) {         /* contenido de página: sin operadores RGB (se descomprime si hace falta) */
                const uint8_t *z = d + sp + 7;
                long zn = L;
                uint8_t *buf = NULL;
                if (mem_buscar(d + ob, sp - ob, "/FlateDecode", 0)) {
                    int cap = 1 << 22;
                    buf = aloca((size_t)cap);
                    int got = buf ? inflar(d + sp + 7 + 2, (int)L - 2, buf, cap) : -1;
                    if (got > 0) { z = buf; zn = got; } else zn = 0;
                }
                for (long q2 = 0; q2 + 4 < zn; q2++)
                    if (z[q2] == ' ' && (z[q2 + 1] == 'r' || z[q2 + 1] == 'R') && (z[q2 + 2] == 'g' || z[q2 + 2] == 'G') && z[q2 + 3] == '\n') { rgb++; break; }
                libera(buf);
            }
            pos = indirecta ? sp + 7 : fin;
        } else pos = sp + 7;
    }
    if (len_mal) k = pf_poner(m, k, PF_ERROR, _("%d flujo(s) con /Length que no coincide con su contenido"), len_mal);
    if (mem_tiene(d, n, "/Subtype /Type1") && !mem_tiene(d, n, "/FontFile")) k = pf_poner(m, k, PF_ERROR, _("Hay fuentes estándar sin incrustar"));
    else if (mem_tiene(d, n, "/BaseFont /Helvetica") || mem_tiene(d, n, "/BaseFont /Times") || mem_tiene(d, n, "/BaseFont /Courier")) k = pf_poner(m, k, PF_AVISO, _("Alguna fuente estándar no está incrustada"));
    if (x) {
        if (!mem_tiene(d, n, "/OutputIntent") || !mem_tiene(d, n, "/GTS_PDFX")) k = pf_poner(m, k, PF_ERROR, _("Falta el OutputIntent de PDF/X"));
        if (!mem_tiene(d, n, "/GTS_PDFXVersion")) k = pf_poner(m, k, PF_ERROR, _("Falta GTS_PDFXVersion en Info"));
        if (!mem_tiene(d, n, "pdfxid:GTS_PDFXVersion")) k = pf_poner(m, k, PF_ERROR, _("Falta el XMP de PDF/X"));
        if (!mem_tiene(d, n, "/TrimBox") || !mem_tiene(d, n, "/BleedBox")) k = pf_poner(m, k, PF_ERROR, _("Faltan TrimBox y BleedBox"));
        if (mem_tiene(d, n, "/Encrypt") || mem_tiene(d, n, "/JavaScript") || mem_tiene(d, n, "/Annots")) k = pf_poner(m, k, PF_ERROR, _("PDF/X no admite cifrado, JavaScript ni anotaciones"));
    }
    if (x1a) {
        if (rgb || mem_tiene(d, n, "/DeviceRGB") || mem_tiene(d, n, "/DefaultRGB")) k = pf_poner(m, k, PF_ERROR, _("PDF/X-1a no admite color RGB"));
        if (mem_tiene(d, n, "/SMask") || mem_tiene(d, n, "/ca ") || mem_tiene(d, n, "/CA ") || mem_tiene(d, n, "/Group")) k = pf_poner(m, k, PF_ERROR, _("PDF/X-1a no admite transparencia"));
    }
    return k;
}
static int pdf_comprobar_archivo(const char *ruta, int perfil, pf_msg_t *m)
{
    int n;
    uint8_t *d = leer_archivo_bytes(ruta, &n);
    if (!d) return pf_poner(m, 0, PF_ERROR, _("No se pudo leer el PDF"));
    int k = pdf_comprobar(d, n, perfil, m);
    libera(d);
    return k;
}

/* ------------------------------------------------------------ guardar y abrir */
static char ruta_arch[256];
static bool sucio;
static bool guardar_en(const char *c)
{
    buf_t b;
    memset(&b, 0, sizeof b);
    quati_serializar(&b);
    bool ok = !b.err && escribir_bytes(c, b.p, b.n);
    int tam = b.n;
    libera(b.p);
    if (!ok) return false;
    copia_texto(ruta_arch, c, sizeof ruta_arch);
    sucio = false;
    registrar("quati: guardado %s %d bytes %d paginas\n", c, tam, D.npag);
    return true;
}
static bool abrir_en(const char *c)
{
    int n;
    uint8_t *t = leer_archivo_bytes(c, &n);
    if (!t) return false;
    res_cache_vaciar(); wa_vaciar();
    int rc = quati_cargar((const char *)t);
    libera(t);
    if (rc != 0) return false;
    lay_invalidar();
    copia_texto(ruta_arch, c, sizeof ruta_arch);
    sucio = false;
    registrar("quati: abierto %s %d paginas %d historias\n", c, D.npag, D.nhis);
    return true;
}

/* ------------------------------------------------------------ modo sin ventana (pruebas y guiones) */
static bool cli_lineas;                          /* --lineas: vuelca cada línea maquetada (para las pruebas) */
static void cli_info(void)
{
    lay_todo();
    int nc = 0;
    for (int k = 0; k < D.npag; k++) nc += D.pag[k].n;
    char s[200];
    formatar_texto(s, sizeof s, "quati: %d paginas, %d cuadros, %d historias, %d maestras, %d recursos, hoja %dx%d dmm\n", D.npag, nc, D.nhis, D.nmae, D.nres, D.ancho, D.alto);
    escrever_texto(SAIDA, s);
    for (int i = 0; i < D.nhis; i++) {
        cuadro_t *fr[48];
        int nf = cadena_de(i, fr, 48);
        formatar_texto(s, sizeof s, "quati: historia %d: %d caracteres, %d cuadros enlazados, %d lineas, %s\n", i, D.his[i].n, nf, LAY[i].n, LAY[i].desborda ? "desborda" : "cabe");
        escrever_texto(SAIDA, s);
        if (!cli_lineas) continue;
        for (int k = 0; k < LAY[i].n; k++) {
            const linea_t *l = &LAY[i].l[k];
            char u[300], tb[100];
            tb[0] = 0;
            for (int q = 0; q < l->ntab && q < 6; q++) { char z[16]; formatar_texto(z, sizeof z, "%s%d/%d", q ? "," : "", LAY[i].tw[l->tab0 + q].w, LAY[i].tw[l->tab0 + q].rell); junta_texto(tb, z, sizeof tb); }
            formatar_texto(u, sizeof u, "quati: linea %d.%d fid=%d ini=%d fin=%d x=%d y=%d w=%d extra=%d lista=%d mk=%s mx=%d tabs=%s\n", i, k, l->fid, l->ini, l->fin, l->x, l->y, l->w, l->extra, l->lista, l->mk, l->mx, tb);
            escrever_texto(SAIDA, u);
        }
    }
}

/* Operaciones sobre los estilos desde la línea de órdenes (pruebas y guiones):
 *   --estilo-desde H.P Nombre         crea o redefine el estilo desde el párrafo P de la historia H y lo enlaza
 *   --aplicar-estilo H.P Nombre       aplica el estilo al párrafo
 *   --redefinir-estilo Nombre k=v,..  cambia el estilo (tam, color, est, alin, antes, desp, inter, si, sd, s1) y lo propaga a todo el documento
 *   --estilo-car-desde H.A.B Nombre / --aplicar-estilo-car H.A.B Nombre / --redefinir-estilo-car Nombre k=v,..   lo mismo para los de carácter */
typedef struct { const char *op, *a, *b; } estop_t;
static int cli_n2(const char *t, int *v, int max)
{
    int n = 0;
    while (*t && n < max) {
        int x = 0;
        while (*t >= '0' && *t <= '9') x = x * 10 + (*t++ - '0');
        v[n++] = x;
        if (*t == '.') t++; else break;
    }
    return n;
}
static void cli_kv(const char *t, par_t *p, estilo_t *e)
{
    while (*t) {
        char k[12];
        int ki = 0;
        while (*t && *t != '=' && *t != ',' && ki < 11) k[ki++] = *t++;
        k[ki] = 0;
        int v = 0;
        if (*t == '=') {
            t++;
            if (!compara_texto(k, "color")) { while (*t && *t != ',') { int d = *t >= 'a' ? *t - 'a' + 10 : *t >= 'A' ? *t - 'A' + 10 : *t - '0'; v = v * 16 + d; t++; } }
            else { bool neg = *t == '-'; if (neg) t++; while (*t >= '0' && *t <= '9') v = v * 10 + (*t++ - '0'); if (neg) v = -v; }
        }
        if (*t == ',') t++;
        if (!compara_texto(k, "tam")) e->tam = limitar_i(v, 1, 500);
        else if (!compara_texto(k, "color")) e->color = (uint32_t)v & 0xFFFFFF;
        else if (!compara_texto(k, "est")) e->est = (uint8_t)v;
        else if (!compara_texto(k, "alin")) p->alin1 = (uint8_t)(v + 1);
        else if (!compara_texto(k, "antes")) p->antes = v;
        else if (!compara_texto(k, "desp")) p->desp = v;
        else if (!compara_texto(k, "inter")) p->inter = v;
        else if (!compara_texto(k, "si")) p->sangi = v;
        else if (!compara_texto(k, "sd")) p->sangd = v;
        else if (!compara_texto(k, "s1")) p->sang1 = v;
        else if (!compara_texto(k, "lista")) p->lista = (uint8_t)limitar_i(v, 0, LI_N - 1);
        else if (!compara_texto(k, "fam")) { /* sin soporte: el nombre iría en otra opción */ }
    }
}
static bool cli_estilos(const estop_t *o, int n)
{
    for (int q = 0; q < n; q++) {
        int v[3] = { 0, 0, 0 };
        if (!compara_texto(o[q].op, "estilo-desde") || !compara_texto(o[q].op, "aplicar-estilo")) {
            if (cli_n2(o[q].a, v, 2) < 2 || v[0] >= D.nhis) return false;
            historia_t *h = &D.his[v[0]];
            if (!compara_texto(o[q].op, "aplicar-estilo")) { int i = pest_buscar(o[q].b); if (i < 0) return false; pest_aplicar(h, v[1], i); continue; }
            int a, b;
            par_limites(h, v[1], &a, &b);
            par_t pa = *par_ver(h, v[1]);
            estilo_t e = D.est[h->n ? h->s[a < h->n ? a : h->n - 1] : 0];
            int i = pest_definir(o[q].b, &pa, &e);
            if (i < 0) return false;
            par_mod(h, v[1])->estilo = i + 1;
        } else if (!compara_texto(o[q].op, "redefinir-estilo")) {
            int i = pest_buscar(o[q].a);
            if (i < 0) return false;
            par_t pa = D.pest[i].p;
            estilo_t e = D.pest[i].e;
            cli_kv(o[q].b, &pa, &e);
            pest_definir(o[q].a, &pa, &e);
            pest_propagar(i);
        } else if (!compara_texto(o[q].op, "estilo-car-desde") || !compara_texto(o[q].op, "aplicar-estilo-car")) {
            if (cli_n2(o[q].a, v, 3) < 3 || v[0] >= D.nhis) return false;
            historia_t *h = &D.his[v[0]];
            if (!compara_texto(o[q].op, "aplicar-estilo-car")) { int i = cest_buscar(o[q].b); if (i < 0) return false; cest_aplicar(h, v[1], v[2], i); continue; }
            estilo_t e = D.est[h->n && v[1] < h->n ? h->s[v[1]] : 0];
            int i = cest_definir(o[q].b, &e);
            if (i < 0) return false;
            cest_aplicar(h, v[1], v[2], i);
        } else if (!compara_texto(o[q].op, "redefinir-estilo-car")) {
            int i = cest_buscar(o[q].a);
            if (i < 0) return false;
            par_t pa;
            memset(&pa, 0, sizeof pa);
            estilo_t e = D.cest[i].e;
            cli_kv(o[q].b, &pa, &e);
            cest_definir(o[q].a, &e);
            cest_propagar(i);
        }
    }
    return true;
}

static int modo_sin_ventana(int argc, char **argv)
{
    const char *abrir_f = NULL, *pdf = NULL, *png = NULL, *gua = NULL, *plantilla = NULL, *comb = NULL, *img = NULL, *icc_f = NULL;
    bool info = false, hoja = false, referenciar = false, pre = false;
    const char *comprobar = NULL;
    opc_pdf_t o;
    memset(&o, 0, sizeof o);
    int dpi = 150, sangrado = -1, papel = 0;
    estop_t eops[16];
    int neops = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        bool mas = i + 1 < argc;
        if (a[0] == '-' && a[1] == '-' && i + 2 < argc && neops < 16 && (!compara_texto(a + 2, "estilo-desde") || !compara_texto(a + 2, "aplicar-estilo") || !compara_texto(a + 2, "redefinir-estilo")
            || !compara_texto(a + 2, "estilo-car-desde") || !compara_texto(a + 2, "aplicar-estilo-car") || !compara_texto(a + 2, "redefinir-estilo-car"))) {
            eops[neops].op = a + 2; eops[neops].a = argv[i + 1]; eops[neops].b = argv[i + 2]; neops++; i += 2;
            continue;
        }
        if (!compara_texto(a, "--abrir") && mas) abrir_f = argv[++i];
        else if (!compara_texto(a, "--plantilla") && mas) plantilla = argv[++i];
        else if (!compara_texto(a, "--pdf") && mas) pdf = argv[++i];
        else if (!compara_texto(a, "--png") && mas) png = argv[++i];
        else if (!compara_texto(a, "--dpi") && mas) dpi = limitar_i(texto_para_int(argv[++i]), 20, 600);
        else if (!compara_texto(a, "--guardar") && mas) gua = argv[++i];
        else if (!compara_texto(a, "--combinar") && mas) comb = argv[++i];
        else if (!compara_texto(a, "--imagen") && mas) img = argv[++i];
        else if (!compara_texto(a, "--sangrado") && mas) sangrado = texto_para_int(argv[++i]);
        else if (!compara_texto(a, "--papel") && mas) papel = limitar_i(texto_para_int(argv[++i]), 0, PAPELES_N - 1);
        else if (!compara_texto(a, "--marcas")) o.marcas = true;
        else if (!compara_texto(a, "--hoja")) hoja = true;
        else if (!compara_texto(a, "--referenciar")) referenciar = true;
        else if (!compara_texto(a, "--pdfx") && mas) { const char *v = argv[++i]; o.pdfx = !compara_texto(v, "x1a") ? PDFW_X1A : !compara_texto(v, "x4") ? PDFW_X4 : PDFW_X_NINGUNO; }
        else if (!compara_texto(a, "--icc") && mas) icc_f = argv[++i];
        else if (!compara_texto(a, "--condicion") && mas) copia_texto(o.cond_id, argv[++i], sizeof o.cond_id);
        else if (!compara_texto(a, "--sobreimprimir")) o.sobre = true;
        else if (!compara_texto(a, "--tac") && mas) o.tac = limitar_i(texto_para_int(argv[++i]), 100, 400);
        else if (!compara_texto(a, "--negro-rico")) o.rico = true;
        else if (!compara_texto(a, "--comprobar-pdf") && mas) comprobar = argv[++i];
        else if (!compara_texto(a, "--preflight")) pre = true;
        else if (!compara_texto(a, "--info")) info = true;
        else if (!compara_texto(a, "--lineas")) cli_lineas = true;
    }
    fuentes_doc_instalar();
    wordart_fuentes_instalar();
    if (!doc_nuevo_con(papel, false, 150)) return 1;
    int rc = 0;
    if (abrir_f && !abrir_en(abrir_f)) { escrever_texto(SAIDA, "quati: no se pudo abrir el archivo\n"); return 1; }
    if (plantilla && !plantilla_crear(plantilla)) { escrever_texto(SAIDA, "quati: plantilla desconocida\n"); return 1; }
    est_resolver_todos();
    if (img) {                                   /* pone la imagen en un cuadro de la primera página (para pruebas) */
        int r = res_desde_archivo(img);
        pagina_t *p = &D.pag[0];
        cuadro_t *c = r >= 0 ? pag_nuevo_cuadro(p) : NULL;
        if (!c) { escrever_texto(SAIDA, "quati: no se pudo leer la imagen\n"); return 1; }
        c->tipo = Q_IMAGEN; c->res = r; c->x = D.mi; c->y = D.mt; c->l = D.ancho / 2; c->a = D.alto / 3; c->sub = AJ_AJUSTAR;
    }
    if (sangrado >= 0) { D.sangrado = sangrado; o.sangrado = sangrado > 0; }
    else o.sangrado = D.sangrado > 0;
    if (referenciar) for (int i = 0; i < D.nres; i++) if (D.res[i].ruta[0]) D.res[i].incrustar = false;      /* guardar solo la ruta de las imágenes */
    lay_invalidar();
    if (neops && !cli_estilos(eops, neops)) { escrever_texto(SAIDA, "quati: no se pudo aplicar la operacion de estilos\n"); return 1; }
    lay_invalidar();
    uint8_t *icc_ext = NULL;
    if (icc_f) {
        int ni;
        icc_ext = leer_archivo_bytes(icc_f, &ni);
        if (!icc_ext || ni < 128) { escrever_texto(SAIDA, "quati: no se pudo leer el perfil ICC\n"); return 1; }
        o.icc = icc_ext; o.n_icc = ni;
    }
    if (pre || (pdf && o.pdfx)) {
        pf_msg_t msgs[PF_MAX];
        int nm = preflight(o.pdfx, &o, msgs);
        for (int i = 0; i < nm; i++) { char l[260]; formatar_texto(l, sizeof l, "quati: preflight %s: %s\n", pf_etiqueta(msgs[i].nivel), msgs[i].txt); escrever_texto(SAIDA, l); }
        char l[100];
        int ne = pf_errores(msgs, nm);
        int na = 0;
        for (int i = 0; i < nm; i++) if (msgs[i].nivel == PF_AVISO) na++;
        formatar_texto(l, sizeof l, "quati: preflight %d errores, %d avisos\n", ne, na);
        escrever_texto(SAIDA, l);
    }
    if (comprobar) {                                  /* comprobar un PDF ya escrito (con --pdfx x4|x1a se exige ese perfil) */
        pf_msg_t msgs[PF_MAX];
        int nm = pdf_comprobar_archivo(comprobar, o.pdfx, msgs);
        for (int i = 0; i < nm; i++) { char l[260]; formatar_texto(l, sizeof l, "quati: pdf %s: %s\n", pf_etiqueta(msgs[i].nivel), msgs[i].txt); escrever_texto(SAIDA, l); }
        char l[100];
        formatar_texto(l, sizeof l, "quati: pdf comprobado %d errores\n", pf_errores(msgs, nm));
        escrever_texto(SAIDA, l);
        if (pf_errores(msgs, nm)) rc = 1;
        return rc;
    }
    if (gua && !guardar_en(gua)) { escrever_texto(SAIDA, "quati: no se pudo guardar\n"); rc = 1; }
    if (pdf && comb) {
        datos_t dt;
        if (!datos_desde_archivo(comb, &dt)) { escrever_texto(SAIDA, "quati: no se pudo leer los datos\n"); return 1; }
        int np = 0, v = combinar_pdf(&dt, hoja, &o, pdf, &np);
        char s[120];
        formatar_texto(s, sizeof s, "quati: combinado %d variantes %d paginas\n", v, np);
        escrever_texto(SAIDA, s);
        if (v < 0) rc = 1;
        datos_liberar(&dt);
    } else if (pdf && exportar_pdf(pdf, &o) != 0) { escrever_texto(SAIDA, "quati: no se pudo exportar el PDF\n"); rc = 1; }
    if (png) {
        for (int k = 1; k <= D.npag; k++) {
            char r[300];
            formatar_texto(r, sizeof r, "%s-%d.png", png, k);
            if (exportar_png(r, k, dpi) != 0) { escrever_texto(SAIDA, "quati: no se pudo exportar el PNG\n"); rc = 1; }
        }
    }
    if (info || abrir_f || plantilla) cli_info();
    dormir(300);
    return rc;
}

#endif
