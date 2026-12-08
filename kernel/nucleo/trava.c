// SPDX-License-Identifier: GPL-2.0-or-later
/* trava.c - exclusión mutua entre procesos y tareas del kernel (D095).
 *
 * Quien no consigue el bloqueo se duerme en su dirección y es despertado por
 * quien lo suelta; un plazo de un tic garantiza que, aunque el aviso se pierda
 * (dueño terminado por la fuerza), la espera vuelva a comprobar al dueño. El proceso 0
 * (ocioso) nunca queda fuera del planificador, así que sólo cede el turno.
 *
 * Dentro de una IRQ (por ejemplo, Ctrl+C terminando un proceso que tiene
 * archivos abiertos) no se espera: se sigue sin el bloqueo.
 *
 * Antes de que exista el planificador ("atual" nulo) nadie compite: el bloqueo
 * no hace nada.
 *
 * D614: reparto justo. El kernel no se expropia: un proceso que suelta el
 * bloqueo sigue en la CPU y, si vuelve a pedirlo enseguida (una copia: read,
 * write, read... cada llamada toma y suelta trava_fs), lo encontraba libre y
 * lo tomaba otra vez antes de que corriera el que esperaba, que despertaba,
 * lo veía ocupado y volvía a dormir. Así, mientras durase la copia, nadie más
 * tocaba un fichero (la interfaz y el sshd parados, fallo del HP 745 G3). Ahora,
 * al soltarlo con alguien esperando, queda reservado a los que esperaban
 * ("vez_espera"): quien llega nuevo se pone a la cola hasta que uno de ellos lo
 * tome. Los que esperan se cuentan en la tabla de procesos (trava_esperada),
 * así que un proceso terminado mientras esperaba no deja la reserva puesta.
 *
 * D614 (HP 745 G3, 2.ª prueba): las tareas del kernel corren con las interrupciones
 * puestas y el tic les quita la CPU en cualquier punto (tarefa_kernel: IF=1). Entre
 * «está libre» y «es mío» (y, con el reparto justo, mientras se cuentan los que
 * esperan, que recorre toda la tabla) otro podía tomarlo: dos dueños, y al soltarlo
 * el primero («no es mío») quedaba tomado para siempre. Ahora tomar, soltar e
 * intentar van enteros con las interrupciones apagadas (ceder funciona igual). */
#include "trava.h"
#include "cpu.h"
#include "processo.h"
#include "relogio.h"
#include "console.h"
#include "rastro.h"
#include "bootinfo.h"
#include "depurar_arranque.h"

bool trava_reparto_justo = true;   /* D614: ver trava.h */
bool giro_ligado = true;           /* D614: giro.h */

static bool dono_morto(const trava_t *t)
{
    processo_t *p = processo_por_pid(t->pid_dono);
    return !p || p != t->dono || p->estado == P_ZUMBI;
}

/* D614: ¿queda alguien vivo esperando "t"? Dormido en él, o ya despierto y aún sin
 * haber vuelto a mirar (listo o en otra CPU). Un terminado (zombi o hueco libre) no cuenta. */
static uint16_t contar_esperando(const trava_t *t)
{
    uint16_t n = 0;
    for (int i = 0; i < MAX_PROCESSOS; i++) {
        processo_t *p = processo_indice(i);
        if (p->trava_esperada != t) continue;
        if ((p->estado == P_BLOQUEADO && p->espera == t) || p->estado == P_PRONTO || p->estado == P_EXECUTANDO) n++;
    }
    return n;
}

