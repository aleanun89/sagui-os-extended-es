// SPDX-License-Identifier: GPL-2.0-or-later
/* hpack.c - HPACK (RFC 7541) y las traducciones entre HTTP/1.1 y HTTP/2 de las cabeceras (D676).
 *
 * Código propio, sin estado global: el descodificador lleva su tabla en hpack_dec_t (una por
 * conexión HTTP/2, que solo toca el hilo que lee) y el codificador no usa tabla dinámica.
 * Compila también en el anfitrión (-DSAGUI_HOST) para las pruebas de tests/h676_http2.py. */
#include "hpack.h"
#include "hpack_huffman.h"

/* ------------------------------------------------------------ utilidades */

static unsigned largo(const char *s) { unsigned n = 0; while (s[n]) n++; return n; }
static char minusc(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }

static bool igual_ci(const char *a, unsigned na, const char *b)
{
    unsigned nb = largo(b);
    if (na != nb) return false;
    for (unsigned i = 0; i < na; i++) if (minusc(a[i]) != minusc(b[i])) return false;
    return true;
}

/* ------------------------------------------------------------ la tabla estática (apéndice A) */

static const struct { const char *nome, *valor; } estatica[62] = {
    { "", "" },
    { ":authority", "" }, { ":method", "GET" }, { ":method", "POST" }, { ":path", "/" }, { ":path", "/index.html" },
    { ":scheme", "http" }, { ":scheme", "https" }, { ":status", "200" }, { ":status", "204" }, { ":status", "206" },
    { ":status", "304" }, { ":status", "400" }, { ":status", "404" }, { ":status", "500" }, { "accept-charset", "" },
    { "accept-encoding", "gzip, deflate" }, { "accept-language", "" }, { "accept-ranges", "" }, { "accept", "" },
    { "access-control-allow-origin", "" }, { "age", "" }, { "allow", "" }, { "authorization", "" },
    { "cache-control", "" }, { "content-disposition", "" }, { "content-encoding", "" }, { "content-language", "" },
    { "content-length", "" }, { "content-location", "" }, { "content-range", "" }, { "content-type", "" },
    { "cookie", "" }, { "date", "" }, { "etag", "" }, { "expect", "" }, { "expires", "" }, { "from", "" },
    { "host", "" }, { "if-match", "" }, { "if-modified-since", "" }, { "if-none-match", "" }, { "if-range", "" },
    { "if-unmodified-since", "" }, { "last-modified", "" }, { "link", "" }, { "location", "" }, { "max-forwards", "" },
    { "proxy-authenticate", "" }, { "proxy-authorization", "" }, { "range", "" }, { "referer", "" }, { "refresh", "" },
    { "retry-after", "" }, { "server", "" }, { "set-cookie", "" }, { "strict-transport-security", "" },
    { "transfer-encoding", "" }, { "user-agent", "" }, { "vary", "" }, { "via", "" }, { "www-authenticate", "" },
};
#define ESTATICA_N 61

/* ------------------------------------------------------------ enteros (5.1) */

int hpack_int_escrever(uint8_t *s, unsigned max, uint8_t primeiro, int bits_prefixo, uint32_t v)
{
    uint32_t lim = (1u << bits_prefixo) - 1;
    unsigned k = 0;
    if (!max) return -1;
    if (v < lim) { s[k++] = (uint8_t)(primeiro | v); return (int)k; }
    s[k++] = (uint8_t)(primeiro | lim);
    v -= lim;
    while (v >= 128) {
        if (k >= max) return -1;
        s[k++] = (uint8_t)(v % 128 + 128);
        v /= 128;
    }
    if (k >= max) return -1;
    s[k++] = (uint8_t)v;
    return (int)k;
}

