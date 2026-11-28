// SPDX-License-Identifier: GPL-3.0-or-later
/* speedtest - mide la velocidad de Internet con los servidores de speedtest.net (D526).
 *
 * Es una reescritura en C de speedtest-cli (https://github.com/sivel/speedtest-cli, Apache-2.0,
 * Copyright 2012 Matt Martz), porque el MicroPython de SaguiOS no tiene socket ni ssl. Sigue el
 * mismo protocolo y las mismas opciones (menos --share, --mini y --source): pide
 * speedtest-config.php y speedtest-servers-static.php, elige por latencia (latency.txt) uno de
 * los cinco servidores más cercanos (o el de --server), y mide la bajada (random{N}x{N}.jpg) y la
 * subida (upload.php) con varias conexiones a la vez, cada una en un hilo. Créditos y licencia en
 * docs/terceros.md.
 *
 *   speedtest [--simple|--json|--csv] [--list] [--server ID]... [--exclude ID]...
 *             [--no-download] [--no-upload] [--single] [--bytes] [--secure] [--timeout S]
 *             [--csv-delimiter C] [--csv-header] [--base URL] [--version] [--help]
 *
 * Diferencias con el original, todas a propósito:
 *  - sin coma flotante (la libsagui no la usa): la distancia a cada servidor sale de una
 *    aproximación equirrectangular en coma fija, buena de sobra para ordenar y elegir;
 *  - la latencia es la media de las tres peticiones (el original divide entre seis);
 *  - --base URL cambia el sitio de la configuración y de la lista (para pruebas con un servidor
 *    propio): sin ella se usa www.speedtest.net;
 *  - con --secure la libtls aún no es reentrante: cada conexión HTTPS se hace entera bajo un
 *    mutex propio (mutex_tls), así que con --secure las conexiones no corren a la vez. Cuando la
 *    libtls lo permita, basta quitar mutex_tls. */
#include "tls.h"

#define VERSAO "2.1.4b1-sagui"
#define MAX_HILOS 16
#define MAX_SERV 4096
#define MAX_IDS 16
#define BLOCO 10240
#define MAX_XML (4u * 1024 * 1024)

typedef struct {
    char url[128], host[48], name[48], country[32], sponsor[48], cc[4], lat[16], lon[16];
    int id;
    unsigned d;          /* distancia en centésimas de km */
} servidor_t;

typedef struct {
    char ip[40], lat[16], lon[16], isp[64], country[32];
    int lat_ud, lon_ud;  /* millonésimas de grado */
} cliente_t;

typedef struct {
    conexao_t con;
    http_resposta_t resp;
    char pedido[1024];
    char url[400];
    char bloco[BLOCO];
    unsigned long long bytes;
} trab_t;

static struct {
    bool simple, json, csv, csv_cab, lista, sem_down, sem_up, single, bytes, secure;
    char delim;
    unsigned timeout_ms;
    const char *base;
    int servidores[MAX_IDS], nserv, excluidos[MAX_IDS], nexcl;
} op = { .delim = ',', .timeout_ms = 10000 };

static cliente_t cli;
static int ignorar[MAX_IDS], nignorar;
static unsigned conf_down_threads = 8, conf_down_porurl = 4, conf_down_seg = 10;
static unsigned conf_up_threads = 2, conf_up_seg = 10, conf_up_ratio = 1, conf_up_max = 25;
static tls_config_t tlscfg;
static mutex_t mutex_tls = MUTEX_INICIAL;

static const unsigned tam_up_tab[7] = { 32768, 65536, 131072, 262144, 524288, 1048576, 7340032 };
static const unsigned tam_down[10] = { 350, 500, 750, 1000, 1500, 2000, 2500, 3000, 3500, 4000 };

static trab_t trab[MAX_HILOS];

/* ------------------------------------------------------------------ utilidades */

static void erro_fatal(const char *msg, const char *extra)
{
    imprimir_em(ERROS, "ERROR: %s%s%s\n", msg, extra ? ": " : "", extra ? extra : "");
}

static char *buscar(const char *s, const char *agulha)
{
    size_t n = tam_texto(agulha);
    for (; *s; s++) if (*s == agulha[0] && compara_texto_n(s, agulha, n) == 0) return (char *)s;
    return NULL;
}

/* Escribe un entero de 64 bits en decimal (el formatar_texto no tiene %ll). */
static void u64s(char *dst, unsigned long long v)
{
    char t[24];
    int n = 0;
    do { t[n++] = (char)('0' + (unsigned)(v % 10)); v /= 10; } while (v);
    int i = 0;
    while (n) dst[i++] = t[--n];
    dst[i] = 0;
}

/* v en centésimas -> "123.45" */
static void centesimas(char *dst, size_t max, unsigned long long v)
{
    char e[24];
    u64s(e, v / 100);
    formatar_texto(dst, max, "%s.%02u", e, (unsigned)(v % 100));
}

