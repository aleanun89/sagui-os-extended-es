// SPDX-License-Identifier: GPL-3.0-only
/* abubilla_matrix.h - el protocolo Matrix de Abubilla (D542): la API cliente-servidor (HTTP + JSON, v3) sobre la
 * libtls del proyecto (HTTPS con la verificación de siempre; HTTP solo si la persona lo escribe a mano).
 *
 * Se incluye desde abubilla.c y rellena una tabla protocolo_t (mx_protocolo). Lo que usa:
 *   .well-known/matrix/client (descubrimiento), /versions, /login (m.login.password), /logout, /sync (con since),
 *   /rooms/{id}/send, /join, /createRoom, /leave, /forget, /typing, /receipt, /media (subida y descarga, miniaturas).
 * Lo que NO hace todavía (fase 3): cifrado de extremo a extremo; las salas cifradas se anuncian como tales y sus
 * mensajes salen como MT_CIFRADO, sin romper nada. */
#ifndef ABUBILLA_MATRIX_H
#define ABUBILLA_MATRIX_H
#include "abubilla_proto.h"
#include "tls.h"
#include "json_mini.h"

volatile int ab_subida_pct = -1;
#define MX_ZUMBIDO "es.saguios.abubilla.zumbido"   /* msgtype propio: los demás clientes ven su body («¡zumbido!») como texto */
#define MX_NOM_MAX   160
#define MX_SALAS_MAX 96
#define MX_DM_MAX    96

typedef struct {
    char id[AB_ID];
    char nombre[AB_NOMBRE];
    char alias[AB_NOMBRE];
    char heroes[3][AB_NOMBRE];
    int  nheroes, miembros;
    bool cifrada, directa, invitacion;
    int  no_leidos;
} mx_sala_t;

typedef struct {
    char    base_txt[MX_NOM_MAX + 16];   /* https://host[:puerto][/prefijo] */
    url_t   base;
    char    prefijo[128];                /* la carpeta de base.caminho sin la barra final */
    char    user_id[AB_ID];              /* @usuario:servidor */
    char    device[48];
    char    token[320];                  /* el token vive en memoria; en disco solo en el llavero cifrado */
    char    cacert[96];
    bool    inseguro;
    tls_config_t tls;
    bool    tls_ok;
    char    since[200];
    unsigned txn;
    unsigned espera_ms;                  /* long polling del /sync */
    struct { char id[AB_ID]; char nombre[AB_NOMBRE]; } nom[160];
    int     nnom;
    mx_sala_t sala[MX_SALAS_MAX];
    int     nsala;
    char    dm[MX_DM_MAX][AB_ID];
    char    dmu[MX_DM_MAX][AB_ID];   /* el contacto de cada directa */
    int     ndm;
} mx_t;

/* ------------------------------------------------------------------ HTTP */

static bool mx_ok(int cod) { return cod >= 200 && cod < 300; }

/* Codifica para una ruta o una consulta (RFC 3986): lo que no es libre va en %XX. Latin-1 pasa a UTF-8. */
static void mx_ue(const char *s, char *d, int max)
{
    static const char hx[] = "0123456789ABCDEF";
    int k = 0;
    for (const unsigned char *p = (const unsigned char *)s; *p; p++) {
        unsigned char b[2];
        int nb = 1;
        b[0] = *p;
        if (*p >= 0x80) { b[0] = (unsigned char)(0xC0 | *p >> 6); b[1] = (unsigned char)(0x80 | (*p & 0x3F)); nb = 2; }
        for (int i = 0; i < nb; i++) {
            unsigned char x = b[i];
            bool livre = (x >= 'a' && x <= 'z') || (x >= 'A' && x <= 'Z') || (x >= '0' && x <= '9') || x == '-' || x == '.' || x == '_' || x == '~';
            if (k + 4 >= max) { d[k] = 0; return; }
            if (livre) d[k++] = (char)x;
            else { d[k++] = '%'; d[k++] = hx[x >> 4]; d[k++] = hx[x & 15]; }
        }
    }
    d[k] = 0;
}

typedef struct {
    int   codigo;
    char *cuerpo;       /* NUL al final; lo libera quien llama */
    unsigned n;
    char  tipo[64];     /* Content-Type */
    char  retry[16];    /* Retry-After o "" */
} mx_resp_t;

static void mx_resp_libera(mx_resp_t *r) { libera(r->cuerpo); r->cuerpo = NULL; r->n = 0; }

#define MX_CUERPO_MAX (24u * 1024 * 1024)

/* Un intercambio HTTP. fd_corpo >= 0: el cuerpo sale de ese fichero (tam_fd bytes); fd_saida >= 0: una respuesta 2xx
 * se escribe en ese fichero en vez de en memoria. Devuelve 0 (con r->codigo) o un error de red. */
