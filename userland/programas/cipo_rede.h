// SPDX-License-Identifier: GPL-3.0-only
/* cipo_rede.h - la red del Cipó por hilos y el registro del panel Red (D522).
 *
 * Se incluye desde cipo.c (como cipo_js.h) y usa sus tipos y funciones.
 *
 * El modelo (D522, sustituye a los lotes de D373):
 *   - el hilo principal es la interfaz: eventos, pintado, desplazamiento, el motor de páginas y el
 *     JavaScript. Nunca espera a la red (salvo lo que el motor pide en medio de su trabajo y no
 *     estaba pedido de antes: @import, fetch de un script; ver motor_baixar).
 *   - cada pestaña tiene un gestor (gestor_t) con su hilo: lleva la cola de pedidos de esa
 *     navegación, lanza los hilos hijos que bajan en paralelo (hasta hilos_efectivos()), los recoge
 *     con thread_join, y cuando llega el documento busca en él las hojas de estilo y las pide en
 *     seguida (como el analizador especulativo de Firefox), para que el motor no espere por ellas.
 *   - los hijos bajan (y decodifican las imágenes: el hilo principal solo las coloca) y dejan el
 *     resultado en la cola con el estado GE_LISTO: son los mensajes que la interfaz recoge en su
 *     bucle (rede_tick) cuando no hay eventos.
 *   - cancelar = marcar el gestor (cancela) y pasarlo a la lista de los muertos: la interfaz no
 *     espera a nadie; los hijos lo ven entre lectura y lectura (y un servidor callado corta a los
 *     30 s) y el gestor, cuando terminan todos, avisa (terminou). La interfaz recoge su hilo y
 *     libera la memoria en una vuelta posterior.
 *   - la TLS ya es reentrante (D522): no hay cerrojo; cada conexión HTTPS va en su hilo.
 * El motor y la ventana no son reentrantes: los hijos SOLO bajan bytes y decodifican imágenes. */

enum { RT_OTRO = 0, RT_DOC, RT_CSS, RT_JS, RT_IMG, RT_FONTE, RT_FETCH, RT_FAV, RT_WS, RT_N };
static const char *const rt_nome[RT_N] = { "otro", "documento", "CSS", "JS", "imagen", "fuente", "fetch", "icono", "WebSocket" };

/* Lo que un pedido hecho fuera del hilo principal necesita y no puede leer de las globales. */
typedef struct {
    volatile uint32_t *cancela;     /* != 0: abandonar la descarga */
    int  gen;                       /* la navegación a la que pertenece (registro) */
    int  tipo;                      /* RT_* conocido de antemano (RT_OTRO: por el Content-Type) */
    char cert[640];                 /* la página HTTPS: el certificado, para mostrarlo al confirmar */
    bool cert_ok, cert_tem;
} pedido_ctx_t;

/* ------------------------------------------------------------ el registro (panel Red) */

#define RLOG_MAX 192
#define RLOG_URL 160
enum { RL_CURSO = 0, RL_OK, RL_ERRO, RL_CANCELADO };
typedef struct {
    char     url[RLOG_URL];
    char     metodo[8];
    int      tipo, codigo, bytes, hilo, gen;
    unsigned t0, t1;                /* tempo_ms() al empezar y al acabar */
    uint8_t  estado;                /* RL_* */
    bool     cache;
    uint8_t  proto;                 /* D676: 1 = HTTP/1.1, 2 = HTTP/2 (0: no salió a la red) */
} rlog_t;
static rlog_t rlog[RLOG_MAX];
static uint32_t rlog_total;                 /* entradas desde el principio; la k vive en rlog[k % RLOG_MAX] */
static mutex_t rlog_trava = MUTEX_INICIAL;
static volatile uint32_t rlog_versao;       /* cambia con cada novedad (el panel se repinta) */
static volatile int pag_gen;                /* la navegación de la pestaña visible */
static bool usar_h2 = true;                 /* D676: HTTP/2 por ALPN (--http1 lo quita) */
static uint32_t nav_gen_cont;               /* contador de navegaciones (solo el hilo principal) */

static bool termina_em(const char *s, int n, const char *suf)
{
    int k = (int)tam_texto(suf);
    if (n < k) return false;
    for (int i = 0; i < k; i++) if (minuscula(s[n - k + i]) != suf[i]) return false;
    return true;
}

