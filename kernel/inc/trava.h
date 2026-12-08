// SPDX-License-Identifier: GPL-2.0-or-later
/* trava.h - cerrojo de exclusión mutua del kernel (D095).
 *
 * Hasta D095 el kernel nunca cedía la CPU a mitad de una llamada al sistema:
 * todo corría con las interrupciones desactivadas y, por tanto, sin concurrencia.
 * Ahora una E/S USB larga duerme (cede el turno) a mitad de la operación, y otro
 * proceso puede entrar en el mismo código (el FAT32, el driver EHCI) mientras la
 * primera todavía no ha terminado. El cerrojo serializa esas entradas.
 *
 * Es reentrante (el mismo proceso puede volver a tomarla) y a prueba de dueño
 * muerto: si un proceso es terminado (Ctrl+C, "matar") durmiendo con el cerrojo,
 * quien espera lo toma y llama a la función de recuperación del cerrojo. */
#ifndef SAGUI_TRAVA_H
#define SAGUI_TRAVA_H
#include "tipos.h"

struct processo;

typedef struct trava {
    struct processo *dono;
    int      pid_dono;
    int      profundidade;
    void   (*ao_roubar)(void);   /* limpia lo que dejó a medias el dueño muerto (puede ser NULL) */
    /* D614: reparto justo. Al soltarlo con alguien esperando, el bloqueo queda para los que esperaban
     * ("vez_espera"): quien llega de nuevo (típicamente el mismo que acaba de soltarlo y vuelve a por
     * él en la llamada siguiente) se pone a la cola. Sin esto, un proceso que copia un fichero lo
     * soltaba y lo volvía a tomar sin ceder nunca la CPU, y los demás no lo conseguían hasta el final. */
    uint16_t esperando;         /* pista: cuántos esperan (se recuenta en la tabla de procesos) */
    bool     vez_espera;        /* libre, pero reservado a uno de los que esperaban */
} trava_t;

void trava_pegar(trava_t *t);
void trava_soltar(trava_t *t);
bool trava_tentar(trava_t *t);   /* sin esperar: false si otro es el dueño */

/* D614: interruptores para bisecar en una máquina real (/sistema/conf/acpi-depurar.conf, D514), «si» de serie:
 *   d614_justo   el reparto justo de arriba
 *   d614_giro    las esperas sin interrupción que duermen hasta el tic (giro.h)
 *   d614_trozos  el vaciado de la caché a trozos (cache_disco.c)
 * Los lee trava_conf_d614() al leer ese fichero (antes de acpi_iniciar, con la raíz ya montada). */
extern bool trava_reparto_justo, giro_ligado, cache_trozos;
void trava_conf_d614(void);

/* D614: el vigía, en el tic de la CPU 0 (una vez por segundo). Si un proceso lleva más de 30 s esperando un
 * cerrojo, o sigue dormido mucho después del tic en que tenía que despertar, deja en el registro el estado de
 * todos los procesos y de los cerrojos que esperan (y lo guarda en la RAM que sobrevive a un reinicio en
 * caliente, rastro.c); en una imagen de depuración (D418) lo enseña además en la pantalla, sobre el escritorio. */
void trava_vigiar(uint32_t agora);

#endif