/* "-3.703790" -> -3703790 (millonésimas de grado); false si no es un número. */
static bool grados(const char *s, int *ud)
{
    bool neg = false;
    if (*s == '-') { neg = true; s++; } else if (*s == '+') s++;
    if (*s < '0' || *s > '9') return false;
    long e = 0;
    while (*s >= '0' && *s <= '9') e = e * 10 + (*s++ - '0');
    long f = 0;
    int dig = 0;
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') { if (dig < 6) { f = f * 10 + (*s - '0'); dig++; } s++; }
    }
    while (dig < 6) { f *= 10; dig++; }
    long v = e * 1000000 + f;
    *ud = (int)(neg ? -v : v);
    return true;
}

/* "2.5" -> 2500 ms */
static bool segundos_ms(const char *s, unsigned *ms)
{
    if (*s < '0' || *s > '9') return false;
    unsigned e = 0, f = 0, dig = 0;
    while (*s >= '0' && *s <= '9') e = e * 10 + (unsigned)(*s++ - '0');
    if (*s == '.') {
        s++;
        while (*s >= '0' && *s <= '9') { if (dig < 3) { f = f * 10 + (unsigned)(*s - '0'); dig++; } s++; }
    }
    if (*s) return false;
    while (dig++ < 3) f *= 10;
    *ms = e * 1000 + f;
    return true;
}

/* Decodifica un atributo XML al copiarlo: entidades y UTF-8 -> Latin-1 (la salida del terminal). */
static void copiar_xml(char *dst, size_t max, const char *p, const char *fim)
{
    size_t k = 0;
    while (p < fim && k + 1 < max) {
        unsigned c = (unsigned char)*p;
        if (c == '&') {
            static const struct { const char *e; char c; } ents[] = {
                { "&amp;", '&' }, { "&lt;", '<' }, { "&gt;", '>' }, { "&quot;", '"' }, { "&apos;", '\'' } };
            bool achou = false;
            for (unsigned i = 0; i < sizeof ents / sizeof ents[0]; i++) {
                size_t n = tam_texto(ents[i].e);
                if ((size_t)(fim - p) >= n && compara_texto_n(p, ents[i].e, n) == 0) {
                    dst[k++] = ents[i].c; p += n; achou = true; break;
                }
            }
            if (achou) continue;
        }
        if (c < 0x80) { dst[k++] = (char)c; p++; }
        else if ((c & 0xE0) == 0xC0 && p + 1 < fim) {
            unsigned u = ((c & 0x1F) << 6) | ((unsigned char)p[1] & 0x3F);
            dst[k++] = u < 256 ? (char)u : '?';
            p += 2;
        } else {   /* otro multibyte: un solo '?' */
            dst[k++] = '?';
            p++;
            while (p < fim && ((unsigned char)*p & 0xC0) == 0x80) p++;
        }
    }
    dst[k] = 0;
}

/* Busca ` nombre="valor"` dentro de [ini, fim). */
static bool atributo(const char *ini, const char *fim, const char *nome, char *dst, size_t max)
{
    char k[40];
    formatar_texto(k, sizeof k, " %s=\"", nome);
    size_t n = tam_texto(k);
    for (const char *p = ini; p + n < fim; p++) {
        if (*p == ' ' && compara_texto_n(p, k, n) == 0) {
            const char *v = p + n, *f = v;
            while (f < fim && *f != '"') f++;
            copiar_xml(dst, max, v, f);
            return true;
        }
    }
    dst[0] = 0;
    return false;
}

static unsigned atributo_u(const char *ini, const char *fim, const char *nome, unsigned def)
{
    char s[24];
    int v;
    if (!atributo(ini, fim, nome, s, sizeof s) || !texto_para_numero(s, &v)) return def;
    return (unsigned)v;
}

/* ------------------------------------------------------------------ distancia en coma fija */

#define Q 24
static long long cos_q(long long x)   /* x en radianes Q24, |x| <= pi/2; coseno Q24 */
{
    long long x2 = (x * x) >> Q, x4 = (x2 * x2) >> Q, x6 = (x4 * x2) >> Q;
    return (1LL << Q) - x2 / 2 + x4 / 24 - x6 / 720;
}

static unsigned long long raiz64(unsigned long long n)
{
    unsigned long long r = 0, b = 1ULL << 62;
    while (b > n) b >>= 2;
    while (b) {
        if (n >= r + b) { n -= r + b; r = (r >> 1) + b; } else r >>= 1;
        b >>= 2;
    }
    return r;
}

static long long a_rad(int ud) { return (long long)ud * 292817 / 1000000; }   /* millonésimas de grado -> rad Q24 */

/* Distancia en centésimas de km (R = 6371 km). */
static unsigned distancia(int lat1, int lon1, int lat2, int lon2)
{
    long long dlat = a_rad(lat2 - lat1);
    int dl = lon2 - lon1;
    if (dl > 180000000) dl -= 360000000;
    if (dl < -180000000) dl += 360000000;
    long long dlon = a_rad(dl);
    long long c = cos_q(a_rad((lat1 + lat2) / 2));
    long long x = dlon * c >> Q;
    unsigned long long s = (unsigned long long)(x * x + dlat * dlat);
    unsigned long long d = raiz64(s);
    return (unsigned)((d * 637100ULL) >> Q);
}

