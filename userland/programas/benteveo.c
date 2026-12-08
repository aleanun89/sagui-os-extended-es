// SPDX-License-Identifier: GPL-3.0-only
/* benteveo - lector de noticias RSS/Atom de SaguiOS (D615).
 *
 * Benteveo (el pájaro *Pitangus sulphuratus*, «bien te veo», el que lo anuncia todo a gritos) descarga feeds RSS 2.0,
 * RSS 1.0/RDF y Atom por HTTP o HTTPS y los enseña en tres zonas: las fuentes (con los artículos sin leer), los artículos
 * de la fuente elegida y el texto del artículo elegido (sin HTML). Todo el análisis (XML, fechas, HTML, OPML, ficheros) está
 * en benteveo_feed.h, que se prueba en el anfitrión (tests/h613_benteveo.py); aquí están la descarga, la ventana y las órdenes.
 *
 *   benteveo                       la ventana
 *   benteveo --fuentes             lista las fuentes (id, sin leer/total, nombre, dirección)
 *   benteveo --anadir URL [NOMBRE] descarga y añade una fuente (si la dirección es una página, busca su feed)
 *   benteveo --quitar ID | --renombrar ID NOMBRE
 *   benteveo --actualizar [ID]     descarga una fuente o todas
 *   benteveo --articulos ID        lista los artículos de la fuente
 *   benteveo --leer ID N           escribe el artículo N de la fuente
 *   benteveo --marcar ID N|todos [no]   marca leído (o, con «no», sin leer)
 *   benteveo --importar ARCHIVO | --exportar ARCHIVO     OPML
 *   benteveo --auto MINUTOS        actualización automática con la ventana abierta (0 = nunca)
 *   benteveo --prueba              comprobación del analizador compilado para SaguiOS
 *
 * Datos en /home/.config/benteveo: «fuentes» (una línea por fuente), «ajustes» y «fNN.cache» (los últimos artículos de cada
 * fuente, con el estado de leído, para leerlos sin red). Las descargas van en un hilo, así que la ventana no se bloquea. El
 * programa no trae ninguna fuente de serie: la lista empieza vacía (con un texto de ayuda). Sin coma flotante. */
#include "sagui.h"
#include "gui.h"
#include "tls.h"
#include "compressao.h"
#include "benteveo_feed.h"

#define DIR_CONF     "/home/.config/benteveo"
#define ARQ_FUENTES  DIR_CONF "/fuentes"
#define ARQ_AJUSTES  DIR_CONF "/ajustes"
#define MAX_FUENTES  48
#define MAX_ART      100
#define LIMITE_CUERPO (4 * 1024 * 1024)
#define MAX_REDIR    8

/* ------------------------------------------------------------- estado */

static bv_fuente_t fuentes[MAX_FUENTES];
static int nf, siguiente_id = 1, f_sel = -1, art_sel = -1;
static bv_art_t arts[MAX_ART];             /* los artículos de la fuente elegida */
static int na;
static bv_art_t nuevos[MAX_ART];           /* lo que acaba de bajar el hilo de descarga */
static bv_art_t viejos[MAX_ART], mezcla[MAX_ART];
static bool sucio;                         /* cambios de leído sin guardar */
static unsigned t_sucio;
static int auto_min;                       /* actualización automática (minutos; 0 = nunca) */

/* ------------------------------------------------------------- ficheros */

static char *leer_arquivo(const char *caminho, int *n)
{
    int fd = abrir(caminho, ABRIR_LER);
    if (fd < 0) return NULL;
    unsigned t = 0;
    char *d = ler_todo_fd(fd, &t);
    fechar(fd);
    if (d) *n = (int)t;
    return d;
}

static bool escribir_arquivo(const char *caminho, const void *d, int n)
{
    int fd = abrir(caminho, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd < 0) return false;
    int r = escrever_tudo(fd, d, (unsigned)n);
    fechar(fd);
    return r >= 0;
}

/* Crea una carpeta y las de más arriba (como «mkdir -p»). */
static bool garantir_pasta(const char *caminho)
{
    char t[160];
    copia_texto(t, caminho, sizeof t);
    for (size_t i = 1; i < sizeof t && t[i]; i++) {
        if (t[i] != '/') continue;
        t[i] = 0;
        int r = criar_pasta(t);
        t[i] = '/';
        if (r < 0 && r != ERRO_JA_EXISTE) return false;
    }
    int r = criar_pasta(t);
    return r == 0 || r == ERRO_JA_EXISTE;
}

static void ruta_cache(int id, char *o, int max) { formatar_texto(o, (size_t)max, "%s/f%d.cache", DIR_CONF, id); }

static void ajustes_leer(void)
{
    int n = 0;
    char *d = leer_arquivo(ARQ_AJUSTES, &n);
    auto_min = 0;
    if (!d) return;
    for (char *p = d; *p;) {
        char *fin = acha_char(p, '\n');
        if (fin) *fin = 0;
        if (comeca_com(p, "auto=")) auto_min = texto_para_int(p + 5);
        if (!fin) break;
        p = fin + 1;
    }
    libera(d);
    if (auto_min < 0 || auto_min > 100000) auto_min = 0;
}

static bool ajustes_guardar(void)
{
    char t[64];
    formatar_texto(t, sizeof t, "auto=%d\n", auto_min);
    return garantir_pasta(DIR_CONF) && escribir_arquivo(ARQ_AJUSTES, t, (int)tam_texto(t));
}

static void fuentes_cargar(void)
{
    nf = 0;
    siguiente_id = 1;
    int n = 0;
    char *d = leer_arquivo(ARQ_FUENTES, &n);
    if (!d) return;
    for (char *p = d; *p && nf < MAX_FUENTES;) {
        char *fin = acha_char(p, '\n');
        if (fin) *fin = 0;
        if (bv_fuente_de_linea(p, &fuentes[nf])) {
            if (fuentes[nf].id >= siguiente_id) siguiente_id = fuentes[nf].id + 1;
            nf++;
        }
        if (!fin) break;
        p = fin + 1;
    }
    libera(d);
}

static bool fuentes_guardar(void)
{
    if (!garantir_pasta(DIR_CONF)) return false;
    char *buf = aloca((size_t)nf * (BV_ENL * 2 + BV_TIT * 2 + 80) + 16);
    if (!buf) return false;
    int k = 0;
    for (int i = 0; i < nf; i++) {
        int m = bv_fuente_linea(&fuentes[i], buf + k, BV_ENL * 2 + BV_TIT * 2 + 80);
        if (m > 0) k += m;
    }
    char tmp[96];
    formatar_texto(tmp, sizeof tmp, "%s.nuevo", ARQ_FUENTES);
    bool ok = escribir_arquivo(tmp, buf, k);
    libera(buf);
    if (!ok) return false;
    apagar(ARQ_FUENTES);
    return renomear(tmp, ARQ_FUENTES) == 0;
}

/* Los artículos guardados de una fuente. Devuelve cuántos. */
static int cache_cargar(int id, bv_art_t *dst, int max)
{
    char ruta[96];
    ruta_cache(id, ruta, sizeof ruta);
    int n = 0;
    char *d = leer_arquivo(ruta, &n);
    if (!d) return 0;
    int k = bv_cache_leer(d, n, dst, max);
    libera(d);
    return k;
}

static bool cache_guardar(int id, const bv_art_t *a, int n)
{
    if (!garantir_pasta(DIR_CONF)) return false;
    char ruta[96], tmp[112];
    ruta_cache(id, ruta, sizeof ruta);
    formatar_texto(tmp, sizeof tmp, "%s.nuevo", ruta);
    int fd = abrir(tmp, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd < 0) return false;
    static char linea[2 * (BV_TIT + BV_ENL + BV_GUID + BV_RESUMEN) + 128];
    bool ok = true;
    for (int i = 0; i < n && ok; i++) {
        int m = bv_art_linea(&a[i], linea, sizeof linea);
        if (m > 0 && escrever_tudo(fd, linea, (unsigned)m) < 0) ok = false;
    }
    fechar(fd);
    if (!ok) { apagar(tmp); return false; }
    apagar(ruta);
    return renomear(tmp, ruta) == 0;
}

static int contar_noleidos(const bv_art_t *a, int n)
{
    int c = 0;
    for (int i = 0; i < n; i++) if (!a[i].leido) c++;
    return c;
}

static int fuente_por_id(int id)
{
    for (int i = 0; i < nf; i++) if (fuentes[i].id == id) return i;
    return -1;
}

static int fuente_por_url(const char *u)
{
    for (int i = 0; i < nf; i++) if (compara_texto(fuentes[i].url, u) == 0) return i;
    return -1;
}

