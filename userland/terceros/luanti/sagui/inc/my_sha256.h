/* SPDX-License-Identifier: GPL-3.0-or-later */
/* my_sha256.h - el SHA-256 de Luanti con el de SaguiOS (D675).
 *
 * Luanti trae el de la OpenSSL antigua (lib/sha256), cuya licencia pide una mención publicitaria incompatible con la GPL del
 * resto del programa. Estas son las cuatro funciones que usa, sobre kernel/lib/sha256.c (escrito a partir de FIPS 180-4). */
#ifndef SAGUI_LUANTI_MY_SHA256_H
#define SAGUI_LUANTI_MY_SHA256_H
#include <stddef.h>

#define SHA256_DIGEST_LENGTH 32

#ifdef __cplusplus
extern "C" {
#endif
/* Igual que sha256_t de kernel/inc/sha256.h. */
typedef struct {
	unsigned int h[8];
	unsigned char bloco[64];
	unsigned int usados;
	unsigned long long total;
} SHA256_CTX;
void sha256_iniciar(SHA256_CTX *c);
void sha256_somar(SHA256_CTX *c, const void *dados, unsigned n);
void sha256_fim(SHA256_CTX *c, unsigned char *saida);
#ifdef __cplusplus
}
#endif

static inline int my_SHA256_Init(SHA256_CTX *c) { sha256_iniciar(c); return 1; }
static inline int my_SHA256_Update(SHA256_CTX *c, const void *d, size_t n) { sha256_somar(c, d, (unsigned)n); return 1; }
static inline int my_SHA256_Final(unsigned char *md, SHA256_CTX *c) { sha256_fim(c, md); return 1; }
static inline unsigned char *my_SHA256(const unsigned char *d, size_t n, unsigned char *md)
{
	SHA256_CTX c;
	my_SHA256_Init(&c);
	my_SHA256_Update(&c, d, n);
	my_SHA256_Final(md, &c);
	return md;
}
#endif
