// SPDX-License-Identifier: GPL-3.0-only
/* tcp.c - TCP: cliente y servidor. Ver D046, D437 y D679.
 *
 * Base: el TCP cliente del PR #3 del repositorio original (M4R4G0N), ampliado
 * con escucha/aceptación, RST para puertos cerrados, RTO de Jacobson/Karn,
 * sonda de ventana cero y anillos de envío y recepción.
 *
 * Lo esencial:
 *   - apertura en tres pasos (SYN, SYN+ACK, ACK) con reenvío del SYN;
 *   - todo lo enviado queda en el anillo de envío hasta que el otro lado lo
 *     confirma; sin confirmación en plazo (RTO, RFC 6298) se vuelve al primer
 *     byte sin confirmar, saltando lo que el otro lado ya tiene (SACK);
 *   - recepción en un anillo de 128 a 512 KB según la memoria libre (D679); la
 *     ventana anunciada es el espacio libre del anillo; por encima de 64 KB va
 *     con la escala de ventana (RFC 7323);
 *   - D679: lo que llega fuera de orden (dentro de la ventana) se guarda en su
 *     sitio del anillo y se anuncia con SACK (RFC 2018); al llenarse el hueco,
 *     todo pasa al programa de golpe;
 *   - ACK retrasado (RFC 1122/5681, D437): uno cada dos segmentos llenos o a
 *     los 40 ms; lo pequeño, lo fuera de orden o lo que llena un hueco, en el acto;
 *   - D679: control de congestión NewReno (RFC 5681/6582) con ventana inicial
 *     de 10 segmentos (RFC 6928); con SACK, la recuperación reenvía solo los
 *     huecos y cuenta lo que hay en vuelo como la RFC 6675; sin SACK, NewReno
 *     clásico (un segmento por ACK parcial);
 *   - D679: marcas de tiempo (RFC 7323): RTT también en los reenvíos y PAWS;
 *   - cierre por los dos lados (FIN) y RST; sin TIME-WAIT: la conexión se
 *     va cuando los dos FIN están confirmados (o 10 s después de cerrarla).
 * Opciones: MSS, escala de ventana, SACK y marcas de tiempo. Sin "keep-alive". */
#include "rede.h"
#include "abi.h"
#include "console.h"
#include "memoria.h"
#include "processo.h"
#include "relogio.h"
#include "sistema.h"
#include "texto.h"
#include "aleatorio.h"
#include "info_hardware.h"
#include "prazo.h"

#define CONEXOES   32
/* D437/D679: anillos grandes para no parar al emisor esperando confirmaciones: la ventana es
 * lo que cabe en el anillo, y por una ida y vuelta de 50 ms solo pasa una ventana (128 KB ->
 * 2,6 MB/s). Potencias de 2. El tamaño se elige con la memoria baja libre (buffers()); si no
 * hay memoria seguida para el grande, la mitad, hasta los mínimos de antes. */
#define RX_TAM_MAX   524288
#define RX_TAM_MIN   32768
#define TX_TAM_MIN   16384
#define FORA_MAX     8      /* D679: bloques fuera de orden que se recuerdan (recepción) */
#define SACADOS_MAX  8      /* D679: bloques que el otro lado confirmó por SACK (envío) */
#define CWND_MAX     (8u << 20)
#define ACK_ATRASO   (TIQUES_POR_SEGUNDO * 4 / 100)   /* 40 ms */
#define TCP_LOG_MAX  8      /* conexões que deixam a linha «[REDE] TCP» no registro */
#define RTO_MIN    (TIQUES_POR_SEGUNDO / 5)    /* 200 ms */
#define RTO_MAX    (10 * TIQUES_POR_SEGUNDO)
#define TENTATIVAS 8

#define F_FIN 0x01
#define F_SYN 0x02
#define F_RST 0x04
#define F_PSH 0x08
#define F_ACK 0x10

enum { T_LIVRE, T_ESCUTA, T_SYN_ENVIADO, T_SYN_RECEBIDO, T_ESTABELECIDA, T_FECHADA };

typedef struct { uint32_t ini, fim; } bloco_t;   /* D679: [ini, fim) en números de secuencia */

/* D679: las opciones de un segmento que llega. */
typedef struct {
    int      mss, escala;         /* -1 = no vino */
    bool     sack_perm, ts;
    uint32_t tsval, tsecr;
    int      n_sack;
    bloco_t  sack[4];
} opcoes_t;

typedef struct tcp_conexao {
    int      estado;
    int      erro;                /* <0: a conexão caiu (recusada, sem resposta...) */
    bool     com_socket;          /* ainda tem um socket (descritor) apontando para ela */
    int      pid;                 /* dono, para o INFO_CONEXOES */
    struct tcp_conexao *pai;      /* escuta que a criou, até ser aceita */
    bool     na_fila;             /* estabelecida, esperando o aceitar */
    int      fila_max;            /* escuta: quantas podem esperar */
    uint32_t ip;
    /* D445: la dirección local de la conexión (la que se usó al abrirla o a la que llegó el SYN):
     * los segmentos salen con ella y por su interfaz, aunque cambie la ruta por defecto. 0 = la de
     * la ruta (rede_origem_para). */
    uint32_t ip_local;
    uint16_t porta_local, porta_remota;
    uint32_t iss, snd_una, snd_nxt, rcv_nxt;
    uint32_t janela_remota, mss, janela_anunciada;
    uint8_t *rx; uint32_t rx_ini, rx_qtd, rx_tam;
    uint8_t *tx; uint32_t tx_ini, tx_qtd, tx_tam;   /* bytes a partir de snd_una (não confirmados + não enviados) */
    /* D437: escala de janela (RFC 7323). esc_env: a nossa (o que anunciamos vai >> esc_env);
     * esc_rec: a do outro lado (a janela dele vem << esc_rec). Ambas 0 se não foi negociada. */
    uint8_t  esc_env, esc_rec;
    bool     esc_oferecer;        /* o nosso SYN (ou SYN+ACK) leva a opção */
    /* D437: ACK retrasado e envio travado pela placa. */
    bool     ack_pendente;        /* um segmento em ordem ainda sem ACK */
    uint32_t ack_em;              /* o tique em que o ACK pendente sai de qualquer jeito */
    uint32_t seg_cheio;           /* o maior segmento recebido (a partir de 536): é o "cheio" */
    bool     envio_travado;       /* a placa (ou o lo, ou o túnel) recusou: tenta de novo no tique */
    bool     fin_recebido, fechar_pedido, fin_enviado;
    uint32_t rto, reenviar_em, desistir_em;
    int      tentativas;
    bool     medindo;             /* RTT: um segmento por vez (Karn) */
    uint32_t medindo_seq, medindo_desde;   /* D679: medindo_desde en ms */
    int32_t  srtt, rttvar;        /* D679: en ms, x8 y x4 */
    uint32_t acks_repetidos;
    uint32_t rx_total, tx_total;  /* bytes recebidos e confirmados (INFO_SOCKETS, D079) */
    /* D679: SACK y marcas de tiempo. *_oferecer: nuestro SYN (o SYN+ACK) lleva la opción;
     * *_ok: negociada por los dos lados. */
    bool     sack_oferecer, ts_oferecer, sack_ok, ts_ok;
    uint32_t ts_recente;          /* TS.Recent: la marca del otro lado que devolvemos */
    uint32_t ts_desvio;           /* nuestras marcas = ms + desvío al azar (RFC 7323, 7.1) */
    uint32_t ultimo_ack_env;      /* Last.ACK.sent: el rcv_nxt del último ACK mandado */
    /* D679: recepción fuera de orden: bloques [ini, fim) por encima de rcv_nxt, ya copiados en su
     * sitio del anillo; [0] es el más reciente (el primero que se anuncia, RFC 2018). */
    bloco_t  fora[FORA_MAX];
    uint8_t  n_fora;
    bool     fin_fora;            /* llegó un FIN detrás de un hueco: vale cuando rcv_nxt llegue a él */
    uint32_t fin_fora_seq;
    /* D679: emisión. snd_max: el mayor número enviado (tras un RTO snd_nxt vuelve atrás).
     * cwnd/ssthresh en bytes; smss: los datos de un segmento lleno (MSS menos las marcas). */
    uint32_t snd_max, cwnd, ssthresh, smss, ca_acum;
    bool     recuperando;         /* recuperación rápida (RFC 6582/6675) */
    uint32_t recuperar_ate;       /* "recover": la recuperación acaba con un ACK que llegue aquí */
    uint32_t reenv_ptr;           /* en la recuperación: hasta dónde se reenviaron los huecos */
    bloco_t  sacados[SACADOS_MAX];   /* lo que el otro lado confirmó por SACK, ordenado */
    uint8_t  n_sacados;
    uint32_t ultimo_envio;        /* tique del último segmento con datos (reinicio tras inactividad) */
    bool     local;               /* el otro lado es esta máquina (127.x o una dirección nuestra): sin congestión */
    uint32_t reenvios;            /* segmentos reenviados (registro) */
    uint16_t n_rto, n_recuperacoes;   /* plazos vencidos y recuperaciones rápidas (registro) */
    uint32_t fora_recebidos;      /* segmentos guardados fuera de orden (registro) */
} tcp_t;

