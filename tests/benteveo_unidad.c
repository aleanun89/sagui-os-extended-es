// SPDX-License-Identifier: GPL-3.0-only
/* benteveo_unidad.c - pruebas en el anfitrión del analizador de Benteveo (D615, h613 parte 0).
 *
 * Se compila con -DSAGUI_HOST y userland/programas/benteveo_feed.h (lo hace tests/h613_benteveo.py, con
 * AddressSanitizer y UBSan) y se ejecuta con la carpeta de los ejemplos sintéticos: tests/datos_benteveo.
 * Comprueba RSS 2.0, RSS 1.0/RDF y Atom, las fechas, el texto de HTML, las entidades, Latin-1, el descubrimiento
 * de feeds en una página, OPML (leer y escribir), los ficheros de la caché y de las fuentes, la fusión de
 * artículos y que ningún fichero roto (truncado en cada longitud, con bytes cambiados, binario) cuelgue o se salga. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "benteveo_feed.h"

static int fallos, pruebas;
#define VER(c, ...) do { pruebas++; if (!(c)) { fallos++; printf("FALLO %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

static char *leer(const char *dir, const char *nombre, int *n)
{
    char ruta[600];
    snprintf(ruta, sizeof ruta, "%s/%s", dir, nombre);
    FILE *f = fopen(ruta, "rb");
    if (!f) { printf("FALLO: no existe %s\n", ruta); fallos++; *n = 0; return NULL; }
    fseek(f, 0, SEEK_END);
    long t = ftell(f);
    fseek(f, 0, SEEK_SET);
    char *b = malloc((size_t)t + 8);
    *n = (int)fread(b, 1, (size_t)t, f);
    memset(b + *n, 0, 8);
    fclose(f);
    return b;
}

static bv_art_t arts[64];
static bv_info_t info;

static void fechas(void)
{
    struct { const char *s; uint32_t esp; } c[] = {
        { "Tue, 10 Jun 2025 04:00:00 +0200", 1749520800u },
        { "Tue, 10 Jun 2025 02:00:00 GMT", 1749520800u },
        { "10 Jun 2025 02:00 UT", 1749520800u },
        { "Tue, 10 Jun 2025 02:00:00 Z", 1749520800u },
        { "Mon, 09 Jun 25 12:00 GMT", 1749470400u },
        { "Tue, 10 Jun 2025 00:00:00 EDT", 1749528000u },
        { "Tue, 10 Jun 2025 00:00:00 PST", 1749542400u },
        { "2025-06-10T02:00:00Z", 1749520800u },
        { "2025-06-10T04:00:00+02:00", 1749520800u },
        { "2025-06-10T04:00:00.987+0200", 1749520800u },
        { "2025-06-09T22:00:00-04:00", 1749520800u },
        { "2025-06-10 02:00:00", 1749520800u },
        { "  2025-06-10T02:00:00Z  ", 1749520800u },
        { "2025-06-10", 1749513600u },
        { "1970-01-02T00:00:00Z", 86400u },
        { "2038-01-19T03:14:08Z", 2147483648u },
        { "10 Ene 2025 10:00:00 GMT", 1736503200u },
        { "", 0 }, { "ayer", 0 }, { "2025-13-40T00:00:00Z", 0 }, { "Tue, 31 Foo 2025 10:00 GMT", 0 }, { "1969-12-31T23:59:59Z", 0 },
        { "Tue, 10 Jun 2025 25:00:00 GMT", 0 }, { "2025-06-10T", 0 }, { "9999-01-01T00:00:00Z", 0 }, { "Tue,", 0 },
    };
    for (unsigned i = 0; i < sizeof c / sizeof c[0]; i++) {
        uint32_t v = bv_fecha(c[i].s, (int)strlen(c[i].s));
        VER(v == c[i].esp, "fecha «%s»: %u, esperado %u", c[i].s, v, c[i].esp);
    }
}

static void texto(void)
{
    char o[256];
    const char *dbl = "&lt;p&gt;Hola&amp;nbsp;&lt;b&gt;mundo&lt;/b&gt;&lt;/p&gt;";
    bv_campo_texto(dbl, (int)strlen(dbl), o, sizeof o, 0, 0);
    VER(strcmp(o, "Hola mundo") == 0, "doble escapado: «%s»", o);
    const char *h = "<p>Uno</p><p>Dos<br>tres</p><ul><li>a</li><li>b</li></ul><!-- no --><style>p{}</style>fin";
    bv_html_a_texto(h, (int)strlen(h), o, sizeof o, 0);
    VER(strcmp(o, "Uno\n\nDos\ntres\n\n- a\n- b\n\nfin") == 0, "bloques: «%s»", o);
    bv_html_a_texto(h, (int)strlen(h), o, sizeof o, 1);
    VER(strcmp(o, "Uno Dos tres a b fin") == 0, "una línea: «%s»", o);
    const char *e = "caf&eacute; &copy; &#233; &#xE9; &euro;5 &hellip; &mdash; &foo; &amp";
    bv_html_a_texto(e, (int)strlen(e), o, sizeof o, 1);
    VER(strcmp(o, "caf\xe9 \xa9 \xe9 \xe9 EUR5 ... - &foo; &amp") == 0, "entidades: «%s»", o);
    const char *u = "\xc3\xb1" "and\xc3\xba \xe2\x80\x9chola\xe2\x80\x9d \xe2\x80\x98x\xe2\x80\x99 \xe4\xb8\xad \xf0\x9f\x98\x80 fin";
    bv_html_a_texto(u, (int)strlen(u), o, sizeof o, 1);
    VER(strcmp(o, "\xf1" "and\xfa \"hola\" 'x' ? fin") == 0, "UTF-8 a Latin-1: «%s»", o);
    const char *cd = "<![CDATA[<b>x</b> & y]]> z";
    bv_campo_texto(cd, (int)strlen(cd), o, sizeof o, 1, 0);
    VER(strcmp(o, "x & y z") == 0, "CDATA: «%s»", o);
    const char *lt = "a < b y 3 <= 4";
    bv_html_a_texto(lt, (int)strlen(lt), o, sizeof o, 1);
    VER(strcmp(o, "a < b y 3 <= 4") == 0, "menor suelto: «%s»", o);
    char corto[8];
    int k = bv_html_a_texto("0123456789", 10, corto, sizeof corto, 1);
    VER(k == 7 && strcmp(corto, "0123456") == 0, "tope de salida: «%s»", corto);
    VER(bv_html_a_texto("x", 1, corto, 1, 1) == 0 && corto[0] == 0, "salida de un byte");
}

static void rss2(const char *dir)
{
    int n;
    char *d = leer(dir, "rss2.xml", &n);
    if (!d) return;
    int r = bv_analizar(d, n, &info, arts, 64);
    VER(r == BV_OK && info.formato == BV_F_RSS, "rss2: formato %d", info.formato);
    VER(strcmp(info.titulo, "Noticias de Prueba & M\xe1s") == 0, "título del feed: «%s»", info.titulo);
    VER(strcmp(info.enlace, "http://ejemplo.invalid/") == 0, "enlace del feed: «%s»", info.enlace);
    VER(info.n == 4, "rss2: %d artículos", info.n);
    VER(strcmp(arts[0].titulo, "Primer art\xed" "culo: \xa1Hola, mundo!") == 0, "título 1: «%s»", arts[0].titulo);
    VER(strcmp(arts[0].enlace, "http://ejemplo.invalid/a/1") == 0, "enlace 1: «%s»", arts[0].enlace);
    VER(strcmp(arts[0].guid, "id-0001") == 0, "guid 1: «%s»", arts[0].guid);
    VER(arts[0].fecha == 1749520800u, "fecha 1: %u", arts[0].fecha);
    VER(strstr(arts[0].resumen, "Primer p\xe1rrafo con negrita y un enlace.\n\nSegundo p\xe1rrafo & m\xe1s 'comillas' y \xe9xito.\n\n- uno\n- dos") == arts[0].resumen,
        "resumen 1: «%s»", arts[0].resumen);
    VER(!strstr(arts[0].resumen, "no debe salir") && !strstr(arts[0].resumen, "<"), "el script no sale en el resumen");
    VER(strcmp(arts[1].titulo, "Segundo & formato") == 0, "título 2: «%s»", arts[1].titulo);
    VER(strcmp(arts[1].enlace, "http://ejemplo.invalid/a/2") == 0, "enlace 2 sin espacios: «%s»", arts[1].enlace);
    VER(arts[1].fecha == 1749493802u, "dc:date: %u", arts[1].fecha);
    VER(strcmp(arts[1].resumen, "Texto escapado con 3 < 5 y \"comillas\"") == 0, "resumen escapado: «%s»", arts[1].resumen);
    VER(strcmp(arts[2].titulo, "Sin descripci\xf3n ni fecha") == 0 && arts[2].fecha == 0 && arts[2].resumen[0] == 0, "artículo 3");
    VER(strcmp(arts[2].guid, "http://ejemplo.invalid/a/3") == 0, "guid de reserva = enlace: «%s»", arts[2].guid);
    VER(strncmp(arts[3].titulo, "Solo descripci\xf3n, sin t\xedtulo: este texto", 40) == 0, "título de reserva: «%s»", arts[3].titulo);
    VER(arts[3].fecha == 1749470400u && strcmp(arts[3].guid, "g-4") == 0, "artículo 4: %u «%s»", arts[3].fecha, arts[3].guid);
    r = bv_analizar(d, n, &info, arts, 2);
    VER(r == BV_OK && info.n == 2, "tope de artículos: %d", info.n);
    free(d);
}

static void rdf(const char *dir)
{
    int n;
    char *d = leer(dir, "rdf.xml", &n);
    if (!d) return;
    int r = bv_analizar(d, n, &info, arts, 64);
    VER(r == BV_OK && info.formato == BV_F_RDF && info.n == 2, "rdf: %d formato %d n %d", r, info.formato, info.n);
    VER(strcmp(info.titulo, "Feed RDF") == 0 && strcmp(info.enlace, "http://rdf.invalid/") == 0, "rdf canal: «%s» «%s»", info.titulo, info.enlace);
    VER(strcmp(arts[0].titulo, "Elemento RDF uno") == 0 && strcmp(arts[0].resumen, "Descripci\xf3n RDF") == 0, "rdf 1: «%s»", arts[0].titulo);
    VER(arts[0].fecha == bv_fecha("2025-01-02T02:04:05Z", 20), "rdf fecha con desvío: %u", arts[0].fecha);
    VER(strcmp(arts[1].enlace, "http://rdf.invalid/2") == 0, "rdf:about como enlace: «%s»", arts[1].enlace);
    VER(arts[1].fecha == bv_fecha("2025-01-03", 10), "rdf fecha corta");
    free(d);
}

static void atom(const char *dir)
{
    int n;
    char *d = leer(dir, "atom.xml", &n);
    if (!d) return;
    int r = bv_analizar(d, n, &info, arts, 64);
    VER(r == BV_OK && info.formato == BV_F_ATOM && info.n == 2, "atom: %d formato %d n %d", r, info.formato, info.n);
    VER(strcmp(info.titulo, "Blog Atom de Prueba") == 0, "atom título: «%s»", info.titulo);
    VER(strcmp(info.enlace, "http://atom.invalid/") == 0, "atom enlace alternativo: «%s»", info.enlace);
    VER(strcmp(arts[0].titulo, "Entrada uno & fin") == 0, "atom título html: «%s»", arts[0].titulo);
    VER(strcmp(arts[0].enlace, "http://atom.invalid/e1?a=1&b=2") == 0, "atom enlace sin rel y con &amp;: «%s»", arts[0].enlace);
    VER(strcmp(arts[0].guid, "tag:atom.invalid,2025:e1") == 0, "atom id: «%s»", arts[0].guid);
    VER(arts[0].fecha == bv_fecha("2025-06-10T07:00:00Z", 20), "atom: manda published sobre updated: %u", arts[0].fecha);
    VER(strcmp(arts[0].resumen, "Resumen en HTML escapado\n\nOtra l\xednea") == 0, "atom summary: «%s»", arts[0].resumen);
    VER(strcmp(arts[1].resumen, "P\xe1rrafo xhtml uno\n\nDos & tres") == 0, "atom xhtml: «%s»", arts[1].resumen);
    VER(arts[1].fecha == bv_fecha("2025-06-08T08:00:00Z", 20), "atom: updated si no hay published");
    VER(strcmp(arts[1].enlace, "http://atom.invalid/e2") == 0, "atom rel=alternate: «%s»", arts[1].enlace);
    free(d);
}

static void latin1(const char *dir)
{
    int n;
    char *d = leer(dir, "latin1.xml", &n);
    if (!d) return;
    int r = bv_analizar(d, n, &info, arts, 64);
    VER(r == BV_OK && info.lat1 && info.n == 1, "latin1: %d lat1 %d n %d", r, info.lat1, info.n);
    VER(strcmp(info.titulo, "Canci\xf3n y \xf1" "and\xfa") == 0, "latin1 título: «%s»", info.titulo);
    VER(strcmp(arts[0].titulo, "Cami\xf3n \"raro\" - \xf1") == 0, "latin1 título art: «%s»", arts[0].titulo);
    VER(strcmp(arts[0].resumen, "Ping\xfc" "ino EUR5 ... fin") == 0, "latin1 resumen: «%s»", arts[0].resumen);
    free(d);
}

static void rotos(const char *dir)
{
    int n;
    char *d = leer(dir, "roto_cortado.xml", &n);
    if (d) {
        int r = bv_analizar(d, n, &info, arts, 64);
        VER(r == BV_OK && info.n == 2, "cortado: %d n %d", r, info.n);
        VER(strcmp(arts[1].titulo, "Cortado a mitad") == 0 && strncmp(arts[1].resumen, "texto que no termina", 20) == 0, "cortado: «%s» «%s»", arts[1].titulo, arts[1].resumen);
        free(d);
    }
    d = leer(dir, "roto_etiquetas.xml", &n);
    if (d) {
        int r = bv_analizar(d, n, &info, arts, 64);
        VER(r == BV_OK && info.n >= 2, "etiquetas rotas: %d n %d", r, info.n);
        VER(info.n > 0 && strcmp(arts[0].titulo, "Uno") == 0, "roto: primer artículo «%s»", info.n ? arts[0].titulo : "");
        VER(info.n > 0 && strstr(arts[0].resumen, "a < b y c > d"), "roto: menor y mayor en texto: «%s»", info.n ? arts[0].resumen : "");
        VER(info.n > 0 && arts[0].fecha == 0, "roto: fecha rara = 0");
        free(d);
    }
    d = leer(dir, "binario.bin", &n);
    if (d) { VER(bv_analizar(d, n, &info, arts, 64) == BV_NO_FEED, "binario no es feed"); free(d); }
    VER(bv_analizar("", 0, &info, arts, 64) == BV_VACIO, "vacío");
    VER(bv_analizar("   \n ", 5, &info, arts, 64) == BV_VACIO, "solo espacios");
    VER(bv_analizar("<html><body>hola</body></html>", 30, &info, arts, 64) == BV_NO_FEED, "html no es feed");
    VER(bv_analizar("texto sin etiquetas", 19, &info, arts, 64) == BV_NO_FEED, "texto no es feed");
    VER(bv_analizar("{\"version\":\"https://jsonfeed.org/version/1\"}", 43, &info, arts, 64) == BV_NO_FEED, "JSON no es feed");
    VER(bv_analizar("<rss/>", 6, &info, arts, 64) == BV_OK && info.n == 0, "rss vacío");
    VER(bv_analizar("<rss><channel><item", 19, &info, arts, 64) == BV_OK && info.n == 0, "etiqueta sin cerrar al final");
}

/* Todos los prefijos de cada ejemplo y cambios de bytes con un generador fijo: nada puede romper la memoria. */
static unsigned semilla = 12345;
static unsigned alea(void) { semilla = semilla * 1103515245u + 12345u; return (semilla >> 8) & 0xFFFFFF; }

