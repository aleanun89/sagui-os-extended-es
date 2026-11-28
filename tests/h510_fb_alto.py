#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H510 (D510) - el framebuffer del GOP y las BAR por encima de 4 GB, mapeados con PAE.

En un portátil con la apertura de la GPU arriba (Tiger Lake, i5-1135G7: 0x4000000000) el cargador UEFI
avisaba y el kernel arrancaba sin vídeo. QEMU no tiene ninguna tarjeta con el framebuffer en una BAR de
64 bits, así que se usa el ramfb (-device ramfb, el GOP de OVMF), cuyo framebuffer es RAM que el invitado
elige: con --fb-alto-prueba el cargador lo pasa a páginas reservadas por encima de 4 GB.

Criterio:
  - con OVMF x64, ramfb y --fb-alto-prueba, el cargador mueve la pantalla por encima de 4 GB y lo pasa al
    kernel (vesa_fb_pag_alta); el kernel la mapea con PAE, sale el escritorio con sus colores en la captura
    (que QEMU lee de esa RAM alta) y el 2D lo hace la CPU («la pantalla esta por encima de 4 GB»);
  - la misma imagen con --sem-pae arranca sin vídeo (no pinta en la dirección truncada) y dice por qué;
  - SIS_MAPEAR_BAR (amd --bar) mapea la BAR2 de 64 bits de un ivshmem que OVMF deja por encima de 4 GB
    y se leen los bytes que el anfitrión escribió en la memoria compartida.
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, cor_do_pixel, achar_ovmf, imagem_de_teste, BUILD, SAIDA  # noqa: E402
from h270_uefi_gpt import esperar_escritorio, esperar_prompt  # noqa: E402
from h134_amd_b2 import fam_qual_pci  # noqa: E402

UEFI = os.path.join(BUILD, "boot", "uefi")
RAMFB = ["-vga", "none", "-device", "ramfb"]


def escritorio_alto():
    img = imagem_de_teste("", ["--vesa", "--uefi", UEFI, "--fb-alto-prueba"])
    with Maquina("h510-ramfb", "ide", imagem=img, memoria="5G", firmware="x64", extras=RAMFB) as m:
        esperar_escritorio(m, "ramfb alto")
        m.esperar_serial("[GUI] relogio:", 60)
        s = m.serial()
        a = re.search(r"prueba fb alto: el ramfb muestra 0x([0-9A-F]+)", s)
        verificar(a is not None and int(a.group(1), 16) >= 1 << 32,
                  f"el cargador pasa la pantalla del ramfb por encima de 4 GB ({a.group(0) if a else 'no'})")
        verificar("framebuffer por encima de 4 GB (" in s and "el kernel lo mapea con PAE" in s,
                  "el cargador lo dice y sigue con vídeo (ya no «Desactiva Above 4G Decoding»)")
        k = re.search(r"\[VIDEO\] framebuffer por encima de 4 GB \(([0-9a-f]+):([0-9a-f]{8})\): se mapea con PAE", s)
        verificar(k is not None and (int(k.group(1), 16) << 32 | int(k.group(2), 16)) == int(a.group(1), 16),
                  f"el kernel recibe la dirección de 64 bits entera y la mapea con PAE ({k.group(0) if k else 'no'})")
        verificar("paginacao: modo PAE" in s, "la paginación es PAE")
        verificar("[ACEL2D] CPU: la pantalla esta por encima de 4 GB" in s, "el 2D lo hace la CPU (ningún driver de 32 bits)")
        png = m.captura("H510-fb-alto", guardar=False)
        topo, meio, base = cor_do_pixel(png, 1000, 40), cor_do_pixel(png, 1000, 384), cor_do_pixel(png, 1000, 760)
        verificar(topo[1] > topo[0] and topo[1] > topo[2] and meio[0] > 180 and meio[2] < 90 and base[2] > base[0],
                  f"el escritorio sale en la pantalla alta con sus colores (verde {topo}, amarillo {meio}, azul {base})")
        verificar(cor_do_pixel(png, 300, 2) == (0x18, 0x20, 0x2A), "barra superior en su sitio (pitch bien)")

    img = imagem_de_teste("", ["--vesa", "--uefi", UEFI, "--fb-alto-prueba", "--sem-pae", "--console"])
    with Maquina("h510-sinpae", "ide", imagem=img, memoria="5G", firmware="x64", extras=RAMFB) as m:
        verificar(m.esperar_serial("hace falta la paginacion PAE", 240),
                  "sin PAE el kernel no mapea la pantalla alta y dice por qué")
        verificar(m.esperar_serial("[SAGUI] boot ok", 240), "y arranca igual, sin vídeo")
        s = m.serial()
        verificar("[VIDEO] framebuffer por encima de 4 GB" in s and "se mapea con PAE" not in s,
                  "sin PAE no hay mapa de la pantalla alta")


def bar_alta():
    dados = os.path.join(SAIDA, "h510-ivshmem.bin")
    padrao = bytes(range(0x10, 0x50)) + b"\0" * (1024 * 1024 - 64)
    with open(dados, "wb") as f:
        f.write(padrao)
    extras = ["-object", f"memory-backend-file,id=h510m,size=1M,share=on,mem-path={dados}",
              "-device", "ivshmem-plain,memdev=h510m"]
    img = imagem_de_teste("", ["--vesa", "--console", "--uefi", UEFI])
    with Maquina("h510-bar", "ide", imagem=img, memoria="2G", firmware="x64", extras=extras) as m:
        esperar_prompt(m, "BAR alta")
        info = m.monitor("info pci")
        print("  (info pci:", " | ".join(l.strip() for l in info.splitlines() if "1af4" in l or "BAR" in l), ")")
        b2 = re.search(r"1af4:1110.*?BAR2: 64 bit prefetchable memory at 0x([0-9a-f]+)", info, re.S)
        verificar(b2 is not None and int(b2.group(1), 16) >= 1 << 32,
                  f"OVMF deja la BAR2 de 64 bits del ivshmem por encima de 4 GB ({hex(int(b2.group(1), 16)) if b2 else '?'})")
        pci = m.comando("infopc -t pci", 60)
        onde = fam_qual_pci(pci, "1af4:1110")
        verificar(onde is not None, "el kernel ve el ivshmem en el PCI")
        out = m.comando("amd --bar %d %d %d 2 0 16" % onde, 60)
        print("  (bar:", out.strip().replace("\n", " | "), ")")
        verificar("mapeado en" in out and "mapa deshecho" in out, "SIS_MAPEAR_BAR mapea la BAR alta con PAE (y la deshace)")
        verificar("+0000: 13121110" in out and "+0012: 1f1e1d1c" in out,
                  "se leen por el mapa los bytes que el anfitrión escribió en la memoria compartida")


def main():
    if not achar_ovmf("x64"):
        print("AVISO: sin OVMF x64: se salta (bash tools/entorno-local.sh)")
        return 0
    escritorio_alto()
    bar_alta()
    return 0


if __name__ == "__main__":
    sys.exit(main())