int hpack_int_ler(const uint8_t *p, unsigned n, int bits_prefixo, uint32_t *v)
{
    if (!n) return HPACK_ERRO_FORMATO;
    uint32_t lim = (1u << bits_prefixo) - 1;
    uint32_t r = p[0] & lim;
    unsigned k = 1;
    if (r < lim) { *v = r; return 1; }
    int m = 0;
    for (;;) {
        if (k >= n) return HPACK_ERRO_FORMATO;
        uint8_t b = p[k++];
        if (m > 21) return HPACK_ERRO_FORMATO;           /* más de 2^28: nada de eso cabe aquí */
        r += (uint32_t)(b & 127) << m;
        m += 7;
        if (!(b & 128)) break;
    }
    *v = r;
    return (int)k;
}

/* ------------------------------------------------------------ Huffman (5.2 y apéndice B) */

int hpack_huffman_descodificar(const uint8_t *p, unsigned n, char *saida, unsigned max)
{
    uint32_t cod = 0;
    int bits = 0;
    unsigned k = 0;
    for (unsigned i = 0; i < n; i++) {
        for (int b = 7; b >= 0; b--) {
            cod = cod << 1 | ((p[i] >> b) & 1);
            bits++;
            if (bits > 30) return HPACK_ERRO_HUFFMAN;
            uint32_t d = cod - hpack_huff_prim[bits];
            if (hpack_huff_conta[bits] && cod >= hpack_huff_prim[bits] && d < hpack_huff_conta[bits]) {
                unsigned s = hpack_huff_simb[hpack_huff_base[bits] + d];
                if (s == 256) return HPACK_ERRO_HUFFMAN;   /* EOS dentro de la cadena */
                if (k >= max) return HPACK_ERRO_GRANDE;
                saida[k++] = (char)s;
                cod = 0;
                bits = 0;
            }
        }
    }
    /* el relleno: como mucho 7 bits y todos a uno (el principio de EOS) */
    if (bits > 7 || cod != (1u << bits) - 1) return HPACK_ERRO_HUFFMAN;
    return (int)k;
}

int hpack_huffman_tamanho(const uint8_t *p, unsigned n)
{
    unsigned bits = 0;
    for (unsigned i = 0; i < n; i++) bits += hpack_huff[p[i]].bits;
    return (int)((bits + 7) / 8);
}

int hpack_huffman_codificar(const uint8_t *p, unsigned n, uint8_t *saida, unsigned max)
{
    uint64_t acc = 0;
    int bits = 0;
    unsigned k = 0;
    for (unsigned i = 0; i < n; i++) {
        acc = acc << hpack_huff[p[i]].bits | hpack_huff[p[i]].codigo;
        bits += hpack_huff[p[i]].bits;
        while (bits >= 8) {
            if (k >= max) return -1;
            bits -= 8;
            saida[k++] = (uint8_t)(acc >> bits);
        }
    }
    if (bits) {
        if (k >= max) return -1;
        saida[k++] = (uint8_t)(acc << (8 - bits) | (0xFFu >> bits));
    }
    return (int)k;
}

/* ------------------------------------------------------------ la tabla dinámica (2.3.2 y 4) */

void hpack_dec_iniciar(hpack_dec_t *d, uint32_t limite)
{
    d->prim = d->n = 0;
    d->bini = d->bn = 0;
    d->tam = 0;
    if (limite > HPACK_TABELA_MAX) limite = HPACK_TABELA_MAX;
    d->limite = d->max = limite;
}

static void tabela_tirar_antiga(hpack_dec_t *d)
{
    unsigned b = (unsigned)d->ent[d->prim].nnome + d->ent[d->prim].nvalor;
    d->tam -= b + 32;
    d->bini = (d->bini + b) % HPACK_TABELA_MAX;
    d->bn -= b;
    d->prim = (d->prim + 1) % HPACK_ENT_MAX;
    d->n--;
}

static void tabela_ajustar(hpack_dec_t *d)
{
    while (d->n && d->tam > d->max) tabela_tirar_antiga(d);
}

