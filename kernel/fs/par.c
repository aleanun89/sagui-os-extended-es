// SPDX-License-Identifier: GPL-3.0-only
/* par.c - parejas de sockets locales: socketpair(AF_UNIX, SOCK_STREAM) con SCM_RIGHTS (D648).
 *
 * Dos flujos de bytes cruzados, cada uno con su búfer circular, como dos tuberías (pipe.c) en un objeto. Las
 * esperas son las de la D010: quien no puede seguir se bloquea en la pareja y repite la llamada.
 *
 * El paso de descriptores. Un mensaje puede llevar ficheros abiertos: cada uno viaja con una referencia propia, así
 * que sigue abierto aunque quien lo mandó lo cierre o muera. Van en una cola aparte, anotados con la posición del
 * flujo del primer byte del mensaje. par_ler() se para antes del siguiente mensaje que lleve descriptores, de modo
 * que una lectura entrega los de un solo mensaje, y siempre con su primer byte. La referencia pasa a la tabla de
 * quien recibe o se suelta (no cabe, read() corriente, la pareja se cierra).
 *
 * Por qué no hay fugas: los descriptores de un flujo solo los puede recibir el extremo que lo lee. Cuando ese
 * extremo se cierra (o deja de leer, shutdown), se sueltan los pendientes y sem_leitor impide que entren más. Una
 * pareja no puede viajar dentro de otra (arquivos.c la rechaza), así que no hay ciclos de referencias ni recursión
 * al soltar.
 *
 * Soltar un fichero puede dormir (cerrar en un disco) y, mientras, el otro extremo puede cerrarse: "pontas" se baja
 * al final, y solo el último libera la memoria. */
#include "par.h"
#include "memoria.h"
#include "processo.h"
#include "sistema.h"
#include "texto.h"

static uint32_t em_transito;   /* descriptores en camino en todas las parejas */

bool par_cabe_transito(uint32_t n) { return em_transito + n <= PAR_TRANSITO_MAX; }

par_t *par_criar(void)
{
    par_t *p = kcalloc(sizeof *p);
    if (p) p->pontas = 2;
    return p;
}

int32_t par_escrever(par_t *p, int lado, const void *buf, uint32_t n, struct arquivo *const *v, uint32_t nv)
{
    par_via_t *f = &p->via[lado];
    if (f->sem_leitor || f->sem_escritor) return ERRO_PIPE_QUEBRADO;
    if (n == 0) return nv ? ERRO_INVALIDO : 0;
    if (nv && !par_cabe_transito(nv)) return ERRO_LIMITE;
    if (f->qtd == PAR_TAM || (nv && f->c_n == PAR_CARGAS_MAX)) {
        bloquear(p);
        return SIS_REPETIR;
    }
    if (nv) {
        par_carga_t *c = &f->carga[(f->c_ini + f->c_n) % PAR_CARGAS_MAX];
        c->pos = f->lidos + f->qtd;
        c->n = nv;
        for (uint32_t i = 0; i < nv; i++) { arquivos_segurar(v[i]); c->v[i] = v[i]; }
        f->c_n++;
        em_transito += nv;
    }
    uint32_t k = n < PAR_TAM - f->qtd ? n : PAR_TAM - f->qtd;
    uint32_t w = (f->ini + f->qtd) % PAR_TAM, t = k < PAR_TAM - w ? k : PAR_TAM - w;
    memcpy(f->buf + w, buf, t);
    memcpy(f->buf, (const uint8_t *)buf + t, k - t);
    f->qtd += k;
    acordar(p);
    return (int32_t)k;
}

/* "carga" recibe los descriptores pegados al primer byte leído (n = 0 si no había); quien llama se queda con sus
 * referencias. Espiando no se entregan. */
int32_t par_ler(par_t *p, int lado, void *buf, uint32_t n, bool espiar, par_carga_t *carga)
{
    par_via_t *f = &p->via[1 - lado];
    carga->n = 0;
    if (n == 0) return 0;
    if (f->sem_leitor) return 0;   /* shutdown(SHUT_RD) */
    if (f->qtd == 0) {
        if (f->sem_escritor) return 0;
        bloquear(p);
        return SIS_REPETIR;
    }
    uint32_t k = n < f->qtd ? n : f->qtd;
    for (uint32_t i = 0; i < f->c_n; i++) {
        uint32_t d = f->carga[(f->c_ini + i) % PAR_CARGAS_MAX].pos - f->lidos;
        if (d == 0) continue;      /* los de este mensaje */
        if (d < k) k = d;          /* hasta el mensaje siguiente con descriptores */
        break;
    }
    uint32_t t = k < PAR_TAM - f->ini ? k : PAR_TAM - f->ini;
    memcpy(buf, f->buf + f->ini, t);
    memcpy((uint8_t *)buf + t, f->buf, k - t);
    if (espiar) return (int32_t)k;
    if (f->c_n && f->carga[f->c_ini].pos == f->lidos) {
        *carga = f->carga[f->c_ini];
        f->c_ini = (f->c_ini + 1) % PAR_CARGAS_MAX;
        f->c_n--;
        em_transito -= carga->n;
    }
    f->ini = (f->ini + k) % PAR_TAM;
    f->qtd -= k;
    f->lidos += k;
    acordar(p);
    return (int32_t)k;
}

int32_t par_disponivel(par_t *p, int lado)
{
    const par_via_t *f = &p->via[1 - lado];
    if (f->qtd && !f->sem_leitor) return (int32_t)f->qtd;
    return f->sem_escritor || f->sem_leitor ? ERRO_PIPE_QUEBRADO : 0;
}

uint32_t par_sondar(par_t *p, int lado)
{
    const par_via_t *e = &p->via[lado], *l = &p->via[1 - lado];
    uint32_t r = 0;
    if (l->qtd || l->sem_escritor || l->sem_leitor) r |= SONDA_LER;       /* datos, o el fin, sin esperar */
    if (e->qtd < PAR_TAM || e->sem_leitor || e->sem_escritor) r |= SONDA_ESCREVER;   /* o el error, sin esperar */
    if (e->sem_leitor && l->sem_escritor) r |= SONDA_FECHADO;
    return r;
}

/* Nadie leerá más este flujo: se tiran los bytes y se sueltan los descriptores, de uno en uno y con la cola siempre
 * coherente, porque soltar puede dormir. */
static void sem_leitor(par_via_t *f)
{
    f->sem_leitor = true;
    memset(f->buf, 0, sizeof f->buf);   /* D372: puede haber secretos */
    f->lidos += f->qtd;
    f->ini = f->qtd = 0;
    while (f->c_n) {
        par_carga_t *c = &f->carga[f->c_ini];
        if (c->n) {
            struct arquivo *a = c->v[--c->n];
            em_transito--;
            arquivos_soltar(a);
            continue;
        }
        f->c_ini = (f->c_ini + 1) % PAR_CARGAS_MAX;
        f->c_n--;
    }
}

void par_desligar(par_t *p, int lado, bool ler, bool escrever)
{
    if (escrever) p->via[lado].sem_escritor = true;
    if (ler) sem_leitor(&p->via[1 - lado]);
    acordar(p);
}

void par_fechar(par_t *p, int lado)
{
    par_desligar(p, lado, true, true);
    if (--p->pontas > 0) return;
    memset(p, 0, sizeof *p);
    kfree(p);
}
