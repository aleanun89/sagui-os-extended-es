#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H612 - el Wi-Fi reintenta cargar el firmware cuando se monta la raíz real (nota en D409).

QEMU no sabe falsear un pincho USB Wi-Fi, así que:
  1. fuentes: wifi.c anota la generación de montajes al quedarse en SEM_FIRMWARE y
     la tarea reintenta arrancar el chip cuando cambia (USB, iwlwifi y compilación
     sin firmware excluida);
  2. QEMU sin pincho: arranca igual y no sale ningún [WIFI] (el reintento no
     dispara sin dispositivo).
Uso: h612_wifi_fw_raiz.py [fuentes] [sin]
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import RAIZ, Maquina, FalhaTeste, imagem_console, verificar  # noqa: E402


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8", errors="replace") as f:
        return f.read()


def parte_fuentes():
    w = ler("kernel/rede/wifi.c")
    verificar('#include "montagem.h"' in w, "wifi.c incluye montagem.h")
    verificar("fw_faltou" in w and "fw_geracao" in w and "montagem_da_raiz()" in w, "se anota la generación de montajes")
    # Vale con variables sueltas (main) y con la estructura por adaptador «W->» (D604).
    verificar(len(re.findall(r"arrancar_chip_com_reintento\((?:W)?\)", w)) >= 2, "la tarea usa el arranque con reintento")
    m = re.search(r"if \((?:W->)?chip\.presente && (?:W->)?fw_faltou && (?:W->)?estado == WIFI_SEM_FIRMWARE && geracao_montagens\(\) != (?:W->)?fw_geracao\)(.*?)\n        }\n", w, re.S)
    verificar(m and re.search(r"arrancar_chip_com_reintento\((?:W)?\)", m.group(1)), "al cambiar los montajes se reintenta el arranque")
    i_re = re.search(r"fw_faltou && (?:W->)?estado", w)
    i_es = re.search(r"(?:W->)?estado == WIFI_FALHOU \|\| (?:W->)?estado == WIFI_SEM_FIRMWARE \|\| (?:W->)?estado == WIFI_SEM_PINCHO", w)
    verificar(i_re and i_es and i_re.start() < i_es.start(), "el reintento va antes de la espera por SEM_FIRMWARE")
    verificar("D409" in ler("docs/decisoes.md") and "h612" in ler("docs/decisoes.md"), "nota en decisoes.md")


def parte_sin():
    with Maquina("h612-sin", "ide", imagem=imagem_console()) as m:
        m.esperar_serial("sagui:/$", 150)
        verificar("no hay ningún adaptador" in m.comando("wifi"), "sin pincho: wifi dice que no hay adaptador")
        verificar("[WIFI]" not in m.serial(), "sin pincho: ningún mensaje [WIFI]")


def main():
    partes = sys.argv[1:] or ["fuentes", "sin"]
    if "fuentes" in partes:
        parte_fuentes()
    if "sin" in partes:
        parte_sin()
    print("H612 ok")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
