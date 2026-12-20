// SPDX-License-Identifier: GPL-2.0-or-later
/* h2.c - cliente HTTP/2 (RFC 9113) y la vía común HTTP/1.1 / HTTP/2 (D676). Ver h2.h.
 *
 * Una conexión HTTP/2 por origen (host y puerto), compartida por todos los hilos del programa.
 * Cerrojos de cada conexión, siempre en este orden cuando se anidan:
 *   lei  el que lee: un solo hilo lee tramas y las reparte (el descodificador HPACK y el búfer
 *        de la trama son suyos);
 *   esc  el que escribe: tramas enteras, el número del siguiente flujo y las ventanas de envío;
 *   est  la lista de flujos y lo que se les entrega (cabeceras, datos, fin, error): siempre corto,
 *        sin tomar otro cerrojo dentro.
 * Y el del conjunto de conexiones (pool), que nunca se toma con uno de los anteriores.
 * Quien espera algo mira «versao» antes de mirar su condición y duerme en su futex; el que lee
 * la sube y despierta a todos tras cada tanda de tramas, o cuando la conexión muere.
 *
 * Límites (robustez): tramas de hasta 16 KB (lo que anunciamos), bloque de cabeceras de hasta
 * 64 KB (HEADERS + CONTINUATION), tabla HPACK de 4 KB, cabecera sintetizada de hasta 64 KB,
 * ventana de 256 KB por flujo (lo que se puede acumular sin leer) y 16 flujos por conexión. */
#include "h2.h"

/* ------------------------------------------------------------ constantes del protocolo */

enum { T_DATA = 0, T_HEADERS, T_PRIORITY, T_RST, T_SETTINGS, T_PUSH, T_PING, T_GOAWAY, T_WINDOW, T_CONT };
#define F_END_STREAM  0x01
#define F_ACK         0x01
#define F_END_HEADERS 0x04
#define F_PADDED      0x08
#define F_PRIORITY    0x20

enum { E_NO_ERROR = 0, E_PROTOCOL, E_INTERNAL, E_FLOW, E_SETTINGS_TIMEOUT, E_STREAM_CLOSED, E_FRAME_SIZE,
       E_REFUSED, E_CANCEL, E_COMPRESSION, E_CONNECT, E_CALM, E_INADEQUATE_SECURITY, E_HTTP_1_1 };

#define S_HEADER_TABLE_SIZE 1
#define S_ENABLE_PUSH       2
#define S_MAX_CONCURRENT    3
#define S_INITIAL_WINDOW    4
#define S_MAX_FRAME         5
#define S_MAX_HEADER_LIST   6

#define H2_QUADRO_MAX   16384               /* SETTINGS_MAX_FRAME_SIZE: el de serie */
#define H2_BLOCO_MAX    (64 * 1024)         /* bloque de cabeceras juntado */
#define H2_CAB_MAX      (64 * 1024)         /* la cabecera HTTP/1.1 que se sintetiza */
#define H2_JANELA       (256 * 1024)        /* SETTINGS_INITIAL_WINDOW_SIZE nuestra */
#define H2_JANELA_CON   (4 * 1024 * 1024)   /* la ventana de la conexión */
#define H2_FLUXOS_MAX   16                  /* flujos a la vez por conexión (nuestro tope) */
#define H2_POOL         16                  /* servidores recordados */
#define H2_OCIOSA_MS    30000               /* una conexión sin flujos tanto tiempo se cierra */
#define H2_SO_H1_MS     (10 * 60 * 1000)    /* tras un error de protocolo, solo HTTP/1.1 */
#define H2_ESPERA_MS    50                  /* sondeo del que lee / sueño del que espera */
#define H2_PRAZO_PADRAO 60000
#define PEDIDO_H2_MAX   (24 * 1024)         /* el bloque HPACK de una petición */

/* ------------------------------------------------------------ estructuras */

struct h2_fluxo {
    struct h2_fluxo *prox;
    uint32_t id;
    bool     idempotente;
    bool     enviado_fim;        /* mandamos END_STREAM */
    bool     cab_ok;             /* llegaron las cabeceras finales */
    bool     fim;                /* llegó END_STREAM */
    bool     repetir;            /* falló sin que el servidor lo procesara: se puede repetir por HTTP/1.1 */
    int      erro;               /* != 0: código de RST_STREAM / error de la conexión (+1000 si es local) */
    char    *cab; int ncab, pos_cab;
    uint8_t *dados; int ndados, ini, cap;   /* recibido y no leído: dados[ini..ndados) */
    int32_t  jan_env;            /* ventana de envío del flujo */
    uint32_t rec_sem_aviso;      /* leído por quien pide y no anunciado con WINDOW_UPDATE */
    unsigned ult;                /* tempo_ms() de la última novedad */
};

struct h2_con {
    char     host[128];
    int      porta;
    conexao_t cn;
    mutex_t  lei, esc, est;
    volatile uint32_t versao;    /* sube con cada novedad (futex) */
    int      refs;               /* vías que la usan (con el cerrojo del pool) */
    bool     no_pool;            /* la entrada del pool ya no la apunta (al llegar a 0 refs, se cierra) */
    volatile bool morta;         /* error de conexión, GOAWAY enviado o recibido con error, o fin */
    volatile bool goaway;        /* recibido: no se abren flujos nuevos */
    uint32_t goaway_ult;
    uint32_t prox_id;            /* (esc) */
    uint32_t p_max_conc, p_janela_ini, p_max_quadro;   /* lo que pide el servidor (esc) */
    int64_t  jan_env;            /* ventana de envío de la conexión (esc) */
    uint32_t rec_sem_aviso;      /* recibido en la conexión y no anunciado (lei) */
    int      nfluxos;            /* (est) */
    h2_fluxo_t *fluxos;          /* (est) */
    unsigned ult_uso;
    /* del que lee */
    hpack_dec_t dec;
    uint8_t  hq[9];
    uint8_t  quadro[H2_QUADRO_MAX + 16];
    uint8_t *bloco; int nbloco; uint32_t bloco_id; uint8_t bloco_flags;
    uint32_t quadros;
};

enum { PE_LIVRE = 0, PE_CONECTANDO, PE_H2, PE_SO_H1 };
typedef struct {
    char     host[128];
    int      porta;
    int      estado;
    h2_con_t *c;
    unsigned desde;              /* PE_SO_H1: desde cuándo; PE_CONECTANDO: desde cuándo */
    unsigned uso;
} pool_ent_t;

static pool_ent_t pool[H2_POOL];
static mutex_t pool_trava = MUTEX_INICIAL;
static volatile uint32_t pool_versao;
static h2_estat_t estat;

/* ------------------------------------------------------------ utilidades */

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

static void cabeca(uint8_t *q, uint32_t n, int tipo, int flags, uint32_t id)
{
    q[0] = (uint8_t)(n >> 16); q[1] = (uint8_t)(n >> 8); q[2] = (uint8_t)n;
    q[3] = (uint8_t)tipo; q[4] = (uint8_t)flags;
    put32(q + 5, id & 0x7FFFFFFFu);
}