static int mx_http_en(const url_t *base, const tls_config_t *tls, const char *token, const char *metodo, const char *ruta,
                      const char *ctype, const void *cuerpo, unsigned nc, int fd_corpo, unsigned tam_fd,
                      int plazo_ms, int fd_saida, mx_resp_t *r)
{
    memset(r, 0, sizeof *r);
    url_t u = *base;
    copia_texto(u.caminho, ruta, sizeof u.caminho);
    char campos[600];
    campos[0] = 0;
    if (token && token[0]) formatar_texto(campos, sizeof campos, "Authorization: Bearer %s\r\n", token);
    if (ctype) { char t[96]; formatar_texto(t, sizeof t, "Content-Type: %s\r\n", ctype); junta_texto(campos, t, sizeof campos); }
    bool con_cuerpo = cuerpo || fd_corpo >= 0 || !compara_texto(metodo, "POST") || !compara_texto(metodo, "PUT");
    if (con_cuerpo) { char t[48]; formatar_texto(t, sizeof t, "Content-Length: %u\r\n", fd_corpo >= 0 ? tam_fd : nc); junta_texto(campos, t, sizeof campos); }
    char pedido[1536];
    int np = http_montar_pedido(&u, metodo, campos, pedido, sizeof pedido);
    cripto_apagar(campos, sizeof campos);
    if (np <= 0 || np >= (int)sizeof pedido) return ERRO_INVALIDO;
    conexao_t c;
    memset(&c, 0, sizeof c);
    c.fd = conectar_tcp(u.host, u.porta, 8000);
    if (c.fd < 0) { cripto_apagar(pedido, sizeof pedido); return c.fd; }
    opcao_socket(c.fd, OPC_TEMPO_LIMITE, (unsigned)plazo_ms);
    if (u.https) {
        tls_config_t k = *tls;
        k.host = u.host;
        c.tls = tls_novo(&k, c.fd);
        if (!c.tls) { cripto_apagar(pedido, sizeof pedido); fechar(c.fd); return ERRO_SEM_MEMORIA; }
        int e = tls_conectar(c.tls);
        if (e < 0) {
            registrar("abubilla: TLS con %s: %s\n", u.host, tls_erro(c.tls));
            cripto_apagar(pedido, sizeof pedido);
            conexao_fechar(&c);
            return e == TLS_ERRO_CERT ? ERRO_ACESSO : ERRO_SEM_REDE;
        }
    }
    int e = conexao_escrever(&c, pedido, (unsigned)np);
    cripto_apagar(pedido, sizeof pedido);
    if (e >= 0 && cuerpo && nc) e = conexao_escrever(&c, cuerpo, nc);
    if (e >= 0 && fd_corpo >= 0) {
        char *tr = aloca(16384);
        if (!tr) e = ERRO_SEM_MEMORIA;
        else {
            posicionar(fd_corpo, 0, POS_INICIO);
            unsigned feito = 0;
            while (feito < tam_fd) {
                int k = ler(fd_corpo, tr, tam_fd - feito > 16384 ? 16384 : tam_fd - feito);
                if (k <= 0) { e = ERRO_INVALIDO; break; }
                if ((e = conexao_escrever(&c, tr, (unsigned)k)) < 0) break;
                feito += (unsigned)k;
                ab_subida_pct = (int)((unsigned long long)feito * 100 / (tam_fd ? tam_fd : 1));
            }
            libera(tr);
        }
    }
    if (e < 0) { conexao_fechar(&c); return e == ERRO_INVALIDO || e == ERRO_SEM_MEMORIA ? e : ERRO_CONEXAO_CAIU; }
    http_resposta_t *hr = aloca(sizeof *hr);
    if (!hr) { conexao_fechar(&c); return ERRO_SEM_MEMORIA; }
    memset(hr, 0, sizeof *hr);
    e = http_ler_cabecalho_de(hr, conexao_ler, &c);
    if (e < 0) { libera(hr); conexao_fechar(&c); return ERRO_CONEXAO_CAIU; }
    r->codigo = hr->codigo;
    http_campo(hr->cabecalho, "Content-Type", r->tipo, sizeof r->tipo);
    http_campo(hr->cabecalho, "Retry-After", r->retry, sizeof r->retry);
    unsigned cap = 0;
    char *tmp = aloca(16384);
    if (!tmp) { libera(hr); conexao_fechar(&c); return ERRO_SEM_MEMORIA; }
    int res = 0;
    for (;;) {
        int k = http_ler_corpo(hr, tmp, 16384);
        if (k < 0) { res = ERRO_CONEXAO_CAIU; break; }
        if (k == 0) break;
        if (fd_saida >= 0 && mx_ok(hr->codigo)) {
            if (escrever_tudo(fd_saida, tmp, (unsigned)k) < 0) { res = ERRO_SEM_ESPACO; break; }
            r->n += (unsigned)k;
        } else {
            if (r->n + (unsigned)k + 1 > cap) {
                unsigned nc2 = cap ? cap * 2 : 16384;
                while (nc2 < r->n + (unsigned)k + 1) nc2 *= 2;
                if (nc2 > MX_CUERPO_MAX) { res = ERRO_LIMITE; break; }
                char *x = realoca(r->cuerpo, nc2);
                if (!x) { res = ERRO_SEM_MEMORIA; break; }
                r->cuerpo = x;
                cap = nc2;
            }
            memcpy(r->cuerpo + r->n, tmp, (unsigned)k);
            r->n += (unsigned)k;
        }
    }
    libera(tmp);
    libera(hr);
    conexao_fechar(&c);
    if (r->cuerpo) r->cuerpo[r->n] = 0;
    if (res < 0) { mx_resp_libera(r); return res; }
    return 0;
}

/* Con la cuenta: la ruta se cuelga del prefijo del servidor; 429 espera lo que pida el servidor y reintenta. */
static int mx_http(mx_t *m, const char *metodo, const char *ruta, const char *ctype, const void *cuerpo, unsigned nc,
                   int fd_corpo, unsigned tam_fd, int plazo_ms, int fd_saida, mx_resp_t *r)
{
    char rr[500];
    formatar_texto(rr, sizeof rr, "%s%s", m->prefijo, ruta);
    for (int intento = 0; ; intento++) {
        int e = mx_http_en(&m->base, &m->tls, m->token, metodo, rr, ctype, cuerpo, nc, fd_corpo, tam_fd, plazo_ms, fd_saida, r);
        if (e < 0) return e;
        if (r->codigo == 429 && intento < 3) {   /* M_LIMIT_EXCEEDED: espera retry_after_ms (o Retry-After) y vuelve a intentarlo */
            int ms = 1000;
            jm_t j;
            if (r->cuerpo && jm_leer(&j, r->cuerpo)) { int v = jm_int(&j, j.raiz, "retry_after_ms", 0); if (v > 0) ms = v; }
            else if (r->retry[0]) ms = texto_para_int(r->retry) * 1000;
            if (r->cuerpo) jm_liberar(&j);
            mx_resp_libera(r);
            dormir((unsigned)(ms > 5000 ? 5000 : ms < 200 ? 200 : ms));
            if (fd_corpo >= 0) posicionar(fd_corpo, 0, POS_INICIO);
            continue;
        }
        return 0;
    }
}

/* El texto de error de una respuesta (errcode / error de Matrix, o el código HTTP). */
static void mx_erro_texto(const mx_resp_t *r, char *err, int max)
{
    if (!err || max <= 0) return;
    err[0] = 0;
    jm_t j;
    if (r->cuerpo && jm_leer(&j, r->cuerpo)) {
        const char *c = jm_cad(&j, j.raiz, "errcode", ""), *t = jm_cad(&j, j.raiz, "error", "");
        if (c[0] || t[0]) formatar_texto(err, (size_t)max, "%s%s%s", c, c[0] && t[0] ? ": " : "", t);
    }
    if (r->cuerpo) jm_liberar(&j);
    if (!err[0]) formatar_texto(err, (size_t)max, "el servidor contestó %d", r->codigo);
}

static void mx_erro_red(int e, char *err, int max)
{
    if (!err || max <= 0) return;
    formatar_texto(err, (size_t)max, e == ERRO_ACESSO ? "no se pudo verificar el certificado del servidor" : "sin conexión con el servidor (%s)", nome_erro(e));
}

/* ------------------------------------------------------------------ utilidades */

static const char *mx_ext(const char *f)
{
    const char *p = acha_ultimo_char(f, '.');
    return p ? p + 1 : "";
}

static const char *mx_mime_de(const char *f)
{
    char e[8];
    copia_texto(e, mx_ext(f), sizeof e);
    for (char *p = e; *p; p++) if (*p >= 'A' && *p <= 'Z') *p = (char)(*p + 32);
    if (!compara_texto(e, "png")) return "image/png";
    if (!compara_texto(e, "jpg") || !compara_texto(e, "jpeg")) return "image/jpeg";
    if (!compara_texto(e, "gif")) return "image/gif";
    if (!compara_texto(e, "bmp")) return "image/bmp";
    if (!compara_texto(e, "txt") || !compara_texto(e, "md")) return "text/plain";
    if (!compara_texto(e, "pdf")) return "application/pdf";
    if (!compara_texto(e, "zip")) return "application/zip";
    if (!compara_texto(e, "wav")) return "audio/wav";
    return "application/octet-stream";
}

