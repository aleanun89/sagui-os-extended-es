// SPDX-License-Identifier: GPL-3.0-only
/* iommu.h - IOMMU de Intel (VT-d, tabla DMAR) y de AMD (AMD-Vi, tabla IVRS) (D632).
 *
 * Fase 1 (siempre): encontrar las unidades en las tablas ACPI y decir en el registro qué hay ([IOMMU]):
 * versión, capacidades, qué dispositivos cubre cada una, zonas reservadas (RMRR / IVMD) y si el firmware
 * ya la dejó encendida. Solo lee: no escribe nada en las unidades.
 *
 * Fase 2 (modo «vigilar», apagado de serie): enciende la traducción del DMA con un mapa identidad de la
 * memoria que puede ser destino legítimo (todas las zonas del E820, las RMRR/IVMD y el primer MB), en
 * bloques de 2 MB. Los dispositivos siguen viendo las mismas direcciones, pero un DMA fuera de esas zonas
 * (un driver que programa mal una dirección) se para y queda anotado: una tarea lee los registros de
 * fallos cada segundo y los escribe en el registro con el dispositivo (bus:disp.fun), la dirección y si
 * era lectura o escritura. Las interrupciones (MSI, IOAPIC) no se tocan: ni remapeo de interrupciones
 * ni dominios por dispositivo (fase 3, con la v10).
 *
 * Se elige en /sistema/conf/iommu.conf («clave valor», # comentarios), leído al montar la raíz:
 *   modo       no | informar | vigilar     (informar)
 *   graficos   si | no                     (no: en Intel no se toca la unidad que solo cubre la gráfica
 *                                           integrada, como intel_iommu=igfx_off de Linux)
 *   prueba     si | no                     (si: con el dispositivo «edu» de QEMU, autoprueba de un DMA
 *                                           bueno y otro fuera del mapa)
 * El modo rescate no lo enciende nunca. Ver docs/decisoes.md, D632, y docs/iommu.md. */
#ifndef SAGUI_IOMMU_H
#define SAGUI_IOMMU_H
#include "tipos.h"

/* Antes de la paginación (con toda la memoria a la vista, como ioapic_capturar): copia las tablas DMAR e
 * IVRS del ACPI. */
void iommu_capturar(void);

/* Con la raíz montada (lee iommu.conf), los procesos y la paginación: informa y, en modo vigilar, enciende. */
void iommu_iniciar(void);

/* Para el informe (infopc, pruebas). */
#define IOMMU_NENHUM 0
#define IOMMU_INTEL  1
#define IOMMU_AMD    2
int      iommu_tipo(void);          /* IOMMU_* de la primera unidad encontrada */
int      iommu_unidades(void);
bool     iommu_vigilando(void);     /* la traducción está encendida por SaguiOS */
uint32_t iommu_fallos(void);        /* fallos de DMA anotados desde el arranque */

#endif