/* El tipo por el Content-Type y, si no lo hay, por la extensión. */
static int tipo_de(const char *mime, const char *url)
{
    if (mime && mime[0]) {
        if (comeca_com(mime, "text/html") || comeca_com(mime, "application/xhtml")) return RT_DOC;
        if (comeca_com(mime, "text/css")) return RT_CSS;
        if (contem_sem_caixa(mime, "javascript") || contem_sem_caixa(mime, "ecmascript")) return RT_JS;
        if (comeca_com(mime, "image/")) return RT_IMG;
        if (comeca_com(mime, "font/") || contem_sem_caixa(mime, "woff") || contem_sem_caixa(mime, "opentype") || contem_sem_caixa(mime, "truetype")) return RT_FONTE;
    }
    int n = 0;
    while (url[n] && url[n] != '?' && url[n] != '#') n++;
    if (termina_em(url, n, ".css")) return RT_CSS;
    if (termina_em(url, n, ".js") || termina_em(url, n, ".mjs")) return RT_JS;
    if (termina_em(url, n, ".png") || termina_em(url, n, ".jpg") || termina_em(url, n, ".jpeg") || termina_em(url, n, ".gif") ||
        termina_em(url, n, ".webp") || termina_em(url, n, ".svg") || termina_em(url, n, ".bmp") || termina_em(url, n, ".ico")) return RT_IMG;
    if (termina_em(url, n, ".woff") || termina_em(url, n, ".woff2") || termina_em(url, n, ".ttf") || termina_em(url, n, ".otf")) return RT_FONTE;
    return RT_OTRO;
}

static uint32_t rlog_abrir(const char *url, const char *metodo, int tipo, int gen)
{
    mutex_tomar(&rlog_trava);
    uint32_t k = rlog_total++;
    rlog_t *r = &rlog[k % RLOG_MAX];
    memset(r, 0, sizeof *r);
    copia_texto(r->url, url, sizeof r->url);
    copia_texto(r->metodo, metodo && metodo[0] ? metodo : "GET", sizeof r->metodo);
    r->tipo = tipo == RT_OTRO ? tipo_de(NULL, url) : tipo;   /* mientras llega: por la extensión */
    r->gen = gen;
    r->hilo = thread_id();
    r->t0 = tempo_ms();
    r->estado = RL_CURSO;
    mutex_largar(&rlog_trava);
    atomico_inc32(&rlog_versao);
    return k;
}

static void rlog_fechar(uint32_t k, int codigo, int bytes, const char *mime, int estado, bool cache)
{
    mutex_tomar(&rlog_trava);
    if (rlog_total - k <= RLOG_MAX) {   /* si no la ha pisado ya otra más nueva */
        rlog_t *r = &rlog[k % RLOG_MAX];
        r->codigo = codigo;
        r->bytes = bytes;
        r->estado = (uint8_t)estado;
        r->cache = cache;
        r->t1 = tempo_ms();
        if (r->tipo != RT_FAV && r->tipo != RT_WS) { int t = tipo_de(mime, r->url); if (t != RT_OTRO) r->tipo = t; }   /* el Content-Type manda */
    }
    mutex_largar(&rlog_trava);
    atomico_inc32(&rlog_versao);
}

/* D676: el protocolo con el que fue la petición (h1/h2), para el panel Red. */
static void rlog_proto(uint32_t k, int proto)
{
    mutex_tomar(&rlog_trava);
    if (rlog_total - k <= RLOG_MAX) rlog[k % RLOG_MAX].proto = (uint8_t)proto;
    mutex_largar(&rlog_trava);
}

/* Cambia el estado HTTP y los bytes de una fila que sigue en curso (un WebSocket abierto). */
static void rlog_marcar(uint32_t k, int codigo, int bytes)
{
    mutex_tomar(&rlog_trava);
    if (rlog_total - k <= RLOG_MAX) { rlog[k % RLOG_MAX].codigo = codigo; rlog[k % RLOG_MAX].bytes = bytes; }
    mutex_largar(&rlog_trava);
    atomico_inc32(&rlog_versao);
}

/* ---- los WebSocket en el panel Red (D522): cada conexión es una fila y sus tramas, una sub-vista ---- */
#define WSQ_MAX 160
#define WSQ_TXT 48
typedef struct { uint32_t k; unsigned t; bool enviada; int n, tipo; char texto[WSQ_TXT]; } wsq_t;
static wsq_t wsq[WSQ_MAX];
static uint32_t wsq_total;            /* tramas desde el principio; la i vive en wsq[i % WSQ_MAX] */
static uint32_t ws_reg[8];
static bool ws_reg_ok[8];
static int ws_bytes[8];