/* @ana:servidor -> ana */
static void mx_corto(const char *uid, char *d, int max)
{
    const char *p = uid[0] == '@' ? uid + 1 : uid;
    int k = 0;
    while (p[k] && p[k] != ':' && k < max - 1) { d[k] = p[k]; k++; }
    d[k] = 0;
}

static const char *mx_nombre_de(mx_t *m, const char *uid, char *tmp, int max)
{
    for (int i = 0; i < m->nnom; i++) if (!compara_texto(m->nom[i].id, uid)) return m->nom[i].nombre;
    mx_corto(uid, tmp, max);
    return tmp;
}

static void mx_nombre_poner(mx_t *m, const char *uid, const char *nombre)
{
    if (!nombre[0]) return;
    int i;
    for (i = 0; i < m->nnom; i++) if (!compara_texto(m->nom[i].id, uid)) break;
    if (i == m->nnom) {
        if (m->nnom >= (int)(sizeof m->nom / sizeof m->nom[0])) i = m->nnom - 1;   /* lleno: se pisa el último */
        else m->nnom++;
        copia_texto(m->nom[i].id, uid, AB_ID);
    }
    copia_texto(m->nom[i].nombre, nombre, AB_NOMBRE);
}

static mx_sala_t *mx_sala(mx_t *m, const char *id, bool crear)
{
    for (int i = 0; i < m->nsala; i++) if (!compara_texto(m->sala[i].id, id)) return &m->sala[i];
    if (!crear || m->nsala >= MX_SALAS_MAX) return NULL;
    mx_sala_t *s = &m->sala[m->nsala++];
    memset(s, 0, sizeof *s);
    copia_texto(s->id, id, AB_ID);
    return s;
}

static bool mx_es_dm(mx_t *m, const char *id)
{
    for (int i = 0; i < m->ndm; i++) if (!compara_texto(m->dm[i], id)) return true;
    return false;
}

static const char *mx_contacto(mx_t *m, const char *id)
{
    for (int i = 0; i < m->ndm; i++) if (!compara_texto(m->dm[i], id)) return m->dmu[i];
    return "";
}

/* El nombre que se enseña: el de la sala, su alias o, en las que no tienen, los de las demás personas. */
static void mx_nombre_sala(mx_t *m, mx_sala_t *s, char *d, int max)
{
    if (s->nombre[0]) { copia_texto(d, s->nombre, (size_t)max); return; }
    if (s->alias[0]) { copia_texto(d, s->alias, (size_t)max); return; }
    d[0] = 0;
    for (int i = 0; i < s->nheroes; i++) {
        if (i) junta_texto(d, ", ", (size_t)max);
        junta_texto(d, s->heroes[i], (size_t)max);
    }
    if (!d[0]) copia_texto(d, s->id, (size_t)max);
}

static void mx_avisar_sala(mx_t *m, const abcb_t *cb, void *ctx, mx_sala_t *s, int no_leidos)
{
    char n[AB_NOMBRE];
    mx_nombre_sala(m, s, n, sizeof n);
    s->directa = mx_es_dm(m, s->id) || (!s->nombre[0] && !s->alias[0] && s->nheroes == 1);
    cb->sala(ctx, s->id, n, s->directa, s->cifrada, s->invitacion, no_leidos, mx_contacto(m, s->id));
}

/* ------------------------------------------------------------------ sincronización */

static const char *mx_clave(const jm_t *j, int n) { return n >= 0 && n < j->nn && j->n[n].clave >= 0 ? j->pozo + j->n[n].clave : ""; }

static void mx_texto_cifrado(abmsg_t *a)
{
    a->tipo = MT_CIFRADO;
    a->texto = NULL;
}

/* Un evento de la línea de tiempo o del estado. */
static void mx_evento(mx_t *m, const abcb_t *cb, void *ctx, mx_sala_t *s, const jm_t *j, int ev, int vivo)
{
    const char *tipo = jm_cad(j, ev, "type", ""), *rem = jm_cad(j, ev, "sender", ""), *eid = jm_cad(j, ev, "event_id", "");
    int con = jm_buscar(j, ev, "content");
    if (!compara_texto(tipo, "m.room.name")) { copia_texto(s->nombre, jm_cad(j, con, "name", ""), sizeof s->nombre); return; }
    if (!compara_texto(tipo, "m.room.canonical_alias")) { copia_texto(s->alias, jm_cad(j, con, "alias", ""), sizeof s->alias); return; }
    if (!compara_texto(tipo, "m.room.encryption")) { s->cifrada = true; return; }
    if (!compara_texto(tipo, "m.room.member")) {
        const char *quien = jm_cad(j, ev, "state_key", rem);
        mx_nombre_poner(m, quien, jm_cad(j, con, "displayname", ""));
        return;
    }
    if (!compara_texto(tipo, "m.room.encrypted")) {
        abmsg_t a;
        memset(&a, 0, sizeof a);
        copia_texto(a.id, eid, sizeof a.id);
        copia_texto(a.rem, rem, sizeof a.rem);
        char tmp[AB_NOMBRE];
        copia_texto(a.nombre, mx_nombre_de(m, rem, tmp, sizeof tmp), sizeof a.nombre);
        a.propio = !compara_texto(rem, m->user_id);
        mx_texto_cifrado(&a);
        s->cifrada = true;
        cb->mensaje(ctx, s->id, &a, vivo);
        return;
    }
    if (compara_texto(tipo, "m.room.message")) return;
    const char *msgtype = jm_cad(j, con, "msgtype", "m.text");
    int rel = jm_buscar(j, con, "m.relates_to");
    if (!compara_texto(jm_cad(j, rel, "rel_type", ""), "m.replace")) {   /* una edición: sustituye al original */
        int nuevo = jm_buscar(j, con, "m.new_content");
        const char *t = jm_cad(j, nuevo, "body", jm_cad(j, con, "body", ""));
        cb->edicion(ctx, s->id, jm_cad(j, rel, "event_id", ""), t);
        return;
    }
    abmsg_t a;
    memset(&a, 0, sizeof a);
    copia_texto(a.id, eid, sizeof a.id);
    copia_texto(a.rem, rem, sizeof a.rem);
    char tmp[AB_NOMBRE];
    copia_texto(a.nombre, mx_nombre_de(m, rem, tmp, sizeof tmp), sizeof a.nombre);
    a.propio = !compara_texto(rem, m->user_id);
    const char *body = jm_cad(j, con, "body", "");
    int resp = jm_buscar(j, rel, "m.in_reply_to");
    if (resp >= 0) copia_texto(a.resp, jm_cad(j, resp, "event_id", ""), sizeof a.resp);
    /* La cita de respaldo de una respuesta ("> <@x> texto" y una línea en blanco) no se enseña: ya va el recuadro. */
    if (resp >= 0 && body[0] == '>') {
        const char *p = body, *q = NULL;
        while (*p) {
            const char *fin = acha_char(p, '\n');
            if (p[0] != '>') break;
            if (!fin) { p += tam_texto(p); break; }
            p = fin + 1;
            if (*p == '\n') { q = p + 1; break; }
        }
        if (q) body = q;
    }
    if (!compara_texto(msgtype, MX_ZUMBIDO)) a.tipo = MT_ZUMBIDO;
    if (a.tipo == MT_ZUMBIDO) {
        a.texto = aloca(24);
        if (a.texto) copia_texto(a.texto, "¡zumbido!", 24);
    } else if (!compara_texto(msgtype, "m.image") || !compara_texto(msgtype, "m.file") || !compara_texto(msgtype, "m.audio") || !compara_texto(msgtype, "m.video")) {
        a.tipo = !compara_texto(msgtype, "m.image") ? MT_IMAGEN : MT_FICHERO;
        if (jm_buscar(j, con, "file") >= 0) { mx_texto_cifrado(&a); }   /* adjunto cifrado: fase 3 */
        else {
            copia_texto(a.url, jm_cad(j, con, "url", ""), sizeof a.url);
            int info = jm_buscar(j, con, "info");
            a.tam = (unsigned)jm_int(j, info, "size", 0);
            copia_texto(a.mime, jm_cad(j, info, "mimetype", ""), sizeof a.mime);
            copia_texto(a.fichero, jm_cad(j, con, "filename", body), sizeof a.fichero);
            size_t n = tam_texto(body);
            a.texto = aloca(n + 1);
            if (a.texto) memcpy(a.texto, body, n + 1);
        }
    } else {
        a.tipo = !compara_texto(msgtype, "m.notice") || !compara_texto(msgtype, "m.emote") ? MT_AVISO : MT_TEXTO;
        size_t n = tam_texto(body);
        char *t = aloca(n + tam_texto(a.nombre) + 4);
        if (t) {
            if (!compara_texto(msgtype, "m.emote")) formatar_texto(t, n + tam_texto(a.nombre) + 4, "* %s %s", a.nombre, body);
            else memcpy(t, body, n + 1);
            a.texto = t;
        }
    }
    cb->mensaje(ctx, s->id, &a, vivo);
    libera(a.texto);
}