/* Añade nombre y valor como la entrada más nueva; lo que no cabe vacía la tabla (4.4). */
static void tabela_juntar(hpack_dec_t *d, const char *nome, unsigned nn, const char *valor, unsigned nv)
{
    uint32_t t = nn + nv + 32;
    while (d->n && d->tam + t > d->max) tabela_tirar_antiga(d);
    if (t > d->max) return;   /* no cabe ni sola: la tabla queda vacía */
    unsigned pos = (d->bini + d->bn) % HPACK_TABELA_MAX;
    for (unsigned i = 0; i < nn; i++) d->buf[(pos + i) % HPACK_TABELA_MAX] = (uint8_t)nome[i];
    for (unsigned i = 0; i < nv; i++) d->buf[(pos + nn + i) % HPACK_TABELA_MAX] = (uint8_t)valor[i];
    int e = (d->prim + d->n) % HPACK_ENT_MAX;
    d->ent[e].ini = (uint16_t)pos;
    d->ent[e].nnome = (uint16_t)nn;
    d->ent[e].nvalor = (uint16_t)nv;
    d->n++;
    d->bn += nn + nv;
    d->tam += t;
}

/* Copia la entrada «indice» (1 = la más nueva de la dinámica) a los búferes temporales. */
static int tabela_ler(hpack_dec_t *d, uint32_t indice, bool com_valor, unsigned *nn, unsigned *nv)
{
    if (indice == 0) return HPACK_ERRO_FORMATO;
    if (indice <= ESTATICA_N) {
        *nn = largo(estatica[indice].nome);
        memcpy(d->tmp_nome, estatica[indice].nome, *nn);
        *nv = 0;
        if (com_valor) { *nv = largo(estatica[indice].valor); memcpy(d->tmp_valor, estatica[indice].valor, *nv); }
        return 0;
    }
    uint32_t i = indice - ESTATICA_N - 1;
    if (i >= (uint32_t)d->n) return HPACK_ERRO_FORMATO;
    int e = (d->prim + d->n - 1 - (int)i) % HPACK_ENT_MAX;
    unsigned pos = d->ent[e].ini;
    *nn = d->ent[e].nnome;
    for (unsigned k = 0; k < *nn; k++) d->tmp_nome[k] = (char)d->buf[(pos + k) % HPACK_TABELA_MAX];
    *nv = 0;
    if (com_valor) {
        *nv = d->ent[e].nvalor;
        for (unsigned k = 0; k < *nv; k++) d->tmp_valor[k] = (char)d->buf[(pos + *nn + k) % HPACK_TABELA_MAX];
    }
    return 0;
}

/* Una cadena literal (5.2) al búfer «dst». -> bytes consumidos del bloque, o < 0. */
static int ler_cadeia(const uint8_t *p, unsigned n, char *dst, unsigned *ndst)
{
    if (!n) return HPACK_ERRO_FORMATO;
    bool huff = (p[0] & 0x80) != 0;
    uint32_t tam;
    int k = hpack_int_ler(p, n, 7, &tam);
    if (k < 0) return k;
    if (tam > n - (unsigned)k) return HPACK_ERRO_FORMATO;
    if (huff) {
        int r = hpack_huffman_descodificar(p + k, tam, dst, HPACK_STR_MAX);
        if (r < 0) return r;
        *ndst = (unsigned)r;
    } else {
        if (tam > HPACK_STR_MAX) return HPACK_ERRO_GRANDE;
        memcpy(dst, p + k, tam);
        *ndst = tam;
    }
    return k + (int)tam;
}

