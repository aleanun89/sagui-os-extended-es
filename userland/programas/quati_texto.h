// SPDX-License-Identifier: GPL-3.0-or-later
/* quati_texto.h - la maquetación del texto de Quati (D496): las historias fluyen por la cadena de cuadros enlazados, con
 * columnas, alineación (también justificada) e interlineado. Todo en twips y en enteros; las medidas salen de las mismas
 * anchuras (pdfw_largura_char) que escribe el PDF, así que pantalla y PDF rompen las líneas igual. */
#ifndef QUATI_TEXTO_H
#define QUATI_TEXTO_H

typedef struct { int ini, fin, fid, x, y, w, extra, h, asc; bool fin_par; } linea_t;   /* x e y: en el cuadro (twips); y = línea base */
typedef struct {
    linea_t *l; int n, cap;
    bool desborda;                    /* quedó texto sin colocar */
    char *tb; uint8_t *sb;            /* copia con el número de página expandido (NULL = se usa la historia tal cual) */
    const char *t; const uint8_t *s; int nt;
} disp_t;

#define ASC_PCT 93                    /* ascendente de la línea, % del cuerpo */
#define ALTO_PCT 117                  /* alto de línea natural, % del cuerpo */

/* Ancho de un carácter en milésimas de twip. */
static int ancho_car(int st, unsigned char c)
{
    const estilo_t *e = &D.est[st];
    return pdfw_largura_char(e->famid, e->est & 3, c) * e->tam * 20;
}
static int tam_tw(int st) { return D.est[st].tam * 20; }

static void disp_liberar(disp_t *d) { libera(d->l); libera(d->tb); libera(d->sb); memset(d, 0, sizeof *d); }
static bool disp_linea(disp_t *d, const linea_t *l)
{
    if (d->n >= d->cap) {
        int nc = d->cap ? d->cap * 2 : 128;
        linea_t *nl = realoca(d->l, sizeof(linea_t) * (size_t)nc);
        if (!nl) return false;
        d->l = nl; d->cap = nc;
    }
    d->l[d->n++] = *l;
    return true;
}

/* Maqueta la historia h por la cadena fr[0..nfr). pagnum: el número que sustituye al token (0 = «#»). */
static void lay_flujo(const historia_t *h, cuadro_t *const *fr, int nfr, int pagnum, disp_t *d)
{
    memset(d, 0, sizeof *d);
    d->t = h->t; d->s = h->s; d->nt = h->n;
    bool con_token = false;
    for (int i = 0; i < h->n && !con_token; i++) if (h->t[i] == TOKEN_PAG) con_token = true;
    if (con_token) {              /* expande el número de página */
        char num[16];
        int ln = pagnum > 0 ? formatar_texto(num, sizeof num, "%d", pagnum) : formatar_texto(num, sizeof num, "#");
        int cuantos = 0;
        for (int i = 0; i < h->n; i++) if (h->t[i] == TOKEN_PAG) cuantos++;
        d->tb = aloca((size_t)(h->n + cuantos * ln + 1));
        d->sb = aloca((size_t)(h->n + cuantos * ln + 1));
        if (!d->tb || !d->sb) { libera(d->tb); libera(d->sb); d->tb = NULL; d->sb = NULL; return; }
        int k = 0;
        for (int i = 0; i < h->n; i++) {
            if (h->t[i] == TOKEN_PAG) for (int q = 0; q < ln; q++) { d->tb[k] = num[q]; d->sb[k++] = h->s[i]; }
            else { d->tb[k] = h->t[i]; d->sb[k++] = h->s[i]; }
        }
        d->tb[k] = 0;
        d->t = d->tb; d->s = d->sb; d->nt = k;
    }
    if (nfr <= 0) { d->desborda = d->nt > 0; return; }
    const char *t = d->t; const uint8_t *s = d->s; int n = d->nt;
    int fi = 0, col = 0;
    int m = 0, W = 0, H = 0, ncol = 1, cw = 0, gap = 0;          /* región del cuadro actual */
    int cy = 0;
#define REGION(F) do { const cuadro_t *q_ = fr[F]; m = dmm_tw(q_->margen); gap = dmm_tw(q_->canal); ncol = q_->cols < 1 ? 1 : q_->cols; \
        W = dmm_tw(q_->l) - 2 * m; H = dmm_tw(q_->a) - 2 * m; cw = (W - (ncol - 1) * gap) / ncol; if (cw < 200) cw = 200; cy = 0; col = 0; } while (0)
    REGION(0);
    int pos = 0;
    bool agotado = false;
    while (pos <= n && !agotado) {
        int pf = pos;
        while (pf < n && t[pf] != '\n') pf++;
        int li = pos;
        bool primera = true;
        while (primera || li < pf) {
            primera = false;
            /* mide una línea: el mayor tramo que cabe en cw */
            long w = 0, w_sp = 0;                                   /* ancho hasta aquí y hasta el último espacio (sin él) */
            int i = li, ult_sp = -1, maxtam = 0, tam_sp = 0, nsp = 0, nsp_sp = 0;
            int fin = pf, sig = pf;
            for (; i < pf; i++) {
                int st = s[i];
                int cwid = ancho_car(st, (unsigned char)t[i]);
                if (tam_tw(st) > maxtam) maxtam = tam_tw(st);
                if (w + cwid > (long)cw * 1000 && i > li) {
                    if (ult_sp >= 0) { fin = ult_sp; sig = ult_sp + 1; while (sig < pf && t[sig] == ' ') sig++; w = w_sp; maxtam = tam_sp > maxtam ? tam_sp : maxtam; nsp = nsp_sp; }
                    else { fin = i; sig = i; }
                    break;
                }
                if (t[i] == ' ') { ult_sp = i; w_sp = w; tam_sp = maxtam; nsp_sp = nsp; nsp++; }
                w += cwid;
            }
            if (i >= pf) { fin = pf; sig = pf; }
            if (fin > li && ult_sp >= 0 && fin == ult_sp) { /* los espacios al final de la línea no cuentan */ }
            /* recalcula el cuerpo mayor y el ancho exacto de [li, fin) */
            long wl = 0; int mt = 0, sp = 0;
            for (int q = li; q < fin; q++) {
                int st = s[q];
                wl += ancho_car(st, (unsigned char)t[q]);
                if (tam_tw(st) > mt) mt = tam_tw(st);
                if (t[q] == ' ') sp++;
            }
            while (fin > li && t[fin - 1] == ' ') { fin--; wl -= ancho_car(s[fin], ' '); sp--; }
            if (mt == 0) mt = tam_tw(pf < n ? s[pf] : (n > 0 ? s[n - 1] : 0));
            if (mt == 0) mt = 240;
            int lh = mt * ALTO_PCT / 100 * (h->inter > 0 ? h->inter : 100) / 100;
            int asc = mt * ASC_PCT / 100 + (lh - mt * ALTO_PCT / 100) / 2;
            while (cy + lh > H) {                                   /* no cabe: siguiente columna o cuadro */
                if (col + 1 < ncol) { col++; cy = 0; }
                else if (fi + 1 < nfr) { fi++; REGION(fi); }
                else { agotado = true; break; }
                if (cy == 0 && lh > H && col == 0 && 0) break;
            }
            if (agotado) break;
            linea_t L;
            memset(&L, 0, sizeof L);
            L.ini = li; L.fin = fin; L.fid = fr[fi]->id; L.h = lh; L.asc = asc;
            L.w = (int)((wl + 500) / 1000);
            L.y = cy + asc;
            L.fin_par = sig >= pf;
            int x0 = m + col * (cw + gap);
            int sobra = cw - L.w;
            int al = h->alin;
            if (al == AL_CEN) x0 += sobra / 2;
            else if (al == AL_DER) x0 += sobra;
            else if (al == AL_JUST && !L.fin_par && sp > 0 && sobra > 0) L.extra = sobra / sp;
            L.x = x0; L.y += m;
            if (!disp_linea(d, &L)) { agotado = true; break; }
            cy += lh;
            li = sig;
            if (li >= pf) break;
        }
        if (agotado) break;
        pos = pf + 1;
        if (pf >= n) break;
    }
    if (agotado) d->desborda = true;