static void aguante(const char *dir)
{
    const char *nombres[] = { "rss2.xml", "rdf.xml", "atom.xml", "latin1.xml", "roto_etiquetas.xml" };
    long total = 0;
    for (unsigned f = 0; f < sizeof nombres / sizeof nombres[0]; f++) {
        int n;
        char *d = leer(dir, nombres[f], &n);
        if (!d) continue;
        char *c = malloc((size_t)n + 8);
        for (int cut = 0; cut <= n; cut++) {
            memcpy(c, d, (size_t)cut);
            memset(c + cut, 0, 8);
            bv_analizar(c, cut, &info, arts, 64);
            total++;
        }
        for (int rep = 0; rep < 400; rep++) {
            memcpy(c, d, (size_t)n);
            int cambios = 1 + (int)(alea() % 6);
            for (int q = 0; q < cambios; q++) c[alea() % (unsigned)n] = (char)alea();
            memset(c + n, 0, 8);
            bv_analizar(c, n, &info, arts, 64);
            char h[BV_ENL];
            bv_descubrir(c, n, h, sizeof h);
            total++;
        }
        free(c);
        free(d);
    }
    printf("aguante: %ld análisis sin problemas\n", total);
    VER(total > 1000, "aguante");
}

static void descubrir(const char *dir)
{
    int n;
    char *d = leer(dir, "pagina.html", &n);
    char h[BV_ENL];
    if (d) {
        VER(bv_descubrir(d, n, h, sizeof h) == 1 && strcmp(h, "/feeds/atom.xml") == 0, "descubrir: «%s»", h);
        free(d);
    }
    d = leer(dir, "pagina_sin_feed.html", &n);
    if (d) { VER(bv_descubrir(d, n, h, sizeof h) == 0, "página sin feed"); free(d); }
}