static void avisar(h2_con_t *c)
{
    atomico_inc32(&c->versao);
    futex_acordar(&c->versao, 1000);
}

static void pool_avisar(void)
{
    atomico_inc32(&pool_versao);
    futex_acordar(&pool_versao, 1000);
}

static const char *erro_nome(uint32_t e)
{
    static const char *const n[] = { "NO_ERROR", "PROTOCOL_ERROR", "INTERNAL_ERROR", "FLOW_CONTROL_ERROR", "SETTINGS_TIMEOUT",
                                     "STREAM_CLOSED", "FRAME_SIZE_ERROR", "REFUSED_STREAM", "CANCEL", "COMPRESSION_ERROR",
                                     "CONNECT_ERROR", "ENHANCE_YOUR_CALM", "INADEQUATE_SECURITY", "HTTP_1_1_REQUIRED" };
    return e < sizeof n / sizeof n[0] ? n[e] : "desconocido";
}

/* Escribe una trama entera (con «esc» tomado). */
static int escrever_quadro_sem_trava(h2_con_t *c, int tipo, int flags, uint32_t id, const void *d, uint32_t n)
{
    uint8_t q[9];
    if (c->morta && tipo != T_GOAWAY) return -1;
    cabeca(q, n, tipo, flags, id);
    if (n <= 512) {   /* las pequeñas, en un solo registro TLS */
        uint8_t b[9 + 512];
        memcpy(b, q, 9);
        if (n) memcpy(b + 9, d, n);
        return conexao_escrever(&c->cn, b, 9 + n) < 0 ? -1 : 0;
    }
    if (conexao_escrever(&c->cn, q, 9) < 0) return -1;
    return conexao_escrever(&c->cn, d, n) < 0 ? -1 : 0;
}

static int escrever_quadro(h2_con_t *c, int tipo, int flags, uint32_t id, const void *d, uint32_t n)
{
    mutex_tomar(&c->esc);
    int r = escrever_quadro_sem_trava(c, tipo, flags, id, d, n);
    mutex_largar(&c->esc);
    return r;
}

static void mandar_rst(h2_con_t *c, uint32_t id, uint32_t codigo)
{
    uint8_t b[4];
    put32(b, codigo);
    escrever_quadro(c, T_RST, 0, id, b, 4);
}

static void mandar_janela(h2_con_t *c, uint32_t id, uint32_t inc)
{
    uint8_t b[4];
    put32(b, inc & 0x7FFFFFFFu);
    escrever_quadro(c, T_WINDOW, 0, id, b, 4);
}

static void pool_so_h1(const char *host, int porta)
{
    mutex_tomar(&pool_trava);
    for (int i = 0; i < H2_POOL; i++) {
        pool_ent_t *p = &pool[i];
        if (p->estado == PE_LIVRE || p->porta != porta || compara_texto(p->host, host)) continue;
        if (p->c) p->c->no_pool = true;
        p->c = NULL;
        p->estado = PE_SO_H1;
        p->desde = tempo_ms();
    }
    mutex_largar(&pool_trava);
    pool_avisar();
}

/* Saca la conexión del pool (no se abren más flujos en ella). */
static void pool_soltar(h2_con_t *c)
{
    mutex_tomar(&pool_trava);
    for (int i = 0; i < H2_POOL; i++) if (pool[i].c == c) { pool[i].c = NULL; pool[i].estado = PE_LIVRE; }
    c->no_pool = true;
    mutex_largar(&pool_trava);
    pool_avisar();
}

/* La conexión muere: GOAWAY (si es culpa del otro lado o nuestra y aún se puede), todos los flujos
 * con error; los que no tenían respuesta se pueden repetir si el método es idempotente. «so_h1»:
 * fue un error de protocolo: el servidor queda como «solo HTTP/1.1» un rato. */
static void con_falhar(h2_con_t *c, uint32_t codigo, bool mandar, bool so_h1, const char *motivo)
{
    if (c->morta) return;
    if (mandar) {
        uint8_t b[8];
        put32(b, 0);   /* último flujo del servidor que procesamos: ninguno (no aceptamos flujos suyos) */
        put32(b + 4, codigo);
        mutex_tomar(&c->esc);
        escrever_quadro_sem_trava(c, T_GOAWAY, 0, 0, b, 8);
        mutex_largar(&c->esc);
    }
    c->morta = true;
    mutex_tomar(&c->est);
    for (h2_fluxo_t *f = c->fluxos; f; f = f->prox) {
        if (f->fim || f->erro) continue;
        f->erro = 1000 + (int)codigo;
        if (!f->cab_ok && f->idempotente) f->repetir = true;
    }
    mutex_largar(&c->est);
    if (so_h1) {
        atomico_inc32(&estat.erros_protocolo);
        pool_so_h1(c->host, c->porta);
    } else pool_soltar(c);
    registrar("h2: %s:%d: la conexión HTTP/2 termina (%s%s%s)\n", c->host, c->porta, erro_nome(codigo),
              motivo ? ": " : "", motivo ? motivo : "");
    avisar(c);
}

static h2_fluxo_t *achar_fluxo(h2_con_t *c, uint32_t id)
{
    for (h2_fluxo_t *f = c->fluxos; f; f = f->prox) if (f->id == id) return f;
    return NULL;
}

/* ------------------------------------------------------------ las cabeceras de la respuesta */

typedef struct {
    char *t; int n, cap;
    int  status;
    bool regulares;       /* ya vino una cabecera normal (las seudo van antes) */
    bool mal;
    bool demasiado;
} sint_t;

static bool sint_por(sint_t *s, const char *d, unsigned n)
{
    if (s->n + (int)n + 1 > s->cap) {
        int nc = s->cap ? s->cap * 2 : 1024;
        while (nc < s->n + (int)n + 1) nc *= 2;
        if (nc > H2_CAB_MAX) { s->demasiado = true; return false; }
        char *q = realoca(s->t, (size_t)nc);
        if (!q) { s->demasiado = true; return false; }
        s->t = q; s->cap = nc;
    }
    memcpy(s->t + s->n, d, n);
    s->n += (int)n;
    s->t[s->n] = 0;
    return true;
}

static int sint_cb(void *ctx, const char *nome, unsigned nn, const char *valor, unsigned nv)
{
    sint_t *s = ctx;
    if (!s || s->mal || s->demasiado) return 0;   /* se sigue descodificando (la tabla tiene que quedar al día) */
    int v = h2_cabecalho_valido(nome, nn, valor, nv);
    if (v < 0) { s->mal = true; return 0; }
    if (v == 1) {
        if (s->regulares || nn != 7 || memcmp(nome, ":status", 7) || s->status || nv != 3) { s->mal = true; return 0; }
        int st = 0;
        for (int i = 0; i < 3; i++) { if (valor[i] < '0' || valor[i] > '9') { s->mal = true; return 0; } st = st * 10 + valor[i] - '0'; }
        if (st < 100) { s->mal = true; return 0; }
        s->status = st;
        return 0;
    }
    s->regulares = true;
    while (nv && (valor[0] == ' ' || valor[0] == '\t')) { valor++; nv--; }
    while (nv && (valor[nv - 1] == ' ' || valor[nv - 1] == '\t')) nv--;
    if (!sint_por(s, nome, nn) || !sint_por(s, ": ", 2) || !sint_por(s, valor, nv)) return 0;
    sint_por(s, "\r\n", 2);
    return 0;
}

