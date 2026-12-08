// SPDX-License-Identifier: GPL-3.0-or-later
/* quati_texto.h - la maquetación del texto de Quati (D496): las historias fluyen por la cadena de cuadros enlazados, con
 * columnas, alineación (también justificada) e interlineado. Todo en twips y en enteros; las medidas salen de las mismas
 * anchuras (pdfw_largura_char) que escribe el PDF, así que pantalla y PDF rompen las líneas igual. */
#ifndef QUATI_TEXTO_H
#define QUATI_TEXTO_H

typedef struct { int w; uint8_t rell; } tabw_t;                /* ancho de cada tabulador de una línea (twips) y su relleno */
typedef struct {
    int ini, fin, fid, x, y, w, extra, h, asc; bool fin_par;     /* x e y: en el cuadro (twips); y = línea base */
    int tab0, ntab;                                              /* sus tabuladores: d->tw[tab0 .. tab0 + ntab) */
    uint8_t lista; char mk[8]; int mx, mkst;                     /* viñeta o número de la primera línea del párrafo (mx: x en el cuadro) */
} linea_t;
typedef struct {
    linea_t *l; int n, cap;
    tabw_t *tw; int ntw, captw;
    bool desborda;                    /* quedó texto sin colocar */
    char *tb; uint8_t *sb;            /* copia con el número de página expandido (NULL = se usa la historia tal cual) */
    const char *t; const uint8_t *s; int nt;
} disp_t;

#define ASC_PCT 93                    /* ascendente de la línea, % del cuerpo */
#define ALTO_PCT 117                  /* alto de línea natural, % del cuerpo */
#define LISTA_IND 360                 /* sangría de una viñeta por nivel (twips, 18 pt) */
#define TAB_DEFECTO 125               /* tabulador por defecto cada 12,5 mm */

/* Ancho de un carácter en milésimas de twip. */
static int ancho_car(int st, unsigned char c)
{
    const estilo_t *e = &D.est[st];
    return pdfw_largura_char(e->famid, e->est & 3, c) * e->tam * 20;
}
static int tam_tw(int st) { return D.est[st].tam * 20; }

static void disp_liberar(disp_t *d) { libera(d->l); libera(d->tw); libera(d->tb); libera(d->sb); memset(d, 0, sizeof *d); }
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
static bool disp_tab(disp_t *d, int w, int rell)
{
    if (d->ntw >= d->captw) {
        int nc = d->captw ? d->captw * 2 : 64;
        tabw_t *nt = realoca(d->tw, sizeof(tabw_t) * (size_t)nc);
        if (!nt) return false;
        d->tw = nt; d->captw = nc;
    }
    d->tw[d->ntw].w = w; d->tw[d->ntw].rell = (uint8_t)rell; d->ntw++;
    return true;
}

/* Texto de la viñeta o del número (cnt = 1, 2, 3...). Disco, círculo y cuadrado se dibujan como formas: texto vacío. */
static void num_romano(char *o, int v, bool may)
{
    static const int val[] = { 1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1 };
    static const char *const rm[] = { "m", "cm", "d", "cd", "c", "xc", "l", "xl", "x", "ix", "v", "iv", "i" };
    int k = 0;
    for (int i = 0; i < 13 && v > 0 && k < 6; i++) while (v >= val[i] && k < 6) {
        for (const char *q = rm[i]; *q && k < 6; q++) o[k++] = may ? (char)(*q - 32) : *q;
        v -= val[i];
    }
    o[k] = 0;
}
static void lista_marca(char *o, int lista, int cnt)
{
    char n[8];
    o[0] = 0;
    switch (lista) {
    case LI_GUION: copia_texto(o, "-", 8); break;
    case LI_FLECHA: copia_texto(o, "\xBB", 8); break;
    case LI_NUM: formatar_texto(o, 8, "%d.", cnt); break;
    case LI_NUMPAR: formatar_texto(o, 8, "%d)", cnt); break;
    case LI_ALFA: o[0] = (char)('a' + (cnt - 1) % 26); o[1] = ')'; o[2] = 0; break;
    case LI_ALFA_M: o[0] = (char)('A' + (cnt - 1) % 26); o[1] = '.'; o[2] = 0; break;
    case LI_ROMANO: num_romano(n, cnt, false); formatar_texto(o, 8, "%s.", n); break;
    case LI_ROMANO_M: num_romano(n, cnt, true); formatar_texto(o, 8, "%s.", n); break;
    default: break;
    }
}
static bool lista_numerada(int l) { return l >= LI_NUM; }