/* Guarda los cambios de leído de la fuente elegida. */
static void guardar_sucio(void)
{
    if (!sucio) return;
    sucio = false;
    if (f_sel < 0 || f_sel >= nf) return;
    cache_guardar(fuentes[f_sel].id, arts, na);
    fuentes[f_sel].noleidos = contar_noleidos(arts, na);
    fuentes[f_sel].total = na;
    fuentes_guardar();
}

/* ------------------------------------------------------------- descarga */

enum { E_OK = 0, E_URL, E_RED, E_CERT, E_HTTP, E_RESP, E_GRANDE, E_GZIP, E_NO_FEED, E_VACIO, E_MEM, E_REDIR };

typedef struct {
    char    *datos;
    int      n;
    int      rc, http;
    char     detalle[200];
    char     url_final[BV_ENL];
} bajada_t;

static tls_config_t tls_cfg;
static bool tls_cfg_ok;
static char tls_err[200];

/* Baja url (siguiendo redirecciones y con gzip si el servidor lo manda). Quien llama libera b->datos. */
static void descargar(const char *url0, bajada_t *b)
{
    memset(b, 0, sizeof *b);
    char url[BV_ENL];
    copia_texto(url, url0, sizeof url);
    for (int red = 0;; red++) {
        url_t u;
        if (!url_separar(url, &u)) { b->rc = E_URL; copia_texto(b->detalle, url, sizeof b->detalle); return; }
        if (u.https && !tls_cfg_ok) {
            if (!tls_config_padrao(&tls_cfg, NULL, tls_err, sizeof tls_err)) { b->rc = E_CERT; copia_texto(b->detalle, tls_err, sizeof b->detalle); return; }
            tls_cfg_ok = true;
        }
        conexao_t con;
        int r = conexao_abrir(&con, &u, &tls_cfg);
        if (r < 0) {
            b->rc = r == TLS_ERRO_CERT ? E_CERT : E_RED;
            copia_texto(b->detalle, con.erro[0] ? con.erro : u.host, sizeof b->detalle);
            conexao_fechar(&con);
            return;
        }
        opcao_socket(con.fd, OPC_TEMPO_LIMITE, 20000);
        char pedido[1536];
        int np = http_montar_pedido(&u, "GET", "Accept: application/rss+xml, application/atom+xml, application/xml;q=0.9, text/xml;q=0.8, */*;q=0.5\r\nAccept-Encoding: gzip\r\n",
                                    pedido, sizeof pedido);
        if (np <= 0 || np >= (int)sizeof pedido || conexao_escrever(&con, pedido, (unsigned)np) < 0) { b->rc = E_RESP; conexao_fechar(&con); return; }
        http_resposta_t *hr = aloca(sizeof *hr);
        if (!hr) { b->rc = E_MEM; conexao_fechar(&con); return; }
        memset(hr, 0, sizeof *hr);
        if (http_ler_cabecalho_de(hr, conexao_ler, &con) < 0) { libera(hr); conexao_fechar(&con); b->rc = E_RESP; return; }
        int c = hr->codigo;
        char destino[BV_ENL];
        if ((c == 301 || c == 302 || c == 303 || c == 307 || c == 308) && http_campo(hr->cabecalho, "Location", destino, sizeof destino)) {
            libera(hr);
            conexao_fechar(&con);
            char nova[BV_ENL];
            if (red >= MAX_REDIR || !url_juntar(url, destino, nova, sizeof nova)) { b->rc = E_REDIR; return; }
            copia_texto(url, nova, sizeof url);
            continue;
        }
        if (c < 200 || c >= 300) { b->rc = E_HTTP; b->http = c; libera(hr); conexao_fechar(&con); return; }
        char cod[48];
        bool gz = http_campo(hr->cabecalho, "Content-Encoding", cod, sizeof cod) && bv_buscar(cod, bv_long(cod), "gzip") >= 0;
        int cap = 32768, tam = 0;
        uint8_t *cuerpo = aloca((size_t)cap + 8);
        if (!cuerpo) { libera(hr); conexao_fechar(&con); b->rc = E_MEM; return; }
        int res = 0;
        static uint8_t tmp[16384];
        for (;;) {
            int k = http_ler_corpo(hr, tmp, sizeof tmp);
            if (k < 0) { res = tam > 0 && k != ERRO_SEM_MEMORIA ? 0 : E_RESP; break; }   /* cortado: se aprovecha lo recibido */
            if (k == 0) break;
            if (tam + k > LIMITE_CUERPO) { res = E_GRANDE; break; }
            if (tam + k > cap) {
                while (tam + k > cap) cap *= 2;
                uint8_t *x = realoca(cuerpo, (size_t)cap + 8);
                if (!x) { res = E_MEM; break; }
                cuerpo = x;
            }
            memcpy(cuerpo + tam, tmp, (size_t)k);
            tam += k;
        }
        libera(hr);
        conexao_fechar(&con);
        if (res) { libera(cuerpo); b->rc = res; return; }
        if (tam >= 18 && (gz || eh_gzip(cuerpo, tam))) {
            uint32_t pista = (uint32_t)cuerpo[tam - 4] | (uint32_t)cuerpo[tam - 3] << 8 | (uint32_t)cuerpo[tam - 2] << 16 | (uint32_t)cuerpo[tam - 1] << 24;
            uint8_t *sal = NULL;
            int st = 0;
            if (pista > 24u * 1024 * 1024 || gzip_descomprimir(cuerpo, tam, &sal, &st, NULL, 0) != 0) { libera(cuerpo); b->rc = pista > 24u * 1024 * 1024 ? E_GRANDE : E_GZIP; return; }
            libera(cuerpo);
            cuerpo = sal;
            tam = st;
            uint8_t *x = realoca(cuerpo, (size_t)tam + 8);
            if (x) cuerpo = x;
        }
        memset(cuerpo + tam, 0, 8);
        b->datos = (char *)cuerpo;
        b->n = tam;
        copia_texto(b->url_final, url, sizeof b->url_final);
        return;
    }
}

/* Texto de un fallo para el usuario. */
static void texto_error(int rc, int http, const char *detalle, char *o, int max)
{
    switch (rc) {
    case E_URL:     formatar_texto(o, (size_t)max, _("La dirección no es válida: %s"), detalle); break;
    case E_RED:     formatar_texto(o, (size_t)max, _("Sin conexión: %s"), detalle); break;
    case E_CERT:    formatar_texto(o, (size_t)max, _("Certificado no válido: %s"), detalle); break;
    case E_HTTP:
        if (http == 404 || http == 410) formatar_texto(o, (size_t)max, _("No se ha encontrado la dirección (%d)"), http);
        else if (http == 401 || http == 403) formatar_texto(o, (size_t)max, _("Acceso denegado (%d)"), http);
        else if (http >= 500) formatar_texto(o, (size_t)max, _("Error del servidor (%d)"), http);
        else formatar_texto(o, (size_t)max, _("El servidor respondió %d"), http);
        break;
    case E_RESP:    copia_texto(o, _("Respuesta no válida o cortada del servidor"), (size_t)max); break;
    case E_GRANDE:  copia_texto(o, _("El feed es demasiado grande"), (size_t)max); break;
    case E_GZIP:    copia_texto(o, _("Respuesta comprimida dañada"), (size_t)max); break;
    case E_NO_FEED: copia_texto(o, _("No es un feed RSS ni Atom"), (size_t)max); break;
    case E_VACIO:   copia_texto(o, _("El servidor devolvió una respuesta vacía"), (size_t)max); break;
    case E_MEM:     copia_texto(o, _("Sin memoria"), (size_t)max); break;
    case E_REDIR:   copia_texto(o, _("Demasiadas redirecciones"), (size_t)max); break;
    default:        copia_texto(o, "", (size_t)max); break;
    }
}

/* ------------------------------------------------------------- el trabajo (hilo de descarga) */

enum { T_REFRESCAR = 0, T_ANADIR };
typedef struct {
    volatile int estado;          /* 0 libre, 1 pedido, 2 en curso, 3 hecho */
    int          tipo, id;
    char         url[BV_ENL];
    /* resultado */
    int          rc, http, nn;
    char         detalle[200];
    char         url_feed[BV_ENL];
    bv_info_t    info;
} trabajo_t;

static trabajo_t trab;
static volatile bool hilo_sale;
static thread_t *hilo;

/* Baja y analiza t->url. Deja los artículos en «nuevos» y lo demás en t. Sin llamadas a la interfaz: sirve para el hilo y
 * para las órdenes de consola. */