void trava_pegar(trava_t *t)
{
    processo_t *eu = processo_atual();
    if (!eu) return;
    bool i0 = int_salva_desliga();   /* D614: sin el tic en medio (ver arriba) */
    bool esperou = false;
    for (;;) {
        if (t->profundidade == 0) {
            /* D614: libre; si está reservado a los que esperaban, solo lo toma uno de ellos
             * (o cualquiera, si ya no queda ninguno vivo). Dentro de una IRQ se toma como
             * siempre: la IRQ no duerme y lo suelta antes de volver. */
            if (!t->vez_espera || esperou || contexto_irq()) break;
            if ((t->esperando = contar_esperando(t)) == 0) break;
        } else {
            /* Reentrada: el mismo proceso, no solo la misma entrada de la tabla.
             * Un dueño que murió con el bloqueo deja su entrada libre, y el
             * siguiente proceso que la ocupa tiene el mismo puntero pero otro pid:
             * para él el bloqueo es de un muerto (si no, sumaba profundidad a un
             * bloqueo ajeno y los demás lo robaban mientras lo usaba). */
            if (t->dono == eu && t->pid_dono == eu->pid) break;
            if (dono_morto(t)) {
                t->profundidade = 0;
                if (t->ao_roubar) t->ao_roubar();
                break;
            }
        }
        /* Dentro de una IRQ ningún otro proceso corre: esperar sería trabar
         * la máquina. Se sigue sin el bloqueo, como antes de que existiera (D095). */
        if (contexto_irq()) { int_restaura(i0); return; }
        if (!esperou) {
            esperou = true;
            eu->trava_esperada = t;
            eu->trava_desde = relogio_tiques();
            t->esperando++;
        }
        /* Quien espera cede el turno con las interrupciones apagadas: el "int"
         * de ceder funciona igual. */
        if (eu->pid != 0) {
            eu->acordar_em = relogio_tiques() + 1;
            bloquear(t);
            ceder();
            eu->acordar_em = 0;
        } else {
            /* D379: el ocioso (proceso 0) no puede dormir y suele llegar aquí con las
             * interrupciones apagadas (carga un programa: con la raíz en disco, del ext2).
             * Si el dueño del bloqueo duerme esperando la IRQ de su DMA, ceder sin
             * interrupciones vuelve siempre al ocioso: ni la IRQ ni el reloj llegan y la
             * máquina se queda girando (visto en h387: shell sin prompt, ~1 de cada 4
             * arranques). Se espera un tic con las interrupciones encendidas. */
            int_liga();
            cpu_espera();
            int_desliga();
        }
    }
    if (esperou) {
        eu->trava_esperada = NULL;
        if (t->esperando) t->esperando--;
    }
    t->vez_espera = false;   /* D614: la reserva termina en cuanto alguien lo toma */
    if (t->profundidade++ == 0) {
        t->dono = eu;
        t->pid_dono = eu->pid;
    }
    int_restaura(i0);
}

void trava_soltar(trava_t *t)
{
    processo_t *eu = processo_atual();
    if (!eu) return;
    bool i0 = int_salva_desliga();   /* D614: ver trava_pegar */
    if (t->dono == eu && t->pid_dono == eu->pid && t->profundidade != 0 &&   /* si no: nos lo quitaron */
        --t->profundidade == 0) {
        t->dono = NULL;
        /* D614: con alguien esperando, queda para él (ver arriba). */
        if (trava_reparto_justo && t->esperando && (t->esperando = contar_esperando(t)) != 0) t->vez_espera = true;
        acordar(t);
    }
    int_restaura(i0);
}

/* Toma el bloqueo sólo si está libre (o ya es nuestro). */
bool trava_tentar(trava_t *t)
{
    processo_t *eu = processo_atual();
    if (!eu) return true;
    bool i0 = int_salva_desliga();   /* D614: ver trava_pegar */
    bool ok = true;
    if (t->profundidade != 0 && !(t->dono == eu && t->pid_dono == eu->pid) && !dono_morto(t))
        ok = false;
    /* D614: libre pero reservado a quien esperaba: tampoco se toma sin esperar (salvo en una
     * IRQ, que lo suelta antes de volver; ver trava_pegar). */
    else if (t->profundidade == 0 && t->vez_espera && !contexto_irq() && (t->esperando = contar_esperando(t)) != 0)
        ok = false;
    if (ok) trava_pegar(t);   /* libre o nuestro: no espera */
    int_restaura(i0);
    return ok;
}

/* ------------------------------------------------------------ D614: interruptores y vigía */

void trava_conf_d614(void)
{
    trava_reparto_justo = depurar_arranque_sim("d614_justo", true);
    giro_ligado = depurar_arranque_sim("d614_giro", true);
    cache_trozos = depurar_arranque_sim("d614_trozos", true);
    if (!trava_reparto_justo || !giro_ligado || !cache_trozos)
        klog("[D614] interruptores: reparto justo %s, esperas que duermen hasta el tic %s, vaciado a trozos %s\n",
             trava_reparto_justo ? "si" : "NO", giro_ligado ? "si" : "NO", cache_trozos ? "si" : "NO");
}

#define VIGIA_ESPERA_S   30u   /* esperando un cerrojo más que esto: algo va mal */
#define VIGIA_DORMIDO_S  5u    /* dormido con plazo vencido hace más que esto: el tic no lo despertó */
#define VIGIA_VECES      3     /* volcados como mucho (uno por minuto) */

static const char *estado_trava_txt(int e)
{
    return e == P_PRONTO ? "listo" : e == P_EXECUTANDO ? "corre" : e == P_BLOQUEADO ? "dormido" :
           e == P_ZUMBI ? "zombi" : "libre";
}