typedef struct { int n; char nombres[8][BV_TIT]; char urls[8][BV_ENL]; } opml_t;
static void opml_cb(void *ctx, const char *nombre, const char *url)
{
    opml_t *o = ctx;
    if (o->n < 8) { snprintf(o->nombres[o->n], BV_TIT, "%s", nombre); snprintf(o->urls[o->n], BV_ENL, "%s", url); o->n++; }
}

static void opml(const char *dir)
{
    int n;
    char *d = leer(dir, "opml.xml", &n);
    if (!d) return;
    static opml_t o;
    memset(&o, 0, sizeof o);
    int c = bv_opml_leer(d, n, opml_cb, &o);
    VER(c == 3 && o.n == 3, "opml: %d fuentes", c);
    VER(strcmp(o.nombres[0], "Blog \xd1" "and\xfa & Co") == 0 && strcmp(o.urls[0], "http://a.invalid/feed?x=1&y=2") == 0, "opml 1: «%s» «%s»", o.nombres[0], o.urls[0]);
    VER(strcmp(o.nombres[1], "Solo t\xedtulo") == 0 && strcmp(o.urls[1], "http://b.invalid/rss") == 0, "opml 2: «%s»", o.nombres[1]);
    VER(strcmp(o.nombres[2], "Ra\xedz") == 0, "opml 3: «%s»", o.nombres[2]);
    free(d);
    const char *nom[3] = { o.nombres[0], "Con \"comillas\" <y> 'más'", o.nombres[2] };
    const char *url[3] = { o.urls[0], "http://d.invalid/x?a=1&b=<2>", o.urls[2] };
    static char out[8192];
    int k = bv_opml_escribir(out, sizeof out, 3, nom, url);
    VER(k > 0, "opml escribir");
    static opml_t p;
    memset(&p, 0, sizeof p);
    int c2 = bv_opml_leer(out, k, opml_cb, &p);
    VER(c2 == 3, "opml ida y vuelta: %d", c2);
    for (int i = 0; i < 3 && i < p.n; i++)
        VER(strcmp(p.nombres[i], nom[i]) == 0 && strcmp(p.urls[i], url[i]) == 0, "opml ida y vuelta %d: «%s» «%s»", i, p.nombres[i], p.urls[i]);
    VER(bv_opml_escribir(out, 40, 3, nom, url) < 0, "opml no cabe");
}

