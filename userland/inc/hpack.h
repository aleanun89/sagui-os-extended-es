// SPDX-License-Identifier: GPL-2.0-or-later
/* hpack.h - HPACK, la compresión de cabeceras de HTTP/2 (RFC 7541), sin estado global (D676).
 *
 * El descodificador lleva la tabla dinámica (anillo de bytes de tamaño fijo: no reserva
 * memoria) y deshace el Huffman. El codificador nunca añade a la tabla dinámica (literales
 * «sin indexar» o «nunca indexar», con el nombre de la tabla estática si está), así que no
 * tiene estado: es lo que permite el RFC y basta para un cliente.
 *
 * Además, las dos traducciones entre HTTP/1.1 y HTTP/2 que usa h2.c, puras para poder
 * probarlas en el anfitrión: el texto de una petición HTTP/1.1 a un bloque HPACK y la
 * validación de las cabeceras de una respuesta (RFC 9113, 8.2 y 8.3). */
#ifndef SAGUI_HPACK_H
#define SAGUI_HPACK_H
#include "sagui.h"

#define HPACK_TABELA_MAX 4096      /* SETTINGS_HEADER_TABLE_SIZE que anunciamos (el de serie) */
#define HPACK_ENT_MAX    (HPACK_TABELA_MAX / 32)
#define HPACK_STR_MAX    16384     /* nombre o valor ya descodificado, como mucho */

/* Errores (< 0) */
#define HPACK_ERRO_FORMATO  -1     /* bloque mal formado (entero, longitud, índice) */
#define HPACK_ERRO_HUFFMAN  -2     /* Huffman inválido (relleno > 7 bits, no todo unos, EOS) */
#define HPACK_ERRO_TABELA   -3     /* actualización de tamaño de tabla no permitida */
#define HPACK_ERRO_GRANDE   -4     /* una cadena pasa de HPACK_STR_MAX */
#define HPACK_ERRO_CB       -5     /* el que recibe las cabeceras cortó */

typedef struct {
    uint8_t  buf[HPACK_TABELA_MAX];   /* nombre y valor de cada entrada, seguidos, en anillo */
    struct { uint16_t ini, nnome, nvalor; } ent[HPACK_ENT_MAX];
    int      prim, n;                 /* ent[prim] es la más antigua; n entradas */
    unsigned bini, bn;                /* bytes ocupados del anillo: desde bini, bn */
    uint32_t tam;                     /* tamaño según el RFC (nombre + valor + 32 por entrada) */
    uint32_t max;                     /* tamaño máximo vigente (lo fija el codificador del otro lado) */
    uint32_t limite;                  /* lo que anunciamos: el máximo que puede pedir */
    bool     inicio_bloque;           /* las actualizaciones de tamaño solo al principio del bloque */
    char     tmp_nome[HPACK_STR_MAX], tmp_valor[HPACK_STR_MAX];
} hpack_dec_t;

/* Una cabecera descodificada. Las cadenas no van terminadas en cero (pueden llevar cualquier byte). */
typedef int (*hpack_cb_t)(void *ctx, const char *nome, unsigned nn, const char *valor, unsigned nv);

void hpack_dec_iniciar(hpack_dec_t *d, uint32_t limite);
/* Descodifica un bloque entero (HEADERS + CONTINUATION ya juntados). cb != 0 corta con HPACK_ERRO_CB.
 * Cualquier error deja la tabla desincronizada: es un error de la conexión (COMPRESSION_ERROR). */
int  hpack_descodificar(hpack_dec_t *d, const uint8_t *p, unsigned n, hpack_cb_t cb, void *ctx);

/* Huffman suelto (para las pruebas y el codificador). -> bytes, o < 0. */
int  hpack_huffman_descodificar(const uint8_t *p, unsigned n, char *saida, unsigned max);
int  hpack_huffman_tamanho(const uint8_t *p, unsigned n);   /* bytes que ocupa codificado */
int  hpack_huffman_codificar(const uint8_t *p, unsigned n, uint8_t *saida, unsigned max);

/* Enteros con prefijo de N bits (5.1). -> bytes escritos / leídos, o < 0. */
int  hpack_int_escrever(uint8_t *s, unsigned max, uint8_t primeiro, int bits_prefixo, uint32_t v);
int  hpack_int_ler(const uint8_t *p, unsigned n, int bits_prefixo, uint32_t *v);

/* Añade una cabecera al bloque (literal sin indexar; «nunca indexar» si sensivel).
 * Nombre en minúsculas. -> bytes escritos, o < 0 si no cabe. */
int  hpack_codificar(uint8_t *s, unsigned max, const char *nome, unsigned nn, const char *valor, unsigned nv, bool sensivel);

/* Del texto de una petición HTTP/1.1 («GET /x HTTP/1.1\r\nHost: h\r\n...\r\n\r\n») al bloque HPACK
 * de HTTP/2: :method, :scheme, :authority (del Host), :path y las demás en minúsculas, sin las
 * propias de la conexión (Connection, Keep-Alive, Proxy-Connection, Transfer-Encoding, Upgrade,
 * Host y TE salvo «trailers»). metodo (12 bytes) recibe el método. -> bytes del bloque, o < 0. */
int  h2_pedido_de_h1(const char *pedido, int n, const char *esquema, uint8_t *bloco, int max, char *metodo);

/* La comprobación de una cabecera de respuesta (RFC 9113, 8.2.1 y 8.3): nombre en minúsculas y
 * sin caracteres prohibidos, valor sin NUL, CR ni LF (lo que impide colar cabeceras en el texto
 * HTTP/1.1 que se arma con ellas), ninguna cabecera de conexión. Los espacios en los extremos del
 * valor se toleran (se quitan al armar el texto). -> 0 bien, 1 seudo-cabecera, -1 mal formada. */
int  h2_cabecalho_valido(const char *nome, unsigned nn, const char *valor, unsigned nv);

#endif