/* El observador de ws.c: siempre en el hilo principal. */
static void cipo_ws_obs(int id, int ev, const uint8_t *d, int n, int tipo)
{
    if (id < 0 || id >= 8) return;
    switch (ev) {
    case WSO_ABRIR:
        ws_reg[id] = rlog_abrir((const char *)d, "GET", RT_WS, pag_gen);
        ws_reg_ok[id] = true;
        ws_bytes[id] = 0;
        registrar("cipo: ws: abriendo %s (en un hilo)\n", (const char *)d);
        break;
    case WSO_ABIERTO:
        if (ws_reg_ok[id]) rlog_marcar(ws_reg[id], 101, 0);
        registrar("cipo: ws: abierto\n");
        break;
    case WSO_ERROR:
        if (ws_reg_ok[id]) rlog_fechar(ws_reg[id], 0, 0, NULL, RL_ERRO, false);
        ws_reg_ok[id] = false;
        registrar("cipo: ws: no se pudo abrir (%s)\n", d && n ? (const char *)d : "?");
        break;
    case WSO_ENVIADA:
    case WSO_RECIBIDA: {
        if (!ws_reg_ok[id]) break;
        wsq_t *q = &wsq[wsq_total % WSQ_MAX];
        q->k = ws_reg[id]; q->t = tempo_ms(); q->enviada = ev == WSO_ENVIADA; q->n = n; q->tipo = tipo;
        if (tipo == 2) copia_texto(q->texto, "[binario]", sizeof q->texto);
        else {
            int m = 0;
            for (int i = 0; i < n && m < WSQ_TXT - 1; i++) q->texto[m++] = d[i] >= 32 && d[i] < 127 ? (char)d[i] : '.';
            q->texto[m] = 0;
        }
        wsq_total++;
        ws_bytes[id] += n;
        rlog_marcar(ws_reg[id], 101, ws_bytes[id]);
        registrar("cipo: ws: trama %s %d bytes %s\n", ev == WSO_ENVIADA ? "enviada" : "recibida", n, q->texto);
        break;
    }
    case WSO_CERRADO:
        if (ws_reg_ok[id]) rlog_fechar(ws_reg[id], 101, ws_bytes[id], NULL, RL_OK, false);
        ws_reg_ok[id] = false;
        registrar("cipo: ws: cerrado (%d)\n", tipo);
        break;
    }
}

/* ------------------------------------------------------------ el gestor de una pestaña */

#define GE_SCRIPTS_MAX 12                 /* <script src> que se adelantan por página (D635) */
#define GE_MAX 48                         /* pedidos a la vez en la cola de una navegación */
#define GE_ESPERA_MAX (12 * 1024 * 1024)  /* bytes listos sin entregar: por encima, los hijos esperan */
#define GE_LER_MS 30000                   /* un servidor que se calla corta a los 30 s */
enum { GE_LIVRE = 0, GE_PEDIDO, GE_BAIXANDO, GE_LISTO };
typedef struct {
    char     url[URL_MAX];
    int      tipo, prio;            /* prio: 0 el documento, 1 CSS, 3 lo demás */
    uint32_t seq;                   /* orden de entrada en la cola */
    volatile int estado;
    uint8_t *dados; unsigned n;     /* los bytes del recurso (también con la imagen decodificada: D681) */
    uint32_t *px; int l, a;         /* la imagen ya decodificada por el hijo */
    bool     falhou;
} gent_t;

/* Lo que ocupa un recurso listo en la cola: los píxeles (si el hilo la decodificó) y los bytes. */
static uint32_t ges_bytes(const gent_t *e) { return (e->px ? (uint32_t)e->l * (uint32_t)e->a * 4u : 0) + e->n; }

typedef struct gestor {
    struct gestor *prox;            /* en la lista de los muertos */
    mutex_t  trava;
    gent_t   e[GE_MAX];
    uint32_t seq;
    volatile uint32_t cancela;      /* la navegación se abandonó */
    volatile uint32_t ativo;        /* la pestaña es la visible: se aceptan pedidos que no son del documento */
    volatile uint32_t saindo;       /* el hilo gestor decidió acabar (con la cola vacía) */
    volatile uint32_t terminou;     /* y ya acabó: se puede recoger con thread_join */
    volatile uint32_t bytes_espera; /* listos y no entregados */
    volatile uint32_t filhos_vivos;
    thread_t *th;
    thread_t *filho[HILOS_MAX];
    volatile uint32_t filho_fim[HILOS_MAX];
    int      max_filhos;
    int      gen;
    bool     sem_hilo;              /* no se pudo crear el hilo: la interfaz baja en serie, como antes */
    /* el documento */
    int      doc_k;                 /* su entrada en e[] (-1: no hay) */
    char     doc_url[URL_MAX];      /* el pedido; al acabar, la dirección final (redirecciones) */
    char     doc_ref[URL_MAX];      /* Referer / iniciador */
    bool     doc_ref_ok;
    char    *doc_post; int doc_post_n; char doc_post_tipo[100];
    baixa_t  doc_b;
    pedido_ctx_t doc_ctx;
    volatile uint32_t spec_feito;   /* ya se buscaron y pidieron las hojas de estilo del documento */
    int      rol;                   /* posición a la que ir al confirmar (voltar/avancar); -1 nada */
    unsigned t0;
} gestor_t;

