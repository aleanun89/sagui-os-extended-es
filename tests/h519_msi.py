#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H519 - MSI y MSI-X de los dispositivos PCI hacia el APIC local de la CPU 0 (D519).

Criterios, en QEMU (qemu-xhci tiene MSI-X; intel-hda, MSI):
  xhci     pc: «[MSI] xHCI ...: MSI-X ... -> vector 40», la autoprueba (orden No-Op) pasa, el xHCI
           espera «por interrupcion (MSI-X, vector 40)»; el pendrive se monta y se lee; `usb` dice
           «durmiendo hasta la IRQ (MSI-X, vector ...)» con interrupciones contadas; `infopc -t pci`
           enseña la fila «MSI-X vector 0x40 -> APIC 0».
  hda      intel-hda: «[MSI] HDA ...: MSI ...», autoprueba ok, «[AUDIO] hda: ... com interrupcao (MSI)»;
           un WAV suena y `infopc -t sistema` cuenta las interrupciones del vector.
  muda     --irq-prueba msi-muda: la autoprueba no ve la interrupción (el vector se deja enmascarado),
           el MSI se apaga y el xHCI y el HDA vuelven a su línea INTx (la de la BIOS); el pendrive se lee.
  apagado  --sin-msi: «[MSI] no se usa: apagado ...», nadie enciende MSI y todo va por INTx.
  kconfig  lo mismo guardado con kconfig (hueco 20 = 0 en la zona de la cabecera, D353): MSI apagado;
           `kconfig` lista la opción «msi».
  q35smp   q35 con --smp --ioapic y dos CPU: el MSI-X del xHCI funciona con el IOAPIC activo.
