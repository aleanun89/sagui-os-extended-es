// SPDX-License-Identifier: GPL-3.0-only
/* vigia.c - vigía de la pila de un driver con DR0/DR1 (D493; ver vigia.h). */
#include "vigia.h"
#include "cpu.h"
#include "cpu_dados.h"
#include "console.h"
#include "processo.h"
#include "texto.h"

/* DR7: L0 y L1, LE (bit 8), y los dos de escritura (RW 01) de 4 bytes (LEN 11) */
#define DR7_VIGIA 0x00DD0105u

static inline void dr_por(int n, uint32_t v)
{
    switch (n) {
    case 0: __asm__ volatile("mov %0, %%dr0" :: "r"(v)); break;
    case 1: __asm__ volatile("mov %0, %%dr1" :: "r"(v)); break;
    case 6: __asm__ volatile("mov %0, %%dr6" :: "r"(v)); break;
    case 7: __asm__ volatile("mov %0, %%dr7" :: "r"(v)); break;
    }
}
static inline uint32_t dr6_ler(void) { uint32_t v; __asm__ volatile("mov %%dr6, %0" : "=r"(v)); return v; }

/* la vigía armada en cada CPU (NULL: ninguna o ya no es de nadie) */
static vigia_t *volatile por_cpu[CPU_MAX];
/* D678: el hilo que la armó (su pid) y su nombre, fuera de su pila: si el hilo muere dentro de la función vigilada
 * (kill mientras cede la CPU en una espera de la GPU), su vigía no sale nunca, la pila se libera y otro la reutiliza;
 * el aviso de esa escritura NO es una pila pisada. Antes daba la pantalla roja (y el Amilo colgado). */
static volatile int dono_cpu[CPU_MAX];
static const char *volatile quem_cpu[CPU_MAX];
static uint32_t n_alheios;
/* D678 (segunda prueba en el Amilo): el manejador de la excepción 1 NO escribe en el registro: la escritura que salta puede
 * ser del propio klog (o de quien tenga otro cerrojo) sobre la pila reutilizada, con el cerrojo de la consola tomado en esta
 * CPU y las interrupciones cerradas: klog ahí giraba para siempre (el Amilo, colgado sin pantalla roja tras matar es20demo).
 * Se apunta aquí y lo escribe vigia_relatar(), desde un proceso, la próxima vez que se entra en una función vigilada. */
/* revisión: dos CPU pueden saltar a la vez: cada una reserva su hueco (n_reservados, atómico) y lo publica con «pronto» */
typedef struct { const char *quem; uint32_t cpu, dr6, eip; int dono, escritor; bool vivo; char nome[16]; volatile bool pronto; } vigia_aviso_t;
static vigia_aviso_t avisos[4];
static volatile uint32_t n_reservados;
static volatile uint32_t n_avisos, n_relatados, n_velhos, velho_eip, velho_cpu;
static uint32_t n_velhos_relatados, n_alheios_relatados;
static volatile bool pisada;
static bool ligada;                 /* la autoprueba vio el aviso de la CPU */
static volatile uint32_t prova_alvo, prova_avisos;
static volatile bool em_prova;
/* lo que dice la pantalla roja de la excepción 1 */
static const vigia_t *ultima;
static uint32_t ultimo_dr6;

static uint32_t cpu_segura(void) { uint32_t c = cpu_atual(); return c < CPU_MAX ? c : 0; }

/* D678: ¿sigue vivo el hilo «pid»? (un zombi ya no vuelve a su función: su pila no es de nadie) */
static bool dono_vivo(int pid)
{
    if (pid < 0) return false;
    processo_t *p = processo_por_pid(pid);
    return p && p->estado != P_ZUMBI && p->estado != P_LIVRE;
}
volatile bool vigia_pedida;

/* D678: lo que apuntó el manejador de la excepción 1, al registro (desde un proceso, con las interrupciones como estén) */
void vigia_relatar(void)
{
    while (n_relatados < n_avisos && n_relatados < sizeof avisos / sizeof avisos[0] &&
           __atomic_load_n(&avisos[n_relatados].pronto, __ATOMIC_ACQUIRE)) {
        const vigia_aviso_t *a = &avisos[n_relatados++];
        klog("[VIGIA] %s: la CPU %u escribio en %s del marco del hilo %d (%s) desde el hilo %d (%s), EIP=%x: %s\n",
             a->quem ? a->quem : "?", a->cpu, (a->dr6 & 1u) ? "el EBP guardado" : "la vuelta", a->dono, a->vivo ? "vivo" : "ya terminado",
             a->escritor, a->nome, a->eip,
             a->vivo ? "ESCRITURA AJENA EN UNA PILA EN USO (se sigue; el 3D se apaga)" : "su pila ya es de otro (murio dentro); desarmada");
    }
    if (n_alheios != n_alheios_relatados && n_relatados == n_avisos) {
        if (n_alheios > n_avisos) klog("[VIGIA] %u avisos de pilas ajenas en total (solo se detallan los %u primeros)\n", n_alheios, n_avisos);
        n_alheios_relatados = n_alheios;
    }
    if (n_velhos != n_velhos_relatados) {
        klog("[VIGIA] %u avisos viejos (vigia que salio en otra CPU), el ultimo en la CPU %u, EIP=%x: desarmada\n",
             n_velhos - n_velhos_relatados, velho_cpu, velho_eip);
        n_velhos_relatados = n_velhos;
    }
}