static void trabajo_ejecutar(trabajo_t *t)
{
    t->rc = E_OK; t->http = 0; t->nn = 0; t->detalle[0] = 0; t->url_feed[0] = 0;
    bajada_t *b = aloca(sizeof *b);
    if (!b) { t->rc = E_MEM; return; }
    descargar(t->url, b);
    if (b->rc) { t->rc = b->rc; t->http = b->http; copia_texto(t->detalle, b->detalle, sizeof t->detalle); libera(b); return; }
    copia_texto(t->url_feed, b->url_final, sizeof t->url_feed);
    int r = bv_analizar(b->datos, b->n, &t->info, nuevos, MAX_ART);
    if (r == BV_NO_FEED) {   /* ¿una página con el enlace al feed? */
        char href[BV_ENL], abs[BV_ENL];
        if (bv_descubrir(b->datos, b->n, href, sizeof href) && url_juntar(b->url_final, href, abs, sizeof abs)) {
            libera(b->datos);
            bajada_t *b2 = aloca(sizeof *b2);
            if (!b2) { libera(b); t->rc = E_MEM; return; }
            descargar(abs, b2);
            libera(b);
            b = b2;
            if (b->rc) { t->rc = b->rc; t->http = b->http; copia_texto(t->detalle, b->detalle, sizeof t->detalle); libera(b); return; }
            copia_texto(t->url_feed, b->url_final, sizeof t->url_feed);
            r = bv_analizar(b->datos, b->n, &t->info, nuevos, MAX_ART);
        }
    }
    if (b->datos) libera(b->datos);
    libera(b);
    if (r == BV_NO_FEED) t->rc = E_NO_FEED;
    else if (r == BV_VACIO) t->rc = E_VACIO;
    else t->nn = t->info.n;
}

static void *hilo_descarga(void *arg)
{
    (void)arg;
    while (!hilo_sale) {
        if (trab.estado == 1) {
            trab.estado = 2;
            trabajo_ejecutar(&trab);
            atomico_barreira();
            trab.estado = 3;
        } else dormir(40);
    }
    return NULL;
}

/* ------------------------------------------------------------- operaciones sobre las fuentes */

/* Mezcla lo bajado (nuevos[0..nn)) con la caché de la fuente i y la guarda. */
static int fusionar_en(int i, int nn, int *n_nuevos)
{
    int nv = cache_cargar(fuentes[i].id, viejos, MAX_ART);
    uint32_t ahora = hora_utc(NULL);
    int k = bv_fusionar(viejos, nv, nuevos, nn, mezcla, MAX_ART, ahora, n_nuevos);
    cache_guardar(fuentes[i].id, mezcla, k);
    fuentes[i].total = k;
    fuentes[i].noleidos = contar_noleidos(mezcla, k);
    fuentes[i].ult_ok = ahora;
    fuentes[i].error[0] = 0;
    return k;
}

static int anadir_fuente(const char *url, const char *nombre)
{
    if (nf >= MAX_FUENTES) return -1;
    bv_fuente_t *f = &fuentes[nf];
    memset(f, 0, sizeof *f);
    f->id = siguiente_id++;
    copia_texto(f->url, url, sizeof f->url);
    copia_texto(f->nombre, nombre && nombre[0] ? nombre : url, sizeof f->nombre);
    return nf++;
}

static void quitar_fuente(int i)
{
    char ruta[96];
    ruta_cache(fuentes[i].id, ruta, sizeof ruta);
    apagar(ruta);
    for (int k = i; k + 1 < nf; k++) fuentes[k] = fuentes[k + 1];
    nf--;
    fuentes_guardar();
}

/* El nombre por defecto de una fuente: el título del canal, o el servidor de la dirección. */
static void nombre_por_defecto(const bv_info_t *info, const char *url, char *o, int max)
{
    if (info && info->titulo[0]) { copia_texto(o, info->titulo, (size_t)max); return; }
    url_t u;
    if (url_separar(url, &u)) copia_texto(o, u.host, (size_t)max);
    else copia_texto(o, url, (size_t)max);
}

typedef struct { int n, nuevos_n; } opml_cuenta_t;
static void opml_anadir_cb(void *ctx, const char *nombre, const char *url)
{
    opml_cuenta_t *c = ctx;
    if (fuente_por_url(url) >= 0) return;
    if (anadir_fuente(url, nombre) >= 0) c->n++;
}

static int importar_opml(const char *ruta)
{
    int n = 0;
    char *d = leer_arquivo(ruta, &n);
    if (!d) return -1;
    opml_cuenta_t c = { 0, 0 };
    bv_opml_leer(d, n, opml_anadir_cb, &c);
    libera(d);
    fuentes_guardar();
    return c.n;
}

static int exportar_opml(const char *ruta)
{
    const char *nom[MAX_FUENTES], *url[MAX_FUENTES];
    for (int i = 0; i < nf; i++) { nom[i] = fuentes[i].nombre; url[i] = fuentes[i].url; }
    int max = nf * (BV_TIT * 6 + BV_ENL * 6 + 100) + 512;
    char *buf = aloca((size_t)max);
    if (!buf) return -1;
    int k = bv_opml_escribir(buf, max, nf, nom, url);
    bool ok = k > 0 && escribir_arquivo(ruta, buf, k);
    libera(buf);
    return ok ? nf : -1;
}

/* Abre un artículo en el navegador del sistema (Cipó; si no está, NetSurf). Solo http y https. */
static bool abrir_en_navegador(const char *url)
{
    if (!comeca_com(url, "http://") && !comeca_com(url, "https://")) return false;
    info_arquivo_t inf;
    const char *prog = info_arquivo("/apps/bin/cipo", &inf) == 0 ? "/apps/bin/cipo" : info_arquivo("/apps/bin/netsurf", &inf) == 0 ? "/apps/bin/netsurf" : NULL;
    if (!prog) return false;
    char *av[] = { (char *)(prog + 10), (char *)url, NULL };
    int pid = executar(prog, av);
    registrar("benteveo: abrir %s en %s (pid %d)\n", url, prog, pid);
    return pid > 0;
}

static void fecha_texto(uint32_t utc, char *o, int max)
{
    if (!utc) { copia_texto(o, "", (size_t)max); return; }
    fuso_data_t d;
    hora_local(utc, &d);
    formatar_data(o, max, "%Y-%m-%d %H:%M", &d);
}

/* ------------------------------------------------------------- órdenes de consola */

static int cli_fuente(const char *s)
{
    int id = texto_para_int(s);
    int i = fuente_por_id(id);
    if (i < 0) imprimir_em(ERROS, "benteveo: no hay ninguna fuente con el id %s\n", s);
    return i;
}

static int cli_refrescar(int i)
{
    static trabajo_t t;
    memset(&t, 0, sizeof t);
    t.tipo = T_REFRESCAR; t.id = fuentes[i].id;
    copia_texto(t.url, fuentes[i].url, sizeof t.url);
    trabajo_ejecutar(&t);
    if (t.rc) {
        texto_error(t.rc, t.http, t.detalle, fuentes[i].error, sizeof fuentes[i].error);
        imprimir("%s: ERROR: %s\n", fuentes[i].nombre, fuentes[i].error);
        registrar("benteveo: %s: error %d (%s)\n", fuentes[i].url, t.rc, fuentes[i].error);
        return 1;
    }
    int nuevos_n = 0;
    int k = fusionar_en(i, t.nn, &nuevos_n);
    imprimir("%s: %d articulos, %d nuevos, %d sin leer\n", fuentes[i].nombre, k, nuevos_n, fuentes[i].noleidos);
    registrar("benteveo: %s: %d articulos, %d nuevos\n", fuentes[i].url, k, nuevos_n);
    return 0;
}

static int cli_articulos(int i)
{
    int n = cache_cargar(fuentes[i].id, viejos, MAX_ART);
    for (int k = 0; k < n; k++) {
        char f[32];
        fecha_texto(viejos[k].fecha, f, sizeof f);
        imprimir("%3d %c %-16s %s\n", k + 1, viejos[k].leido ? '-' : '*', f, viejos[k].titulo);
    }
    return 0;
}