#undef REGION
}

/* Todas las historias de las páginas, maquetadas (las de las maestras se hacen al dibujar cada página). */
static disp_t LAY[MAXHIS];
static bool lay_valido;
static void lay_invalidar(void) { lay_valido = false; }
static void lay_todo(void)
{
    if (lay_valido) return;
    for (int i = 0; i < MAXHIS; i++) disp_liberar(&LAY[i]);
    for (int i = 0; i < D.nhis; i++) {
        cuadro_t *fr[48];
        int nfr = cadena_de(i, fr, 48);
        lay_flujo(&D.his[i], fr, nfr, 0, &LAY[i]);
    }
    lay_valido = true;
}

/* Posición del cursor para la posición off de la historia: cuadro, x, y de arriba y alto (twips, en el cuadro). */
static bool lay_cursor(const disp_t *d, int off, int *fid, int *x, int *y, int *alto)
{
    const linea_t *mejor = NULL;
    for (int i = 0; i < d->n; i++) {
        const linea_t *l = &d->l[i];
        if (off >= l->ini && off <= l->fin) { mejor = l; if (off < l->fin || l->fin_par) break; }
        if (!mejor && off < l->ini) { mejor = l; break; }
    }
    if (!mejor && d->n) mejor = &d->l[d->n - 1];
    if (!mejor) return false;
    long w = 0;
    int stop = off < mejor->ini ? mejor->ini : off > mejor->fin ? mejor->fin : off;
    for (int i = mejor->ini; i < stop; i++) w += ancho_car(d->s[i], (unsigned char)d->t[i]) + (d->t[i] == ' ' ? (long)mejor->extra * 1000 : 0);
    *fid = mejor->fid; *x = mejor->x + (int)(w / 1000); *y = mejor->y - mejor->asc; *alto = mejor->h;
    return true;
}
/* Posición de la historia bajo un punto (en el cuadro, twips) del cuadro fid. */
static int lay_pos_en(const disp_t *d, int fid, int x, int y)
{
    const linea_t *mejor = NULL;
    int dmin = 0x7FFFFFFF;
    for (int i = 0; i < d->n; i++) {
        const linea_t *l = &d->l[i];
        if (l->fid != fid) continue;
        int top = l->y - l->asc, dd = y < top ? top - y : y > top + l->h ? y - top - l->h : 0;
        if (dd < dmin) { dmin = dd; mejor = l; }
    }
    if (!mejor) return -1;
    long w = 0;
    int i = mejor->ini;
    for (; i < mejor->fin; i++) {
        int cw = ancho_car(d->s[i], (unsigned char)d->t[i]) + (d->t[i] == ' ' ? mejor->extra * 1000 : 0);
        if (mejor->x + (int)((w + cw / 2) / 1000) > x) break;
        w += cw;
    }
    return i;
}
static const linea_t *lay_linea_de(const disp_t *d, int off)
{
    for (int i = 0; i < d->n; i++) if (off >= d->l[i].ini && off <= d->l[i].fin) return &d->l[i];
    return d->n ? &d->l[d->n - 1] : NULL;
}

#endif