static gestor_t *ges;               /* el de la pestaña visible */
static gestor_t *ges_mortos;        /* cancelados: a la espera de que acaben sus hilos */
static volatile uint32_t filhos_global;   /* hijos vivos de todos los gestores (memoria justa) */

static void baixar_ctx(char *url, const rede_pedido_t *q, bool pagina, baixa_t *b, rede_resposta_t *extra, pedido_ctx_t *ctx);

/* El siguiente pedido para un hijo: el de menor (prio, seq). Con la pestaña oculta, solo el documento
 * y sus hojas de estilo. Con el cerrojo tomado. */
#define GE_POR_SERVIDOR 6   /* conexiones simultáneas a un mismo servidor, como los navegadores (D635) */

/* El servidor de una URL («esquema://host:puerto»), para el límite por servidor. */
static void ges_servidor(const char *url, char *b, int max)
{
    int i = 0, barras = 0;
    for (const char *p = url; *p && i < max - 1; p++) {
        if (*p == '/' && ++barras == 3) break;
        b[i++] = *p;
    }
    b[i] = 0;
}

/* Cuántas descargas en curso van a ese servidor. Con el cerrojo tomado. */
static int ges_no_servidor(gestor_t *g, const char *srv)
{
    int n = 0;
    char o[URL_MAX];
    for (int i = 0; i < GE_MAX; i++) {
        if (g->e[i].estado != GE_BAIXANDO) continue;
        ges_servidor(g->e[i].url, o, sizeof o);
        if (!compara_texto(o, srv)) n++;
    }
    return n;
}

static int ges_escolher(gestor_t *g)
{
    int k = -1;
    char srv[URL_MAX];
    for (int i = 0; i < GE_MAX; i++) {
        gent_t *e = &g->e[i];
        if (e->estado != GE_PEDIDO) continue;
        ges_servidor(e->url, srv, sizeof srv);
        /* D676: con HTTP/2 todo va por una sola conexión multiplexada; el tope de 6 es de HTTP/1.1 */
        if (ges_no_servidor(g, srv) >= GE_POR_SERVIDOR && !h2_servidor_ativo(e->url)) continue;   /* ese servidor ya está lleno: otro pedido */
        if (!g->ativo && e->prio > 1) continue;
        if (e->prio > 1 && g->bytes_espera >= GE_ESPERA_MAX) continue;
        if (k < 0 || e->prio < g->e[k].prio || (e->prio == g->e[k].prio && e->seq < g->e[k].seq)) k = i;
    }
    return k;
}

static bool parece_imagem(const uint8_t *d, unsigned n)
{
    if (n < 8) return false;
    return !memcmp(d, "\x89PNG", 4) || (d[0] == 0xFF && d[1] == 0xD8) || !memcmp(d, "GIF8", 4) || (d[0] == 'B' && d[1] == 'M');
}

static void ges_baixar_doc(gestor_t *g, gent_t *e)
{
    rede_pedido_t q;
    memset(&q, 0, sizeof q);
    char u[URL_MAX];
    copia_texto(u, e->url, sizeof u);
    q.metodo = g->doc_post ? "POST" : "GET";
    q.url = u;
    q.maximo = PAGINA_MAX;
    q.flags = RP_PAGINA | RP_NAVEGACAO | (g->doc_post ? RP_SEM_CACHE : 0);
    q.corpo = (const uint8_t *)g->doc_post;
    q.ncorpo = g->doc_post_n;
    q.tipo_corpo = g->doc_post_tipo[0] ? g->doc_post_tipo : NULL;
    q.iniciador = g->doc_ref_ok ? g->doc_ref : NULL;
    g->doc_ctx.cancela = &g->cancela;
    g->doc_ctx.gen = g->gen;
    g->doc_ctx.tipo = RT_DOC;
    baixar_ctx(u, &q, true, &g->doc_b, NULL, &g->doc_ctx);
    copia_texto(g->doc_url, u, sizeof g->doc_url);   /* la dirección final */
    mutex_tomar(&g->trava);
    e->estado = GE_LISTO;
    mutex_largar(&g->trava);
}