void vigia_entrar(vigia_t *v, void *fp, const char *quem)
{
    v->armada = false;
    if (n_relatados != n_avisos || n_velhos != n_velhos_relatados || n_alheios != n_alheios_relatados) vigia_relatar();
    if (!vigia_pedida && !em_prova) { v->fp = NULL; return; }
    v->fp = (uint32_t *)fp; v->quem = quem;
    for (int i = 0; i < VIGIA_PAL; i++) v->copia[i] = v->fp[i - VIGIA_ABAIXO];
    if (!ligada) return;
    bool ints = int_salva_desliga();
    v->cpu = cpu_segura();
    /* D678: la de un hilo que ya no existe no cuenta (murió dentro de la función vigilada) */
    if (por_cpu[v->cpu] && !dono_vivo(dono_cpu[v->cpu])) por_cpu[v->cpu] = NULL;
    if (!por_cpu[v->cpu]) {     /* una sola por CPU: una anidada solo compara al salir */
        por_cpu[v->cpu] = v;
        processo_t *eu = processo_atual();
        dono_cpu[v->cpu] = eu ? eu->pid : -1;
        quem_cpu[v->cpu] = quem;
        dr_por(0, (uint32_t)&v->fp[0]);
        dr_por(1, (uint32_t)&v->fp[1]);
        dr_por(6, 0);
        dr_por(7, DR7_VIGIA);
        v->armada = true;
    }
    int_restaura(ints);
}

void vigia_sair(vigia_t *v)
{
    if (!v->fp) return;
    bool ints = int_salva_desliga();
    if (v->armada) {
        /* puede haber vuelto en otra CPU: aquella se queda armada y su aviso se ignora (por_cpu ya no la tiene) */
        if (por_cpu[v->cpu] == v) por_cpu[v->cpu] = NULL;
        if (cpu_segura() == v->cpu) dr_por(7, 0);
        else klog("[VIGIA] %s: salio en la CPU %u (entro en la %u)\n", v->quem, cpu_segura(), v->cpu);
    }
    int_restaura(ints);
    /* el EBP guardado y la vuelta, como al entrar: si no, escribió alguien que la CPU no vio (otra CPU o DMA) */
    if (v->fp[0] == v->copia[VIGIA_ABAIXO] && v->fp[1] == v->copia[VIGIA_ABAIXO + 1]) return;
    if (!em_prova) {
        klog("[VIGIA] %s: la pila del marco %x cambio SIN aviso de la CPU %u (otra CPU o la GPU por DMA); proceso %d\n",
             v->quem, (uint32_t)v->fp, cpu_segura(), processo_atual() ? processo_atual()->pid : -1);
        for (int i = 0; i < VIGIA_PAL; i++)
            klog("[VIGIA]   %x: antes %x ahora %x%s\n", (uint32_t)&v->fp[i - VIGIA_ABAIXO], v->copia[i], v->fp[i - VIGIA_ABAIXO],
                 i == VIGIA_ABAIXO ? " (EBP guardado)" : i == VIGIA_ABAIXO + 1 ? " (vuelta)" : "");
    }
    /* se devuelven los registros guardados, el EBP y la vuelta (los argumentos son de la función: no se tocan) */
    for (int i = 0; i < VIGIA_ABAIXO + 2; i++) v->fp[i - VIGIA_ABAIXO] = v->copia[i];
    pisada = true;
}

bool vigia_pisada(void)
{
    if (!pisada) return false;
    pisada = false;
    return true;
}

bool vigia_ativa(void) { return ligada; }