int hpack_descodificar(hpack_dec_t *d, const uint8_t *p, unsigned n, hpack_cb_t cb, void *ctx)
{
    unsigned i = 0;
    bool pode_tamanho = true;   /* 4.2: las actualizaciones de tamaño, solo al principio del bloque */
    while (i < n) {
        uint8_t b = p[i];
        unsigned nn = 0, nv = 0;
        int k;
        if (b & 0x80) {                         /* 6.1: campo indexado */
            uint32_t idx;
            k = hpack_int_ler(p + i, n - i, 7, &idx);
            if (k < 0) return k;
            i += (unsigned)k;
            if ((k = tabela_ler(d, idx, true, &nn, &nv)) < 0) return k;
            pode_tamanho = false;
        } else if ((b & 0xE0) == 0x20) {        /* 6.3: actualización del tamaño de la tabla */
            uint32_t novo;
            k = hpack_int_ler(p + i, n - i, 5, &novo);
            if (k < 0) return k;
            i += (unsigned)k;
            if (!pode_tamanho || novo > d->limite) return HPACK_ERRO_TABELA;
            d->max = novo;
            tabela_ajustar(d);
            continue;
        } else {                                /* 6.2: literal (con indexar, sin, o nunca) */
            bool indexar = (b & 0xC0) == 0x40;
            int pref = indexar ? 6 : 4;
            uint32_t idx;
            k = hpack_int_ler(p + i, n - i, pref, &idx);
            if (k < 0) return k;
            i += (unsigned)k;
            if (idx) {
                if ((k = tabela_ler(d, idx, false, &nn, &nv)) < 0) return k;
            } else {
                if ((k = ler_cadeia(p + i, n - i, d->tmp_nome, &nn)) < 0) return k;
                i += (unsigned)k;
            }
            if ((k = ler_cadeia(p + i, n - i, d->tmp_valor, &nv)) < 0) return k;
            i += (unsigned)k;
            if (indexar) tabela_juntar(d, d->tmp_nome, nn, d->tmp_valor, nv);
            pode_tamanho = false;
        }
        if (cb && cb(ctx, d->tmp_nome, nn, d->tmp_valor, nv) != 0) return HPACK_ERRO_CB;
    }
    return 0;
}

/* ------------------------------------------------------------ el codificador */

static int literal(uint8_t *s, unsigned max, const char *t, unsigned n)
{
    int hn = hpack_huffman_tamanho((const uint8_t *)t, n);
    int k;
    if ((unsigned)hn < n) {
        if ((k = hpack_int_escrever(s, max, 0x80, 7, (uint32_t)hn)) < 0) return -1;
        int h = hpack_huffman_codificar((const uint8_t *)t, n, s + k, max - (unsigned)k);
        return h < 0 ? -1 : k + h;
    }
    if ((k = hpack_int_escrever(s, max, 0, 7, n)) < 0 || (unsigned)k + n > max) return -1;
    memcpy(s + k, t, n);
    return k + (int)n;
}

int hpack_codificar(uint8_t *s, unsigned max, const char *nome, unsigned nn, const char *valor, unsigned nv, bool sensivel)
{
    int idx_nome = 0;
    for (int i = 1; i <= ESTATICA_N; i++) {
        if (largo(estatica[i].nome) != nn || memcmp(estatica[i].nome, nome, nn)) continue;
        if (largo(estatica[i].valor) == nv && !memcmp(estatica[i].valor, valor, nv) && nv)
            return hpack_int_escrever(s, max, 0x80, 7, (uint32_t)i);   /* la pareja entera está: indexado */
        if (!idx_nome) idx_nome = i;
    }
    int k = hpack_int_escrever(s, max, sensivel ? 0x10 : 0x00, 4, (uint32_t)idx_nome);
    if (k < 0) return -1;
    if (!idx_nome) {
        int r = literal(s + k, max - (unsigned)k, nome, nn);
        if (r < 0) return -1;
        k += r;
    }
    int r = literal(s + k, max - (unsigned)k, valor, nv);
    return r < 0 ? -1 : k + r;
}

/* ------------------------------------------------------------ HTTP/1.1 <-> HTTP/2 */

/* Las cabeceras propias de la conexión, que HTTP/2 prohíbe (RFC 9113, 8.2.2). */
static bool de_conexao(const char *nome, unsigned nn)
{
    return igual_ci(nome, nn, "connection") || igual_ci(nome, nn, "keep-alive") || igual_ci(nome, nn, "proxy-connection") ||
           igual_ci(nome, nn, "transfer-encoding") || igual_ci(nome, nn, "upgrade");
}