/* ------------------------------------------------------------ el que lee: reparte las tramas */

/* Error de un flujo (por su número: el puntero puede haberlo soltado ya su dueño). */
static void fluxo_erro(h2_con_t *c, uint32_t id, uint32_t codigo, bool mandar)
{
    mutex_tomar(&c->est);
    h2_fluxo_t *f = achar_fluxo(c, id);
    if (f && !f->erro && !f->fim) {
        f->erro = (int)codigo + (mandar ? 1000 : 0);
        if (!f->cab_ok && f->idempotente) f->repetir = true;
    }
    mutex_largar(&c->est);
    if (mandar) mandar_rst(c, id, codigo);
}

/* Un bloque de cabeceras completo. Siempre se descodifica (la tabla dinámica), aunque el flujo ya no exista. */
static void bloco_completo(h2_con_t *c, uint32_t id, const uint8_t *b, int n, bool fim_fluxo)
{
    sint_t s;
    memset(&s, 0, sizeof s);
    int r = hpack_descodificar(&c->dec, b, (unsigned)n, sint_cb, &s);
    if (r < 0) {
        libera(s.t);
        con_falhar(c, E_COMPRESSION, true, true, "HPACK");
        return;
    }
    mutex_tomar(&c->est);
    h2_fluxo_t *f = achar_fluxo(c, id);
    if (!f || f->erro || f->fim) { mutex_largar(&c->est); libera(s.t); return; }
    if (f->cab_ok) {   /* trailers: se descartan; tienen que cerrar el flujo */
        bool ok = fim_fluxo && !s.status;
        if (ok) { f->fim = true; f->ult = tempo_ms(); }
        mutex_largar(&c->est);
        libera(s.t);
        if (!ok) fluxo_erro(c, id, E_PROTOCOL, true);
        return;
    }
    if (s.mal || s.demasiado || !s.status) {
        mutex_largar(&c->est);
        libera(s.t);
        registrar("h2: %s:%d: flujo %u: cabeceras mal formadas\n", c->host, c->porta, id);
        fluxo_erro(c, id, E_PROTOCOL, true);
        return;
    }
    if (s.status < 200) {   /* informativa (100, 103): viene otra */
        mutex_largar(&c->est);
        libera(s.t);
        if (fim_fluxo) fluxo_erro(c, id, E_PROTOCOL, true);
        return;
    }
    /* la cabecera en HTTP/1.1, para http_ler_cabecalho_de */
    char linha[32];
    formatar_texto(linha, sizeof linha, "HTTP/2 %d\r\n", s.status);
    int nl = (int)tam_texto(linha);
    char *t = aloca((size_t)(nl + s.n + 3));
    if (!t) { mutex_largar(&c->est); libera(s.t); fluxo_erro(c, id, E_INTERNAL, true); return; }
    memcpy(t, linha, (size_t)nl);
    if (s.n) memcpy(t + nl, s.t, (size_t)s.n);
    memcpy(t + nl + s.n, "\r\n", 3);
    libera(s.t);
    f->cab = t;
    f->ncab = nl + s.n + 2;
    f->pos_cab = 0;
    f->cab_ok = true;
    if (fim_fluxo) f->fim = true;
    f->ult = tempo_ms();
    mutex_largar(&c->est);
}

static void processar_dados(h2_con_t *c, uint32_t id, uint8_t flags, const uint8_t *p, uint32_t n, uint32_t total)
{
    /* la ventana de la conexión cuenta la trama entera (con el relleno) */
    c->rec_sem_aviso += total;
    /* el aviso de la conexión no espera al que escribe: si «esc» está ocupado (una escritura que no
     * avanza porque el otro lado espera a que leamos), se manda en otra trama (la ventana es de 4 MB) */
    if (c->rec_sem_aviso >= H2_JANELA_CON / 4 && mutex_tentar(&c->esc)) {
        uint8_t b[4];
        put32(b, c->rec_sem_aviso);
        if (escrever_quadro_sem_trava(c, T_WINDOW, 0, 0, b, 4) == 0) c->rec_sem_aviso = 0;
        mutex_largar(&c->esc);
    }
    mutex_tomar(&c->est);
    h2_fluxo_t *f = achar_fluxo(c, id);
    if (!f || f->erro || f->fim) {
        mutex_largar(&c->est);
        return;   /* un flujo que ya abandonamos: lo que quedaba en camino se tira */
    }
    if (!f->cab_ok) { mutex_largar(&c->est); fluxo_erro(c, id, E_PROTOCOL, true); return; }
    int pend = f->ndados - f->ini;
    if (pend + (int)n > H2_JANELA + H2_QUADRO_MAX) {   /* más de lo que le dejamos mandar */
        mutex_largar(&c->est);
        fluxo_erro(c, id, E_FLOW, true);
        return;
    }
    if (f->ini > 0 && f->ndados + (int)n > f->cap) {   /* compacta */
        memmove(f->dados, f->dados + f->ini, (size_t)pend);
        f->ndados = pend;
        f->ini = 0;
    }
    if (f->ndados + (int)n > f->cap) {
        int nc = f->cap ? f->cap : 16384;
        while (nc < f->ndados + (int)n) nc *= 2;
        uint8_t *q = realoca(f->dados, (size_t)nc);
        if (!q) { mutex_largar(&c->est); fluxo_erro(c, id, E_INTERNAL, true); return; }
        f->dados = q;
        f->cap = nc;
    }
    if (n) memcpy(f->dados + f->ndados, p, n);
    f->ndados += (int)n;
    f->rec_sem_aviso += total - n;   /* el relleno no lo lee nadie: se devuelve con lo leído */
    if (flags & F_END_STREAM) f->fim = true;
    f->ult = tempo_ms();
    mutex_largar(&c->est);
}