/* la excepción 1 */
static quadro_t *depuracao(quadro_t *q)
{
    if ((q->cs & 3) == 3) return excecao_usuario(q);
    uint32_t dr6 = dr6_ler();
    dr_por(6, 0);
    if (em_prova && (dr6 & 1u)) { prova_avisos++; return q; }
    uint32_t c = cpu_segura();
    vigia_t *v = por_cpu[c];
    processo_t *eu = processo_atual();
    if ((dr6 & 3u) && v && !(eu && eu->pid == dono_cpu[c])) {
        /* D678: escribe otro hilo, no el dueño de la vigía. Si el dueño ya no vive (lo mataron mientras cedía la CPU
         * dentro de la función vigilada), su pila se ha liberado y esto es su nuevo dueño: no es un fallo. Si vive, sí
         * es una escritura ajena en una pila en uso: se apunta con todo lo que se sabe y se sigue (al salir, la vigía
         * devuelve el EBP guardado y la vuelta a su sitio y la capa apaga el 3D); la pantalla roja dejaba el equipo
         * sin red ni registro. En los dos casos se desarma esta CPU (no se lee nada de la pila vieja). */
        int dono = dono_cpu[c];
        bool vivo = dono_vivo(dono);
        por_cpu[c] = NULL;
        dr_por(7, 0);
        if (vivo) pisada = true;
        __atomic_fetch_add(&n_alheios, 1u, __ATOMIC_RELAXED);
        uint32_t i = __atomic_fetch_add(&n_reservados, 1u, __ATOMIC_RELAXED);
        if (i < sizeof avisos / sizeof avisos[0]) {
            vigia_aviso_t *a = &avisos[i];
            a->quem = quem_cpu[c]; a->cpu = c; a->dr6 = dr6; a->eip = q->eip; a->dono = dono; a->vivo = vivo;
            a->escritor = eu ? eu->pid : -1;
            for (uint32_t k = 0; k < sizeof a->nome; k++) { a->nome[k] = eu ? eu->nome[k] : 0; if (!a->nome[k]) break; }
            a->nome[sizeof a->nome - 1] = 0;
            __atomic_store_n(&a->pronto, true, __ATOMIC_RELEASE);
            __atomic_fetch_add(&n_avisos, 1u, __ATOMIC_RELEASE);
        }
        return q;
    }
    if ((dr6 & 3u) && v) {
        ultima = v; ultimo_dr6 = dr6;
        klog("[VIGIA] %s: la CPU %u escribio en %s de su marco (%x): EIP=%x\n", v->quem, c, (dr6 & 1u) ? "el EBP guardado" : "la vuelta",
             (uint32_t)&v->fp[(dr6 & 1u) ? 0 : 1], q->eip);
        excecao_fatal(q);
    }
    if (dr6 & 3u) {
        /* el aviso de una vigía que salió en otra CPU: ya no vigila nada */
        dr_por(7, 0);
        __atomic_fetch_add(&n_velhos, 1u, __ATOMIC_RELAXED); velho_eip = q->eip; velho_cpu = c;   /* sin klog aquí (ver vigia_aviso_t) */
        return q;
    }
    excecao_fatal(q);   /* un paso a paso o un punto de ruptura del kernel que nadie puso */
}

void vigia_explicar(const quadro_t *q)
{
    (void)q;
    if (!ultima) { kprintf("  DR6=%08x (sin vigía armada)\n", dr6_ler()); return; }
    kprintf("  VIGIA (D493): una escritura en %s del marco de %s\n", (ultimo_dr6 & 1u) ? "el EBP guardado" : "la vuelta", ultima->quem);
    kprintf("  en %08x; el EIP de arriba es la instrucción que sigue a la que escribió.\n",
            (uint32_t)&ultima->fp[(ultimo_dr6 & 1u) ? 0 : 1]);
}

/* la autoprueba de la vuelta: la función se pisa su propia vuelta (con 0x20, como en el Amilo) sin los registros de
 * depuración armados; la vigía tiene que devolverla a su sitio antes del «ret» */
static int __attribute__((noinline)) prova_pisar(void)
{
    VIGIA_MARCO();
    volatile uint32_t *fp = (volatile uint32_t *)__builtin_frame_address(0);
    fp[0] = 0x24; fp[1] = 0x20;
    return 7;
}

static bool provada;
static void autoprovas(void);

void vigia_iniciar(void)
{
    idt_registrar(1, depuracao);
}

void vigia_pedir(bool sim)
{
    if (sim && !provada) { provada = true; autoprovas(); }
    vigia_pedida = sim;
}

static void autoprovas(void)
{
    em_prova = true;
    bool volta = prova_pisar() == 7 && vigia_pisada();
    em_prova = false;
    /* autoprueba: un aviso al escribir en una palabra vigilada (QEMU con TCG y con KVM los da; una CPU que no, sin vigía) */
    bool ints = int_salva_desliga();
    em_prova = true; prova_avisos = 0;
    dr_por(0, (uint32_t)&prova_alvo);
    dr_por(6, 0);
    dr_por(7, 0x000D0101u);   /* L0, LE, escritura de 4 bytes */
    prova_alvo = 0x5A6C;
    __asm__ volatile("" ::: "memory");
    dr_por(7, 0);
    em_prova = false;
    int_restaura(ints);
    ligada = prova_avisos == 1;
    klog("[VIGIA] autoprueba de los registros de depuracion: %s (%u avisos); una vuelta pisada %s\n",
         ligada ? "bien, la pila de los drivers v4 queda vigilada" : "MAL, sin vigia", prova_avisos, volta ? "se devuelve" : "NO se devuelve");
}