/* ------------------------------------------------------------------ HTTP */

static const char *esquema(void) { return op.secure ? "https" : "http"; }

/* Una petición completa: abre, manda "metodo url" (con "extra" y, si cuerpo_n > 0, un cuerpo
 * generado con "chars"), lee la cabecera. En HTTPS lo hace todo bajo el mutex (la libtls no es
 * reentrante, ver arriba); el que llama libera con fin_peticion(). */
static bool bajo_mutex(void) { return op.secure; }

static int abrir_peticion(trab_t *t, const char *metodo, const char *url, const char *extra, char *erro, size_t nerro)
{
    url_t u;
    if (!url_separar(url, &u)) { copia_texto(erro, "dirección no válida", nerro); return -1; }
    if (bajo_mutex()) mutex_tomar(&mutex_tls);
    int r = conexao_abrir(&t->con, &u, &tlscfg);
    if (r < 0) {
        copia_texto(erro, t->con.erro, nerro);
        conexao_fechar(&t->con);
        if (bajo_mutex()) mutex_largar(&mutex_tls);
        return r;
    }
    if (op.timeout_ms) opcao_socket(t->con.fd, OPC_TEMPO_LIMITE, op.timeout_ms);
    int np = http_montar_pedido(&u, metodo, extra, t->pedido, sizeof t->pedido);
    if (conexao_escrever(&t->con, t->pedido, (unsigned)np) < 0) {
        copia_texto(erro, "no se pudo enviar el pedido", nerro);
        conexao_fechar(&t->con);
        if (bajo_mutex()) mutex_largar(&mutex_tls);
        return -1;
    }
    return 0;
}

static void fin_peticion(trab_t *t)
{
    conexao_fechar(&t->con);
    if (bajo_mutex()) mutex_largar(&mutex_tls);
}

static int leer_cabecera(trab_t *t)
{
    return http_ler_cabecalho_de(&t->resp, conexao_ler, &t->con);
}

/* GET de un texto entero (config y lista de servidores). Devuelve un búfer de aloca() o NULL. */
static char *obtener(const char *url, size_t *largo, char *erro, size_t nerro)
{
    trab_t *t = &trab[0];
    if (abrir_peticion(t, "GET", url, NULL, erro, nerro) < 0) return NULL;
    if (leer_cabecera(t) < 0) { copia_texto(erro, "respuesta no válida del servidor", nerro); fin_peticion(t); return NULL; }
    if (t->resp.codigo != 200) {
        formatar_texto(erro, nerro, "el servidor respondió HTTP %d", t->resp.codigo);
        fin_peticion(t);
        return NULL;
    }
    size_t cap = 65536, n = 0;
    char *b = aloca(cap);
    if (!b) { fin_peticion(t); copia_texto(erro, "sin memoria", nerro); return NULL; }
    int r;
    while ((r = http_ler_corpo(&t->resp, t->bloco, BLOCO)) > 0) {
        if (n + (size_t)r + 1 > cap) {
            if (cap >= MAX_XML) { r = -1; break; }
            cap *= 2;
            char *nb = realoca(b, cap);
            if (!nb) { r = -1; break; }
            b = nb;
        }
        for (int i = 0; i < r; i++) b[n++] = t->bloco[i];
    }
    fin_peticion(t);
    if (r < 0) { libera(b); copia_texto(erro, "la transferencia se cortó", nerro); return NULL; }
    b[n] = 0;
    *largo = n;
    return b;
}

/* ------------------------------------------------------------------ configuración y servidores */

static void url_api(char *dst, size_t max, const char *ruta)
{
    if (op.base) formatar_texto(dst, max, "%s/%s", op.base, ruta);
    else formatar_texto(dst, max, "%s://www.speedtest.net/%s", esquema(), ruta);
}