static void processar_settings(h2_con_t *c, uint8_t flags, const uint8_t *p, uint32_t n)
{
    if (flags & F_ACK) {
        if (n) con_falhar(c, E_FRAME_SIZE, true, true, "SETTINGS ACK con datos");
        return;
    }
    if (n % 6) { con_falhar(c, E_FRAME_SIZE, true, true, "SETTINGS de tamaño raro"); return; }
    mutex_tomar(&c->esc);
    for (uint32_t i = 0; i < n; i += 6) {
        unsigned id = (unsigned)(p[i] << 8 | p[i + 1]);
        uint32_t v = be32(p + i + 2);
        switch (id) {
        case S_ENABLE_PUSH:
            if (v > 1) { mutex_largar(&c->esc); con_falhar(c, E_PROTOCOL, true, true, "ENABLE_PUSH"); return; }
            break;
        case S_MAX_CONCURRENT: c->p_max_conc = v; break;
        case S_INITIAL_WINDOW: {
            if (v > 0x7FFFFFFFu) { mutex_largar(&c->esc); con_falhar(c, E_FLOW, true, true, "INITIAL_WINDOW_SIZE"); return; }
            int64_t delta = (int64_t)v - (int64_t)c->p_janela_ini;
            c->p_janela_ini = v;
            mutex_tomar(&c->est);
            for (h2_fluxo_t *f = c->fluxos; f; f = f->prox) {
                int64_t nj = (int64_t)f->jan_env + delta;
                f->jan_env = nj > 0x7FFFFFFF ? 0x7FFFFFFF : (int32_t)nj;
            }
            mutex_largar(&c->est);
            break;
        }
        case S_MAX_FRAME:
            if (v < 16384 || v > 16777215) { mutex_largar(&c->esc); con_falhar(c, E_PROTOCOL, true, true, "MAX_FRAME_SIZE"); return; }
            c->p_max_quadro = v;
            break;
        default: break;   /* HEADER_TABLE_SIZE: nuestro codificador no usa la tabla; lo desconocido se ignora */
        }
    }
    escrever_quadro_sem_trava(c, T_SETTINGS, F_ACK, 0, NULL, 0);
    mutex_largar(&c->esc);
}

/* Lee exactamente n bytes de la conexión. */
static int ler_exato(h2_con_t *c, uint8_t *b, uint32_t n)
{
    while (n) {
        int r = conexao_ler(&c->cn, b, n);
        if (r <= 0) {
            if (r < 0) registrar("h2: %s:%d: error al leer: %s\n", c->host, c->porta, c->cn.tls ? tls_erro(c->cn.tls) : "?");
            return r < 0 ? r : -1;
        }
        b += r;
        n -= (uint32_t)r;
    }
    return 0;
}

/* Lee una trama y la reparte. Con «lei» tomado. -> 0, o < 0 si la conexión murió. */
static int ler_um_quadro(h2_con_t *c)
{
    if (ler_exato(c, c->hq, 9) < 0) { con_falhar(c, E_NO_ERROR, false, false, "conexión cerrada"); return -1; }
    uint32_t n = (uint32_t)c->hq[0] << 16 | (uint32_t)c->hq[1] << 8 | c->hq[2];
    int tipo = c->hq[3];
    uint8_t flags = c->hq[4];
    uint32_t id = be32(c->hq + 5) & 0x7FFFFFFFu;
    if (n > H2_QUADRO_MAX) { con_falhar(c, E_FRAME_SIZE, true, true, "trama demasiado grande"); return -1; }
    if (n && ler_exato(c, c->quadro, n) < 0) { con_falhar(c, E_NO_ERROR, false, false, "conexión cortada en medio de una trama"); return -1; }
    c->quadros++;
    atomico_inc32(&estat.quadros);
    const uint8_t *p = c->quadro;
    /* CONTINUATION pendiente: solo puede venir otra CONTINUATION del mismo flujo */
    if (c->bloco_id && (tipo != T_CONT || id != c->bloco_id)) { con_falhar(c, E_PROTOCOL, true, true, "se esperaba CONTINUATION"); return -1; }
    switch (tipo) {
    case T_DATA:
    case T_HEADERS: {
        if (!id) { con_falhar(c, E_PROTOCOL, true, true, "DATA/HEADERS en el flujo 0"); return -1; }
        uint32_t ini = 0, fim = n;
        if (flags & F_PADDED) {
            if (n < 1 || p[0] >= n) { con_falhar(c, E_PROTOCOL, true, true, "relleno"); return -1; }
            ini = 1;
            fim = n - p[0];
        }
        if (tipo == T_DATA) { processar_dados(c, id, flags, p + ini, fim - ini, n); break; }
        if (flags & F_PRIORITY) {
            if (fim - ini < 5) { con_falhar(c, E_PROTOCOL, true, true, "HEADERS con prioridad corta"); return -1; }
            ini += 5;
        }
        if ((id & 1) == 0) { con_falhar(c, E_PROTOCOL, true, true, "HEADERS en un flujo par"); return -1; }
        if (flags & F_END_HEADERS) { bloco_completo(c, id, p + ini, (int)(fim - ini), (flags & F_END_STREAM) != 0); break; }
        c->nbloco = 0;
        if (!c->bloco) c->bloco = aloca(H2_BLOCO_MAX);
        if (!c->bloco) { con_falhar(c, E_INTERNAL, true, false, "sin memoria"); return -1; }
        memcpy(c->bloco, p + ini, fim - ini);
        c->nbloco = (int)(fim - ini);
        c->bloco_id = id;
        c->bloco_flags = flags;
        break;
    }
    case T_CONT:
        if (!c->bloco_id || id != c->bloco_id) { con_falhar(c, E_PROTOCOL, true, true, "CONTINUATION suelta"); return -1; }
        if (c->nbloco + (int)n > H2_BLOCO_MAX) { con_falhar(c, E_CALM, true, true, "bloque de cabeceras de más de 64 KB"); return -1; }
        memcpy(c->bloco + c->nbloco, p, n);
        c->nbloco += (int)n;
        if (flags & F_END_HEADERS) {
            uint32_t bid = c->bloco_id;
            c->bloco_id = 0;
            bloco_completo(c, bid, c->bloco, c->nbloco, (c->bloco_flags & F_END_STREAM) != 0);
        }
        break;
    case T_PRIORITY:
        if (!id) { con_falhar(c, E_PROTOCOL, true, true, "PRIORITY en el flujo 0"); return -1; }
        break;   /* prioridades: se ignoran */
    case T_RST: {
        if (!id || n != 4) { con_falhar(c, n != 4 ? E_FRAME_SIZE : E_PROTOCOL, true, true, "RST_STREAM"); return -1; }
        uint32_t cod = be32(p);
        mutex_tomar(&c->est);
        h2_fluxo_t *f = achar_fluxo(c, id);
        if (f && !f->erro && !(f->fim && cod == E_NO_ERROR)) {
            if (!f->fim) {
                f->erro = (int)cod ? (int)cod : 2000;   /* RST NO_ERROR antes del final: respuesta cortada */
                if (cod == E_REFUSED || (!f->cab_ok && f->idempotente)) f->repetir = true;
                if (cod == E_HTTP_1_1) f->repetir = true;
            }
        }
        mutex_largar(&c->est);
        if (cod == E_HTTP_1_1) pool_so_h1(c->host, c->porta);
        break;
    }
    case T_SETTINGS:
        if (id) { con_falhar(c, E_PROTOCOL, true, true, "SETTINGS en un flujo"); return -1; }
        processar_settings(c, flags, p, n);
        break;
    case T_PUSH:
        con_falhar(c, E_PROTOCOL, true, true, "PUSH_PROMISE con el push desactivado");
        return -1;
    case T_PING:
        if (id || n != 8) { con_falhar(c, n != 8 ? E_FRAME_SIZE : E_PROTOCOL, true, true, "PING"); return -1; }
        if (!(flags & F_ACK)) escrever_quadro(c, T_PING, F_ACK, 0, p, 8);
        break;
    case T_GOAWAY: {
        if (id || n < 8) { con_falhar(c, E_PROTOCOL, true, true, "GOAWAY"); return -1; }
        uint32_t ult = be32(p) & 0x7FFFFFFFu, cod = be32(p + 4);
        c->goaway = true;
        c->goaway_ult = ult;
        atomico_inc32(&estat.goaway);
        mutex_tomar(&c->est);
        for (h2_fluxo_t *f = c->fluxos; f; f = f->prox)
            if (f->id > ult && !f->erro && !f->fim) { f->erro = (int)E_REFUSED; f->repetir = true; }   /* no se procesaron */
        mutex_largar(&c->est);
        registrar("h2: %s:%d: GOAWAY %s (último flujo %u)\n", c->host, c->porta, erro_nome(cod), ult);
        if (cod != E_NO_ERROR) { con_falhar(c, cod, false, cod != E_INTERNAL, "GOAWAY del servidor"); return -1; }
        pool_soltar(c);
        break;
    }
    case T_WINDOW: {
        if (n != 4) { con_falhar(c, E_FRAME_SIZE, true, true, "WINDOW_UPDATE"); return -1; }
        uint32_t inc = be32(p) & 0x7FFFFFFFu;
        if (!id) {
            if (!inc) { con_falhar(c, E_PROTOCOL, true, true, "WINDOW_UPDATE de 0"); return -1; }
            mutex_tomar(&c->esc);
            c->jan_env += inc;
            bool demais = c->jan_env > 0x7FFFFFFF;
            mutex_largar(&c->esc);
            if (demais) { con_falhar(c, E_FLOW, true, true, "ventana de la conexión desbordada"); return -1; }
        } else {
            mutex_tomar(&c->esc);
            mutex_tomar(&c->est);
            h2_fluxo_t *f = achar_fluxo(c, id);
            bool mal = false;
            if (f) {
                int64_t nj = (int64_t)f->jan_env + inc;
                if (!inc || nj > 0x7FFFFFFF) mal = true;
                else f->jan_env = (int32_t)nj;
            }
            mutex_largar(&c->est);
            mutex_largar(&c->esc);
            if (mal) fluxo_erro(c, id, inc ? E_FLOW : E_PROTOCOL, true);
        }
        break;
    }
    default:
        break;   /* tipos desconocidos: se ignoran (RFC 9113, 4.1) */
    }
    return c->morta ? -1 : 0;
}

