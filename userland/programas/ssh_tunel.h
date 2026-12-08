// SPDX-License-Identifier: GPL-2.0-or-later
/* ssh_tunel.h - lo que comparten el sshd (ssh -L hacia SaguiOS, D253) y el
 * cliente ssh (ssh -R y ssh -L desde SaguiOS, D603) para mover los datos de un
 * túnel entre un canal SSH y un socket TCP sin que una escritura espere.
 *
 * Escribir en un socket con la cola de envío llena espera; para que un destino
 * que no lee no pare la conexión SSH entera, se escribe solo lo que cabe, que
 * se pregunta al kernel con INFO_SOCKETS (D079). */
#ifndef SSH_TUNEL_H
#define SSH_TUNEL_H
#include "sagui.h"

#define TX_KERNEL      16384u   /* lo que cabe seguro en la cola de envío de un socket (TX_TAM_MIN de tcp.c) */

/* Bytes que se pueden escribir en el socket TCP de este proceso con esa
 * dirección remota, puerto remoto y puerto local sin que la escritura espere.
 * Si no aparece (no debería), 512: poco a poco, con el plazo del socket. */
static inline unsigned ssh_sk_livre(uint32_t ip_remoto, unsigned porta_remota, unsigned porta_local)
{
    static info_socket_t v[48];
    int n = info_sistema(INFO_SOCKETS, v, 48);
    int eu = meu_pid();
    for (int i = 0; i < n; i++) {
        const info_conexao_t *k = &v[i].c;
        if (k->tipo != SOCK_TCP || k->pid != eu || k->porta_local != porta_local || k->porta_remota != porta_remota ||
            k->ip_remoto != ip_remoto) continue;
        return k->na_fila_tx < TX_KERNEL ? TX_KERNEL - k->na_fila_tx : 0;
    }
    return 512;
}

#endif
