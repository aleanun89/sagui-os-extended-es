// SPDX-License-Identifier: GPL-2.0-or-later
/* h2.h - cliente HTTP/2 (RFC 9113) con ALPN y una «vía» común a HTTP/1.1 y HTTP/2 (D676).
 *
 * Quien pide (el Cipó) no cambia su forma de hablar HTTP: arma el texto de una petición
 * HTTP/1.1 y lee la respuesta con http_ler_cabecalho_de/http_ler_corpo pasando via_ler. Por
 * debajo, la vía usa la conexión HTTP/2 que ya haya con ese servidor (una por origen, con
 * varios flujos a la vez desde hilos distintos), abre una nueva ofreciendo «h2» por ALPN, o
 * va por HTTP/1.1 como siempre si el servidor no sabe HTTP/2. Si la conexión HTTP/2 falla
 * antes de que llegue la respuesta y es seguro repetir (GOAWAY o REFUSED_STREAM: el servidor
 * no la procesó; o un método idempotente), la vía repite el pedido por HTTP/1.1 sin que quien
 * pide lo note. Un error de protocolo apunta el servidor como «solo HTTP/1.1» durante 10 min.
 *
 * Hilos: no hay hilo propio por conexión. Los hilos que esperan respuesta se turnan para leer
 * (el que consigue el cerrojo de lectura lee una trama y la reparte; los demás duermen en un
 * futex hasta que cambie algo); las escrituras van con otro cerrojo. Así encaja con los hilos
 * de descarga del Cipó (D522) sin crear más. */
#ifndef SAGUI_H2_H
#define SAGUI_H2_H
#include "tls.h"
#include "hpack.h"

typedef struct h2_con h2_con_t;
typedef struct h2_fluxo h2_fluxo_t;

typedef struct {
    int          proto;          /* 1 = HTTP/1.1, 2 = HTTP/2 */
    conexao_t    cn;             /* la de HTTP/1.1 (también la de la repetición) */
    h2_con_t    *h2;             /* la conexión HTTP/2 compartida (proto 2) */
    h2_fluxo_t  *f;              /* el flujo de este pedido */
    url_t        u;
    tls_config_t cfg;
    const char  *pedido;         /* el texto de la petición y su cuerpo: son de quien pide y */
    int          npedido;        /* tienen que vivir hasta via_fechar (por si hay que repetir) */
    const uint8_t *corpo;
    int          ncorpo;
    volatile uint32_t *cancela;  /* != 0: abandonar */
    unsigned     prazo_ms;       /* sin novedades en tanto tiempo: error (0 = sin plazo en HTTP/1.1) */
    bool         repetir_h1;     /* el envío por HTTP/2 falló antes de salir: se repite por HTTP/1.1 */
    bool         repetido;       /* ya se repitió */
    bool         lido;           /* ya se entregó algo a quien lee */
    char         erro[200];
} via_t;

/* Abre la vía hacia u. h2 = se puede usar HTTP/2 (solo https). 0 o < 0 (como conexao_abrir; el
 * texto en v->erro). Con TLS_ERRO_CERT la conexión HTTP/1.1 queda abierta para enseñar la cadena. */
int    via_abrir(via_t *v, const url_t *u, const tls_config_t *cfg, bool h2, volatile uint32_t *cancela, unsigned prazo_ms);
tls_t *via_tls(via_t *v);                  /* la TLS de la vía (certificado y versión), o NULL */
int    via_enviar(via_t *v, const char *pedido, int n, const void *corpo, int ncorpo);
int    via_ler(void *v, void *buf, unsigned n);   /* un http_ler_t: bytes, 0 = fin, < 0 = error */
void   via_fechar(via_t *v);
const char *via_proto_texto(const via_t *v);      /* "h2" o "h1" */

/* ¿Hay ya una conexión HTTP/2 viva con el servidor de esta URL? (para no limitarlo a 6 conexiones) */
bool   h2_servidor_ativo(const char *url);
/* Olvida que un servidor era «solo HTTP/1.1» y cierra las conexiones sin uso. */
void   h2_esquecer(void);
/* Para «sobre:red»: una línea por servidor (origen, estado, flujos, tramas). -> bytes */
int    h2_resumo(char *s, int max);
/* Contadores para las pruebas. */
typedef struct { uint32_t conexoes, fluxos, repetidos_h1, goaway, erros_protocolo, quadros; } h2_estat_t;
void   h2_estatisticas(h2_estat_t *e);

#endif