/* Un turno: si nadie lee, este hilo lee lo que haya (esperando como mucho «ms»); si otro lee,
 * duerme hasta que cambie algo. «visto» = versao leída ANTES de mirar la condición. */
static void bombear(h2_con_t *c, uint32_t visto, unsigned ms)
{
    if (c->morta) return;
    if (!mutex_tentar(&c->lei)) {
        if (ms) futex_esperar(&c->versao, visto, ms);   /* 0 en el futex sería «sin plazo» */
        return;
    }
    bool algo = false;
    for (int vez = 0; vez < 32 && !c->morta; vez++) {
        if (!c->cn.tls || tls_pendente(c->cn.tls) == 0) {
            sondagem_t s = { c->cn.fd, SONDA_LER, 0 };
            int r = sondar(&s, 1, vez ? 0 : (int)ms);
            if (r <= 0 || !(s.prontos & (SONDA_LER | SONDA_FECHADO | SONDA_ERRO))) break;
        }
        algo = true;
        if (ler_um_quadro(c) < 0) break;
    }
    mutex_largar(&c->lei);
    if (algo || c->morta) avisar(c);
}

/* ------------------------------------------------------------ abrir y cerrar conexiones */

static void con_destruir(h2_con_t *c)
{
    if (!c) return;
    if (!c->morta) {   /* cierre ordenado: GOAWAY NO_ERROR */
        uint8_t b[8];
        put32(b, 0);
        put32(b + 4, E_NO_ERROR);
        escrever_quadro(c, T_GOAWAY, 0, 0, b, 8);
    }
    conexao_fechar(&c->cn);
    h2_fluxo_t *f = c->fluxos;
    while (f) { h2_fluxo_t *n = f->prox; libera(f->cab); libera(f->dados); libera(f); f = n; }
    libera(c->bloco);
    libera(c);
}

/* El preámbulo, nuestros SETTINGS y la ventana grande de la conexión. */
static h2_con_t *con_criar(conexao_t *cn, const url_t *u)
{
    h2_con_t *c = aloca_zerado(sizeof *c);
    if (!c) return NULL;
    copia_texto(c->host, u->host, sizeof c->host);
    c->porta = u->porta;
    c->cn = *cn;
    c->prox_id = 1;
    c->p_max_conc = 100;
    c->p_janela_ini = 65535;
    c->p_max_quadro = 16384;
    c->jan_env = 65535;
    c->ult_uso = tempo_ms();
    hpack_dec_iniciar(&c->dec, HPACK_TABELA_MAX);
    uint8_t b[24 + 9 + 18 + 9 + 4];
    int k = 0;
    memcpy(b, "PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n", 24);
    k = 24;
    cabeca(b + k, 18, T_SETTINGS, 0, 0);
    k += 9;
    static const struct { uint16_t id; uint32_t v; } s[3] = {
        { S_ENABLE_PUSH, 0 }, { S_INITIAL_WINDOW, H2_JANELA }, { S_MAX_HEADER_LIST, H2_CAB_MAX } };
    for (int i = 0; i < 3; i++) { b[k] = (uint8_t)(s[i].id >> 8); b[k + 1] = (uint8_t)s[i].id; put32(b + k + 2, s[i].v); k += 6; }
    cabeca(b + k, 4, T_WINDOW, 0, 0);
    k += 9;
    put32(b + k, H2_JANELA_CON - 65535);
    k += 4;
    tempo_limite(c->cn.fd, 30000);   /* una trama a medias no deja colgado al que lee */
    if (conexao_escrever(&c->cn, b, (unsigned)k) < 0) { conexao_fechar(&c->cn); libera(c); return NULL; }
    atomico_inc32(&estat.conexoes);
    registrar("h2: %s:%d: conexión HTTP/2 (ALPN h2)\n", c->host, c->porta);
    return c;
}

static void con_largar(h2_con_t *c)
{
    bool destruir = false;
    mutex_tomar(&pool_trava);
    c->refs--;
    c->ult_uso = tempo_ms();
    if (c->refs <= 0 && (c->no_pool || c->morta)) {
        destruir = true;
        for (int i = 0; i < H2_POOL; i++) if (pool[i].c == c) { pool[i].c = NULL; pool[i].estado = PE_LIVRE; }
    }
    mutex_largar(&pool_trava);
    if (destruir) con_destruir(c);
}

