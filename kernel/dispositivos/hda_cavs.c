// SPDX-License-Identifier: GPL-2.0-or-later
/* hda_cavs.c - HDA de Intel con DSP (cAVS) en modo HDA clásico: tabla y cálculos (D513).
 *
 * Desde Skylake el HDA del PCH lleva un DSP (cAVS). Con el DSP activado en la
 * BIOS la función PCI se presenta como «controlador de audio» (clase 04:01) y no
 * como HDA (04:03), aunque los registros HDA siguen ahí: Linux lo maneja con
 * snd_hda_intel sin firmware (dsp_driver=1). Aquí solo la lógica pura (sin
 * hardware: la prueba h513 la compila en el anfitrión); los registros, en hda.c.
 * Los identificadores PCI y el orden de preferencia de las frecuencias son datos
 * (los mismos que usa Linux); el código es propio. */
#include "hda_cavs.h"

typedef struct { uint16_t mod; const char *nome; } cavs_t;

static const cavs_t cavs[] = {
    { 0xa170, "Skylake (Sunrise Point)" },
    { 0x9d70, "Skylake-LP (Sunrise Point-LP)" },
    { 0xa171, "Kaby Lake (Union Point)" },
    { 0x9d71, "Kaby Lake-LP" },
    { 0xa2f0, "Kaby Lake-H" },
    { 0x5a98, "Apollo Lake" },
    { 0x1a98, "Broxton-T" },
    { 0x3198, "Gemini Lake" },
    { 0xa348, "Coffee Lake (Cannon Point-H)" },
    { 0x9dc8, "Cannon Lake-LP" },
    { 0x02c8, "Comet Lake-LP" },
    { 0x06c8, "Comet Lake-H" },
    { 0xf1c8, "Comet Lake-H" },
    { 0xa3f0, "Comet Lake-S" },
    { 0xf0c8, "Comet Lake-R" },
    { 0x34c8, "Ice Lake-LP" },
    { 0x38c8, "Ice Lake-N" },
    { 0x4dc8, "Jasper Lake" },
    { 0x4b55, "Elkhart Lake" },
    { 0x4b58, "Elkhart Lake" },
    { 0xa0c8, "Tiger Lake-LP" },
    { 0x43c8, "Tiger Lake-H" },
    { 0x7ad0, "Alder Lake-S" },
    { 0x51c8, "Alder Lake-P" },
    { 0x51c9, "Alder Lake-PS" },
    { 0x51cd, "Alder Lake-PX" },
    { 0x51cc, "Alder Lake-M" },
    { 0x54c8, "Alder Lake-N" },
    { 0x7a50, "Raptor Lake-S" },
    { 0x51ca, "Raptor Lake-P" },
    { 0x51cb, "Raptor Lake-P" },
    { 0x51ce, "Raptor Lake-M" },
    { 0x51cf, "Raptor Lake-PX" },
    { 0, 0 }
};

const char *hda_cavs_nome(uint16_t fab, uint16_t mod)
{
    if (fab != 0x8086) return NULL;
    for (int i = 0; cavs[i].mod; i++)
        if (cavs[i].mod == mod) return cavs[i].nome;
    return NULL;
}

bool hda_aceitar(uint8_t classe, uint8_t subclasse, uint16_t fab, uint16_t mod)
{
    if (classe != 0x04) return false;
    if (subclasse == 0x03) return true;
    return subclasse == 0x01 && hda_cavs_nome(fab, mod) != NULL;
}

uint32_t hda_cavs_scf(uint32_t lcap)
{
    static const uint8_t preferencia[] = { 2, 3, 1, 4, 5 };
    for (uint32_t i = 0; i < sizeof preferencia; i++)
        if (lcap & (1u << preferencia[i])) return preferencia[i];
    return 0;
}

uint32_t hda_cap_procurar(uint32_t (*ler32)(void *ctx, uint32_t desloc), void *ctx, uint32_t llch, uint32_t id,
                          uint32_t limite)
{
    uint32_t d = llch & 0xFFFF;
    for (int saltos = 0; saltos < 16 && d; saltos++) {
        if ((d & 3) || d < 0x20 || d + 4 > limite) return 0;   /* puntero fuera del MMIO o sin alinear */
        uint32_t cab = ler32(ctx, d);
        if (cab == 0xFFFFFFFFu) return 0;                      /* dispositivo dormido o ausente */
        if (((cab >> 16) & 0xFFF) == id) return d;
        uint32_t prox = cab & 0xFFFF;
        if (prox == d) return 0;
        d = prox;
    }
    return 0;
}
