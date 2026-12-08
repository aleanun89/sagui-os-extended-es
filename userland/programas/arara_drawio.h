// SPDX-License-Identifier: GPL-3.0-or-later
/* arara_drawio.h - importar y exportar `.drawio` (XML de diagrams.net) y leer `.vsdx` sencillos (D539).
 *
 * Importar: el XML sin comprimir (`<mxfile><diagram><mxGraphModel>`) y el comprimido (el texto de <diagram> en base64 + deflate +
 * codificación de URL), con figuras básicas, texto, relleno y línea, conectores con sus puntos y etiquetas, capas y páginas. Lo que no tiene
 * equivalente en Arara pasa a ser un rectángulo con un aviso en el texto (y cuenta en «avisos»).
 * Exportar: lo mismo en sentido contrario; el estilo lleva además claves `arara*` que diagrams.net conserva y que permiten recuperar el tipo
 * exacto de las figuras al volver a abrir el archivo en Arara.
 * Todo en enteros. El analizador XML es propio y pequeño (elementos, atributos, texto, entidades; sin DTD ni espacios de nombres). */
#ifndef ARARA_DRAWIO_H
#define ARARA_DRAWIO_H

/* ------------------------------------------------------------ texto: UTF-8, Latin-1 y entidades */

/* ¿Contiene s la cadena sub? */
static const char *en_texto(const char *s, const char *sub)
{
    size_t n = tam_texto(sub);
    for (; *s; s++) if (comeca_com(s, sub)) return s;
    return n == 0 ? s : NULL;
}

/* UTF-8 -> Latin-1 (lo que no cabe, aproximado o '?'). Devuelve la longitud. */
static int utf8_a_latin1(const char *s, char *d, int max)
{
    int n = 0;
    while (*s && n < max - 1) {
        unsigned char c = (unsigned char)*s++;
        int ch = c;
        if (c >= 0xC0 && c < 0xE0 && ((unsigned char)*s & 0xC0) == 0x80) { ch = ((c & 0x1F) << 6) | ((unsigned char)*s++ & 0x3F); }
        else if (c >= 0xE0) {
            int extra = c >= 0xF0 ? 3 : 2, cp = c >= 0xF0 ? (c & 7) : (c & 15);
            while (extra-- > 0 && ((unsigned char)*s & 0xC0) == 0x80) cp = (cp << 6) | ((unsigned char)*s++ & 0x3F);
            ch = cp;
        } else if (c >= 0x80) ch = '?';
        if (ch > 0xFF) {
            const char *rep = "?";
            if (ch == 0x2013 || ch == 0x2014 || ch == 0x2212) rep = "-";
            else if (ch == 0x2018 || ch == 0x2019) rep = "'";
            else if (ch == 0x201C || ch == 0x201D) rep = "\"";
            else if (ch == 0x2026) rep = "...";
            else if (ch == 0x2022) rep = "*";
            else if (ch == 0x20AC) rep = "EUR";
            for (; *rep && n < max - 1; rep++) d[n++] = *rep;
            continue;
        }
        d[n++] = (char)ch;
    }
    d[n] = 0;
    return n;
}

/* ------------------------------------------------------------ analizador XML */

typedef struct { int nombre, a0, na, hijo, sig, texto; } xn_t;     /* desplazamientos en el pozo; a0/na: atributos en x->at */
typedef struct { int k, v; } xat_t;
typedef struct {
    char *pozo; int np, cpozo;
    xn_t *n; int nn, cn;
    xat_t *at; int nat, cat;
    const char *s; int i, prof;
    bool err;
} xml_t;

static int x_pozo(xml_t *x, const char *t, int n)
{
    if (x->np + n + 1 > x->cpozo) {
        int nc = x->cpozo ? x->cpozo * 2 : 8192;
        while (nc < x->np + n + 1) nc *= 2;
        char *np = realoca(x->pozo, (size_t)nc);
        if (!np) { x->err = true; return 0; }
        x->pozo = np; x->cpozo = nc;
    }
    memcpy(x->pozo + x->np, t, (size_t)n);
    x->pozo[x->np + n] = 0;
    int r = x->np;
    x->np += n + 1;
    return r;
}
static int x_nodo(xml_t *x, int nombre)
{
    if (x->nn >= x->cn) {
        int nc = x->cn ? x->cn * 2 : 512;
        xn_t *nn = realoca(x->n, sizeof(xn_t) * (size_t)nc);
        if (!nn) { x->err = true; return 0; }
        x->n = nn; x->cn = nc;
    }
    xn_t *q = &x->n[x->nn];
    q->nombre = nombre; q->a0 = x->nat; q->na = 0; q->hijo = -1; q->sig = -1; q->texto = -1;
    return x->nn++;
}
static int x_atributo(xml_t *x, int k, int v)
{
    if (x->nat >= x->cat) {
        int nc = x->cat ? x->cat * 2 : 1024;
        xat_t *na = realoca(x->at, sizeof(xat_t) * (size_t)nc);
        if (!na) { x->err = true; return 0; }
        x->at = na; x->cat = nc;
    }
    x->at[x->nat].k = k; x->at[x->nat].v = v;
    return x->nat++;
}