static void ficheros(void)
{
    bv_art_t a, b;
    memset(&a, 0, sizeof a);
    a.fecha = 1749520800u; a.leido = 1;
    strcpy(a.guid, "g\\1\tx");
    strcpy(a.titulo, "T\xedtulo con \\ y\ttab");
    strcpy(a.enlace, "http://x.invalid/a?b=1");
    strcpy(a.resumen, "L\xednea 1\nL\xednea 2\r\n\\n literal\n\n\xf1");
    static char l[20000];
    int k = bv_art_linea(&a, l, sizeof l);
    VER(k > 0 && l[k - 1] == '\n' && !memchr(l, '\n', (size_t)k - 1), "una sola línea por artículo");
    l[k - 1] = 0;
    VER(bv_art_de_linea(l, &b) == 1, "leer línea");
    VER(a.fecha == b.fecha && a.leido == b.leido && !strcmp(a.guid, b.guid) && !strcmp(a.titulo, b.titulo) && !strcmp(a.enlace, b.enlace) && !strcmp(a.resumen, b.resumen),
        "ida y vuelta del artículo: «%s» «%s»", b.titulo, b.resumen);
    char mala[] = "12\t0\tsolo tres";
    VER(bv_art_de_linea(mala, &b) == 0, "línea corta no vale");
    /* caché de tres artículos, la última sin salto final */
    static char buf[70000];
    int p = 0;
    for (int i = 0; i < 3; i++) {
        a.fecha = 1000u + (unsigned)i; snprintf(a.guid, sizeof a.guid, "id%d", i);
        p += bv_art_linea(&a, buf + p, 20000);
    }
    buf[p - 1] = 0;
    static bv_art_t salida[8];
    int c = bv_cache_leer(buf, p - 1, salida, 8);
    VER(c == 3 && salida[2].fecha == 1002u && !strcmp(salida[1].guid, "id1"), "caché: %d", c);
    bv_fuente_t f, g;
    memset(&f, 0, sizeof f);
    f.id = 7; f.noleidos = 3; f.total = 40; f.ult_ok = 1749520800u;
    strcpy(f.url, "http://f.invalid/feed?a=1&b=2"); strcpy(f.nombre, "Fuente \xf1 con\ttab");
    char fl[800];
    k = bv_fuente_linea(&f, fl, sizeof fl);
    VER(k > 0, "línea de fuente");
    fl[k - 1] = 0;
    VER(bv_fuente_de_linea(fl, &g) == 1 && g.id == 7 && g.noleidos == 3 && g.total == 40 && g.ult_ok == 1749520800u &&
        !strcmp(g.url, f.url) && !strcmp(g.nombre, f.nombre), "fuente ida y vuelta: «%s»", g.nombre);
}