static tcp_t conexoes[CONEXOES];

static uint32_t agora(void) { return relogio_tiques(); }
static bool antes(uint32_t a, uint32_t b) { return (int32_t)(a - b) < 0; }   /* comparação de sequência com volta */
static bool passou(uint32_t t) { return (int32_t)(agora() - t) >= 0; }

/* D679: milisegundos desde el arranque por el TSC (los tiques son de 10 ms); sin TSC medido, los
 * tiques. Nunca va hacia atrás (con SMP, el TSC de otra CPU podría ir un poco por detrás). */
static uint32_t ms_agora(void)
{
    static uint32_t ultimo;
    uint32_t khz = hw_tsc_khz();
    uint32_t v = khz ? (uint32_t)(prazo_tsc() / khz) : agora() * (1000u / TIQUES_POR_SEGUNDO);
    if ((int32_t)(v - ultimo) < 0) v = ultimo;
    ultimo = v;
    return v;
}

static uint32_t ts_valor(const tcp_t *c) { return ms_agora() + c->ts_desvio; }

/* ------------------------------------------------------------ envio */

static uint32_t origem_de(const tcp_t *c) { return c->ip_local ? c->ip_local : rede_origem_para(c->ip); }

/* D679: cuántos bloques SACK caben en un segmento (con las marcas de tiempo, 3; sin ellas, 4). */
static uint32_t sack_a_anunciar(const tcp_t *c)
{
    if (!c->sack_ok || !c->n_fora) return 0;
    uint32_t max = c->ts_ok ? 3 : 4;
    return c->n_fora < max ? c->n_fora : max;
}

/* D679: el tamaño de las opciones de un segmento de datos (lo que se le quita al MSS, RFC 6691). */
static uint32_t opcoes_dados(const tcp_t *c)
{
    uint32_t n = sack_a_anunciar(c);
    return (c->ts_ok ? 12 : 0) + (n ? 4 + 8 * n : 0);
}

/* D679: escribe las opciones (múltiplo de 4, como mucho 40 bytes) y devuelve su tamaño.
 * SYN: MSS, SACK permitido y marcas de tiempo (juntos, como Linux), escala. Resto: marcas de
 * tiempo si se negociaron y, en los ACK, los bloques SACK de lo que tenemos fuera de orden. */
static uint32_t montar_opcoes(uint8_t *o, uint8_t flags, uint32_t ip, const tcp_t *c)
{
    uint32_t k = 0;
    if (flags & F_SYN) {
        o[k++] = 2; o[k++] = 4; poe16(o + k, (uint16_t)rede_mss_para(ip)); k += 2;   /* MSS (D363: menor por el túnel) */
        bool sack = c && c->sack_oferecer, ts = c && c->ts_oferecer;
        if (sack && ts) { o[k++] = 4; o[k++] = 2; }
        else if (sack) { o[k++] = 1; o[k++] = 1; o[k++] = 4; o[k++] = 2; }
        else if (ts) { o[k++] = 1; o[k++] = 1; }
        if (ts) { o[k++] = 8; o[k++] = 10; poe32(o + k, ts_valor(c)); poe32(o + k + 4, c->ts_recente); k += 8; }
        if (c && c->esc_oferecer) { o[k++] = 1; o[k++] = 3; o[k++] = 3; o[k++] = c->esc_env; }   /* D437 */
        return k;
    }
    if (!c || (flags & F_RST)) return 0;
    if (c->ts_ok) {
        o[k++] = 1; o[k++] = 1; o[k++] = 8; o[k++] = 10;
        poe32(o + k, ts_valor(c)); poe32(o + k + 4, c->ts_recente); k += 8;
    }
    uint32_t n = (flags & F_ACK) ? sack_a_anunciar(c) : 0;
    if (n) {
        o[k++] = 1; o[k++] = 1; o[k++] = 5; o[k++] = (uint8_t)(2 + 8 * n);
        for (uint32_t i = 0; i < n; i++) { poe32(o + k, c->fora[i].ini); poe32(o + k + 4, c->fora[i].fim); k += 8; }
    }
    return k;
}

/* Monta e manda um segmento com "n" bytes do anel de envio a partir de
 * "desloc" (contado de snd_una). origem: a dirección local (0 = a da rota). */
static bool segmento_para(uint32_t origem, uint32_t ip, uint16_t pl, uint16_t pr, uint32_t seq, uint32_t ack, uint8_t flags,
                          uint16_t janela, const tcp_t *c, uint32_t desloc, uint32_t n)
{
    if (!origem) origem = rede_origem_para(ip);
    uint8_t *t = rede_carga();
    uint32_t cab = 20 + montar_opcoes(t + 20, flags, ip, c);
    poe16(t, pl);
    poe16(t + 2, pr);
    poe32(t + 4, seq);
    poe32(t + 8, (flags & F_ACK) ? ack : 0);
    t[12] = (uint8_t)((cab / 4) << 4);
    t[13] = flags;
    poe16(t + 14, janela);
    poe16(t + 16, 0);
    poe16(t + 18, 0);
    for (uint32_t i = 0; i < n; i++) t[cab + i] = c->tx[(c->tx_ini + desloc + i) & (c->tx_tam - 1)];
    poe16(t + 16, soma_pseudo(origem, ip, IP_TCP, t, cab + n));
    return ip_enviar_de(origem, ip, IP_TCP, cab + n) && !rede_envio_recusado();
}

/* Devolve false se a placa (ou o lo, ou o túnel) recusou o segmento por estar cheia. */
static bool segmento(tcp_t *c, uint32_t seq, uint8_t flags, uint32_t desloc, uint32_t n)
{
    uint32_t livre = c->rx_tam - c->rx_qtd;
    uint32_t janela;
    if (flags & F_SYN) {                          /* a janela do SYN nunca vai escalada */
        janela = livre > 65535 ? 65535 : livre;
        c->janela_anunciada = janela;
    } else {
        janela = livre >> c->esc_env;
        if (janela > 65535) janela = 65535;
        c->janela_anunciada = janela << c->esc_env;
    }
    if (flags & F_ACK) { c->ack_pendente = false; c->ultimo_ack_env = c->rcv_nxt; }   /* este segmento já confirma tudo */
    bool ok = segmento_para(origem_de(c), c->ip, c->porta_local, c->porta_remota, seq, c->rcv_nxt, flags,
                            (uint16_t)janela, c, desloc, n);
    /* D679: un ACK sin datos que la tarjeta (o la cola del «lo») no aceptó se repite en el próximo
     * tique: con control de congestión, un ACK perdido puede dejar al otro lado esperando el RTO. */
    if (!ok && flags == F_ACK && !n) { c->ack_pendente = true; c->ack_em = agora(); }
    return ok;
}

/* Resposta a um segmento que não pertence a nenhuma conexão (RFC 793). */
/* D445: destino = a dirección a la que llegó (la respuesta sale con ella). */
static void rst_responder(uint32_t origem, uint32_t destino, const uint8_t *t, uint32_t tam_dados)
{
    uint8_t flags = t[13];
    if (flags & F_RST) return;
    uint16_t po = be16(t), pd = be16(t + 2);
    uint32_t local = rede_eh_local(destino) && (destino >> 24) != 127 ? destino : 0;
    if (flags & F_ACK) segmento_para(local, origem, pd, po, be32(t + 8), 0, F_RST, 0, NULL, 0, 0);
    else {
        uint32_t ack = be32(t + 4) + tam_dados + ((flags & F_SYN) ? 1 : 0) + ((flags & F_FIN) ? 1 : 0);
        segmento_para(local, origem, pd, po, 0, ack, F_RST | F_ACK, 0, NULL, 0, 0);
    }
}

static void armar_reenvio(tcp_t *c) { c->reenviar_em = agora() + c->rto; }

/* ------------------------------------------------------------ D679: SACK del otro lado */

/* ¿El byte s ya lo tiene el otro lado (SACK)? Si sí, *fim = el final de ese bloque. */
static bool em_sacado(const tcp_t *c, uint32_t s, uint32_t *fim)
{
    for (uint32_t i = 0; i < c->n_sacados; i++)
        if (!antes(s, c->sacados[i].ini) && antes(s, c->sacados[i].fim)) { *fim = c->sacados[i].fim; return true; }
    return false;
}

/* El principio del primer bloque confirmado por SACK por encima de s (0 en *ini si no hay). */
static bool proximo_sacado(const tcp_t *c, uint32_t s, uint32_t *ini)
{
    bool achou = false;
    for (uint32_t i = 0; i < c->n_sacados; i++)
        if (antes(s, c->sacados[i].ini) && (!achou || antes(c->sacados[i].ini, *ini))) { *ini = c->sacados[i].ini; achou = true; }
    return achou;
}