static int cli_principal(int argc, char **argv)
{
    const char *a = argv[1];
    ajustes_leer();
    fuentes_cargar();
    if (!compara_texto(a, "--fuentes")) {
        for (int i = 0; i < nf; i++)
            imprimir("%d\t%d/%d\t%s\t%s\n", fuentes[i].id, fuentes[i].noleidos, fuentes[i].total, fuentes[i].nombre, fuentes[i].url);
        if (!nf) imprimir("(sin fuentes)\n");
        return 0;
    }
    if (!compara_texto(a, "--anadir") && argc >= 3) {
        int e = fuente_por_url(argv[2]);
        if (e >= 0) { imprimir("Ya estaba: %s (id %d)\n", fuentes[e].nombre, fuentes[e].id); return 0; }
        static trabajo_t t;
        memset(&t, 0, sizeof t);
        copia_texto(t.url, argv[2], sizeof t.url);
        trabajo_ejecutar(&t);
        if (t.rc) {
            char m[200];
            texto_error(t.rc, t.http, t.detalle, m, sizeof m);
            imprimir_em(ERROS, "benteveo: %s\n", m);
            imprimir("ERROR: %s\n", m);
            return 1;
        }
        e = fuente_por_url(t.url_feed);
        if (e >= 0) { imprimir("Ya estaba: %s (id %d)\n", fuentes[e].nombre, fuentes[e].id); return 0; }
        char nom[BV_TIT];
        if (argc >= 4) copia_texto(nom, argv[3], sizeof nom);
        else nombre_por_defecto(&t.info, t.url_feed, nom, sizeof nom);
        int i = anadir_fuente(t.url_feed, nom);
        if (i < 0) { imprimir("ERROR: demasiadas fuentes\n"); return 1; }
        int nu = 0;
        fusionar_en(i, t.nn, &nu);
        if (!fuentes_guardar()) { imprimir("ERROR: no se pudo guardar en %s\n", DIR_CONF); return 1; }
        imprimir("Anadida: %s (id %d), %d articulos\n", fuentes[i].nombre, fuentes[i].id, fuentes[i].total);
        registrar("benteveo: anadida %s id %d con %d articulos\n", fuentes[i].url, fuentes[i].id, fuentes[i].total);
        return 0;
    }
    if (!compara_texto(a, "--quitar") && argc >= 3) {
        int i = cli_fuente(argv[2]);
        if (i < 0) return 1;
        imprimir("Quitada: %s\n", fuentes[i].nombre);
        quitar_fuente(i);
        return 0;
    }
    if (!compara_texto(a, "--renombrar") && argc >= 4) {
        int i = cli_fuente(argv[2]);
        if (i < 0) return 1;
        copia_texto(fuentes[i].nombre, argv[3], sizeof fuentes[i].nombre);
        fuentes_guardar();
        imprimir("Renombrada: %s\n", fuentes[i].nombre);
        return 0;
    }
    if (!compara_texto(a, "--actualizar")) {
        int mal = 0;
        if (argc >= 3) { int i = cli_fuente(argv[2]); if (i < 0) return 1; mal = cli_refrescar(i); }
        else for (int i = 0; i < nf; i++) mal += cli_refrescar(i);
        fuentes_guardar();
        return mal ? 1 : 0;
    }
    if (!compara_texto(a, "--articulos") && argc >= 3) {
        int i = cli_fuente(argv[2]);
        return i < 0 ? 1 : cli_articulos(i);
    }
    if (!compara_texto(a, "--leer") && argc >= 4) {
        int i = cli_fuente(argv[2]);
        if (i < 0) return 1;
        int n = cache_cargar(fuentes[i].id, viejos, MAX_ART), k = texto_para_int(argv[3]) - 1;
        if (k < 0 || k >= n) { imprimir_em(ERROS, "benteveo: no hay ese articulo\n"); return 1; }
        char f[32];
        fecha_texto(viejos[k].fecha, f, sizeof f);
        imprimir("%s\n%s\n%s\n\n%s\n", viejos[k].titulo, f, viejos[k].enlace, viejos[k].resumen);
        return 0;
    }
    if (!compara_texto(a, "--marcar") && argc >= 4) {
        int i = cli_fuente(argv[2]);
        if (i < 0) return 1;
        bool leido = !(argc >= 5 && !compara_texto(argv[4], "no"));
        int n = cache_cargar(fuentes[i].id, viejos, MAX_ART);
        if (!compara_texto(argv[3], "todos")) for (int k = 0; k < n; k++) viejos[k].leido = leido;
        else {
            int k = texto_para_int(argv[3]) - 1;
            if (k < 0 || k >= n) { imprimir_em(ERROS, "benteveo: no hay ese articulo\n"); return 1; }
            viejos[k].leido = leido;
        }
        cache_guardar(fuentes[i].id, viejos, n);
        fuentes[i].noleidos = contar_noleidos(viejos, n);
        fuentes_guardar();
        imprimir("%s: %d sin leer\n", fuentes[i].nombre, fuentes[i].noleidos);
        return 0;
    }
    if (!compara_texto(a, "--importar") && argc >= 3) {
        int n = importar_opml(argv[2]);
        if (n < 0) { imprimir_em(ERROS, "benteveo: no se puede leer %s\n", argv[2]); return 1; }
        imprimir("Importadas %d fuentes\n", n);
        return 0;
    }
    if (!compara_texto(a, "--exportar") && argc >= 3) {
        int n = exportar_opml(argv[2]);
        if (n < 0) { imprimir_em(ERROS, "benteveo: no se puede escribir %s\n", argv[2]); return 1; }
        imprimir("Exportadas %d fuentes\n", n);
        return 0;
    }
    if (!compara_texto(a, "--auto") && argc >= 3) {
        auto_min = texto_para_int(argv[2]);
        if (auto_min < 0) auto_min = 0;
        imprimir(ajustes_guardar() ? "Actualizacion automatica: %d minutos\n" : "ERROR al guardar (%d)\n", auto_min);
        return 0;
    }
    return -1;
}

/* La comprobación del analizador en el SaguiOS (con la aritmética de 32 bits y la libsagui). */
static int prueba(void)
{
    static const char xml[] =
        "<?xml version=\"1.0\"?><rss version=\"2.0\"><channel><title>Canal &amp; prueba</title>"
        "<item><title>Uno</title><link>http://p.invalid/1</link><pubDate>Tue, 10 Jun 2025 04:00:00 +0200</pubDate>"
        "<description><![CDATA[<p>Hola <b>mundo</b></p><p>dos</p>]]></description></item>"
        "<item><title>Dos</title><dc:date>2025-06-09T18:30:02Z</dc:date></item></channel></rss>";
    bool ok = bv_analizar(xml, (int)sizeof xml - 1, &trab.info, nuevos, MAX_ART) == BV_OK;
    ok = ok && trab.info.n == 2 && compara_texto(trab.info.titulo, "Canal & prueba") == 0;
    ok = ok && nuevos[0].fecha == 1749520800u && nuevos[1].fecha == 1749493802u;
    ok = ok && compara_texto(nuevos[0].resumen, "Hola mundo\n\ndos") == 0 && compara_texto(nuevos[0].enlace, "http://p.invalid/1") == 0;
    imprimir("benteveo: %s\n", ok ? "analizador correcto" : "FALLO del analizador");
    registrar("benteveo: prueba %s\n", ok ? "correcta" : "fallida");
    return ok ? 0 : 1;
}

/* ------------------------------------------------------------- la ventana */

#define VENT_L 940
#define VENT_A 600
#define LAT_L  214
#define ALTO_MENU 22
#define ALTO_BARRA 28
#define ALTO_ESTADO 22
#define ALTO_CAB 58

static jan_t *J;
static barra_menu_t menu;
static char menu_txt[4][560], menu_nom[4][24];
static botao_t b_anadir, b_act, b_todas, b_leido, b_nav;
static lista_t l_fu, l_ar;
static area_t a_res;
static char wrap_buf[BV_RESUMEN * 2];
static int foco;                          /* 0 fuentes, 1 artículos, 2 texto */
static char estado_msg[200];
static bool estado_error;
static unsigned t_estado;
static int cola[MAX_FUENTES + 1], cola_n, cola_total, cola_hechas;
static bool trabajando;
static int trabajo_idx_id;                /* id de la fuente que se está bajando */
static unsigned t_auto;
static int cab_y;                         /* y de la cabecera del texto */

static void poner_estado(const char *t, bool error)
{
    copia_texto(estado_msg, t, sizeof estado_msg);
    estado_error = error;
    t_estado = tempo_ms();
}

static void dibujar_todo(void);

static void salto_linea(const char *s, int max_cols, int *n, int *salto)
{
    /* longitud de la línea que cabe en max_cols (corta en el último espacio) */
    int i = 0, ult = -1;
    while (s[i] && s[i] != '\n' && i < max_cols) { if (s[i] == ' ') ult = i; i++; }
    if (!s[i] || s[i] == '\n') { *n = i; *salto = s[i] == '\n' ? 1 : 0; return; }
    if (ult > 0) { *n = ult; *salto = 1; return; }
    *n = i; *salto = 0;
}

/* Ajusta el texto al ancho (en columnas) y lo deja en el área. */
static void texto_al_area(const char *t)
{
    int cols = (a_res.l - 12 - 12) / LETRA_L;
    if (cols < 10) cols = 10;
    int k = 0;
    for (const char *p = t; *p && k < (int)sizeof wrap_buf - 4;) {
        int n, s;
        salto_linea(p, cols, &n, &s);
        if (k + n + 2 >= (int)sizeof wrap_buf) break;
        memcpy(wrap_buf + k, p, (size_t)n);
        k += n;
        wrap_buf[k++] = '\n';
        p += n + s;
    }
    if (k > 0) k--;
    wrap_buf[k] = 0;
    area_definir(&a_res, wrap_buf, k);
    a_res.topo = 0;
    a_res.cursor = 0;
    a_res.ancora = -1;
}