Uso: h519_msi.py [xhci] [hda] [muda] [apagado] [kconfig] [q35smp]   (sin argumentos, todo)
"""
import os
import re
import shutil
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, criar_pendrive, SAIDA  # noqa: E402

XHCI = ["-device", "qemu-xhci,id=xhci", "-device", "usb-kbd,bus=xhci.0"]


def pendrive(nome):
    pen = criar_pendrive(f"h519-{nome}", rotulo="MSIPEN", arquivos={"msi.txt": "llega por mensaje\n"})
    return ["-drive", f"if=none,id=pen,format=raw,file={pen}", "-device", "usb-storage,bus=xhci.0,drive=pen"]


def imagem(*opcoes):
    return imagem_de_teste("", ["--vesa", "--console", *opcoes])


def ler_pendrive(m, etiqueta):
    m.comando("montar usb0", 60)
    out = m.comando("cat /usb/msi.txt", 30)
    verificar("llega por mensaje" in out, f"[{etiqueta}] el pendrive USB 3.0 se monta y se lee")


def interrupcoes_xhci(out):
    r = re.search(r"\((?:MSI-X|MSI|IRQ \d+)[^)]*?(\d+) interrupciones", out)
    return int(r.group(1)) if r else -1


def parte_xhci():
    with Maquina("h519-xhci", "ide", imagem=imagem(), extras=XHCI + pendrive("xhci")) as m:
        m.esperar_serial("sagui:/$", 300)
        s = m.serial()
        verificar(re.search(r"\[MSI\] disponible: mensajes al APIC \d+ \(CPU 0\)", s), "[xhci] el MSI se puede usar (APIC local encendido)")
        verificar(re.search(r"\[MSI\] xHCI 00:\w\w\.\w: MSI-X \(\d+ entradas en la tabla\) -> vector 4\w", s),
                  "[xhci] el xHCI enciende su MSI-X hacia un vector propio")
        verificar(re.search(r"\[MSI\] xHCI: autoprueba ok: el MSI-X llega al vector 4\w", s), "[xhci] la autoprueba del MSI-X (orden No-Op) pasa")
        verificar(re.search(r"\[XHCI\] 0: espera por interrupcion \(MSI-X, vector 4\w\)", s), "[xhci] el xHCI espera por interrupción (MSI-X)")
        verificar("INTx)" not in s, "[xhci] y no usa la línea INTx")
        ler_pendrive(m, "xhci")
        out = m.comando("usb", 30)
        verificar(re.search(r"durmiendo hasta la IRQ \(MSI-X, vector 4\w", out), "[xhci] `usb`: las transferencias duermen hasta el MSI-X")
        verificar(interrupcoes_xhci(out) > 10, f"[xhci] y las interrupciones llegan ({interrupcoes_xhci(out)})")
        verificar(re.search(r"anillo de eventos: 1024 TRB", out), "[xhci] el anillo de eventos tiene 1024 TRB")
        out = m.comando("infopc -t pci", 60)
        verificar(re.search(r"MSI-X\s+00:\w\w\.\w INT\w\s+xHCI\s+MSI-X vector 0x4\w -> APIC \d+\s+\d+ atendidas", out),
                  "[xhci] `infopc -t pci` enseña el xHCI por MSI-X con sus interrupciones")
        out = m.comando("echo vivo519", 20)
        verificar("vivo519" in out, "[xhci] el teclado USB (por el xHCI con MSI-X) escribe en el terminal")


def parte_hda():
    with Maquina("h519-hda", "ide", imagem=imagem(), som="hda") as m:
        m.esperar_serial("sagui:/$", 300)
        s = m.serial()
        verificar(re.search(r"\[MSI\] HDA 00:\w\w\.\w: MSI \(", s), "[hda] el HDA enciende su MSI")
        verificar(re.search(r"\[MSI\] HDA: autoprueba ok: el MSI llega al vector 4\w", s), "[hda] la autoprueba del MSI (un verbo del códec) pasa")
        verificar(re.search(r"\[AUDIO\] hda: .*com interrupcao \(MSI\)", s), "[hda] el sonido va con interrupción por MSI")
        antes = len(m.serial())
        m.comando("sonidos --tocar arranque --siempre --max 1500", 60)
        verificar("[AUDIO] tocando" in m.serial()[antes:] or "[AUDIO] tocando" in s, "[hda] el sonido de arranque se toca (el DMA del HDA arranca)")
        out = m.comando("infopc -t sistema", 60)
        r = re.search(r"por mensaje \(MSI\), vector 0x4\w \((\d+) atendidas\)", out)
        verificar(r is not None, "[hda] `infopc -t sistema`: interrupción por mensaje")
        verificar(r and int(r.group(1)) > 0, f"[hda] el HDA interrumpe por MSI ({r.group(1) if r else 0} atendidas)")


def parte_muda():
    with Maquina("h519-muda", "ide", imagem=imagem("--irq-prueba", "msi-muda"), extras=XHCI + pendrive("muda"), som="hda") as m:
        m.esperar_serial("sagui:/$", 300)
        s = m.serial()
        verificar(re.search(r"\[MSI\] xHCI: autoprueba: el MSI-X no llega al vector 4\w en 50 ms \(simulado, --irq-prueba msi-muda\): se apaga", s),
                  "[muda] la autoprueba del xHCI no ve el MSI-X y lo apaga")
        verificar(re.search(r"\[XHCI\] 0: espera por interrupcion \(IRQ \d+, INTx\)", s), "[muda] el xHCI vuelve a su línea INTx")
        verificar(re.search(r"\[MSI\] HDA: autoprueba: el MSI no llega", s), "[muda] el HDA tampoco ve su MSI y lo apaga")
        verificar(re.search(r"\[AUDIO\] hda: .*com interrupcao\r?$", s, re.M), "[muda] el HDA vuelve a su línea INTx")
        ler_pendrive(m, "muda")
        out = m.comando("usb", 30)
        verificar(re.search(r"durmiendo hasta la IRQ \(IRQ \d+, \d+ interrupciones", out), "[muda] `usb`: el xHCI duerme hasta su IRQ de línea")
        verificar(interrupcoes_xhci(out) > 0, "[muda] y la línea entrega")


def comprobar_apagado(m, etiqueta):
    m.esperar_serial("sagui:/$", 300)
    s = m.serial()
    verificar("[MSI] no se usa: apagado (kconfig msi=no o --sin-msi)" in s, f"[{etiqueta}] el MSI está apagado y se dice por qué")
    verificar("[MSI] xHCI" not in s and "autoprueba ok: el MSI" not in s, f"[{etiqueta}] ningún dispositivo lo enciende")
    verificar(re.search(r"\[XHCI\] 0: espera por interrupcion \(IRQ \d+, INTx\)", s), f"[{etiqueta}] el xHCI usa su línea INTx, como antes")
    ler_pendrive(m, etiqueta)


def parte_apagado():
    with Maquina("h519-apagado", "ide", imagem=imagem("--sin-msi"), extras=XHCI + pendrive("apagado")) as m:
        comprobar_apagado(m, "apagado")


def parte_kconfig():
    origem = imagem()
    img = os.path.join(SAIDA, "h519-kconfig-disco.img")
    shutil.copyfile(origem, img)
    with open(img, "r+b") as f:          # la zona de kconfig (D353): hueco 20 (msi) = 0 (no)
        f.seek(512)
        c = bytearray(f.read(512))
        zona, pres, vals, soma = 192, 196, 200, 248
        c[zona:256] = bytes(256 - zona)
        c[zona:zona + 4] = b"SGKC"
        struct.pack_into("<I", c, pres, 1 << 20)
        struct.pack_into("<H", c, vals + 2 * 20, 0)
        struct.pack_into("<I", c, soma, sum(c[zona:soma]))
        f.seek(512)
        f.write(bytes(c))
    with Maquina("h519-kconfig", "ide", imagem=img, extras=XHCI + pendrive("kconfig")) as m:
        comprobar_apagado(m, "kconfig")
        out = m.comando("kconfig", 30)
        verificar(re.search(r"msi\b.*\bno\b", out), "[kconfig] `kconfig` lista la opción msi y su valor guardado (no)")


def parte_q35smp():
    extras = ["-machine", "q35"] + XHCI + pendrive("q35")
    with Maquina("h519-q35", "ide", imagem=imagem("--smp", "--ioapic"), extras=extras, nucleos=2) as m:
        m.esperar_serial("sagui:/$", 300)
        s = m.serial()
        verificar(re.search(r"\[MSI\] xHCI: autoprueba ok: el MSI-X llega", s), "[q35smp] con el IOAPIC y dos CPU, el MSI-X del xHCI llega")
        ler_pendrive(m, "q35smp")
        out = m.comando("usb", 30)
        verificar(re.search(r"durmiendo hasta la IRQ \(MSI-X", out) and interrupcoes_xhci(out) > 10,
                  f"[q35smp] las transferencias duermen hasta el MSI-X ({interrupcoes_xhci(out)} interrupciones)")


def main():
    partes = {"xhci": parte_xhci, "hda": parte_hda, "muda": parte_muda, "apagado": parte_apagado,
              "kconfig": parte_kconfig, "q35smp": parte_q35smp}
    for nome in (sys.argv[1:] or list(partes)):
        print("== " + nome)
        partes[nome]()
    print("H519 OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