/* Bytes confirmados por SACK dentro de [a, b). */
static uint32_t sacados_entre(const tcp_t *c, uint32_t a, uint32_t b)
{
    uint32_t total = 0;
    for (uint32_t i = 0; i < c->n_sacados; i++) {
        uint32_t x = antes(c->sacados[i].ini, a) ? a : c->sacados[i].ini;
        uint32_t y = antes(b, c->sacados[i].fim) ? b : c->sacados[i].fim;
        if (antes(x, y)) total += y - x;
    }
    return total;
}

/* El mayor byte confirmado por SACK (snd_una si no hay ninguno). */
static uint32_t sack_alto(const tcp_t *c)
{
    uint32_t a = c->snd_una;
    for (uint32_t i = 0; i < c->n_sacados; i++)
        if (antes(a, c->sacados[i].fim)) a = c->sacados[i].fim;
    return a;
}

/* Lo que está en la red (RFC 6675, "pipe"): lo enviado y sin confirmar, menos lo confirmado por
 * SACK y, en la recuperación, menos los huecos que aún no se reenviaron (se dan por perdidos). */
static uint32_t em_rede(const tcp_t *c)
{
    uint32_t voo = c->snd_nxt - c->snd_una;
    if (!c->n_sacados) return voo;
    uint32_t s = sacados_entre(c, c->snd_una, c->snd_nxt);
    voo = voo > s ? voo - s : 0;
    if (c->recuperando) {
        uint32_t alto = sack_alto(c), de = antes(c->reenv_ptr, c->snd_una) ? c->snd_una : c->reenv_ptr;
        if (antes(c->snd_nxt, alto)) alto = c->snd_nxt;
        if (antes(de, alto)) {
            uint32_t perdidos = (alto - de) - sacados_entre(c, de, alto);
            voo = voo > perdidos ? voo - perdidos : 0;
        }
    }
    return voo;
}

/* Guarda los bloques SACK de un ACK (los que caen en lo enviado y sin confirmar), juntando los que
 * se tocan. Devuelve true si confirman algo que no se sabía (cuenta como ACK repetido, RFC 6675). */
static bool registrar_sack(tcp_t *c, const opcoes_t *o)
{
    bool novo = false;
    for (int j = 0; j < o->n_sack; j++) {
        uint32_t ini = o->sack[j].ini, fim = o->sack[j].fim;
        if (!antes(ini, fim) || !antes(c->snd_una, fim) || antes(c->snd_max, fim)) continue;   /* fuera de lo enviado */
        if (antes(ini, c->snd_una)) ini = c->snd_una;
        if (sacados_entre(c, ini, fim) != fim - ini) novo = true;
        /* Junta con los que se solapan o se tocan. */
        for (uint32_t i = 0; i < c->n_sacados;) {
            bloco_t *b = &c->sacados[i];
            if (antes(b->fim, ini) || antes(fim, b->ini)) { i++; continue; }
            if (antes(b->ini, ini)) ini = b->ini;
            if (antes(fim, b->fim)) fim = b->fim;
            *b = c->sacados[--c->n_sacados];
        }
        if (c->n_sacados < SACADOS_MAX) c->sacados[c->n_sacados++] = (bloco_t){ ini, fim };
    }
    return novo;
}

/* El ACK acumulado subió: fuera lo que ya está por debajo de snd_una. */
static void podar_sack(tcp_t *c)
{
    for (uint32_t i = 0; i < c->n_sacados;) {
        bloco_t *b = &c->sacados[i];
        if (!antes(c->snd_una, b->fim)) { *b = c->sacados[--c->n_sacados]; continue; }
        if (antes(b->ini, c->snd_una)) b->ini = c->snd_una;
        i++;
    }
}

/* Recuperación: reenvía el primer hueco desde reenv_ptr (lo no confirmado por debajo del mayor byte
 * confirmado por SACK; sin SACK, solo el primer segmento sin confirmar). 1 = enviado, 0 = no hay
 * hueco, -1 = la tarjeta no lo aceptó. */
static int reenviar_buraco(tcp_t *c)
{
    uint32_t s = antes(c->reenv_ptr, c->snd_una) ? c->snd_una : c->reenv_ptr, fim;
    uint32_t alto = c->sack_ok ? sack_alto(c) : c->snd_una + 1;
    while (em_sacado(c, s, &fim)) s = fim;
    if (!antes(s, alto) || !antes(s, c->snd_max)) return 0;
    uint32_t dados_fim = c->snd_una + c->tx_qtd;   /* el número que sigue al último byte (el del FIN) */
    if (!antes(s, dados_fim)) {
        if (!c->fin_enviado && !(c->fechar_pedido && antes(dados_fim, c->snd_max))) return 0;
        if (!segmento(c, s, F_FIN | F_ACK, 0, 0)) return -1;
        c->reenv_ptr = s + 1;
        c->reenvios++;
        return 1;
    }
    uint32_t n = dados_fim - s, lim = c->mss - opcoes_dados(c), prox;
    if (n > lim) n = lim;
    if (proximo_sacado(c, s, &prox) && n > prox - s) n = prox - s;
    if (antes(c->snd_max, s + n)) n = c->snd_max - s;
    if (!segmento(c, s, F_ACK | F_PSH, s - c->snd_una, n)) return -1;
    c->reenv_ptr = s + n;
    c->reenvios++;
    if (!c->ts_ok) c->medindo = false;   /* Karn: sin marcas de tiempo, el RTT de un reenvío no vale */
    return 1;
}

/* La ventana inicial (RFC 6928): 10 segmentos, sin pasar de 14600 bytes salvo que 2 sean más. */
static uint32_t janela_inicial(const tcp_t *c)
{
    uint32_t iw = 10 * c->smss, lim = 2 * c->smss > 14600 ? 2 * c->smss : 14600;
    return iw < lim ? iw : lim;
}

/* D679: la ventana de congestión que vale. Hacia esta misma máquina (el bucle local) no hay red que
 * congestionar: la cola del «lo» (32 tramas) ya frena al emisor (envío detenido, D437), y con el
 * ACK retrasado una ventana pequeña lo dejaría en unos MB/s (antes de la D679 pasaba de 200 MB/s). */
static uint32_t janela_cong(const tcp_t *c) { return c->local ? CWND_MAX : c->cwnd; }

/* Manda o que cabe na janela do outro lado e na de congestão; depois dos dados, o FIN. */
static void enviar_pendente(tcp_t *c)
{
    if (c->estado != T_ESTABELECIDA) return;
    c->envio_travado = false;
    /* D679: tras un rato sin enviar, la red puede haber cambiado: vuelve a la ventana inicial
     * (RFC 5681, 4.1). */
    if (c->snd_nxt == c->snd_una && c->ultimo_envio && (agora() - c->ultimo_envio) > c->rto && c->cwnd > janela_inicial(c))
        c->cwnd = janela_inicial(c);
    /* D679: en la recuperación con SACK, primero los huecos (lo que se da por perdido). */
    if (c->recuperando && c->sack_ok) {
        while (em_rede(c) + c->smss <= janela_cong(c)) {
            int r = reenviar_buraco(c);
            if (r < 0) { c->envio_travado = true; if (!c->reenviar_em) armar_reenvio(c); return; }
            if (r == 0) break;
        }
    }
    for (;;) {
        uint32_t em_voo = c->snd_nxt - c->snd_una - (c->fin_enviado ? 1 : 0);
        if (em_voo >= c->tx_qtd) break;
        uint32_t fim, prox;
        /* D679: tras un RTO se vuelve atrás; lo que el otro lado ya tiene (SACK) se salta. */
        if (antes(c->snd_nxt, c->snd_max) && em_sacado(c, c->snd_nxt, &fim)) {
            uint32_t dados_fim = c->snd_una + c->tx_qtd;
            c->snd_nxt = antes(dados_fim, fim) ? dados_fim : fim;
            continue;
        }
        uint32_t janela = c->janela_remota > em_voo ? c->janela_remota - em_voo : 0;
        uint32_t n = c->tx_qtd - em_voo, lim = c->mss - opcoes_dados(c);
        if (n > lim) n = lim;
        if (n > janela) n = janela;
        if (!n) {
            /* Janela zero: a sonda sai quando o prazo vencer (tcp_tique). */
            if (!c->reenviar_em) armar_reenvio(c);
            break;
        }
        /* D679: la ventana de congestión. Si no cabe, sale con el próximo ACK (siempre hay algo en
         * vuelo: cwnd nunca baja de un segmento). */
        uint32_t na_rede = em_rede(c);
        if (na_rede + n > janela_cong(c) && na_rede) break;
        if (antes(c->snd_nxt, c->snd_max) && proximo_sacado(c, c->snd_nxt, &prox) && n > prox - c->snd_nxt)
            n = prox - c->snd_nxt;
        if (!segmento(c, c->snd_nxt, F_ACK | F_PSH, em_voo, n)) {
            /* D437: a placa está cheia: o resto sai com o próximo ACK ou no próximo tique, sem
             * gastar o prazo de reenvio (o segmento não saiu). */
            c->envio_travado = true;
            if (!c->reenviar_em) armar_reenvio(c);
            return;
        }
        if (!c->reenviar_em) armar_reenvio(c);
        bool novo = !antes(c->snd_nxt, c->snd_max);
        if (!novo) c->reenvios++;
        /* RTT: un segmento cada vez; sin marcas de tiempo, nunca uno reenviado (Karn). */
        if (!c->medindo && (novo || c->ts_ok)) { c->medindo = true; c->medindo_seq = c->snd_nxt; c->medindo_desde = ms_agora(); }
        c->snd_nxt += n;
        if (antes(c->snd_max, c->snd_nxt)) c->snd_max = c->snd_nxt;
        c->ultimo_envio = agora();
    }
    uint32_t em_voo = c->snd_nxt - c->snd_una;
    if (c->fechar_pedido && !c->fin_enviado && em_voo == c->tx_qtd) {
        if (!segmento(c, c->snd_nxt, F_FIN | F_ACK, 0, 0)) {
            /* D679: como los datos: si la tarjeta (o la cola del «lo») no lo aceptó, sale en el tique
             * siguiente o con el próximo ACK, no al vencer el RTO. */
            c->envio_travado = true;
            if (!c->reenviar_em) armar_reenvio(c);
            return;
        }
        if (!c->reenviar_em) armar_reenvio(c);
        c->snd_nxt++;
        if (antes(c->snd_max, c->snd_nxt)) c->snd_max = c->snd_nxt;
        c->fin_enviado = true;
    }
}