/* Cierra las conexiones sin uso desde hace mucho y olvida los «solo HTTP/1.1» caducados. */
static void pool_varrer(void)
{
    h2_con_t *fechar[H2_POOL];
    int nf = 0;
    unsigned agora = tempo_ms();
    mutex_tomar(&pool_trava);
    for (int i = 0; i < H2_POOL; i++) {
        pool_ent_t *p = &pool[i];
        if (p->estado == PE_SO_H1 && agora - p->desde > H2_SO_H1_MS) p->estado = PE_LIVRE;
        if (p->estado == PE_H2 && p->c && p->c->refs == 0 && (p->c->morta || agora - p->c->ult_uso > H2_OCIOSA_MS)) {
            fechar[nf++] = p->c;
            p->c = NULL;
            p->estado = PE_LIVRE;
        }
    }
    mutex_largar(&pool_trava);
    for (int i = 0; i < nf; i++) con_destruir(fechar[i]);
}

static pool_ent_t *pool_achar(const char *host, int porta)
{
    for (int i = 0; i < H2_POOL; i++)
        if (pool[i].estado != PE_LIVRE && pool[i].porta == porta && !compara_texto(pool[i].host, host)) return &pool[i];
    return NULL;
}

static pool_ent_t *pool_novo(const char *host, int porta)
{
    pool_ent_t *livre = NULL, *velho = NULL;
    for (int i = 0; i < H2_POOL; i++) {
        pool_ent_t *p = &pool[i];
        if (p->estado == PE_LIVRE) { livre = p; break; }
        if (p->estado == PE_SO_H1 && (!velho || p->uso < velho->uso)) velho = p;
    }
    pool_ent_t *p = livre ? livre : velho;   /* sin sitio: se olvida un «solo HTTP/1.1» antiguo */
    if (!p) return NULL;
    memset(p, 0, sizeof *p);
    copia_texto(p->host, host, sizeof p->host);
    p->porta = porta;
    return p;
}

/* ------------------------------------------------------------ la vía */

static int abrir_h1(via_t *v, const char *alpn)
{
    tls_config_t k = v->cfg;
    k.alpn = alpn;
    int r = conexao_abrir(&v->cn, &v->u, &k);
    if (r < 0) { copia_texto(v->erro, v->cn.erro, sizeof v->erro); return r; }
    v->proto = 1;
    if (v->prazo_ms) tempo_limite(v->cn.fd, v->prazo_ms);
    return 0;
}

int via_abrir(via_t *v, const url_t *u, const tls_config_t *cfg, bool h2, volatile uint32_t *cancela, unsigned prazo_ms)
{
    memset(v, 0, sizeof *v);
    v->cn.fd = -1;
    v->u = *u;
    v->cfg = *cfg;
    v->cancela = cancela;
    v->prazo_ms = prazo_ms;
    if (!u->https || !h2) return abrir_h1(v, "http/1.1");
    pool_varrer();
    unsigned t0 = tempo_ms();
    for (;;) {
        if (cancela && *cancela) { copia_texto(v->erro, "cancelado", sizeof v->erro); return ERRO_INVALIDO; }
        uint32_t visto = pool_versao;
        mutex_tomar(&pool_trava);
        pool_ent_t *p = pool_achar(u->host, u->porta);
        if (p) p->uso = tempo_ms();
        if (p && p->estado == PE_SO_H1) { mutex_largar(&pool_trava); return abrir_h1(v, "http/1.1"); }
        if (p && p->estado == PE_H2 && p->c && !p->c->morta && !p->c->goaway) {
            h2_con_t *c = p->c;
            c->refs++;
            bool ociosa = tempo_ms() - c->ult_uso > 1000;
            mutex_largar(&pool_trava);
            if (ociosa) bombear(c, c->versao, 0);   /* lo que mandó mientras nadie leía (GOAWAY, cierre, PING) */
            if (c->morta || c->goaway) { con_largar(c); continue; }
            v->h2 = c;
            v->proto = 2;
            return 0;
        }
        if (p && p->estado == PE_CONECTANDO && tempo_ms() - t0 < 25000) {   /* otro hilo está conectando: se espera */
            mutex_largar(&pool_trava);
            futex_esperar(&pool_versao, visto, H2_ESPERA_MS);
            continue;
        }
        if (!p) p = pool_novo(u->host, u->porta);
        if (!p) { mutex_largar(&pool_trava); return abrir_h1(v, "http/1.1"); }   /* sin sitio en el pool: como siempre */
        if (p->c) {   /* una conexión que ya no vale (no debería quedar apuntada): fuera del pool */
            h2_con_t *vieja = p->c;
            vieja->no_pool = true;
            p->c = NULL;
            if (vieja->refs <= 0) { p->estado = PE_LIVRE; mutex_largar(&pool_trava); con_destruir(vieja); continue; }
        }
        p->estado = PE_CONECTANDO;
        p->c = NULL;
        p->desde = tempo_ms();
        mutex_largar(&pool_trava);
        break;
    }
    /* este hilo conecta ofreciendo h2 */
    tls_config_t k = v->cfg;
    k.alpn = "h2,http/1.1";
    int r = conexao_abrir(&v->cn, u, &k);
    bool eh_h2 = r >= 0 && v->cn.tls && !compara_texto(tls_alpn(v->cn.tls), "h2");
    h2_con_t *c = NULL;
    if (eh_h2) {
        c = con_criar(&v->cn, u);
        if (!c) { r = -1; copia_texto(v->erro, "no se pudo empezar HTTP/2", sizeof v->erro); }
        memset(&v->cn, 0, sizeof v->cn);
        v->cn.fd = -1;
    }
    mutex_tomar(&pool_trava);
    pool_ent_t *p = NULL;
    for (int i = 0; i < H2_POOL; i++)
        if (pool[i].estado == PE_CONECTANDO && pool[i].porta == u->porta && !compara_texto(pool[i].host, u->host)) p = &pool[i];
    if (p) {
        if (c) { p->estado = PE_H2; p->c = c; c->refs = 1; }
        else if (r >= 0) { p->estado = PE_SO_H1; p->desde = tempo_ms(); }   /* el servidor no sabe HTTP/2 */
        else p->estado = PE_LIVRE;                                          /* no se pudo: que lo intente otro */
    } else if (c) { c->refs = 1; c->no_pool = true; }
    mutex_largar(&pool_trava);
    pool_avisar();
    if (r < 0) {
        if (!v->erro[0]) copia_texto(v->erro, v->cn.erro, sizeof v->erro);
        return r;
    }
    if (c) { v->h2 = c; v->proto = 2; return 0; }
    v->proto = 1;
    if (prazo_ms) tempo_limite(v->cn.fd, prazo_ms);
    return 0;
}

tls_t *via_tls(via_t *v)
{
    if (v->proto == 2 && v->h2) return v->h2->cn.tls;
    return v->cn.tls;
}

const char *via_proto_texto(const via_t *v) { return v->proto == 2 ? "h2" : "h1"; }

static bool metodo_idempotente(const char *m)
{
    return !compara_texto(m, "GET") || !compara_texto(m, "HEAD") || !compara_texto(m, "OPTIONS") ||
           !compara_texto(m, "PUT") || !compara_texto(m, "DELETE") || !compara_texto(m, "TRACE");
}

