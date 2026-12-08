#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H511 (D511) - driver experimental de las Atheros AR5008/AR9002 PCIe (AR9285 del HP dv7).

QEMU no emula ninguna Atheros: el arranque sin tarjeta ya lo cubren h280 y h410. Aquí:
  1. (anfitrión) compila tests/recursos/ar5008_anfitriao.c con el MISMO kernel/rede/ar5008_logica.h (ASan/UBSan):
     ROM 4K sintética, ob/db, PDADC, potencias, espurias y Viterbi, IQ, descriptores y tablas del AR9285;
     el script rehace por su cuenta la palabra de espuria y la MAC.
  2. (fuentes) seguridad del driver (SREV antes de escribir, bus maestro después, esperas acotadas), wifi.c
     despacha a los dos drivers PCIe, el AR9485 intacto, ISC/SPDX de los ficheros de OpenBSD y la documentación.
Uso: h511_wifi_ar5008.py [anfitriao] [fuentes]
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import RAIZ, SAIDA, verificar  # noqa: E402


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8", errors="replace") as f:
        return f.read()


def parte_anfitriao():
    os.makedirs(SAIDA, exist_ok=True)
    exe = os.path.join(SAIDA, "ar5008_anfitriao")
    subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", "-o", exe, os.path.join(RAIZ, "tests", "recursos", "ar5008_anfitriao.c")],
                   check=True)
    r = subprocess.run([exe], capture_output=True, text=True)
    linhas = r.stdout.splitlines()
    for l in linhas:
        if l.startswith("FALHA"):
            print("  " + l)
    verificar(r.returncode == 0 and "TUDO OK" in linhas,
              f"lógica del AR5008 en el anfitrión ({sum(l.startswith('ok') for l in linhas)} comprobaciones, ASan/UBSan)")
    verificar("VAL rom4k_mac 00242b112233" in linhas, "MAC de la ROM 4K sintética")
    sp = [l for l in linhas if l.startswith("VAL spur")]
    verificar(len(sp) == 1, "línea de la espuria")
    _, _, spur, t11 = sp[0].split()
    spur = int(spur)
    esperado = 0x40000000 | ((spur * 2048 // 44) & 0x3ff) << 20 | ((spur * 524288 // 10) & 0xfffff)
    verificar(int(t11, 16) == esperado, f"AR_PHY_TIMING11 de la espuria igual que en Python ({esperado:08x})")
    pd = [l for l in linhas if l.startswith("VAL pdadc ")]
    verificar(pd and len(pd[0].split()) == 2 + 128, "tabla PDADC de 128 valores")


def parte_fuentes():
    c = ler("kernel/rede/ar5008.c")
    verificar(c.startswith("// SPDX-License-Identifier: GPL-2.0-or-later"), "ar5008.c lleva su SPDX")
    ini = c[c.index("int ar5008_iniciar("):]
    verificar(ini.index("AR_SREV_VERSION_9285") < ini.index("pci_ligar_dma()") < ini.index("reset_power_on()"),
              "el SREV se comprueba antes del bus maestro y de la primera escritura")
    verificar("id_suportado" in ini.split("pci_mapear")[0], "las Atheros sin driver se rechazan sin mapear la tarjeta")
    verificar(not re.search(r"while\s*\(\s*1\s*\)|for\s*\(\s*;\s*;\s*\)", c), "ningún bucle sin fin en ar5008.c")
    verificar("EXPERIMENTAL" in c and "[AR5008]" in c, "marcado experimental y con diagnóstico [AR5008]")
    w = ler("kernel/rede/wifi.c")
    verificar("#define PCI(f) (W->pci_5008 ? ar5008_##f : ar9485_##f)" in w and "ar5008_procurar()" in w, "wifi.c despacha a los dos drivers PCIe")
    verificar("ar9485_iniciar(&motivo)" in w, "el AR9485 sigue arrancando igual")
    for f in ("ar5008reg.h", "ar9280reg.h", "ar9285reg.h"):
        t = ler("kernel/terceros/bsd/athn/" + f)
        verificar(t.startswith("/* SPDX-License-Identifier: ISC */") and "Permission to use, copy, modify" in t, f"{f}: ISC con su aviso")
    verificar("ar5008reg.h" in ler("docs/terceros.md") and "D511" in ler("docs/terceros.md"), "docs/terceros.md: fila de D511")
    verificar("## D511." in ler("docs/decisoes.md"), "docs/decisoes.md: D511")
    doc = ler("docs/wifi-pcie.md")
    verificar("D511" in doc and "dv7" in doc and "dmesg" in doc, "docs/wifi-pcie.md: plan del dv7 con D511")
    verificar("D511" in ler("docs/ROADMAP.md"), "docs/ROADMAP.md: D511")


if __name__ == "__main__":
    partes = sys.argv[1:] or ["anfitriao", "fuentes"]
    if "anfitriao" in partes:
        parte_anfitriao()
    if "fuentes" in partes:
        parte_fuentes()
    print("H511 OK")