static void refrescar_texto(void)
{
    static char t[BV_RESUMEN + 600];
    char f[40];
    if (art_sel >= 0 && art_sel < na) {
        copia_texto(t, arts[art_sel].resumen[0] ? arts[art_sel].resumen : _("(este artículo no trae texto: ábrelo en el navegador)"), sizeof t);
    } else if (f_sel >= 0 && f_sel < nf) {
        bv_fuente_t *fu = &fuentes[f_sel];
        fecha_texto(fu->ult_ok, f, sizeof f);
        if (fu->error[0]) formatar_texto(t, sizeof t, _("No se ha podido actualizar esta fuente:\n%s\n\nDirección: %s"), fu->error, fu->url);
        else if (na == 0) formatar_texto(t, sizeof t, _("Esta fuente no tiene artículos todavía. Pulsa «Actualizar».\n\nDirección: %s"), fu->url);
        else formatar_texto(t, sizeof t, _("Dirección: %s\nÚltima actualización: %s\nArtículos: %d (%d sin leer)\n\nElige un artículo de la lista."),
                            fu->url, f[0] ? f : _("nunca"), fu->total, fu->noleidos);
    } else {
        copia_texto(t, _("Benteveo todavía no tiene fuentes.\n\nPulsa «Añadir fuente» y escribe la dirección de un feed RSS o Atom, o la de una página "
                         "web: Benteveo busca su feed. También puedes importar una lista OPML desde el menú Archivo.\n\n"
                         "Los artículos se guardan, así que se pueden leer sin conexión."), sizeof t);
    }
    texto_al_area(t);
}

static void sel_fuente(int i)
{
    guardar_sucio();
    f_sel = i;
    art_sel = -1;
    na = 0;
    if (i >= 0 && i < nf) {
        na = cache_cargar(fuentes[i].id, arts, MAX_ART);
        fuentes[i].total = na;
        fuentes[i].noleidos = contar_noleidos(arts, na);
    }
    l_fu.sel = i;
    l_ar.qtd = na;
    l_ar.sel = -1;
    l_ar.topo = 0;
    refrescar_texto();
}

static void sel_articulo(int i)
{
    if (i < 0 || i >= na) return;
    art_sel = i;
    l_ar.sel = i;
    if (!arts[i].leido) {
        arts[i].leido = 1;
        if (f_sel >= 0) fuentes[f_sel].noleidos = contar_noleidos(arts, na);
        sucio = true;
        t_sucio = tempo_ms();
    }
    refrescar_texto();
}

static void marcar_art(int i, bool leido)
{
    if (i < 0 || i >= na) return;
    arts[i].leido = leido;
    if (f_sel >= 0) fuentes[f_sel].noleidos = contar_noleidos(arts, na);
    sucio = true;
    t_sucio = tempo_ms();
}

static void marcar_todo(void)
{
    for (int i = 0; i < na; i++) arts[i].leido = 1;
    if (f_sel >= 0) fuentes[f_sel].noleidos = 0;
    sucio = true;
    t_sucio = tempo_ms();
}

static void siguiente_no_leido(void)
{
    for (int k = 1; k <= na; k++) {
        int i = ((art_sel < 0 ? -1 : art_sel) + k) % na;
        if (na && !arts[i].leido) { sel_articulo(i); foco = 1; return; }
    }
    /* ninguno en esta fuente: la siguiente con artículos sin leer */
    for (int k = 1; k <= nf; k++) {
        int i = (f_sel + k) % nf;
        if (nf && fuentes[i].noleidos > 0) {
            sel_fuente(i);
            for (int q = 0; q < na; q++) if (!arts[q].leido) { sel_articulo(q); break; }
            foco = 1;
            return;
        }
    }
    poner_estado(_("No quedan artículos sin leer"), false);
}

/* ---- cola de descargas ---- */

static void encolar(int id)
{
    for (int i = 0; i < cola_n; i++) if (cola[i] == id) return;
    if (id == trabajo_idx_id && trabajando) return;
    if (cola_n < MAX_FUENTES) { cola[cola_n++] = id; cola_total++; }
}

static void encolar_todas(void)
{
    for (int i = 0; i < nf; i++) encolar(fuentes[i].id);
}

static void arrancar_trabajo(int tipo, int id, const char *url)
{
    trab.tipo = tipo;
    trab.id = id;
    copia_texto(trab.url, url, sizeof trab.url);
    trabajando = true;
    trabajo_idx_id = id;
    atomico_barreira();
    trab.estado = 1;
}

static void siguiente_en_cola(void)
{
    if (trabajando || cola_n == 0) return;
    int id = cola[0];
    for (int k = 0; k + 1 < cola_n; k++) cola[k] = cola[k + 1];
    cola_n--;
    int i = fuente_por_id(id);
    if (i < 0) { cola_hechas++; return; }
    arrancar_trabajo(T_REFRESCAR, id, fuentes[i].url);
}

static void terminar_trabajo(void)
{
    atomico_barreira();
    char m[260];
    int rc = trab.rc;
    if (trab.tipo == T_ANADIR) {
        if (rc) {
            texto_error(rc, trab.http, trab.detalle, m, sizeof m);
            poner_estado(m, true);
            mensagem(_("Añadir fuente"), m);
        } else {
            int e = fuente_por_url(trab.url_feed);
            if (e >= 0) {
                sel_fuente(e);
                poner_estado(_("Esa fuente ya estaba en la lista"), false);
            } else {
                char nom[BV_TIT];
                nombre_por_defecto(&trab.info, trab.url_feed, nom, sizeof nom);
                int i = anadir_fuente(trab.url_feed, nom);
                if (i < 0) { mensagem(_("Añadir fuente"), _("Hay demasiadas fuentes")); }
                else {
                    int nu = 0;
                    guardar_sucio();
                    fusionar_en(i, trab.nn, &nu);
                    fuentes_guardar();
                    sel_fuente(i);
                    formatar_texto(m, sizeof m, _("Fuente añadida: %s (%d artículos)"), fuentes[i].nombre, fuentes[i].total);
                    poner_estado(m, false);
                    registrar("benteveo: anadida %s con %d articulos\n", fuentes[i].url, fuentes[i].total);
                }
            }
        }
    } else {
        int i = fuente_por_id(trab.id);
        if (i >= 0) {
            if (rc) {
                texto_error(rc, trab.http, trab.detalle, fuentes[i].error, sizeof fuentes[i].error);
                formatar_texto(m, sizeof m, "%s: %s", fuentes[i].nombre, fuentes[i].error);
                poner_estado(m, true);
                registrar("benteveo: %s: error %d\n", fuentes[i].url, rc);
                if (i == f_sel) refrescar_texto();
            } else {
                guardar_sucio();
                bv_art_t guardado_sel;
                bool tenia = f_sel == i && art_sel >= 0 && art_sel < na;
                if (tenia) guardado_sel = arts[art_sel];
                int nu = 0;
                fusionar_en(i, trab.nn, &nu);
                if (!fuentes[i].nombre[0]) copia_texto(fuentes[i].nombre, trab.info.titulo, sizeof fuentes[i].nombre);
                fuentes_guardar();
                registrar("benteveo: %s: %d articulos, %d nuevos\n", fuentes[i].url, fuentes[i].total, nu);
                if (i == f_sel) {
                    na = fuentes[i].total;
                    memcpy(arts, mezcla, (size_t)na * sizeof arts[0]);
                    l_ar.qtd = na;
                    art_sel = -1;
                    if (tenia)
                        for (int q = 0; q < na; q++)
                            if (compara_texto(arts[q].guid, guardado_sel.guid) == 0) { art_sel = q; break; }
                    l_ar.sel = art_sel;
                    refrescar_texto();
                }
                if (nu > 0) { formatar_texto(m, sizeof m, _("%s: %d artículos nuevos"), fuentes[i].nombre, nu); poner_estado(m, false); }
            }
        }
        cola_hechas++;
    }
    trabajando = false;
    trab.estado = 0;
    if (!trabajando && cola_n == 0 && cola_total) {
        if (trab.tipo == T_REFRESCAR && !estado_error) poner_estado(_("Actualización terminada"), false);
        cola_total = cola_hechas = 0;
    }
}

/* ---- dibujo ---- */

