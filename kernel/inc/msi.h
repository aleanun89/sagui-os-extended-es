// SPDX-License-Identifier: GPL-2.0-or-later
/* msi.h - interrupciones por mensaje (MSI y MSI-X) de los dispositivos PCI (D519).
 *
 * Un dispositivo con MSI no usa una línea INTx: escribe un mensaje (dirección y dato) que el
 * chipset entrega al APIC local de una CPU como un vector. No necesita el IOAPIC ni que el
 * firmware haya asignado una línea (los UEFI modernos dejan la 0 o la 255 en el registro 0x3C,
 * como el xHCI del Fujitsu U7411, y entonces todo iba por sondeo).
 *
 * Aquí está la parte común, para cualquier driver (xHCI, HDA; lista para NVMe, red y GPU):
 *   - buscar la capacidad (05h MSI, 11h MSI-X; se prefiere MSI-X);
 *   - un vector propio de la IDT (MSI_VETOR_BASE..+MSI_MAX-1), con un manipulador por vector;
 *   - el mensaje: 0xFEE00000 | (APIC de la CPU 0 << 12), modo fijo, flanco. Las IRQ se atienden
 *     en la CPU 0 (modelo maestro/esclavo, D164), así que todas van allí;
 *   - la tabla de MSI-X se mapea sin caché (con PAE si la BAR está por encima de 4 GB, D510);
 *   - enmascarar y desenmascarar (bit de la tabla en MSI-X; bits de máscara o el bit de
 *     encendido en MSI), y un vigilante de tormentas como el de las líneas (D244);
 *   - la autoprueba (como la D211): el driver provoca una interrupción con su sonda y, si no
 *     llega en 50 ms (dos intentos), el MSI se apaga y el driver vuelve a INTx o al sondeo, con
 *     el motivo en el registro ([MSI] ...).
 * Se apaga entero con «kconfig msi=no» o mkimagem.py --sin-msi; el modo rescate tampoco lo usa.
 * Sin APIC local utilizable (CPUID, IA32_APIC_BASE apagado o en modo x2APIC) no se usa. */
#ifndef SAGUI_MSI_H
#define SAGUI_MSI_H
#include "tipos.h"
#include "pci.h"
#include "irq_rotas.h"

#define MSI_VETOR_BASE 0x40u    /* 0x40-0x4F: libres (IRQ 0x20-0x2F, sistema 0x80-0x84, espurio 0xFF) */
#define MSI_MAX        16u

/* Tipo de lo que se encendió (msi_tipo). */
#define MSI_NENHUM 0
#define MSI_MSI    1
#define MSI_MSIX   2

/* Opciones de msi_ligar. */
#define MSI_SO_MSI  1u          /* no probar MSI-X (solo MSI) */
#define MSI_SO_MSIX 2u          /* no probar MSI (solo MSI-X) */

/* Una vez, en el arranque, en la CPU 0 y con la paginación (el APIC local mapeado): mira si el MSI
 * se puede usar y por qué no. */
void msi_iniciar(void);

/* ¿Se puede usar el MSI en este arranque? Si no, "motivo" (si no es NULL) dice por qué. */
bool msi_disponivel(const char **motivo);

/* Enciende el MSI-X (o el MSI) de la función "d" con un vector propio. "atender" se llama en la
 * interrupción (con el cerrojo general, en la CPU 0) y devuelve true si era del dispositivo;
 * despierta a quien espera, como los atendedores de las líneas (irq_compartilhar). El INTx de la
 * función queda apagado (bit 10 del comando PCI) mientras el MSI esté encendido. Devuelve el
 * descriptor (>= 0) o -1, con el motivo en el registro; si falla, el dispositivo queda como estaba
 * (MSI y MSI-X apagados). Desde la CPU 0. */
int  msi_ligar(const pci_disp_t *d, const char *nome, bool (*atender)(void *ctx), void *ctx, uint32_t opcoes);

/* Apaga el MSI/MSI-X, suelta el vector y vuelve a dejar el INTx como estaba antes de msi_ligar. */
void msi_desligar(int h);

/* La autoprueba: provoca con la sonda del driver (provocar/contador/terminar, como irq_sonda_t; el
 * campo irq no se usa) y espera la interrupción 50 ms, dos intentos. Si no llega, apaga el MSI
 * (msi_desligar) y devuelve false. Necesita las interrupciones encendidas, en la CPU 0. */
bool msi_provar(int h, const irq_sonda_t *s);

void     msi_mascarar(int h, bool mascarada);
uint8_t  msi_vetor(int h);
uint8_t  msi_tipo(int h);              /* MSI_MSI o MSI_MSIX (MSI_NENHUM si h no vale) */
uint32_t msi_contagem(int h);          /* interrupciones atendidas */
uint32_t msi_por_segundo(int h);
const char *msi_nome_tipo(int h);      /* "MSI", "MSI-X" o "" */
const char *msi_nome(int h);           /* el nombre que dio el driver ("xHCI", "HDA") */
uint8_t  msi_apic(void);               /* el APIC al que van los mensajes (el de la CPU 0) */

/* El vector de un dispositivo PCI que tiene el MSI encendido (0 = ninguno): para el informe de
 * infopc (INFO_IRQ_VIAS). */
int  msi_da_funcao(uint8_t bus, uint8_t disp, uint8_t fun);

/* Desde el despachador (idt.c), con el cerrojo general: el vector v es de MSI. Devuelve true si
 * algún driver la reconoció. El EOI del APIC local lo pone quien llama. */
bool msi_atender_vetor(uint8_t v);
static inline bool msi_e_vetor(uint32_t v) { return v >= MSI_VETOR_BASE && v < MSI_VETOR_BASE + MSI_MAX; }

/* Desde el despachador en cada IRQ de línea: vuelve a abrir los vectores enmascarados por una
 * tormenta cuando cumplen su plazo. */
void msi_vigiar(void);

/* Apaga el MSI de todo (al apagar o reiniciar, D450: que nada escriba mensajes después). */
void msi_desligar_todos(void);

#endif