static void ges_baixar(gestor_t *g, int k)
{
    gent_t *e = &g->e[k];
    if (e->tipo == RT_DOC) { ges_baixar_doc(g, e); return; }
    char u[URL_MAX];
    copia_texto(u, e->url, sizeof u);
    registrar("cipo: descarga hilo %d %s\n", thread_id(), u);
    pedido_ctx_t *ctx = aloca_zerado(sizeof *ctx);
    baixa_t *b = aloca_zerado(sizeof *b);
    if (ctx && b) {
        ctx->cancela = &g->cancela;
        ctx->gen = g->gen;
        ctx->tipo = e->tipo;
        rede_pedido_t q;
        memset(&q, 0, sizeof q);
        q.metodo = "GET";
        q.url = u;
        q.maximo = e->tipo == RT_FAV ? 65536 : IMG_MAX_BYTES;
        q.iniciador = g->doc_url;   /* ya es la dirección final del documento */
        baixar_ctx(u, &q, false, b, NULL, ctx);
    }
    bool ok = b && !b->erro && !b->truncado && b->corpo && b->tam > 0;
    uint32_t *px = NULL;
    int l = 0, a = 0;
    /* La imagen se decodifica aquí, no en la interfaz (historia 8 de la ficha 145). Lo que no parece
     * un mapa de bits (SVG, fuentes) va en bytes y lo trata el motor. */
    if (ok && e->tipo != RT_CSS && e->tipo != RT_FAV && !g->cancela && parece_imagem((const uint8_t *)b->corpo, (unsigned)b->tam)) {
        unsigned t0 = tempo_ms();
        if (motor_imagem((const uint8_t *)b->corpo, (unsigned)b->tam, &px, &l, &a)) {
            registrar("cipo: imagen decodificada en el hilo %d en %u ms (%dx%d)\n", thread_id(), tempo_ms() - t0, l, a);
            /* D681: los bytes del archivo van también al motor: con ellos reduce o libera los píxeles y
             * los decodifica de nuevo cuando vuelven a verse */
        } else px = NULL;
    }
    mutex_tomar(&g->trava);
    e->falhou = !ok;
    e->dados = ok ? (uint8_t *)b->corpo : NULL;
    e->n = ok ? (unsigned)b->tam : 0;
    e->px = px; e->l = l; e->a = a;
    g->bytes_espera += ges_bytes(e);
    e->estado = GE_LISTO;
    mutex_largar(&g->trava);
    if (!ok && b) libera(b->corpo);
    libera(b);
    libera(ctx);
}

typedef struct { gestor_t *g; int slot; } filho_arg_t;

static void *ges_filho(void *arg)
{
    filho_arg_t *fa = arg;
    gestor_t *g = fa->g;
    int slot = fa->slot;
    libera(fa);
    for (;;) {
        int k = -1;
        mutex_tomar(&g->trava);
        if (!g->cancela) { k = ges_escolher(g); if (k >= 0) g->e[k].estado = GE_BAIXANDO; }
        mutex_largar(&g->trava);
        if (k < 0) break;
        ges_baixar(g, k);
    }
    atomico_dec32(&g->filhos_vivos);
    atomico_dec32(&filhos_global);
    atomico_barreira();
    g->filho_fim[slot] = 1;
    return NULL;
}

static bool ges_inserir(gestor_t *g, const char *url, int tipo, int prio);