static void fila_fuente(jan_t *j, lista_t *l, int i, int y)
{
    bv_fuente_t *f = &fuentes[i];
    bool sel = i == l->sel;
    if (sel) g_retangulo(j, l->x + 2, y, l->l - 4, LISTA_ALTURA_ITEM, COR_SELECAO);
    uint32_t cor = sel ? COR_SEL_TEXTO : (f->noleidos > 0 ? COR_TEXTO : COR_TEXTO_FRACO);
    char c[16] = "";
    if (f->noleidos > 0) formatar_texto(c, sizeof c, "%d", f->noleidos);
    int cw = (int)tam_texto(c) * LETRA_L, tx = l->x + 6;
    if (f->error[0]) { g_texto(j, tx, y + 2, "!", sel ? COR_SEL_TEXTO : 0xE0453A); tx += LETRA_L + 2; }
    int cols = (l->x + l->l - tx - cw - 16) / LETRA_L;
    if (cols > 0) g_texto_n(j, tx, y + 2, f->nombre, cols, cor);
    if (cw) g_texto(j, l->x + l->l - cw - 12, y + 2, c, sel ? COR_SEL_TEXTO : COR_DESTAQUE);
}

static void barra_lista(jan_t *j, lista_t *l, int vis)
{
    if (l->qtd <= vis) return;
    int trilho = l->a - 4, pol_a = trilho * vis / l->qtd;
    if (pol_a < 8) pol_a = 8;
    if (pol_a > trilho) pol_a = trilho;
    int pol_y = (trilho - pol_a) * l->topo / (l->qtd - vis);
    g_retangulo(j, l->x + l->l - 6, l->y + 2 + pol_y, 4, pol_a, sagui_esq.scroll_polegar);
}

static void desenhar_fuentes(jan_t *j, lista_t *l)
{
    int vis = (l->a - 4) / LISTA_ALTURA_ITEM;
    if (vis < 1) vis = 1;
    int max = l->qtd - vis;
    if (l->topo > max) l->topo = max;
    if (l->topo < 0) l->topo = 0;
    g_retangulo(j, l->x, l->y, l->l, l->a, COR_CAMPO);
    g_moldura(j, l->x, l->y, l->l, l->a, foco == 0 ? COR_DESTAQUE : COR_BORDA);
    for (int k = 0; k < vis && l->topo + k < l->qtd; k++) fila_fuente(j, l, l->topo + k, l->y + 2 + k * LISTA_ALTURA_ITEM);
    if (l->qtd == 0) g_texto(j, l->x + 8, l->y + 8, _("(sin fuentes)"), COR_TEXTO_FRACO);
    barra_lista(j, l, vis);
    jan_mostrar_area(j, l->x, l->y, l->l, l->a);
}

static void desenhar_articulos(jan_t *j, lista_t *l)
{
    int vis = (l->a - 4) / LISTA_ALTURA_ITEM;
    if (vis < 1) vis = 1;
    int max = l->qtd - vis;
    if (l->topo > max) l->topo = max;
    if (l->topo < 0) l->topo = 0;
    g_retangulo(j, l->x, l->y, l->l, l->a, COR_CAMPO);
    g_moldura(j, l->x, l->y, l->l, l->a, foco == 1 ? COR_DESTAQUE : COR_BORDA);
    for (int k = 0; k < vis && l->topo + k < l->qtd; k++) {
        int i = l->topo + k, y = l->y + 2 + k * LISTA_ALTURA_ITEM;
        bool sel = i == l->sel;
        if (sel) g_retangulo(j, l->x + 2, y, l->l - 4, LISTA_ALTURA_ITEM, COR_SELECAO);
        uint32_t cor = sel ? COR_SEL_TEXTO : (arts[i].leido ? COR_TEXTO_FRACO : COR_TEXTO);
        if (!arts[i].leido) g_retangulo(j, l->x + 7, y + 7, 6, 6, sel ? COR_SEL_TEXTO : COR_DESTAQUE);
        char f[32];
        fecha_texto(arts[i].fecha, f, sizeof f);
        int fw = (int)tam_texto(f) * LETRA_L;
        int cols = (l->l - 24 - fw - 20) / LETRA_L;
        if (cols > 0) g_texto_n(j, l->x + 20, y + 2, arts[i].titulo, cols, cor);
        if (fw) g_texto(j, l->x + l->l - fw - 14, y + 2, f, sel ? COR_SEL_TEXTO : COR_TEXTO_FRACO);
    }
    if (l->qtd == 0 && f_sel >= 0) g_texto(j, l->x + 8, l->y + 8, _("(sin artículos)"), COR_TEXTO_FRACO);
    barra_lista(j, l, vis);
    jan_mostrar_area(j, l->x, l->y, l->l, l->a);
}

static void dibujar_cabecera(jan_t *j)
{
    int x = l_ar.x, w = l_ar.l;
    g_retangulo(j, x, cab_y, w, ALTO_CAB, COR_FUNDO);
    char f[40], l1[300], l2[300];
    if (art_sel >= 0 && art_sel < na) {
        fecha_texto(arts[art_sel].fecha, f, sizeof f);
        int cols = w / LETRA_L - 1;
        g_texto_n(j, x + 2, cab_y + 2, arts[art_sel].titulo, cols, COR_TEXTO);
        g_texto_n(j, x + 2, cab_y + 2, arts[art_sel].titulo, cols, COR_TEXTO);   /* doble trazo: negrita */
        if (f_sel >= 0) formatar_texto(l1, sizeof l1, "%s  -  %s", f[0] ? f : _("sin fecha"), fuentes[f_sel].nombre);
        else copia_texto(l1, f, sizeof l1);
        g_texto_n(j, x + 2, cab_y + 20, l1, cols, COR_TEXTO_FRACO);
        copia_texto(l2, arts[art_sel].enlace, sizeof l2);
        g_texto_n(j, x + 2, cab_y + 38, l2, cols, COR_DESTAQUE);
    } else if (f_sel >= 0 && f_sel < nf) {
        g_texto_n(j, x + 2, cab_y + 2, fuentes[f_sel].nombre, w / LETRA_L - 1, COR_TEXTO);
        g_texto_n(j, x + 2, cab_y + 2, fuentes[f_sel].nombre, w / LETRA_L - 1, COR_TEXTO);
    } else g_texto(j, x + 2, cab_y + 2, "Benteveo", COR_TEXTO);
    jan_mostrar_area(j, x, cab_y, w, ALTO_CAB);
}

static void dibujar_estado(jan_t *j)
{
    int y = j->alt - ALTO_ESTADO;
    g_retangulo(j, 0, y, j->larg, ALTO_ESTADO, W98_FACE);
    g_bisel(j, 0, y, j->larg, ALTO_ESTADO, true);
    char t[260];
    if (trabajando || cola_n > 0) {
        int i = fuente_por_id(trabajo_idx_id);
        const char *p = "..." + (3 - (int)((tempo_ms() / 400) % 4 > 3 ? 3 : (tempo_ms() / 400) % 4));
        if (trab.tipo == T_ANADIR && trabajando) formatar_texto(t, sizeof t, _("Buscando el feed%s"), p);
        else formatar_texto(t, sizeof t, _("Actualizando %d de %d: %s%s"), cola_hechas + 1, cola_total ? cola_total : 1, i >= 0 ? fuentes[i].nombre : "", p);
        g_texto_n(j, 6, y + 3, t, (j->larg - 160) / LETRA_L, COR_TEXTO);
    } else if (estado_msg[0]) {
        g_texto_n(j, 6, y + 3, estado_msg, (j->larg - 160) / LETRA_L, estado_error ? 0xC02020 : COR_TEXTO);
    }
    char d[64];
    if (auto_min > 0) formatar_texto(d, sizeof d, _("Automático: %d min"), auto_min);
    else copia_texto(d, _("Automático: no"), sizeof d);
    g_texto(j, j->larg - (int)tam_texto(d) * LETRA_L - 8, y + 3, d, COR_TEXTO_FRACO);
    jan_mostrar_area(j, 0, y, j->larg, ALTO_ESTADO);
}

static void colocar(void)
{
    int w = J->larg, h = J->alt;
    int top = ALTO_MENU + ALTO_BARRA + 4, bot = h - ALTO_ESTADO - 4;
    l_fu.x = 6; l_fu.y = top; l_fu.l = LAT_L; l_fu.a = bot - top;
    int rx = 6 + LAT_L + 6, rw = w - rx - 6;
    int ha = (bot - top) * 38 / 100;
    if (ha < 80) ha = 80;
    l_ar.x = rx; l_ar.y = top; l_ar.l = rw; l_ar.a = ha;
    cab_y = top + ha + 4;
    a_res.x = rx; a_res.y = cab_y + ALTO_CAB; a_res.l = rw; a_res.a = bot - a_res.y;
    if (a_res.a < 40) a_res.a = 40;
    area_mudar_tamanho(&a_res, rw, a_res.a);
    a_res.y = cab_y + ALTO_CAB;
    barra_menu_iniciar(&menu, 0, 0, w);
    int x = 6, y = ALTO_MENU + 2;
    botao_t *bs[5] = { &b_anadir, &b_act, &b_todas, &b_leido, &b_nav };
    const char *tx[5] = { _("Añadir fuente"), _("Actualizar"), _("Actualizar todas"), _("Marcar todo leído"), _("Abrir en el navegador") };
    for (int i = 0; i < 5; i++) {
        int bw = g_largura_texto(tx[i]) + 24;
        *bs[i] = (botao_t){ x, y, bw, 24, tx[i], false };
        x += bw + 6;
    }
}