/* Ancho (twips) del tabulador que está en t[i], estando el texto en curx (twips, desde el borde de la columna). */
static int tab_ancho(const par_t *p, int curx, const char *t, const uint8_t *s, int i, int fin, int *rell)
{
    const tab_t *ts = NULL;
    for (int k = 0; k < p->ntab; k++) if (dmm_tw(p->tab[k].pos) > curx) { ts = &p->tab[k]; break; }
    int stop, tipo = TAB_IZQ;
    *rell = 0;
    if (ts) { stop = dmm_tw(ts->pos); tipo = ts->tipo; *rell = ts->rell; }
    else {
        int def = dmm_tw(TAB_DEFECTO), base = p->ntab ? dmm_tw(p->tab[p->ntab - 1].pos) : 0;
        if (base < curx) base = curx;
        stop = (base / def + 1) * def;
    }
    int w = stop - curx;
    if (tipo != TAB_IZQ) {
        long sw = 0;                                       /* lo que viene tras el tabulador, hasta el siguiente */
        for (int q = i + 1; q < fin && t[q] != '\t'; q++) {
            if (tipo == TAB_DEC && (t[q] == '.' || t[q] == ',')) break;
            sw += ancho_car(s[q], (unsigned char)t[q]);
        }
        int sx = (int)(sw / 1000);
        w = tipo == TAB_CEN ? w - sx / 2 : w - sx;
        if (w < 0) w = 0;
    }
    return w;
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
    int pos = 0, pi = 0;
    int cnt[4] = { 0, 0, 0, 0 }, tipo[4] = { 0, 0, 0, 0 };
    bool prev_lista = false;
    bool agotado = false;
    while (pos <= n && !agotado) {
        int pf = pos;
        while (pf < n && t[pf] != '\n') pf++;
        const par_t *pr = par_ver(h, pi);
        int al = pr->alin1 ? pr->alin1 - 1 : h->alin;
        int inter = pr->inter ? pr->inter : (h->inter > 0 ? h->inter : 100);
        int izq = dmm_tw(pr->sangi), der = dmm_tw(pr->sangd), lx_prim, lx_resto, mk_x = 0;
        bool lis = pr->lista != LI_NADA;
        char mk[8];
        mk[0] = 0;
        if (lis) {
            izq += LISTA_IND * (pr->nivel + 1);
            lx_prim = lx_resto = izq; mk_x = izq - LISTA_IND + dmm_tw(pr->sang1);
            if (!prev_lista) { memset(cnt, 0, sizeof cnt); memset(tipo, 0, sizeof tipo); }
            int nv = pr->nivel & 3;
            if (tipo[nv] != pr->lista) { cnt[nv] = 0; tipo[nv] = pr->lista; }      /* otra clase de lista en el mismo nivel: empieza de nuevo */
            for (int q = nv + 1; q < 4; q++) { cnt[q] = 0; tipo[q] = 0; }
            if (lista_numerada(pr->lista)) { cnt[nv]++; lista_marca(mk, pr->lista, cnt[nv]); }
            else lista_marca(mk, pr->lista, 0);
        } else { lx_resto = izq; lx_prim = izq + dmm_tw(pr->sang1); }
        prev_lista = lis;
        if (lx_prim < 0) lx_prim = 0;
        if (lx_resto < 0) lx_resto = 0;
        int mkst = pf > pos ? s[pos] : (pos > 0 && pos <= n ? s[pos - 1] : (n > 0 ? s[0] : 0));
        if (cy > 0 && pr->antes) cy += dmm_tw(pr->antes);
        int li = pos;
        bool primera = true, prim_lin = true;
        while (primera || li < pf) {
            primera = false;
            int lx = prim_lin ? lx_prim : lx_resto;
            int lw = cw - lx - der;
            if (lw < 200) lw = 200;
            /* mide una línea: el mayor tramo que cabe en lw */
            long w = 0, w_sp = 0;                                   /* ancho hasta aquí y hasta el último espacio (sin él) */
            int i = li, ult_sp = -1, maxtam = 0, tam_sp = 0, nsp = 0, nsp_sp = 0;
            int fin = pf, sig = pf;
            for (; i < pf; i++) {
                int st = s[i];
                int cwid, rl;
                if (t[i] == '\t') cwid = tab_ancho(pr, lx + (int)(w / 1000), t, s, i, pf, &rl) * 1000;
                else cwid = ancho_car(st, (unsigned char)t[i]);
                if (tam_tw(st) > maxtam) maxtam = tam_tw(st);
                if (w + cwid > (long)lw * 1000 && i > li) {
                    if (ult_sp >= 0) { fin = ult_sp; sig = ult_sp + 1; while (sig < pf && t[sig] == ' ') sig++; w = w_sp; maxtam = tam_sp > maxtam ? tam_sp : maxtam; nsp = nsp_sp; }
                    else { fin = i; sig = i; }
                    break;
                }
                if (t[i] == ' ') { ult_sp = i; w_sp = w; tam_sp = maxtam; nsp_sp = nsp; nsp++; }
                w += cwid;
            }
            if (i >= pf) { fin = pf; sig = pf; }
            /* recalcula el cuerpo mayor, el ancho exacto de [li, fin) y los tabuladores */
            long wl = 0; int mt = 0, sp = 0, ntab = 0;
            for (int q = li; q < fin; q++) {
                int st = s[q];
                if (t[q] == '\t') { int rl; wl += (long)tab_ancho(pr, lx + (int)(wl / 1000), t, s, q, pf, &rl) * 1000; ntab++; }
                else wl += ancho_car(st, (unsigned char)t[q]);
                if (tam_tw(st) > mt) mt = tam_tw(st);
                if (t[q] == ' ') sp++;
            }
            while (fin > li && t[fin - 1] == ' ') { fin--; wl -= ancho_car(s[fin], ' '); sp--; }
            if (mt == 0) mt = tam_tw(pf < n ? s[pf] : (n > 0 ? s[n - 1] : 0));
            if (mt == 0) mt = 240;
            int lh = mt * ALTO_PCT / 100 * inter / 100;
            int asc = mt * ASC_PCT / 100 + (lh - mt * ALTO_PCT / 100) / 2;
            while (cy + lh > H) {                                   /* no cabe: siguiente columna o cuadro */
                if (col + 1 < ncol) { col++; cy = 0; }
                else if (fi + 1 < nfr) { fi++; REGION(fi); }
                else { agotado = true; break; }
            }
            if (agotado) break;
            linea_t L;
            memset(&L, 0, sizeof L);
            L.ini = li; L.fin = fin; L.fid = fr[fi]->id; L.h = lh; L.asc = asc;
            L.w = (int)((wl + 500) / 1000);
            L.y = cy + asc;
            L.fin_par = sig >= pf;
            L.tab0 = d->ntw; L.ntab = ntab;
            if (ntab) {                                              /* anchos definitivos de los tabuladores de la línea */
                long ww = 0;
                for (int q = li; q < fin; q++) {
                    if (t[q] == '\t') { int rl; int tw = tab_ancho(pr, lx + (int)(ww / 1000), t, s, q, pf, &rl); disp_tab(d, tw, rl); ww += (long)tw * 1000; }
                    else ww += ancho_car(s[q], (unsigned char)t[q]);
                }
            }
            int x0 = m + col * (cw + gap) + lx;
            int sobra = lw - L.w;
            if (al == AL_CEN) x0 += sobra / 2;
            else if (al == AL_DER) x0 += sobra;
            else if (al == AL_JUST && !L.fin_par && sp > 0 && sobra > 0 && ntab == 0) L.extra = sobra / sp;
            L.x = x0; L.y += m;
            if (lis && prim_lin) {
                L.lista = pr->lista; L.mx = m + col * (cw + gap) + mk_x; L.mkst = mkst;
                copia_texto(L.mk, mk, sizeof L.mk);
            }
            if (!disp_linea(d, &L)) { agotado = true; break; }
            cy += lh;
            prim_lin = false;
            li = sig;
            if (li >= pf) break;
        }
        if (agotado) break;
        if (pr->desp) cy += dmm_tw(pr->desp);
        pos = pf + 1; pi++;
        if (pf >= n) break;
    }
    if (agotado) d->desborda = true;
#undef REGION
}

