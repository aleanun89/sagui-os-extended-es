// SPDX-License-Identifier: GPL-3.0-only
/* benteveo_feed.h - el analizador de Benteveo (D615): XML, RSS 2.0, RSS 1.0/RDF y Atom, fechas, texto de HTML,
 * OPML y los formatos de los ficheros que guarda el programa.
 *
 * Todo aquí son funciones estáticas sin memoria dinámica ni llamadas al sistema, para que el mismo código se
 * compile en el SaguiOS y en el anfitrión (-DSAGUI_HOST), donde lo prueba tests/h613_benteveo.py con
 * tests/benteveo_unidad.c y ficheros de ejemplo sintéticos.
 *
 * El analizador no construye un árbol: recorre las etiquetas con un lector que nunca retrocede (siempre avanza al
 * menos un byte, así que ningún fichero mal formado lo cuelga) y, de cada campo del artículo, guarda solo el rango
 * del texto fuente. Después cada campo pasa por dos fases: (1) se quita el XML (CDATA, entidades predefinidas y
 * numéricas) y (2) se interpreta lo que queda como HTML sencillo (etiquetas fuera, párrafos y listas con saltos de
 * línea, entidades de HTML) y se pasa de UTF-8 a Latin-1, que es lo que dibuja la libsagui. Lo que el Latin-1 no
 * tiene (comillas curvas, rayas, puntos suspensivos) se sustituye por un parecido; lo demás, por «?».
 *
 * Las fases usan un búfer estático: el analizador es de un solo hilo a la vez (el de descarga de Benteveo). */
#ifndef BENTEVEO_FEED_H
#define BENTEVEO_FEED_H
#include "sagui.h"

#define BV_FN static __attribute__((unused))

#define BV_TIT      160            /* título de un artículo o de una fuente */
#define BV_ENL      320            /* enlace */
#define BV_GUID     160            /* identificador (para saber qué artículos ya se habían visto) */
#define BV_RESUMEN  4000           /* texto del artículo que se guarda y se muestra */
#define BV_RAWMAX   40000          /* de un campo, como mucho tantos bytes del fuente se interpretan */
#define BV_PROF     32             /* niveles de anidamiento que se siguen */

enum { BV_OK = 0, BV_NO_FEED = -1, BV_VACIO = -2 };
enum { BV_F_NINGUNO = 0, BV_F_RSS = 1, BV_F_RDF = 2, BV_F_ATOM = 3 };

typedef struct {
    uint32_t fecha;                /* UTC (segundos desde 1970); 0 = sin fecha */
    uint8_t  leido;
    char     guid[BV_GUID];
    char     titulo[BV_TIT];
    char     enlace[BV_ENL];
    char     resumen[BV_RESUMEN];
} bv_art_t;

typedef struct {
    int  formato;                  /* BV_F_* */
    int  n;                        /* artículos entregados */
    int  lat1;                     /* el XML declaraba ISO-8859-1 o windows-1252 */
    char titulo[BV_TIT];
    char enlace[BV_ENL];
} bv_info_t;

/* ------------------------------------------------------------------ utilidades de texto */