/* ------------------------------------------------------------ vida da conexão */

static tcp_t *nova(void)
{
    for (int i = 0; i < CONEXOES; i++)
        if (conexoes[i].estado == T_LIVRE) {
            tcp_t *c = &conexoes[i];
            memset(c, 0, sizeof *c);
            return c;
        }
    return NULL;
}

static uint8_t escala_para(uint32_t tam)
{
    uint8_t e = 0;
    while ((tam >> e) > 65535 && e < 14) e++;
    return e;
}

static bool buffers(tcp_t *c)
{
    /* D679: el anillo de recepción según la memoria baja libre (32 conexiones con el más grande
     * son 24 MB): 512 KB con más de 128 MB libres, 256 KB con más de 32 MB, 128 KB si no; el de
     * envío, la mitad. Sin memoria seguida para uno, la mitad, hasta los mínimos (32/16 KB). */
    uint32_t livres = memfisica_livres();
    uint32_t rx = livres > 32768 ? RX_TAM_MAX : livres > 8192 ? RX_TAM_MAX / 2 : RX_TAM_MAX / 4;
    for (c->rx_tam = rx; c->rx_tam >= RX_TAM_MIN; c->rx_tam /= 2)
        if ((c->rx = kmalloc(c->rx_tam))) break;
    for (c->tx_tam = rx / 2; c->tx_tam >= TX_TAM_MIN; c->tx_tam /= 2)
        if ((c->tx = kmalloc(c->tx_tam))) break;
    c->esc_env = escala_para(c->rx_tam);
    c->seg_cheio = 536;
    if (c->rx && c->tx) return true;
    if (c->rx) kfree(c->rx);
    if (c->tx) kfree(c->tx);
    c->rx = c->tx = NULL;
    return false;
}

/* Despierta a quien espera en esta conexión y avisa de la actividad de la red
 * a quien espera en varios sockets a la vez (SIS_ESPERAR_REDE, D117). */
static void despertar(const tcp_t *c)
{
    acordar(c);
    rede_atividade();
}

/* D679: al acabar una conexión con pérdidas, una línea en el registro (para mirar con dmesg en las
 * máquinas reales): lo reenviado, los RTO, las recuperaciones rápidas, lo recibido fuera de orden
 * y la ventana de congestión y el RTT al final. Como mucho TCP_LOG_MAX conexiones. */
static void registrar_fim(const tcp_t *c)
{
    static int registradas;
    if (!c->reenvios && !c->n_rto && !c->fora_recebidos) return;
    if (c->estado == T_ESCUTA || registradas >= TCP_LOG_MAX) return;
    registradas++;
    klog("[REDE] TCP %u.%u.%u.%u:%u fin: %u KB recibidos (%u segmentos fuera de orden), %u KB enviados, %u reenvíos, "
         "%u RTO, %u recuperaciones; cwnd %u KB, RTT %u ms\n",
         c->ip >> 24, (c->ip >> 16) & 255, (c->ip >> 8) & 255, c->ip & 255, c->porta_remota, c->rx_total / 1024,
         c->fora_recebidos, c->tx_total / 1024, c->reenvios, c->n_rto, c->n_recuperacoes, c->cwnd / 1024,
         (uint32_t)(c->srtt >> 3));
}

static void liberar(tcp_t *c)
{
    registrar_fim(c);
    if (c->rx) kfree(c->rx);
    if (c->tx) kfree(c->tx);
    despertar(c);
    memset(c, 0, sizeof *c);
}

static bool solta(const tcp_t *c) { return !c->com_socket && !c->pai; }

static void cair(tcp_t *c, int erro)
{
    if (!c->erro) c->erro = erro;
    c->estado = T_FECHADA;
    c->reenviar_em = 0;
    despertar(c);
    if (c->pai) despertar(c->pai);
    if (solta(c)) liberar(c);
}

/* Número de sequência inicial imprevisível (D061): sem ele, quem está na
 * rede pode adivinhar o próximo e injetar segmentos numa conexão. */
static uint32_t isn(void)
{
    return aleatorio_u32();
}

uint16_t tcp_porta_livre(void)
{
    static uint16_t proxima;
    for (int t = 0; t < 16000; t++) {
        uint16_t p = (uint16_t)(32768 + (proxima++ + agora()) % 7000);   /* 32768-39767; o UDP usa 40000+ */
        bool usada = false;
        for (int i = 0; i < CONEXOES && !usada; i++)
            if (conexoes[i].estado != T_LIVRE && conexoes[i].porta_local == p) usada = true;
        if (!usada) return p;
    }
    return 0;
}

/* ------------------------------------------------------------ chegada */

/* D679: lee las opciones de un segmento: MSS, escala (D437), SACK permitido, marcas de tiempo y
 * bloques SACK. Una opción mal formada corta la lectura (lo leído hasta ahí vale). */
static void ler_opcoes(const uint8_t *t, uint32_t cab, opcoes_t *o)
{
    memset(o, 0, sizeof *o);
    o->mss = -1;
    o->escala = -1;
    for (uint32_t i = 20; i < cab;) {
        uint8_t tipo = t[i];
        if (tipo == 0) break;
        if (tipo == 1) { i++; continue; }
        if (i + 1 >= cab) break;
        uint32_t l = t[i + 1];
        if (l < 2 || i + l > cab) break;
        if (tipo == 2 && l == 4) o->mss = be16(t + i + 2);
        else if (tipo == 3 && l == 3) o->escala = t[i + 2] > 14 ? 14 : t[i + 2];   /* RFC 7323: como mucho 14 */
        else if (tipo == 4 && l == 2) o->sack_perm = true;
        else if (tipo == 8 && l == 10) { o->ts = true; o->tsval = be32(t + i + 2); o->tsecr = be32(t + i + 6); }
        else if (tipo == 5 && l >= 10 && (l - 2) % 8 == 0)
            for (uint32_t j = 0; j < (l - 2) / 8 && o->n_sack < 4; j++, o->n_sack++) {
                o->sack[o->n_sack].ini = be32(t + i + 2 + 8 * j);
                o->sack[o->n_sack].fim = be32(t + i + 6 + 8 * j);
            }
        i += l;
    }
}

/* D437: o que ficou combinado no SYN. Sem a opção dos dois lados, nenhuma escala. */
static void combinar_escala(tcp_t *c, int do_outro)
{
    if (do_outro < 0) { c->esc_env = 0; c->esc_rec = 0; c->esc_oferecer = false; }
    else { c->esc_rec = (uint8_t)do_outro; c->esc_oferecer = true; }
}

/* D679: lo que quedó negociado en el SYN (o el SYN+ACK): MSS, escala, SACK y marcas de tiempo
 * (cada una vale si la ofrecimos y el otro lado también), y la ventana de congestión inicial. */
static void combinar_syn(tcp_t *c, const opcoes_t *o)
{
    c->mss = o->mss < 0 ? 536 : (uint32_t)o->mss;
    if (c->mss > rede_mss_para(c->ip)) c->mss = rede_mss_para(c->ip);   /* D363: 1380 por el túnel */
    if (c->mss < 64) c->mss = 64;
    combinar_escala(c, o->escala);
    c->sack_ok = c->sack_oferecer && o->sack_perm;
    c->ts_ok = c->ts_oferecer && o->ts;
    if (c->ts_ok) c->ts_recente = o->tsval;
    c->smss = c->mss - (c->ts_ok ? 12 : 0);
    c->local = (c->ip >> 24) == 127 || rede_eh_local(c->ip);
    c->cwnd = janela_inicial(c);
    c->ssthresh = CWND_MAX;
}

