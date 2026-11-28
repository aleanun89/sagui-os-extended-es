// SPDX-License-Identifier: GPL-2.0-or-later
/* hda_cavs.h - controladores HDA de Intel con DSP (cAVS, Skylake a Raptor Lake) en modo HDA clásico (D513).
 *
 * Solo lógica pura, sin hardware: compila igual en el kernel y en el anfitrión
 * (la prueba h513 la ejecuta). El acceso a los registros lo hace hda.c. */
#ifndef SAGUI_HDA_CAVS_H
#define SAGUI_HDA_CAVS_H
#include "tipos.h"

/* Espacio de configuración PCI de los cAVS */
#define HDA_PCI_TCSEL      0x44        /* bits 2:0: clase de tráfico (TC0) */
#define HDA_PCI_CGCTL      0x48        /* control de la puerta del reloj */
#define HDA_CGCTL_MISCBDCGE (1u << 6)  /* puerta del reloj del «backbone»: apagada durante el reinicio */
#define HDA_PCI_DEVC       0x78        /* bit 11: sin snoop */

/* Lista de capacidades ampliadas en el MMIO (LLCH, 0x14) */
#define HDA_LLCH           0x14
#define HDA_CAP_ML         0x2         /* multienlace: reloj y energía del enlace */
#define HDA_CAP_PP         0x3         /* «processing pipe»: el DSP */
#define HDA_ML_LCAP0       0x40        /* enlace 0, relativo a la capacidad ML */
#define HDA_ML_LCTL0       0x44
#define HDA_LCTL_SCF       0xFu        /* frecuencia del reloj del enlace */
#define HDA_LCTL_SPA       (1u << 16)  /* pedir encendido */
#define HDA_LCTL_CPA       (1u << 23)  /* encendido de verdad */
#define HDA_PP_PPCTL       0x04        /* relativo a la capacidad PP */
#define HDA_PPCTL_GPROCEN  (1u << 30)  /* el DMA pasa por el DSP (modo SOF/SST); 0 = HDA clásico */

/* Nombre de la plataforma si (fab, mod) es un HDA de Intel con DSP (cAVS); NULL si no.
 * Estos aparecen con clase 04:01 cuando el DSP está activado en la BIOS, y 04:03 si no. */
const char *hda_cavs_nome(uint16_t fab, uint16_t mod);

/* ¿Debe hda.c probar este dispositivo? Clase 04:03 siempre; 04:01 solo si es un cAVS conocido
 * (04:01 también es el AC'97, que tiene otro driver). */
bool hda_aceitar(uint8_t classe, uint8_t subclasse, uint16_t fab, uint16_t mod);

/* SCF que hay que programar a partir de LCAP del enlace (bits = frecuencias que admite):
 * el orden de preferencia es el de Linux (bits 2, 3, 1, 4, 5: 24 MHz primero); 0 si no admite ninguna. */
uint32_t hda_cavs_scf(uint32_t lcap);

/* Recorre la lista de capacidades ampliadas desde LLCH. ler32(ctx, desloc) lee un registro de 32 bits;
 * limite = tamaño del MMIO. Cada cabecera: bits 27:16 el identificador, 15:0 el siguiente. Devuelve el
 * desplazamiento de la capacidad `id` o 0 (sin lista, lista rota o en bucle: como mucho 16 saltos). */
uint32_t hda_cap_procurar(uint32_t (*ler32)(void *ctx, uint32_t desloc), void *ctx, uint32_t llch, uint32_t id,
                          uint32_t limite);

#endif