static void mx_efimeros(mx_t *m, const abcb_t *cb, void *ctx, mx_sala_t *s, const jm_t *j, int arr)
{
    for (int ev = jm_hijo(j, arr); ev >= 0; ev = jm_sig(j, ev)) {
        const char *tipo = jm_cad(j, ev, "type", "");
        int con = jm_buscar(j, ev, "content");
        if (!compara_texto(tipo, "m.typing")) {
            char quienes[200];
            quienes[0] = 0;
            int ids = jm_buscar(j, con, "user_ids");
            for (int u = jm_hijo(j, ids); u >= 0; u = jm_sig(j, u)) {
                const char *uid = jm_texto(j, u), *tmp2;
                char tmp[AB_NOMBRE];
                if (!compara_texto(uid, m->user_id)) continue;
                tmp2 = mx_nombre_de(m, uid, tmp, sizeof tmp);
                if (quienes[0]) junta_texto(quienes, ", ", sizeof quienes);
                junta_texto(quienes, tmp2, sizeof quienes);
            }
            cb->escribiendo(ctx, s->id, quienes);
        } else if (!compara_texto(tipo, "m.receipt")) {
            for (int e = jm_hijo(j, con); e >= 0; e = jm_sig(j, e)) {
                int leido = jm_buscar(j, e, "m.read");
                for (int u = jm_hijo(j, leido); u >= 0; u = jm_sig(j, u)) {
                    const char *uid = mx_clave(j, u);
                    if (compara_texto(uid, m->user_id)) cb->recibo(ctx, s->id, mx_clave(j, e), uid);
                }
            }
        }
    }
}

static void mx_sala_sync(mx_t *m, const abcb_t *cb, void *ctx, const char *id, const jm_t *j, int sala, bool inicial)
{
    mx_sala_t *s = mx_sala(m, id, true);
    if (!s) return;
    s->invitacion = false;
    int resumen = jm_buscar(j, sala, "summary");
    int heroes = jm_buscar(j, resumen, "m.heroes");
    if (heroes >= 0) {
        s->nheroes = 0;
        for (int h = jm_hijo(j, heroes); h >= 0 && s->nheroes < 3; h = jm_sig(j, h)) {
            char tmp[AB_NOMBRE];
            copia_texto(s->heroes[s->nheroes++], mx_nombre_de(m, jm_texto(j, h), tmp, sizeof tmp), AB_NOMBRE);
        }
    }
    /* El estado primero (nombres de las personas y de la sala), luego la línea de tiempo. */
    int estado = jm_buscar(j, jm_buscar(j, sala, "state"), "events");
    for (int ev = jm_hijo(j, estado); ev >= 0; ev = jm_sig(j, ev)) mx_evento(m, cb, ctx, s, j, ev, 0);
    int lt = jm_buscar(j, sala, "timeline");
    int evs = jm_buscar(j, lt, "events");
    /* Los miembros del cronograma entran antes que sus mensajes: dos pasadas. */
    for (int ev = jm_hijo(j, evs); ev >= 0; ev = jm_sig(j, ev)) {
        const char *t = jm_cad(j, ev, "type", "");
        if (!compara_texto(t, "m.room.member") || !compara_texto(t, "m.room.name") || !compara_texto(t, "m.room.canonical_alias") || !compara_texto(t, "m.room.encryption"))
            mx_evento(m, cb, ctx, s, j, ev, 0);
    }
    mx_avisar_sala(m, cb, ctx, s, jm_int(j, jm_buscar(j, sala, "unread_notifications"), "notification_count", -1));
    for (int ev = jm_hijo(j, evs); ev >= 0; ev = jm_sig(j, ev)) {
        const char *t = jm_cad(j, ev, "type", "");
        if (!compara_texto(t, "m.room.member") || !compara_texto(t, "m.room.name") || !compara_texto(t, "m.room.canonical_alias") || !compara_texto(t, "m.room.encryption")) continue;
        mx_evento(m, cb, ctx, s, j, ev, inicial ? 0 : 1);
    }
    mx_efimeros(m, cb, ctx, s, j, jm_buscar(j, jm_buscar(j, sala, "ephemeral"), "events"));
    int ad = jm_buscar(j, jm_buscar(j, sala, "account_data"), "events");   /* etiquetas: m.favourite */
    for (int ev = jm_hijo(j, ad); ev >= 0; ev = jm_sig(j, ev))
        if (!compara_texto(jm_cad(j, ev, "type", ""), "m.tag"))
            cb->favorita(ctx, s->id, jm_buscar(j, jm_buscar(j, jm_buscar(j, ev, "content"), "tags"), "m.favourite") >= 0);
}

