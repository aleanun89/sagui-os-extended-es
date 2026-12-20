// SPDX-License-Identifier: GPL-2.0-or-later
/* h676_unidad.c - HPACK y las traducciones HTTP/1.1 <-> HTTP/2 de userland/libtls/hpack.c, en el
 * anfitrión (D676). Lo maneja tests/h676_http2.py: una orden por línea en la entrada y el
 * resultado en la salida.
 *   T limite          descodificador nuevo con esa tabla máxima
 *   D hex             descodifica un bloque: «nombre: valor» por cabecera y «=tam T n N»
 *   H hex             Huffman -> «=texto» (o «=erro N»)
 *   E texto           texto -> Huffman en hexadecimal
 *   I bits valor      entero con prefijo -> hexadecimal; y lo vuelve a leer
 *   P hex             texto de una petición HTTP/1.1 -> bloque HPACK -> cabeceras («=metodo M»)
 *   V nombre\tvalor   h2_cabecalho_valido */
#include <stdio.h>
#include <stdlib.h>
#include "hpack.h"

static hpack_dec_t dec;

static int hex_bytes(const char *h, uint8_t *b, int max)
{
    int n = 0;
    while (h[0] && h[1] && n < max) {
        unsigned v;
        if (sscanf(h, "%2x", &v) != 1) break;
        b[n++] = (uint8_t)v;
        h += 2;
    }
    return n;
}

static void hex_imprimir(const uint8_t *b, int n)
{
    for (int i = 0; i < n; i++) printf("%02x", b[i]);
    printf("\n");
}

static int imprimir_cb(void *ctx, const char *nome, unsigned nn, const char *valor, unsigned nv)
{
    (void)ctx;
    printf("%.*s: %.*s\n", (int)nn, nome, (int)nv, valor);
    return 0;
}

int main(void)
{
    static char linha[200000];
    static uint8_t b[100000], s[100000];
    hpack_dec_iniciar(&dec, HPACK_TABELA_MAX);
    while (fgets(linha, sizeof linha, stdin)) {
        size_t l = strlen(linha);
        while (l && (linha[l - 1] == '\n' || linha[l - 1] == '\r')) linha[--l] = 0;
        if (l < 1) continue;
        char *arg = linha[1] ? linha + 2 : linha + 1;
        switch (linha[0]) {
        case 'T':
            hpack_dec_iniciar(&dec, (uint32_t)atoi(arg));
            printf("=ok\n");
            break;
        case 'D': {
            int n = hex_bytes(arg, b, sizeof b);
            int r = hpack_descodificar(&dec, b, (unsigned)n, imprimir_cb, NULL);
            if (r < 0) printf("=erro %d\n", r);
            else printf("=tam %u n %d\n", dec.tam, dec.n);
            break;
        }
        case 'H': {
            int n = hex_bytes(arg, b, sizeof b);
            int r = hpack_huffman_descodificar(b, (unsigned)n, (char *)s, sizeof s);
            if (r < 0) printf("=erro %d\n", r);
            else printf("=%.*s\n", r, (char *)s);
            break;
        }
        case 'E': {
            int r = hpack_huffman_codificar((const uint8_t *)arg, (unsigned)strlen(arg), s, sizeof s);
            if (r != hpack_huffman_tamanho((const uint8_t *)arg, (unsigned)strlen(arg))) printf("=erro tamanho\n");
            else hex_imprimir(s, r);
            break;
        }
        case 'I': {
            int bits = 0;
            unsigned v = 0;
            sscanf(arg, "%d %u", &bits, &v);
            int r = hpack_int_escrever(s, sizeof s, 0, bits, v);
            uint32_t lido = 0;
            int k = hpack_int_ler(s, (unsigned)r, bits, &lido);
            if (k != r || lido != v) printf("=erro ida y vuelta\n");
            else hex_imprimir(s, r);
            break;
        }
        case 'P': {
            int n = hex_bytes(arg, b, sizeof b);
            char m[12];
            int r = h2_pedido_de_h1((const char *)b, n, "https", s, sizeof s, m);
            if (r < 0) { printf("=erro %d\n", r); break; }
            static hpack_dec_t d2;
            hpack_dec_iniciar(&d2, HPACK_TABELA_MAX);
            int q = hpack_descodificar(&d2, s, (unsigned)r, imprimir_cb, NULL);
            printf("=metodo %s bytes %d tabla %d erro %d\n", m, r, d2.n, q);
            break;
        }
        case 'V': {
            char *t = strchr(arg, '\t');
            if (!t) { printf("=erro\n"); break; }
            *t = 0;
            /* \r y \n escritos como «\\r» y «\\n» en la orden */
            static char val[4096];
            int k = 0;
            for (char *p = t + 1; *p && k < (int)sizeof val - 1; p++) {
                if (p[0] == '\\' && p[1] == 'r') { val[k++] = '\r'; p++; }
                else if (p[0] == '\\' && p[1] == 'n') { val[k++] = '\n'; p++; }
                else if (p[0] == '\\' && p[1] == '0') { val[k++] = 0; p++; }
                else val[k++] = *p;
            }
            printf("=%d\n", h2_cabecalho_valido(arg, (unsigned)strlen(arg), val, (unsigned)k));
            break;
        }
        default:
            printf("=orden desconocida\n");
        }
        fflush(stdout);
    }
    return 0;
}