static void dibujar_todo(void)
{
    g_retangulo(J, 0, 0, J->larg, J->alt, COR_FUNDO);
    barra_menu_desenhar(J, &menu);
    boton98(J, &b_anadir); boton98(J, &b_act); boton98(J, &b_todas); boton98(J, &b_leido); boton98(J, &b_nav);
    desenhar_fuentes(J, &l_fu);
    desenhar_articulos(J, &l_ar);
    dibujar_cabecera(J);
    area_desenhar(J, &a_res);
    dibujar_estado(J);
    jan_mostrar(J);
}

static void armar_menus(void)
{
    formatar_texto(menu_txt[0], sizeof menu_txt[0], "%s\tCtrl+N\n%s\tCtrl+O\n%s\tCtrl+S\n-\n%s\tCtrl+Q", _("Añadir fuente..."), _("Importar OPML..."), _("Exportar OPML..."), _("Salir"));
    formatar_texto(menu_txt[1], sizeof menu_txt[1], "%s\tF5\n%s\tF6\n-\n%s\tF2\n%s\tSupr\n-\n%s\tCtrl+L", _("Actualizar"), _("Actualizar todas"), _("Renombrar..."), _("Quitar"), _("Marcar todo leído"));
    formatar_texto(menu_txt[2], sizeof menu_txt[2], "%s\tIntro\n%s\tM\n%s\tEspacio", _("Abrir en el navegador"), _("Marcar leído o sin leer"), _("Siguiente sin leer"));
    static const int minutos[5] = { 0, 15, 30, 60, 180 };
    const char *nom[5] = { _("Nunca"), _("Cada 15 minutos"), _("Cada 30 minutos"), _("Cada hora"), _("Cada 3 horas") };
    int k = 0;
    menu_txt[3][0] = 0;
    for (int i = 0; i < 5; i++) {
        k += formatar_texto(menu_txt[3] + k, sizeof menu_txt[3] - (size_t)k, "%s%s%s", i ? "\n" : "", minutos[i] == auto_min ? "> " : "   ", nom[i]);
    }
    copia_texto(menu_nom[0], _("Archivo"), sizeof menu_nom[0]);
    copia_texto(menu_nom[1], _("Fuente"), sizeof menu_nom[1]);
    copia_texto(menu_nom[2], _("Artículo"), sizeof menu_nom[2]);
    copia_texto(menu_nom[3], _("Automático"), sizeof menu_nom[3]);
    for (int i = 0; i < 4; i++) { menu.nomes[i] = menu_nom[i]; menu.itens[i] = menu_txt[i]; }
    menu.n = 4;
}

/* ---- acciones de la ventana ---- */

static void accion_anadir(void)
{
    static char url[BV_ENL];
    url[0] = 0;
    if (!pedir_texto(_("Añadir fuente"), _("Dirección del feed o de la página web:"), url, sizeof url) || !url[0]) return;
    char *u = url;
    while (*u == ' ') u++;
    if (!comeca_com(u, "http://") && !comeca_com(u, "https://")) {
        static char con[BV_ENL];
        formatar_texto(con, sizeof con, "https://%s", u);
        copia_texto(url, con, sizeof url);
        u = url;
    }
    if (trabajando) { poner_estado(_("Espera a que acabe la descarga en curso"), false); return; }
    int e = fuente_por_url(u);
    if (e >= 0) { sel_fuente(e); poner_estado(_("Esa fuente ya estaba en la lista"), false); return; }
    arrancar_trabajo(T_ANADIR, 0, u);
}

static void accion_actualizar(bool todas)
{
    if (todas) encolar_todas();
    else if (f_sel >= 0) encolar(fuentes[f_sel].id);
    cola_hechas = trabajando ? cola_hechas : 0;
    if (!todas && f_sel < 0) poner_estado(_("Elige primero una fuente"), false);
}

static void accion_renombrar(void)
{
    if (f_sel < 0) return;
    char n[BV_TIT];
    copia_texto(n, fuentes[f_sel].nombre, sizeof n);
    if (pedir_texto(_("Renombrar fuente"), _("Nombre nuevo:"), n, sizeof n) && n[0]) {
        copia_texto(fuentes[f_sel].nombre, n, sizeof fuentes[f_sel].nombre);
        fuentes_guardar();
    }
}

static void accion_quitar(void)
{
    if (f_sel < 0) return;
    char m[300];
    formatar_texto(m, sizeof m, _("¿Quitar la fuente «%s» y sus artículos guardados?"), fuentes[f_sel].nombre);
    if (!confirmar(_("Quitar fuente"), m)) return;
    sucio = false;
    if (trabajando && trabajo_idx_id == fuentes[f_sel].id) trabajo_idx_id = 0;
    quitar_fuente(f_sel);
    l_fu.qtd = nf;
    sel_fuente(nf ? (f_sel >= nf ? nf - 1 : f_sel) : -1);
}

static void accion_importar(void)
{
    char ruta[160] = "/home";
    if (!dialogo_abrir(_("Importar OPML"), _("OPML (*.opml *.xml)|*.opml;*.xml|Todos los archivos|*"), "/home", ruta, sizeof ruta) || !ruta[0]) return;
    int n = importar_opml(ruta);
    char m[160];
    if (n < 0) copia_texto(m, _("No se ha podido leer el archivo"), sizeof m);
    else formatar_texto(m, sizeof m, _("Importadas %d fuentes nuevas"), n);
    poner_estado(m, n < 0);
    l_fu.qtd = nf;
    if (n > 0) { if (f_sel < 0) sel_fuente(0); encolar_todas(); }
}

static void accion_exportar(void)
{
    char ruta[160] = "/home/benteveo.opml";
    if (!dialogo_guardar(_("Exportar OPML"), _("OPML (*.opml)|*.opml"), "/home/benteveo.opml", ruta, sizeof ruta) || !ruta[0]) return;
    int n = exportar_opml(ruta);
    char m[160];
    if (n < 0) copia_texto(m, _("No se ha podido escribir el archivo"), sizeof m);
    else formatar_texto(m, sizeof m, _("Exportadas %d fuentes"), n);
    poner_estado(m, n < 0);
}

static void accion_abrir(void)
{
    if (art_sel < 0 || art_sel >= na || !arts[art_sel].enlace[0]) { poner_estado(_("Este artículo no tiene enlace"), false); return; }
    if (!abrir_en_navegador(arts[art_sel].enlace)) poner_estado(_("No se pudo abrir el navegador (¿está instalado Cipó?)"), true);
}

static void accion_auto(int k)
{
    static const int minutos[5] = { 0, 15, 30, 60, 180 };
    if (k < 0 || k > 4) return;
    auto_min = minutos[k];
    ajustes_guardar();
    t_auto = tempo_ms();
    armar_menus();
}

/* Devuelve false para salir. */
static bool tratar_menu(int m)
{
    switch (m) {
    case BARRA_MENU_ITEM(0, 0): accion_anadir(); break;
    case BARRA_MENU_ITEM(0, 1): accion_importar(); break;
    case BARRA_MENU_ITEM(0, 2): accion_exportar(); break;
    case BARRA_MENU_ITEM(0, 4): return false;
    case BARRA_MENU_ITEM(1, 0): accion_actualizar(false); break;
    case BARRA_MENU_ITEM(1, 1): accion_actualizar(true); break;
    case BARRA_MENU_ITEM(1, 3): accion_renombrar(); break;
    case BARRA_MENU_ITEM(1, 4): accion_quitar(); break;
    case BARRA_MENU_ITEM(1, 6): marcar_todo(); break;
    case BARRA_MENU_ITEM(2, 0): accion_abrir(); break;
    case BARRA_MENU_ITEM(2, 1): marcar_art(art_sel, art_sel >= 0 && art_sel < na ? !arts[art_sel].leido : true); break;
    case BARRA_MENU_ITEM(2, 2): siguiente_no_leido(); break;
    default:
        if (m >= BARRA_MENU_ITEM(3, 0) && m <= BARRA_MENU_ITEM(3, 4)) accion_auto(m - BARRA_MENU_ITEM(3, 0));
        break;
    }
    return true;
}