static void mx_invitacion(mx_t *m, const abcb_t *cb, void *ctx, const char *id, const jm_t *j, int sala)
{
    mx_sala_t *s = mx_sala(m, id, true);
    if (!s) return;
    s->invitacion = true;
    char de[AB_NOMBRE] = "";
    int evs = jm_buscar(j, jm_buscar(j, sala, "invite_state"), "events");
    for (int ev = jm_hijo(j, evs); ev >= 0; ev = jm_sig(j, ev)) {
        const char *tipo = jm_cad(j, ev, "type", "");
        int con = jm_buscar(j, ev, "content");
        if (!compara_texto(tipo, "m.room.name")) copia_texto(s->nombre, jm_cad(j, con, "name", ""), sizeof s->nombre);
        else if (!compara_texto(tipo, "m.room.canonical_alias")) copia_texto(s->alias, jm_cad(j, con, "alias", ""), sizeof s->alias);
        else if (!compara_texto(tipo, "m.room.member") && !compara_texto(jm_cad(j, ev, "state_key", ""), m->user_id)) {
            char tmp[AB_NOMBRE];
            mx_nombre_poner(m, jm_cad(j, ev, "sender", ""), jm_cad(j, con, "displayname", ""));
            copia_texto(de, mx_nombre_de(m, jm_cad(j, ev, "sender", ""), tmp, sizeof tmp), sizeof de);
            if (jm_int(j, con, "is_direct", 0)) { if (m->ndm < MX_DM_MAX) { copia_texto(m->dmu[m->ndm], jm_cad(j, ev, "sender", ""), AB_ID); copia_texto(m->dm[m->ndm++], id, AB_ID); } }
        } else if (!compara_texto(tipo, "m.room.encryption")) s->cifrada = true;
    }
    if (!s->nombre[0] && !s->alias[0] && de[0]) { copia_texto(s->heroes[0], de, AB_NOMBRE); s->nheroes = 1; }
    mx_avisar_sala(m, cb, ctx, s, -1);
}

static int mx_sync(void *cta, const abcb_t *cb, void *ctx)
{
    mx_t *m = cta;
    bool inicial = !m->since[0];
    char ruta[420];
    if (inicial)
        formatar_texto(ruta, sizeof ruta, "/_matrix/client/v3/sync?timeout=0&set_presence=offline&filter=%%7B%%22room%%22%%3A%%7B%%22timeline%%22%%3A%%7B%%22limit%%22%%3A30%%7D%%7D%%7D");
    else {
        char se[260];
        mx_ue(m->since, se, sizeof se);
        formatar_texto(ruta, sizeof ruta, "/_matrix/client/v3/sync?timeout=%u&set_presence=offline&since=%s", m->espera_ms, se);
    }
    mx_resp_t r;
    int e = mx_http(m, "GET", ruta, NULL, NULL, 0, -1, 0, (int)m->espera_ms + 25000, -1, &r);
    if (e < 0) return e;
    if (r.codigo == 401) { mx_resp_libera(&r); return -2; }
    if (!mx_ok(r.codigo) || !r.cuerpo) { mx_resp_libera(&r); return -1; }
    jm_t j;
    if (!jm_leer(&j, r.cuerpo)) { jm_liberar(&j); mx_resp_libera(&r); return -1; }
    int raiz = j.raiz;
    /* Qué salas son conversaciones directas (m.direct). */
    int ad = jm_buscar(&j, jm_buscar(&j, raiz, "account_data"), "events");
    for (int ev = jm_hijo(&j, ad); ev >= 0; ev = jm_sig(&j, ev)) {
        if (compara_texto(jm_cad(&j, ev, "type", ""), "m.direct")) continue;
        m->ndm = 0;
        int con = jm_buscar(&j, ev, "content");
        for (int u = jm_hijo(&j, con); u >= 0; u = jm_sig(&j, u))
            for (int sa = jm_hijo(&j, u); sa >= 0; sa = jm_sig(&j, sa))
                if (m->ndm < MX_DM_MAX) { copia_texto(m->dmu[m->ndm], mx_clave(&j, u), AB_ID); copia_texto(m->dm[m->ndm++], jm_texto(&j, sa), AB_ID); }
    }
    int pres = jm_buscar(&j, jm_buscar(&j, raiz, "presence"), "events");   /* presencia de los contactos */
    for (int ev = jm_hijo(&j, pres); ev >= 0; ev = jm_sig(&j, ev)) {
        int con = jm_buscar(&j, ev, "content");
        const char *p = jm_cad(&j, con, "presence", "offline");
        const char *quien = jm_cad(&j, ev, "sender", "");
        if (!compara_texto(quien, m->user_id)) continue;
        cb->presencia(ctx, quien, !compara_texto(p, "online") ? PR_DISPONIBLE : !compara_texto(p, "unavailable") ? PR_AUSENTE : PR_DESCONECTADO, jm_cad(&j, con, "status_msg", ""));
    }
    int salas = jm_buscar(&j, raiz, "rooms");
    int unidas = jm_buscar(&j, salas, "join");
    for (int s = jm_hijo(&j, unidas); s >= 0; s = jm_sig(&j, s)) mx_sala_sync(m, cb, ctx, mx_clave(&j, s), &j, s, inicial);
    int inv = jm_buscar(&j, salas, "invite");
    for (int s = jm_hijo(&j, inv); s >= 0; s = jm_sig(&j, s)) mx_invitacion(m, cb, ctx, mx_clave(&j, s), &j, s);
    int dej = jm_buscar(&j, salas, "leave");
    for (int s = jm_hijo(&j, dej); s >= 0; s = jm_sig(&j, s)) {
        cb->salio(ctx, mx_clave(&j, s));
        mx_sala_t *x = mx_sala(m, mx_clave(&j, s), false);
        if (x) { *x = m->sala[--m->nsala]; }
    }
    const char *nb = jm_cad(&j, raiz, "next_batch", "");
    if (nb[0]) copia_texto(m->since, nb, sizeof m->since);
    jm_liberar(&j);
    mx_resp_libera(&r);
    if (inicial) cb->sincronizado(ctx);
    return 0;
}

/* ------------------------------------------------------------------ acciones */

static void mx_txn(mx_t *m, char *d, int max) { formatar_texto(d, (size_t)max, "ab%u_%u", tempo_ms(), ++m->txn); }

/* Una petición con cuerpo JSON y respuesta pequeña; 0 si el servidor dijo 2xx. La respuesta, si se pide, la libera quien llama. */
static int mx_json(mx_t *m, const char *metodo, const char *ruta, const char *json, mx_resp_t *r, char *err, int max)
{
    mx_resp_t local;
    if (!r) r = &local;
    int e = mx_http(m, metodo, ruta, "application/json", json, (unsigned)tam_texto(json), -1, 0, 20000, -1, r);
    if (e < 0) { mx_erro_red(e, err, max); return e; }
    if (!mx_ok(r->codigo)) { mx_erro_texto(r, err, max); mx_resp_libera(r); return -1; }
    if (r == &local) mx_resp_libera(r);
    return 0;
}

