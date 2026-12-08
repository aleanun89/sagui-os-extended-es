// SPDX-License-Identifier: GPL-2.0-or-later
/* giro.h - esperas de los drivers de disco sin interrupción que no paran el sistema (D614).
 *
 * Un driver que espera girando (mira el dispositivo una y otra vez, cediendo la CPU si acaso)
 * lo hace dentro de una llamada al sistema: con las interrupciones apagadas y el cerrojo general
 * tomado. Si nadie más está listo, ceder() vuelve enseguida y el giro sigue: el tic del reloj no
 * se atiende (en la CPU 0 porque las interrupciones están apagadas; en otra, porque la CPU 0 espera
 * el cerrojo general), así que los que duermen (la red, la interfaz, el Wi-Fi que se sondea cada
 * 10 ms) no despiertan y el reloj pierde tics. Visto en el HP 745 G3: copiar un fichero en el
 * pendrive (xHCI sin interrupción) dejaba la red y la interfaz paradas hasta el final.
 *
 * La regla: girar está bien mientras el tic no se atrase. En cuanto pasa un tic entero (por el TSC)
 * sin que el reloj avance, quien gira duerme hasta el tic siguiente: como ese tic ya está pendiente,
 * llega en cuanto la CPU abre las interrupciones (o la CPU 0 toma el cerrojo), despierta a todos
 * los que tocaba y a quien giraba, que sigue. Una orden corta no se nota; una larga cede la CPU
 * una vez por tic, que es lo que necesitan los demás.
 *
 * Solo para procesos y tareas que pueden dormir (no el ocioso, no dentro de una IRQ).
 *
 * Con «d614_giro no» en /sistema/conf/acpi-depurar.conf (giro_ligado, trava.h) no se duerme nunca: se gira
 * cediendo la CPU como antes de la D614. */
#ifndef SAGUI_GIRO_H
#define SAGUI_GIRO_H
#include "tipos.h"
#include "prazo.h"
#include "relogio.h"
#include "processo.h"
#include "cpu.h"
#include "trava.h"

#define GIRO_VOLTAS 2000u   /* sin TSC: vueltas que cuentan como un tic */

typedef struct {
    uint64_t tsc;      /* cuándo se vio avanzar el reloj por última vez */
    uint32_t tic;      /* el tic que se vio */
    uint32_t voltas;   /* sin TSC: vueltas desde entonces */
    uint32_t sonos;    /* veces que se durmió por un tic atrasado (cifras) */
} giro_t;

/* ¿Puede quien llama dormir un tic? Un proceso o tarea del kernel, fuera de una IRQ. */
static inline bool giro_pode_dormir(void)
{
    processo_t *p = processo_atual();
    return p && p->pid != 0 && !contexto_irq();
}

/* true si el reloj lleva un tic entero sin avanzar desde que se vio por última vez. */
static inline bool giro_tic_atrasado(giro_t *g)
{
    if (!giro_ligado) return false;
    uint32_t t = relogio_tiques();
    if (t != g->tic || !g->tsc) {
        g->tic = t;
        g->tsc = prazo_tsc();
        g->voltas = 0;
        return false;
    }
    uint32_t khz = hw_tsc_khz();
    if (khz) return prazo_tsc() - g->tsc >= (uint64_t)khz * (1000u / TIQUES_POR_SEGUNDO);
    return ++g->voltas >= GIRO_VOLTAS;
}

/* Duerme hasta el tic siguiente (o hasta acordar(canal), si alguien avisa antes). Con las interrupciones
 * apagadas mientras tanto: una tarea del kernel (IF=1) a la que el tic quitara la CPU entre bloquear() y el
 * plazo se quedaría dormida sin plazo, y sin interrupción del dispositivo nadie la despertaría. */
static inline void giro_dormir(giro_t *g, const void *canal)
{
    processo_t *p = processo_atual();
    bool i0 = int_salva_desliga();
    g->sonos++;
    p->acordar_em = relogio_tiques() + 1;
    bloquear(canal);
    ceder();
    p->acordar_em = 0;
    int_restaura(i0);
}

/* Una vuelta de una espera que cede la CPU: ceder() o, si el tic se atrasa (y se puede dormir),
 * dormir hasta él. Para los drivers que esperan girando con ceder() (EHCI, UHCI y OHCI sin IRQ). */
static inline void giro_ceder(giro_t *g, const void *canal)
{
    if (giro_pode_dormir() && giro_tic_atrasado(g)) giro_dormir(g, canal);
    else ceder();
}

#endif
