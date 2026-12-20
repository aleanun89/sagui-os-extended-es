// SPDX-License-Identifier: GPL-3.0-only
/* uso.c - las cuentas de recursos de un proceso, para getrusage (D648).
 *
 * El tiempo del kernel no puede ir por tics: las llamadas se atienden con las interrupciones apagadas, el tic espera
 * hasta la vuelta al programa y los de una llamada larga se pierden. Se mide con el TSC alrededor de cada llamada, sin lo
 * que el hilo duerme dentro. El del programa sí va por tics, menos los que esperaban (entran justo en la instrucción a la
 * que vuelve la llamada). Los fallos de página y las llamadas rápidas (D633) no se miden. Lo demás se cuenta donde pasa: los fallos de página en pilha.c, los sectores en cache_disco.c, los cambios de contexto en
 * escalonar(). Cada hilo lleva lo suyo, sin cerrojos de más; al liberarse pasa al proceso. Lo de los hijos se suma al
 * recogerlos con wait, como en Linux: un hijo que nadie recoge (SA_NOCLDWAIT) no cuenta.
 *
 * El tamaño residente máximo no tiene un contador (habría que llevarlo en cada alta y baja de páginas): se mide
 * recorriendo las tablas cuando puede estar en su máximo: al terminar, al hacer exec, al preguntar y antes de
 * devolver memoria (como mucho una vez por tic). */
#include "abi.h"
#include "info_hardware.h"
#include "prazo.h"
#include "processo.h"
#include "relogio.h"
#include "sistema.h"
#include "texto.h"

void uso_medir_residente(processo_t *l)
{
    if (!l->usuario || l->espaco == espaco_kernel()) return;
    uint32_t kb = espaco_paginas_usuario(l->espaco) * 4;
    if (kb > l->uso.residente_max_kb) l->uso.residente_max_kb = kb;
}

void uso_tique(processo_t *p, const quadro_t *q)
{
    if ((q->cs & 3) && q->eip != p->volta_eip) p->uso.tiques_usuario++;
}

void uso_chamada_inicio(processo_t *p) { p->chamada_ini = prazo_tsc(); }

static void cerrar_tramo(processo_t *p)
{
    uint64_t ahora = prazo_tsc();
    if (p->chamada_ini && ahora > p->chamada_ini) p->uso.ciclos_sistema += ahora - p->chamada_ini;
}

void uso_chamada_fim(processo_t *p)
{
    cerrar_tramo(p);
    p->chamada_ini = 0;
}

/* El hilo se para en medio de la llamada (em_chamada sigue puesto): al volver a la CPU se cuenta otro tramo. */
void uso_chamada_pausa(processo_t *p) { uso_chamada_fim(p); }
void uso_chamada_segue(processo_t *p) { if (p->quadro_chamada) p->chamada_ini = prazo_tsc(); }

static void somar(conta_uso_t *a, const conta_uso_t *b)
{
    a->tiques_usuario += b->tiques_usuario;
    a->ciclos_sistema += b->ciclos_sistema;
    a->faltas_menores += b->faltas_menores;
    a->faltas_maiores += b->faltas_maiores;
    a->setores_lidos += b->setores_lidos;
    a->setores_escritos += b->setores_escritos;
    a->trocas_voluntarias += b->trocas_voluntarias;
    a->trocas_involuntarias += b->trocas_involuntarias;
    if (b->residente_max_kb > a->residente_max_kb) a->residente_max_kb = b->residente_max_kb;
}

void uso_somar_hilo(processo_t *l, const processo_t *h)
{ somar(&l->uso_hilos, &h->uso); }

/* Lo del proceso entero: el líder y los hilos que siguen en la tabla. */
static void do_processo(processo_t *l, conta_uso_t *v)
{
    *v = l->uso;
    somar(v, &l->uso_hilos);
    for (int i = 1; i < MAX_PROCESSOS; i++) {
        processo_t *h = processo_indice(i);
        if (h->estado == P_LIVRE || h->lider != l) continue;
        somar(v, &h->uso);
    }
}

/* De los tics y los ciclos a milisegundos. */
static void em_ms(conta_uso_t *v)
{
    uint32_t khz = hw_tsc_khz();
    v->sistema_ms = khz ? (uint32_t)(v->ciclos_sistema / khz) : 0;
    v->usuario_ms = v->tiques_usuario * (1000 / TIQUES_POR_SEGUNDO);
}

void uso_somar_filho(processo_t *pai, processo_t *filho)
{
    conta_uso_t v;
    do_processo(filho, &v);
    em_ms(&v);
    pai->uso_filhos.usuario_ms += v.usuario_ms + filho->uso_filhos.usuario_ms;
    pai->uso_filhos.sistema_ms += v.sistema_ms + filho->uso_filhos.sistema_ms;
    somar(&pai->uso_filhos, &v);
    somar(&pai->uso_filhos, &filho->uso_filhos);
}

int32_t sis_uso(uint32_t quem, uint32_t ptr, uint32_t n, uint32_t d, uint32_t e)
{
    (void)d; (void)e;
    if (n != sizeof(uso_recursos_t)) return ERRO_INVALIDO;
    uso_recursos_t *u = (uso_recursos_t *)ptr, r;
    if (!usuario_ok(u, sizeof *u, true)) return ERRO_ENDERECO;
    processo_t *t = processo_atual(), *l = processo_lider(t);
    conta_uso_t v;
    switch ((int32_t)quem) {
    case USO_PROCESSO:
        uso_medir_residente(l);
        do_processo(l, &v);
        em_ms(&v);
        break;
    case USO_HILO:
        uso_medir_residente(l);
        v = t->uso;
        v.residente_max_kb = l->uso.residente_max_kb;   /* la memoria es del proceso */
        em_ms(&v);
        break;
    case USO_FILHOS:
        v = l->uso_filhos;
        break;
    default:
        return ERRO_INVALIDO;
    }
    memset(&r, 0, sizeof r);
    r.usuario_ms = v.usuario_ms;
    r.sistema_ms = v.sistema_ms;
    r.residente_max_kb = v.residente_max_kb;
    r.faltas_menores = v.faltas_menores;
    r.faltas_maiores = v.faltas_maiores;
    r.setores_lidos = v.setores_lidos;
    r.setores_escritos = v.setores_escritos;
    r.trocas_voluntarias = v.trocas_voluntarias;
    r.trocas_involuntarias = v.trocas_involuntarias;
    *u = r;
    return 0;
}
