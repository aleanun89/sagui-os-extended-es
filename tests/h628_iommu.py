#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H628 - IOMMU de Intel (VT-d) y de AMD (AMD-Vi): informe y modo vigilar (D632).

Criterio:
  1. intel: q35 con -device intel-iommu, sin iommu.conf (modo informar): el registro dice la tabla
     DMAR, la unidad VT-d con su versión y que no se enciende nada; el sistema llega a la shell;
  2. vigilar-intel: igual con «modo vigilar» y el dispositivo edu: la traducción se enciende con el
     mapa identidad, la autoprueba (el edu con su propio dominio de dos páginas) hace un DMA bueno (los
     bytes van y vuelven) y otro a una página de RAM fuera de su mapa, que no cambia y queda anotado
     como «[IOMMU] FALLO de DMA»; la red e1000 sigue funcionando (su DMA
     pasa por el IOMMU);
  3. vigilar-amd: q35 con -device amd-iommu y «modo vigilar»: la tabla IVRS, la unidad AMD-Vi, la
     traducción encendida y la misma autoprueba (QEMU para el DMA malo pero no lo anota);
  4. sin: i440fx sin IOMMU: lo dice y no hace nada.

Uso: h628_iommu.py [intel] [vigilar-intel] [vigilar-amd] [sin]   (sin argumentos, todo)
"""
import os
import shutil
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste  # noqa: E402

DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "testes", "h628")


def imagem(conf_texto=None):
    if conf_texto is None:
        return imagem_de_teste("", [])
    conf = os.path.join(DIR, "conf-extra")
    shutil.rmtree(conf, ignore_errors=True)
    os.makedirs(conf, exist_ok=True)
    with open(os.path.join(conf, "iommu.conf"), "w") as f:
        f.write("# prueba h628\n" + conf_texto)
    return imagem_de_teste("", ["--conf-extra", conf])


def comum(m, rot):
    s = m.serial().replace("\r", "")
    verificar("EXCECAO" not in s and "PANICO" not in s, f"[{rot}] arranque sin excepciones")
    out = m.comando("echo vivo ok", 30)
    verificar("vivo ok" in out, f"[{rot}] la shell responde")
    return s


def rede(m, rot):
    out = m.comando("ping -c 2 10.0.2.2", 40)
    verificar("2 recibidos" in out, f"[{rot}] la red e1000 funciona\n" + out)


def autoprueba(s, rot, anota=True):
    verificar("DMA dentro del mapa BIEN" in s, f"[{rot}] autoprueba: el DMA bueno pasa\n" + linhas(s))
    verificar("fuera del mapa" in s and ": PARADO" in s, f"[{rot}] autoprueba: el DMA fuera del mapa se para\n" + linhas(s))
    if anota:   # el AMD-Vi de QEMU no escribe evento para una entrada vacía (el hardware real sí)
        verificar("PARADO y anotado (BIEN)" in s and "[IOMMU] FALLO de DMA" in s, f"[{rot}] el fallo sale en el registro")


def linhas(s):
    return "\n".join(l for l in s.splitlines() if "[IOMMU]" in l)


def intel():
    with Maquina("h628-intel", "ide", imagem=imagem(), memoria="192M",
                 extras=["-machine", "q35,kernel-irqchip=split", "-device", "intel-iommu,intremap=off"]) as m:
        m.esperar_serial("sagui:/$", 180)
        s = comum(m, "intel")
        verificar("[IOMMU] tabla DMAR" in s, "[intel] encuentra la tabla DMAR\n" + linhas(s))
        verificar("[IOMMU] VT-d 1.0" in s or "[IOMMU] VT-d " in s, "[intel] informa de la unidad VT-d")
        verificar("modo informar: no se enciende nada" in s, "[intel] modo informar: no enciende nada")


def vigilar_intel():
    with Maquina("h628-vi", "ide", imagem=imagem("modo vigilar\n"), memoria="192M",
                 extras=["-machine", "q35,kernel-irqchip=split", "-device", "intel-iommu,intremap=off",
                         "-device", "edu", "-nic", "user,model=e1000"]) as m:
        m.esperar_serial("sagui:/$", 180)
        m.esperar_serial("fuera del mapa (", 30)
        s = comum(m, "vigilar-intel")
        verificar("[IOMMU] mapa identidad:" in s, "[vigilar-intel] construye el mapa identidad\n" + linhas(s))
        verificar("[IOMMU] modo vigilar: 1 unidad" in s, "[vigilar-intel] una unidad traduciendo\n" + linhas(s))
        autoprueba(s, "vigilar-intel")
        rede(m, "vigilar-intel")


def vigilar_amd():
    with Maquina("h628-va", "ide", imagem=imagem("modo vigilar\n"), memoria="192M",
                 extras=["-machine", "q35", "-device", "amd-iommu", "-device", "edu", "-nic", "user,model=e1000"]) as m:
        m.esperar_serial("sagui:/$", 180)
        m.esperar_serial("fuera del mapa (", 30)
        s = comum(m, "vigilar-amd")
        verificar("[IOMMU] tabla IVRS" in s, "[vigilar-amd] encuentra la tabla IVRS\n" + linhas(s))
        verificar("[IOMMU] AMD-Vi en " in s, "[vigilar-amd] informa de la unidad AMD-Vi")
        verificar("[IOMMU] modo vigilar: 1 unidad" in s, "[vigilar-amd] una unidad traduciendo\n" + linhas(s))
        autoprueba(s, "vigilar-amd", anota=False)
        rede(m, "vigilar-amd")


def sin():
    with Maquina("h628-sin", "ide", imagem=imagem(), memoria="192M") as m:
        m.esperar_serial("sagui:/$", 180)
        s = comum(m, "sin")
        verificar("[IOMMU] ni DMAR ni IVRS" in s, "[sin] sin IOMMU: lo dice")


def main():
    partes = sys.argv[1:] or ["intel", "vigilar-intel", "vigilar-amd", "sin"]
    if "intel" in partes:
        intel()
    if "vigilar-intel" in partes:
        vigilar_intel()
    if "vigilar-amd" in partes:
        vigilar_amd()
    if "sin" in partes:
        sin()
    print("H628 OK")


if __name__ == "__main__":
    main()