static bool leer_config(char *erro, size_t nerro)
{
    char url[200];
    url_api(url, sizeof url, "speedtest-config.php");
    size_t n;
    char *x = obtener(url, &n, erro, nerro);
    if (!x) return false;
    bool ok = false;
    char *c = buscar(x, "<client "), *sc = buscar(x, "<server-config "), *d = buscar(x, "<download "),
         *u = buscar(x, "<upload ");
    if (!c || !sc || !d || !u) { copia_texto(erro, "configuración de speedtest.net mal formada", nerro); goto fin; }
    {
        char *cf = acha_char(c, '>'), *sf = acha_char(sc, '>'), *df = acha_char(d, '>'), *uf = acha_char(u, '>');
        if (!cf || !sf || !df || !uf) { copia_texto(erro, "configuración de speedtest.net mal formada", nerro); goto fin; }
        atributo(c, cf, "ip", cli.ip, sizeof cli.ip);
        atributo(c, cf, "lat", cli.lat, sizeof cli.lat);
        atributo(c, cf, "lon", cli.lon, sizeof cli.lon);
        atributo(c, cf, "isp", cli.isp, sizeof cli.isp);
        atributo(c, cf, "country", cli.country, sizeof cli.country);
        if (!grados(cli.lat, &cli.lat_ud) || !grados(cli.lon, &cli.lon_ud)) {
            formatar_texto(erro, nerro, "ubicación desconocida: lat=%s lon=%s", cli.lat, cli.lon);
            goto fin;
        }
        char ids[128];
        atributo(sc, sf, "ignoreids", ids, sizeof ids);
        for (const char *p = ids; *p && nignorar < MAX_IDS;) {
            int v = 0;
            bool hay = false;
            while (*p >= '0' && *p <= '9') { v = v * 10 + (*p++ - '0'); hay = true; }
            if (hay) ignorar[nignorar++] = v;
            while (*p && (*p < '0' || *p > '9')) p++;
        }
        conf_down_threads = atributo_u(sc, sf, "threadcount", 4) * 2;
        conf_down_porurl = atributo_u(d, df, "threadsperurl", 4);
        conf_down_seg = atributo_u(d, df, "testlength", 10);
        conf_up_ratio = atributo_u(u, uf, "ratio", 1);
        conf_up_max = atributo_u(u, uf, "maxchunkcount", 25);
        conf_up_threads = atributo_u(u, uf, "threads", 2);
        conf_up_seg = atributo_u(u, uf, "testlength", 10);
        if (conf_up_ratio < 1) conf_up_ratio = 1;
        if (conf_up_ratio > 7) conf_up_ratio = 7;
        if (conf_down_threads < 1) conf_down_threads = 1;
        if (conf_down_porurl < 1) conf_down_porurl = 1;
        if (conf_up_threads < 1) conf_up_threads = 1;
        ok = true;
    }
fin:
    libera(x);
    return ok;
}

static bool en_lista(const int *v, int n, int id)
{
    for (int i = 0; i < n; i++) if (v[i] == id) return true;
    return false;
}

static servidor_t *servidores;
static int nservidores;
static servidor_t *cercanos[MAX_SERV];

static int cmp_dist(const void *a, const void *b)
{
    const servidor_t *x = a, *y = b;   /* ordenar_ponteiros pasa los propios punteros */
    return x->d < y->d ? -1 : x->d > y->d ? 1 : 0;
}

static bool analizar_servidores(char *x)
{
    for (char *p = buscar(x, "<server "); p; p = buscar(p + 8, "<server ")) {
        char *f = acha_char(p, '>');
        if (!f) break;
        if (nservidores >= MAX_SERV) break;
        servidor_t *s = &servidores[nservidores];
        char tmp[16];
        if (!atributo(p, f, "id", tmp, sizeof tmp)) continue;
        int id;
        if (!texto_para_numero(tmp, &id)) continue;
        if (op.nserv && !en_lista(op.servidores, op.nserv, id)) continue;
        if (en_lista(ignorar, nignorar, id) || en_lista(op.excluidos, op.nexcl, id)) continue;
        atributo(p, f, "lat", s->lat, sizeof s->lat);
        atributo(p, f, "lon", s->lon, sizeof s->lon);
        int la, lo;
        if (!grados(s->lat, &la) || !grados(s->lon, &lo)) continue;
        if (!atributo(p, f, "url", s->url, sizeof s->url)) continue;
        atributo(p, f, "host", s->host, sizeof s->host);
        atributo(p, f, "name", s->name, sizeof s->name);
        atributo(p, f, "country", s->country, sizeof s->country);
        atributo(p, f, "cc", s->cc, sizeof s->cc);
        atributo(p, f, "sponsor", s->sponsor, sizeof s->sponsor);
        s->id = id;
        s->d = distancia(cli.lat_ud, cli.lon_ud, la, lo);
        nservidores++;
    }
    return nservidores > 0;
}

/* Pide la lista (con los sitios de reserva del original) y la deja ordenada por distancia en cercanos[]. */
static int leer_servidores(char *erro, size_t nerro)
{
    servidores = aloca_zerado(sizeof(servidor_t) * MAX_SERV);
    if (!servidores) { copia_texto(erro, "sin memoria", nerro); return -1; }
    char urls[4][220];
    int nu = 0;
    char ruta[80];
    formatar_texto(ruta, sizeof ruta, "speedtest-servers-static.php?threads=%u", conf_down_threads);
    url_api(urls[nu++], sizeof urls[0], ruta);
    if (!op.base) formatar_texto(urls[nu++], sizeof urls[0], "http://c.speedtest.net/%s", ruta);
    formatar_texto(ruta, sizeof ruta, "speedtest-servers.php?threads=%u", conf_down_threads);
    url_api(urls[nu++], sizeof urls[0], ruta);
    if (!op.base) formatar_texto(urls[nu++], sizeof urls[0], "http://c.speedtest.net/%s", ruta);
    char e[200] = "";
    for (int i = 0; i < nu; i++) {
        size_t n;
        char *x = obtener(urls[i], &n, e, sizeof e);
        if (!x) continue;
        bool hay = analizar_servidores(x);
        libera(x);
        if (hay || nservidores) break;
    }
    if (!nservidores) {
        if (op.nserv || op.nexcl) copia_texto(erro, "ningún servidor coincide con --server/--exclude", nerro);
        else copia_texto(erro, e[0] ? e : "no se pudo obtener la lista de servidores", nerro);
        return -1;
    }
    for (int i = 0; i < nservidores; i++) cercanos[i] = &servidores[i];
    ordenar_ponteiros((void **)cercanos, nservidores, cmp_dist);
    return 0;
}

