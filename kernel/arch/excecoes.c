// SPDX-License-Identifier: GPL-3.0-only
/* excecoes.c - la pantalla de error de SaguiOS.
 *
 * Cuando el kernel comete un error que la CPU detecta (dividir por cero, acceder
 * a memoria que no existe...), no hay forma de seguir con seguridad. La pantalla
 * muestra el nombre de la excepción en portugués y el estado de los registros, que es lo
 * que permite encontrar la causa a partir de una foto. */
#include "rastro.h"
#include "cpu.h"
#include "cpu_dados.h"
#include "console.h"
#include "processo.h"
#include "abi.h"
#include "vigia.h"
#include "portas.h"
#include "relogio.h"
#include "info_hardware.h"

static const char *const nomes[32] = {
    "División por cero", "Depuración", "Interrupción no enmascarable", "Punto de interrupción",
    "Desbordamiento (INTO)", "Índice fuera de límites (BOUND)", "Instrucción no válida", "Coprocesador no disponible",
    "Doble fallo", "Segmento del coprocesador", "TSS no válida", "Segmento ausente",
    "Fallo de pila", "Protección general", "Fallo de página", "Reservada (15)",
    "Error de coma flotante (x87)", "Comprobación de alineación", "Comprobación de máquina", "Error de coma flotante (SIMD)",
    "Virtualización", "Protección de control", "Reservada (22)", "Reservada (23)",
    "Reservada (24)", "Reservada (25)", "Reservada (26)", "Reservada (27)",
    "Inyección del hipervisor", "Comunicación VMM", "Seguridad", "Reservada (31)",
};

const char *nome_excecao(uint32_t vetor)
{
    return vetor < 32 ? nomes[vetor] : "Interrupción desconocida";
}

SEM_RETORNO void parar_maquina(void)
{
    for (;;)
        __asm__ volatile("cli; hlt");
}

static inline uint64_t tsc_ler(void) { uint32_t lo, hi; __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi)); return ((uint64_t)hi << 32) | lo; }

/* D493: tras la pantalla roja, R (teclado PS/2, juego 1: 0x13) o 2 minutos (si auto_r) y un reinicio en caliente,
 * que conserva la RAM (y con ella el registro del rastro): el 8042 (0xFE) y, si no, un triple fallo. Nunca el
 * 0xCF9 (reinicio completo: la RAM puede perderse). Sin TSC medido, solo con la tecla. */
static SEM_RETORNO void esperar_r_e_reiniciar(bool auto_r)
{
    uint64_t khz = hw_tsc_khz(), fim = tsc_ler() + khz * 120000u;
    for (;;) {
        if ((porta_le8(0x64) & 0x21) == 0x01 && porta_le8(0x60) == 0x13) break;
        if (auto_r && khz && tsc_ler() > fim) break;
        __asm__ volatile("pause");
    }
    for (int i = 0; i < 10; i++) {
        for (int k = 0; k < 100000 && (porta_le8(0x64) & 2); k++) __asm__ volatile("pause");
        porta_escreve8(0x64, 0xFE);
    }
    uint64_t t = tsc_ler() + (khz ? khz * 500u : 1000000000u);
    while (tsc_ler() < t) __asm__ volatile("pause");
    struct __attribute__((packed)) { uint16_t limite; uint32_t base; } vazia = { 0, 0 };
    __asm__ volatile("lidt %0; int3" : : "m"(vazia));
    parar_maquina();
}

