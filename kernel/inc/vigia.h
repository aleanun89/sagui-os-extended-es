// SPDX-License-Identifier: GPL-3.0-only
/* vigia.h - vigía de la pila de un driver con los registros de depuración (D493; Amilo, 2026-11-26).
 *
 * En el Amilo (X1400), `es20demo --informe` dio una pantalla roja con EIP=0x20 al volver de r5v4_recurso: el hueco
 * de la dirección de vuelta y los registros guardados de su marco tenían lo que había 8 bytes más arriba. La tabla
 * de funciones estaba bien; quién escribió ahí no se sabe. Esta vigía lo dice la próxima vez:
 *
 *  - al entrar en la función vigilada se copian las palabras de alrededor de su marco (registros guardados, EBP
 *    guardado, dirección de vuelta, argumento) y se arman DR0/DR1 de esta CPU para avisar de cualquier escritura en
 *    el EBP guardado y en la dirección de vuelta;
 *  - si escribe la CPU (el propio driver, una interrupción, otro proceso en esta CPU), salta la excepción 1 justo
 *    después de la instrucción que escribió: la pantalla roja dice «vigía», qué función y el EIP del culpable;
 *  - si al salir esas palabras cambiaron SIN aviso, escribió otra CPU o la GPU (DMA): se apunta en el registro con el
 *    antes y el después, se devuelven las palabras a su sitio (la función vuelve bien) y la capa apaga el 3D
 *    (vigia_pisada()): el sistema sigue y el `dmesg` se puede guardar.
 *
 * Coste: cuatro escrituras en registros de depuración por llamada (unos cientos de ciclos). Las funciones vigiladas
 * se marcan con VIGIA_MARCO() en la primera línea. Los registros de depuración no se guardan al cambiar de proceso:
 * si el proceso vuelve en otra CPU, la primera se queda armada y su aviso, que ya no es de nadie, se ignora (y se
 * desarma). */
#ifndef SAGUI_VIGIA_H
#define SAGUI_VIGIA_H
#include "tipos.h"
#include "cpu.h"

#define VIGIA_ABAIXO 3   /* palabras bajo el EBP guardado que se copian (registros guardados por la función) */
#define VIGIA_ACIMA  5   /* desde el EBP guardado hacia arriba: EBP, vuelta, argumentos */
#define VIGIA_PAL    (VIGIA_ABAIXO + VIGIA_ACIMA)

typedef struct {
    uint32_t   *fp;                 /* el EBP de la función: fp[0] EBP guardado, fp[1] dirección de vuelta */
    uint32_t    copia[VIGIA_PAL];   /* fp[-VIGIA_ABAIXO .. VIGIA_ACIMA - 1] al entrar */
    const char *quem;
    uint32_t    cpu;
    bool        armada;             /* esta llamada armó los registros de depuración de su CPU */
} vigia_t;

void vigia_iniciar(void);                       /* el manejador de la excepción 1 (la autoprueba, al pedirla) */
/* D493: la vigía solo trabaja en modo depuración (gpu3d depurar si, /sistema/conf/gpu3d.conf): apagada, VIGIA_MARCO
 * no hace nada más que mirar esto. La primera vez que se enciende hace sus autopruebas. */
void vigia_pedir(bool sim);
extern volatile bool vigia_pedida;
void vigia_entrar(vigia_t *v, void *fp, const char *quem);
void vigia_sair(vigia_t *v);                    /* se llama sola al salir (cleanup) */
bool vigia_pisada(void);                        /* una pila pisada sin aviso desde la última vez (y lo olvida) */
void vigia_explicar(const quadro_t *q);         /* pantalla roja de la excepción 1: qué vigía saltó */
bool vigia_ativa(void);                         /* false: la CPU no avisa (la autoprueba falló o no corrió) */
void vigia_relatar(void);                       /* D678: los avisos que apuntó la excepción 1, al registro (desde un proceso) */

#define VIGIA_MARCO()                                                                    \
    vigia_t _vigia __attribute__((cleanup(vigia_sair)));                                  \
    vigia_entrar(&_vigia, __builtin_frame_address(0), __func__)

#endif