/* Espera a que el flujo tenga algo (o falle), turnándose para leer. -> true si hay novedad. */
static bool esperar_fluxo(via_t *v, bool (*pronto)(h2_fluxo_t *f))
{
    h2_con_t *c = v->h2;
    h2_fluxo_t *f = v->f;
    unsigned prazo = v->prazo_ms ? v->prazo_ms : H2_PRAZO_PADRAO;
    for (;;) {
        uint32_t visto = c->versao;
        mutex_tomar(&c->est);
        bool ok = pronto(f) || f->erro;
        unsigned ult = f->ult;
        mutex_largar(&c->est);
        if (ok) return true;
        if (c->morta) {   /* murió sin que el flujo se enterara (no debería): error local */
            mutex_tomar(&c->est);
            if (!f->erro && !f->fim) { f->erro = 1000 + E_CANCEL; if (!f->cab_ok && f->idempotente) f->repetir = true; }
            mutex_largar(&c->est);
            return true;
        }
        if (v->cancela && *v->cancela) return false;
        if (tempo_ms() - ult > prazo) {
            copia_texto(v->erro, "el servidor HTTP/2 no contesta", sizeof v->erro);
            return false;
        }
        bombear(c, visto, H2_ESPERA_MS);
    }
}

static bool tem_cab(h2_fluxo_t *f) { return f->cab_ok; }
static bool tem_dados(h2_fluxo_t *f) { return f->ndados > f->ini || f->fim; }
static bool tem_janela_fluxo(h2_fluxo_t *f) { return f->jan_env > 0; }

/* El envío por HTTP/2: HEADERS (+ CONTINUATION) y el cuerpo en DATA según las ventanas. */
static int enviar_h2(via_t *v, const char *pedido, int n, const uint8_t *corpo, int ncorpo)
{
    h2_con_t *c = v->h2;
    char metodo[12];
    uint8_t *bloco = aloca(PEDIDO_H2_MAX);
    if (!bloco) return -1;
    int nb = h2_pedido_de_h1(pedido, n, "https", bloco, PEDIDO_H2_MAX, metodo);
    if (nb < 0) { libera(bloco); return -1; }   /* no cabe en el bloque: por HTTP/1.1 (aún no salió nada) */
    h2_fluxo_t *f = aloca_zerado(sizeof *f);
    if (!f) { libera(bloco); return -1; }
    f->idempotente = metodo_idempotente(metodo);
    f->ult = tempo_ms();
    /* hueco: como mucho H2_FLUXOS_MAX y lo que permita el servidor */
    for (;;) {
        uint32_t visto = c->versao;
        if (c->morta || c->goaway) { libera(bloco); libera(f); return -1; }
        mutex_tomar(&c->esc);
        mutex_tomar(&c->est);
        uint32_t lim = c->p_max_conc < H2_FLUXOS_MAX ? c->p_max_conc : H2_FLUXOS_MAX;
        bool cabe = (uint32_t)c->nfluxos < lim && c->prox_id < 0x7FFFFFF0u;
        if (cabe) {
            f->id = c->prox_id;
            c->prox_id += 2;
            f->jan_env = (int32_t)c->p_janela_ini;
            f->prox = c->fluxos;
            c->fluxos = f;
            c->nfluxos++;
        }
        mutex_largar(&c->est);
        if (cabe) break;
        mutex_largar(&c->esc);
        if (v->cancela && *v->cancela) { libera(bloco); libera(f); return -3; }
        if (tempo_ms() - f->ult > 30000) { libera(bloco); libera(f); return -1; }   /* lleno tanto tiempo: por HTTP/1.1 */
        bombear(c, visto, H2_ESPERA_MS);
    }
    v->f = f;
    /* con «esc» tomado: el número del flujo y su HEADERS salen en orden */
    uint32_t mq = c->p_max_quadro;
    int pos = 0;
    int r = 0;
    bool sem_corpo = ncorpo <= 0;
    do {
        int k = nb - pos > (int)mq ? (int)mq : nb - pos;
        int tipo = pos ? T_CONT : T_HEADERS;
        int fl = (pos + k == nb ? F_END_HEADERS : 0) | (!pos && sem_corpo ? F_END_STREAM : 0);
        r = escrever_quadro_sem_trava(c, tipo, fl, f->id, bloco + pos, (uint32_t)k);
        pos += k;
    } while (r == 0 && pos < nb);
    mutex_largar(&c->esc);
    libera(bloco);
    if (r < 0) {   /* quizá salió algo: quien lee decide (solo se repite si el método es idempotente) */
        con_falhar(c, E_INTERNAL, false, false, "no se pudo escribir");
        return 0;
    }
    atomico_inc32(&estat.fluxos);
    f->enviado_fim = sem_corpo;
    /* el cuerpo */
    int enviado = 0;
    while (enviado < ncorpo) {
        mutex_tomar(&c->esc);
        int64_t w = c->jan_env;
        mutex_tomar(&c->est);
        if (f->jan_env < w) w = f->jan_env;
        bool falhou = f->erro != 0;
        mutex_largar(&c->est);
        if (w > (int64_t)mq) w = mq;
        if (w > ncorpo - enviado) w = ncorpo - enviado;
        if (!falhou && w > 0) {
            bool ult = enviado + (int)w == ncorpo;
            r = escrever_quadro_sem_trava(c, T_DATA, ult ? F_END_STREAM : 0, f->id, corpo + enviado, (uint32_t)w);
            c->jan_env -= w;
            mutex_tomar(&c->est);
            f->jan_env -= (int32_t)w;
            mutex_largar(&c->est);
            enviado += (int)w;
            if (ult) f->enviado_fim = true;
        }
        mutex_largar(&c->esc);
        if (falhou) return 0;   /* quien lee verá el error */
        if (r < 0) { con_falhar(c, E_INTERNAL, false, false, "no se pudo escribir"); return 0; }
        if (w <= 0) {   /* sin ventana: esperar un WINDOW_UPDATE */
            if (!esperar_fluxo(v, tem_janela_fluxo)) return -3;
            mutex_tomar(&c->est);
            falhou = f->erro != 0;
            mutex_largar(&c->est);
            if (falhou) return 0;
            if (c->jan_env <= 0) {   /* la de la conexión: un turno de lectura */
                uint32_t visto = c->versao;
                bombear(c, visto, H2_ESPERA_MS);
                if (v->cancela && *v->cancela) return -3;
            }
        }
    }
    return 0;
}

int via_enviar(via_t *v, const char *pedido, int n, const void *corpo, int ncorpo)
{
    v->pedido = pedido;
    v->npedido = n;
    v->corpo = corpo;
    v->ncorpo = ncorpo;
    if (v->proto == 2) {
        int r = enviar_h2(v, pedido, n, corpo, ncorpo);
        if (r == -3) return -1;                                    /* cancelado */
        if (r < 0) { v->repetir_h1 = true; return 0; }             /* no salió: se repite por HTTP/1.1 al leer */
        return 0;
    }
    if (conexao_escrever(&v->cn, pedido, (unsigned)n) < 0) return -1;
    if (ncorpo > 0 && conexao_escrever(&v->cn, corpo, (unsigned)ncorpo) < 0) return -1;
    return 0;
}