static int mx_enviar_texto(void *cta, const char *sala, const char *texto, const char *resp, char *err, int max)
{
    mx_t *m = cta;
    char se[240], txn[40], ruta[560];
    mx_ue(sala, se, sizeof se);
    mx_txn(m, txn, sizeof txn);
    formatar_texto(ruta, sizeof ruta, "/_matrix/client/v3/rooms/%s/send/m.room.message/%s", se, txn);
    jbuf_t b = { 0 };
    bool emote = comeca_com(texto, "/yo ");
    jbuf_s(&b, "{\"msgtype\":\"");
    jbuf_s(&b, emote ? "m.emote" : "m.text");
    jbuf_s(&b, "\",\"body\":\"");
    jbuf_cadena(&b, emote ? texto + 4 : texto, true);
    jbuf_s(&b, "\"");
    /* Formato sencillo: **negrita**, *cursiva* y `código` (y los saltos de línea) viajan también como HTML. */
    bool fmt = false;
    for (const char *p = texto; *p; p++) if (*p == '*' || *p == '`') { fmt = true; break; }
    if (fmt) {
        jbuf_s(&b, ",\"format\":\"org.matrix.custom.html\",\"formatted_body\":\"");
        const char *t = emote ? texto + 4 : texto;
        bool neg = false, cur = false, cod = false;
        for (const char *p = t; *p; p++) {
            if (p[0] == '*' && p[1] == '*' && !cod) { jbuf_s(&b, neg ? "</strong>" : "<strong>"); neg = !neg; p++; }
            else if (*p == '*' && !cod) { jbuf_s(&b, cur ? "</em>" : "<em>"); cur = !cur; }
            else if (*p == '`') { jbuf_s(&b, cod ? "</code>" : "<code>"); cod = !cod; }
            else if (*p == '\n') jbuf_s(&b, "<br>");
            else if (*p == '<') jbuf_s(&b, "&lt;");
            else if (*p == '>') jbuf_s(&b, "&gt;");
            else if (*p == '&') jbuf_s(&b, "&amp;");
            else jbuf_cadena_n(&b, p, 1, true);
        }
        if (cod) jbuf_s(&b, "</code>");
        if (cur) jbuf_s(&b, "</em>");
        if (neg) jbuf_s(&b, "</strong>");
        jbuf_s(&b, "\"");
    }
    if (resp && resp[0]) { jbuf_s(&b, ",\"m.relates_to\":{\"m.in_reply_to\":{\"event_id\":\""); jbuf_cadena(&b, resp, true); jbuf_s(&b, "\"}}"); }
    jbuf_s(&b, "}");
    if (b.err) { libera(b.p); return ERRO_SEM_MEMORIA; }
    int e = mx_json(m, "PUT", ruta, b.p, NULL, err, max);
    libera(b.p);
    return e;
}

static int mx_subir(mx_t *m, const char *ruta_local, char *uri, int nuri, unsigned *tam, char *err, int max)
{
    ab_subida_pct = 0;
    int fd = abrir(ruta_local, ABRIR_LER);
    if (fd < 0) { formatar_texto(err, (size_t)max, "no puedo abrir %s: %s", ruta_local, nome_erro(fd)); return fd; }
    info_arquivo_t inf;
    if (info_arquivo(ruta_local, &inf) < 0 || inf.tamanho > 48u * 1024 * 1024) {
        fechar(fd);
        copia_texto(err, "el fichero es demasiado grande (máximo 48 MB)", (size_t)max);
        return -1;
    }
    *tam = inf.tamanho;
    const char *nombre = acha_ultimo_char(ruta_local, '/');
    nombre = nombre ? nombre + 1 : ruta_local;
    char fe[200], ruta[320];
    mx_ue(nombre, fe, sizeof fe);
    formatar_texto(ruta, sizeof ruta, "/_matrix/media/v3/upload?filename=%s", fe);
    mx_resp_t r;
    int e = mx_http(m, "POST", ruta, mx_mime_de(nombre), NULL, 0, fd, inf.tamanho, 120000, -1, &r);
    fechar(fd);
    ab_subida_pct = -1;
    if (e < 0) { mx_erro_red(e, err, max); return e; }
    if (!mx_ok(r.codigo)) { mx_erro_texto(&r, err, max); mx_resp_libera(&r); return -1; }
    jm_t j;
    int res = -1;
    if (r.cuerpo && jm_leer(&j, r.cuerpo)) {
        const char *u = jm_cad(&j, j.raiz, "content_uri", "");
        if (comeca_com(u, "mxc://")) { copia_texto(uri, u, (size_t)nuri); res = 0; }
    }
    if (r.cuerpo) jm_liberar(&j);
    mx_resp_libera(&r);
    if (res < 0) copia_texto(err, "el servidor no devolvió la dirección del fichero", (size_t)max);
    return res;
}

static int mx_enviar_fichero(void *cta, const char *sala, const char *ruta_local, char *err, int max)
{
    mx_t *m = cta;
    char uri[AB_URL];
    unsigned tam;
    int e = mx_subir(m, ruta_local, uri, sizeof uri, &tam, err, max);
    if (e < 0) return e;
    const char *nombre = acha_ultimo_char(ruta_local, '/');
    nombre = nombre ? nombre + 1 : ruta_local;
    const char *mime = mx_mime_de(nombre);
    bool img = comeca_com(mime, "image/");
    char se[240], txn[40], ruta[560];
    mx_ue(sala, se, sizeof se);
    mx_txn(m, txn, sizeof txn);
    formatar_texto(ruta, sizeof ruta, "/_matrix/client/v3/rooms/%s/send/m.room.message/%s", se, txn);
    jbuf_t b = { 0 };
    jbuf_s(&b, img ? "{\"msgtype\":\"m.image\",\"body\":\"" : "{\"msgtype\":\"m.file\",\"body\":\"");
    jbuf_cadena(&b, nombre, true);
    jbuf_s(&b, "\",\"filename\":\"");
    jbuf_cadena(&b, nombre, true);
    jbuf_s(&b, "\",\"url\":\"");
    jbuf_cadena(&b, uri, true);
    jbuf_f(&b, "\",\"info\":{\"size\":%u,\"mimetype\":\"%s\"}}", tam, mime);
    if (b.err) { libera(b.p); return ERRO_SEM_MEMORIA; }
    e = mx_json(m, "PUT", ruta, b.p, NULL, err, max);
    libera(b.p);
    return e;
}

