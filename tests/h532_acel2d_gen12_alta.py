#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H532 (D531; renumerada: h531 ya era la de la URL de Cipó) - 2D de Intel Gen12 con la pantalla y las BAR por encima de 4 GB (Iris Xe del U7411).

QEMU no emula ninguna GPU de Intel: el blitter de Gen12 solo se prueba en el portátil. Aquí, las fuentes:
  - acel_intel_exec.c lee las BAR de 64 bits (intel_bar64), usa la pantalla de fb_fis64, comprueba el límite de
    PAE/MAXPHYADDR antes de mapear y ya no se rinde con «BAR por encima de 4 GB» si se pueden mapear;
  - el puntero del CSB de Gen11+ se elige con la función común (intel_csb_escrita) en el 2D y en el 3D, y el 2D
    pone la palabra 0x2F de la página de estado a tam - 1 al reiniciar;
  - solo los drivers con tela_alta (acel_intel_exec) se eligen con la pantalla alta; la zona de prueba se mapea
    con fb_fis64; el motivo de la CPU sigue empezando por «la pantalla esta por encima de 4 GB» (h510);
  - Gen3-8 (acel_intel.c) dice «2D por GPU sin hacer» en vez de «BAR por encima de 4 GB» a secas;
  - docs: D531 y la fila de docs/gpus.md.
La lógica pura (intel_csb_escrita, intel_bar64) se prueba en el anfitrión en h434.
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import RAIZ, FalhaTeste, verificar  # noqa: E402


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8") as f:
        return f.read()


def sem_comentarios(s):
    return re.sub(r"/\*.*?\*/", "", s, flags=re.S)


def main():
    d = sem_comentarios(ler("kernel/dispositivos/acel_intel_exec.c"))
    verificar("intel_bar64(b0, pci_le32(d, 0x14))" in d and "intel_bar64(b2, pci_le32(d, 0x1C))" in d,
              "el 2D de execlists lee GTTMMADR y GMADR de 64 bits")
    verificar("t->fb_fis64" in d and "paginacao_limite_endereco()" in d, "usa fb_fis64 y el límite de PAE/MAXPHYADDR")
    i_lim = d.index("paginacao_limite_endereco()")
    i_map = d.index("janela_mapear_tipo(bar0")
    verificar(i_lim < i_map, "comprueba el límite antes de mapear el MMIO")
    verificar("static uint64_t mmio_fis" in d and "static uint64_t area_fis" in d and "static uint64_t gtt_fis" in d,
              "MMIO, GGTT y zona con direcciones físicas de 64 bits")
    verificar("intel_csb_escrita(reg, hws()[INTEL_HWS_CSB_ESCRITA]" in d, "el 2D elige el puntero del CSB con la función común")
    verificar("hws()[INTEL_HWS_CSB_ESCRITA] = intel_csb_tam(gen) - 1u" in d, "el 2D pone la palabra 0x2F a tam - 1 al reiniciar")
    verificar(re.search(r"acel_intel_exec = \{.*?\btrue,\s*\};", d, re.S) is not None, "acel_intel_exec declara tela_alta")
    verificar("(gen == 9 || gen == 12) && intel_rps_ligar" in d, "RP0 también en Gen12 (como el 3D de D500)")

    g = sem_comentarios(ler("kernel/dispositivos/gpu3d_intel9.c"))
    verificar("intel_csb_escrita(reg, hws()[CSB_ESCRITA_DWORD]" in g, "el 3D usa la misma función del CSB (sin duplicar)")

    lg = ler("kernel/dispositivos/acel_intel_logica.h")
    verificar("#define INTEL_HWS_CSB_ESCRITA 0x2Fu" in lg and "static inline uint32_t intel_csb_escrita(" in lg and
              "static inline uint64_t intel_bar64(" in lg, "acel_intel_logica.h tiene intel_csb_escrita e intel_bar64")

    h = ler("kernel/inc/acel2d.h")
    verificar(re.search(r"bool tela_alta;\s*\} acel_driver_t;", h) is not None, "acel_driver_t tiene el campo tela_alta")

    c = sem_comentarios(ler("kernel/gui/acel2d.c"))
    verificar("alta_placa->drv->tela_alta" in c and "tela_alta_usavel(pedido" in c,
              "con la pantalla alta solo se elige un driver con tela_alta")
    verificar('"la pantalla esta por encima de 4 GB (D510): %s: copia la CPU"' in c,
              "el motivo de la CPU sigue empezando por «la pantalla esta por encima de 4 GB» (h510)")
    verificar("janela_mapear_tipo(tela.fb_fis64 + tela.pitch" in c, "la zona de prueba se mapea con fb_fis64")
    verificar("2D por GPU sin hacer con la pantalla alta" in c, "Gen3-8 con la pantalla alta: «2D por GPU sin hacer»")

    a = sem_comentarios(ler("kernel/dispositivos/acel_intel.c"))
    verificar('"BAR por encima de 4 GB (MMIO' not in a and "2D por GPU sin hacer con BAR por encima de 4 GB" in a,
              "acel_intel.c ya no dice solo «BAR por encima de 4 GB»")

    dec = ler("docs/decisoes.md")
    verificar("## D531." in dec, "docs/decisoes.md tiene la D531")
    verificar(re.search(r"Gen9-Gen12.*D531", ler("docs/gpus.md"), re.S) is not None, "docs/gpus.md cita la D531")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except FalhaTeste as e:
        print("FALHOU:", e)
        sys.exit(1)