static void registrar_conexao(const tcp_t *c)
{
    static int registradas;
    if (registradas >= TCP_LOG_MAX) return;
    registradas++;
    klog("[REDE] TCP %u.%u.%u.%u:%u: MSS %u, ventana %u KB%s (escala %u, la del otro lado %u), envío %u KB%s%s\n",
         c->ip >> 24, (c->ip >> 16) & 255, (c->ip >> 8) & 255, c->ip & 255, c->porta_remota, c->mss,
         c->rx_tam / 1024, c->esc_oferecer ? " con escala de ventana" : " sin escala de ventana",
         c->esc_env, c->esc_rec, c->tx_tam / 1024, c->sack_ok ? ", SACK" : "", c->ts_ok ? ", marcas de tiempo" : "");
}

/* RTO de la RFC 6298 (en ms; el plazo se arma en tiques, redondeando hacia arriba). */
static void amostra_rtt(tcp_t *c, int32_t ms)
{
    if (ms < 0 || ms > 60000) return;   /* TSC de otra CPU o marca rara: no vale */
    if (ms == 0) ms = 1;
    if (c->srtt == 0) { c->srtt = ms * 8; c->rttvar = ms * 2; }
    else {
        int32_t delta = ms - (c->srtt >> 3);
        c->srtt += delta;
        if (c->srtt <= 0) c->srtt = 1;
        if (delta < 0) delta = -delta;
        c->rttvar += delta - (c->rttvar >> 2);
    }
    uint32_t var = (uint32_t)c->rttvar < 1000u / TIQUES_POR_SEGUNDO ? 1000u / TIQUES_POR_SEGUNDO : (uint32_t)c->rttvar;
    uint32_t rto_ms = (uint32_t)(c->srtt >> 3) + var;
    uint32_t rto = (rto_ms * TIQUES_POR_SEGUNDO + 999) / 1000;
    c->rto = rto < RTO_MIN ? RTO_MIN : rto > RTO_MAX ? RTO_MAX : rto;
}

/* Una muestra por ida y vuelta: cuando el ACK pasa del segmento que se está midiendo. Con marcas
 * de tiempo, la muestra es la marca devuelta (vale también tras un reenvío). */
static void medir_rtt(tcp_t *c, uint32_t ack, const opcoes_t *o)
{
    if (!c->medindo || !antes(c->medindo_seq, ack)) return;
    c->medindo = false;
    if (c->ts_ok && o->ts && o->tsecr) amostra_rtt(c, (int32_t)(ts_valor(c) - o->tsecr));
    else amostra_rtt(c, (int32_t)(ms_agora() - c->medindo_desde));
}

/* Uma escuta recebeu um SYN: cria a conexão filha em SYN_RECEBIDO. */
static void aceitar_syn(tcp_t *e, uint32_t origem, uint32_t destino, const uint8_t *t, uint32_t cab)
{
    int na_fila = 0;
    for (int i = 0; i < CONEXOES; i++)
        if (conexoes[i].estado != T_LIVRE && conexoes[i].pai == e) na_fila++;
    if (na_fila >= e->fila_max) return;   /* fila cheia: o outro lado repete o SYN depois */
    tcp_t *c = nova();
    if (!c || !buffers(c)) { if (c) c->estado = T_LIVRE; return; }
    c->estado = T_SYN_RECEBIDO;
    c->pai = e;
    c->pid = e->pid;
    c->ip = origem;
    c->ip_local = (destino >> 24) == 127 ? 0 : destino;   /* D445: responde con la dirección a la que llamaron */
    c->porta_local = e->porta_local;
    c->porta_remota = be16(t);
    c->rcv_nxt = be32(t + 4) + 1;
    c->iss = isn();
    c->snd_una = c->iss;
    c->snd_nxt = c->snd_max = c->iss + 1;
    c->recuperar_ate = c->iss;
    c->janela_remota = be16(t + 14);
    opcoes_t o;
    ler_opcoes(t, cab, &o);
    /* D679: el SYN+ACK solo contesta las opciones que trajo el SYN. */
    c->sack_oferecer = o.sack_perm;
    c->ts_oferecer = o.ts;
    c->ts_desvio = aleatorio_u32();
    combinar_syn(c, &o);
    c->rto = TIQUES_POR_SEGUNDO;
    c->medindo_desde = ms_agora();   /* D679: el RTT del SYN+ACK (si no se reenvía) */
    segmento(c, c->iss, F_SYN | F_ACK, 0, 0);
    armar_reenvio(c);
}

/* D679: guarda un bloque fuera de orden [ini, fim) (los datos ya están en su sitio del anillo),
 * juntándolo con los que se tocan, y lo pone el primero (el más reciente). false = no hay sitio
 * para otro bloque suelto (el segmento se descarta, como antes). */
static bool guardar_fora(tcp_t *c, uint32_t ini, uint32_t fim)
{
    bloco_t novo = { ini, fim };
    bloco_t resto[FORA_MAX];
    uint32_t n = 0;
    for (uint32_t i = 0; i < c->n_fora; i++) {
        bloco_t b = c->fora[i];
        if (antes(b.fim, novo.ini) || antes(novo.fim, b.ini)) { resto[n++] = b; continue; }
        if (antes(b.ini, novo.ini)) novo.ini = b.ini;
        if (antes(novo.fim, b.fim)) novo.fim = b.fim;
    }
    if (n >= FORA_MAX) return false;
    c->fora[0] = novo;
    for (uint32_t i = 0; i < n; i++) c->fora[i + 1] = resto[i];
    c->n_fora = (uint8_t)(n + 1);
    return true;
}

/* D679: rcv_nxt avanzó: los bloques fuera de orden que empiezan en él (o antes) pasan a estar en
 * orden. Devuelve cuántos bytes se ganaron. */
static uint32_t juntar_fora(tcp_t *c)
{
    uint32_t ganho = 0;
    bool mudou = true;
    while (mudou) {
        mudou = false;
        for (uint32_t i = 0; i < c->n_fora; i++) {
            bloco_t b = c->fora[i];
            if (antes(c->rcv_nxt, b.ini)) continue;
            if (antes(c->rcv_nxt, b.fim)) {
                uint32_t d = b.fim - c->rcv_nxt;
                c->rx_qtd += d;
                c->rx_total += d;
                c->rcv_nxt = b.fim;
                ganho += d;
            }
            for (uint32_t j = i + 1; j < c->n_fora; j++) c->fora[j - 1] = c->fora[j];
            c->n_fora--;
            mudou = true;
            break;
        }
    }
    return ganho;
}

