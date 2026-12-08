// SPDX-License-Identifier: GPL-3.0-only
/* lince - el estado de tus repositorios de GitHub de un vistazo (D575). Idea tomada de RepoBar (MIT, macOS); código propio.
 *
 * OPCIONAL Y FUERA DEL NÚCLEO: programa de /apps, deshabilitado de serie. Habilitarlo y deshabilitarlo se hace en
 * Configuración > Escritorio > Lince (o con «lince --habilitar» / «lince --deshabilitar»); mientras esté deshabilitado
 * no arranca, no abre conexiones, no pone icono en la bandeja ni widget. No añade llamadas al sistema: usa la de la
 * bandeja de aplicaciones (SIS_BANDEJA_APP, op = 1) y la ventana de widget de siempre.
 *
 * Piezas (todas son este mismo programa, según el argumento):
 *   lince --servicio      el servicio: icono de la bandeja (semáforo del CI y contador de issues + PR), refresco en un hilo
 *                         y, si se pide, el widget de escritorio. Lo lanza Configuración, la bandeja o, con la sesión, widgets --arrancar
 *   lince --ventana       la ventana: repositorios fijados y, por cada uno, issues, PR, ejecuciones de CI, versiones, commits,
 *                         mapa de actividad y la copia local (git de SaguiOS)
 *   lince --widget        el widget de escritorio (lo lanza el servicio)
 *   lince --refrescar     un refresco en primer plano (sin bandeja) y termina: para guiones y pruebas
 *   lince --estado        escribe el estado guardado en la caché (sin red)
 *   lince --repos [añadir|quitar OWNER/REPO]   --token (lee el token de la entrada estándar)   --sin-token
 *   lince --carpeta RUTA  --ajuste CLAVE=VALOR  --habilitar  --deshabilitar  --arrancar-sesion si|no  --parar
 *
 * La API REST de GitHub va por HTTPS con la libtls (verificación de certificados normal; --cacert / «cacert» en los ajustes
 * solo para servidores propios). El token (solo lectura) vive en el llavero cifrado (D485), nunca en claro en disco. Respeta la
 * cuota (X-RateLimit-*): sin cuota espera al reinicio. La caché es una base SQLite: el servicio escribe «trabajo.db» y publica una
 * copia atómica «cache.db» que leen la ventana y el widget (el VFS de SQLite no bloquea a los lectores, así que nunca leen la que se escribe). */
#include "gui.h"
#include "widget.h"
#include "chaveiro.h"
#include "tls.h"
#include "json_mini.h"
#include "sqlite3.h"

#define DIR_CONF      "/home/.config/lince"
#define ARQ_AJUSTES   DIR_CONF "/ajustes"
#define ARQ_TRABAJO   DIR_CONF "/trabajo.db"
#define ARQ_CACHE     DIR_CONF "/cache.db"
#define ARQ_CACHE_NEW DIR_CONF "/cache.db.nuevo"
#define DIR_TMP       "/tmp/lince"
#define ARQ_PID_SERV  DIR_TMP "/servicio.pid"
#define ARQ_PID_VENT  DIR_TMP "/ventana.pid"
#define ARQ_REFRESCAR DIR_TMP "/refrescar"
#define SERV_LLAVERO  "lince:github"
#define REPOS_MAX     16
#define NOMBRE_MAX    64
#define CTA_EN_N      26                 /* semanas del mapa de actividad */
#define GIT_BIN       "/apps/bin/git"

static const char AYUDA[] =
    "lince - estado de tus repositorios de GitHub (D575; opcional: deshabilitado de serie)\n"
    "  lince --habilitar | --deshabilitar     habilita o deshabilita la aplicación\n"
    "  lince --arrancar-sesion si|no          abrirla al iniciar la sesión\n"
    "  lince --servicio | --ventana | --widget | --parar\n"
    "  lince --refrescar                      un refresco ahora (en primer plano)\n"
    "  lince --estado                         lo que hay en la caché\n"
    "  lince --repos [añadir|quitar OWNER/REPO]\n"
    "  lince --token                          lee el token (solo lectura) de la entrada estándar y lo guarda en el llavero\n"
    "  lince --sin-token                      lo borra del llavero\n"
    "  lince --carpeta RUTA                   carpeta de las copias locales\n"
    "  lince --ajuste CLAVE=VALOR             servidor, cacert, intervalo (segundos), widget (0|1), inseguro (0|1)\n";

/* ------------------------------------------------------------- ajustes */

typedef struct {
    bool habilitado, arrancar, widget, inseguro;
    int  intervalo;                       /* segundos entre refrescos */
    char servidor[128], cacert[96], carpeta[96];
    char repos[REPOS_MAX][NOMBRE_MAX];
    int  nrepos;
} aj_t;

static int leer_texto(const char *arq, char *t, int max)
{
    int fd = abrir(arq, ABRIR_LER);
    if (fd < 0) return -1;
    int n = ler(fd, t, (unsigned)(max - 1));
    fechar(fd);
    if (n < 0) return -1;
    t[n] = 0;
    return n;
}

static const char *linea_valor(const char *t, const char *clave, char *d, int max)
{
    size_t k = tam_texto(clave);
    for (const char *p = t; *p;) {
        if (!compara_texto_n(p, clave, k) && p[k] == '=') {
            const char *v = p + k + 1;
            int n = 0;
            while (v[n] && v[n] != '\n' && v[n] != '\r' && n < max - 1) { d[n] = v[n]; n++; }
            d[n] = 0;
            return d;
        }
        const char *e = acha_char(p, '\n');
        if (!e) break;
        p = e + 1;
    }
    d[0] = 0;
    return NULL;
}

static void conf_asegurar(void) { criar_pasta("/home/.config"); criar_pasta(DIR_CONF); }

static bool repo_valido(const char *r)
{
    int barras = 0, n = 0;
    for (const char *p = r; *p; p++, n++) {
        if (*p == '/') { if (++barras > 1 || n == 0 || !p[1]) return false; }
        else if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '-' || *p == '_' || *p == '.')) return false;
    }
    return barras == 1 && n < NOMBRE_MAX;
}

static void ajustes_leer(aj_t *a)
{
    char t[1600], v[900];
    memset(a, 0, sizeof *a);
    a->intervalo = 300;
    copia_texto(a->servidor, "https://api.github.com", sizeof a->servidor);
    copia_texto(a->carpeta, "/home/proyectos", sizeof a->carpeta);
    a->widget = true;
    if (leer_texto(ARQ_AJUSTES, t, sizeof t) < 0) return;
    a->habilitado = linea_valor(t, "habilitado", v, sizeof v) && v[0] == '1';
    a->arrancar = linea_valor(t, "arrancar", v, sizeof v) && v[0] == '1';
    if (linea_valor(t, "widget", v, sizeof v)) a->widget = v[0] != '0';
    if (linea_valor(t, "inseguro", v, sizeof v)) a->inseguro = v[0] == '1';
    if (linea_valor(t, "intervalo", v, sizeof v)) { int i = texto_para_int(v); if (i >= 5 && i <= 86400) a->intervalo = i; }
    if (linea_valor(t, "servidor", v, sizeof v) && v[0]) copia_texto(a->servidor, v, sizeof a->servidor);
    if (linea_valor(t, "cacert", v, sizeof v)) copia_texto(a->cacert, v, sizeof a->cacert);
    if (linea_valor(t, "carpeta", v, sizeof v) && v[0]) copia_texto(a->carpeta, v, sizeof a->carpeta);
    if (linea_valor(t, "repos", v, sizeof v)) {
        for (char *p = v; *p && a->nrepos < REPOS_MAX;) {
            char *e = acha_char(p, ',');
            if (e) *e = 0;
            if (repo_valido(p)) copia_texto(a->repos[a->nrepos++], p, NOMBRE_MAX);
            if (!e) break;
            p = e + 1;
        }
    }
}

/* Las dos primeras líneas son siempre «habilitado=» y «arrancar=»: widgets --arrancar las mira sin enlazar nada de Lince. */
static void ajustes_guardar(const aj_t *a)
{
    conf_asegurar();
    char t[1600], r[900];
    r[0] = 0;
    for (int i = 0; i < a->nrepos; i++) { if (i) junta_texto(r, ",", sizeof r); junta_texto(r, a->repos[i], sizeof r); }
    int n = formatar_texto(t, sizeof t, "habilitado=%d\narrancar=%d\nwidget=%d\ninseguro=%d\nintervalo=%d\nservidor=%s\ncacert=%s\ncarpeta=%s\nrepos=%s\n",
                           a->habilitado ? 1 : 0, a->arrancar ? 1 : 0, a->widget ? 1 : 0, a->inseguro ? 1 : 0, a->intervalo, a->servidor, a->cacert, a->carpeta, r);
    int fd = abrir(ARQ_AJUSTES, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd >= 0) { escrever_tudo(fd, t, (unsigned)n); fechar(fd); }
}

/* ------------------------------------------------------------- procesos */

static int pid_en(const char *arq)
{
    char t[24];
    if (leer_texto(arq, t, sizeof t) < 0) return 0;
    return texto_para_int(t);
}

/* ¿Vive el proceso «lince» con ese pid? */
static bool lince_vivo(int pid)
{
    static info_processo_t v[128];
    if (pid <= 0) return false;
    int n = info_sistema(INFO_PROCESSOS, v, 128);
    for (int i = 0; i < n; i++)
        if (v[i].pid == pid && v[i].estado != 4 && !compara_texto(v[i].nome, "lince")) return true;
    return false;
}

static bool pid_escribir(const char *arq)
{
    char t[24];
    criar_pasta(DIR_TMP);
    int n = formatar_texto(t, sizeof t, "%d\n", meu_pid());
    int fd = abrir(arq, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd < 0) return false;
    escrever_tudo(fd, t, (unsigned)n);
    fechar(fd);
    mudar_permisos(arq, 0666);
    return true;
}

static int servicio_pid(void) { int p = pid_en(ARQ_PID_SERV); return lince_vivo(p) ? p : 0; }