int h2_pedido_de_h1(const char *pedido, int n, const char *esquema, uint8_t *bloco, int max, char *metodo)
{
    /* la línea de petición: «MÉTODO camino HTTP/1.1» */
    int i = 0;
    while (i < n && pedido[i] != ' ') i++;
    if (i == 0 || i >= 12 || i >= n) return -1;
    memcpy(metodo, pedido, (size_t)i);
    metodo[i] = 0;
    int c0 = ++i;
    while (i < n && pedido[i] != ' ' && pedido[i] != '\r' && pedido[i] != '\n') i++;
    int cn = i - c0;
    if (cn <= 0) return -1;
    while (i < n && pedido[i] != '\n') i++;
    i++;
    /* el Host, para :authority (se busca antes: las seudo-cabeceras van primero) */
    const char *host = NULL;
    unsigned nhost = 0;
    for (int j = i; j < n;) {
        int f = j;
        while (f < n && pedido[f] != '\n') f++;
        int fl = f;
        if (fl > j && pedido[fl - 1] == '\r') fl--;
        if (fl == j) break;
        int dp = j;
        while (dp < fl && pedido[dp] != ':') dp++;
        if (dp < fl && igual_ci(pedido + j, (unsigned)(dp - j), "host")) {
            int v = dp + 1;
            while (v < fl && (pedido[v] == ' ' || pedido[v] == '\t')) v++;
            host = pedido + v;
            nhost = (unsigned)(fl - v);
        }
        j = f + 1;
    }
    if (!host) return -1;
    int k = 0, r;
#define PONER(nm, nnm, vl, nvl, sens) do { r = hpack_codificar(bloco + k, (unsigned)(max - k), nm, nnm, vl, nvl, sens); if (r < 0) return -1; k += r; } while (0)
    PONER(":method", 7, metodo, (unsigned)largo(metodo), false);
    PONER(":scheme", 7, esquema, largo(esquema), false);
    PONER(":authority", 10, host, nhost, false);
    PONER(":path", 5, pedido + c0, (unsigned)cn, false);
    for (int j = i; j < n;) {
        int f = j;
        while (f < n && pedido[f] != '\n') f++;
        int fl = f;
        if (fl > j && pedido[fl - 1] == '\r') fl--;
        if (fl == j) break;
        int dp = j;
        while (dp < fl && pedido[dp] != ':') dp++;
        unsigned nn = (unsigned)(dp - j);
        if (dp < fl && nn > 0 && nn < 64 && !de_conexao(pedido + j, nn) && !igual_ci(pedido + j, nn, "host")) {
            char nome[64];
            for (unsigned q = 0; q < nn; q++) nome[q] = minusc(pedido[j + (int)q]);
            int v = dp + 1;
            while (v < fl && (pedido[v] == ' ' || pedido[v] == '\t')) v++;
            int fv = fl;
            while (fv > v && (pedido[fv - 1] == ' ' || pedido[fv - 1] == '\t')) fv--;
            bool te = igual_ci(nome, nn, "te");
            if (!te || igual_ci(pedido + v, (unsigned)(fv - v), "trailers")) {
                bool sens = igual_ci(nome, nn, "cookie") || igual_ci(nome, nn, "authorization") || igual_ci(nome, nn, "proxy-authorization");
                PONER(nome, nn, pedido + v, (unsigned)(fv - v), sens);
            }
        }
        j = f + 1;
    }
#undef PONER
    return k;
}

int h2_cabecalho_valido(const char *nome, unsigned nn, const char *valor, unsigned nv)
{
    if (!nn) return -1;
    for (unsigned i = 0; i < nv; i++) if (valor[i] == 0 || valor[i] == '\r' || valor[i] == '\n') return -1;
    unsigned i0 = nome[0] == ':' ? 1 : 0;
    if (i0 && nn == 1) return -1;
    for (unsigned i = i0; i < nn; i++) {
        unsigned char c = (unsigned char)nome[i];
        if (c >= 'A' && c <= 'Z') return -1;                        /* en HTTP/2, siempre minúsculas */
        if (c <= 0x20 || c >= 0x7F || c == ':') return -1;
    }
    if (i0) return 1;
    if (de_conexao(nome, nn)) return -1;
    return 0;
}