/* mxc://servidor/id -> servidor, id codificados. */
static bool mx_mxc(const char *url, char *srv, char *id)
{
    if (!comeca_com(url, "mxc://")) return false;
    const char *p = url + 6, *b = acha_char(p, '/');
    if (!b || b == p || !b[1]) return false;
    char t1[100], t2[140];
    int n = (int)(b - p);
    if (n > (int)sizeof t1 - 1) return false;
    memcpy(t1, p, (size_t)n);
    t1[n] = 0;
    copia_texto(t2, b + 1, sizeof t2);
    mx_ue(t1, srv, 120);
    mx_ue(t2, id, 160);
    return true;
}

static int mx_descargar(void *cta, const char *url, int miniatura, const char *destino, char *err, int max)
{
    mx_t *m = cta;
    char srv[120], id[160];
    if (!mx_mxc(url, srv, id)) { copia_texto(err, "dirección de fichero no válida", (size_t)max); return -1; }
    /* Primero la ruta autenticada (v1), la que exigen los servidores nuevos; si no existe (404, 401, 403), la antigua. */
    for (int via = 0; via < 2; via++) {
        char ruta[480];
        if (miniatura) formatar_texto(ruta, sizeof ruta, via == 0 ? "/_matrix/client/v1/media/thumbnail/%s/%s?width=320&height=320&method=scale"
                                                                   : "/_matrix/media/v3/thumbnail/%s/%s?width=320&height=320&method=scale", srv, id);
        else formatar_texto(ruta, sizeof ruta, via == 0 ? "/_matrix/client/v1/media/download/%s/%s" : "/_matrix/media/v3/download/%s/%s", srv, id);
        int fd = abrir(destino, ABRIR_ESCREVER | ABRIR_CRIAR | ABRIR_TRUNCAR);
        if (fd < 0) { formatar_texto(err, (size_t)max, "no puedo escribir %s: %s", destino, nome_erro(fd)); return fd; }
        mx_resp_t r;
        int e = mx_http(m, "GET", ruta, NULL, NULL, 0, -1, 0, 60000, fd, &r);
        fechar(fd);
        if (e < 0) { mx_erro_red(e, err, max); apagar(destino); return e; }
        if (mx_ok(r.codigo)) { mx_resp_libera(&r); return 0; }
        bool otra = via == 0 && (r.codigo == 404 || r.codigo == 401 || r.codigo == 403);
        mx_erro_texto(&r, err, max);
        mx_resp_libera(&r);
        apagar(destino);
        if (!otra) break;
    }
    return -1;
}

static int mx_unirse(void *cta, const char *sala, char *err, int max)
{
    mx_t *m = cta;
    char se[240], ruta[300];
    mx_ue(sala, se, sizeof se);
    formatar_texto(ruta, sizeof ruta, "/_matrix/client/v3/join/%s", se);
    return mx_json(m, "POST", ruta, "{}", NULL, err, max);
}

static int mx_crear_sala(void *cta, const char *nombre, char *err, int max)
{
    mx_t *m = cta;
    jbuf_t b = { 0 };
    jbuf_s(&b, "{\"preset\":\"private_chat\",\"name\":\"");
    jbuf_cadena(&b, nombre, true);
    jbuf_s(&b, "\"}");
    if (b.err) { libera(b.p); return ERRO_SEM_MEMORIA; }
    int e = mx_json(m, "POST", "/_matrix/client/v3/createRoom", b.p, NULL, err, max);
    libera(b.p);
    return e;
}

static int mx_salir_sala(void *cta, const char *sala, char *err, int max)
{
    mx_t *m = cta;
    char se[240], ruta[320];
    mx_ue(sala, se, sizeof se);
    formatar_texto(ruta, sizeof ruta, "/_matrix/client/v3/rooms/%s/leave", se);
    int e = mx_json(m, "POST", ruta, "{}", NULL, err, max);
    if (e == 0) {
        formatar_texto(ruta, sizeof ruta, "/_matrix/client/v3/rooms/%s/forget", se);
        mx_json(m, "POST", ruta, "{}", NULL, NULL, 0);
    }
    return e;
}

static int mx_escribiendo(void *cta, const char *sala, int si)
{
    mx_t *m = cta;
    char se[240], su[200], ruta[560], cuerpo[64];
    mx_ue(sala, se, sizeof se);
    mx_ue(m->user_id, su, sizeof su);
    formatar_texto(ruta, sizeof ruta, "/_matrix/client/v3/rooms/%s/typing/%s", se, su);
    formatar_texto(cuerpo, sizeof cuerpo, si ? "{\"typing\":true,\"timeout\":6000}" : "{\"typing\":false}");
    return mx_json(m, "PUT", ruta, cuerpo, NULL, NULL, 0);
}

static int mx_leido(void *cta, const char *sala, const char *evento)
{
    mx_t *m = cta;
    char se[240], ee[240], ruta[560];
    mx_ue(sala, se, sizeof se);
    mx_ue(evento, ee, sizeof ee);
    formatar_texto(ruta, sizeof ruta, "/_matrix/client/v3/rooms/%s/receipt/m.read/%s", se, ee);
    return mx_json(m, "POST", ruta, "{}", NULL, NULL, 0);
}

static int mx_presencia(void *cta, int estado, const char *msg)
{
    mx_t *m = cta;
    char su[200], ruta[320];
    mx_ue(m->user_id, su, sizeof su);
    formatar_texto(ruta, sizeof ruta, "/_matrix/client/v3/presence/%s/status", su);
    jbuf_t b = { 0 };
    jbuf_f(&b, "{\"presence\":\"%s\"", estado == PR_DISPONIBLE ? "online" : estado == PR_DESCONECTADO ? "offline" : "unavailable");
    if (msg && msg[0]) { jbuf_s(&b, ",\"status_msg\":\""); jbuf_cadena(&b, msg, true); jbuf_s(&b, "\""); }
    jbuf_s(&b, "}");
    if (b.err) { libera(b.p); return ERRO_SEM_MEMORIA; }
    int e = mx_json(m, "PUT", ruta, b.p, NULL, NULL, 0);
    libera(b.p);
    return e;
}

static int mx_favorita(void *cta, const char *sala, int si)
{
    mx_t *m = cta;
    char su[200], se[240], ruta[640];
    mx_ue(m->user_id, su, sizeof su);
    mx_ue(sala, se, sizeof se);
    formatar_texto(ruta, sizeof ruta, "/_matrix/client/v3/user/%s/rooms/%s/tags/m.favourite", su, se);
    mx_resp_t r;
    int e = si ? mx_json(m, "PUT", ruta, "{\"order\":0.5}", NULL, NULL, 0) : mx_http(m, "DELETE", ruta, NULL, NULL, 0, -1, 0, 15000, -1, &r);
    if (!si && e >= 0) mx_resp_libera(&r);
    return e;
}