static void pedir_marca(const char *arq)
{
    criar_pasta(DIR_TMP);
    int fd = abrir(arq, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (fd >= 0) { escrever_tudo(fd, "1\n", 2); fechar(fd); mudar_permisos(arq, 0666); }
}

static void recortar(char *d, const char *s, int max)
{
    int n = 0;
    while (s[n] && n < max - 1) { d[n] = s[n]; n++; }
    d[n] = 0;
}

/* ------------------------------------------------------------- cliente de la API de GitHub */

typedef struct {
    int      codigo;
    char    *cuerpo;
    unsigned n;
    int      restante, limite;        /* X-RateLimit-* (-1 = la respuesta no los traía) */
    unsigned reinicia;                /* época UTC en que se renueva la cuota */
    int      retry;                   /* Retry-After en segundos (0 = no) */
} gh_resp_t;

static url_t        gh_base;
static char         gh_prefijo[128];
static tls_config_t gh_tls;
static bool         gh_tls_ok;
static char         gh_token[256];
static int          gh_restante = -1, gh_limite = -1;
static unsigned     gh_reinicia;
static unsigned     gh_pedidos;

static void gh_libera(gh_resp_t *r) { libera(r->cuerpo); r->cuerpo = NULL; r->n = 0; }

static bool gh_preparar(const aj_t *a, char *err, int max)
{
    gh_tls_ok = false;
    if (!url_separar(a->servidor, &gh_base)) { formatar_texto(err, (size_t)max, "dirección no válida: %s", a->servidor); return false; }
    copia_texto(gh_prefijo, gh_base.caminho, sizeof gh_prefijo);
    int n = (int)tam_texto(gh_prefijo);
    while (n > 0 && gh_prefijo[n - 1] == '/') gh_prefijo[--n] = 0;
    if (gh_base.https) {
        if (!tls_config_padrao(&gh_tls, a->cacert[0] ? a->cacert : NULL, err, (unsigned)max)) return false;
        gh_tls.inseguro = a->inseguro;
    } else memset(&gh_tls, 0, sizeof gh_tls);
    gh_tls_ok = true;
    return true;
}

static void gh_token_leer(void)
{
    gh_token[0] = 0;
    chaveiro_t c;
    if (chaveiro_abrir(&c) == CHAV_ABERTO) {
        const char *t = chaveiro_ler(&c, SERV_LLAVERO);
        if (t) copia_texto(gh_token, t, sizeof gh_token);
    }
    chaveiro_fechar(&c);
}

/* Un GET. Devuelve 0 (con r->codigo) o un error de red (<0). */
static int gh_get(const char *ruta, gh_resp_t *r)
{
    memset(r, 0, sizeof *r);
    r->restante = r->limite = -1;
    url_t u = gh_base;
    char rr[600];
    formatar_texto(rr, sizeof rr, "%s%s", gh_prefijo, ruta);
    copia_texto(u.caminho, rr, sizeof u.caminho);
    char campos[420];
    campos[0] = 0;
    if (gh_token[0]) formatar_texto(campos, sizeof campos, "Authorization: Bearer %s\r\n", gh_token);
    junta_texto(campos, "X-GitHub-Api-Version: 2022-11-28\r\n", sizeof campos);
    char pedido[1536];
    int np = http_montar_pedido(&u, "GET", campos, pedido, sizeof pedido);
    cripto_apagar(campos, sizeof campos);
    if (np <= 0 || np >= (int)sizeof pedido) return ERRO_INVALIDO;
    conexao_t c;
    memset(&c, 0, sizeof c);
    gh_pedidos++;
    c.fd = conectar_tcp(u.host, u.porta, 8000);
    if (c.fd < 0) { cripto_apagar(pedido, sizeof pedido); return c.fd; }
    opcao_socket(c.fd, OPC_TEMPO_LIMITE, 20000);
    if (u.https) {
        tls_config_t k = gh_tls;
        k.host = u.host;
        c.tls = tls_novo(&k, c.fd);
        if (!c.tls) { cripto_apagar(pedido, sizeof pedido); fechar(c.fd); return ERRO_SEM_MEMORIA; }
        int e = tls_conectar(c.tls);
        if (e < 0) {
            registrar("lince: TLS con %s: %s\n", u.host, tls_erro(c.tls));
            cripto_apagar(pedido, sizeof pedido);
            conexao_fechar(&c);
            return e == TLS_ERRO_CERT ? ERRO_ACESSO : ERRO_SEM_REDE;
        }
    }
    int e = conexao_escrever(&c, pedido, (unsigned)np);
    cripto_apagar(pedido, sizeof pedido);
    if (e < 0) { conexao_fechar(&c); return ERRO_CONEXAO_CAIU; }
    http_resposta_t *hr = aloca(sizeof *hr);
    if (!hr) { conexao_fechar(&c); return ERRO_SEM_MEMORIA; }
    memset(hr, 0, sizeof *hr);
    e = http_ler_cabecalho_de(hr, conexao_ler, &c);
    if (e < 0) { libera(hr); conexao_fechar(&c); return ERRO_CONEXAO_CAIU; }
    r->codigo = hr->codigo;
    char v[40];
    if (http_campo(hr->cabecalho, "X-RateLimit-Remaining", v, sizeof v)) r->restante = texto_para_int(v);
    if (http_campo(hr->cabecalho, "X-RateLimit-Limit", v, sizeof v)) r->limite = texto_para_int(v);
    if (http_campo(hr->cabecalho, "X-RateLimit-Reset", v, sizeof v)) r->reinicia = (unsigned)texto_para_int(v);
    if (http_campo(hr->cabecalho, "Retry-After", v, sizeof v)) r->retry = texto_para_int(v);
    unsigned cap = 0;
    char *tmp = aloca(16384);
    if (!tmp) { libera(hr); conexao_fechar(&c); return ERRO_SEM_MEMORIA; }
    int res = 0;
    for (;;) {
        int k = http_ler_corpo(hr, tmp, 16384);
        if (k < 0) { res = ERRO_CONEXAO_CAIU; break; }
        if (k == 0) break;
        if (r->n + (unsigned)k + 1 > cap) {
            unsigned nc = cap ? cap * 2 : 16384;
            while (nc < r->n + (unsigned)k + 1) nc *= 2;
            if (nc > 8u * 1024 * 1024) { res = ERRO_LIMITE; break; }
            char *x = realoca(r->cuerpo, nc);
            if (!x) { res = ERRO_SEM_MEMORIA; break; }
            r->cuerpo = x;
            cap = nc;
        }
        memcpy(r->cuerpo + r->n, tmp, (unsigned)k);
        r->n += (unsigned)k;
    }
    libera(tmp);
    libera(hr);
    conexao_fechar(&c);
    if (r->cuerpo) r->cuerpo[r->n] = 0;
    if (res < 0) { gh_libera(r); return res; }
    if (r->restante >= 0) { gh_restante = r->restante; gh_limite = r->limite; gh_reinicia = r->reinicia; }
    return 0;
}

/* ------------------------------------------------------------- la caché (SQLite) */

static sqlite3 *bd;

static int sql(const char *s) { return sqlite3_exec(bd, s, NULL, NULL, NULL); }

static void esquema_crear(void)
{
    sql("CREATE TABLE IF NOT EXISTS repo(nombre TEXT PRIMARY KEY, url TEXT, rama TEXT, ci INT, issues INT, prs INT, estrellas INT, pushed TEXT, hora INT, error TEXT);"
        "CREATE TABLE IF NOT EXISTS elem(repo TEXT, tipo TEXT, ord INT, num INT, titulo TEXT, extra TEXT, estado TEXT, url TEXT);"
        "CREATE TABLE IF NOT EXISTS act(repo TEXT, sem INT, n INT);"
        "CREATE TABLE IF NOT EXISTS local(repo TEXT PRIMARY KEY, ruta TEXT, rama TEXT, cambios INT);"
        "CREATE TABLE IF NOT EXISTS meta(clave TEXT PRIMARY KEY, valor TEXT);");
}

static void meta_poner(const char *clave, const char *valor)
{
    sqlite3_stmt *s;
    if (sqlite3_prepare_v2(bd, "INSERT OR REPLACE INTO meta(clave,valor) VALUES(?,?)", -1, &s, NULL) != SQLITE_OK) return;
    sqlite3_bind_text(s, 1, clave, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 2, valor, -1, SQLITE_TRANSIENT);
    sqlite3_step(s);
    sqlite3_finalize(s);
}

static void meta_poner_int(const char *clave, int v)
{
    char t[16];
    formatar_texto(t, sizeof t, "%d", v);
    meta_poner(clave, t);
}

static int meta_int(const char *clave, int def)
{
    int r = def;
    sqlite3_stmt *s;
    if (sqlite3_prepare_v2(bd, "SELECT valor FROM meta WHERE clave=?", -1, &s, NULL) != SQLITE_OK) return def;
    sqlite3_bind_text(s, 1, clave, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(s) == SQLITE_ROW) r = texto_para_int((const char *)sqlite3_column_text(s, 0));
    sqlite3_finalize(s);
    return r;
}

static void meta_texto(const char *clave, char *d, int max)
{
    d[0] = 0;
    sqlite3_stmt *s;
    if (sqlite3_prepare_v2(bd, "SELECT valor FROM meta WHERE clave=?", -1, &s, NULL) != SQLITE_OK) return;
    sqlite3_bind_text(s, 1, clave, -1, SQLITE_TRANSIENT);
    if (sqlite3_step(s) == SQLITE_ROW) { const char *t = (const char *)sqlite3_column_text(s, 0); if (t) recortar(d, t, max); }
    sqlite3_finalize(s);
}

static bool copiar_archivo(const char *origen, const char *destino)
{
    int a = abrir(origen, ABRIR_LER);
    if (a < 0) return false;
    int b = abrir(destino, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
    if (b < 0) { fechar(a); return false; }
    char *buf = aloca(16384);
    bool ok = buf != NULL;
    while (ok) {
        int k = ler(a, buf, 16384);
        if (k < 0) ok = false;
        if (k <= 0) break;
        if (escrever_tudo(b, buf, (unsigned)k) < 0) ok = false;
    }
    libera(buf);
    fechar(a);
    fechar(b);
    return ok;
}

/* Publica la base de trabajo como la caché que leen la ventana y el widget: copia y renombre (atómico para los lectores). */
static void cache_publicar(void)
{
    sqlite3_exec(bd, "PRAGMA journal_mode=DELETE", NULL, NULL, NULL);
    if (!copiar_archivo(ARQ_TRABAJO, ARQ_CACHE_NEW)) { registrar("lince: no pude copiar la caché\n"); return; }
    if (renomear(ARQ_CACHE_NEW, ARQ_CACHE) < 0) { apagar(ARQ_CACHE); if (renomear(ARQ_CACHE_NEW, ARQ_CACHE) < 0) registrar("lince: no pude publicar la caché\n"); }
}

static void elem_poner(sqlite3_stmt *s, const char *repo, const char *tipo, int ord, int num, const char *titulo, const char *extra, const char *estado, const char *url)
{
    sqlite3_reset(s);
    sqlite3_bind_text(s, 1, repo, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 2, tipo, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(s, 3, ord);
    sqlite3_bind_int(s, 4, num);
    sqlite3_bind_text(s, 5, titulo, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 6, extra, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 7, estado, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 8, url, -1, SQLITE_TRANSIENT);
    sqlite3_step(s);
}

/* ------------------------------------------------------------- refresco de un repositorio */

enum { R_OK = 0, R_ERROR = -1, R_CUOTA = -2, R_RED = -3 };
static char err_repo[96];

static void fecha_corta(const char *iso, char *d, int max)   /* 2026-11-28T10:20:30Z -> 2026-11-28 10:20 */
{
    char t[24];
    recortar(t, iso, 17);
    if (t[10] == 'T') t[10] = ' ';
    recortar(d, t, max);
}

/* Un GET con JSON; codifica el resultado en R_*. j se libera con jm_liberar si devuelve R_OK. */
static int gh_json(const char *ruta, jm_t *j, gh_resp_t *r, bool permitir_202)
{
    for (int intento = 0; intento < 2; intento++) {
        if (gh_restante >= 0 && gh_restante < 3) { copia_texto(err_repo, "cuota de la API agotada", sizeof err_repo); return R_CUOTA; }
        int e = gh_get(ruta, r);
        if (e < 0) { formatar_texto(err_repo, sizeof err_repo, e == ERRO_ACESSO ? "certificado no válido" : "sin conexión"); return R_RED; }
        if (r->codigo == 429 || (r->codigo == 403 && (r->restante == 0 || r->retry > 0))) {
            gh_libera(r);
            if (intento == 0 && r->retry > 0 && r->retry <= 5) { dormir((unsigned)r->retry * 1000); continue; }
            copia_texto(err_repo, "cuota de la API agotada", sizeof err_repo);
            if (gh_restante < 0 || r->restante == 0) gh_restante = 0;
            return R_CUOTA;
        }
        break;
    }
    if (r->codigo == 202 && permitir_202) { gh_libera(r); return R_ERROR; }
    if (r->codigo == 401) { gh_libera(r); copia_texto(err_repo, "token no válido", sizeof err_repo); return R_ERROR; }
    if (r->codigo == 404) { gh_libera(r); copia_texto(err_repo, "no existe (¿hace falta el token?)", sizeof err_repo); return R_ERROR; }
    if (r->codigo < 200 || r->codigo >= 300 || !r->cuerpo) { formatar_texto(err_repo, sizeof err_repo, "la API contestó %d", r->codigo); gh_libera(r); return R_ERROR; }
    if (!jm_leer(j, r->cuerpo)) { jm_liberar(j); gh_libera(r); copia_texto(err_repo, "respuesta no válida", sizeof err_repo); return R_ERROR; }
    return R_OK;
}

static int estado_ci(const char *status, const char *concl)
{
    if (!compara_texto(status, "completed")) {
        if (!compara_texto(concl, "success")) return 1;
        if (!compara_texto(concl, "failure") || !compara_texto(concl, "timed_out") || !compara_texto(concl, "startup_failure") || !compara_texto(concl, "action_required")) return 3;
        return 0;
    }
    if (status[0]) return 2;
    return 0;
}

static int refrescar_repo(const char *nombre)
{
    char ruta[200], rama[48] = "main", url[160] = "", pushed[24] = "";
    int ci = 0, issues = 0, prs = 0, estrellas = 0, abiertos_total = 0;
    gh_resp_t r;
    jm_t j;
    int rc;
    err_repo[0] = 0;
    sql("BEGIN");
    sqlite3_stmt *ins;
    sqlite3_prepare_v2(bd, "INSERT INTO elem(repo,tipo,ord,num,titulo,extra,estado,url) VALUES(?,?,?,?,?,?,?,?)", -1, &ins, NULL);
    sqlite3_stmt *del;
    sqlite3_prepare_v2(bd, "DELETE FROM elem WHERE repo=?", -1, &del, NULL);
    sqlite3_bind_text(del, 1, nombre, -1, SQLITE_TRANSIENT);
    sqlite3_step(del);
    sqlite3_finalize(del);
    /* 1. el repositorio */
    formatar_texto(ruta, sizeof ruta, "/repos/%s", nombre);
    if ((rc = gh_json(ruta, &j, &r, false)) != R_OK) goto fallo;
    recortar(rama, jm_cad(&j, j.raiz, "default_branch", "main"), sizeof rama);
    recortar(url, jm_cad(&j, j.raiz, "html_url", ""), sizeof url);
    recortar(pushed, jm_cad(&j, j.raiz, "pushed_at", ""), sizeof pushed);
    estrellas = jm_int(&j, j.raiz, "stargazers_count", 0);
    abiertos_total = jm_int(&j, j.raiz, "open_issues_count", 0);
    jm_liberar(&j); gh_libera(&r);
    /* 2. PR abiertos */
    formatar_texto(ruta, sizeof ruta, "/repos/%s/pulls?state=open&per_page=30", nombre);
    if ((rc = gh_json(ruta, &j, &r, false)) != R_OK) goto fallo;
    {
        int o = 0;
        for (int n = jm_hijo(&j, j.raiz); n >= 0; n = jm_sig(&j, n), prs++) {
            if (o >= 20) continue;
            char ex[64], f[24];
            int us = jm_buscar(&j, n, "user"), hd = jm_buscar(&j, n, "head");
            fecha_corta(jm_cad(&j, n, "created_at", ""), f, sizeof f);
            formatar_texto(ex, sizeof ex, "%s  %s", us >= 0 ? jm_cad(&j, us, "login", "?") : "?", f);
            elem_poner(ins, nombre, "p", o++, jm_int(&j, n, "number", 0), jm_cad(&j, n, "title", ""), ex,
                       jm_valor(&j, jm_buscar(&j, n, "draft")) ? "borrador" : "abierto", jm_cad(&j, n, "html_url", ""));
            (void)hd;
        }
    }
    jm_liberar(&j); gh_libera(&r);
    issues = abiertos_total - prs;
    if (issues < 0) issues = 0;
    /* 3. issues abiertos (la lista de issues de GitHub incluye los PR: se saltan) */
    formatar_texto(ruta, sizeof ruta, "/repos/%s/issues?state=open&per_page=30", nombre);
    if ((rc = gh_json(ruta, &j, &r, false)) != R_OK) goto fallo;
    {
        int o = 0;
        for (int n = jm_hijo(&j, j.raiz); n >= 0; n = jm_sig(&j, n)) {
            if (jm_buscar(&j, n, "pull_request") >= 0 || o >= 20) continue;
            char ex[64], f[24];
            int us = jm_buscar(&j, n, "user");
            fecha_corta(jm_cad(&j, n, "created_at", ""), f, sizeof f);
            formatar_texto(ex, sizeof ex, "%s  %s", us >= 0 ? jm_cad(&j, us, "login", "?") : "?", f);
            elem_poner(ins, nombre, "i", o++, jm_int(&j, n, "number", 0), jm_cad(&j, n, "title", ""), ex, "abierto", jm_cad(&j, n, "html_url", ""));
        }
        if (o > issues) issues = o;
    }
    jm_liberar(&j); gh_libera(&r);
    /* 4. ejecuciones de CI (Actions) de la rama por defecto */
    formatar_texto(ruta, sizeof ruta, "/repos/%s/actions/runs?per_page=8&branch=%s", nombre, rama);
    rc = gh_json(ruta, &j, &r, false);
    if (rc == R_OK) {
        int arr = jm_buscar(&j, j.raiz, "workflow_runs"), o = 0;
        for (int n = arr >= 0 ? jm_hijo(&j, arr) : -1; n >= 0; n = jm_sig(&j, n)) {
            char ex[64], f[24];
            const char *st = jm_cad(&j, n, "status", ""), *co = jm_cad(&j, n, "conclusion", "");
            fecha_corta(jm_cad(&j, n, "created_at", ""), f, sizeof f);
            formatar_texto(ex, sizeof ex, "%s  %s", jm_cad(&j, n, "head_branch", ""), f);
            if (o == 0) ci = estado_ci(st, co);
            elem_poner(ins, nombre, "c", o++, jm_int(&j, n, "run_number", 0), jm_cad(&j, n, "name", ""), ex, !compara_texto(st, "completed") && co[0] ? co : st, jm_cad(&j, n, "html_url", ""));
        }
        jm_liberar(&j); gh_libera(&r);
    } else if (rc == R_CUOTA || rc == R_RED) goto fallo;
    else err_repo[0] = 0;   /* sin Actions o sin permiso: el repositorio sigue valiendo, con el CI gris */
    /* 5. versiones */
    formatar_texto(ruta, sizeof ruta, "/repos/%s/releases?per_page=8", nombre);
    rc = gh_json(ruta, &j, &r, false);
    if (rc == R_OK) {
        int o = 0;
        for (int n = jm_hijo(&j, j.raiz); n >= 0; n = jm_sig(&j, n)) {
            char ex[64], f[24];
            const char *tag = jm_cad(&j, n, "tag_name", ""), *nom = jm_cad(&j, n, "name", "");
            fecha_corta(jm_cad(&j, n, "published_at", ""), f, sizeof f);
            formatar_texto(ex, sizeof ex, "%s  %s", tag, f);
            elem_poner(ins, nombre, "v", o++, 0, nom[0] ? nom : tag, ex, jm_valor(&j, jm_buscar(&j, n, "prerelease")) ? "pre-versión" : "versión", jm_cad(&j, n, "html_url", ""));
        }
        jm_liberar(&j); gh_libera(&r);
    } else if (rc == R_CUOTA || rc == R_RED) goto fallo;
    else err_repo[0] = 0;
    /* 6. commits recientes */
    formatar_texto(ruta, sizeof ruta, "/repos/%s/commits?per_page=10", nombre);
    rc = gh_json(ruta, &j, &r, false);
    if (rc == R_OK) {
        int o = 0;
        for (int n = jm_hijo(&j, j.raiz); n >= 0; n = jm_sig(&j, n)) {
            char ex[64], f[24], tit[96], sha[8];
            int cm = jm_buscar(&j, n, "commit");
            int au = cm >= 0 ? jm_buscar(&j, cm, "author") : -1;
            const char *msg = cm >= 0 ? jm_cad(&j, cm, "message", "") : "";
            int k = 0;
            while (msg[k] && msg[k] != '\n' && k < (int)sizeof tit - 1) { tit[k] = msg[k]; k++; }
            tit[k] = 0;
            fecha_corta(au >= 0 ? jm_cad(&j, au, "date", "") : "", f, sizeof f);
            formatar_texto(ex, sizeof ex, "%s  %s", au >= 0 ? jm_cad(&j, au, "name", "?") : "?", f);
            recortar(sha, jm_cad(&j, n, "sha", ""), sizeof sha);
            elem_poner(ins, nombre, "m", o++, 0, tit, ex, sha, jm_cad(&j, n, "html_url", ""));
        }
        jm_liberar(&j); gh_libera(&r);
    } else if (rc == R_CUOTA || rc == R_RED) goto fallo;
    else err_repo[0] = 0;
    /* 7. mapa de actividad: commits por semana de las últimas 26 (GitHub contesta 202 mientras lo calcula: se queda lo anterior) */
    formatar_texto(ruta, sizeof ruta, "/repos/%s/stats/commit_activity", nombre);
    rc = gh_json(ruta, &j, &r, true);
    if (rc == R_OK && jm_tipo(&j, j.raiz) == JM_ARR) {
        int tot[64], nt = 0;
        for (int n = jm_hijo(&j, j.raiz); n >= 0 && nt < 64; n = jm_sig(&j, n)) tot[nt++] = jm_int(&j, n, "total", 0);
        sqlite3_stmt *d2, *i2;
        sqlite3_prepare_v2(bd, "DELETE FROM act WHERE repo=?", -1, &d2, NULL);
        sqlite3_bind_text(d2, 1, nombre, -1, SQLITE_TRANSIENT);
        sqlite3_step(d2);
        sqlite3_finalize(d2);
        sqlite3_prepare_v2(bd, "INSERT INTO act(repo,sem,n) VALUES(?,?,?)", -1, &i2, NULL);
        int ini = nt > CTA_EN_N ? nt - CTA_EN_N : 0;
        for (int k = ini; k < nt; k++) {
            sqlite3_reset(i2);
            sqlite3_bind_text(i2, 1, nombre, -1, SQLITE_TRANSIENT);
            sqlite3_bind_int(i2, 2, k - ini);
            sqlite3_bind_int(i2, 3, tot[k]);
            sqlite3_step(i2);
        }
        sqlite3_finalize(i2);
    }
    if (rc == R_OK) { jm_liberar(&j); gh_libera(&r); }
    else if (rc == R_CUOTA || rc == R_RED) goto fallo;
    else err_repo[0] = 0;
    /* el repositorio entero, con la hora */
    {
        sqlite3_stmt *s;
        sqlite3_prepare_v2(bd, "INSERT OR REPLACE INTO repo(nombre,url,rama,ci,issues,prs,estrellas,pushed,hora,error) VALUES(?,?,?,?,?,?,?,?,?,'')", -1, &s, NULL);
        sqlite3_bind_text(s, 1, nombre, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(s, 2, url, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(s, 3, rama, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(s, 4, ci);
        sqlite3_bind_int(s, 5, issues);
        sqlite3_bind_int(s, 6, prs);
        sqlite3_bind_int(s, 7, estrellas);
        sqlite3_bind_text(s, 8, pushed, -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(s, 9, (int)hora_utc(NULL));
        sqlite3_step(s);
        sqlite3_finalize(s);
    }
    sqlite3_finalize(ins);
    sql("COMMIT");
    return R_OK;
fallo:
    sqlite3_finalize(ins);
    sql("ROLLBACK");
    /* el error queda junto al repositorio (los datos de antes se conservan) */
    {
        sqlite3_stmt *s;
        sqlite3_prepare_v2(bd, "INSERT OR IGNORE INTO repo(nombre,url,rama,ci,issues,prs,estrellas,pushed,hora,error) VALUES(?,'','',0,0,0,0,'',0,'')", -1, &s, NULL);
        sqlite3_bind_text(s, 1, nombre, -1, SQLITE_TRANSIENT);
        sqlite3_step(s);
        sqlite3_finalize(s);
        sqlite3_prepare_v2(bd, "UPDATE repo SET error=? WHERE nombre=?", -1, &s, NULL);
        sqlite3_bind_text(s, 1, err_repo, -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(s, 2, nombre, -1, SQLITE_TRANSIENT);
        sqlite3_step(s);
        sqlite3_finalize(s);
    }
    return rc;
}

/* ------------------------------------------------------------- copias locales (git de SaguiOS) */

static bool existe_arq(const char *c) { int fd = abrir(c, ABRIR_LER); if (fd >= 0) { fechar(fd); return true; } return false; }

static const char *nombre_corto(const char *repo) { const char *s = acha_char(repo, '/'); return s ? s + 1 : repo; }

/* Estado de la copia local de un repositorio: rama y cuántos archivos con cambios (-1 = no se sabe). */
static void local_estado(const aj_t *a, const char *repo)
{
    char ruta[200], p[260], rama[48] = "", t[1500];
    int cambios = -1;
    formatar_texto(ruta, sizeof ruta, "%s/%s", a->carpeta, nombre_corto(repo));
    formatar_texto(p, sizeof p, "%s/.git/HEAD", ruta);
    sqlite3_stmt *s;
    if (leer_texto(p, t, sizeof t) < 0) {   /* sin copia */
        sqlite3_prepare_v2(bd, "DELETE FROM local WHERE repo=?", -1, &s, NULL);
        sqlite3_bind_text(s, 1, repo, -1, SQLITE_TRANSIENT);
        sqlite3_step(s);
        sqlite3_finalize(s);
        return;
    }
    if (comeca_com(t, "ref: refs/heads/")) { recortar(rama, t + 16, sizeof rama); char *e = acha_char(rama, '\n'); if (e) *e = 0; }
    if (existe_arq(GIT_BIN)) {
        criar_pasta(DIR_TMP);
        char cmd[600];
        formatar_texto(cmd, sizeof cmd, "%s -C '%s' status > " DIR_TMP "/git.out 2>&1", GIT_BIN, ruta);
        char *av[] = { "sagsh", "-c", cmd, NULL };
        int pid = executar("/bin/sagsh", av);
        if (pid > 0) {
            int st = 0;
            esperar_pid(pid, &st, 0);
            if (leer_texto(DIR_TMP "/git.out", t, sizeof t) > 0 && t[0] == '#') {
                cambios = 0;
                char *l = acha_char(t, '\n');
                if (t[0] == '#' && t[1] == '#' && !comeca_com(t + 3, "sin commits") && t[3] != '(') { recortar(rama, t + 3, sizeof rama); char *e = acha_char(rama, '\n'); if (e) *e = 0; }
                while (l) { l++; if (*l && *l != '\n') cambios++; l = acha_char(l, '\n'); }
            }
        }
    }
    sqlite3_prepare_v2(bd, "INSERT OR REPLACE INTO local(repo,ruta,rama,cambios) VALUES(?,?,?,?)", -1, &s, NULL);
    sqlite3_bind_text(s, 1, repo, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 2, ruta, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 3, rama, -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(s, 4, cambios);
    sqlite3_step(s);
    sqlite3_finalize(s);
}

/* ------------------------------------------------------------- un refresco completo */

static bool bandeja_activa;   /* el servicio pone el icono; --refrescar no */
static int  ultimo_total = -2, ultimo_sem = -2;

static void bandeja_poner(int total, int sem)
{
    if (!bandeja_activa || (total == ultimo_total && sem == ultimo_sem)) return;
    ultimo_total = total; ultimo_sem = sem;
    bandeja_lince((unsigned)total, (unsigned)sem);
    registrar("lince: bandeja %d abiertos, semaforo %d\n", total, sem);
}

static void totales(int *total, int *sem)
{
    *total = 0; *sem = 0;
    int hay_verde = 0;
    sqlite3_stmt *s;
    if (sqlite3_prepare_v2(bd, "SELECT issues+prs, ci FROM repo", -1, &s, NULL) != SQLITE_OK) return;
    while (sqlite3_step(s) == SQLITE_ROW) {
        *total += sqlite3_column_int(s, 0);
        int ci = sqlite3_column_int(s, 1);
        if (ci == 3) *sem = 3;
        else if (ci == 2 && *sem != 3) *sem = 2;
        else if (ci == 1) hay_verde = 1;
    }
    sqlite3_finalize(s);
    if (*sem == 0 && hay_verde) *sem = 1;
}

static bool bd_abrir_trabajo(void)
{
    conf_asegurar();
    if (sqlite3_open(ARQ_TRABAJO, &bd) != SQLITE_OK) { registrar("lince: no pude abrir la caché\n"); bd = NULL; return false; }
    esquema_crear();
    return true;
}

/* Refresca todos los repositorios fijados. Devuelve cuándo conviene volver a intentarlo (segundos). */
static int refresco(const aj_t *a, bool charlar)
{
    char err[160] = "", estado[96] = "ok";
    int espera = a->intervalo;
    gh_restante = -1;
    gh_pedidos = 0;
    if (!bd && !bd_abrir_trabajo()) return 60;
    if (!a->nrepos) { copia_texto(estado, "sin repositorios fijados", sizeof estado); goto fin; }
    if (!gh_preparar(a, err, sizeof err)) { recortar(estado, err, sizeof estado); goto fin; }
    gh_token_leer();
    if (!gh_token[0]) copia_texto(estado, "sin token (límite bajo de la API)", sizeof estado);
    bool cuota = false, red = false;
    for (int i = 0; i < a->nrepos && !cuota; i++) {
        int rc = refrescar_repo(a->repos[i]);
        if (charlar) imprimir("lince: %s -> %s%s%s\n", a->repos[i], rc == R_OK ? "ok" : "error", rc == R_OK ? "" : ": ", rc == R_OK ? "" : err_repo);
        registrar("lince: refresco %s rc=%d %s\n", a->repos[i], rc, err_repo);
        if (rc == R_CUOTA) cuota = true;
        if (rc == R_RED) { red = true; break; }
        local_estado(a, a->repos[i]);
    }
    /* los repositorios que ya no están fijados salen de la caché */
    {
        sql("BEGIN");
        sqlite3_stmt *s;
        sqlite3_prepare_v2(bd, "SELECT nombre FROM repo", -1, &s, NULL);
        char viejos[REPOS_MAX * 2][NOMBRE_MAX];
        int nv = 0;
        while (sqlite3_step(s) == SQLITE_ROW && nv < REPOS_MAX * 2) {
            const char *n = (const char *)sqlite3_column_text(s, 0);
            bool esta = false;
            for (int i = 0; i < a->nrepos; i++) if (!compara_texto(a->repos[i], n)) esta = true;
            if (!esta) recortar(viejos[nv++], n, NOMBRE_MAX);
        }
        sqlite3_finalize(s);
        static const char *const tablas[] = { "repo", "elem", "act", "local" };
        for (int v = 0; v < nv; v++)
            for (int t = 0; t < 4; t++) {
                char q[80];
                formatar_texto(q, sizeof q, "DELETE FROM %s WHERE %s=?", tablas[t], t == 0 ? "nombre" : "repo");
                sqlite3_prepare_v2(bd, q, -1, &s, NULL);
                sqlite3_bind_text(s, 1, viejos[v], -1, SQLITE_TRANSIENT);
                sqlite3_step(s);
                sqlite3_finalize(s);
            }
        sql("COMMIT");
    }
    if (cuota) {
        unsigned ahora = hora_utc(NULL);
        formatar_texto(estado, sizeof estado, "cuota de la API agotada");
        if (gh_reinicia > ahora) { espera = (int)(gh_reinicia - ahora) + 5; if (espera > 3700) espera = 3700; }
        else espera = 600;
    } else if (red) { copia_texto(estado, "sin conexión", sizeof estado); espera = a->intervalo < 60 ? a->intervalo : 60; }
    else if (!gh_token[0]) copia_texto(estado, "sin token (límite bajo de la API)", sizeof estado);
    else copia_texto(estado, "ok", sizeof estado);
fin:
    meta_poner("estado", estado);
    if (gh_restante >= 0) { meta_poner_int("cuota_restante", gh_restante); meta_poner_int("cuota_limite", gh_limite); meta_poner_int("cuota_reinicia", (int)gh_reinicia); }
    meta_poner_int("pedidos", (int)gh_pedidos);
    meta_poner_int("hora", (int)hora_utc(NULL));
    meta_poner_int("version", meta_int("version", 0) + 1);
    int total, sem;
    totales(&total, &sem);
    bandeja_poner(total, sem);
    cache_publicar();
    registrar("lince: refresco hecho (%s), %d abiertos, semaforo %d, %u peticiones\n", estado, total, sem, gh_pedidos);
    return espera;
}

/* ------------------------------------------------------------- el servicio */

static volatile bool parar;
static int widget_pid;

static void *hilo_refresco(void *arg)
{
    (void)arg;
    unsigned proximo = tempo_ms();
    while (!parar) {
        bool ya = (int)(tempo_ms() - proximo) >= 0;
        if (existe_arq(ARQ_REFRESCAR)) { apagar(ARQ_REFRESCAR); ya = true; }
        if (ya) {
            aj_t a;
            ajustes_leer(&a);
            if (!a.habilitado) break;
            int e = refresco(&a, false);
            proximo = tempo_ms() + (unsigned)e * 1000u;
        }
        dormir(300);
    }
    return NULL;
}

static void widget_lanzar(void)
{
    char *av[] = { "lince", "--widget", NULL };
    widget_pid = executar("/apps/bin/lince", av);
    registrar("lince: widget pid %d\n", widget_pid);
}

static void widget_parar(void)
{
    if (widget_pid > 0) { matar(widget_pid); dormir(60); }
    widget_pid = 0;
}

static int servicio(void)
{
    aj_t a;
    ajustes_leer(&a);
    if (!a.habilitado) { imprimir("lince: deshabilitado (Configuración > Escritorio > Lince, o «lince --habilitar»)\n"); registrar("lince: deshabilitado: no arranco\n"); return 0; }
    if (servicio_pid()) { imprimir("lince: ya está en marcha\n"); return 0; }
    conf_asegurar();
    pid_escribir(ARQ_PID_SERV);
    bandeja_activa = true;
    registrar("lince: servicio en marcha\n");
    if (!bd_abrir_trabajo()) { apagar(ARQ_PID_SERV); return 1; }
    /* lo guardado de otras veces sale ya en la bandeja, antes de que llegue la red */
    {
        int total, sem;
        totales(&total, &sem);
        bandeja_poner(total, sem);
    }
    thread_create(hilo_refresco, NULL, 0);
    for (;;) {
        dormir(1000);
        aj_t n;
        ajustes_leer(&n);
        if (!n.habilitado) break;
        if (n.widget && (widget_pid <= 0 || !lince_vivo(widget_pid))) {
            if (widget_pid <= 0 || widget_pid != 0) widget_lanzar();
        }
        if (!n.widget && widget_pid > 0) widget_parar();
    }
    parar = true;
    bandeja_lince((unsigned)-1, 0);
    widget_parar();
    apagar(ARQ_PID_SERV);
    registrar("lince: servicio parado\n");
    return 0;
}

/* ------------------------------------------------------------- modelo de lectura (ventana y widget) */

typedef struct {
    char nombre[NOMBRE_MAX], url[128], rama[48], error[96], local_ruta[100], local_rama[48];
    int  ci, issues, prs, estrellas, local_cambios;
    bool hay_local;
    int  act[CTA_EN_N];
} mrepo_t;

typedef struct { int num; char titulo[100], extra[64], estado[24], url[128]; } melem_t;

static sqlite3 *rd;
static mrepo_t mrepos[REPOS_MAX];
static int     nmrepos;
static char    m_estado[96];
static int     m_version, m_cuota = -1, m_limite = -1, m_hora;

static void rd_cerrar(void) { if (rd) { sqlite3_close(rd); rd = NULL; } }

static bool rd_abrir(void)
{
    rd_cerrar();
    if (sqlite3_open_v2(ARQ_CACHE, &rd, SQLITE_OPEN_READONLY, NULL) != SQLITE_OK) { rd_cerrar(); return false; }
    return true;
}

static int rd_meta_int(const char *k, int def)
{
    sqlite3 *sv = bd;
    bd = rd;
    int r = meta_int(k, def);
    bd = sv;
    return r;
}

/* La versión publicada de la caché (0 = no hay). */
static int cache_version(void)
{
    if (!rd_abrir()) return 0;
    int v = rd_meta_int("version", 0);
    rd_cerrar();
    return v;
}

static void modelo_cargar(const aj_t *a)
{
    nmrepos = 0;
    m_estado[0] = 0; m_cuota = m_limite = -1; m_hora = 0;
    if (!rd_abrir()) { for (int i = 0; i < a->nrepos; i++) { memset(&mrepos[nmrepos], 0, sizeof mrepos[0]); recortar(mrepos[nmrepos].nombre, a->repos[i], NOMBRE_MAX); nmrepos++; } return; }
    sqlite3 *sv = bd;
    bd = rd;
    meta_texto("estado", m_estado, sizeof m_estado);
    m_version = meta_int("version", 0); m_cuota = meta_int("cuota_restante", -1); m_limite = meta_int("cuota_limite", -1); m_hora = meta_int("hora", 0);
    bd = sv;
    for (int i = 0; i < a->nrepos && nmrepos < REPOS_MAX; i++) {
        mrepo_t *m = &mrepos[nmrepos++];
        memset(m, 0, sizeof *m);
        recortar(m->nombre, a->repos[i], NOMBRE_MAX);
        m->local_cambios = -1;
        sqlite3_stmt *s;
        if (sqlite3_prepare_v2(rd, "SELECT url,rama,ci,issues,prs,estrellas,error FROM repo WHERE nombre=?", -1, &s, NULL) == SQLITE_OK) {
            sqlite3_bind_text(s, 1, m->nombre, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(s) == SQLITE_ROW) {
                const char *t;
                if ((t = (const char *)sqlite3_column_text(s, 0))) recortar(m->url, t, sizeof m->url);
                if ((t = (const char *)sqlite3_column_text(s, 1))) recortar(m->rama, t, sizeof m->rama);
                m->ci = sqlite3_column_int(s, 2); m->issues = sqlite3_column_int(s, 3); m->prs = sqlite3_column_int(s, 4); m->estrellas = sqlite3_column_int(s, 5);
                if ((t = (const char *)sqlite3_column_text(s, 6))) recortar(m->error, t, sizeof m->error);
            }
            sqlite3_finalize(s);
        }
        if (sqlite3_prepare_v2(rd, "SELECT ruta,rama,cambios FROM local WHERE repo=?", -1, &s, NULL) == SQLITE_OK) {
            sqlite3_bind_text(s, 1, m->nombre, -1, SQLITE_TRANSIENT);
            if (sqlite3_step(s) == SQLITE_ROW) {
                const char *t;
                m->hay_local = true;
                if ((t = (const char *)sqlite3_column_text(s, 0))) recortar(m->local_ruta, t, sizeof m->local_ruta);
                if ((t = (const char *)sqlite3_column_text(s, 1))) recortar(m->local_rama, t, sizeof m->local_rama);
                m->local_cambios = sqlite3_column_int(s, 2);
            }
            sqlite3_finalize(s);
        }
        if (sqlite3_prepare_v2(rd, "SELECT sem,n FROM act WHERE repo=?", -1, &s, NULL) == SQLITE_OK) {
            sqlite3_bind_text(s, 1, m->nombre, -1, SQLITE_TRANSIENT);
            while (sqlite3_step(s) == SQLITE_ROW) { int k = sqlite3_column_int(s, 0); if (k >= 0 && k < CTA_EN_N) m->act[k] = sqlite3_column_int(s, 1); }
            sqlite3_finalize(s);
        }
    }
}

static int elementos(const char *repo, const char *tipo, melem_t *v, int max)
{
    int n = 0;
    if (!rd) return 0;
    sqlite3_stmt *s;
    if (sqlite3_prepare_v2(rd, "SELECT num,titulo,extra,estado,url FROM elem WHERE repo=? AND tipo=? ORDER BY ord", -1, &s, NULL) != SQLITE_OK) return 0;
    sqlite3_bind_text(s, 1, repo, -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(s, 2, tipo, -1, SQLITE_TRANSIENT);
    while (sqlite3_step(s) == SQLITE_ROW && n < max) {
        melem_t *e = &v[n++];
        const char *t;
        e->num = sqlite3_column_int(s, 0);
        e->titulo[0] = e->extra[0] = e->estado[0] = e->url[0] = 0;
        if ((t = (const char *)sqlite3_column_text(s, 1))) recortar(e->titulo, t, sizeof e->titulo);
        if ((t = (const char *)sqlite3_column_text(s, 2))) recortar(e->extra, t, sizeof e->extra);
        if ((t = (const char *)sqlite3_column_text(s, 3))) recortar(e->estado, t, sizeof e->estado);
        if ((t = (const char *)sqlite3_column_text(s, 4))) recortar(e->url, t, sizeof e->url);
    }
    sqlite3_finalize(s);
    return n;
}

static const char *ci_texto(int ci) { return ci == 1 ? _("CI bien") : ci == 2 ? _("CI en curso") : ci == 3 ? _("CI falla") : _("sin CI"); }
static uint32_t ci_color(int ci) { return ci == 1 ? 0x3CB371 : ci == 2 ? 0xE8B030 : ci == 3 ? 0xE0453A : 0x8A8A8A; }

/* ------------------------------------------------------------- abrir cosas */

static void abrir_cipo(const char *url)
{
    if (!url || !url[0]) return;
    char *av[] = { "cipo", (char *)url, NULL };
    int pid = executar("/apps/bin/cipo", av);
    registrar("lince: abrir en Cipo %s (pid %d)\n", url, pid);
}

static void abrir_archivos(const char *ruta)
{
    char *av[] = { "arquivos", (char *)ruta, NULL };
    int pid = executar("/bin/arquivos", av);
    registrar("lince: abrir en Archivos %s (pid %d)\n", ruta, pid);
}

/* ------------------------------------------------------------- el widget de escritorio */

#define WIDGET_L 270
#define WIDGET_FILA 22

static aj_t w_aj;
static int  w_hash;

static int widget_hash(void)
{
    int h = m_version * 31 + nmrepos;
    for (int i = 0; i < nmrepos; i++) h = h * 17 + mrepos[i].ci * 5 + mrepos[i].issues * 3 + mrepos[i].prs;
    return h;
}

static int widget_alto(void)
{
    int n = w_aj.nrepos > 6 ? 6 : w_aj.nrepos;
    return 40 + (n ? n : 1) * WIDGET_FILA + 8;
}

static void widget_dibujar(jan_t *j)
{
    int a = widget_alto();
    g_retangulo(j, 0, 0, WIDGET_L, a, WCOR_CLAVE);
    widget_painel(j, 0, 0, WIDGET_L, a, 10);
    g_texto(j, 12, 8, "Lince", WCOR_ACENTO);
    char t[64];
    int tot = 0, sem = 0;
    for (int i = 0; i < nmrepos; i++) { tot += mrepos[i].issues + mrepos[i].prs; if (mrepos[i].ci == 3) sem = 3; else if (mrepos[i].ci == 2 && sem != 3) sem = 2; else if (mrepos[i].ci == 1 && !sem) sem = 1; }
    formatar_texto(t, sizeof t, "%d %s", tot, _("abiertos"));
    g_texto(j, WIDGET_L - 12 - g_largura_texto(t), 8, t, WCOR_FRACO);
    g_retangulo(j, 12, 28, WIDGET_L - 24, 1, WCOR_BORDA);
    if (!nmrepos) g_texto(j, 12, 40, _("Sin repositorios: abre Lince"), WCOR_FRACO);
    for (int i = 0; i < nmrepos && i < 6; i++) {
        int y = 36 + i * WIDGET_FILA;
        uint32_t c = ci_color(mrepos[i].ci);
        g_retangulo(j, 12, y + 4, 10, 10, c);
        char nom[34];
        recortar(nom, mrepos[i].nombre, 22);
        g_texto(j, 30, y, nom, WCOR_TEXTO);
        if (mrepos[i].error[0] && !mrepos[i].url[0]) formatar_texto(t, sizeof t, "!");
        else formatar_texto(t, sizeof t, "%d/%d", mrepos[i].issues, mrepos[i].prs);
        g_texto(j, WIDGET_L - 12 - g_largura_texto(t), y, t, WCOR_FRACO);
    }
}

static bool widget_tique(jan_t *j)
{
    int v = cache_version();
    if (!v && !rd) { /* sin caché todavía */ }
    ajustes_leer(&w_aj);
    modelo_cargar(&w_aj);
    rd_cerrar();
    int h = widget_hash();
    bool cambio = h != w_hash;
    w_hash = h;
    if (cambio) widget_dibujar(j);
    return cambio;
}

static bool widget_evento(jan_t *j, const evento_t *e)
{
    (void)j;
    if (e->tipo == EV_CLIQUE) {
        if (!lince_vivo(pid_en(ARQ_PID_VENT))) { char *av[] = { "lince", "--ventana", NULL }; executar("/apps/bin/lince", av); }
    }
    return false;
}

static int widget_main(void)
{
    ajustes_leer(&w_aj);
    if (!w_aj.habilitado) return 0;
    jan_t *j = widget_abrir("lince", WIDGET_L, widget_alto(), -WIDGET_L - 16, 60, true, 100);
    if (!j) { registrar("lince: no pude abrir el widget\n"); return 1; }
    widget_ativar("lince", true);
    w_hash = -1;
    widget_tique(j);
    widget_dibujar(j);
    registrar("lince: widget listo\n");
    widget_ejecutar(j, "lince", 3000, widget_tique, widget_evento);
    if (!widget_ativo("lince")) {   /* «Quitar» del menú del widget: queda apagado */
        aj_t a;
        ajustes_leer(&a);
        a.widget = false;
        ajustes_guardar(&a);
    }
    return 0;
}

/* ------------------------------------------------------------- la ventana */

#define VL 780
#define VA 520
#define LAT 230
#define MARGEN 12

static jan_t *jn;
static aj_t aj;
static lista_t l_repos, l_elem;
static char it_repos[REPOS_MAX][64];
static char it_elem[40][64];
static melem_t elems[40];
static int n_elems;
static pestanas_t tabs = { LAT + 20, 80, VL - LAT - 32, 6, 0, { N_("Issues"), N_("PR"), N_("CI"), N_("Versiones"), N_("Commits"), N_("Actividad") } };
static botao_t b_act = { LAT + 20, VA - 40, 110, 28, N_("Actualizar"), false };
static botao_t b_cipo = { LAT + 140, VA - 40, 90, 28, N_("En Cipó"), false };
static botao_t b_copia = { LAT + 240, VA - 40, 110, 28, N_("Copia local"), false };
static botao_t b_ajustes = { LAT + 360, VA - 40, 90, 28, N_("Ajustes"), false };
static botao_t b_cerrar = { VL - 92, VA - 40, 80, 28, N_("Cerrar"), false };
/* ajustes */
static botao_t b_token = { LAT + 30, 120, 180, 28, N_("Cambiar token..."), false };
static botao_t b_sintoken = { LAT + 220, 120, 150, 28, N_("Quitar token"), false };
static botao_t b_anadir = { LAT + 30, 164, 200, 28, N_("Añadir repositorio..."), false };
static botao_t b_quitar = { LAT + 240, 164, 220, 28, N_("Quitar el seleccionado"), false };
static botao_t b_carpeta = { LAT + 30, 208, 260, 28, N_("Carpeta de las copias..."), false };
static botao_t b_interv = { LAT + 30, 252, 220, 28, "", false };
static casilla_t c_widget, c_arrancar, c_habil;
static bool en_ajustes;
static char msg_estado[120];
static char tiene_token_txt[40];
static bool cerrar_pedido;

static const char *const TIPOS[5] = { "i", "p", "c", "v", "m" };

static void ci_icono(jan_t *j, int x, int y, int item)
{
    if (item < 0 || item >= nmrepos) return;
    uint32_t c = ci_color(mrepos[item].ci);
    g_retangulo(j, x + 3, y + 3, 10, 10, c);
}

static void cargar_todo(void)
{
    ajustes_leer(&aj);
    modelo_cargar(&aj);
    for (int i = 0; i < nmrepos; i++) {
        char nom[40];
        recortar(nom, mrepos[i].nombre, 30);
        if (mrepos[i].error[0] && !mrepos[i].url[0]) formatar_texto(it_repos[i], sizeof it_repos[i], "%s !", nom);
        else formatar_texto(it_repos[i], sizeof it_repos[i], "%s  %d/%d", nom, mrepos[i].issues, mrepos[i].prs);
    }
    l_repos.qtd = nmrepos;
    if (l_repos.sel >= nmrepos) l_repos.sel = nmrepos ? nmrepos - 1 : 0;
    n_elems = 0;
    if (nmrepos && tabs.sel < 5) {
        n_elems = elementos(mrepos[l_repos.sel].nombre, TIPOS[tabs.sel], elems, 40);
        for (int i = 0; i < n_elems; i++) {
            const melem_t *e = &elems[i];
            char tt[64], hh[64];
            if (tabs.sel == 3 || tabs.sel == 4) recortar(tt, e->titulo, 60);
            else recortar(tt, e->titulo, 40);
            if (tabs.sel == 3 || tabs.sel == 4) copia_texto(it_elem[i], tt, sizeof it_elem[i]);
            else if (tabs.sel == 2) { formatar_texto(hh, sizeof hh, "[%s] #%d %s", e->estado, e->num, tt); recortar(it_elem[i], hh, sizeof it_elem[i]); }
            else { formatar_texto(hh, sizeof hh, "#%d %s", e->num, tt); recortar(it_elem[i], hh, sizeof it_elem[i]); }
        }
    }
    l_elem.qtd = n_elems;
    if (l_elem.sel >= n_elems) l_elem.sel = n_elems ? n_elems - 1 : 0;
    rd_cerrar();
}

static void hace_texto(int ts, char *d, int max)
{
    unsigned ahora = hora_utc(NULL);
    if (!ts) { copia_texto(d, _("nunca"), (size_t)max); return; }
    int s = (int)(ahora - (unsigned)ts);
    if (s < 90) formatar_texto(d, (size_t)max, "%s", _("hace un momento"));
    else if (s < 5400) formatar_texto(d, (size_t)max, _("hace %d min"), s / 60);
    else formatar_texto(d, (size_t)max, _("hace %d h"), s / 3600);
}

static void ventana_dibujar(void)
{
    g_retangulo(jn, 0, 0, VL, VA, COR_FUNDO);
    g_texto(jn, MARGEN, 10, _("Repositorios"), COR_TEXTO);
    lista_desenhar(jn, &l_repos);
    /* estado general */
    char t[160], h[40];
    hace_texto(m_hora, h, sizeof h);
    if (m_cuota >= 0) formatar_texto(t, sizeof t, _("Actualizado %s. Cuota de la API: %d de %d."), h, m_cuota, m_limite);
    else formatar_texto(t, sizeof t, _("Actualizado %s."), h);
    g_texto(jn, MARGEN, VA - 78, t, COR_TEXTO_FRACO);
    if (m_estado[0] && compara_texto(m_estado, "ok")) g_texto(jn, MARGEN, VA - 58, m_estado, 0xE0453A);
    if (msg_estado[0]) g_texto(jn, MARGEN, VA - 38, msg_estado, COR_TEXTO);
    int x0 = LAT + 20;
    if (en_ajustes) {
        g_texto(jn, x0, 14, _("Ajustes de Lince"), COR_TEXTO);
        g_retangulo(jn, x0, 36, VL - x0 - MARGEN, 1, COR_BORDA);
        casilla_desenhar(jn, &c_habil);
        g_texto(jn, c_habil.x + 24, c_habil.y, _("Lince habilitado (si se quita, se cierra y no vuelve a arrancar)"), COR_TEXTO);
        casilla_desenhar(jn, &c_widget);
        g_texto(jn, c_widget.x + 24, c_widget.y, _("Widget en el escritorio"), COR_TEXTO);
        casilla_desenhar(jn, &c_arrancar);
        g_texto(jn, c_arrancar.x + 24, c_arrancar.y, _("Abrir al iniciar la sesión"), COR_TEXTO);
        botao_desenhar(jn, &b_token);
        botao_desenhar(jn, &b_sintoken);
        g_texto(jn, b_sintoken.x + b_sintoken.l + 12, b_token.y + 6, tiene_token_txt, COR_TEXTO_FRACO);
        botao_desenhar(jn, &b_anadir);
        botao_desenhar(jn, &b_quitar);
        botao_desenhar(jn, &b_carpeta);
        g_texto(jn, b_carpeta.x + b_carpeta.l + 12, b_carpeta.y + 6, aj.carpeta, COR_TEXTO_FRACO);
        formatar_texto(t, sizeof t, _("Cada %d min"), aj.intervalo / 60 > 0 ? aj.intervalo / 60 : 1);
        b_interv.texto = t;
        botao_desenhar(jn, &b_interv);
        g_texto(jn, x0, 296, _("Servidor de la API:"), COR_TEXTO_FRACO);
        g_texto(jn, x0 + 160, 296, aj.servidor, COR_TEXTO);
        g_texto(jn, x0, 330, _("El token es de solo lectura y se guarda cifrado en el llavero (nunca en claro en el disco)."), COR_TEXTO_FRACO);
        g_texto(jn, x0, 350, _("Sin token funciona con el límite bajo de la API para repositorios públicos."), COR_TEXTO_FRACO);
        botao_desenhar(jn, &b_ajustes);
        botao_desenhar(jn, &b_cerrar);
        return;
    }
    if (!nmrepos) {
        g_texto(jn, x0, 40, _("No hay repositorios fijados."), COR_TEXTO);
        g_texto(jn, x0, 64, _("Abre «Ajustes» y añade uno (propietario/nombre)."), COR_TEXTO_FRACO);
    } else {
        const mrepo_t *m = &mrepos[l_repos.sel];
        g_texto(jn, x0, 8, m->nombre, COR_TEXTO);
        g_retangulo(jn, x0, 30, 12, 12, ci_color(m->ci));
        formatar_texto(t, sizeof t, "%s  -  %s %s  -  %d issues, %d PR  -  %d *", ci_texto(m->ci), _("rama"), m->rama[0] ? m->rama : "?", m->issues, m->prs, m->estrellas);
        g_texto(jn, x0 + 20, 28, t, COR_TEXTO_FRACO);
        if (m->error[0]) g_texto(jn, x0, 48, m->error, 0xE0453A);
        else if (m->hay_local) {
            if (m->local_cambios >= 0) formatar_texto(t, sizeof t, _("Copia local: %s, rama %s, %d con cambios"), m->local_ruta, m->local_rama, m->local_cambios);
            else formatar_texto(t, sizeof t, _("Copia local: %s, rama %s"), m->local_ruta, m->local_rama);
            g_texto(jn, x0, 48, t, COR_TEXTO);
        } else g_texto(jn, x0, 48, _("Sin copia local (botón «Copia local» para clonarla)"), COR_TEXTO_FRACO);
        pestanas_desenhar(jn, &tabs);
        if (tabs.sel == 5) {   /* mapa de actividad: commits por semana, últimas 26 */
            int max = 1;
            for (int k = 0; k < CTA_EN_N; k++) if (m->act[k] > max) max = m->act[k];
            int bx = x0 + 10, by = 130, bh = 180, bw = 16;
            g_texto(jn, x0 + 10, 108, _("Commits por semana (últimas 26 semanas)"), COR_TEXTO);
            for (int k = 0; k < CTA_EN_N; k++) {
                int hh = m->act[k] * bh / max;
                if (m->act[k] > 0 && hh < 2) hh = 2;
                g_retangulo(jn, bx + k * (bw + 4), by + bh - hh, bw, hh, 0x3CB371);
            }
            g_retangulo(jn, bx, by + bh, 26 * (bw + 4), 1, COR_BORDA);
            formatar_texto(t, sizeof t, _("Máximo: %d por semana"), max);
            g_texto(jn, bx, by + bh + 8, t, COR_TEXTO_FRACO);
        } else {
            lista_desenhar(jn, &l_elem);
            if (!n_elems) g_texto(jn, l_elem.x + 8, l_elem.y + 6, _("(nada)"), COR_TEXTO_FRACO);
            else {
                const melem_t *e = &elems[l_elem.sel];
                formatar_texto(t, sizeof t, "%s  -  %s", e->estado, e->extra);
                g_texto(jn, l_elem.x, l_elem.y + l_elem.a + 6, t, COR_TEXTO_FRACO);
            }
        }
    }
    botao_desenhar(jn, &b_act);
    botao_desenhar(jn, &b_cipo);
    botao_desenhar(jn, &b_copia);
    botao_desenhar(jn, &b_ajustes);
    botao_desenhar(jn, &b_cerrar);
}

static void redibujar(void) { ventana_dibujar(); jan_mostrar(jn); }

static void tiene_token_actualizar(void)
{
    chaveiro_t c;
    bool hay = false;
    if (chaveiro_abrir(&c) == CHAV_ABERTO) hay = chaveiro_ler(&c, SERV_LLAVERO) != NULL;
    chaveiro_fechar(&c);
    copia_texto(tiene_token_txt, hay ? _("(hay un token guardado)") : _("(sin token)"), sizeof tiene_token_txt);
}

static void guardar_aj(void)
{
    ajustes_guardar(&aj);
    c_habil.marcada = aj.habilitado; c_widget.marcada = aj.widget; c_arrancar.marcada = aj.arrancar;
}

static void pedir_refresco(void)
{
    if (servicio_pid()) { pedir_marca(ARQ_REFRESCAR); copia_texto(msg_estado, _("Actualizando..."), sizeof msg_estado); }
    else copia_texto(msg_estado, _("El servicio no está en marcha: ábrelo desde la bandeja o Configuración."), sizeof msg_estado);
}

static void clonar(const mrepo_t *m)
{
    char url[200], dir[220];
    if (!existe_arq(GIT_BIN)) { copia_texto(msg_estado, _("Este sistema no tiene la orden git."), sizeof msg_estado); return; }
    if (m->url[0]) formatar_texto(url, sizeof url, "%s.git", m->url);
    else formatar_texto(url, sizeof url, "https://github.com/%s.git", m->nombre);
    formatar_texto(dir, sizeof dir, "%s/%s", aj.carpeta, nombre_corto(m->nombre));
    if (!confirmar(_("Copia local"), _("¿Clonar el repositorio en la carpeta de copias?"))) return;
    criar_pasta(aj.carpeta);
    char cmd[520];
    formatar_texto(cmd, sizeof cmd, "%s clone '%s' '%s' > " DIR_TMP "/clone.log 2>&1", GIT_BIN, url, dir);
    char *av[] = { "sagsh", "-c", cmd, NULL };
    int pid = executar("/bin/sagsh", av);
    registrar("lince: clonar %s en %s (pid %d)\n", url, dir, pid);
    copia_texto(msg_estado, _("Clonando... (se ve al refrescar)"), sizeof msg_estado);
    pedir_marca(ARQ_REFRESCAR);
}

static int ventana(void)
{
    ajustes_leer(&aj);
    if (!aj.habilitado) {   /* deshabilitado: no se abre nada; se lleva a la persona a donde se habilita */
        registrar("lince: deshabilitado: abro Configuracion\n");
        char *av[] = { "configuracion", "--ventana", "lince", NULL };
        executar("/bin/configuracion", av);
        return 0;
    }
    if (lince_vivo(pid_en(ARQ_PID_VENT))) { registrar("lince: la ventana ya esta abierta\n"); return 0; }
    pid_escribir(ARQ_PID_VENT);
    jn = jan_abrir("Lince", VL, VA);
    if (!jn) { apagar(ARQ_PID_VENT); return 1; }
    l_repos.x = MARGEN; l_repos.y = 32; l_repos.l = LAT - MARGEN; l_repos.a = VA - 120; l_repos.itens = it_repos; l_repos.icone = ci_icono;
    l_elem.x = LAT + 20; l_elem.y = 108; l_elem.l = VL - LAT - 32; l_elem.a = VA - 230; l_elem.itens = it_elem;
    c_habil.x = LAT + 30; c_habil.y = 52;
    c_widget.x = LAT + 30; c_widget.y = 76;
    c_arrancar.x = LAT + 30; c_arrancar.y = 98;
    c_habil.marcada = aj.habilitado; c_widget.marcada = aj.widget; c_arrancar.marcada = aj.arrancar;
    tiene_token_actualizar();
    cargar_todo();
    redibujar();
    registrar("lince: ventana %dx%d lista\n", VL, VA);
    int ver = m_version;
    evento_t e;
    while (!cerrar_pedido) {
        int r = esperar_evento(jn->id, &e, 1000);
        if (r != 1) {   /* una vez por segundo: ¿publicó el servicio una caché nueva? */
            int v = cache_version();
            if (v != ver) { ver = v; cargar_todo(); msg_estado[0] = 0; redibujar(); registrar("lince: ventana datos nuevos v%d\n", v); }
            continue;
        }
        if (e.tipo == EV_FECHAR) break;
        bool red = false;
        if (botao_tratar(jn, &b_cerrar, &e)) break;
        if (botao_tratar(jn, &b_ajustes, &e)) { en_ajustes = !en_ajustes; b_ajustes.texto = en_ajustes ? N_("Volver") : N_("Ajustes"); red = true; }
        if (en_ajustes) {
            if (casilla_tratar(&c_habil, &e)) {
                aj.habilitado = c_habil.marcada;
                guardar_aj();
                if (!aj.habilitado) break;   /* el servicio lo ve y se cierra, con su icono y su widget */
                red = true;
            }
            if (casilla_tratar(&c_widget, &e)) { aj.widget = c_widget.marcada; guardar_aj(); red = true; }
            if (casilla_tratar(&c_arrancar, &e)) { aj.arrancar = c_arrancar.marcada; guardar_aj(); red = true; }
            if (botao_tratar(jn, &b_token, &e)) {
                char tk[200];
                tk[0] = 0;
                if (pedir_texto_oculto(_("Token de GitHub"), _("Token personal de solo lectura:"), tk, sizeof tk) && tk[0]) {
                    chaveiro_t c;
                    if (chaveiro_abrir(&c) == CHAV_ABERTO && chaveiro_por(&c, SERV_LLAVERO, tk) >= 0) copia_texto(msg_estado, _("Token guardado en el llavero."), sizeof msg_estado);
                    else copia_texto(msg_estado, _("No pude guardarlo: el llavero está cerrado."), sizeof msg_estado);
                    chaveiro_fechar(&c);
                    cripto_apagar(tk, sizeof tk);
                    tiene_token_actualizar();
                    pedir_refresco();
                }
                red = true;
            }
            if (botao_tratar(jn, &b_sintoken, &e)) {
                chaveiro_t c;
                if (chaveiro_abrir(&c) == CHAV_ABERTO) chaveiro_tirar(&c, SERV_LLAVERO);
                chaveiro_fechar(&c);
                tiene_token_actualizar();
                copia_texto(msg_estado, _("Token borrado del llavero."), sizeof msg_estado);
                red = true;
            }
            if (botao_tratar(jn, &b_anadir, &e)) {
                char rp[64];
                rp[0] = 0;
                if (pedir_texto(_("Añadir repositorio"), _("Propietario/nombre (por ejemplo, torvalds/linux):"), rp, sizeof rp) && rp[0]) {
                    if (!repo_valido(rp)) copia_texto(msg_estado, _("Escribe propietario/nombre."), sizeof msg_estado);
                    else if (aj.nrepos >= REPOS_MAX) copia_texto(msg_estado, _("Ya hay demasiados repositorios."), sizeof msg_estado);
                    else { copia_texto(aj.repos[aj.nrepos++], rp, NOMBRE_MAX); guardar_aj(); cargar_todo(); pedir_refresco(); }
                }
                red = true;
            }
            if (botao_tratar(jn, &b_quitar, &e) && aj.nrepos) {
                int k = l_repos.sel;
                if (k >= 0 && k < aj.nrepos) { for (int i = k; i + 1 < aj.nrepos; i++) copia_texto(aj.repos[i], aj.repos[i + 1], NOMBRE_MAX); aj.nrepos--; guardar_aj(); cargar_todo(); pedir_refresco(); }
                red = true;
            }
            if (botao_tratar(jn, &b_carpeta, &e)) {
                char cp[96];
                copia_texto(cp, aj.carpeta, sizeof cp);
                if (pedir_texto(_("Carpeta de las copias"), _("Carpeta donde están (o irán) tus repositorios:"), cp, sizeof cp) && cp[0] == '/') { copia_texto(aj.carpeta, cp, sizeof aj.carpeta); guardar_aj(); pedir_refresco(); }
                red = true;
            }
            if (botao_tratar(jn, &b_interv, &e)) {
                aj.intervalo = aj.intervalo < 120 ? 300 : aj.intervalo < 600 ? 600 : aj.intervalo < 1800 ? 1800 : 60;
                guardar_aj();
                red = true;
            }
        } else {
            if (botao_tratar(jn, &b_act, &e)) { pedir_refresco(); red = true; }
            if (botao_tratar(jn, &b_cipo, &e) && nmrepos) {
                const mrepo_t *m = &mrepos[l_repos.sel];
                const char *u = (tabs.sel < 5 && n_elems) ? elems[l_elem.sel].url : m->url;
                abrir_cipo(u[0] ? u : m->url);
            }
            if (botao_tratar(jn, &b_copia, &e) && nmrepos) {
                const mrepo_t *m = &mrepos[l_repos.sel];
                if (m->hay_local) abrir_archivos(m->local_ruta);
                else clonar(m);
                red = true;
            }
            if (nmrepos && pestanas_tratar(jn, &tabs, &e)) { l_elem.sel = 0; cargar_todo(); red = true; }
            if (tabs.sel < 5 && nmrepos) {
                int q = lista_tratar(jn, &l_elem, &e);
                if (q == LISTA_ATIVOU && n_elems) abrir_cipo(elems[l_elem.sel].url);
                if (q != LISTA_NADA) red = true;
            }
        }
        int q = lista_tratar(jn, &l_repos, &e);
        if (q != LISTA_NADA) { l_elem.sel = 0; l_elem.topo = 0; cargar_todo(); red = true; registrar("lince: repositorio %s\n", nmrepos ? mrepos[l_repos.sel].nombre : ""); }
        if (red) redibujar();
    }
    jan_fechar(jn);
    apagar(ARQ_PID_VENT);
    return 0;
}

/* ------------------------------------------------------------- consola */

static int cmd_estado(void)
{
    aj_t a;
    ajustes_leer(&a);
    imprimir("Lince: %s, arranque con la sesión %s, widget %s, servicio %s\n", a.habilitado ? "habilitado" : "deshabilitado", a.arrancar ? "sí" : "no",
             a.widget ? "sí" : "no", servicio_pid() ? "en marcha" : "parado");
    imprimir("Servidor: %s  carpeta: %s  intervalo: %d s  repos: %d\n", a.servidor, a.carpeta, a.intervalo, a.nrepos);
    modelo_cargar(&a);
    if (!rd && !m_version) imprimir("Sin caché todavía.\n");
    imprimir("Caché: versión %d, estado «%s», cuota %d/%d\n", m_version, m_estado, m_cuota, m_limite);
    int tot = 0, sem = 0;
    for (int i = 0; i < nmrepos; i++) {
        const mrepo_t *m = &mrepos[i];
        tot += m->issues + m->prs;
        if (m->ci == 3) sem = 3; else if (m->ci == 2 && sem != 3) sem = 2; else if (m->ci == 1 && !sem) sem = 1;
        imprimir("repo %s ci=%d issues=%d prs=%d rama=%s estrellas=%d%s%s\n", m->nombre, m->ci, m->issues, m->prs, m->rama, m->estrellas, m->error[0] ? " error=" : "", m->error);
        if (m->hay_local) imprimir("local %s ruta=%s rama=%s cambios=%d\n", m->nombre, m->local_ruta, m->local_rama, m->local_cambios);
        melem_t v[40];
        for (int t = 0; t < 5; t++) {
            int n = elementos(m->nombre, TIPOS[t], v, 40);
            if (n) imprimir("  %s: %d (primero: %s%d %s | %s | %s)\n", TIPOS[t], n, v[0].num ? "#" : "", v[0].num, v[0].titulo, v[0].estado, v[0].extra);
        }
        imprimir("  act:");
        for (int k = 0; k < CTA_EN_N; k++) imprimir(" %d", m->act[k]);
        imprimir("\n");
    }
    imprimir("total=%d semaforo=%d\n", tot, sem);
    rd_cerrar();
    return 0;
}

static int cmd_refrescar(void)
{
    aj_t a;
    ajustes_leer(&a);
    if (!a.habilitado) { imprimir("lince: deshabilitado: no consulto la red\n"); registrar("lince: deshabilitado: --refrescar no hace nada\n"); return 1; }
    int sv = servicio_pid();
    if (sv) {   /* el servicio es quien escribe: se le pide y se espera la caché nueva */
        int v0 = cache_version();
        pedir_marca(ARQ_REFRESCAR);
        for (int i = 0; i < 120; i++) { dormir(500); if (cache_version() != v0) { imprimir("lince: actualizado por el servicio\n"); return 0; } }
        imprimir("lince: el servicio no contestó\n");
        return 1;
    }
    bandeja_activa = false;
    int e = refresco(&a, true);
    imprimir("lince: refresco hecho (próximo en %d s)\n", e);
    return 0;
}

static int cmd_repos(int argc, char **argv)
{
    aj_t a;
    ajustes_leer(&a);
    if (argc >= 4 && !compara_texto(argv[2], "añadir")) {
        if (!repo_valido(argv[3])) { imprimir("lince: «%s» no es propietario/nombre\n", argv[3]); return 1; }
        for (int i = 0; i < a.nrepos; i++) if (!compara_texto(a.repos[i], argv[3])) return 0;
        if (a.nrepos >= REPOS_MAX) { imprimir("lince: demasiados repositorios\n"); return 1; }
        copia_texto(a.repos[a.nrepos++], argv[3], NOMBRE_MAX);
        ajustes_guardar(&a);
    } else if (argc >= 4 && !compara_texto(argv[2], "quitar")) {
        int k = -1;
        for (int i = 0; i < a.nrepos; i++) if (!compara_texto(a.repos[i], argv[3])) k = i;
        if (k < 0) { imprimir("lince: «%s» no está fijado\n", argv[3]); return 1; }
        for (int i = k; i + 1 < a.nrepos; i++) copia_texto(a.repos[i], a.repos[i + 1], NOMBRE_MAX);
        a.nrepos--;
        ajustes_guardar(&a);
    }
    for (int i = 0; i < a.nrepos; i++) imprimir("%s\n", a.repos[i]);
    return 0;
}

static int cmd_token(bool borrar)
{
    char t[260];
    chaveiro_t c;
    if (chaveiro_abrir(&c) != CHAV_ABERTO) { chaveiro_fechar(&c); imprimir("lince: el llavero está cerrado: ábrelo con «dav llavero abrir»\n"); return 1; }
    if (borrar) { chaveiro_tirar(&c, SERV_LLAVERO); chaveiro_fechar(&c); imprimir("Token borrado del llavero.\n"); return 0; }
    int n = ler_linha(0, t, sizeof t);
    if (n <= 0) { chaveiro_fechar(&c); imprimir("lince: no llegó ningún token por la entrada estándar\n"); return 1; }
    int r = chaveiro_por(&c, SERV_LLAVERO, t);
    cripto_apagar(t, sizeof t);
    chaveiro_fechar(&c);
    if (r < 0) { imprimir("lince: no pude guardar el token\n"); return 1; }
    imprimir("Token guardado en el llavero (cifrado).\n");
    return 0;
}

static void parar_todo(void)
{
    int p = servicio_pid();
    if (p) { matar(p); dormir(100); }
    apagar(ARQ_PID_SERV);
    /* el widget que dejó el servicio */
    static info_processo_t v[128];
    int n = info_sistema(INFO_PROCESSOS, v, 128);
    for (int i = 0; i < n; i++)
        if (v[i].pid != meu_pid() && v[i].estado != 4 && !compara_texto(v[i].nome, "lince")) matar(v[i].pid);
}

int principal(int argc, char **argv)
{
    if (argc < 2) { imprimir("%s", AYUDA); return 0; }
    const char *a = argv[1];
    if (!compara_texto(a, "--ayuda") || !compara_texto(a, "--ajuda") || !compara_texto(a, "-h")) { imprimir("%s", AYUDA); return 0; }
    if (!compara_texto(a, "--habilitar") || !compara_texto(a, "--deshabilitar")) {
        aj_t c;
        ajustes_leer(&c);
        c.habilitado = !compara_texto(a, "--habilitar");
        ajustes_guardar(&c);
        if (!c.habilitado) parar_todo();
        imprimir("Lince %s.\n", c.habilitado ? "habilitado" : "deshabilitado");
        registrar("lince: %s\n", c.habilitado ? "habilitado" : "deshabilitado");
        return 0;
    }
    if (!compara_texto(a, "--arrancar-sesion") && argc >= 3) {
        aj_t c;
        ajustes_leer(&c);
        c.arrancar = !compara_texto(argv[2], "si") || !compara_texto(argv[2], "sí") || !compara_texto(argv[2], "1");
        ajustes_guardar(&c);
        imprimir("Arranque con la sesión: %s.\n", c.arrancar ? "sí" : "no");
        return 0;
    }
    if (!compara_texto(a, "--carpeta") && argc >= 3) { aj_t c; ajustes_leer(&c); copia_texto(c.carpeta, argv[2], sizeof c.carpeta); ajustes_guardar(&c); return 0; }
    if (!compara_texto(a, "--ajuste") && argc >= 3) {
        aj_t c;
        ajustes_leer(&c);
        char *e = acha_char(argv[2], '=');
        if (!e) { imprimir("lince: --ajuste CLAVE=VALOR\n"); return 1; }
        *e = 0;
        const char *k = argv[2], *v = e + 1;
        if (!compara_texto(k, "servidor")) copia_texto(c.servidor, v, sizeof c.servidor);
        else if (!compara_texto(k, "cacert")) copia_texto(c.cacert, v, sizeof c.cacert);
        else if (!compara_texto(k, "intervalo")) { int i = texto_para_int(v); c.intervalo = i < 5 ? 5 : i > 86400 ? 86400 : i; }
        else if (!compara_texto(k, "widget")) c.widget = v[0] != '0';
        else if (!compara_texto(k, "inseguro")) c.inseguro = v[0] == '1';
        else { imprimir("lince: ajuste desconocido «%s»\n", k); return 1; }
        ajustes_guardar(&c);
        return 0;
    }
    if (!compara_texto(a, "--repos")) return cmd_repos(argc, argv);
    if (!compara_texto(a, "--token")) return cmd_token(false);
    if (!compara_texto(a, "--sin-token")) return cmd_token(true);
    if (!compara_texto(a, "--estado")) return cmd_estado();
    if (!compara_texto(a, "--refrescar")) return cmd_refrescar();
    if (!compara_texto(a, "--parar")) { parar_todo(); imprimir("Lince parado.\n"); return 0; }
    if (!compara_texto(a, "--servicio")) return servicio();
    if (!compara_texto(a, "--widget")) return widget_main();
    if (!compara_texto(a, "--ventana")) return ventana();
    imprimir("%s", AYUDA);
    return 1;
}