void tcp_receber(uint32_t origem, uint32_t destino, const uint8_t *t, uint32_t n)
{
    if (n < 20) return;
    uint32_t cab = (t[12] >> 4) * 4u;
    if (cab < 20 || cab > n) return;
    if (soma_pseudo(origem, destino, IP_TCP, t, n) != 0) return;

    uint16_t po = be16(t), pd = be16(t + 2);
    uint32_t seq = be32(t + 4), ack = be32(t + 8);
    uint8_t flags = t[13];
    const uint8_t *dados = t + cab;
    uint32_t tam = n - cab;
    if (po == 0 || pd == 0) return;

    tcp_t *c = NULL, *escuta = NULL;
    for (int i = 0; i < CONEXOES; i++) {
        tcp_t *x = &conexoes[i];
        if (x->estado == T_LIVRE || x->porta_local != pd) continue;
        if (x->estado == T_ESCUTA) escuta = x;
        else if (x->ip == origem && x->porta_remota == po) c = x;
    }
    if (!c || c->estado == T_FECHADA) {
        if (!c && escuta && (flags & (F_SYN | F_ACK | F_RST)) == F_SYN) { aceitar_syn(escuta, origem, destino, t, cab); return; }
        if (!c) rst_responder(origem, destino, t, tam);   /* porta fechada: "conexão recusada" para o outro lado */
        return;
    }
    opcoes_t o;
    ler_opcoes(t, cab, &o);

    if (c->estado == T_SYN_ENVIADO) {
        if ((flags & F_ACK) && ack != c->iss + 1) { if (!(flags & F_RST)) rst_responder(origem, destino, t, tam); return; }
        if (flags & F_RST) { if (flags & F_ACK) cair(c, ERRO_RECUSADA); return; }
        if (!(flags & F_SYN) || !(flags & F_ACK)) return;
        c->rcv_nxt = seq + 1;
        c->snd_una = c->snd_nxt = c->snd_max = ack;
        c->recuperar_ate = ack;
        c->janela_remota = be16(t + 14);
        combinar_syn(c, &o);
        c->estado = T_ESTABELECIDA;
        registrar_conexao(c);
        c->rto = TIQUES_POR_SEGUNDO;
        if (c->tentativas == 0) amostra_rtt(c, (int32_t)(ms_agora() - c->medindo_desde));   /* D679: RTT del SYN (sin reenvío, Karn) */
        c->tentativas = 0;
        c->reenviar_em = 0;
        segmento(c, c->snd_max, F_ACK, 0, 0);
        despertar(c);
        return;
    }

    /* RST: só vale com o número de sequência dentro da janela. */
    if (flags & F_RST) {
        if (seq == c->rcv_nxt || (!antes(seq, c->rcv_nxt) && antes(seq, c->rcv_nxt + c->janela_anunciada + 1))) {
            if (c->estado == T_SYN_RECEBIDO && c->pai) { c->pai = NULL; liberar(c); return; }
            cair(c, ERRO_CONEXAO_CAIU);
        }
        return;
    }
    /* D679: marcas de tiempo (RFC 7323, 5.3): un segmento con una marca más vieja que la última que
     * vale (PAWS) es un repetido de hace mucho: se descarta y se contesta con un ACK. TS.Recent se
     * actualiza con lo que llega en orden (SEG.SEQ <= Last.ACK.sent). */
    if (c->ts_ok && o.ts) {
        if (antes(o.tsval, c->ts_recente) && !(flags & F_SYN)) {
            if (tam || (flags & F_FIN)) segmento(c, c->snd_max, F_ACK, 0, 0);
            return;
        }
        if (!antes(c->ultimo_ack_env, seq)) c->ts_recente = o.tsval;
    }
    if (c->estado == T_SYN_RECEBIDO) {
        if ((flags & F_SYN) && !(flags & F_ACK)) {   /* o nosso SYN+ACK se perdeu */
            segmento(c, c->iss, F_SYN | F_ACK, 0, 0);
            return;
        }
        if (!(flags & F_ACK) || ack != c->iss + 1) { if (flags & F_ACK) rst_responder(origem, destino, t, tam); return; }
        c->snd_una = ack;
        c->recuperar_ate = ack;
        c->estado = T_ESTABELECIDA;
        c->rto = TIQUES_POR_SEGUNDO;
        if (c->tentativas == 0) amostra_rtt(c, (int32_t)(ms_agora() - c->medindo_desde));   /* D679: RTT del SYN+ACK */
        c->tentativas = 0;
        c->reenviar_em = 0;
        c->na_fila = true;
        registrar_conexao(c);
        if (c->pai) despertar(c->pai);
        /* continua: o ACK pode trazer dados */
    }

    if (flags & F_ACK) {
        uint32_t janela = (uint32_t)be16(t + 14) << c->esc_rec;   /* D437: fora do SYN, escalada */
        bool sack_novo = c->sack_ok && o.n_sack && registrar_sack(c, &o);
        if (antes(c->snd_una, ack) && !antes(c->snd_max, ack)) {   /* confirma algo novo */
            uint32_t dados_fim = c->snd_una + c->tx_qtd;           /* o número do FIN, se houver */
            uint32_t conf = ack - c->snd_una;
            if (conf > c->tx_qtd) conf = c->tx_qtd;                /* o FIN ocupa um número, não um byte */
            c->tx_ini = (c->tx_ini + conf) & (c->tx_tam - 1);
            c->tx_qtd -= conf;
            c->tx_total += conf;
            medir_rtt(c, ack, &o);
            uint32_t voo_antes = c->snd_nxt - c->snd_una;
            c->snd_una = ack;
            /* D679: tras un RTO snd_nxt volvió atrás; si el ACK lo pasa, lo que faltaba ya llegó. */
            if (antes(c->snd_nxt, ack)) {
                c->snd_nxt = ack;
                if (c->fechar_pedido && ack == dados_fim + 1) c->fin_enviado = true;
            }
            c->tentativas = 0;
            podar_sack(c);
            if (c->recuperando) {
                if (!antes(ack, c->recuperar_ate)) {
                    /* ACK completo (RFC 6582): fin de la recuperación, con cwnd = ssthresh sin
                     * soltar una ráfaga (lo que hay en vuelo más un segmento como mucho). */
                    uint32_t lim = em_rede(c) + c->smss;
                    c->cwnd = c->ssthresh < lim ? c->ssthresh : lim;
                    c->recuperando = false;
                    c->acks_repetidos = 0;
                } else if (!c->sack_ok) {
                    /* ACK parcial sin SACK (NewReno): reenvía el siguiente segmento perdido y
                     * desinfla la ventana lo confirmado (dejando un segmento). */
                    c->cwnd = c->cwnd > conf ? c->cwnd - conf : 0;
                    if (conf >= c->smss) c->cwnd += c->smss;
                    if (c->cwnd < c->smss) c->cwnd = c->smss;
                    c->reenv_ptr = c->snd_una;
                    reenviar_buraco(c);
                }
            } else {
                c->acks_repetidos = 0;
                /* D679: crecimiento (RFC 5681): arranque lento (como mucho 2 segmentos por ACK, RFC
                 * 3465) hasta ssthresh y luego un segmento por ventana. Solo si la ventana se estaba
                 * usando: un programa que manda poco no la infla. */
                if (voo_antes * 2 >= c->cwnd) {
                    if (c->cwnd < c->ssthresh) c->cwnd += conf < 2 * c->smss ? conf : 2 * c->smss;
                    else if ((c->ca_acum += conf) >= c->cwnd) { c->ca_acum -= c->cwnd; c->cwnd += c->smss; }
                    if (c->cwnd > CWND_MAX) c->cwnd = CWND_MAX;
                }
            }
            c->reenviar_em = c->snd_una == c->snd_max ? 0 : agora() + c->rto;
            despertar(c);                                            /* abriu espaço para escrever */
        } else if (ack == c->snd_una && tam == 0 && !(flags & (F_SYN | F_FIN)) && c->snd_max != c->snd_una &&
                   (janela == c->janela_remota || sack_novo)) {
            /* ACK repetido (con SACK: uno que confirma algo nuevo). En la recuperación sin SACK
             * infla la ventana (NewReno); fuera de ella, al tercero (o cuando lo confirmado por SACK
             * por encima de snd_una pasa de 3 segmentos, RFC 6675) entra en la recuperación, salvo
             * que el ACK no haya pasado aún de la anterior (RFC 6582). */
            c->acks_repetidos++;
            if (c->recuperando) {
                if (!c->sack_ok) c->cwnd += c->smss;
            } else if ((c->acks_repetidos >= 3 || (c->sack_ok && sacados_entre(c, c->snd_una, c->snd_max) > 2 * c->smss)) &&
                       !antes(c->snd_una, c->recuperar_ate)) {
                uint32_t voo = c->snd_max - c->snd_una;
                c->ssthresh = voo / 2 > 2 * c->smss ? voo / 2 : 2 * c->smss;
                c->cwnd = c->sack_ok ? c->ssthresh : c->ssthresh + 3 * c->smss;
                c->ca_acum = 0;
                c->recuperando = true;
                c->n_recuperacoes++;
                c->recuperar_ate = c->snd_max;
                c->reenv_ptr = c->snd_una;
                if (!c->ts_ok) c->medindo = false;
                /* La retransmisión rápida: el primer hueco sale ya (aunque la ventana no dé). */
                if (reenviar_buraco(c) < 0) c->envio_travado = true;
            }
        }
        c->janela_remota = janela;
    }

    bool responder = false, atrasar = false;
    if (tam || (flags & F_FIN)) {
        bool em_ordem = seq == c->rcv_nxt;
        bool havia_buracos = c->n_fora != 0;
        if (antes(seq, c->rcv_nxt)) {          /* repetido: aproveita só o que for novo */
            uint32_t pular = c->rcv_nxt - seq;
            if (pular > tam) { tam = 0; flags = (uint8_t)(flags & ~F_FIN); }   /* até o FIN já tinha vindo */
            else { dados += pular; tam -= pular; }
            seq = c->rcv_nxt;
        }
        if (seq == c->rcv_nxt && !c->fin_recebido) {
            if (!c->com_socket && !c->pai && tam) {   /* ninguém mais vai ler: corta */
                segmento(c, c->snd_max, F_RST | F_ACK, 0, 0);
                cair(c, ERRO_CONEXAO_CAIU);
                return;
            }
            uint32_t livre = c->rx_tam - c->rx_qtd, k = tam < livre ? tam : livre;
            for (uint32_t i = 0; i < k; i++) c->rx[(c->rx_ini + c->rx_qtd + i) & (c->rx_tam - 1)] = dados[i];
            c->rx_qtd += k;
            c->rx_total += k;
            c->rcv_nxt += k;
            if ((flags & F_FIN) && k == tam) { c->rcv_nxt++; c->fin_recebido = true; c->n_fora = 0; }
            /* D679: el segmento llenó un hueco: lo que estaba detrás pasa al programa. */
            if (c->n_fora) juntar_fora(c);
            if (c->fin_fora && !c->fin_recebido && c->rcv_nxt == c->fin_fora_seq) {
                c->rcv_nxt++;
                c->fin_recebido = true;
                c->n_fora = 0;
            }
            if (k || c->fin_recebido) despertar(c);
            /* D437: ACK retrasado só para um segmento cheio, novo, em ordem, que coube inteiro e
             * sem FIN; e no máximo um pendente (o segundo segmento cheio confirma os dois). O que
             * for pequeno (interativo, o fim de uma resposta) ou estranho leva o ACK na hora.
             * D679: también lo que llena un hueco (RFC 5681, 4.2). */
            uint32_t teto = rede_mss_para(c->ip);   /* o MSS que anunciamos: o maior que deve vir */
            if (k > c->seg_cheio) c->seg_cheio = k < teto ? k : teto;
            if (em_ordem && k == tam && k >= c->seg_cheio && !(flags & (F_FIN | F_SYN)) && !c->ack_pendente &&
                !havia_buracos && c->estado == T_ESTABELECIDA)
                atrasar = true;
        } else if (!c->fin_recebido && tam && c->estado == T_ESTABELECIDA && (c->com_socket || c->pai)) {
            /* D679: fuera de orden, por delante de rcv_nxt: si cae en la ventana, se copia ya en su
             * sitio del anillo y se recuerda el bloque (se anuncia con SACK). */
            uint32_t desl = seq - c->rcv_nxt, livre = c->rx_tam - c->rx_qtd;
            if (desl < livre) {
                uint32_t k = tam < livre - desl ? tam : livre - desl;
                if (guardar_fora(c, seq, seq + k)) {
                    c->fora_recebidos++;
                    for (uint32_t i = 0; i < k; i++)
                        c->rx[(c->rx_ini + c->rx_qtd + desl + i) & (c->rx_tam - 1)] = dados[i];
                    if ((flags & F_FIN) && k == tam) { c->fin_fora = true; c->fin_fora_seq = seq + k; }
                }
            }
        }
        responder = true;   /* em ordem ou não, confirma até onde temos */
    }
    if (flags & F_SYN) { responder = true; atrasar = false; }   /* o SYN+ACK voltou: o nosso ACK se perdeu */
    if (responder && atrasar) {
        c->ack_pendente = true;
        c->ack_em = agora() + ACK_ATRASO;
        responder = false;
    }
    if (responder) segmento(c, c->snd_max, F_ACK, 0, 0);
    enviar_pendente(c);
    /* Os dois lados já fecharam e o nosso FIN foi confirmado: acabou. */
    if (c->fin_recebido && c->fin_enviado && c->snd_una == c->snd_max) {
        if (solta(c)) liberar(c);
        else { c->estado = T_FECHADA; c->reenviar_em = 0; despertar(c); }
    }
}

