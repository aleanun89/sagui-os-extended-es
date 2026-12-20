// SPDX-License-Identifier: GPL-3.0-only
/* par.h - parejas de sockets locales con paso de descriptores (D648). Ver par.c. */
#ifndef SAGUI_PAR_H
#define SAGUI_PAR_H
#include "tipos.h"
#include "abi.h"

struct arquivo;

#define PAR_TAM 4096u   /* bytes en camino en cada sentido */

/* Los descriptores que viajan con un mensaje: ficheros abiertos con una referencia tomada. */
typedef struct {
    uint32_t pos;                          /* byte del flujo (contado desde el principio, da la vuelta) al que van pegados */
    uint32_t n;
    struct arquivo *v[PAR_FDS_MAX];
} par_carga_t;

typedef struct {
    uint8_t     buf[PAR_TAM];
    uint32_t    ini, qtd;
    uint32_t    lidos;                     /* total sacado del flujo: la posición de lo primero que queda */
    par_carga_t carga[PAR_CARGAS_MAX];
    uint32_t    c_ini, c_n;
    bool        sem_escritor, sem_leitor;
} par_via_t;

typedef struct par {
    par_via_t via[2];                      /* via[k]: lo que escribe el extremo k y lee el otro */
    int       pontas;                      /* extremos que siguen usando la estructura */
} par_t;

par_t   *par_criar(void);
int32_t  par_escrever(par_t *p, int lado, const void *buf, uint32_t n, struct arquivo *const *v, uint32_t nv);
int32_t  par_ler(par_t *p, int lado, void *buf, uint32_t n, bool espiar, par_carga_t *carga);
int32_t  par_disponivel(par_t *p, int lado);
uint32_t par_sondar(par_t *p, int lado);
void     par_desligar(par_t *p, int lado, bool ler, bool escrever);
void     par_fechar(par_t *p, int lado);
bool     par_cabe_transito(uint32_t n);

/* arquivos.c: las referencias de un fichero abierto. */
void     arquivos_segurar(struct arquivo *a);
void     arquivos_soltar(struct arquivo *a);

#endif