/* Escribe en d (UTF-8) el carácter cp. */
static int utf8_poner(char *d, int cp)
{
    if (cp < 0x80) { d[0] = (char)cp; return 1; }
    if (cp < 0x800) { d[0] = (char)(0xC0 | (cp >> 6)); d[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp < 0x10000) { d[0] = (char)(0xE0 | (cp >> 12)); d[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); d[2] = (char)(0x80 | (cp & 0x3F)); return 3; }
    d[0] = (char)(0xF0 | (cp >> 18)); d[1] = (char)(0x80 | ((cp >> 12) & 0x3F)); d[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); d[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

/* Copia s[0..n) decodificando las entidades; el resultado va al pozo. */
static int x_texto(xml_t *x, const char *s, int n)
{
    char *t = aloca((size_t)n * 4 + 8);
    if (!t) { x->err = true; return 0; }
    int m = 0;
    for (int i = 0; i < n; i++) {
        if (s[i] != '&') { t[m++] = s[i]; continue; }
        int j = i + 1;
        while (j < n && j - i < 10 && s[j] != ';') j++;
        if (j >= n || s[j] != ';') { t[m++] = '&'; continue; }
        int L = j - i - 1;
        const char *e = s + i + 1;
        int cp = -1;
        if (L == 2 && e[0] == 'l' && e[1] == 't') cp = '<';
        else if (L == 2 && e[0] == 'g' && e[1] == 't') cp = '>';
        else if (L == 3 && comeca_com(e, "amp")) cp = '&';
        else if (L == 4 && comeca_com(e, "quot")) cp = '"';
        else if (L == 4 && comeca_com(e, "apos")) cp = '\'';
        else if (L == 4 && comeca_com(e, "nbsp")) cp = 0xA0;
        else if (L >= 2 && e[0] == '#') {
            int v = 0, k = 1;
            bool hex = e[1] == 'x' || e[1] == 'X';
            if (hex) k = 2;
            for (; k < L; k++) { int h = hex ? j_hex(e[k]) : (e[k] >= '0' && e[k] <= '9' ? e[k] - '0' : -1); if (h < 0) { v = -1; break; } v = v * (hex ? 16 : 10) + h; if (v > 0x10FFFF) { v = -1; break; } }
            cp = v;
        }
        if (cp < 0) { t[m++] = '&'; continue; }
        m += utf8_poner(t + m, cp);
        i = j;
    }
    int r = x_pozo(x, t, m);
    libera(t);
    return r;
}

static void x_blancos(xml_t *x) { while (x->s[x->i] == ' ' || x->s[x->i] == '\n' || x->s[x->i] == '\r' || x->s[x->i] == '\t') x->i++; }
static bool x_nombre_car(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == ':' || c == '.'; }

/* Un elemento (el '<' ya está leído). Devuelve su nodo. */
static int x_elemento(xml_t *x)
{
    if (x->err || x->prof > 48) { x->err = true; return 0; }
    int ini = x->i;
    while (x_nombre_car(x->s[x->i])) x->i++;
    if (x->i == ini) { x->err = true; return 0; }
    int me = x_nodo(x, x_pozo(x, x->s + ini, x->i - ini));
    if (x->err) return 0;
    for (;;) {
        x_blancos(x);
        char c = x->s[x->i];
        if (c == '/' && x->s[x->i + 1] == '>') { x->i += 2; return me; }
        if (c == '>') { x->i++; break; }
        if (!c) { x->err = true; return me; }
        int k0 = x->i;
        while (x_nombre_car(x->s[x->i])) x->i++;
        if (x->i == k0) { x->err = true; return me; }
        int k = x_pozo(x, x->s + k0, x->i - k0);
        x_blancos(x);
        if (x->s[x->i] != '=') { x->err = true; return me; }
        x->i++;
        x_blancos(x);
        char q = x->s[x->i];
        if (q != '"' && q != '\'') { x->err = true; return me; }
        x->i++;
        int v0 = x->i;
        while (x->s[x->i] && x->s[x->i] != q) x->i++;
        if (!x->s[x->i]) { x->err = true; return me; }
        int v = x_texto(x, x->s + v0, x->i - v0);
        x->i++;
        x_atributo(x, k, v);
        x->n[me].na++;
        if (x->err) return me;
    }
    /* contenido */
    x->prof++;
    int ult = -1, t0 = x->i;
    char *acum = NULL;                                           /* el texto del elemento: todos los trozos (también los que van tras un hijo) */
    int na = 0, ca = 0;
#define X_ACUM(ptr, len) do { \
        if ((len) > 0 && na + (len) + 1 > ca) { int nc2 = ca ? ca * 2 : 256; while (nc2 < na + (len) + 1) nc2 *= 2; char *q2 = realoca(acum, (size_t)nc2); if (!q2) x->err = true; else { acum = q2; ca = nc2; } } \
        if ((len) > 0 && !x->err) { memcpy(acum + na, (ptr), (size_t)(len)); na += (len); acum[na] = 0; } } while (0)
    for (;;) {
        if (!x->s[x->i]) { x->err = true; break; }
        if (x->s[x->i] != '<') { x->i++; continue; }
        if (x->i > t0) {
            int off = x_texto(x, x->s + t0, x->i - t0);
            if (!x->err) { int ln = (int)tam_texto(x->pozo + off); X_ACUM(x->pozo + off, ln); }
        }
        if (x->s[x->i + 1] == '/') {
            while (x->s[x->i] && x->s[x->i] != '>') x->i++;
            if (x->s[x->i]) x->i++;
            break;
        }
        if (comeca_com(x->s + x->i, "<!--")) { const char *f = x->s + x->i + 4; while (*f && !comeca_com(f, "-->")) f++; x->i = (int)(f - x->s) + (*f ? 3 : 0); t0 = x->i; continue; }
        if (comeca_com(x->s + x->i, "<![CDATA[")) {
            const char *f = x->s + x->i + 9;
            const char *g = f;
            while (*g && !comeca_com(g, "]]>")) g++;
            X_ACUM(f, (int)(g - f));
            x->i = (int)(g - x->s) + (*g ? 3 : 0); t0 = x->i;
            continue;
        }
        if (x->s[x->i + 1] == '?' || x->s[x->i + 1] == '!') { while (x->s[x->i] && x->s[x->i] != '>') x->i++; if (x->s[x->i]) x->i++; t0 = x->i; continue; }
        x->i++;
        int h = x_elemento(x);
        if (x->err) break;
        if (ult < 0) x->n[me].hijo = h; else x->n[ult].sig = h;
        ult = h;
        t0 = x->i;
    }
#undef X_ACUM
    if (acum && !x->err) {                                        /* sin los blancos de los extremos */
        int a = 0, b = na;
        while (a < b && (acum[a] == ' ' || acum[a] == '\n' || acum[a] == '\r' || acum[a] == '\t')) a++;
        while (b > a && (acum[b - 1] == ' ' || acum[b - 1] == '\n' || acum[b - 1] == '\r' || acum[b - 1] == '\t')) b--;
        if (b > a) x->n[me].texto = x_pozo(x, acum + a, b - a);
    }
    libera(acum);
    x->prof--;
    return me;
}

/* Analiza un documento; devuelve el nodo raíz o -1. Pasa por alto la cabecera <?xml?>, los comentarios y el DOCTYPE. */
static int x_analizar(xml_t *x, const char *texto)
{
    memset(x, 0, sizeof *x);
    x->s = texto;
    for (;;) {
        x_blancos(x);
        if (x->s[x->i] != '<') { x->err = true; return -1; }
        if (x->s[x->i + 1] == '?' || x->s[x->i + 1] == '!') {
            if (comeca_com(x->s + x->i, "<!--")) { const char *f = x->s + x->i + 4; while (*f && !comeca_com(f, "-->")) f++; x->i = (int)(f - x->s) + (*f ? 3 : 0); continue; }
            while (x->s[x->i] && x->s[x->i] != '>') x->i++;
            if (x->s[x->i]) x->i++;
            continue;
        }
        break;
    }
    x->i++;
    int r = x_elemento(x);
    return x->err ? -1 : r;
}
static void x_liberar(xml_t *x) { libera(x->pozo); libera(x->n); libera(x->at); memset(x, 0, sizeof *x); }

static const char *x_nombre(const xml_t *x, int nodo) { return x->pozo + x->n[nodo].nombre; }
static const char *x_attr(const xml_t *x, int nodo, const char *clave)
{
    for (int k = 0; k < x->n[nodo].na; k++) { const xat_t *a = &x->at[x->n[nodo].a0 + k]; if (compara_texto(x->pozo + a->k, clave) == 0) return x->pozo + a->v; }
    return NULL;
}
static int x_hijo_llamado(const xml_t *x, int nodo, const char *nombre)
{
    for (int h = x->n[nodo].hijo; h >= 0; h = x->n[h].sig) if (compara_texto(x_nombre(x, h), nombre) == 0) return h;
    return -1;
}

/* ------------------------------------------------------------ base64, URL y compresión de diagrams.net */

static int b64_valor(int c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    return c == '+' ? 62 : c == '/' ? 63 : -1;
}
/* Devuelve los bytes escritos en d (que tiene n*3/4+4 bytes). */
static int b64_a_bytes(const char *s, uint8_t *d)
{
    int acc = 0, bits = 0, n = 0;
    for (; *s; s++) {
        int v = b64_valor((unsigned char)*s);
        if (v < 0) continue;
        acc = (acc << 6) | v; bits += 6;
        if (bits >= 8) { bits -= 8; d[n++] = (uint8_t)((acc >> bits) & 255); }
    }
    return n;
}
static void buf_b64(buf_t *b, const uint8_t *d, int n)
{
    static const char T[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    for (int i = 0; i < n; i += 3) {
        int v = d[i] << 16 | (i + 1 < n ? d[i + 1] << 8 : 0) | (i + 2 < n ? d[i + 2] : 0);
        char q[4] = { T[(v >> 18) & 63], T[(v >> 12) & 63], i + 1 < n ? T[(v >> 6) & 63] : '=', i + 2 < n ? T[v & 63] : '=' };
        buf_c(b, q, 4);
    }
}
/* encodeURIComponent al revés (y «+» queda como está). Devuelve la longitud. */
static int url_descodificar(char *s)
{
    int m = 0;
    for (int i = 0; s[i]; i++) {
        if (s[i] == '%' && j_hex(s[i + 1]) >= 0 && j_hex(s[i + 2]) >= 0) { s[m++] = (char)(j_hex(s[i + 1]) * 16 + j_hex(s[i + 2])); i += 2; }
        else s[m++] = s[i];
    }
    s[m] = 0;
    return m;
}
static void buf_url(buf_t *b, const char *s, int n)
{
    for (int i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '!' || c == '~' || c == '*' || c == '\'' || c == '(' || c == ')') buf_c(b, (const char *)&c, 1);
        else buf_f(b, "%%%02x", c);
    }
}

/* ------------------------------------------------------------ estilos de draw.io */

/* Valor de una clave en «k=v;k=v;flag;». Devuelve true si la clave está (con valor vacío si es una marca suelta). */
static bool st_valor(const char *st, const char *clave, char *v, int max)
{
    int lc = (int)tam_texto(clave);
    const char *p = st;
    while (*p) {
        const char *fin = p;
        while (*fin && *fin != ';') fin++;
        if ((int)(fin - p) >= lc && memcmp(p, clave, (size_t)lc) == 0 && (p[lc] == '=' || p + lc == fin)) {
            int m = 0;
            if (p[lc] == '=') for (const char *q = p + lc + 1; q < fin && m < max - 1; q++) v[m++] = *q;
            v[m] = 0;
            return true;
        }
        p = *fin ? fin + 1 : fin;
    }
    if (max > 0) v[0] = 0;
    return false;
}
static bool st_marca(const char *st, const char *clave) { char v[8]; return st_valor(st, clave, v, sizeof v); }
static bool st_es(const char *st, const char *clave, const char *valor) { char v[64]; return st_valor(st, clave, v, sizeof v) && compara_texto(v, valor) == 0; }

/* «#RRGGBB» (o «none»/«default»); devuelve false si no es un color. */
static bool color_dio(const char *s, uint32_t *c)
{
    if (!s || !s[0]) return false;
    if (compara_texto(s, "none") == 0) { *c = 0x00FFFFFF; return true; }
    if (s[0] != '#') return false;
    uint32_t v = 0;
    int n = (int)tam_texto(s) - 1;
    for (int i = 1; s[i]; i++) { int h = j_hex(s[i]); if (h < 0) return false; v = v * 16 + (uint32_t)h; }
    if (n == 3) { uint32_t r = (v >> 8) & 15, g = (v >> 4) & 15, b = v & 15; v = (r * 17 << 16) | (g * 17 << 8) | (b * 17); }
    else if (n != 6) return false;
    *c = 0xFF000000u | v;
    return true;
}
/* Número con decimales a entero (redondeado). */
static int num_entero(const char *s)
{
    if (!s) return 0;
    int neg = 0, v = 0;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') { if (v < 1000000) v = v * 10 + (*s - '0'); s++; }
    if (*s == '.' && s[1] >= '5' && s[1] <= '9') v++;
    return neg ? -v : v;
}
/* Número con decimales a milésimas. */
static int num_milesimas(const char *s)
{
    if (!s) return 0;
    int neg = 0, v = 0;
    if (*s == '-') { neg = 1; s++; }
    while (*s >= '0' && *s <= '9') { if (v < 1000000) v = v * 10 + (*s - '0'); s++; }
    v *= 1000;
    if (*s == '.') { s++; int f = 100; while (*s >= '0' && *s <= '9' && f > 0) { v += (*s - '0') * f; f /= 10; s++; } }
    return neg ? -v : v;
}

/* Quita las marcas HTML de un texto de draw.io: <br> y los bloques son saltos de línea, el resto desaparece. Salida en Latin-1. */
static void texto_dio(const char *u, bool html, char *d, int max)
{
    char *t = aloca((size_t)tam_texto(u) + 8);
    if (!t) { d[0] = 0; return; }
    int m = 0;
    for (const char *s = u; *s;) {
        if (html && *s == '<') {
            const char *f = s;
            while (*f && *f != '>') f++;
            bool salto = (comeca_com(s + 1, "br") || comeca_com(s + 1, "BR") || comeca_com(s + 1, "/p") || comeca_com(s + 1, "/div") || comeca_com(s + 1, "div") || comeca_com(s + 1, "p>") ) && m > 0 && t[m - 1] != '\n';
            if (salto) t[m++] = '\n';
            s = *f ? f + 1 : f;
            continue;
        }
        t[m++] = *s++;
    }
    while (m > 0 && t[m - 1] == '\n') m--;
    t[m] = 0;
    if (html) {                                                          /* entidades que quedaron tras quitar las marcas (&amp;nbsp; etc.) */
        int w = 0;
        for (int i = 0; i < m; i++) {
            if (t[i] == '&' && comeca_com(t + i + 1, "nbsp;")) { t[w++] = ' '; i += 5; }
            else if (t[i] == '&' && comeca_com(t + i + 1, "lt;")) { t[w++] = '<'; i += 3; }
            else if (t[i] == '&' && comeca_com(t + i + 1, "gt;")) { t[w++] = '>'; i += 3; }
            else if (t[i] == '&' && comeca_com(t + i + 1, "amp;")) { t[w++] = '&'; i += 4; }
            else t[w++] = t[i];
        }
        t[w] = 0;
    }
    utf8_a_latin1(t, d, max);
    libera(t);
}

/* ------------------------------------------------------------ importar */

#define DC_MAX 720
#define ID_L 48
typedef struct {
    char id[ID_L], parent[ID_L], source[ID_L], target[ID_L];
    char style[512], value[200];
    bool vertex, edge, visible;
    int x, y, w, h, nrel;                     /* geometría; nrel = x relativa de la etiqueta de una arista (milésimas) */
    int npt, pt[MAX_WP][2];
    bool sp, tp; int spx, spy, tpx, tpy;
    int fig, capa;                            /* resultado: id de la figura creada, capa */
    bool listo;
} dcel_t;

/* Los identificadores que escribe Arara («f12», «c7») se conservan al volver a abrir el archivo, para que la ida y vuelta sea exacta. */
static int id_de_arara(const pag_t *p, const char *id, char prefijo)
{
    if (id[0] != prefijo || !id[1]) return 0;
    int v = 0;
    for (int i = 1; id[i]; i++) { if (id[i] < '0' || id[i] > '9' || v > 90000) return 0; v = v * 10 + (id[i] - '0'); }
    if (v < 1 || fig_idx(p, v) >= 0 || con_idx(p, v) >= 0) return 0;
    return v;
}

static int dc_buscar(const dcel_t *c, int n, const char *id)
{
    if (!id || !id[0]) return -1;
    for (int i = 0; i < n; i++) if (compara_texto(c[i].id, id) == 0) return i;
    return -1;
}

static int tipo_de_estilo(const char *st, int *aviso, char *forma)
{
    char v[96];
    *aviso = 0; forma[0] = 0;
    if (st_valor(st, "araraTipo", v, sizeof v)) { int t = tipo_por_clave(v); if (t >= 0) return t; }
    st_valor(st, "shape", forma, 64);
    if (st_marca(st, "ellipse") && !st_marca(st, "shape")) return T_ELIPSE;
    if (st_es(st, "shape", "ellipse")) return T_ELIPSE;
    if (st_marca(st, "rhombus") || st_es(st, "shape", "rhombus") || en_texto(forma, "decision")) return T_ROMBO;
    if (st_marca(st, "triangle") || st_es(st, "shape", "triangle")) return T_TRIANGULO;
    if (st_marca(st, "text")) return T_TEXTO;
    if (!forma[0]) {
        if (st_marca(st, "image") || st_valor(st, "image", v, sizeof v)) { *aviso = 1; copia_texto(forma, "imagen", 64); return T_RECT; }
        if (st_marca(st, "swimlane")) { *aviso = 1; copia_texto(forma, "swimlane", 64); return T_RECT; }
        if (st_es(st, "rounded", "1")) return T_REDOND;
        return T_RECT;
    }
    if (en_texto(forma, "cylinder") || en_texto(forma, "database")) return T_BD;
    if (compara_texto(forma, "document") == 0 || en_texto(forma, "flowchart.document")) return T_DOCUMENTO;
    if (compara_texto(forma, "parallelogram") == 0 || en_texto(forma, "flowchart.data") || en_texto(forma, "flowchart.display")) return T_ES;
    if (compara_texto(forma, "process") == 0 || en_texto(forma, "flowchart.process")) return T_PROCESO;
    if (compara_texto(forma, "cloud") == 0) return T_NUBE;
    if (en_texto(forma, "terminator") || en_texto(forma, "start")) return T_INICIO;
    if (compara_texto(forma, "rectangle") == 0 || compara_texto(forma, "mxgraph.basic.rect") == 0) return st_es(st, "rounded", "1") ? T_REDOND : T_RECT;
    *aviso = 1;
    return T_RECT;
}

static int punto_de_estilo(const char *st, const char *kx, const char *ky)
{
    char vx[16], vy[16];
    if (!st_valor(st, kx, vx, sizeof vx) || !st_valor(st, ky, vy, sizeof vy)) return -1;
    int rx = num_milesimas(vx), ry = num_milesimas(vy);
    if (iabs(rx - 500) > iabs(ry - 500)) return rx > 500 ? 1 : 3;
    return ry > 500 ? 2 : 0;
}

/* Lee las celdas de un <mxGraphModel> (nodo) y rellena la página. Devuelve false si no cabe nada. */
static bool drawio_pagina(const xml_t *x, int modelo, pag_t *p, int *avisos)
{
    int raiz = x_hijo_llamado(x, modelo, "root");
    if (raiz < 0) return false;
    dcel_t *c = aloca_zerado(sizeof(dcel_t) * DC_MAX);
    if (!c) return false;
    int nc = 0;
    for (int h = x->n[raiz].hijo; h >= 0 && nc < DC_MAX; h = x->n[h].sig) {
        const char *nm = x_nombre(x, h);
        int cel = h;
        const char *envoltorio_id = NULL, *etiqueta = NULL;
        if (compara_texto(nm, "object") == 0 || compara_texto(nm, "UserObject") == 0 || compara_texto(nm, "XmlObject") == 0) {
            cel = x_hijo_llamado(x, h, "mxCell");
            envoltorio_id = x_attr(x, h, "id");
            etiqueta = x_attr(x, h, "label");
            if (!etiqueta) etiqueta = x_attr(x, h, "value");
            if (cel < 0) continue;
        } else if (compara_texto(nm, "mxCell") != 0) continue;
        dcel_t *d = &c[nc];
        const char *a;
        copia_texto(d->id, envoltorio_id ? envoltorio_id : (a = x_attr(x, cel, "id")) ? a : "", ID_L);
        copia_texto(d->parent, (a = x_attr(x, cel, "parent")) ? a : "", ID_L);
        copia_texto(d->source, (a = x_attr(x, cel, "source")) ? a : "", ID_L);
        copia_texto(d->target, (a = x_attr(x, cel, "target")) ? a : "", ID_L);
        copia_texto(d->style, (a = x_attr(x, cel, "style")) ? a : "", sizeof d->style);
        a = etiqueta ? etiqueta : x_attr(x, cel, "value");
        bool html = st_es(d->style, "html", "1") || (a && acha_char(a, '<'));
        texto_dio(a ? a : "", html, d->value, sizeof d->value);
        d->vertex = (a = x_attr(x, cel, "vertex")) && a[0] == '1';
        d->edge = (a = x_attr(x, cel, "edge")) && a[0] == '1';
        d->visible = !((a = x_attr(x, cel, "visible")) && a[0] == '0');
        int g = x_hijo_llamado(x, cel, "mxGeometry");
        if (g >= 0) {
            d->x = num_entero(x_attr(x, g, "x")); d->y = num_entero(x_attr(x, g, "y"));
            d->w = num_entero(x_attr(x, g, "width")); d->h = num_entero(x_attr(x, g, "height"));
            d->nrel = num_milesimas(x_attr(x, g, "x"));
            for (int q = x->n[g].hijo; q >= 0; q = x->n[q].sig) {
                const char *as = x_attr(x, q, "as");
                if (compara_texto(x_nombre(x, q), "mxPoint") == 0 && as) {
                    if (compara_texto(as, "sourcePoint") == 0) { d->sp = true; d->spx = num_entero(x_attr(x, q, "x")); d->spy = num_entero(x_attr(x, q, "y")); }
                    else if (compara_texto(as, "targetPoint") == 0) { d->tp = true; d->tpx = num_entero(x_attr(x, q, "x")); d->tpy = num_entero(x_attr(x, q, "y")); }
                } else if (compara_texto(x_nombre(x, q), "Array") == 0) {
                    for (int w = x->n[q].hijo; w >= 0; w = x->n[w].sig)
                        if (compara_texto(x_nombre(x, w), "mxPoint") == 0 && d->npt < MAX_WP) { d->pt[d->npt][0] = num_entero(x_attr(x, w, "x")); d->pt[d->npt][1] = num_entero(x_attr(x, w, "y")); d->npt++; }
                }
            }
        }
        d->fig = 0; d->capa = 0;
        nc++;
    }
    /* capas: las celdas que cuelgan de la raíz (id «0») */
    char raiz_id[ID_L] = "0";
    for (int i = 0; i < nc; i++) if (!c[i].parent[0] && !c[i].vertex && !c[i].edge) { copia_texto(raiz_id, c[i].id, ID_L); break; }
    int capa_de_celda[DC_MAX];
    p->ncapa = 0;
    for (int i = 0; i < nc; i++) {
        capa_de_celda[i] = -1;
        if (c[i].vertex || c[i].edge || compara_texto(c[i].parent, raiz_id) != 0 || compara_texto(c[i].id, raiz_id) == 0) continue;
        if (p->ncapa >= MAX_CAPA) { capa_de_celda[i] = MAX_CAPA - 1; continue; }
        capa_t *cp = &p->capa[p->ncapa];
        memset(cp, 0, sizeof *cp);
        if (c[i].value[0]) copia_texto(cp->nombre, c[i].value, sizeof cp->nombre); else formatar_texto(cp->nombre, sizeof cp->nombre, "%s %d", _("Capa"), p->ncapa + 1);
        cp->vis = c[i].visible;
        capa_de_celda[i] = p->ncapa++;
    }
    if (p->ncapa == 0) { p->ncapa = 1; copia_texto(p->capa[0].nombre, _("Capa 1"), sizeof p->capa[0].nombre); p->capa[0].vis = true; }
    /* figuras */
    int escala_x = 0;
    (void)escala_x;
    for (int i = 0; i < nc; i++) {
        dcel_t *d = &c[i];
        if (!d->vertex || p->nfig >= MAX_FIG) continue;
        if (compara_texto(d->style, "") != 0 && st_es(d->style, "edgeLabel", "1")) continue;
        if (en_texto(d->style, "edgeLabel")) continue;                          /* rótulo de conector: se atiende con las aristas */
        int ax = d->x, ay = d->y, capa = 0, prof = 0, pi = dc_buscar(c, nc, d->parent);
        while (pi >= 0 && prof++ < 8) {                                         /* dentro de un contenedor: coordenadas relativas */
            if (capa_de_celda[pi] >= 0) { capa = capa_de_celda[pi]; break; }
            if (c[pi].vertex) { ax += c[pi].x; ay += c[pi].y; }
            pi = dc_buscar(c, nc, c[pi].parent);
        }
        int aviso;
        char forma[64];
        int t = tipo_de_estilo(d->style, &aviso, forma);
        int fi = fig_nueva(p, t, ax, ay);
        if (fi < 0) continue;
        fig_t *f = &p->fig[fi];
        { int v = id_de_arara(p, d->id, 'f'); if (v) { f->id = v; if (v >= p->sig_id) p->sig_id = v + 1; } }
        f->l = limitar(d->w > 0 ? d->w : TIPOS[t].l, 8, 4000);
        f->a = limitar(d->h > 0 ? d->h : TIPOS[t].a, 8, 4000);
        f->capa = capa;
        f->relleno = 0xFFFFFFFF; f->linea = 0xFF000000; f->grosor = 1;
        if (t == T_TEXTO) { f->relleno = 0x00FFFFFF; f->linea = 0x00000000; }
        char v[96];
        uint32_t col;
        if (st_valor(d->style, "fillColor", v, sizeof v) && color_dio(v, &col)) f->relleno = col;
        else if (t != T_TEXTO && st_marca(d->style, "fillColor")) f->relleno = 0xFFFFFFFF;
        if (st_valor(d->style, "strokeColor", v, sizeof v) && color_dio(v, &col)) f->linea = col;
        if (st_valor(d->style, "strokeWidth", v, sizeof v)) f->grosor = limitar(num_entero(v), 1, 12);
        if (st_valor(d->style, "araraRelleno", v, sizeof v)) { uint32_t q = 0; for (int k = 0; v[k]; k++) q = q * 16 + (uint32_t)(j_hex(v[k]) < 0 ? 0 : j_hex(v[k])); f->relleno = q; }
        if (st_valor(d->style, "araraLinea", v, sizeof v)) { uint32_t q = 0; for (int k = 0; v[k]; k++) q = q * 16 + (uint32_t)(j_hex(v[k]) < 0 ? 0 : j_hex(v[k])); f->linea = q; }
        if (t == T_GAL && st_valor(d->style, "araraGal", v, sizeof v)) copia_texto(f->gal, v, sizeof f->gal);
        if (t == T_GAL && !f->gal[0]) f->tipo = T_RECT;
        if (st_valor(d->style, "araraGrupo", v, sizeof v)) f->grupo = num_entero(v);
        if (st_es(d->style, "araraBloq", "1")) f->bloq = true;
        copia_texto(f->texto, d->value, sizeof f->texto);
        if (aviso) {
            char t2[TXT_FIG];
            formatar_texto(t2, sizeof t2, "%s%s[%s %s]", f->texto, f->texto[0] ? "\n" : "", _("forma no admitida:"), forma[0] ? forma : "?");
            copia_texto(f->texto, t2, sizeof f->texto);
            f->relleno = 0xFFFFF4CC; f->linea = 0xFFC08000;
            (*avisos)++;
        }
        d->fig = f->id;
    }
    /* conectores */
    for (int i = 0; i < nc; i++) {
        dcel_t *d = &c[i];
        if (!d->edge || p->ncon >= MAX_CON) continue;
        con_t *k = &p->con[p->ncon];
        memset(k, 0, sizeof *k);
        k->id = p->sig_id++;
        { int v = id_de_arara(p, d->id, 'c'); if (v) { k->id = v; if (v >= p->sig_id) p->sig_id = v + 1; } }
        int si = dc_buscar(c, nc, d->source), ti = dc_buscar(c, nc, d->target);
        k->de = si >= 0 ? c[si].fig : 0; k->a = ti >= 0 ? c[ti].fig : 0;
        char v[96];
        bool ang = st_valor(d->style, "edgeStyle", v, sizeof v) && v[0];
        k->tipo = ang && compara_texto(v, "none") != 0 ? C_ANGULO : C_RECTO;
        k->linea = 0xFF000000; k->grosor = 1;
        uint32_t col;
        if (st_valor(d->style, "strokeColor", v, sizeof v) && color_dio(v, &col) && (col >> 24)) k->linea = col;
        if (st_valor(d->style, "strokeWidth", v, sizeof v)) k->grosor = limitar(num_entero(v), 1, 12);
        k->flecha_fin = !(st_valor(d->style, "endArrow", v, sizeof v) && (compara_texto(v, "none") == 0));
        k->flecha_ini = st_valor(d->style, "startArrow", v, sizeof v) && compara_texto(v, "none") != 0 && v[0];
        if (st_valor(d->style, "araraLinea", v, sizeof v)) { uint32_t q = 0; for (int w = 0; v[w]; w++) q = q * 16 + (uint32_t)(j_hex(v[w]) < 0 ? 0 : j_hex(v[w])); k->linea = q; }
        k->nwp = d->npt;
        for (int w = 0; w < d->npt; w++) { k->wp[w][0] = mundo(d->pt[w][0]); k->wp[w][1] = mundo(d->pt[w][1]); }
        int fa = k->de ? fig_idx(p, k->de) : -1, fb = k->a ? fig_idx(p, k->a) : -1;
        int pe = punto_de_estilo(d->style, "exitX", "exitY"), pn = punto_de_estilo(d->style, "entryX", "entryY");
        if (fa >= 0 && fb >= 0) {
            int dx = p->fig[fb].x + p->fig[fb].l / 2 - (p->fig[fa].x + p->fig[fa].l / 2), dy = p->fig[fb].y + p->fig[fb].a / 2 - (p->fig[fa].y + p->fig[fa].a / 2);
            k->pde = pe >= 0 ? pe : dir_hacia(dx, dy);
            k->pa = pn >= 0 ? pn : dir_hacia(-dx, -dy);
        } else {
            k->pde = pe >= 0 ? pe : 1; k->pa = pn >= 0 ? pn : 3;
        }
        if (fa < 0) { k->de = 0; k->x0 = mundo(d->sp ? d->spx : (d->npt ? d->pt[0][0] : 0)); k->y0 = mundo(d->sp ? d->spy : (d->npt ? d->pt[0][1] : 0)); }
        if (fb < 0) { k->a = 0; k->x1 = mundo(d->tp ? d->tpx : (d->npt ? d->pt[d->npt - 1][0] : 0)); k->y1 = mundo(d->tp ? d->tpy : (d->npt ? d->pt[d->npt - 1][1] : 0)); }
        copia_texto(k->etq, d->value, sizeof k->etq);
        int pi = dc_buscar(c, nc, d->parent);
        k->capa = pi >= 0 && capa_de_celda[pi] >= 0 ? capa_de_celda[pi] : (fa >= 0 ? p->fig[fa].capa : 0);
        for (int q = 0; q < nc; q++) {                                           /* rótulos que son hijos de la arista */
            if (!c[q].vertex || compara_texto(c[q].parent, d->id) != 0) continue;
            if (!k->etq[0]) copia_texto(k->etq, c[q].value, sizeof k->etq);
            k->etq_des = limitar(c[q].nrel / 20, -50, 50);
        }
        if (k->de && fig_idx(p, k->de) < 0) k->de = 0;
        p->ncon++;
    }
    /* grupos que traían las claves arara (los colores del grupo no viajan en el estilo: se rehacen) */
    for (int i = 0; i < p->nfig; i++) {
        int id = p->fig[i].grupo;
        if (!id || grupo_idx(p, id) >= 0 || p->ngru >= MAX_GRU) continue;
        grupo_t *g = &p->gru[p->ngru++];
        memset(g, 0, sizeof *g);
        g->id = id; formatar_texto(g->nombre, sizeof g->nombre, "%s %d", _("Grupo"), id);
        g->marco = true; g->relleno = 0x30DCEBFA; g->linea = 0xFF2F5F8F;
    }
    bool algo = p->nfig > 0 || p->ncon > 0;
    libera(c);
    return algo;
}

/* El texto de un <diagram> comprimido -> el XML del modelo (en un búfer nuevo). */
static char *drawio_descomprimir(const char *b64)
{
    int nb = (int)tam_texto(b64);
    uint8_t *bin = aloca((size_t)nb * 3 / 4 + 8);
    if (!bin) return NULL;
    int n = b64_a_bytes(b64, bin);
    int cap = 8 * 1024 * 1024;
    char *sal = aloca((size_t)cap + 8);
    if (!sal) { libera(bin); return NULL; }
    int m = inflar(bin, n, (uint8_t *)sal, cap);
    libera(bin);
    if (m <= 0) { libera(sal); return NULL; }
    sal[m] = 0;
    url_descodificar(sal);
    return sal;
}

/* Abre un .drawio (comprimido o no) y reemplaza el documento. 0 = bien; en error el documento anterior queda como estaba. */
static int arara_importar_drawio(const char *texto, int *avisos)
{
    xml_t x;
    int raiz = x_analizar(&x, texto);
    if (raiz < 0) { x_liberar(&x); return -1; }
    pag_t nuevo[MAX_PAG];
    int nn = 0, rc = 0;
    char *extra[MAX_PAG];
    memset(extra, 0, sizeof extra);
    *avisos = 0;
    const char *rn = x_nombre(&x, raiz);
    if (compara_texto(rn, "mxfile") == 0) {
        for (int d = x.n[raiz].hijo; d >= 0 && nn < MAX_PAG; d = x.n[d].sig) {
            if (compara_texto(x_nombre(&x, d), "diagram") != 0) continue;
            int modelo = x_hijo_llamado(&x, d, "mxGraphModel");
            xml_t x2;
            bool otro = false;
            if (modelo < 0 && x.n[d].texto >= 0) {                              /* comprimido */
                char *xml = drawio_descomprimir(x.pozo + x.n[d].texto);
                if (!xml) { rc = -3; break; }
                extra[nn] = xml;
                int r2 = x_analizar(&x2, xml);
                if (r2 < 0) { x_liberar(&x2); rc = -3; break; }
                otro = true;
                modelo = r2;
            }
            const xml_t *xx = otro ? &x2 : &x;
            const char *nombre = x_attr(&x, d, "name");
            if (!pag_iniciar(&nuevo[nn], nombre && nombre[0] ? "" : _("Página"))) { rc = -2; if (otro) x_liberar(&x2); break; }
            if (nombre && nombre[0]) { char t[32]; utf8_a_latin1(nombre, t, sizeof t); copia_texto(nuevo[nn].nombre, t, sizeof nuevo[nn].nombre); }
            if (modelo >= 0 && compara_texto(x_nombre(xx, modelo), "mxGraphModel") == 0) {
                drawio_pagina(xx, modelo, &nuevo[nn], avisos);
                const char *gr = x_attr(xx, modelo, "araraGrupos");
                if (gr) {                                                        /* estilo de los grupos: id:nombre:marco:relleno:linea; */
                    nuevo[nn].ngru = 0;
                    for (const char *s = gr; *s && nuevo[nn].ngru < MAX_GRU;) {
                        char campo[5][32];
                        for (int k = 0; k < 5; k++) { int j = 0; while (*s && *s != ':' && *s != ';' && j < 31) campo[k][j++] = *s++; campo[k][j] = 0; if (*s == ':') s++; }
                        while (*s && *s != ';') s++;
                        if (*s == ';') s++;
                        grupo_t *g = &nuevo[nn].gru[nuevo[nn].ngru++];
                        memset(g, 0, sizeof *g);
                        g->id = num_entero(campo[0]); copia_texto(g->nombre, campo[1], sizeof g->nombre); g->marco = campo[2][0] == '1';
                        uint32_t a = 0, b = 0;
                        for (int k = 0; campo[3][k]; k++) a = a * 16 + (uint32_t)(j_hex(campo[3][k]) < 0 ? 0 : j_hex(campo[3][k]));
                        for (int k = 0; campo[4][k]; k++) b = b * 16 + (uint32_t)(j_hex(campo[4][k]) < 0 ? 0 : j_hex(campo[4][k]));
                        g->relleno = a; g->linea = b;
                    }
                    grupos_limpiar(&nuevo[nn]);
                }
            }
            if (otro) x_liberar(&x2);
            nn++;
        }
    } else if (compara_texto(rn, "mxGraphModel") == 0) {
        if (pag_iniciar(&nuevo[0], _("Página 1"))) { drawio_pagina(&x, raiz, &nuevo[0], avisos); nn = 1; } else rc = -2;
    } else rc = -1;
    for (int i = 0; i < MAX_PAG; i++) libera(extra[i]);
    x_liberar(&x);
    if (rc == 0 && nn == 0) rc = -1;
    if (rc != 0) { for (int i = 0; i < nn; i++) pag_liberar(&nuevo[i]); return rc; }
    doc_vaciar();
    for (int i = 0; i < nn; i++) pag[i] = nuevo[i];
    npag = nn; cur = 0;
    return 0;
}

/* ------------------------------------------------------------ exportar */

static void buf_attr(buf_t *b, const char *s) { buf_cadena(b, s, false); }
static void buf_valor_html(buf_t *b, const char *s)       /* el texto de una figura como HTML de draw.io (los saltos son <br>) */
{
    for (; *s; s++) {
        if (*s == '\n') buf_s(b, "&lt;br&gt;");
        else { char t[2] = { *s, 0 }; buf_cadena(b, t, false); }
    }
}
static void buf_capa_id(buf_t *b, int k) { if (k == 0) buf_s(b, "1"); else buf_f(b, "capa%d", k); }
static void buf_col6(buf_t *b, uint32_t c) { if ((c >> 24) == 0) buf_s(b, "none"); else buf_f(b, "#%06x", c & 0xFFFFFF); }

static void drawio_estilo_fig(buf_t *b, const fig_t *f)
{
    switch (f->tipo) {
    case T_REDOND: case T_PERSONA: buf_s(b, "rounded=1;whiteSpace=wrap;html=1;arcSize=20;"); break;
    case T_ELIPSE: buf_s(b, "ellipse;whiteSpace=wrap;html=1;"); break;
    case T_ROMBO: case T_DECISION: buf_s(b, "rhombus;whiteSpace=wrap;html=1;"); break;
    case T_TRIANGULO: buf_s(b, "triangle;whiteSpace=wrap;html=1;"); break;
    case T_TEXTO: buf_s(b, "text;html=1;align=center;verticalAlign=middle;whiteSpace=wrap;"); break;
    case T_INICIO: buf_s(b, "rounded=1;whiteSpace=wrap;html=1;arcSize=50;"); break;
    case T_ES: buf_s(b, "shape=parallelogram;perimeter=parallelogramPerimeter;whiteSpace=wrap;html=1;fixedSize=1;"); break;
    case T_DOCUMENTO: buf_s(b, "shape=document;whiteSpace=wrap;html=1;boundedLbl=1;"); break;
    case T_BD: buf_s(b, "shape=cylinder3;whiteSpace=wrap;html=1;boundedLbl=1;backgroundOutline=1;size=15;"); break;
    case T_NUBE: buf_s(b, "ellipse;shape=cloud;whiteSpace=wrap;html=1;"); break;
    default: buf_s(b, "rounded=0;whiteSpace=wrap;html=1;"); break;
    }
    buf_s(b, "fillColor="); buf_col6(b, f->relleno);
    buf_s(b, ";strokeColor="); buf_col6(b, f->linea);
    buf_f(b, ";strokeWidth=%d;", f->grosor);
    buf_f(b, "araraTipo=%s;araraRelleno=%08x;araraLinea=%08x;", TIPOS[f->tipo].clave, f->relleno, f->linea);
    if (f->tipo == T_GAL) { buf_s(b, "araraGal="); buf_attr(b, f->gal); buf_s(b, ";"); }
    if (f->grupo) buf_f(b, "araraGrupo=%d;", f->grupo);
    if (f->bloq) buf_s(b, "araraBloq=1;movable=0;resizable=0;");
}

static void drawio_modelo(buf_t *b, const pag_t *p)
{
    buf_s(b, "<mxGraphModel dx=\"1000\" dy=\"600\" grid=\"1\" gridSize=\"16\" guides=\"1\" tooltips=\"1\" connect=\"1\" arrows=\"1\" fold=\"1\" page=\"0\" pageScale=\"1\" pageWidth=\"827\" pageHeight=\"1169\" math=\"0\" shadow=\"0\"");
    if (p->ngru) {
        buf_s(b, " araraGrupos=\"");
        for (int g = 0; g < p->ngru; g++) {
            buf_f(b, "%d:", p->gru[g].id); buf_attr(b, p->gru[g].nombre);
            buf_f(b, ":%d:%08x:%08x;", p->gru[g].marco ? 1 : 0, p->gru[g].relleno, p->gru[g].linea);
        }
        buf_s(b, "\"");
    }
    buf_s(b, ">\n  <root>\n    <mxCell id=\"0\"/>\n");
    for (int k = 0; k < p->ncapa; k++) {
        buf_s(b, "    <mxCell id=\""); buf_capa_id(b, k); buf_s(b, "\" value=\"");
        buf_attr(b, p->capa[k].nombre);
        buf_f(b, "\" parent=\"0\"%s%s/>\n", p->capa[k].vis ? "" : " visible=\"0\"", p->capa[k].bloq ? " style=\"locked=1;\"" : "");
    }
    for (int i = 0; i < p->nfig; i++) {
        const fig_t *f = &p->fig[i];
        int k = capa_de(p, f->capa);
        buf_f(b, "    <mxCell id=\"f%d\" value=\"", f->id);
        buf_valor_html(b, f->texto);
        buf_s(b, "\" style=\"");
        drawio_estilo_fig(b, f);
        buf_s(b, "\" vertex=\"1\" parent=\""); buf_capa_id(b, k);
        buf_f(b, "\">\n      <mxGeometry x=\"%d\" y=\"%d\" width=\"%d\" height=\"%d\" as=\"geometry\"/>\n    </mxCell>\n", f->x, f->y, f->l, f->a);
    }
    for (int i = 0; i < p->ncon; i++) {
        const con_t *c = &p->con[i];
        int k = capa_de(p, c->capa), x0, y0, d0, x1, y1, d1;
        con_extremos(p, c, &x0, &y0, &d0, &x1, &y1, &d1);
        int pts[RUTA_MAX][2];
        int n = con_ruta(p, c, pts);
        buf_f(b, "    <mxCell id=\"c%d\" value=\"", c->id);
        buf_valor_html(b, c->etq);
        buf_s(b, "\" style=\"");
        if (c->tipo == C_ANGULO) buf_s(b, "edgeStyle=orthogonalEdgeStyle;rounded=0;orthogonalLoop=1;jettySize=auto;html=1;");
        else buf_s(b, "html=1;");
        buf_s(b, "strokeColor="); buf_col6(b, c->linea);
        buf_f(b, ";strokeWidth=%d;endArrow=%s;startArrow=%s;", c->grosor, c->flecha_fin ? "classic" : "none", c->flecha_ini ? "classic" : "none");
        if (c->de) {
            static const char *const ex[4] = { "0.5;exitY=0", "1;exitY=0.5", "0.5;exitY=1", "0;exitY=0.5" };
            buf_f(b, "exitX=%s;exitDx=0;exitDy=0;", ex[c->pde & 3]);
        }
        if (c->a) {
            static const char *const en[4] = { "0.5;entryY=0", "1;entryY=0.5", "0.5;entryY=1", "0;entryY=0.5" };
            buf_f(b, "entryX=%s;entryDx=0;entryDy=0;", en[c->pa & 3]);
        }
        buf_f(b, "araraLinea=%08x;", c->linea);
        buf_s(b, "\" edge=\"1\" parent=\""); buf_capa_id(b, k); buf_s(b, "\"");
        if (c->de) buf_f(b, " source=\"f%d\"", c->de);
        if (c->a) buf_f(b, " target=\"f%d\"", c->a);
        buf_s(b, ">\n      <mxGeometry relative=\"1\" as=\"geometry\">\n");
        if (!c->de) buf_f(b, "        <mxPoint x=\"%d\" y=\"%d\" as=\"sourcePoint\"/>\n", x0, y0);
        if (!c->a) buf_f(b, "        <mxPoint x=\"%d\" y=\"%d\" as=\"targetPoint\"/>\n", x1, y1);
        if (n > 2) {
            buf_s(b, "        <Array as=\"points\">\n");
            for (int q = 1; q + 1 < n; q++) buf_f(b, "          <mxPoint x=\"%d\" y=\"%d\"/>\n", pts[q][0], pts[q][1]);
            buf_s(b, "        </Array>\n");
        }
        buf_s(b, "      </mxGeometry>\n    </mxCell>\n");
    }
    buf_s(b, "  </root>\n</mxGraphModel>\n");
}

/* Escribe todas las páginas como un <mxfile>; con comprimido, cada <diagram> lleva el modelo en deflate + base64 como hace diagrams.net. */
static void drawio_exportar(buf_t *b, bool comprimido)
{
    buf_s(b, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<mxfile host=\"Arara\" agent=\"Arara (SaguiOS)\" version=\"24.7.0\" type=\"device\">\n");
    for (int k = 0; k < npag; k++) {
        buf_f(b, "  <diagram id=\"pag%d\" name=\"", k + 1);
        buf_attr(b, pag[k].nombre);
        buf_s(b, "\">\n");
        buf_t m;
        memset(&m, 0, sizeof m);
        drawio_modelo(&m, &pag[k]);
        if (!comprimido || m.err) buf_c(b, m.p ? m.p : "", m.n);
        else {
            buf_t u;
            memset(&u, 0, sizeof u);
            buf_url(&u, m.p, m.n);                                              /* encodeURIComponent del XML */
            int lim = deflar_limite(u.n);
            uint8_t *z = aloca((size_t)lim + 16);
            int zn = z ? deflar((const uint8_t *)u.p, u.n, z, lim, 6) : -1;
            if (zn > 0) buf_b64(b, z, zn); else buf_c(b, m.p, m.n);
            libera(z); libera(u.p);
        }
        libera(m.p);
        buf_s(b, "\n  </diagram>\n");
    }
    buf_s(b, "</mxfile>\n");
}

/* ------------------------------------------------------------ importar .vsdx (Visio, lo sencillo) */

/* Valor «V» de la celda N de una forma (cadena vacía si no está). */
static const char *vcell(const xml_t *x, int forma, const char *nombre)
{
    for (int h = x->n[forma].hijo; h >= 0; h = x->n[h].sig) {
        if (compara_texto(x_nombre(x, h), "Cell") != 0) continue;
        const char *n = x_attr(x, h, "N");
        if (n && compara_texto(n, nombre) == 0) { const char *v = x_attr(x, h, "V"); return v ? v : ""; }
    }
    return NULL;
}
static int vpix(const char *v) { return v ? (int)((long long)num_milesimas(v) * 96 / 1000) : 0; }           /* pulgadas -> unidades del lienzo */

typedef struct { int id; char nombre[48]; } vmaestro_t;
typedef struct { int vid, fig; } vforma_t;

static int tipo_de_maestro(const char *nombre, bool *conector, bool *conocido)
{
    char m[48];
    int n = 0;
    for (; nombre[n] && n < 47; n++) m[n] = (char)((nombre[n] >= 'A' && nombre[n] <= 'Z') ? nombre[n] + 32 : nombre[n]);
    m[n] = 0;
    *conector = en_texto(m, "connector") != NULL;
    *conocido = true;
    if (en_texto(m, "decision")) return T_DECISION;
    if (en_texto(m, "terminator") || en_texto(m, "start") || en_texto(m, "end")) return T_INICIO;
    if (en_texto(m, "document")) return T_DOCUMENTO;
    if (en_texto(m, "data") && !en_texto(m, "database")) return T_ES;
    if (en_texto(m, "database") || en_texto(m, "cylinder")) return T_BD;
    if (en_texto(m, "process") || en_texto(m, "rectangle") || en_texto(m, "square") || en_texto(m, "box")) return T_PROCESO;
    if (en_texto(m, "ellipse") || en_texto(m, "circle") || en_texto(m, "oval")) return T_ELIPSE;
    if (en_texto(m, "triangle")) return T_TRIANGULO;
    if (en_texto(m, "diamond")) return T_ROMBO;
    if (en_texto(m, "rounded")) return T_REDOND;
    if (en_texto(m, "router")) return T_ROUTER;
    if (en_texto(m, "server")) return T_SERVIDOR;
    if (en_texto(m, "printer")) return T_IMPRESORA;
    if (en_texto(m, "cloud")) return T_NUBE;
    if (en_texto(m, "pc") || en_texto(m, "computer") || en_texto(m, "desktop") || en_texto(m, "workstation")) return T_PC;
    if (en_texto(m, "text")) return T_TEXTO;
    if (*conector) return T_RECT;
    *conocido = false;
    return T_RECT;
}

static uint32_t vcolor(const char *v, uint32_t defecto)
{
    uint32_t c;
    return v && v[0] == '#' && color_dio(v, &c) ? c : defecto;
}

/* Las formas de un nodo <Shapes>; ox, oy = esquina inferior izquierda del sistema de coordenadas del contenedor (en unidades del lienzo, y hacia arriba). */
static void vsdx_formas(const xml_t *x, int formas, int ox, int oy, int alto, const vmaestro_t *ms, int nms, pag_t *p, vforma_t *tab, int *ntab, int *avisos, int prof)
{
    for (int h = x->n[formas].hijo; h >= 0; h = x->n[h].sig) {
        if (compara_texto(x_nombre(x, h), "Shape") != 0) continue;
        const char *a = x_attr(x, h, "ID"), *tipo = x_attr(x, h, "Type"), *mid = x_attr(x, h, "Master");
        int vid = a ? texto_para_int(a) : 0;
        char nm[48] = "";
        if (mid) for (int k = 0; k < nms; k++) if (ms[k].id == texto_para_int(mid)) copia_texto(nm, ms[k].nombre, sizeof nm);
        if (!nm[0]) { const char *u = x_attr(x, h, "NameU"); if (!u) u = x_attr(x, h, "Name"); if (u) copia_texto(nm, u, sizeof nm); }
        bool conector, conocido;
        int t = tipo_de_maestro(nm, &conector, &conocido);
        bool es_con = vcell(x, h, "BeginX") && vcell(x, h, "EndX");
        int w = vpix(vcell(x, h, "Width")), hh = vpix(vcell(x, h, "Height"));
        int lpx = vcell(x, h, "LocPinX") ? vpix(vcell(x, h, "LocPinX")) : w / 2, lpy = vcell(x, h, "LocPinY") ? vpix(vcell(x, h, "LocPinY")) : hh / 2;
        int izq = ox + vpix(vcell(x, h, "PinX")) - lpx, base = oy + vpix(vcell(x, h, "PinY")) - lpy;     /* borde inferior, y hacia arriba */
        int sub = x_hijo_llamado(x, h, "Shapes");
        int tx = x_hijo_llamado(x, h, "Text");
        if (es_con) {                                                    /* los conectores se resuelven al final, con sus pegados */
            if (p->ncon < MAX_CON) {
                con_t *c = &p->con[p->ncon++];
                memset(c, 0, sizeof *c);
                c->id = p->sig_id++;
                c->tipo = en_texto(nm, "ynamic") ? C_ANGULO : C_RECTO;
                c->x0 = mundo(ox + vpix(vcell(x, h, "BeginX"))); c->y0 = mundo(alto - (oy + vpix(vcell(x, h, "BeginY"))));
                c->x1 = mundo(ox + vpix(vcell(x, h, "EndX"))); c->y1 = mundo(alto - (oy + vpix(vcell(x, h, "EndY"))));
                const char *ea = vcell(x, h, "EndArrow"), *ba = vcell(x, h, "BeginArrow");
                c->flecha_fin = !ea || texto_para_int(ea) != 0; c->flecha_ini = ba && texto_para_int(ba) != 0;
                c->linea = vcolor(vcell(x, h, "LineColor"), 0xFF000000); c->grosor = limitar(vpix(vcell(x, h, "LineWeight")), 1, 12);
                if (tx >= 0 && x->n[tx].texto >= 0) { char l1[ETQ_LONG * 2]; utf8_a_latin1(x->pozo + x->n[tx].texto, l1, sizeof l1); copia_texto(c->etq, l1, sizeof c->etq); }
                if (*ntab < 600) { tab[*ntab].vid = vid; tab[*ntab].fig = -c->id; (*ntab)++; }
            }
            continue;
        }
        bool grupo = tipo && compara_texto(tipo, "Group") == 0;
        if (grupo && sub >= 0 && prof < 4) vsdx_formas(x, sub, izq, base, alto, ms, nms, p, tab, ntab, avisos, prof + 1);
        if (!vcell(x, h, "Width") || (grupo && tx < 0)) continue;       /* formas sin geometría propia (o grupos sin texto): nada que dibujar */
        if (!nm[0] && x_hijo_llamado(x, h, "Section") >= 0) {            /* sin maestro: se mira la geometría (elipse o rectángulo) */
            for (int s2 = x->n[h].hijo; s2 >= 0; s2 = x->n[s2].sig) {
                const char *sn = compara_texto(x_nombre(x, s2), "Section") == 0 ? x_attr(x, s2, "N") : NULL;
                if (sn && compara_texto(sn, "Geometry") == 0)
                    for (int r = x->n[s2].hijo; r >= 0; r = x->n[r].sig) { const char *rt = x_attr(x, r, "T"); if (rt && (compara_texto(rt, "Ellipse") == 0 || compara_texto(rt, "EllipticalArcTo") == 0)) t = T_ELIPSE; }
            }
            conocido = true;
        }
        int fi = fig_nueva(p, t, izq, alto - (base + hh));
        if (fi < 0) continue;
        fig_t *f = &p->fig[fi];
        f->l = limitar(w, 8, 4000); f->a = limitar(hh, 8, 4000);
        f->relleno = vcolor(vcell(x, h, "FillForegnd"), 0xFFFFFFFF); f->linea = vcolor(vcell(x, h, "LineColor"), 0xFF000000);
        f->grosor = limitar(vpix(vcell(x, h, "LineWeight")), 1, 12);
        const char *fp = vcell(x, h, "FillPattern");
        if (fp && texto_para_int(fp) == 0 && fp[0]) f->relleno = 0x00FFFFFF;
        if (tx >= 0 && x->n[tx].texto >= 0) utf8_a_latin1(x->pozo + x->n[tx].texto, f->texto, sizeof f->texto);
        if (!conocido) {
            char t2[TXT_FIG];
            formatar_texto(t2, sizeof t2, "%s%s[%s %s]", f->texto, f->texto[0] ? "\n" : "", _("forma no admitida:"), nm[0] ? nm : "?");
            copia_texto(f->texto, t2, sizeof f->texto);
            f->relleno = 0xFFFFF4CC; f->linea = 0xFFC08000;
            (*avisos)++;
        }
        if (*ntab < 600) { tab[*ntab].vid = vid; tab[*ntab].fig = f->id; (*ntab)++; }
    }
}

static int vsdx_punto_cercano(const pag_t *p, int fig_id, int px, int py)
{
    int i = fig_idx(p, fig_id), mejor = 0, md = 0x7FFFFFFF;
    if (i < 0) return 0;
    for (int k = 0; k < 4; k++) {
        int x, y;
        fig_punto(&p->fig[i], k, &x, &y, NULL);
        int d = (x - px) * (x - px) + (y - py) * (y - py);
        if (d < md) { md = d; mejor = k; }
    }
    return mejor;
}

static int vsdx_nombre_cmp(const char *a, const char *b)       /* page2 antes que page10 */
{
    size_t la = tam_texto(a), lb = tam_texto(b);
    if (la != lb) return la < lb ? -1 : 1;
    return compara_texto(a, b);
}

/* Abre un .vsdx sencillo (formas básicas, texto y conectores) y reemplaza el documento. 0 = bien. */
static int arara_importar_vsdx(const uint8_t *datos, int n, int *avisos)
{
    zip_leitor_t z;
    *avisos = 0;
    if (zip_abrir(&z, datos, n) != 0) return -1;
    int paginas[MAX_PAG], np = 0;
    int mast = -1, indice = -1;
    for (int i = 0; i < z.cnt; i++) {
        const char *nm = z.e[i].nome;
        if (compara_texto(nm, "visio/masters/masters.xml") == 0) mast = i;
        else if (compara_texto(nm, "visio/pages/pages.xml") == 0) indice = i;
        else if (comeca_com(nm, "visio/pages/page") && tam_texto(nm) > 20 && compara_texto(nm + tam_texto(nm) - 4, ".xml") == 0 && np < MAX_PAG) {
            int k = np++;
            while (k > 0 && vsdx_nombre_cmp(z.e[paginas[k - 1]].nome, nm) > 0) { paginas[k] = paginas[k - 1]; k--; }
            paginas[k] = i;
        }
    }
    if (np == 0) { zip_leitor_liberar(&z); return -1; }
    vmaestro_t ms[64];
    int nms = 0;
    if (mast >= 0) {
        uint8_t *b = NULL;
        if (zip_extrair(&z, mast, &b) >= 0 && b) {
            xml_t x;
            int r = x_analizar(&x, (const char *)b);
            for (int h = r >= 0 ? x.n[r].hijo : -1; h >= 0 && nms < 64; h = x.n[h].sig) {
                if (compara_texto(x_nombre(&x, h), "Master") != 0) continue;
                const char *id = x_attr(&x, h, "ID"), *nom = x_attr(&x, h, "NameU");
                if (!nom) nom = x_attr(&x, h, "Name");
                if (!id || !nom) continue;
                ms[nms].id = texto_para_int(id); utf8_a_latin1(nom, ms[nms].nombre, sizeof ms[nms].nombre); nms++;
            }
            x_liberar(&x);
            libera(b);
        }
    }
    int altos[MAX_PAG];
    char nombres[MAX_PAG][32];
    for (int i = 0; i < MAX_PAG; i++) { altos[i] = 11 * 96; nombres[i][0] = 0; }
    if (indice >= 0) {
        uint8_t *b = NULL;
        if (zip_extrair(&z, indice, &b) >= 0 && b) {
            xml_t x;
            int r = x_analizar(&x, (const char *)b), k = 0;
            for (int h = r >= 0 ? x.n[r].hijo : -1; h >= 0 && k < MAX_PAG; h = x.n[h].sig) {
                if (compara_texto(x_nombre(&x, h), "Page") != 0) continue;
                const char *nm = x_attr(&x, h, "Name");
                if (nm) utf8_a_latin1(nm, nombres[k], sizeof nombres[k]);
                int ps = x_hijo_llamado(&x, h, "PageSheet");
                if (ps >= 0) { const char *v = vcell(&x, ps, "PageHeight"); if (v) altos[k] = vpix(v); }
                k++;
            }
            x_liberar(&x);
            libera(b);
        }
    }
    pag_t nuevo[MAX_PAG];
    int nn = 0, rc = 0;
    vforma_t *tab = aloca(sizeof(vforma_t) * 600);
    if (!tab) { zip_leitor_liberar(&z); return -2; }
    for (int k = 0; k < np && rc == 0; k++) {
        uint8_t *b = NULL;
        if (zip_extrair(&z, paginas[k], &b) < 0 || !b) { rc = -3; break; }
        xml_t x;
        int r = x_analizar(&x, (const char *)b);
        if (r < 0 || !pag_iniciar(&nuevo[nn], nombres[k][0] ? nombres[k] : _("Página"))) { x_liberar(&x); libera(b); rc = -3; break; }
        pag_t *p = &nuevo[nn++];
        int formas = x_hijo_llamado(&x, r, "Shapes"), ntab = 0;
        if (formas >= 0) vsdx_formas(&x, formas, 0, 0, altos[k], ms, nms, p, tab, &ntab, avisos, 0);
        int cx = x_hijo_llamado(&x, r, "Connects");
        for (int q = 0; q < p->ncon; q++) {                                   /* pegar los extremos de cada conector a las formas que dicen las conexiones */
            con_t *c = &p->con[q];
            int vid = 0;
            for (int t2 = 0; t2 < ntab; t2++) if (tab[t2].fig == -c->id) vid = tab[t2].vid;
            for (int h = cx >= 0 ? x.n[cx].hijo : -1; h >= 0; h = x.n[h].sig) {
                const char *fs = x_attr(&x, h, "FromSheet"), *fc = x_attr(&x, h, "FromCell"), *ts = x_attr(&x, h, "ToSheet");
                if (!fs || !fc || !ts || texto_para_int(fs) != vid) continue;
                int dest = 0;
                for (int t2 = 0; t2 < ntab; t2++) if (tab[t2].vid == texto_para_int(ts) && tab[t2].fig > 0) dest = tab[t2].fig;
                if (!dest) continue;
                if (comeca_com(fc, "Begin")) { c->de = dest; c->pde = vsdx_punto_cercano(p, dest, c->x0, c->y0); }
                else if (comeca_com(fc, "End")) { c->a = dest; c->pa = vsdx_punto_cercano(p, dest, c->x1, c->y1); }
            }
        }
        x_liberar(&x);
        libera(b);
    }
    libera(tab);
    zip_leitor_liberar(&z);
    if (rc == 0 && nn == 0) rc = -1;
    if (rc != 0) { for (int i = 0; i < nn; i++) pag_liberar(&nuevo[i]); return rc; }
    doc_vaciar();
    for (int i = 0; i < nn; i++) pag[i] = nuevo[i];
    npag = nn; cur = 0;
    return 0;
}

#endif
