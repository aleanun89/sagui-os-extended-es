#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H513 (D513) - HDA de Intel con DSP (cAVS, Skylake a Raptor Lake) en modo HDA clásico.

anfitrion  kernel/dispositivos/hda_cavs.c compilado con gcc (ASan/UBSan): la tabla de cAVS
           (8086:a0c8 del Tiger Lake del Fujitsu U7411), qué dispositivos prueba el driver HDA
           (04:03 todos; 04:01 solo los cAVS: el AC'97 8086:2415 no), la frecuencia del enlace
           elegida a partir de LCAP y el recorrido de la lista de capacidades del MMIO contra un
           MMIO simulado (PP y ML encontrados; lista vacía, en bucle, fuera del MMIO o con unos).
fuentes    hda.c busca también la clase 04:01 con hda_aceitar() y mapea la BAR de 64 bits.
qemu       QEMU intel-hda + hda-duplex (8086:2668, clase 04:03, no es cAVS): el driver sigue
           arrancando igual, sin líneas «cAVS» y con la BAR en el registro nuevo.

QEMU no emula ningún cAVS: el Tiger Lake real se prueba en el portátil (D513).

Uso: h513_hda_cavs.py [anfitrion] [fuentes] [qemu]
"""
import os
import re
import subprocess
import sys
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_console, RAIZ, SAIDA  # noqa: E402

HARNESS = r"""
#include "hda_cavs.h"
int printf(const char *, ...);
static unsigned mmio[4096];
static unsigned ler(void *ctx, unsigned d) { (void)ctx; return mmio[d / 4]; }
static void cab(unsigned d, unsigned id, unsigned prox) { mmio[d / 4] = (id << 16) | prox; }
int main(void)
{
    const char *n = hda_cavs_nome(0x8086, 0xa0c8);
    printf("tgl=%s\n", n ? n : "-");
    printf("amd=%d skl=%d adl=%d\n", hda_cavs_nome(0x1022, 0xa0c8) != NULL, hda_cavs_nome(0x8086, 0xa170) != NULL,
           hda_cavs_nome(0x8086, 0x51c8) != NULL);
    printf("aceitar 0403=%d 0401tgl=%d 0401ac97=%d 0401amd=%d 0480tgl=%d 0300=%d\n",
           hda_aceitar(4, 3, 0x1af4, 0x1234), hda_aceitar(4, 1, 0x8086, 0xa0c8), hda_aceitar(4, 1, 0x8086, 0x2415),
           hda_aceitar(4, 1, 0x1022, 0x15e3), hda_aceitar(4, 0x80, 0x8086, 0xa0c8), hda_aceitar(3, 0, 0x8086, 0xa0c8));
    printf("scf %u %u %u %u %u\n", hda_cavs_scf(0x1c), hda_cavs_scf(0x0a), hda_cavs_scf(0x02), hda_cavs_scf(0x30),
           hda_cavs_scf(0));
    cab(0x800, 1, 0x500);   /* GTS */
    cab(0x500, 3, 0xc00);   /* PP */
    cab(0xc00, 2, 0);       /* ML */
    printf("lista pp=%x ml=%x drsm=%x\n", hda_cap_procurar(ler, 0, 0x800, 3, 16384),
           hda_cap_procurar(ler, 0, 0x800, 2, 16384), hda_cap_procurar(ler, 0, 0x800, 5, 16384));
    cab(0xc00, 2, 0x800);   /* bucle de tres */
    printf("bucle=%x vazia=%x fora=%x torto=%x\n", hda_cap_procurar(ler, 0, 0x800, 5, 16384),
           hda_cap_procurar(ler, 0, 0, 2, 16384), hda_cap_procurar(ler, 0, 0x5000, 2, 16384),
           hda_cap_procurar(ler, 0, 0x802, 2, 16384));
    mmio[0x900 / 4] = 0xffffffffu;
    printf("uns=%x\n", hda_cap_procurar(ler, 0, 0x900, 2, 16384));
    return 0;
}
"""

ESPERADO = [
    "tgl=Tiger Lake-LP",
    "amd=0 skl=1 adl=1",
    "aceitar 0403=1 0401tgl=1 0401ac97=0 0401amd=0 0480tgl=0 0300=0",
    "scf 2 3 1 4 0",
    "lista pp=500 ml=c00 drsm=0",
    "bucle=0 vazia=0 fora=0 torto=0",
    "uns=0",
]


def anfitriao():
    os.makedirs(SAIDA, exist_ok=True)
    d = tempfile.mkdtemp(dir=SAIDA, prefix="h513-")
    c, exe = os.path.join(d, "harness.c"), os.path.join(d, "harness")
    with open(c, "w") as f:
        f.write(HARNESS)
    r = subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                        "-fno-sanitize-recover=all", "-I", os.path.join(RAIZ, "kernel", "inc"), "-o", exe, c,
                        os.path.join(RAIZ, "kernel", "dispositivos", "hda_cavs.c")], capture_output=True, text=True)
    verificar(r.returncode == 0, f"hda_cavs.c compila en el anfitrión {r.stderr.strip()[:400]}")
    r = subprocess.run([exe], capture_output=True, text=True)
    linhas = r.stdout.strip().splitlines()
    faltan = [e for e in ESPERADO if e not in linhas]
    verificar(r.returncode == 0 and not faltan, f"tabla, clases, SCF y lista de capacidades {faltan} {r.stderr[:300]}")


def fuentes():
    s = open(os.path.join(RAIZ, "kernel", "dispositivos", "hda.c"), encoding="utf-8").read()
    verificar("pci_procurar_classe(0x04, 0x01" in s and "hda_aceitar(" in s, "hda.c busca también la clase 04:01 (cAVS)")
    verificar("BAR acima de 4 GB" not in s and "janela_mapear_tipo(base" in s, "hda.c mapea la BAR de 64 bits (D510)")
    verificar("HDA_CGCTL_MISCBDCGE" in s and "HDA_PPCTL_GPROCEN" in s, "reinicio con la puerta del reloj y GPROCEN apagado")


def qemu():
    with Maquina("h513-hda", "ide", imagem=imagem_console(), som="hda") as m:
        m.esperar_serial("sagui:/$", 120)
        s = m.serial()
        verificar(re.search(r"\[HDA\] 00:[0-9a-f]{2}\.\d \(8086:2668\) em 0:[0-9a-f]{8}, irq", s) is not None,
                  "el HDA de QEMU arranca (BAR de 64 bits en el registro)")
        verificar("cAVS" not in s, "sin líneas cAVS para un HDA que no lo es")
        out = m.comando("sonido")
        verificar("Codec HDA" in out, "«sonido» ve el códec")


def main():
    quais = sys.argv[1:] or ["anfitrion", "fuentes", "qemu"]
    if "anfitrion" in quais:
        anfitriao()
    if "fuentes" in quais:
        fuentes()
    if "qemu" in quais:
        qemu()
    return 0


if __name__ == "__main__":
    sys.exit(main())