void tcp_tique(void)
{
    for (int i = 0; i < CONEXOES; i++) {
        tcp_t *c = &conexoes[i];
        if (c->estado == T_LIVRE || c->estado == T_ESCUTA) continue;
        if (c->estado == T_FECHADA) { if (solta(c)) liberar(c); continue; }
        if (solta(c) && c->desistir_em && passou(c->desistir_em)) { liberar(c); continue; }
        /* D437: o ACK retrasado que venceu, e o que a placa recusou antes. */
        if (c->ack_pendente && passou(c->ack_em)) segmento(c, c->snd_max, F_ACK, 0, 0);
        if (c->envio_travado && c->estado == T_ESTABELECIDA) enviar_pendente(c);
        if (!c->reenviar_em || !passou(c->reenviar_em)) continue;
        bool sonda = c->estado == T_ESTABELECIDA && c->janela_remota == 0 && c->snd_max == c->snd_una;
        int limite = (c->estado == T_SYN_ENVIADO || c->estado == T_SYN_RECEBIDO) ? 5 : TENTATIVAS;   /* SYN: ~25 s */
        if (!sonda && ++c->tentativas > limite) {
            if (c->estado == T_SYN_RECEBIDO && c->pai) { c->pai = NULL; liberar(c); continue; }
            cair(c, c->estado == T_SYN_ENVIADO ? ERRO_TEMPO : ERRO_CONEXAO_CAIU);
            continue;
        }
        c->rto = c->rto * 2 > RTO_MAX ? RTO_MAX : c->rto * 2;
        c->medindo = false;
        if (c->estado == T_SYN_ENVIADO) {
            segmento(c, c->iss, F_SYN, 0, 0);
            armar_reenvio(c);
        } else if (c->estado == T_SYN_RECEBIDO) {
            segmento(c, c->iss, F_SYN | F_ACK, 0, 0);
            armar_reenvio(c);
        } else if (sonda) {
            /* Sonda de janela zero: um byte além da janela; a resposta traz a janela nova. */
            if (c->tx_qtd) {
                segmento(c, c->snd_nxt, F_ACK, 0, 1);
                c->snd_nxt++;
                if (antes(c->snd_max, c->snd_nxt)) c->snd_max = c->snd_nxt;
            }
            armar_reenvio(c);
        } else {
            /* D679: RTO (RFC 5681/6298): ssthresh a la mitad de lo que había en vuelo (solo en el
             * primero seguido), la ventana a un segmento y vuelta al primer byte sin confirmar; lo que
             * el otro lado confirmó por SACK no se reenvía, salvo a partir del segundo RTO seguido
             * (por si lo olvidó, RFC 2018). La recuperación rápida no vuelve hasta pasar snd_max. */
            if (c->tentativas == 1) {
                uint32_t voo = c->snd_max - c->snd_una;
                c->ssthresh = voo / 2 > 2 * c->smss ? voo / 2 : 2 * c->smss;
            } else c->n_sacados = 0;
            c->cwnd = c->smss;
            c->ca_acum = 0;
            c->n_rto++;
            c->recuperando = false;
            c->recuperar_ate = c->snd_max;
            c->acks_repetidos = 0;
            c->snd_nxt = c->snd_una;
            c->fin_enviado = false;
            c->reenviar_em = 0;
            enviar_pendente(c);
            if (!c->reenviar_em) armar_reenvio(c);
        }
    }
}

/* ------------------------------------------------------------ para os sockets */

tcp_t *tcp_abrir(uint32_t ip, uint16_t porta, int32_t *erro)
{
    tcp_t *c = nova();
    if (!c) { *erro = ERRO_LIMITE; return NULL; }
    if (!buffers(c)) { *erro = ERRO_SEM_MEMORIA; return NULL; }
    uint16_t local = tcp_porta_livre();
    if (!local) { liberar(c); *erro = ERRO_LIMITE; return NULL; }
    c->estado = T_SYN_ENVIADO;
    c->com_socket = true;
    c->pid = processo_atual()->pid;
    c->ip = ip;
    c->ip_local = (ip >> 24) == 127 ? 0 : rede_origem_para(ip);   /* D445: fija la interfaz de salida */
    c->porta_remota = porta;
    c->porta_local = local;
    c->iss = isn();
    c->snd_una = c->snd_nxt = c->snd_max = c->iss + 1;
    c->rto = TIQUES_POR_SEGUNDO;
    c->medindo_desde = ms_agora();   /* D679: el RTT del SYN */
    c->mss = 536;
    c->esc_oferecer = true;   /* D437: o SYN oferece a escala; vale se o SYN+ACK também a trouxer */
    c->sack_oferecer = c->ts_oferecer = true;   /* D679: igual con SACK y las marcas de tiempo */
    c->ts_desvio = aleatorio_u32();
    segmento(c, c->iss, F_SYN, 0, 0);
    armar_reenvio(c);
    return c;
}

tcp_t *tcp_nova_escuta(uint16_t porta, int fila, int32_t *erro)
{
    for (int i = 0; i < CONEXOES; i++)
        if (conexoes[i].estado == T_ESCUTA && conexoes[i].porta_local == porta) { *erro = ERRO_OCUPADO; return NULL; }
    tcp_t *c = nova();
    if (!c) { *erro = ERRO_LIMITE; return NULL; }
    c->estado = T_ESCUTA;
    c->com_socket = true;
    c->pid = processo_atual()->pid;
    c->porta_local = porta;
    c->fila_max = fila < 1 ? 1 : fila > 8 ? 8 : fila;
    return c;
}

/* 0 = estabelecida (ou já fechando), 1 = ainda conectando, <0 = erro. */
int32_t tcp_situacao(tcp_t *c)
{
    if (c->estado == T_SYN_ENVIADO) return 1;
    if (c->estado == T_FECHADA && c->erro) return c->erro;
    return 0;
}

tcp_t *tcp_tirar_da_fila(tcp_t *e)
{
    for (int i = 0; i < CONEXOES; i++) {
        tcp_t *c = &conexoes[i];
        if (c->estado != T_LIVRE && c->pai == e && c->na_fila) {
            c->pai = NULL;
            c->na_fila = false;
            c->com_socket = true;
            c->pid = processo_atual()->pid;
            return c;
        }
    }
    return NULL;
}