static int mx_zumbido(void *cta, const char *sala)
{
    mx_t *m = cta;
    char se[240], txn[40], ruta[560];
    mx_ue(sala, se, sizeof se);
    mx_txn(m, txn, sizeof txn);
    formatar_texto(ruta, sizeof ruta, "/_matrix/client/v3/rooms/%s/send/m.room.message/%s", se, txn);
    return mx_json(m, "PUT", ruta, "{\"msgtype\":\"" MX_ZUMBIDO "\",\"body\":\"\\u00a1zumbido!\"}", NULL, NULL, 0);
}

/* ------------------------------------------------------------------ sesión */

/* Prepara la cuenta (TLS y dirección base). false = dirección inválida. */
static bool mx_preparar(mx_t *m, char *err, int max)
{
    if (!url_separar(m->base_txt, &m->base)) { formatar_texto(err, (size_t)max, "dirección no válida: %s", m->base_txt); return false; }
    copia_texto(m->prefijo, m->base.caminho, sizeof m->prefijo);
    int n = (int)tam_texto(m->prefijo);
    while (n > 0 && m->prefijo[n - 1] == '/') m->prefijo[--n] = 0;
    if (m->base.https && !m->tls_ok) {
        if (!tls_config_padrao(&m->tls, m->cacert[0] ? m->cacert : NULL, err, (unsigned)max)) return false;
        m->tls.inseguro = m->inseguro;
        m->tls_ok = true;
    } else if (!m->tls_ok) { memset(&m->tls, 0, sizeof m->tls); m->tls_ok = true; }
    return true;
}

/* «matrix.org», «https://matrix.org», «http://10.0.2.2:8008» o «@ana:matrix.org» -> el origen. */
static void mx_origen(const char *entrada, char *d, int max)
{
    const char *p = entrada;
    if (p[0] == '@' && acha_char(p, ':')) p = acha_char(p, ':') + 1;
    if (comeca_com(p, "http://") || comeca_com(p, "https://")) copia_texto(d, p, (size_t)max);
    else formatar_texto(d, (size_t)max, "https://%s", p);
    int n = (int)tam_texto(d);
    while (n > 0 && d[n - 1] == '/') d[--n] = 0;
}

static int mx_iniciar_sesion(void *cta, const char *servidor, const char *usuario, const char *clave, char *err, int max)
{
    mx_t *m = cta;
    char origen[MX_NOM_MAX + 16];
    mx_origen(servidor, origen, sizeof origen);
    /* Descubrimiento: /.well-known/matrix/client dice dónde está el servidor de verdad. */
    copia_texto(m->base_txt, origen, sizeof m->base_txt);
    if (!mx_preparar(m, err, max)) return -1;
    mx_resp_t r;
    int e = mx_http(m, "GET", "/.well-known/matrix/client", NULL, NULL, 0, -1, 0, 10000, -1, &r);
    if (e >= 0 && r.codigo == 200 && r.cuerpo) {
        jm_t j;
        if (jm_leer(&j, r.cuerpo)) {
            const char *b = jm_cad(&j, jm_buscar(&j, j.raiz, "m.homeserver"), "base_url", "");
            if (comeca_com(b, "http://") || comeca_com(b, "https://")) {
                copia_texto(m->base_txt, b, sizeof m->base_txt);
                int n = (int)tam_texto(m->base_txt);
                while (n > 0 && m->base_txt[n - 1] == '/') m->base_txt[--n] = 0;
                m->tls_ok = false;
                registrar("abubilla: descubrimiento .well-known: %s\n", m->base_txt);
            }
        }
        jm_liberar(&j);
    }
    mx_resp_libera(&r);
    if (!mx_preparar(m, err, max)) return -1;
    e = mx_http(m, "GET", "/_matrix/client/versions", NULL, NULL, 0, -1, 0, 10000, -1, &r);
    if (e < 0) { mx_erro_red(e, err, max); return e; }
    if (!mx_ok(r.codigo)) { formatar_texto(err, (size_t)max, "%s no parece un servidor Matrix (%d)", m->base_txt, r.codigo); mx_resp_libera(&r); return -1; }
    mx_resp_libera(&r);
    /* Inicio de sesión con usuario y contraseña. */
    char usr[AB_NOMBRE];
    if (usuario[0] == '@') mx_corto(usuario, usr, sizeof usr);
    else copia_texto(usr, usuario, sizeof usr);
    jbuf_t b = { 0 };
    jbuf_s(&b, "{\"type\":\"m.login.password\",\"identifier\":{\"type\":\"m.id.user\",\"user\":\"");
    jbuf_cadena(&b, usr, true);
    jbuf_s(&b, "\"},\"password\":\"");
    jbuf_cadena(&b, clave, true);
    jbuf_s(&b, "\",\"initial_device_display_name\":\"Abubilla (SaguiOS)\"}");
    if (b.err) { libera(b.p); return ERRO_SEM_MEMORIA; }
    e = mx_http(m, "POST", "/_matrix/client/v3/login", "application/json", b.p, (unsigned)b.n, -1, 0, 30000, -1, &r);
    cripto_apagar(b.p, (size_t)b.cap);
    libera(b.p);
    if (e < 0) { mx_erro_red(e, err, max); return e; }
    if (!mx_ok(r.codigo)) { mx_erro_texto(&r, err, max); mx_resp_libera(&r); return -1; }
    jm_t j;
    int res = -1;
    if (r.cuerpo && jm_leer(&j, r.cuerpo)) {
        const char *tk = jm_cad(&j, j.raiz, "access_token", "");
        if (tk[0] && tam_texto(tk) < sizeof m->token) {
            copia_texto(m->token, tk, sizeof m->token);
            copia_texto(m->user_id, jm_cad(&j, j.raiz, "user_id", ""), sizeof m->user_id);
            copia_texto(m->device, jm_cad(&j, j.raiz, "device_id", ""), sizeof m->device);
            res = 0;
        } else copia_texto(err, "el servidor no devolvió un token válido", (size_t)max);
    } else copia_texto(err, "respuesta de inicio de sesión ilegible", (size_t)max);
    if (r.cuerpo) { cripto_apagar(r.cuerpo, r.n); jm_liberar(&j); }
    mx_resp_libera(&r);
    m->since[0] = 0;
    return res;
}

static int mx_cerrar_sesion(void *cta)
{
    mx_t *m = cta;
    mx_resp_t r;
    int e = mx_http(m, "POST", "/_matrix/client/v3/logout", "application/json", "{}", 2, -1, 0, 15000, -1, &r);
    if (e >= 0) mx_resp_libera(&r);
    cripto_apagar(m->token, sizeof m->token);
    m->since[0] = 0;
    return e;
}

static const protocolo_t mx_protocolo = {
    "matrix", mx_iniciar_sesion, mx_cerrar_sesion, mx_sync, mx_enviar_texto, mx_enviar_fichero, mx_descargar,
    mx_unirse, mx_crear_sala, mx_salir_sala, mx_escribiendo, mx_leido, mx_presencia, mx_favorita, mx_zumbido,
};

#endif