SEM_RETORNO void excecao_fatal(quadro_t *q)
{
    int_desliga();
    uint32_t cr2 = le_cr2();
    rastro_excecao(q->vetor, q->erro, q->eip);   /* depuración: sobrevive a un reinicio en caliente (rastro.h) */
    /* Primero el log (D164): si la pantalla se queda a medias (otra CPU
     * dibujando), la línea del puerto serie ya ha salido. */
    klog("\n[SAGUI] EXCECAO %u (%s) erro=%x eip=%x cr2=%x cpu=%u\n", q->vetor, nome_excecao(q->vetor),
         q->erro, q->eip, cr2, cpu_atual());
    console_esconder(false);   /* la pantalla de error aparece incluso con el escritorio activo */

    console_cor(COR_BRANCO, COR_VERMELHO);
    console_limpar();
    kprintf("\n  SaguiOS ha encontrado un error y ha tenido que detenerse.\n\n");
    console_cor(COR_AMARELO, COR_VERMELHO);
    kprintf("  Excepción %u: %s\n", q->vetor, nome_excecao(q->vetor));
    console_cor(COR_BRANCO, COR_VERMELHO);
    kprintf("  Código de error: 0x%08x\n\n", q->erro);
    kprintf("  EIP=%08x  CS=%04x  EFLAGS=%08x\n", q->eip, q->cs, q->eflags);
    kprintf("  EAX=%08x  EBX=%08x  ECX=%08x  EDX=%08x\n", q->eax, q->ebx, q->ecx, q->edx);
    kprintf("  ESI=%08x  EDI=%08x  EBP=%08x  ESP=%08x\n", q->esi, q->edi, q->ebp, q->esp_kernel + 20);
    kprintf("  DS=%04x  ES=%04x  FS=%04x  GS=%04x\n", q->ds, q->es, q->fs, q->gs);
    kprintf("  CR0=%08x  CR2=%08x  CR3=%08x\n", le_cr0(), cr2, le_cr3());
    /* D493: la CPU, el proceso y la cima de la pila del kernel (solo si cae en su pila: leer otra cosa podría fallar otra vez) */
    {
        processo_t *pa = processo_atual();
        uint32_t esp = q->esp_kernel + 20, base = pa ? pa->pilha_kernel : 0;
        kprintf("  CPU %u, proceso %d (%s)\n", cpu_atual(), pa ? pa->pid : -1, pa ? pa->nome : "-");
        if (base && esp >= base + 16 && esp + 48 <= base + PILHA_KERNEL) {
            const uint32_t *w = (const uint32_t *)(esp - 16);
            for (int l = 0; l < 2; l++) {
                kprintf("  pila %08x:", esp - 16 + l * 32);
                for (int i = l * 8; i < l * 8 + 8; i++) kprintf("%s%08x", i == 4 ? " |" : " ", w[i]);
                kprintf("\n");
            }
        }
    }
    if (q->vetor == 1) vigia_explicar(q);
    if (q->vetor == 14) {
        /* Bits del código de error del fallo de página (manual de Intel):
         * 0 = página presente (violación de protección) o ausente,
         * 1 = escritura o lectura, 2 = en modo usuario o kernel. */
        kprintf("\n  Fallo de página: %s en la dirección 0x%08x,\n",
                (q->erro & 0x10) ? "ejecución (NX)" : q->erro & 2 ? "escritura" : "lectura", cr2);
        kprintf("  %s, en modo %s.\n", q->erro & 1 ? "página protegida" : "página no asignada",
                q->erro & 4 ? "usuario" : "kernel");
    }
    kprintf("\n  Haz una foto de esta pantalla para ayudar a encontrar el problema.\n");
    rastro_guardar_log();   /* D493: el fin del registro, en la RAM que sobrevive a un reinicio en caliente */
    bool auto_r = relogio_tiques() > 60u * TIQUES_POR_SEGUNDO;   /* un fallo al arrancar no reinicia en bucle */
    kprintf("  El registro queda en la RAM: pulsa R para reiniciar en caliente y verlo con «dmesg | grep RASTRO»%s.\n",
            auto_r ? " (sin tecla, se reinicia solo en 2 minutos)" : "");
    esperar_r_e_reiniciar(auto_r);
}

/* Error de un programa en el anillo 3: solo ese proceso termina. Es la protección
 * en acción: el kernel y los demás programas siguen normalmente. */
quadro_t *excecao_usuario(quadro_t *q)
{
    char motivo[96];
    snformatar(motivo, sizeof motivo, "%s en EIP=0x%08x", nome_excecao(q->vetor), q->eip);
    if (q->vetor == 14 && (q->erro & 0x11) == 0x11) {
        /* D349: bit 4 (I/D) = al buscar una instrucción, y la página estaba
         * presente: es NX (pila, montón o datos que no son código). */
        snformatar(motivo, sizeof motivo, "%s: ejecutar memoria no ejecutable (NX) en 0x%08x", nome_excecao(14), le_cr2());
        klog("[SAGUI] NX: proceso %d (%s) intento ejecutar 0x%08x (pila o datos)\n", processo_recursos()->pid,
             processo_atual()->nome, le_cr2());
    } else if (q->vetor == 14)
        snformatar(motivo, sizeof motivo, "%s: %s 0x%08x", nome_excecao(14),
                   q->erro & 2 ? "escritura" : "lectura", le_cr2());
    /* D401: el fallo pasa a ser una señal síncrona del hilo que falló. Sin tratador (o bloqueada,
     * o ignorada), el proceso termina como siempre, con este mismo mensaje. */
    int sinal = SINAL_SEGV, codigo = SINAL_SI_KERNEL;
    uint32_t endereco = q->eip;
    switch (q->vetor) {
    case 0:  sinal = SINAL_FPE; codigo = SINAL_FPE_INTDIV; break;
    case 16: case 19: sinal = SINAL_FPE; codigo = SINAL_FPE_FLTINV; break;
    case 6:  sinal = SINAL_ILL; codigo = SINAL_ILL_ILLOPC; break;
    case 1:  case 3: sinal = SINAL_TRAP; codigo = SINAL_TRAP_BRKPT; break;
    case 17: sinal = SINAL_BUS; codigo = SINAL_BUS_ADRALN; break;
    case 14: codigo = (q->erro & 1) ? SINAL_SEGV_ACCERR : SINAL_SEGV_MAPERR; endereco = le_cr2(); break;
    case 13: endereco = 0; break;
    }
    return sinais_excecao(q, sinal, codigo, endereco, motivo);
}