/* Las hojas de estilo y los scripts del documento, pedidos en cuanto llega (las bloqueantes del pintado). */
static void ges_especular(gestor_t *g)
{
    const char *h = g->doc_b.corpo;
    int n = g->doc_b.tam, pedidas = 0;
    if (!h || n <= 0 || !g->doc_b.html) return;
    char base[URL_MAX], rel[URL_MAX], href[URL_MAX], abs[URL_MAX], media[64];
    bool cuerpo = false;
    int scripts = 0;
    copia_texto(base, g->doc_url, sizeof base);
    for (int i = 0; i + 6 < n && i < 512 * 1024; i++) {
        if (h[i] != '<') continue;
        bool link = igual_sem_caixa(h + i + 1, "link", 4) && (h[i + 5] == ' ' || h[i + 5] == '\t' || h[i + 5] == '\n' || h[i + 5] == '\r');
        bool bas = igual_sem_caixa(h + i + 1, "base", 4) && (h[i + 5] == ' ' || h[i + 5] == '\t' || h[i + 5] == '\n');
        bool scr = conf.js && igual_sem_caixa(h + i + 1, "script", 6) && (h[i + 7] == ' ' || h[i + 7] == '\t' || h[i + 7] == '\n' || h[i + 7] == '\r');
        if (!link && !bas && !scr) { if (igual_sem_caixa(h + i + 1, "body", 4)) cuerpo = true; continue; }
        if (!scr && cuerpo) continue;   /* las hojas de estilo del cuerpo las pide el motor */
        int f = i;
        while (f < n && h[f] != '>') f++;
        if (scr) {   /* <script src>: se pide ya, en paralelo; el motor los toma en el orden del documento */
            char tp[48];
            if (scripts >= GE_SCRIPTS_MAX || !atributo_valor(h + i + 7, f - i - 7, "src", href, sizeof href)) { i = f; continue; }
            if (atributo_valor(h + i + 7, f - i - 7, "type", tp, sizeof tp) && tp[0] && !contem_sem_caixa(tp, "javascript") && !contem_sem_caixa(tp, "ecmascript")) { i = f; continue; }
            for (char *p = href; *p; p++) if (p[0] == '&' && igual_sem_caixa(p + 1, "amp;", 4)) memmove(p + 1, p + 5, tam_texto(p + 5) + 1);
            motor_juntar_url(base, href, abs, sizeof abs);
            if (ges_inserir(g, abs, RT_JS, 2)) scripts++;
            i = f; continue;
        }
        if (bas) {
            if (atributo_valor(h + i + 5, f - i - 5, "href", href, sizeof href)) { motor_juntar_url(g->doc_url, href, abs, sizeof abs); copia_texto(base, abs, sizeof base); }
            i = f; continue;
        }
        if (!atributo_valor(h + i + 5, f - i - 5, "rel", rel, sizeof rel) || !contem_sem_caixa(rel, "stylesheet") || contem_sem_caixa(rel, "alternate")) { i = f; continue; }
        if (atributo_valor(h + i + 5, f - i - 5, "media", media, sizeof media) && (contem_sem_caixa(media, "print") || contem_sem_caixa(media, "speech"))
            && !contem_sem_caixa(media, "screen") && !contem_sem_caixa(media, "all")) { i = f; continue; }
        if (!atributo_valor(h + i + 5, f - i - 5, "href", href, sizeof href)) { i = f; continue; }
        /* &amp; en el atributo: el motor lo decodifica; aquí, lo mismo para que la dirección coincida */
        for (char *p = href; *p; p++) if (p[0] == '&' && igual_sem_caixa(p + 1, "amp;", 4)) memmove(p + 1, p + 5, tam_texto(p + 5) + 1);
        motor_juntar_url(base, href, abs, sizeof abs);
        mutex_tomar(&g->trava);
        bool ja = false;
        for (int k = 0; k < GE_MAX; k++) if (g->e[k].estado != GE_LIVRE && !compara_texto(g->e[k].url, abs)) ja = true;
        for (int k = 0; k < GE_MAX && !ja; k++)
            if (g->e[k].estado == GE_LIVRE) {
                gent_t *e = &g->e[k];
                memset(e, 0, sizeof *e);
                copia_texto(e->url, abs, sizeof e->url);
                e->tipo = RT_CSS; e->prio = 1; e->seq = ++g->seq;
                e->estado = GE_PEDIDO;
                pedidas++;
                break;
            }
        mutex_largar(&g->trava);
        i = f;
    }
    if (pedidas) registrar("cipo: hojas de estilo pedidas antes de maquetar: %d\n", pedidas);
    if (scripts) registrar("cipo: scripts pedidos en paralelo: %d\n", scripts);
}

static int ges_pendentes(gestor_t *g)   /* con el cerrojo tomado */
{
    int p = 0;
    for (int i = 0; i < GE_MAX; i++)
        if (g->e[i].estado == GE_PEDIDO && (g->ativo || g->e[i].prio <= 1) && (g->e[i].prio <= 1 || g->bytes_espera < GE_ESPERA_MAX)) p++;
    return p;
}

static void *ges_hilo(void *arg)
{
    gestor_t *g = arg;
    unsigned ocioso = 0;
    for (;;) {
        int vivos = 0;
        for (int i = 0; i < HILOS_MAX; i++) {
            if (!g->filho[i]) continue;
            if (g->filho_fim[i]) { thread_join(g->filho[i]); g->filho[i] = NULL; }
            else vivos++;
        }
        if (g->cancela) { if (!vivos) break; dormir(10); continue; }
        if (!g->spec_feito && g->doc_k >= 0 && g->e[g->doc_k].estado == GE_LISTO) {
            ges_especular(g);
            atomico_barreira();
            g->spec_feito = 1;
        }
        mutex_tomar(&g->trava);
        int pend = ges_pendentes(g);
        if (!pend && !vivos && ocioso && tempo_ms() - ocioso > 2000) g->saindo = 1;   /* decidido con el cerrojo: un pedido nuevo lo ve */
        mutex_largar(&g->trava);
        if (g->saindo) break;
        /* tantos hijos como pedidos, hasta el máximo de la pestaña y uno de margen sobre el global */
        int limite_global = hilos_efectivos() + 2;
        while (vivos < pend && vivos < g->max_filhos && (int)filhos_global < limite_global) {
            int s = 0;
            while (s < HILOS_MAX && g->filho[s]) s++;
            if (s == HILOS_MAX) break;
            filho_arg_t *fa = aloca(sizeof *fa);
            if (!fa) break;
            fa->g = g; fa->slot = s;
            g->filho_fim[s] = 0;
            atomico_inc32(&g->filhos_vivos);
            atomico_inc32(&filhos_global);
            thread_t *t = thread_create(ges_filho, fa, 64 * 1024);
            if (!t) { libera(fa); atomico_dec32(&g->filhos_vivos); atomico_dec32(&filhos_global); break; }
            g->filho[s] = t;
            vivos++;
        }
        if (!pend && !vivos) { if (!ocioso) ocioso = tempo_ms(); }
        else ocioso = 0;
        dormir(pend || vivos ? 4 : 20);
    }
    atomico_barreira();
    g->terminou = 1;
    return NULL;
}