/* x (milésimas de twip, desde l->x) del carácter off de la línea l; con tabuladores y espacios justificados. */
static long lin_x(const disp_t *d, const linea_t *l, int off)
{
    long w = 0;
    int ti = l->tab0, stop = off < l->ini ? l->ini : off > l->fin ? l->fin : off;
    for (int i = l->ini; i < stop; i++) {
        if (d->t[i] == '\t') w += (long)d->tw[ti++].w * 1000;
        else w += ancho_car(d->s[i], (unsigned char)d->t[i]) + (d->t[i] == ' ' ? (long)l->extra * 1000 : 0);
    }
    return w;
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
    long w = lin_x(d, mejor, off);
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
    int i = mejor->ini, ti = mejor->tab0;
    for (; i < mejor->fin; i++) {
        int cw = d->t[i] == '\t' ? d->tw[ti].w * 1000 : ancho_car(d->s[i], (unsigned char)d->t[i]) + (d->t[i] == ' ' ? mejor->extra * 1000 : 0);
        if (mejor->x + (int)((w + cw / 2) / 1000) > x) break;
        w += cw;
        if (d->t[i] == '\t') ti++;
    }
    return i;
}
static const linea_t *lay_linea_de(const disp_t *d, int off)
{
    for (int i = 0; i < d->n; i++) if (off >= d->l[i].ini && off <= d->l[i].fin) return &d->l[i];
    return d->n ? &d->l[d->n - 1] : NULL;
}

#endif