static void fusion(void)
{
    static bv_art_t v[4], nu[4], s[16];
    memset(v, 0, sizeof v); memset(nu, 0, sizeof nu);
    strcpy(v[0].guid, "a"); v[0].fecha = 300; v[0].leido = 1; strcpy(v[0].titulo, "A");
    strcpy(v[1].guid, "b"); v[1].fecha = 200; v[1].leido = 0; strcpy(v[1].titulo, "B");
    strcpy(v[2].guid, "viejo"); v[2].fecha = 100; v[2].leido = 1; strcpy(v[2].titulo, "Viejo");
    strcpy(nu[0].guid, "c"); nu[0].fecha = 400; strcpy(nu[0].titulo, "C");
    strcpy(nu[1].guid, "a"); nu[1].fecha = 300; strcpy(nu[1].titulo, "A2");
    strcpy(nu[2].guid, "d"); nu[2].fecha = 0; strcpy(nu[2].titulo, "D sin fecha");
    int nuevos = 0;
    int k = bv_fusionar(v, 3, nu, 3, s, 16, 500, &nuevos);
    VER(k == 5 && nuevos == 2, "fusión: %d artículos, %d nuevos", k, nuevos);
    VER(!strcmp(s[0].guid, "d") && s[0].fecha == 500, "el sin fecha toma la de ahora y va primero: «%s»", s[0].guid);
    VER(!strcmp(s[1].guid, "c") && !strcmp(s[2].guid, "a") && s[2].leido == 1, "se conserva el leído: «%s» %d", s[2].guid, s[2].leido);
    VER(!strcmp(s[3].guid, "b") && !strcmp(s[4].guid, "viejo") && s[4].leido == 1, "los viejos que ya no vienen se quedan");
    k = bv_fusionar(v, 3, nu, 3, s, 4, 500, &nuevos);
    VER(k == 4, "tope de la fusión: %d", k);
}

int main(int argc, char **argv)
{
    if (argc < 2) { printf("uso: benteveo_unidad CARPETA_DE_EJEMPLOS\n"); return 2; }
    const char *dir = argv[1];
    fechas();
    texto();
    rss2(dir);
    rdf(dir);
    atom(dir);
    latin1(dir);
    rotos(dir);
    descubrir(dir);
    opml(dir);
    ficheros();
    fusion();
    aguante(dir);
    printf("benteveo_unidad: %d comprobaciones, %d fallos\n", pruebas, fallos);
    return fallos ? 1 : 0;
}