/* Que el hilo del gestor esté vivo (si acabó por estar ocioso, se recoge y se lanza otro). */
static bool ges_garantir_hilo(gestor_t *g)
{
    if (g->sem_hilo || g->cancela) return false;
    if (g->th && (g->terminou || g->saindo)) {   /* saindo: acaba en seguida, sin esperar a nadie */
        thread_join(g->th);
        g->th = NULL;
    }
    if (g->th) return true;
    g->saindo = 0;
    g->terminou = 0;
    g->th = thread_create(ges_hilo, g, 64 * 1024);
    if (!g->th) { g->sem_hilo = true; registrar("cipo: no se pudo crear el hilo de la pestaña: descargas en serie\n"); return false; }
    return true;
}

static gestor_t *ges_novo(void)
{
    gestor_t *g = aloca_zerado(sizeof *g);
    if (!g) return NULL;
    mutex_t m0 = MUTEX_INICIAL;
    g->trava = m0;
    g->max_filhos = hilos_efectivos();
    g->gen = pag_gen;
    g->ativo = 1;
    g->doc_k = -1;
    g->rol = -1;
    g->t0 = tempo_ms();
    return g;
}

static void ges_liberar(gestor_t *g)
{
    for (int i = 0; i < GE_MAX; i++) { libera(g->e[i].dados); libera(g->e[i].px); }
    libera(g->doc_b.corpo);
    libera(g->doc_post);
    libera(g);
}

static void ges_ativar(gestor_t *g, bool sim) { if (g) g->ativo = sim ? 1u : 0u; }

/* Abandona la navegación: no espera a nadie (D522). */
static void ges_cancelar(gestor_t *g)
{
    if (!g) return;
    g->cancela = 1;
    g->prox = ges_mortos;
    ges_mortos = g;
}

/* Recoge los gestores muertos cuyo hilo ya acabó, y los hilos ociosos de las pestañas. */
static void ges_recolher(void)
{
    for (gestor_t **pp = &ges_mortos; *pp;) {
        gestor_t *g = *pp;
        if (g->th && !g->terminou) { pp = &g->prox; continue; }
        if (g->th) thread_join(g->th);
        *pp = g->prox;
        ges_liberar(g);
    }
    /* la pestaña visible usa «ges»: su copia en abas[] puede ser de una navegación ya abandonada */
    for (int i = 0; i < qtd_abas; i++) {
        gestor_t *g = i == aba_atual ? ges : abas[i].ges;
        if (g && g->th && g->terminou) { thread_join(g->th); g->th = NULL; }
    }
}

/* Mete una dirección en la cola (sin despertar al gestor: lo usa el propio gestor); true si es nueva. */
static bool ges_inserir(gestor_t *g, const char *url, int tipo, int prio)
{
    bool novo = false;
    mutex_tomar(&g->trava);
    for (int k = 0; k < GE_MAX; k++) if (g->e[k].estado != GE_LIVRE && !compara_texto(g->e[k].url, url)) { mutex_largar(&g->trava); return false; }
    for (int k = 0; k < GE_MAX; k++)
        if (g->e[k].estado == GE_LIVRE) {
            gent_t *e = &g->e[k];
            memset(e, 0, sizeof *e);
            copia_texto(e->url, url, sizeof e->url);
            e->tipo = tipo; e->prio = prio; e->seq = ++g->seq;
            e->estado = GE_PEDIDO;
            if (tipo == RT_DOC) g->doc_k = k;
            novo = true;
            break;
        }
    mutex_largar(&g->trava);
    return novo;
}

/* Pide una dirección; true si es nueva en la cola. */
static bool ges_pedir(gestor_t *g, const char *url, int tipo, int prio)
{
    bool novo = ges_inserir(g, url, tipo, prio);
    if (novo) ges_garantir_hilo(g);
    return novo;
}

/* Toma de la cola lo que bajó un hijo (para motor_baixar). Si se está bajando, espera (es lo que el
 * motor pide en medio de su trabajo). *achou = estaba en la cola (aunque fallara). */