/* ------------------------------------------------------------------ latencia */

static unsigned latencia_de(const servidor_t *s)
{
    char base[128];
    copia_texto(base, s->url, sizeof base);
    char *b = acha_ultimo_char(base, '/');
    if (b) *b = 0;
    unsigned stamp = tempo_ms(), cum = 0;
    trab_t *t = &trab[0];
    for (int i = 0; i < 3; i++) {
        char url[200], erro[100];
        formatar_texto(url, sizeof url, "%s/latency.txt?x=%u.%d", base, stamp, i);
        unsigned a = tempo_ms();
        bool ok = false;
        if (abrir_peticion(t, "GET", url, NULL, erro, sizeof erro) == 0) {
            if (leer_cabecera(t) == 0 && t->resp.codigo == 200) {
                char txt[16];
                int n = 0, r;
                while (n < 9 && (r = http_ler_corpo(&t->resp, txt + n, 9 - n)) > 0) n += r;
                ok = n == 9 && compara_texto_n(txt, "test=test", 9) == 0;
            }
            fin_peticion(t);
        }
        unsigned dt = tempo_ms() - a;
        cum += ok ? dt : 3600000u;
    }
    return cum / 3;
}

/* ------------------------------------------------------------------ descarga y subida (hilos) */

static char dir_url[160];
static const char *url_subida;
static volatile uint32_t proximo;
static unsigned total_trabajos, inicio_ms, limite_ms;
static unsigned ucount, usizes[7], nusizes;

static bool a_tiempo(void) { return tempo_ms() - inicio_ms <= limite_ms; }

static void punto(void) { escrever_texto(SAIDA, "."); }

static void trabajo_bajada(trab_t *t, unsigned i)
{
    char erro[100];
    unsigned tam = tam_down[i / conf_down_porurl];
    formatar_texto(t->url, sizeof t->url, "%s/random%ux%u.jpg?x=%u.%u", dir_url, tam, tam, inicio_ms, i);
    if (abrir_peticion(t, "GET", t->url, NULL, erro, sizeof erro) < 0) return;
    if (leer_cabecera(t) == 0 && t->resp.codigo == 200) {
        int n;
        while (a_tiempo() && (n = http_ler_corpo(&t->resp, t->bloco, BLOCO)) > 0) t->bytes += (unsigned)n;
    }
    fin_peticion(t);
}