static bool dentro_de(const lista_t *l, int x, int y) { return x >= l->x && x < l->x + l->l && y >= l->y && y < l->y + l->a; }

/* Devuelve false para salir. */
static bool tratar_evento(const evento_t *e)
{
    if (e->tipo == EV_FECHAR) return false;
    if (e->tipo == EV_REDIMENSIONAR) {
        if (jan_redimensionar(J, e)) { colocar(); refrescar_texto(); dibujar_todo(); }
        return true;
    }
    int m = barra_menu_tratar(J, &menu, e);
    if (m >= 0) { bool sigue = tratar_menu(m); dibujar_todo(); return sigue; }
    if (boton98_tratar(J, &b_anadir, e)) { accion_anadir(); dibujar_todo(); return true; }
    if (boton98_tratar(J, &b_act, e)) { accion_actualizar(false); dibujar_todo(); return true; }
    if (boton98_tratar(J, &b_todas, e)) { accion_actualizar(true); dibujar_todo(); return true; }
    if (boton98_tratar(J, &b_leido, e)) { marcar_todo(); dibujar_todo(); return true; }
    if (boton98_tratar(J, &b_nav, e)) { accion_abrir(); dibujar_todo(); return true; }
    if (e->tipo == EV_CLIQUE && (e->botoes & 1)) {
        if (dentro_de(&l_fu, e->x, e->y)) {
            foco = 0; a_res.foco = false;
            int r = lista_tratar(J, &l_fu, e);
            if (r != LISTA_NADA && l_fu.sel != f_sel) sel_fuente(l_fu.sel);
            dibujar_todo();
            return true;
        }
        if (dentro_de(&l_ar, e->x, e->y)) {
            foco = 1; a_res.foco = false;
            int r = lista_tratar(J, &l_ar, e);
            if (r != LISTA_NADA && l_ar.sel >= 0) sel_articulo(l_ar.sel);
            if (r == LISTA_ATIVOU) accion_abrir();
            dibujar_todo();
            return true;
        }
        if (e->y >= cab_y + 36 && e->y < cab_y + ALTO_CAB && e->x >= l_ar.x && e->x < l_ar.x + l_ar.l && art_sel >= 0) { accion_abrir(); dibujar_todo(); return true; }
        if (e->x >= a_res.x && e->x < a_res.x + a_res.l && e->y >= a_res.y && e->y < a_res.y + a_res.a) { foco = 2; area_tratar(J, &a_res, e); dibujar_todo(); return true; }
        return true;
    }
    if (e->tipo == EV_RODA) {
        if (dentro_de(&l_fu, e->x, e->y)) lista_tratar(J, &l_fu, e);
        else if (dentro_de(&l_ar, e->x, e->y)) lista_tratar(J, &l_ar, e);
        else area_tratar(J, &a_res, e);
        return true;
    }
    if (e->tipo == EV_MOVER || e->tipo == EV_SOLTOU) { area_tratar(J, &a_res, e); return true; }
    if (e->tipo != EV_TECLA) return true;
    unsigned t = e->tecla;
    bool ctrl = (e->modificadores & 2) != 0;
    if (ctrl || t < 32) {
        switch (t) {
        case 14: accion_anadir(); break;                       /* Ctrl+N */
        case 15: accion_importar(); break;                     /* Ctrl+O */
        case 19: accion_exportar(); break;                     /* Ctrl+S */
        case 17: return false;                                 /* Ctrl+Q */
        case 12: marcar_todo(); break;                         /* Ctrl+L */
        case 9: foco = (foco + 1) % 3; a_res.foco = foco == 2; break;   /* Tab */
        case '\n': case '\r': if (foco != 2) accion_abrir(); break;
        default: return true;
        }
        dibujar_todo();
        return true;
    }
    switch (t) {
    case 0x10E: accion_actualizar(false); break;               /* F5 */
    case 0x10F: accion_actualizar(true); break;                /* F6 */
    case 0x10B: accion_renombrar(); break;                     /* F2 */
    case TECLA_DELETE: if (foco == 0) accion_quitar(); break;
    case ' ': if (foco != 2) siguiente_no_leido(); break;
    case 'm': case 'M': marcar_art(art_sel, art_sel >= 0 && art_sel < na ? !arts[art_sel].leido : true); break;
    default:
        if (foco == 0) {
            int antes = l_fu.sel;
            lista_tratar(J, &l_fu, e);
            if (l_fu.sel != antes) sel_fuente(l_fu.sel);
        } else if (foco == 1) {
            int antes = l_ar.sel;
            lista_tratar(J, &l_ar, e);
            if (l_ar.sel != antes) sel_articulo(l_ar.sel);
        } else area_tratar(J, &a_res, e);
        break;
    }
    dibujar_todo();
    return true;
}

static void repintar_tema(void)
{
    if (J) { colocar(); dibujar_todo(); }
}

static int ventana(void)
{
    ajustes_leer();
    fuentes_cargar();
    memset(&trab, 0, sizeof trab);
    hilo = thread_create(hilo_descarga, NULL, 0);
    J = jan_abrir(_("Benteveo"), VENT_L, VENT_A);
    if (!J) { imprimir_em(ERROS, "benteveo: no se pudo abrir la ventana\n"); return 1; }
    jan_estilo(J, JAN_REDIMENSIONAVEL, 700, 460);
    tema_ao_mudar(repintar_tema);
    memset(&l_fu, 0, sizeof l_fu);
    memset(&l_ar, 0, sizeof l_ar);
    l_fu.desenhar = desenhar_fuentes;
    l_ar.desenhar = desenhar_articulos;
    l_fu.qtd = nf;
    l_fu.sel = -1;
    l_ar.sel = -1;
    area_iniciar(&a_res, 0, 0, 100, 100);
    a_res.somente_leitura = true;
    armar_menus();
    colocar();
    if (nf) sel_fuente(0); else { sel_fuente(-1); }
    estado_msg[0] = 0;
    t_auto = tempo_ms();
    dibujar_todo();
    registrar("benteveo: ventana %dx%d lista, %d fuentes\n", J->larg, J->alt, nf);
    for (;;) {
        evento_t e;
        int r = esperar_evento(J->id, &e, 150);
        if (r == 1) {
            if (!tratar_evento(&e)) break;
        }
        /* ratos libres: el hilo de descarga, la cola, el guardado diferido y la actualización automática */
        bool cambio = false;
        if (trabajando && trab.estado == 3) { terminar_trabajo(); cambio = true; }
        if (!trabajando && cola_n > 0) { siguiente_en_cola(); cambio = true; }
        if (sucio && tempo_ms() - t_sucio > 2500) { guardar_sucio(); fuentes_guardar(); }
        if (auto_min > 0 && !trabajando && cola_n == 0 && tempo_ms() - t_auto >= (unsigned)auto_min * 60000u) {
            t_auto = tempo_ms();
            encolar_todas();
            cola_hechas = 0;
        }
        if (trabajando || cola_n > 0) cambio = true;
        if (!trabajando && cola_n == 0 && estado_msg[0] && tempo_ms() - t_estado > 20000) { estado_msg[0] = 0; cambio = true; }
        if (cambio && r != 1) { l_fu.qtd = nf; dibujar_todo(); }
    }
    guardar_sucio();
    hilo_sale = true;
    jan_fechar(J);
    J = NULL;
    return 0;
}

int principal(int argc, char **argv)
{
    if (argc >= 2) {
        const char *a = argv[1];
        if (!compara_texto(a, "--prueba")) return prueba();
        if (!compara_texto(a, "--ayuda") || !compara_texto(a, "--ajuda") || !compara_texto(a, "-h")) {
            imprimir("benteveo - lector de noticias RSS y Atom (D615)\n"
                     "  benteveo                         la ventana\n"
                     "  benteveo --fuentes               lista las fuentes\n"
                     "  benteveo --anadir URL [NOMBRE]   añade una fuente (feed o página con feed)\n"
                     "  benteveo --quitar ID | --renombrar ID NOMBRE\n"
                     "  benteveo --actualizar [ID]       descarga una fuente o todas\n"
                     "  benteveo --articulos ID | --leer ID N | --marcar ID N|todos [no]\n"
                     "  benteveo --importar ARCHIVO | --exportar ARCHIVO     lista OPML\n"
                     "  benteveo --auto MINUTOS          actualización automática (0 = nunca)\n");
            return 0;
        }
        int r = cli_principal(argc, argv);
        if (r >= 0) return r;
        imprimir_em(ERROS, "benteveo: opción no válida: %s (benteveo --ayuda)\n", a);
        return 2;
    }
    return ventana();
}