int32_t tcp_espiar(tcp_t *c, char *destino, uint32_t n)
{
    if (c->estado == T_ESCUTA) return ERRO_INVALIDO;
    if (n == 0) return 0;
    if (c->rx_qtd == 0) {
        if (c->fin_recebido) return 0;              /* fim do arquivo */
        if (c->estado == T_FECHADA) return c->erro ? c->erro : 0;
        return SIS_REPETIR;                          /* quem chamou bloqueia no canal c */
    }
    uint32_t k = n < c->rx_qtd ? n : c->rx_qtd;
    for (uint32_t i = 0; i < k; i++) destino[i] = (char)c->rx[(c->rx_ini + i) & (c->rx_tam - 1)];
    return (int32_t)k;
}

int32_t tcp_ler(tcp_t *c, char *destino, uint32_t n)
{
    int32_t k = tcp_espiar(c, destino, n);
    if (k <= 0) return k;
    c->rx_ini = (c->rx_ini + k) & (c->rx_tam - 1);
    c->rx_qtd -= k;
    /* A janela anunciada estava pequena: avisa o outro lado que abriu espaço. */
    if (c->estado == T_ESTABELECIDA && c->janela_anunciada < c->rx_tam / 2 && c->rx_tam - c->rx_qtd >= c->rx_tam / 2)
        segmento(c, c->snd_max, F_ACK, 0, 0);
    return k;
}

int32_t tcp_escrever(tcp_t *c, const char *origem, uint32_t n)
{
    if (c->estado == T_ESCUTA || c->estado == T_SYN_ENVIADO || c->estado == T_SYN_RECEBIDO) return ERRO_INVALIDO;
    if (c->estado == T_FECHADA) return c->erro ? c->erro : ERRO_PIPE_QUEBRADO;
    if (c->fechar_pedido) return ERRO_PIPE_QUEBRADO;
    if (n == 0) return 0;
    uint32_t livre = c->tx_tam - c->tx_qtd;
    if (!livre) return SIS_REPETIR;
    uint32_t k = n < livre ? n : livre;
    for (uint32_t i = 0; i < k; i++) c->tx[(c->tx_ini + c->tx_qtd + i) & (c->tx_tam - 1)] = (uint8_t)origem[i];
    c->tx_qtd += k;
    enviar_pendente(c);
    return (int32_t)k;
}

int32_t tcp_disponivel(tcp_t *c)
{
    if (c->estado == T_ESCUTA) {
        for (int i = 0; i < CONEXOES; i++)
            if (conexoes[i].estado != T_LIVRE && conexoes[i].pai == c && conexoes[i].na_fila) return 1;
        return 0;
    }
    if (c->rx_qtd) return (int32_t)c->rx_qtd;
    if (c->fin_recebido || c->estado == T_FECHADA) return ERRO_PIPE_QUEBRADO;
    return 0;
}

void tcp_fechar_envio(tcp_t *c)
{
    if (c->estado != T_ESTABELECIDA || c->fechar_pedido) return;
    c->fechar_pedido = true;
    enviar_pendente(c);
}

/* O socket fechou: escuta some (e as filhas não aceitas levam RST); uma
 * conexão manda o que falta e o FIN, e termina sozinha (no máximo 10 s
 * depois). Se ainda havia dados por ler, corta com RST, como os Unix. */
void tcp_soltar(tcp_t *c)
{
    c->com_socket = false;
    if (c->estado == T_ESCUTA) {
        for (int i = 0; i < CONEXOES; i++) {
            tcp_t *f = &conexoes[i];
            if (f->estado == T_LIVRE || f->pai != c) continue;
            f->pai = NULL;
            if (f->estado != T_FECHADA) segmento(f, f->snd_max, F_RST | F_ACK, 0, 0);
            liberar(f);
        }
        liberar(c);
        return;
    }
    if (c->estado == T_FECHADA || c->estado == T_SYN_ENVIADO) {
        if (c->estado == T_SYN_ENVIADO) segmento(c, c->snd_nxt, F_RST, 0, 0);
        liberar(c);
        return;
    }
    if (c->rx_qtd) {
        segmento(c, c->snd_max, F_RST | F_ACK, 0, 0);
        liberar(c);
        return;
    }
    c->desistir_em = agora() + 10 * TIQUES_POR_SEGUNDO;
    tcp_fechar_envio(c);
    if (c->fin_recebido && c->fin_enviado && c->snd_una == c->snd_max) liberar(c);
}

void tcp_enderecos(tcp_t *c, uint32_t *ip_l, uint16_t *p_l, uint32_t *ip_r, uint16_t *p_r)
{
    *ip_l = origem_de(c);
    *p_l = c->porta_local;
    *ip_r = c->ip;
    *p_r = c->porta_remota;
}

static uint32_t estado_abi(const tcp_t *c)
{
    switch (c->estado) {
    case T_ESCUTA: return CON_ESCUTANDO;
    case T_SYN_ENVIADO: return CON_SYN_ENVIADO;
    case T_SYN_RECEBIDO: return CON_SYN_RECEBIDO;
    case T_ESTABELECIDA: return (c->fin_recebido || c->fin_enviado) ? CON_FECHANDO : CON_ESTABELECIDA;
    default: return CON_FECHADA;
    }
}

uint32_t tcp_estado(tcp_t *c) { return estado_abi(c); }

int tcp_listar(void *v, int max)
{
    info_conexao_t *o = v;
    int k = 0;
    for (int i = 0; i < CONEXOES && k < max; i++) {
        tcp_t *c = &conexoes[i];
        if (c->estado == T_LIVRE) continue;
        o[k].tipo = SOCK_TCP;
        o[k].estado = estado_abi(c);
        o[k].ip_local = c->estado == T_ESCUTA ? rede_meu_ip() : origem_de(c);
        o[k].porta_local = c->porta_local;
        o[k].ip_remoto = c->ip;
        o[k].porta_remota = c->porta_remota;
        o[k].na_fila_rx = c->rx_qtd;
        o[k].na_fila_tx = c->tx_qtd;
        o[k].pid = c->com_socket ? c->pid : 0;
        k++;
    }
    return k;
}

/* ------------------------------------------------------------ Administrador de tareas (D079) */

static uint32_t estado_tcp(const tcp_t *c)
{
    switch (c->estado) {
    case T_ESCUTA: return TCP_ESCUTA;
    case T_SYN_ENVIADO: return TCP_SYN_ENVIADO;
    case T_SYN_RECEBIDO: return TCP_SYN_RECEBIDO;
    case T_ESTABELECIDA:
        if (c->fin_enviado && c->fin_recebido) return TCP_ULTIMO_ACK;
        if (c->fin_enviado) return TCP_FIN_ESPERA;
        if (c->fin_recebido) return TCP_FECHAR_ESPERA;
        return TCP_ESTABELECIDA;
    default: return TCP_FECHADA;
    }
}

/* INFO_SOCKETS: como tcp_listar, com o estado do RFC 793, os bytes e um id
 * (o índice + 1) para REDE_FECHAR. */
int tcp_listar_detalhado(info_socket_t *o, int max)
{
    int k = 0;
    for (int i = 0; i < CONEXOES && k < max; i++) {
        tcp_t *c = &conexoes[i];
        if (c->estado == T_LIVRE) continue;
        memset(&o[k], 0, sizeof o[k]);
        o[k].c.tipo = SOCK_TCP;
        o[k].c.estado = estado_abi(c);
        o[k].c.ip_local = c->estado == T_ESCUTA ? rede_meu_ip() : origem_de(c);
        o[k].c.porta_local = c->porta_local;
        o[k].c.ip_remoto = c->ip;
        o[k].c.porta_remota = c->porta_remota;
        o[k].c.na_fila_rx = c->rx_qtd;
        o[k].c.na_fila_tx = c->tx_qtd;
        o[k].c.pid = (c->com_socket || c->pai) ? c->pid : 0;
        o[k].estado_tcp = estado_tcp(c);
        o[k].id = (uint32_t)i + 1;
        o[k].rx_bytes = c->rx_total;
        o[k].tx_bytes = c->tx_total;
        k++;
    }
    return k;
}

/* REDE_FECHAR: corta a conexão como um "kill" de rede. O outro lado recebe
 * um RST e o dono passa a receber ERRO_CONEXAO_CAIU no próximo ler/escrever
 * (o descritor continua dele, até fechar). Uma escuta deixa de aceitar. */
int32_t tcp_abortar(uint32_t id)
{
    if (id < 1 || id > CONEXOES) return ERRO_NAO_EXISTE;
    tcp_t *c = &conexoes[id - 1];
    if (c->estado == T_LIVRE || c->estado == T_FECHADA) return ERRO_NAO_EXISTE;
    klog("[REDE] conexao %u (porta %u -> %u) cortada a pedido (RST)\n", id, c->porta_local, c->porta_remota);
    if (c->estado != T_ESCUTA) segmento(c, c->snd_max, F_RST | F_ACK, 0, 0);
    if (c->estado == T_SYN_RECEBIDO && c->pai) { c->pai = NULL; liberar(c); return 0; }
    cair(c, ERRO_CONEXAO_CAIU);
    return 0;
}