static void trabajo_subida(trab_t *t, unsigned i)
{
    char erro[100], extra[100];
    unsigned tam = usizes[i / ucount];
    formatar_texto(extra, sizeof extra, "Content-Length: %u\r\nContent-Type: application/x-www-form-urlencoded\r\n", tam);
    if (abrir_peticion(t, "POST", url_subida, extra, erro, sizeof erro) < 0) return;
    /* El cuerpo: "content1=" y el alfabeto repetido, como el original. */
    static const char letras[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    unsigned enviado = 0;
    bool cortado = false;
    while (enviado < tam) {
        if (!a_tiempo()) { cortado = true; break; }
        unsigned n = tam - enviado < BLOCO ? tam - enviado : BLOCO;
        for (unsigned k = 0; k < n; k++) {
            unsigned pos = enviado + k;
            t->bloco[k] = pos < 9 ? "content1="[pos] : letras[(pos - 9) % 36];
        }
        if (conexao_escrever(&t->con, t->bloco, n) < 0) { cortado = true; break; }
        enviado += n;
        t->bytes += n;
    }
    if (!cortado && leer_cabecera(t) == 0) http_ler_corpo(&t->resp, t->bloco, 11);
    fin_peticion(t);
}

static bool subiendo;

static void *hilo(void *arg)
{
    trab_t *t = arg;
    for (;;) {
        unsigned i = atomico_inc32(&proximo);
        if (i >= total_trabajos || !a_tiempo()) break;
        if (subiendo) trabajo_subida(t, i); else trabajo_bajada(t, i);
        if (!op.simple && !op.json && !op.csv) punto();
    }
    return 0;
}

/* Lanza "nhilos" hilos que se reparten los trabajos hasta agotarlos o hasta el límite de tiempo.
 * Devuelve bytes totales y el tiempo en ms. */
static unsigned long long medir(bool sube, unsigned trabajos, unsigned nhilos, unsigned seg, unsigned *ms)
{
    if (nhilos > MAX_HILOS) nhilos = MAX_HILOS;
    if (op.single) nhilos = 1;
    subiendo = sube;
    total_trabajos = trabajos;
    proximo = 0;
    limite_ms = seg * 1000;
    for (unsigned i = 0; i < nhilos; i++) trab[i].bytes = 0;
    thread_t *h[MAX_HILOS];
    inicio_ms = tempo_ms();
    unsigned lanzados = 0;
    for (unsigned i = 0; i < nhilos; i++) {
        h[i] = i == 0 ? NULL : thread_create(hilo, &trab[i], 0);
        if (i && !h[i]) break;
        lanzados++;
    }
    hilo(&trab[0]);   /* el hilo principal también trabaja */
    for (unsigned i = 1; i < lanzados; i++) thread_join(h[i]);
    unsigned dt = tempo_ms() - inicio_ms;
    *ms = dt ? dt : 1;
    unsigned long long total = 0;
    for (unsigned i = 0; i < lanzados; i++) total += trab[i].bytes;
    return total;
}

/* ------------------------------------------------------------------ salida */

static void json_texto(const char *s)
{
    escrever_texto(SAIDA, "\"");
    for (; *s; s++) {
        if (*s == '"' || *s == '\\') imprimir("\\%c", *s);
        else if ((unsigned char)*s < 32) imprimir("\\u%04x", (unsigned)*s);
        else imprimir("%c", *s);
    }
    escrever_texto(SAIDA, "\"");
}

static void json_cad(const char *k, const char *v, bool coma)
{
    imprimir("\"%s\": ", k);
    json_texto(v);
    if (coma) escrever_texto(SAIDA, ", ");
}

static void fecha_iso(char *dst, size_t max)
{
    unsigned long long seg = hora_utc(NULL);
    unsigned long long dias = seg / 86400;
    unsigned resto = (unsigned)(seg % 86400);
    long long z = (long long)dias + 719468;   /* días civiles (algoritmo de Howard Hinnant) */
    long long era = z / 146097;
    unsigned doe = (unsigned)(z - era * 146097);
    unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    long long y = (long long)yoe + era * 400;
    unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    unsigned mp = (5 * doy + 2) / 153;
    unsigned dia = doy - (153 * mp + 2) / 5 + 1;
    unsigned mes = mp < 10 ? mp + 3 : mp - 9;
    if (mes <= 2) y++;
    formatar_texto(dst, max, "%04d-%02u-%02uT%02u:%02u:%02u.000000Z", (int)y, mes, dia, resto / 3600, resto / 60 % 60, resto % 60);
}

static void csv_campo(const char *s)
{
    bool cita = false;
    for (const char *p = s; *p; p++) if (*p == op.delim || *p == '"' || *p == '\n') cita = true;
    if (cita) {
        escrever_texto(SAIDA, "\"");
        for (const char *p = s; *p; p++) { if (*p == '"') escrever_texto(SAIDA, "\""); imprimir("%c", *p); }
        escrever_texto(SAIDA, "\"");
    } else escrever_texto(SAIDA, s);
}

static void csv_sep(void) { imprimir("%c", op.delim); }

static void texto_velocidad(char *dst, size_t max, unsigned long long bps)
{
    centesimas(dst, max, op.bytes ? bps / 80000 : bps / 10000);
}

/* ------------------------------------------------------------------ principal */

static int uso(void)
{
    escrever_texto(SAIDA,
        _("uso: speedtest [opciones]\n"
          "Mide la velocidad de Internet con speedtest.net (reescritura en C de speedtest-cli).\n"
          "  --no-download        no mide la bajada\n"
          "  --no-upload          no mide la subida\n"
          "  --single             una sola conexión (simula la copia de un archivo)\n"
          "  --bytes              muestra bytes/s en vez de bits/s (no afecta a --json ni --csv)\n"
          "  --simple             solo ping, bajada y subida\n"
          "  --csv                una línea CSV (bit/s); --csv-delimiter C; --csv-header\n"
          "  --json               resultado en JSON (bit/s)\n"
          "  --list               lista los servidores por distancia\n"
          "  --server ID          prueba contra ese servidor (repetible)\n"
          "  --exclude ID         descarta ese servidor (repetible)\n"
          "  --timeout S          tiempo de espera de la red en segundos (10)\n"
          "  --secure             HTTPS con los servidores de speedtest.net\n"
          "  --base URL           otro sitio para la configuración y la lista (pruebas)\n"
          "  --version            muestra la versión\n"
          "Basado en speedtest-cli (Apache-2.0).\n"));
    return 0;
}

static bool opcion_id(int *v, int *n, const char *s)
{
    int id;
    if (*n >= MAX_IDS || !texto_para_numero(s, &id)) return false;
    v[(*n)++] = id;
    return true;
}

int principal(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        bool tiene = i + 1 < argc;
        if (compara_texto(a, "--no-download") == 0) op.sem_down = true;
        else if (compara_texto(a, "--no-upload") == 0) op.sem_up = true;
        else if (compara_texto(a, "--single") == 0) op.single = true;
        else if (compara_texto(a, "--bytes") == 0) op.bytes = true;
        else if (compara_texto(a, "--simple") == 0) op.simple = true;
        else if (compara_texto(a, "--csv") == 0) op.csv = true;
        else if (compara_texto(a, "--csv-header") == 0) op.csv_cab = true;
        else if (compara_texto(a, "--json") == 0) op.json = true;
        else if (compara_texto(a, "--list") == 0) op.lista = true;
        else if (compara_texto(a, "--secure") == 0) op.secure = true;
        else if (compara_texto(a, "--no-pre-allocate") == 0) { /* el cuerpo se genera al vuelo: no hace falta */ }
        else if (compara_texto(a, "--version") == 0) { imprimir("speedtest-cli %s (SaguiOS)\n", VERSAO); return 0; }
        else if (compara_texto(a, "--help") == 0 || compara_texto(a, "-h") == 0 || compara_texto(a, "--ayuda") == 0) return uso();
        else if (compara_texto(a, "--server") == 0 && tiene) {
            if (!opcion_id(op.servidores, &op.nserv, argv[++i])) { erro_fatal(_("ID de servidor no válido"), argv[i]); return 2; }
        } else if (compara_texto(a, "--exclude") == 0 && tiene) {
            if (!opcion_id(op.excluidos, &op.nexcl, argv[++i])) { erro_fatal(_("ID de servidor no válido"), argv[i]); return 2; }
        } else if (compara_texto(a, "--timeout") == 0 && tiene) {
            if (!segundos_ms(argv[++i], &op.timeout_ms)) { erro_fatal(_("--timeout no válido"), argv[i]); return 2; }
        } else if (compara_texto(a, "--csv-delimiter") == 0 && tiene) {
            if (tam_texto(argv[++i]) != 1) { erro_fatal(_("--csv-delimiter debe ser un solo carácter"), NULL); return 2; }
            op.delim = argv[i][0];
        } else if (compara_texto(a, "--base") == 0 && tiene) op.base = argv[++i];
        else { imprimir_em(ERROS, "%s: %s\n", _("opción no válida"), a); uso(); return 2; }
    }
    if (op.sem_down && op.sem_up) { erro_fatal(_("no se puede usar --no-download con --no-upload"), NULL); return 1; }
    if (op.csv_cab) {
        imprimir("Server ID%cSponsor%cServer Name%cTimestamp%cDistance%cPing%cDownload%cUpload%cShare%cIP Address\n",
                 op.delim, op.delim, op.delim, op.delim, op.delim, op.delim, op.delim, op.delim, op.delim);
        return 0;
    }
    bool callado = op.simple || op.json || op.csv;
    char erro[200] = "";
    if (op.base && op.secure == false && comeca_com(op.base, "https://")) op.secure = true;

    if (op.secure || (op.base && comeca_com(op.base, "https://"))) {
        if (!tls_config_padrao(&tlscfg, NULL, erro, sizeof erro)) { erro_fatal(erro, NULL); return 1; }
    }
    if (!callado) imprimir("%s\n", _("Obteniendo la configuración de speedtest.net..."));
    if (!leer_config(erro, sizeof erro)) {
        imprimir_em(ERROS, "%s\n", _("No se pudo obtener la configuración de speedtest"));
        erro_fatal(erro, NULL);
        return 1;
    }
    if (op.lista) {
        if (leer_servidores(erro, sizeof erro) < 0) { erro_fatal(erro, NULL); return 1; }
        for (int i = 0; i < nservidores; i++) {
            servidor_t *s = cercanos[i];
            char d[24];
            centesimas(d, sizeof d, s->d);
            imprimir("%5d) %s (%s, %s) [%s km]\n", s->id, s->sponsor, s->name, s->country, d);
        }
        return 0;
    }
    if (!callado) imprimir(_("Probando desde %s (%s)...\n"), cli.isp, cli.ip);
    if (!callado) imprimir("%s\n", _("Obteniendo la lista de servidores de speedtest.net..."));
    if (leer_servidores(erro, sizeof erro) < 0) {
        if (!op.nserv && !op.nexcl) imprimir_em(ERROS, "%s\n", _("No se pudo obtener la lista de servidores de speedtest"));
        erro_fatal(erro, NULL);
        return 1;
    }
    if (!callado) imprimir("%s\n", op.nserv == 1 ? _("Obteniendo los datos del servidor elegido...") : _("Eligiendo el mejor servidor por ping..."));
    int ncand = nservidores < 5 ? nservidores : 5;
    servidor_t *mejor = NULL;
    unsigned mejor_ms = 0xFFFFFFFFu;
    for (int i = 0; i < ncand; i++) {
        unsigned l = latencia_de(cercanos[i]);
        if (l < mejor_ms) { mejor_ms = l; mejor = cercanos[i]; }
    }
    if (!mejor || mejor_ms >= 3600000u) { erro_fatal(_("no se pudo conectar con los servidores para medir la latencia"), NULL); return 1; }
    {
        char d[24];
        centesimas(d, sizeof d, mejor->d);
        if (!callado) imprimir(_("Alojado por %s (%s) [%s km]: %u ms\n"), mejor->sponsor, mejor->name, d, mejor_ms);
    }
    url_subida = mejor->url;
    copia_texto(dir_url, mejor->url, sizeof dir_url);
    char *b = acha_ultimo_char(dir_url, '/');
    if (b) *b = 0;

    unsigned long long bps_down = 0, bps_up = 0, rec = 0, env = 0;
    unsigned ms;
    unsigned hilos_up = conf_up_threads;
    if (!op.sem_down) {
        if (!callado) imprimir("%s", _("Probando la bajada"));
        rec = medir(false, 10 * conf_down_porurl, conf_down_threads, conf_down_seg, &ms);
        bps_down = rec * 8000ULL / ms;
        if (!callado) {
            char v[24];
            texto_velocidad(v, sizeof v, bps_down);
            imprimir(_("\nBajada: %s M%s/s\n"), v, op.bytes ? "byte" : "bit");
        }
        if (bps_down > 100000) hilos_up = 8;   /* como el original */
    } else if (!callado) imprimir("%s\n", _("Se omite la prueba de bajada"));
    if (!op.sem_up) {
        nusizes = 8 - conf_up_ratio;   /* up_sizes[ratio-1:] */
        for (unsigned i = 0; i < nusizes; i++) usizes[i] = tam_up_tab[conf_up_ratio - 1 + i];
        ucount = (conf_up_max + nusizes - 1) / nusizes;
        if (!callado) imprimir("%s", _("Probando la subida"));
        env = medir(true, ucount * nusizes, hilos_up, conf_up_seg, &ms);
        bps_up = env * 8000ULL / ms;
        if (!callado) {
            char v[24];
            texto_velocidad(v, sizeof v, bps_up);
            imprimir(_("\nSubida: %s M%s/s\n"), v, op.bytes ? "byte" : "bit");
        }
    } else if (!callado) imprimir("%s\n", _("Se omite la prueba de subida"));

    char vd[24], vu[24], dist[24], fecha[40], nd[24], nu[24], ping[16];
    texto_velocidad(vd, sizeof vd, bps_down);
    texto_velocidad(vu, sizeof vu, bps_up);
    centesimas(dist, sizeof dist, mejor->d);
    fecha_iso(fecha, sizeof fecha);
    formatar_texto(ping, sizeof ping, "%u.000", mejor_ms);
    u64s(nd, bps_down);
    u64s(nu, bps_up);
    if (op.simple) {
        imprimir(_("Ping: %s ms\nBajada: %s M%s/s\nSubida: %s M%s/s\n"), ping, vd, op.bytes ? "byte" : "bit", vu, op.bytes ? "byte" : "bit");
    } else if (op.csv) {
        char id[16];
        formatar_texto(id, sizeof id, "%d", mejor->id);
        csv_campo(id); csv_sep();
        csv_campo(mejor->sponsor); csv_sep();
        csv_campo(mejor->name); csv_sep();
        csv_campo(fecha); csv_sep();
        csv_campo(dist); csv_sep();
        csv_campo(ping); csv_sep();
        csv_campo(nd); csv_sep();
        csv_campo(nu); csv_sep();
        csv_sep();   /* Share: vacío */
        csv_campo(cli.ip);
        escrever_texto(SAIDA, "\n");
    } else if (op.json) {
        char sr[24], sb[24];
        u64s(sr, rec);
        u64s(sb, env);
        imprimir("{\"download\": %s.0, \"upload\": %s.0, \"ping\": %s, \"server\": {", nd, nu, ping);
        json_cad("url", mejor->url, true);
        json_cad("lat", mejor->lat, true);
        json_cad("lon", mejor->lon, true);
        json_cad("name", mejor->name, true);
        json_cad("country", mejor->country, true);
        json_cad("cc", mejor->cc, true);
        json_cad("sponsor", mejor->sponsor, true);
        char id[16];
        formatar_texto(id, sizeof id, "%d", mejor->id);
        json_cad("id", id, true);
        json_cad("host", mejor->host, true);
        imprimir("\"d\": %s, \"latency\": %s}, \"timestamp\": \"%s\", \"bytes_sent\": %s, \"bytes_received\": %s, \"share\": null, \"client\": {",
                 dist, ping, fecha, sb, sr);
        json_cad("ip", cli.ip, true);
        json_cad("lat", cli.lat, true);
        json_cad("lon", cli.lon, true);
        json_cad("isp", cli.isp, true);
        json_cad("country", cli.country, false);
        escrever_texto(SAIDA, "}}\n");
    }
    libera(servidores);
    return 0;
}