BV_FN int bv_minus(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }
BV_FN int bv_espacio(int c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v'; }
BV_FN int bv_letra(int c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }
BV_FN int bv_long(const char *s) { int n = 0; while (s[n]) n++; return n; }

/* Igualdad sin distinguir mayúsculas de s[0..n) con el literal. */
BV_FN int bv_igual(const char *s, int n, const char *lit)
{
    int i = 0;
    for (; i < n && lit[i]; i++)
        if (bv_minus((unsigned char)s[i]) != bv_minus((unsigned char)lit[i])) return 0;
    return i == n && !lit[i];
}

/* Posición de lit dentro de s[0..n) sin distinguir mayúsculas, o -1. */
BV_FN int bv_buscar(const char *s, int n, const char *lit)
{
    int m = bv_long(lit);
    if (m == 0) return 0;
    for (int i = 0; i + m <= n; i++) {
        int k = 0;
        while (k < m && bv_minus((unsigned char)s[i + k]) == bv_minus((unsigned char)lit[k])) k++;
        if (k == m) return i;
    }
    return -1;
}

/* Copia con tope y cero final. */
BV_FN void bv_copiar(char *d, int max, const char *s, int n)
{
    if (max <= 0) return;
    if (n > max - 1) n = max - 1;
    if (n < 0) n = 0;
    for (int i = 0; i < n; i++) d[i] = s[i];
    d[n] = 0;
}

/* ------------------------------------------------------------------ UTF-8 y Latin-1 */

/* Decodifica un carácter de s[0..n); devuelve los bytes que consume (siempre >= 1). Un byte que no es UTF-8
 * válido se toma como el carácter Latin-1 del mismo número. */
BV_FN int bv_utf8_dec(const unsigned char *s, int n, unsigned *cp)
{
    unsigned c = s[0];
    if (c < 0x80) { *cp = c; return 1; }
    if (c >= 0xC2 && c <= 0xDF && n >= 2 && (s[1] & 0xC0) == 0x80) { *cp = ((c & 0x1F) << 6) | (s[1] & 0x3F); return 2; }
    if (c >= 0xE0 && c <= 0xEF && n >= 3 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        unsigned v = ((c & 0x0F) << 12) | ((unsigned)(s[1] & 0x3F) << 6) | (s[2] & 0x3F);
        if (v >= 0x800) { *cp = v; return 3; }
    }
    if (c >= 0xF0 && c <= 0xF4 && n >= 4 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        unsigned v = ((c & 0x07) << 18) | ((unsigned)(s[1] & 0x3F) << 12) | ((unsigned)(s[2] & 0x3F) << 6) | (s[3] & 0x3F);
        if (v >= 0x10000 && v <= 0x10FFFF) { *cp = v; return 4; }
    }
    *cp = c;
    return 1;
}

/* Escribe cp en UTF-8 (hasta 4 bytes); devuelve cuántos. */
BV_FN int bv_utf8_enc(unsigned cp, char *o)
{
    if (cp < 0x80) { o[0] = (char)cp; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xC0 | (cp >> 6)); o[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp < 0x10000) {
        o[0] = (char)(0xE0 | (cp >> 12)); o[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); o[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    o[0] = (char)(0xF0 | (cp >> 18)); o[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    o[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); o[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

/* Los 32 caracteres de 0x80 a 0x9F de windows-1252. */
static const unsigned short bv_cp1252[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
};

BV_FN int bv_es_blanco_cp(unsigned cp)
{
    return cp == 9 || cp == 10 || cp == 13 || cp == 12 || cp == 11 || cp == 32 || cp == 0xA0 || (cp >= 0x2000 && cp <= 0x200A) ||
           cp == 0x2028 || cp == 0x2029 || cp == 0x202F || cp == 0x205F || cp == 0x3000;
}

/* Un carácter Unicode -> bytes Latin-1 (o un parecido). Devuelve cuántos bytes escribe (0 a 4; 0 = se descarta). */
BV_FN int bv_cp_a_latin1(unsigned cp, char *o)
{
    if (cp < 0x20 || cp == 0x7F) return 0;
    if (cp >= 0x80 && cp <= 0x9F) return 0;
    if (cp < 0x100) { o[0] = (char)cp; return 1; }
    switch (cp) {
    case 0x2018: case 0x2019: case 0x201A: case 0x201B: case 0x2032: o[0] = '\''; return 1;
    case 0x201C: case 0x201D: case 0x201E: case 0x2033: o[0] = '"'; return 1;
    case 0x2010: case 0x2011: case 0x2012: case 0x2013: case 0x2014: case 0x2015: case 0x2212: o[0] = '-'; return 1;
    case 0x2026: o[0] = o[1] = o[2] = '.'; return 3;
    case 0x20AC: o[0] = 'E'; o[1] = 'U'; o[2] = 'R'; return 3;
    case 0x2022: case 0x2023: case 0x25CF: case 0x25AA: case 0x25E6: o[0] = (char)0xB7; return 1;
    case 0x2122: o[0] = '('; o[1] = 'T'; o[2] = 'M'; o[3] = ')'; return 4;
    case 0x2190: o[0] = '<'; o[1] = '-'; return 2;
    case 0x2192: o[0] = '-'; o[1] = '>'; return 2;
    case 0x0152: o[0] = 'O'; o[1] = 'E'; return 2;
    case 0x0153: o[0] = 'o'; o[1] = 'e'; return 2;
    case 0x0160: o[0] = 'S'; return 1;
    case 0x0161: o[0] = 's'; return 1;
    case 0x017D: o[0] = 'Z'; return 1;
    case 0x017E: o[0] = 'z'; return 1;
    case 0x0178: o[0] = 'Y'; return 1;
    case 0x0192: o[0] = 'f'; return 1;
    default: break;
    }
    if ((cp >= 0x200B && cp <= 0x200F) || (cp >= 0x202A && cp <= 0x202E) || cp == 0x2060 || cp == 0xFEFF ||
        (cp >= 0xFE00 && cp <= 0xFE0F) || (cp >= 0xE000 && cp <= 0xF8FF) || cp >= 0x1F000)
        return 0;
    o[0] = '?';
    return 1;
}

/* Texto UTF-8 -> Latin-1 sin tocar nada más (para atributos y enlaces). Devuelve la longitud. */
BV_FN int bv_utf8_a_latin1(const char *s, int n, char *o, int max)
{
    int k = 0, i = 0;
    while (i < n && k < max - 1) {
        unsigned cp;
        int u = bv_utf8_dec((const unsigned char *)s + i, n - i, &cp);
        i += u;
        char t[4];
        int m = bv_es_blanco_cp(cp) ? (t[0] = ' ', 1) : bv_cp_a_latin1(cp, t);
        for (int q = 0; q < m && k < max - 1; q++) o[k++] = t[q];
    }
    o[k] = 0;
    return k;
}

/* Latin-1 -> UTF-8 con las escapadas de XML. Devuelve la longitud, o -1 si no cabe. */
BV_FN int bv_latin1_a_xml(const char *s, char *o, int max)
{
    int k = 0;
    for (int i = 0; s[i]; i++) {
        unsigned c = (unsigned char)s[i];
        const char *r = 0;
        char t[4];
        int m;
        switch (c) {
        case '&': r = "&amp;"; break;
        case '<': r = "&lt;"; break;
        case '>': r = "&gt;"; break;
        case '"': r = "&quot;"; break;
        case '\'': r = "&apos;"; break;
        default: break;
        }
        if (r) {
            for (; *r; r++) { if (k >= max - 1) return -1; o[k++] = *r; }
            continue;
        }
        if (c < 0x20 && c != '\t' && c != '\n') c = ' ';
        m = bv_utf8_enc(c, t);
        if (k + m >= max) return -1;
        for (int q = 0; q < m; q++) o[k++] = t[q];
    }
    o[k] = 0;
    return k;
}

/* ------------------------------------------------------------------ entidades */

static const char *const bv_nombres_latin1[96] = {
    "nbsp", "iexcl", "cent", "pound", "curren", "yen", "brvbar", "sect", "uml", "copy", "ordf", "laquo", "not", "shy", "reg", "macr",
    "deg", "plusmn", "sup2", "sup3", "acute", "micro", "para", "middot", "cedil", "sup1", "ordm", "raquo", "frac14", "frac12", "frac34", "iquest",
    "Agrave", "Aacute", "Acirc", "Atilde", "Auml", "Aring", "AElig", "Ccedil", "Egrave", "Eacute", "Ecirc", "Euml", "Igrave", "Iacute", "Icirc", "Iuml",
    "ETH", "Ntilde", "Ograve", "Oacute", "Ocirc", "Otilde", "Ouml", "times", "Oslash", "Ugrave", "Uacute", "Ucirc", "Uuml", "Yacute", "THORN", "szlig",
    "agrave", "aacute", "acirc", "atilde", "auml", "aring", "aelig", "ccedil", "egrave", "eacute", "ecirc", "euml", "igrave", "iacute", "icirc", "iuml",
    "eth", "ntilde", "ograve", "oacute", "ocirc", "otilde", "ouml", "divide", "oslash", "ugrave", "uacute", "ucirc", "uuml", "yacute", "thorn", "yuml",
};

typedef struct { const char *nombre; unsigned cp; } bv_ent_t;
static const bv_ent_t bv_entidades_extra[] = {
    { "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' },
    { "hellip", 0x2026 }, { "mdash", 0x2014 }, { "ndash", 0x2013 }, { "lsquo", 0x2018 }, { "rsquo", 0x2019 }, { "sbquo", 0x201A },
    { "ldquo", 0x201C }, { "rdquo", 0x201D }, { "bdquo", 0x201E }, { "bull", 0x2022 }, { "euro", 0x20AC }, { "trade", 0x2122 },
    { "lsaquo", 0x2039 }, { "rsaquo", 0x203A }, { "larr", 0x2190 }, { "rarr", 0x2192 }, { "prime", 0x2032 }, { "Prime", 0x2033 },
    { "ensp", 0x2002 }, { "emsp", 0x2003 }, { "thinsp", 0x2009 }, { "zwnj", 0x200C }, { "zwj", 0x200D }, { "OElig", 0x152 },
    { "oelig", 0x153 }, { "Scaron", 0x160 }, { "scaron", 0x161 }, { "minus", 0x2212 },
};

/* s apunta justo después de «&». Devuelve los bytes que ocupa lo que sigue (hasta el «;» incluido) y pone el carácter,
 * o 0 si no es una entidad conocida. «html» = también las entidades con nombre de HTML (el XML solo tiene cinco). */
BV_FN int bv_entidad(const char *s, int n, unsigned *cp, int html)
{
    if (n < 2) return 0;
    if (s[0] == '#') {
        unsigned v = 0;
        int i = 1, hex = 0, dig = 0;
        if (s[i] == 'x' || s[i] == 'X') { hex = 1; i++; }
        for (; i < n && i < 12; i++) {
            int c = (unsigned char)s[i], d;
            if (c >= '0' && c <= '9') d = c - '0';
            else if (hex && c >= 'a' && c <= 'f') d = c - 'a' + 10;
            else if (hex && c >= 'A' && c <= 'F') d = c - 'A' + 10;
            else break;
            v = v * (hex ? 16u : 10u) + (unsigned)d;
            if (v > 0x10FFFF) return 0;
            dig++;
        }
        if (!dig || i >= n || s[i] != ';') return 0;
        if (v == 0) return 0;
        if (v >= 0x80 && v <= 0x9F) v = bv_cp1252[v - 0x80];   /* como hacen los navegadores */
        *cp = v;
        return i + 1;
    }
    int i = 0;
    while (i < n && i < 12 && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z') || (s[i] >= '0' && s[i] <= '9'))) i++;
    if (i == 0 || i >= n || s[i] != ';') return 0;
    for (unsigned k = 0; k < sizeof bv_entidades_extra / sizeof bv_entidades_extra[0]; k++) {
        const bv_ent_t *e = &bv_entidades_extra[k];
        if (!html && k >= 5) break;
        int ok = 1;
        for (int q = 0; q < i; q++) if (e->nombre[q] != s[q]) { ok = 0; break; }
        if (ok && e->nombre[i] == 0) { *cp = e->cp; return i + 1; }
    }
    if (html) {
        for (int k = 0; k < 96; k++) {
            const char *nm = bv_nombres_latin1[k];
            int ok = 1;
            for (int q = 0; q < i; q++) if (nm[q] != s[q]) { ok = 0; break; }
            if (ok && nm[i] == 0) { *cp = 160u + (unsigned)k; return i + 1; }
        }
    }
    return 0;
}

/* ------------------------------------------------------------------ fase 1: XML -> texto con HTML dentro */

static char bv_tmp[BV_RAWMAX + 64];

/* Quita el XML de s[0..n): desenvuelve los CDATA y decodifica las entidades predefinidas y numéricas (las demás se
 * dejan para la fase 2). Todo el resultado queda en UTF-8; si el documento era Latin-1 (lat1), se convierte aquí.
 * Devuelve la longitud. */
BV_FN int bv_xml_decodificar(const char *s, int n, char *o, int max, int lat1)
{
    int k = 0, i = 0;
    while (i < n && k < max - 5) {
        unsigned char c = (unsigned char)s[i];
        if (c == '<' && i + 9 <= n && s[i + 1] == '!' && s[i + 2] == '[' && bv_igual(s + i + 3, 6, "CDATA[")) {
            int j = i + 9, fin = n;
            for (int q = j; q + 2 < n; q++)
                if (s[q] == ']' && s[q + 1] == ']' && s[q + 2] == '>') { fin = q; break; }
            for (int q = j; q < fin && k < max - 5; ) {
                unsigned char d = (unsigned char)s[q++];
                if (lat1 && d >= 0x80) {
                    unsigned cp = d <= 0x9F ? bv_cp1252[d - 0x80] : d;
                    k += bv_utf8_enc(cp, o + k);
                } else o[k++] = (char)d;
            }
            i = fin < n ? fin + 3 : n;
            continue;
        }
        if (c == '&') {
            unsigned cp;
            int u = bv_entidad(s + i + 1, n - i - 1, &cp, 0);
            if (u) { k += bv_utf8_enc(cp, o + k); i += 1 + u; continue; }
        }
        if (c >= 0x80 && lat1) {
            unsigned cp = c <= 0x9F ? bv_cp1252[c - 0x80] : c;
            k += bv_utf8_enc(cp, o + k);
        } else o[k++] = (char)c;
        i++;
    }
    o[k] = 0;
    return k;
}

/* ------------------------------------------------------------------ fase 2: HTML sencillo -> texto plano Latin-1 */

typedef struct { char *o; int max, k; int pend_esp, pend_salto, pend_vineta, linea; } bv_salida_t;

BV_FN void bv_s_poner(bv_salida_t *w, const char *t, int m)
{
    if (w->k >= w->max - 1) return;
    if (w->k > 0) {
        char ult = w->o[w->k - 1];
        if (w->pend_salto && !w->linea) {
            int nl = w->pend_salto > 1 ? 2 : 1, ya = 0;   /* saltos que ya hay al final */
            while (ya < 2 && w->k - 1 - ya >= 0 && w->o[w->k - 1 - ya] == '\n') ya++;
            for (int q = ya; q < nl && w->k < w->max - 1; q++) w->o[w->k++] = '\n';
        } else if ((w->pend_esp || w->pend_salto) && ult != '\n' && ult != ' ') {
            if (w->k < w->max - 1) w->o[w->k++] = ' ';
        }
    }
    if (w->pend_vineta && !w->linea)
        for (const char *v = "- "; *v && w->k < w->max - 1; v++) w->o[w->k++] = *v;
    w->pend_esp = w->pend_salto = w->pend_vineta = 0;
    for (int q = 0; q < m && w->k < w->max - 1; q++) w->o[w->k++] = t[q];
}

BV_FN void bv_s_salto(bv_salida_t *w, int nivel)
{
    if (nivel > w->pend_salto) w->pend_salto = nivel;
    w->pend_esp = 1;
}

/* Nombre de etiqueta en minúsculas (hasta 11 letras o cifras). Devuelve su longitud. */
BV_FN int bv_nombre_etiqueta(const char *s, int n, char *nm)
{
    int i = 0;
    while (i < n && (bv_letra((unsigned char)s[i]) || (s[i] >= '0' && s[i] <= '9') || s[i] == ':')) {
        if (i < 11) nm[i] = (char)bv_minus((unsigned char)s[i]);
        i++;
    }
    nm[i < 11 ? i : 11] = 0;
    return i;
}

/* Fin de una etiqueta que empieza en s[0] == '<': posición del «>» (respetando comillas), o -1 si no hay. Si las
 * comillas no cierran, se cae al primer «>» (un atributo mal cerrado no se come el resto). */
BV_FN int bv_fin_etiqueta(const char *s, int n)
{
    char q = 0;
    for (int i = 1; i < n; i++) {
        if (q) { if (s[i] == q) q = 0; continue; }
        if (s[i] == '"' || s[i] == '\'') { q = s[i]; continue; }
        if (s[i] == '>') return i;
    }
    for (int i = 1; i < n; i++) if (s[i] == '>') return i;
    return -1;
}

/* Interpreta s[0..n) como HTML y deja texto plano en Latin-1. linea = una sola línea (títulos). */
BV_FN int bv_html_a_texto(const char *s, int n, char *o, int max, int linea)
{
    bv_salida_t w = { o, max, 0, 0, 0, 0, linea };
    int i = 0;
    if (max <= 0) return 0;
    while (i < n && w.k < max - 1) {
        unsigned char c = (unsigned char)s[i];
        if (c == '<' && i + 1 < n) {
            unsigned char d = (unsigned char)s[i + 1];
            if (d == '!' && i + 3 < n && s[i + 2] == '-' && s[i + 3] == '-') {
                int j = i + 4;
                while (j + 2 < n && !(s[j] == '-' && s[j + 1] == '-' && s[j + 2] == '>')) j++;
                i = j + 2 < n ? j + 3 : n;
                continue;
            }
            if (d == '!' || d == '?') {
                int f = bv_fin_etiqueta(s + i, n - i);
                i = f < 0 ? n : i + f + 1;
                continue;
            }
            if (bv_letra(d) || d == '/') {
                int f = bv_fin_etiqueta(s + i, n - i);
                if (f >= 0) {
                    int cierra = d == '/';
                    char nm[12];
                    bv_nombre_etiqueta(s + i + 1 + cierra, f - 1 - cierra, nm);
                    int ancho = f + 1;
                    if (!cierra && (bv_igual(nm, bv_long(nm), "script") || bv_igual(nm, bv_long(nm), "style"))) {
                        char fin[10] = "</";
                        int p = 2;
                        for (int q = 0; nm[q] && p < 8; q++) fin[p++] = nm[q];
                        fin[p] = 0;
                        int r = bv_buscar(s + i + ancho, n - i - ancho, fin);
                        if (r < 0) { i = n; continue; }
                        int g = bv_fin_etiqueta(s + i + ancho + r, n - i - ancho - r);
                        i = g < 0 ? n : i + ancho + r + g + 1;
                        continue;
                    }
                    if (bv_igual(nm, bv_long(nm), "br")) bv_s_salto(&w, 1);
                    else if (bv_igual(nm, bv_long(nm), "li")) { if (!cierra) { bv_s_salto(&w, 1); w.pend_vineta = 1; } else bv_s_salto(&w, 1); }
                    else if (nm[0] == 'p' && nm[1] == 0) bv_s_salto(&w, 2);
                    else if (nm[0] == 'h' && nm[1] >= '1' && nm[1] <= '6' && nm[2] == 0) bv_s_salto(&w, 2);
                    else if (bv_igual(nm, bv_long(nm), "ul") || bv_igual(nm, bv_long(nm), "ol") || bv_igual(nm, bv_long(nm), "table") ||
                             bv_igual(nm, bv_long(nm), "blockquote") || bv_igual(nm, bv_long(nm), "pre") || bv_igual(nm, bv_long(nm), "hr") ||
                             bv_igual(nm, bv_long(nm), "figure") || bv_igual(nm, bv_long(nm), "section") || bv_igual(nm, bv_long(nm), "article"))
                        bv_s_salto(&w, 2);
                    else if (bv_igual(nm, bv_long(nm), "div") || bv_igual(nm, bv_long(nm), "tr") || bv_igual(nm, bv_long(nm), "dt") ||
                             bv_igual(nm, bv_long(nm), "dd") || bv_igual(nm, bv_long(nm), "header") || bv_igual(nm, bv_long(nm), "footer") ||
                             bv_igual(nm, bv_long(nm), "figcaption"))
                        bv_s_salto(&w, 1);
                    else if (bv_igual(nm, bv_long(nm), "td") || bv_igual(nm, bv_long(nm), "th")) w.pend_esp = 1;
                    i += ancho;
                    continue;
                }
            }
            /* un «<» suelto ("a < b"): es texto */
        }
        if (c == '&') {
            unsigned cp;
            int u = bv_entidad(s + i + 1, n - i - 1, &cp, 1);
            if (u) {
                i += 1 + u;
                if (bv_es_blanco_cp(cp)) { w.pend_esp = 1; continue; }
                char t[4];
                int m = bv_cp_a_latin1(cp, t);
                if (m) bv_s_poner(&w, t, m);
                continue;
            }
        }
        unsigned cp;
        int u = bv_utf8_dec((const unsigned char *)s + i, n - i, &cp);
        i += u;
        if (bv_es_blanco_cp(cp)) { w.pend_esp = 1; continue; }
        char t[4];
        int m = bv_cp_a_latin1(cp, t);
        if (m) bv_s_poner(&w, t, m);
    }
    o[w.k] = 0;
    return w.k;
}

/* El texto de un campo del XML (s[0..n) del fuente): fase 1 y fase 2. */
BV_FN int bv_campo_texto(const char *s, int n, char *o, int max, int linea, int lat1)
{
    if (n > BV_RAWMAX) n = BV_RAWMAX;
    if (n < 0) n = 0;
    int m = bv_xml_decodificar(s, n, bv_tmp, (int)sizeof bv_tmp, lat1);
    return bv_html_a_texto(bv_tmp, m, o, max, linea);
}

/* Un campo corto sin HTML (enlace, identificador): XML fuera, espacios de los extremos fuera, Latin-1. */
BV_FN int bv_campo_simple(const char *s, int n, char *o, int max, int lat1)
{
    if (n > 4000) n = 4000;
    if (n < 0) n = 0;
    int m = bv_xml_decodificar(s, n, bv_tmp, (int)sizeof bv_tmp, lat1);
    int a = 0;
    while (a < m && bv_espacio((unsigned char)bv_tmp[a])) a++;
    while (m > a && bv_espacio((unsigned char)bv_tmp[m - 1])) m--;
    return bv_utf8_a_latin1(bv_tmp + a, m - a, o, max);
}

/* ------------------------------------------------------------------ fechas */

BV_FN int bv_dias_civil(int y, int m, int d)   /* días desde 1970-01-01 (algoritmo de Hinnant) */
{
    y -= m <= 2;
    int era = (y >= 0 ? y : y - 399) / 400;
    int yoe = y - era * 400;
    int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

BV_FN int bv_cifras(const char *s, int n, int *i, int max_cifras, int *v)
{
    int dig = 0, x = 0;
    while (*i < n && s[*i] >= '0' && s[*i] <= '9' && dig < max_cifras) { x = x * 10 + (s[*i] - '0'); (*i)++; dig++; }
    *v = x;
    return dig;
}

BV_FN uint32_t bv_fecha_utc(int y, int mo, int d, int h, int mi, int se, int desvio_min)
{
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h < 0 || h > 24 || mi < 0 || mi > 59 || se < 0 || se > 60) return 0;
    if (y < 1970 || y > 2105) return 0;
    long long dias = bv_dias_civil(y, mo, d);
    long long t = dias * 86400LL + h * 3600LL + mi * 60LL + se - desvio_min * 60LL;
    if (t <= 0 || t > 0xFFFFFFFFLL) return 0;
    return (uint32_t)t;
}

/* Fecha de un feed: RFC 822 («Tue, 10 Jun 2003 04:00:00 +0200», también con zonas con nombre), ISO 8601 / RFC 3339
 * («2003-06-10T04:00:00Z», con fracciones y desvío) y la ISO solo con día. UTC, o 0 si no se entiende. */
BV_FN uint32_t bv_fecha(const char *s, int n)
{
    int i = 0, dig;
    while (i < n && bv_espacio((unsigned char)s[i])) i++;
    while (n > i && bv_espacio((unsigned char)s[n - 1])) n--;
    if (i >= n) return 0;
    if (s[i] >= '0' && s[i] <= '9') {
        int save = i;
        int y;
        dig = bv_cifras(s, n, &i, 4, &y);
        if (dig == 4 && i < n && s[i] == '-') {   /* ISO */
            int mo, d, h = 0, mi = 0, se = 0, desv = 0;
            i++;
            if (bv_cifras(s, n, &i, 2, &mo) != 2 || i >= n || s[i] != '-') return 0;
            i++;
            if (bv_cifras(s, n, &i, 2, &d) != 2) return 0;
            if (i < n && (s[i] == 'T' || s[i] == 't' || s[i] == ' ')) {
                i++;
                if (bv_cifras(s, n, &i, 2, &h) != 2 || i >= n || s[i] != ':') return 0;
                i++;
                if (bv_cifras(s, n, &i, 2, &mi) != 2) return 0;
                if (i < n && s[i] == ':') { i++; if (bv_cifras(s, n, &i, 2, &se) != 2) return 0; }
                if (i < n && (s[i] == '.' || s[i] == ',')) { i++; while (i < n && s[i] >= '0' && s[i] <= '9') i++; }
                while (i < n && s[i] == ' ') i++;
                if (i < n && (s[i] == 'Z' || s[i] == 'z')) i++;
                else if (i < n && (s[i] == '+' || s[i] == '-')) {
                    int sg = s[i] == '-' ? -1 : 1, hh, mm = 0;
                    i++;
                    if (bv_cifras(s, n, &i, 2, &hh) != 2) return 0;
                    if (i < n && s[i] == ':') i++;
                    bv_cifras(s, n, &i, 2, &mm);
                    desv = sg * (hh * 60 + mm);
                }
            }
            return bv_fecha_utc(y, mo, d, h, mi, se, desv);
        }
        i = save;   /* RFC 822 sin día de la semana: «10 Jun 2003 ...» */
    } else {
        while (i < n && s[i] != ',' && s[i] != ' ') i++;   /* «Tue,» o «Tue » */
        if (i < n && s[i] == ',') i++;
        while (i < n && s[i] == ' ') i++;
    }
    int d, mo = 0, y, h = 0, mi = 0, se = 0, desv = 0;
    if (bv_cifras(s, n, &i, 2, &d) == 0) return 0;
    while (i < n && (s[i] == ' ' || s[i] == '-')) i++;
    static const char *const meses[12] = { "jan", "feb", "mar", "apr", "may", "jun", "jul", "aug", "sep", "oct", "nov", "dec" };
    static const char *const meses_es[12] = { "ene", "feb", "mar", "abr", "may", "jun", "jul", "ago", "sep", "oct", "nov", "dic" };
    if (i + 3 > n) return 0;
    for (int m = 0; m < 12; m++)
        if (bv_igual(s + i, 3, meses[m]) || bv_igual(s + i, 3, meses_es[m])) { mo = m + 1; break; }
    if (!mo) return 0;
    while (i < n && bv_letra((unsigned char)s[i])) i++;
    while (i < n && (s[i] == ' ' || s[i] == '-')) i++;
    dig = bv_cifras(s, n, &i, 4, &y);
    if (dig == 2) y += y < 70 ? 2000 : 1900;
    else if (dig == 3) y += 1900;
    else if (dig != 4) return 0;
    while (i < n && s[i] == ' ') i++;
    if (i < n && s[i] >= '0' && s[i] <= '9') {
        if (bv_cifras(s, n, &i, 2, &h) != 2 || i >= n || s[i] != ':') return 0;
        i++;
        if (bv_cifras(s, n, &i, 2, &mi) != 2) return 0;
        if (i < n && s[i] == ':') { i++; bv_cifras(s, n, &i, 2, &se); }
        while (i < n && s[i] == ' ') i++;
        if (i < n && (s[i] == '+' || s[i] == '-')) {
            int sg = s[i] == '-' ? -1 : 1, hh, mm = 0;
            i++;
            if (bv_cifras(s, n, &i, 2, &hh) == 2) {
                if (i < n && s[i] == ':') i++;
                bv_cifras(s, n, &i, 2, &mm);
                desv = sg * (hh * 60 + mm);
            }
        } else if (i < n) {
            static const struct { const char *z; int m; } zonas[] = {
                { "GMT", 0 }, { "UTC", 0 }, { "UT", 0 }, { "Z", 0 }, { "EST", -300 }, { "EDT", -240 }, { "CST", -360 }, { "CDT", -300 },
                { "MST", -420 }, { "MDT", -360 }, { "PST", -480 }, { "PDT", -420 }, { "CET", 60 }, { "CEST", 120 }, { "BST", 60 },
            };
            int l = 0;
            while (i + l < n && bv_letra((unsigned char)s[i + l])) l++;
            for (unsigned z = 0; z < sizeof zonas / sizeof zonas[0]; z++)
                if (bv_igual(s + i, l, zonas[z].z)) { desv = zonas[z].m; break; }
        }
    }
    return bv_fecha_utc(y, mo, d, h, mi, se, desv);
}

/* ------------------------------------------------------------------ el lector de etiquetas */

enum { BV_T_FIN, BV_T_INI, BV_T_FINAL, BV_T_VACIO, BV_T_TEXTO, BV_T_OTRO };
typedef struct { int tipo, ini, fim, nom, nomn; } bv_tok_t;   /* [ini, fim) todo el token; nom/nomn: nombre completo de la etiqueta */
typedef struct { const char *s; int n, i; } bv_lex_t;

/* Siguiente token. Siempre avanza al menos un byte. */
BV_FN void bv_sig(bv_lex_t *L, bv_tok_t *t)
{
    const char *s = L->s;
    int n = L->n, i = L->i;
    t->ini = i; t->nom = 0; t->nomn = 0;
    if (i >= n) { t->tipo = BV_T_FIN; t->fim = n; return; }
    if (s[i] != '<') {
        int j = i + 1;
        while (j < n && s[j] != '<') j++;
        t->tipo = BV_T_TEXTO; t->fim = L->i = j;
        return;
    }
    if (i + 1 >= n) { t->tipo = BV_T_TEXTO; t->fim = L->i = n; return; }
    unsigned char d = (unsigned char)s[i + 1];
    if (d == '!' && i + 3 < n && s[i + 2] == '-' && s[i + 3] == '-') {
        int j = i + 4;
        while (j + 2 < n && !(s[j] == '-' && s[j + 1] == '-' && s[j + 2] == '>')) j++;
        t->tipo = BV_T_OTRO; t->fim = L->i = j + 2 < n ? j + 3 : n;
        return;
    }
    if (d == '!' && i + 8 < n && bv_igual(s + i + 2, 7, "[CDATA[")) {
        int j = i + 9;
        while (j + 2 < n && !(s[j] == ']' && s[j + 1] == ']' && s[j + 2] == '>')) j++;
        t->tipo = BV_T_TEXTO; t->fim = L->i = j + 2 < n ? j + 3 : n;
        return;
    }
    if (d == '!') {   /* <!DOCTYPE ...>, con subconjunto interno entre corchetes */
        int j = i + 2, corchete = 0;
        char q = 0;
        for (; j < n; j++) {
            if (q) { if (s[j] == q) q = 0; continue; }
            if (s[j] == '"' || s[j] == '\'') q = s[j];
            else if (s[j] == '[') corchete++;
            else if (s[j] == ']' && corchete > 0) corchete--;
            else if (s[j] == '>' && corchete == 0) break;
        }
        t->tipo = BV_T_OTRO; t->fim = L->i = j < n ? j + 1 : n;
        return;
    }
    if (d == '?') {
        int j = i + 2;
        while (j + 1 < n && !(s[j] == '?' && s[j + 1] == '>')) j++;
        t->tipo = BV_T_OTRO; t->fim = L->i = j + 1 < n ? j + 2 : n;
        return;
    }
    if (d == '/' || bv_letra(d) || d == '_' || d == ':') {
        int f = bv_fin_etiqueta(s + i, n - i);
        int cierra = d == '/';
        if (f < 0) { t->tipo = BV_T_OTRO; t->fim = L->i = n; return; }
        int a = i + 1 + cierra, b = a;
        while (b < i + f && !bv_espacio((unsigned char)s[b]) && s[b] != '/' && s[b] != '>') b++;
        t->nom = a; t->nomn = b - a;
        t->fim = L->i = i + f + 1;
        if (cierra) t->tipo = BV_T_FINAL;
        else if (s[i + f - 1] == '/') t->tipo = BV_T_VACIO;
        else t->tipo = BV_T_INI;
        return;
    }
    t->tipo = BV_T_TEXTO; t->fim = L->i = i + 1;   /* «<» suelto */
}

/* Nombre sin prefijo, en minúsculas (hasta 19 letras), y el prefijo (hasta 11). */
BV_FN void bv_nombre_local(const char *s, int a, int n, char *loc, char *pref)
{
    int p = -1;
    for (int i = 0; i < n; i++) if (s[a + i] == ':') p = i;
    int ini = p + 1, ln = n - ini;
    if (ln > 19) ln = 19;
    for (int i = 0; i < ln; i++) loc[i] = (char)bv_minus((unsigned char)s[a + ini + i]);
    loc[ln] = 0;
    int pn = p > 0 ? p : 0;
    if (pn > 11) pn = 11;
    for (int i = 0; i < pn; i++) pref[i] = (char)bv_minus((unsigned char)s[a + i]);
    pref[pn] = 0;
}

/* Valor del atributo «nombre» (sin prefijo, sin distinguir mayúsculas) de la etiqueta que ocupa tag[0..n). Lo
 * decodifica (entidades) y lo deja en UTF-8. Devuelve 1 si estaba. */
BV_FN int bv_atributo(const char *tag, int n, const char *nombre, char *o, int max)
{
    int i = 1;
    while (i < n && !bv_espacio((unsigned char)tag[i]) && tag[i] != '>' && tag[i] != '/') i++;
    while (i < n) {
        while (i < n && (bv_espacio((unsigned char)tag[i]) || tag[i] == '/')) i++;
        if (i >= n || tag[i] == '>') break;
        int a = i;
        while (i < n && tag[i] != '=' && !bv_espacio((unsigned char)tag[i]) && tag[i] != '>' && tag[i] != '/') i++;
        int an = i - a;
        while (i < n && bv_espacio((unsigned char)tag[i])) i++;
        int v0 = i, v1 = i, tiene = 0;
        if (i < n && tag[i] == '=') {
            i++;
            while (i < n && bv_espacio((unsigned char)tag[i])) i++;
            tiene = 1;
            if (i < n && (tag[i] == '"' || tag[i] == '\'')) {
                char q = tag[i++];
                v0 = i;
                while (i < n && tag[i] != q) i++;
                v1 = i;
                if (i < n) i++;
            } else {
                v0 = i;
                while (i < n && !bv_espacio((unsigned char)tag[i]) && tag[i] != '>') i++;
                v1 = i;
            }
        }
        int p = 0;   /* nombre sin prefijo */
        for (int q = 0; q < an; q++) if (tag[a + q] == ':') p = q + 1;
        if (tiene && bv_igual(tag + a + p, an - p, nombre)) {
            /* decodifica las entidades a mano: el búfer bv_tmp lo usan las fases de texto */
            int k = 0;
            for (int q = v0; q < v1 && k < max - 5; ) {
                unsigned cp;
                if (tag[q] == '&') {
                    int u = bv_entidad(tag + q + 1, v1 - q - 1, &cp, 0);
                    if (u) { k += bv_utf8_enc(cp, o + k); q += 1 + u; continue; }
                }
                o[k++] = tag[q++];
            }
            o[k] = 0;
            return 1;
        }
    }
    if (max > 0) o[0] = 0;
    return 0;
}

/* ------------------------------------------------------------------ el analizador de feeds */

enum { BV_C_TIT = 1, BV_C_ENL, BV_C_GUID, BV_C_FECHA, BV_C_FECHA2, BV_C_DESC, BV_C_CONT, BV_C_ORIG, BV_C_CTIT, BV_C_CENL, BV_C_MAX };

typedef struct {
    int ini[BV_C_MAX], fin[BV_C_MAX];   /* rangos del fuente por campo (ini < 0: no visto) */
    char enl_atom[BV_ENL];              /* <link href> de Atom */
    char about[BV_ENL];                 /* rdf:about de RSS 1.0 */
    char origen[BV_ENL];
} bv_item_t;

BV_FN void bv_item_limpiar(bv_item_t *it)
{
    for (int c = 0; c < BV_C_MAX; c++) { it->ini[c] = -1; it->fin[c] = -1; }
    it->enl_atom[0] = it->about[0] = it->origen[0] = 0;
}

/* Cierra el artículo: convierte los rangos en texto. Devuelve 1 si hay algo que guardar. */
BV_FN int bv_item_cerrar(const char *s, const bv_item_t *it, bv_art_t *a, int lat1)
{
    memset(a, 0, sizeof *a);
    if (it->ini[BV_C_TIT] >= 0) bv_campo_texto(s + it->ini[BV_C_TIT], it->fin[BV_C_TIT] - it->ini[BV_C_TIT], a->titulo, BV_TIT, 1, lat1);
    int d = it->ini[BV_C_DESC] >= 0 ? BV_C_DESC : -1, c = it->ini[BV_C_CONT] >= 0 ? BV_C_CONT : -1;
    if (d >= 0) bv_campo_texto(s + it->ini[d], it->fin[d] - it->ini[d], a->resumen, BV_RESUMEN, 0, lat1);
    if (!a->resumen[0] && c >= 0) bv_campo_texto(s + it->ini[c], it->fin[c] - it->ini[c], a->resumen, BV_RESUMEN, 0, lat1);
    if (it->origen[0]) bv_utf8_a_latin1(it->origen, bv_long(it->origen), a->enlace, BV_ENL);
    else if (it->enl_atom[0]) bv_utf8_a_latin1(it->enl_atom, bv_long(it->enl_atom), a->enlace, BV_ENL);
    else if (it->ini[BV_C_ENL] >= 0) bv_campo_simple(s + it->ini[BV_C_ENL], it->fin[BV_C_ENL] - it->ini[BV_C_ENL], a->enlace, BV_ENL, lat1);
    if (!a->enlace[0] && it->about[0]) bv_utf8_a_latin1(it->about, bv_long(it->about), a->enlace, BV_ENL);
    if (it->ini[BV_C_GUID] >= 0) bv_campo_simple(s + it->ini[BV_C_GUID], it->fin[BV_C_GUID] - it->ini[BV_C_GUID], a->guid, BV_GUID, lat1);
    if (!a->guid[0]) bv_copiar(a->guid, BV_GUID, a->enlace[0] ? a->enlace : a->titulo, bv_long(a->enlace[0] ? a->enlace : a->titulo));
    int f1 = it->ini[BV_C_FECHA] >= 0 ? BV_C_FECHA : -1, f2 = it->ini[BV_C_FECHA2] >= 0 ? BV_C_FECHA2 : -1;
    if (f1 >= 0) {
        char t[80];
        bv_campo_simple(s + it->ini[f1], it->fin[f1] - it->ini[f1], t, sizeof t, lat1);
        a->fecha = bv_fecha(t, bv_long(t));
    }
    if (!a->fecha && f2 >= 0) {
        char t[80];
        bv_campo_simple(s + it->ini[f2], it->fin[f2] - it->ini[f2], t, sizeof t, lat1);
        a->fecha = bv_fecha(t, bv_long(t));
    }
    if (!a->titulo[0] && a->resumen[0]) {   /* sin título: el principio del texto */
        int k = 0;
        while (a->resumen[k] && a->resumen[k] != '\n' && k < 70) k++;
        bv_copiar(a->titulo, BV_TIT, a->resumen, k);
        if (a->resumen[k] && k >= 70) { int l = bv_long(a->titulo); if (l + 3 < BV_TIT) { a->titulo[l] = a->titulo[l + 1] = a->titulo[l + 2] = '.'; a->titulo[l + 3] = 0; } }
    }
    return a->titulo[0] || a->resumen[0] || a->enlace[0];
}

/* Qué campo del artículo es esta etiqueta (hija directa del artículo), o 0. */
BV_FN int bv_campo_de(const char *nm, const char *pref, int atom)
{
    int sin = pref[0] == 0;
    if (sin && bv_igual(nm, bv_long(nm), "title")) return BV_C_TIT;
    if (sin && bv_igual(nm, bv_long(nm), "link")) return BV_C_ENL;
    if (sin && (bv_igual(nm, bv_long(nm), "guid") || (atom && bv_igual(nm, bv_long(nm), "id")))) return BV_C_GUID;
    if (bv_igual(nm, bv_long(nm), "pubdate") || bv_igual(nm, bv_long(nm), "published") || bv_igual(nm, bv_long(nm), "issued") ||
        (bv_igual(nm, bv_long(nm), "date") && (sin || pref[0] == 'd')) || (bv_igual(nm, bv_long(nm), "created") && (sin || pref[0] == 'd')))
        return BV_C_FECHA;
    if (bv_igual(nm, bv_long(nm), "updated") || bv_igual(nm, bv_long(nm), "modified")) return BV_C_FECHA2;
    if (sin && (bv_igual(nm, bv_long(nm), "description") || bv_igual(nm, bv_long(nm), "summary"))) return BV_C_DESC;
    if ((sin && bv_igual(nm, bv_long(nm), "content")) || (!sin && bv_igual(nm, bv_long(nm), "encoded"))) return BV_C_CONT;
    if (!sin && bv_igual(nm, bv_long(nm), "origlink")) return BV_C_ORIG;
    return 0;
}

/* Analiza un feed RSS 2.0, RSS 1.0/RDF o Atom. Rellena info y hasta max artículos en arts. Devuelve BV_OK,
 * BV_NO_FEED (no es un feed: HTML u otra cosa) o BV_VACIO (no hay datos). Un fichero cortado o mal cerrado
 * entrega lo que haya leído. */
BV_FN int bv_analizar(const char *s, int n, bv_info_t *info, bv_art_t *arts, int max)
{
    memset(info, 0, sizeof *info);
    int i0 = 0;
    if (n >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) i0 = 3;
    {
        int a = i0;
        while (a < n && bv_espacio((unsigned char)s[a])) a++;
        if (a >= n) return BV_VACIO;
        if (a + 5 < n && bv_igual(s + a, 5, "<?xml")) {
            int f = a, lim = n < a + 300 ? n : a + 300;
            while (f < lim && s[f] != '>') f++;
            if (bv_buscar(s + a, f - a, "8859-1") >= 0 || bv_buscar(s + a, f - a, "latin1") >= 0 || bv_buscar(s + a, f - a, "1252") >= 0 ||
                bv_buscar(s + a, f - a, "8859-15") >= 0)
                info->lat1 = 1;
        }
    }
    bv_lex_t L = { s, n, i0 };
    char pn[BV_PROF][20];
    int pila = 0, exceso = 0;
    int formato = 0, item_prof = 0, cap = 0, cap_prof = 0, cap_ini = 0;
    bv_item_t it;
    bv_item_limpiar(&it);
    bv_tok_t t;
    for (;;) {
        bv_sig(&L, &t);
        if (t.tipo == BV_T_FIN) break;
        if (t.tipo == BV_T_INI || t.tipo == BV_T_VACIO) {
            char nm[20], pref[12];
            bv_nombre_local(s, t.nom, t.nomn, nm, pref);
            int prof = pila + 1;
            int campo = 0;
            if (!formato) {
                if (bv_igual(nm, bv_long(nm), "rss")) formato = BV_F_RSS;
                else if (bv_igual(nm, bv_long(nm), "rdf")) formato = BV_F_RDF;
                else if (bv_igual(nm, bv_long(nm), "feed")) formato = BV_F_ATOM;
                else return BV_NO_FEED;
                info->formato = formato;
            } else if (!cap) {
                int atom = formato == BV_F_ATOM;
                if (!item_prof) {
                    if ((!atom && bv_igual(nm, bv_long(nm), "item") && !pref[0]) || (atom && bv_igual(nm, bv_long(nm), "entry"))) {
                        if (t.tipo == BV_T_INI) {
                            item_prof = prof;
                            bv_item_limpiar(&it);
                            char tmp[BV_ENL];
                            if (bv_atributo(s + t.ini, t.fim - t.ini, "about", tmp, sizeof tmp)) bv_copiar(it.about, BV_ENL, tmp, bv_long(tmp));
                        }
                    } else if (pila >= 1 && !pref[0]) {
                        const char *padre = pn[pila - 1];
                        int hijo_canal = atom ? (pila == 1 && bv_igual(padre, bv_long(padre), "feed")) : bv_igual(padre, bv_long(padre), "channel");
                        if (hijo_canal && !info->titulo[0] && bv_igual(nm, bv_long(nm), "title")) campo = BV_C_CTIT;
                        else if (hijo_canal && bv_igual(nm, bv_long(nm), "link")) {
                            char href[BV_ENL], rel[24];
                            if (atom && bv_atributo(s + t.ini, t.fim - t.ini, "href", href, sizeof href)) {
                                int r = bv_atributo(s + t.ini, t.fim - t.ini, "rel", rel, sizeof rel);
                                if (!info->enlace[0] && (!r || bv_igual(rel, bv_long(rel), "alternate")))
                                    bv_utf8_a_latin1(href, bv_long(href), info->enlace, BV_ENL);
                            } else if (!atom) campo = BV_C_CENL;
                        }
                    }
                } else if (prof == item_prof + 1) {
                    campo = bv_campo_de(nm, pref, atom);
                    if (campo == BV_C_ENL) {
                        char href[BV_ENL], rel[24];
                        if (bv_atributo(s + t.ini, t.fim - t.ini, "href", href, sizeof href)) {
                            campo = 0;
                            int r = bv_atributo(s + t.ini, t.fim - t.ini, "rel", rel, sizeof rel);
                            if (!it.enl_atom[0] && (!r || bv_igual(rel, bv_long(rel), "alternate")))
                                bv_copiar(it.enl_atom, BV_ENL, href, bv_long(href));
                        } else if (pref[0]) campo = 0;
                    }
                    if (campo && it.ini[campo] >= 0) campo = 0;   /* vale el primero */
                }
            }
            if (t.tipo == BV_T_INI) {
                if (pila < BV_PROF) { bv_copiar(pn[pila], 20, nm, bv_long(nm)); pila++; }
                else exceso++;
                if (campo) { cap = campo; cap_prof = pila; cap_ini = t.fim; }
            }
            continue;
        }
        if (t.tipo == BV_T_FINAL) {
            if (exceso > 0) { exceso--; continue; }
            char nm[20], pref[12];
            bv_nombre_local(s, t.nom, t.nomn, nm, pref);
            int k = -1;
            for (int q = pila - 1; q >= 0; q--) if (bv_igual(pn[q], bv_long(pn[q]), nm)) { k = q; break; }
            if (k < 0) continue;
            pila = k;
            if (cap && pila < cap_prof) {
                int a = cap_ini, b = t.ini;
                if (cap == BV_C_CTIT) bv_campo_texto(s + a, b - a, info->titulo, BV_TIT, 1, info->lat1);
                else if (cap == BV_C_CENL) { if (!info->enlace[0]) bv_campo_simple(s + a, b - a, info->enlace, BV_ENL, info->lat1); }
                else if (cap == BV_C_ORIG) {
                    char tmp[BV_ENL];
                    bv_campo_simple(s + a, b - a, tmp, sizeof tmp, info->lat1);
                    int l = bv_long(tmp);
                    bv_copiar(it.origen, BV_ENL, tmp, l);
                } else { it.ini[cap] = a; it.fin[cap] = b; }
                cap = 0;
            }
            if (item_prof && pila < item_prof) {
                if (info->n < max && bv_item_cerrar(s, &it, &arts[info->n], info->lat1)) info->n++;
                item_prof = 0;
                bv_item_limpiar(&it);
            }
        }
    }
    if (!formato) return BV_NO_FEED;
    if (cap && cap != BV_C_CTIT && cap != BV_C_CENL && cap != BV_C_ORIG && item_prof) { it.ini[cap] = cap_ini; it.fin[cap] = n; }
    if (item_prof && info->n < max && bv_item_cerrar(s, &it, &arts[info->n], info->lat1)) info->n++;   /* cortado: se aprovecha lo leído */
    return BV_OK;
}

/* ------------------------------------------------------------------ descubrimiento (página HTML con <link rel="alternate">) */

/* Busca en un documento HTML el enlace al feed. Deja la dirección (Latin-1, sin resolver) en href. 1 = hay. */
BV_FN int bv_descubrir(const char *s, int n, char *href, int max)
{
    bv_lex_t L = { s, n, 0 };
    bv_tok_t t;
    int hasta = n < 600000 ? n : 600000;
    L.n = hasta;
    for (;;) {
        bv_sig(&L, &t);
        if (t.tipo == BV_T_FIN) break;
        if (t.tipo != BV_T_INI && t.tipo != BV_T_VACIO) continue;
        if (bv_igual(s + t.nom, t.nomn, "body")) break;
        if (!bv_igual(s + t.nom, t.nomn, "link")) continue;
        char rel[64], tipo[64], h[BV_ENL];
        if (!bv_atributo(s + t.ini, t.fim - t.ini, "rel", rel, sizeof rel) || bv_buscar(rel, bv_long(rel), "alternate") < 0) continue;
        if (!bv_atributo(s + t.ini, t.fim - t.ini, "type", tipo, sizeof tipo)) continue;
        if (bv_buscar(tipo, bv_long(tipo), "rss") < 0 && bv_buscar(tipo, bv_long(tipo), "atom") < 0) continue;
        if (!bv_atributo(s + t.ini, t.fim - t.ini, "href", h, sizeof h) || !h[0]) continue;
        bv_utf8_a_latin1(h, bv_long(h), href, max);
        return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ OPML */

/* Recorre un OPML y llama a cb(ctx, nombre, url) por cada «outline» con xmlUrl. Devuelve cuántos. */
BV_FN int bv_opml_leer(const char *s, int n, void (*cb)(void *ctx, const char *nombre, const char *url), void *ctx)
{
    bv_lex_t L = { s, n, 0 };
    bv_tok_t t;
    int cuenta = 0;
    for (;;) {
        bv_sig(&L, &t);
        if (t.tipo == BV_T_FIN) break;
        if ((t.tipo != BV_T_INI && t.tipo != BV_T_VACIO) || !bv_igual(s + t.nom, t.nomn, "outline")) continue;
        char url[BV_ENL], nom[BV_TIT * 2], u8[BV_ENL], n8[BV_TIT];
        if (!bv_atributo(s + t.ini, t.fim - t.ini, "xmlUrl", url, sizeof url) || !url[0]) continue;
        if (!bv_atributo(s + t.ini, t.fim - t.ini, "title", nom, sizeof nom) || !nom[0])
            if (!bv_atributo(s + t.ini, t.fim - t.ini, "text", nom, sizeof nom)) nom[0] = 0;
        bv_utf8_a_latin1(url, bv_long(url), u8, sizeof u8);
        bv_utf8_a_latin1(nom, bv_long(nom), n8, sizeof n8);
        cb(ctx, n8, u8);
        cuenta++;
    }
    return cuenta;
}

/* Escribe un OPML 2.0 con las fuentes dadas. Devuelve su longitud, o -1 si no cabe. */
BV_FN int bv_opml_escribir(char *o, int max, int n, const char *const *nombres, const char *const *urls)
{
    static const char cab[] = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<opml version=\"2.0\">\n<head><title>Benteveo</title></head>\n<body>\n";
    static const char pie[] = "</body>\n</opml>\n";
    int k = 0;
    for (int i = 0; cab[i]; i++) { if (k >= max - 1) return -1; o[k++] = cab[i]; }
    for (int f = 0; f < n; f++) {
        char a[BV_TIT * 6 + 8], b[BV_ENL * 6 + 8];
        if (bv_latin1_a_xml(nombres[f], a, sizeof a) < 0 || bv_latin1_a_xml(urls[f], b, sizeof b) < 0) continue;
        const char *p1 = "<outline type=\"rss\" text=\"", *p2 = "\" title=\"", *p3 = "\" xmlUrl=\"", *p4 = "\"/>\n";
        const char *partes[8] = { p1, a, p2, a, p3, b, p4, 0 };
        for (int q = 0; partes[q]; q++)
            for (const char *c = partes[q]; *c; c++) { if (k >= max - 1) return -1; o[k++] = *c; }
    }
    for (int i = 0; pie[i]; i++) { if (k >= max - 1) return -1; o[k++] = pie[i]; }
    o[k] = 0;
    return k;
}

/* ------------------------------------------------------------------ los ficheros de Benteveo */

/* Un texto con \ \n \t \r escapados, para que cada artículo sea una línea. Devuelve los bytes escritos, o -1. */
BV_FN int bv_esc(const char *s, char *o, int max)
{
    int k = 0;
    for (int i = 0; s[i]; i++) {
        unsigned char c = (unsigned char)s[i];
        const char *r = 0;
        char u[2] = { 0, 0 };
        if (c == '\\') r = "\\\\";
        else if (c == '\n') r = "\\n";
        else if (c == '\t') r = "\\t";
        else if (c == '\r') r = "\\r";
        else if (c < 0x20) { u[0] = ' '; r = u; }
        if (r) { for (; *r; r++) { if (k >= max - 1) return -1; o[k++] = *r; } }
        else { if (k >= max - 1) return -1; o[k++] = (char)c; }
    }
    o[k] = 0;
    return k;
}

/* Deshace bv_esc en el sitio. */
BV_FN void bv_desesc(char *s)
{
    int k = 0;
    for (int i = 0; s[i]; i++) {
        if (s[i] == '\\' && s[i + 1]) {
            i++;
            s[k++] = s[i] == 'n' ? '\n' : s[i] == 't' ? '\t' : s[i] == 'r' ? '\r' : s[i];
        } else s[k++] = s[i];
    }
    s[k] = 0;
}

BV_FN int bv_num(char *o, unsigned v)
{
    char t[12];
    int n = 0, k = 0;
    do { t[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n) o[k++] = t[--n];
    return k;
}

BV_FN unsigned bv_leer_num(const char *s)
{
    unsigned v = 0;
    while (*s >= '0' && *s <= '9') v = v * 10 + (unsigned)(*s++ - '0');
    return v;
}

/* Una línea de la caché: fecha TAB leído TAB guid TAB título TAB enlace TAB resumen NL. Devuelve su longitud, o -1. */
BV_FN int bv_art_linea(const bv_art_t *a, char *o, int max)
{
    int k = 0;
    if (max < 64) return -1;
    k += bv_num(o + k, a->fecha);
    o[k++] = '\t';
    o[k++] = a->leido ? '1' : '0';
    const char *campos[4] = { a->guid, a->titulo, a->enlace, a->resumen };
    for (int c = 0; c < 4; c++) {
        o[k++] = '\t';
        int m = bv_esc(campos[c], o + k, max - k - 2);
        if (m < 0) return -1;
        k += m;
    }
    o[k++] = '\n';
    o[k] = 0;
    return k;
}

/* Lee una línea (modificándola) hacia a. Devuelve 1 si era válida. */
BV_FN int bv_art_de_linea(char *l, bv_art_t *a)
{
    char *f[6];
    int nf = 0;
    f[nf++] = l;
    for (char *p = l; *p && nf < 6; p++)
        if (*p == '\t') { *p = 0; f[nf++] = p + 1; }
    if (nf < 6) return 0;
    memset(a, 0, sizeof *a);
    a->fecha = bv_leer_num(f[0]);
    a->leido = f[1][0] == '1';
    for (int c = 2; c < 6; c++) bv_desesc(f[c]);
    bv_copiar(a->guid, BV_GUID, f[2], bv_long(f[2]));
    bv_copiar(a->titulo, BV_TIT, f[3], bv_long(f[3]));
    bv_copiar(a->enlace, BV_ENL, f[4], bv_long(f[4]));
    bv_copiar(a->resumen, BV_RESUMEN, f[5], bv_long(f[5]));
    return 1;
}

/* La caché entera (buf se modifica). Devuelve cuántos artículos leyó. */
BV_FN int bv_cache_leer(char *buf, int n, bv_art_t *arts, int max)
{
    int cuenta = 0, i = 0;
    while (i < n && cuenta < max) {
        int f = i;
        while (f < n && buf[f] != '\n') f++;
        char guarda = f < n ? buf[f] : 0;
        if (f < n) buf[f] = 0;
        else if (f == n) { /* última línea sin salto: el búfer debe tener sitio para el cero (lo garantiza el que llama) */ buf[n] = 0; }
        if (f > i && bv_art_de_linea(buf + i, &arts[cuenta])) cuenta++;
        if (f < n) buf[f] = guarda;
        i = f + 1;
    }
    return cuenta;
}

typedef struct {
    int      id, noleidos, total;
    uint32_t ult_ok;               /* última descarga buena (UTC) */
    char     url[BV_ENL];
    char     nombre[BV_TIT];
    char     error[96];            /* último error de descarga (solo en memoria) */
} bv_fuente_t;

BV_FN int bv_fuente_linea(const bv_fuente_t *f, char *o, int max)
{
    int k = 0;
    if (max < 64) return -1;
    k += bv_num(o + k, (unsigned)f->id); o[k++] = '\t';
    k += bv_num(o + k, (unsigned)f->noleidos); o[k++] = '\t';
    k += bv_num(o + k, (unsigned)f->total); o[k++] = '\t';
    k += bv_num(o + k, f->ult_ok); o[k++] = '\t';
    int m = bv_esc(f->url, o + k, max - k - 2);
    if (m < 0) return -1;
    k += m; o[k++] = '\t';
    m = bv_esc(f->nombre, o + k, max - k - 2);
    if (m < 0) return -1;
    k += m; o[k++] = '\n'; o[k] = 0;
    return k;
}

BV_FN int bv_fuente_de_linea(char *l, bv_fuente_t *f)
{
    char *c[6];
    int nc = 0;
    c[nc++] = l;
    for (char *p = l; *p && nc < 6; p++)
        if (*p == '\t') { *p = 0; c[nc++] = p + 1; }
    if (nc < 6) return 0;
    memset(f, 0, sizeof *f);
    f->id = (int)bv_leer_num(c[0]);
    f->noleidos = (int)bv_leer_num(c[1]);
    f->total = (int)bv_leer_num(c[2]);
    f->ult_ok = bv_leer_num(c[3]);
    bv_desesc(c[4]); bv_desesc(c[5]);
    bv_copiar(f->url, BV_ENL, c[4], bv_long(c[4]));
    bv_copiar(f->nombre, BV_TIT, c[5], bv_long(c[5]));
    return f->id > 0 && f->url[0];
}

/* ------------------------------------------------------------------ fusión de artículos */

/* Mezcla los artículos recién descargados (nuevos) con los que ya había (viejos): conserva el «leído» de los que ya
 * estaban, añade lo nuevo y deja los más recientes primero, con un tope de max. El resultado va a sal; devuelve
 * cuántos y, en *nuevos, cuántos no estaban. Los artículos sin fecha toman la hora de ahora (la primera vez que se
 * ven) para que el orden sea estable. */
BV_FN int bv_fusionar(const bv_art_t *viejos, int nv, const bv_art_t *nuevos, int nn, bv_art_t *sal, int max, uint32_t ahora, int *n_nuevos)
{
    int k = 0, hay_nuevos = 0;
    for (int i = 0; i < nn && k < max; i++) {
        sal[k] = nuevos[i];
        int visto = 0;
        for (int j = 0; j < nv; j++)
            if (bv_igual(viejos[j].guid, bv_long(viejos[j].guid), nuevos[i].guid) && viejos[j].guid[0]) {
                sal[k].leido = viejos[j].leido;
                if (!sal[k].fecha) sal[k].fecha = viejos[j].fecha;
                visto = 1;
                break;
            }
        if (!visto) { hay_nuevos++; if (!sal[k].fecha) sal[k].fecha = ahora; }
        k++;
    }
    for (int j = 0; j < nv && k < max; j++) {
        int esta = 0;
        for (int i = 0; i < nn; i++)
            if (viejos[j].guid[0] && bv_igual(viejos[j].guid, bv_long(viejos[j].guid), nuevos[i].guid)) { esta = 1; break; }
        if (!esta) sal[k++] = viejos[j];
    }
    /* más recientes primero (inserción estable: los feeds suelen venir ya ordenados) */
    for (int i = 1; i < k; i++) {
        if (sal[i].fecha <= sal[i - 1].fecha) continue;
        bv_art_t tmp = sal[i];
        int j = i;
        while (j > 0 && sal[j - 1].fecha < tmp.fecha) { sal[j] = sal[j - 1]; j--; }
        sal[j] = tmp;
    }
    if (n_nuevos) *n_nuevos = hay_nuevos;
    return k;
}

#endif