static void volcar(bool tela, const char *motivo, uint32_t agora)
{
    void (*esc)(const char *, ...) = tela ? kprintf : klog;
    if (tela) {
        console_esconder(false);
        console_cor(COR_BRANCO, COR_VERMELHO);
    }
    esc("[D614] vigia: %s (tic %u). Procesos (pid nombre estado espera plazo cerrojo cpu; parado en: eip, "
        "y las vueltas de la pila del kernel):\n", motivo, agora);
    for (int i = 0; i < MAX_PROCESSOS; i++) {
        processo_t *p = processo_indice(i);
        if (p->estado == P_LIVRE) continue;
        uint32_t v[4] = { 0, 0, 0, 0 };
        if (p->quadro && p != processo_atual()) {
            v[0] = p->quadro->eip;
            /* Parado dentro del kernel: las direcciones de vuelta por la cadena de EBP, solo dentro de su pila. */
            uint32_t ebp = p->quadro->ebp, base = p->pilha_kernel, esp = p->quadro->esp_kernel + 20;   /* como excecoes.c */
            int k = 1;
            /* ceder() no arma marco: lo primero de la pila es la vuelta a quien la llamó. */
            if (!(p->quadro->cs & 3) && base && esp >= base && esp + 4 <= base + PILHA_KERNEL) v[k++] = *(const uint32_t *)esp;
            for (; k < 4 && !(p->quadro->cs & 3) && base && ebp >= base && ebp + 8 <= base + PILHA_KERNEL; k++) {
                v[k] = ((const uint32_t *)ebp)[1];
                uint32_t prox = ((const uint32_t *)ebp)[0];
                if (prox <= ebp) break;
                ebp = prox;
            }
        }
        esc("[D614]  %d %s %s %p %d %p %u%s; %x %x %x %x%s\n", p->pid, p->nome, estado_trava_txt(p->estado), p->espera,
            p->acordar_em ? (int)(p->acordar_em - agora) : 0, p->trava_esperada, p->cpu, p->na_cpu ? "*" : "",
            v[0], v[1], v[2], v[3], p->quadro && !(p->quadro->cs & 3) ? " (kernel)" : "");
    }
    /* Los cerrojos que alguien espera (sin repetir). */
    for (int i = 0; i < MAX_PROCESSOS; i++) {
        processo_t *p = processo_indice(i);
        const trava_t *t = p->trava_esperada;
        if (p->estado == P_LIVRE || !t) continue;
        bool visto = false;
        for (int k = 0; k < i && !visto; k++) visto = processo_indice(k)->trava_esperada == t;
        if (visto) continue;
        esc("[D614]  cerrojo %p: dueno pid %d (%p), profundidad %d, esperan %u, reservado %s, espera pid %d desde hace %u s\n",
            t, t->pid_dono, t->dono, t->profundidade, t->esperando, t->vez_espera ? "si" : "no", p->pid,
            (agora - p->trava_desde) / TIQUES_POR_SEGUNDO);
    }
    if (tela) {
        kprintf("[D614] Haz una foto de esta pantalla (las direcciones salen con nm/addr2line del kernel.elf).\n");
        console_cor(COR_BRANCO, COR_PRETO);
    }
}

void trava_vigiar(uint32_t agora)
{
    static uint32_t proximo, veces;
    if ((int32_t)(agora - proximo) < 0 || veces >= VIGIA_VECES) return;
    proximo = agora + TIQUES_POR_SEGUNDO;
    const char *motivo = NULL;
    for (int i = 0; i < MAX_PROCESSOS && !motivo; i++) {
        processo_t *p = processo_indice(i);
        if (p->estado == P_LIVRE || p->estado == P_ZUMBI) continue;
        if (p->trava_esperada && agora - p->trava_desde > VIGIA_ESPERA_S * TIQUES_POR_SEGUNDO)
            motivo = "un proceso lleva mas de 30 s esperando un cerrojo";
        else if (p->estado == P_BLOQUEADO && p->acordar_em &&
                 (int32_t)(agora - p->acordar_em) > (int32_t)(VIGIA_DORMIDO_S * TIQUES_POR_SEGUNDO))
            motivo = "un proceso sigue dormido 5 s despues de su plazo";
    }
    if (!motivo) return;
    veces++;
    proximo = agora + 60 * TIQUES_POR_SEGUNDO;
    volcar(false, motivo, agora);
    rastro_guardar_log();   /* D493: también en la RAM que sobrevive a un reinicio en caliente */
    if (cabecalho_boot[CAB_USU_OPC] & CAB_USU_DEPURACAO) volcar(true, motivo, agora);
}