/* Deja el flujo y la conexión HTTP/2 (RST_STREAM CANCEL si no había terminado). */
static void soltar_h2(via_t *v)
{
    h2_con_t *c = v->h2;
    if (!c) return;
    h2_fluxo_t *f = v->f;
    if (f) {
        mutex_tomar(&c->est);
        bool aberto = !f->erro && !(f->fim && f->enviado_fim);
        h2_fluxo_t **pp = &c->fluxos;
        while (*pp && *pp != f) pp = &(*pp)->prox;
        if (*pp) { *pp = f->prox; c->nfluxos--; }
        mutex_largar(&c->est);
        if (aberto && !c->morta) mandar_rst(c, f->id, E_CANCEL);
        libera(f->cab);
        libera(f->dados);
        libera(f);
        v->f = NULL;
        avisar(c);   /* queda un hueco para otro flujo */
    }
    v->h2 = NULL;
    con_largar(c);
}

/* El flujo HTTP/2 falló sin respuesta y se puede repetir: por HTTP/1.1, en una conexión nueva. */
static int repetir_h1(via_t *v)
{
    if (v->repetido || v->lido) return -1;
    v->repetido = true;
    atomico_inc32(&estat.repetidos_h1);
    registrar("h2: %s:%d: se repite el pedido por HTTP/1.1\n", v->u.host, v->u.porta);
    soltar_h2(v);
    if (abrir_h1(v, "http/1.1") < 0) return -1;
    if (conexao_escrever(&v->cn, v->pedido, (unsigned)v->npedido) < 0) return -1;
    if (v->ncorpo > 0 && conexao_escrever(&v->cn, v->corpo, (unsigned)v->ncorpo) < 0) return -1;
    return 0;
}

int via_ler(void *ctx, void *buf, unsigned n)
{
    via_t *v = ctx;
    if (v->repetir_h1) {
        v->repetir_h1 = false;
        if (repetir_h1(v) < 0) return -1;
    }
    if (v->proto != 2) {
        int r = conexao_ler(&v->cn, buf, n);
        if (r > 0) v->lido = true;
        return r;
    }
    h2_con_t *c = v->h2;
    h2_fluxo_t *f = v->f;
    if (!c || !f) return -1;
    /* la cabecera */
    if (!f->cab_ok) {
        if (!esperar_fluxo(v, tem_cab)) {
            registrar("h2: %s:%d: flujo %u: sin respuesta (%s)\n", c->host, c->porta, f->id, v->erro[0] ? v->erro : "cancelado");
            return -1;
        }
        mutex_tomar(&c->est);
        bool rep = !f->cab_ok && f->repetir;
        bool falhou = !f->cab_ok;
        int e = f->erro;
        mutex_largar(&c->est);
        if (rep) {
            if (repetir_h1(v) < 0) return -1;
            return via_ler(v, buf, n);
        }
        if (falhou) {
            formatar_texto(v->erro, sizeof v->erro, "HTTP/2: el pedido falló (%s)", erro_nome((uint32_t)(e >= 2000 ? 0 : e >= 1000 ? e - 1000 : e)));
            registrar("h2: %s:%d: flujo %u: %s\n", c->host, c->porta, f->id, v->erro);
            return -1;
        }
    }
    if (f->pos_cab < f->ncab) {
        int k = f->ncab - f->pos_cab;
        if ((unsigned)k > n) k = (int)n;
        memcpy(buf, f->cab + f->pos_cab, (size_t)k);
        f->pos_cab += k;
        v->lido = true;
        return k;
    }
    /* el cuerpo */
    if (!esperar_fluxo(v, tem_dados)) {
        registrar("h2: %s:%d: flujo %u: el cuerpo no llega (%s)\n", c->host, c->porta, f->id, v->erro[0] ? v->erro : "cancelado");
        return -1;
    }
    mutex_tomar(&c->est);
    int k = f->ndados - f->ini;
    if ((unsigned)k > n) k = (int)n;
    if (k > 0) {
        memcpy(buf, f->dados + f->ini, (size_t)k);
        f->ini += k;
        if (f->ini == f->ndados) f->ini = f->ndados = 0;
        f->rec_sem_aviso += (uint32_t)k;
    }
    bool fim = f->fim && f->ndados == f->ini;
    int e = f->erro;
    uint32_t aviso = 0;
    if (!f->fim && f->rec_sem_aviso >= H2_JANELA / 4) { aviso = f->rec_sem_aviso; f->rec_sem_aviso = 0; }
    mutex_largar(&c->est);
    if (aviso && !c->morta) mandar_janela(c, f->id, aviso);
    if (k > 0) return k;
    if (fim) return 0;
    if (!e) copia_texto(v->erro, v->erro[0] ? v->erro : "cancelado", sizeof v->erro);
    else formatar_texto(v->erro, sizeof v->erro, "HTTP/2: respuesta cortada (%s)", erro_nome((uint32_t)(e >= 2000 ? 0 : e >= 1000 ? e - 1000 : e)));
    registrar("h2: %s:%d: flujo %u: %s\n", c->host, c->porta, f->id, v->erro);
    return -1;
}

void via_fechar(via_t *v)
{
    if (v->proto == 2 || v->h2) soltar_h2(v);
    if (v->cn.fd >= 0 || v->cn.tls) conexao_fechar(&v->cn);
    v->cn.fd = -1;
}

/* ------------------------------------------------------------ consultas */

bool h2_servidor_ativo(const char *url)
{
    url_t u;
    if (!url_separar(url, &u) || !u.https) return false;
    bool r = false;
    mutex_tomar(&pool_trava);
    pool_ent_t *p = pool_achar(u.host, u.porta);
    if (p && p->estado == PE_H2 && p->c && !p->c->morta && !p->c->goaway) r = true;
    mutex_largar(&pool_trava);
    return r;
}

void h2_esquecer(void)
{
    mutex_tomar(&pool_trava);
    for (int i = 0; i < H2_POOL; i++) if (pool[i].estado == PE_SO_H1) pool[i].estado = PE_LIVRE;
    mutex_largar(&pool_trava);
    pool_varrer();
}

int h2_resumo(char *s, int max)
{
    int k = 0;
    s[0] = 0;
    mutex_tomar(&pool_trava);
    for (int i = 0; i < H2_POOL && k < max - 1; i++) {
        pool_ent_t *p = &pool[i];
        if (p->estado == PE_LIVRE) continue;
        const char *e = p->estado == PE_H2 ? "HTTP/2" : p->estado == PE_SO_H1 ? "solo HTTP/1.1" : "conectando";
        if (p->estado == PE_H2 && p->c)
            formatar_texto(s + k, (size_t)(max - k), "%s:%d %s, %d flujos, %u tramas\n", p->host, p->porta, e, p->c->nfluxos, p->c->quadros);
        else formatar_texto(s + k, (size_t)(max - k), "%s:%d %s\n", p->host, p->porta, e);
        k += (int)tam_texto(s + k);
    }
    mutex_largar(&pool_trava);
    return k;
}

void h2_estatisticas(h2_estat_t *e) { *e = estat; }