static uint8_t *ges_pegar(gestor_t *g, const char *url, unsigned *n, bool *achou)
{
    *achou = false;
    if (!g) return NULL;
    int k = -1;
    mutex_tomar(&g->trava);
    for (int i = 0; i < GE_MAX; i++) if (g->e[i].estado != GE_LIVRE && g->e[i].tipo != RT_DOC && !compara_texto(g->e[i].url, url)) { k = i; break; }
    mutex_largar(&g->trava);
    if (k < 0) return NULL;
    gent_t *e = &g->e[k];
    if (e->estado == GE_PEDIDO) ges_garantir_hilo(g);
    while ((e->estado == GE_PEDIDO || e->estado == GE_BAIXANDO) && !g->cancela && !g->sem_hilo) {
        if (e->estado == GE_PEDIDO && (g->terminou || g->saindo)) ges_garantir_hilo(g);
        dormir(2);
    }
    mutex_tomar(&g->trava);
    uint8_t *d = NULL;
    if (e->estado == GE_LISTO && !e->px) {
        d = e->dados; *n = e->n;
        *achou = true;
        g->bytes_espera -= e->n;
        e->dados = NULL;
        e->estado = GE_LIVRE;
    }
    mutex_largar(&g->trava);
    return d;
}

/* Sin esperar: 1 = listo (*d, *n, sale de la cola), 0 = falló o no está, -1 = aún bajando. */
static int ges_tomar(gestor_t *g, const char *url, uint8_t **d, unsigned *n)
{
    int r = 0;
    *d = NULL; *n = 0;
    mutex_tomar(&g->trava);
    for (int i = 0; i < GE_MAX; i++) {
        gent_t *e = &g->e[i];
        if (e->estado == GE_LIVRE || compara_texto(e->url, url) != 0) continue;
        if (e->estado != GE_LISTO) { r = -1; break; }
        *d = e->dados; *n = e->n;
        r = e->dados ? 1 : 0;
        g->bytes_espera -= ges_bytes(e);
        e->dados = NULL;
        libera(e->px); e->px = NULL;
        e->estado = GE_LIVRE;
        break;
    }
    mutex_largar(&g->trava);
    return r;
}

/* Saca un mensaje de la cola: un recurso listo (que no sea el documento). false = no hay. */
static bool ges_colher(gestor_t *g, char *url, uint8_t **d, unsigned *n, uint32_t **px, int *l, int *a, bool *falhou)
{
    bool ok = false;
    mutex_tomar(&g->trava);
    for (int i = 0; i < GE_MAX; i++) {
        gent_t *e = &g->e[i];
        if (e->estado != GE_LISTO || e->tipo == RT_DOC || e->tipo == RT_FAV || e->tipo == RT_JS) continue;   /* los scripts los toma motor_baixar, en orden */
        copia_texto(url, e->url, URL_MAX);
        *d = e->dados; *n = e->n; *px = e->px; *l = e->l; *a = e->a; *falhou = e->falhou;
        g->bytes_espera -= ges_bytes(e);
        e->dados = NULL; e->px = NULL;
        e->estado = GE_LIVRE;
        ok = true;
        break;
    }
    mutex_largar(&g->trava);
    return ok;
}

/* ¿Queda algo en la cola que no sea el documento? */
static bool ges_ocupado(gestor_t *g)
{
    bool r = false;
    mutex_tomar(&g->trava);
    for (int i = 0; i < GE_MAX && !r; i++) if (g->e[i].estado != GE_LIVRE && g->e[i].tipo != RT_DOC && g->e[i].tipo != RT_FAV && !(g->e[i].tipo == RT_JS && g->e[i].estado == GE_LISTO)) r = true;
    mutex_largar(&g->trava);
    return r;
}

/* Los pedidos de la cola por estado, para la barra de estado. */
static void ges_contar(gestor_t *g, int *pend, int *baix)
{
    *pend = *baix = 0;
    if (!g) return;
    mutex_tomar(&g->trava);
    for (int i = 0; i < GE_MAX; i++) {
        if (g->e[i].tipo == RT_DOC) continue;
        if (g->e[i].estado == GE_PEDIDO) (*pend)++;
        else if (g->e[i].estado == GE_BAIXANDO) (*baix)++;
    }
    mutex_largar(&g->trava);
}

/* ¿Están el documento y sus hojas de estilo? (entonces se puede maquetar sin esperar a la red) */
static bool ges_doc_pronto(gestor_t *g)
{
    if (!g || g->doc_k < 0 || g->e[g->doc_k].estado != GE_LISTO) return false;
    if (g->sem_hilo) return true;
    if (!g->spec_feito) { if (g->terminou || g->saindo) ges_garantir_hilo(g); return false; }
    bool r = true;
    mutex_tomar(&g->trava);
    for (int i = 0; i < GE_MAX; i++)
        if (g->e[i].tipo == RT_CSS && (g->e[i].estado == GE_PEDIDO || g->e[i].estado == GE_BAIXANDO)) r = false;
    mutex_largar(&g->trava);
    return r;
}
