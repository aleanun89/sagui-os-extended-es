#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H617 (D619) - driver e1000e: Intel I219 de los PCH Tiger Lake/Alder Lake
(la 8086:15fb del Fujitsu LIFEBOOK U7411) y la 82574L (8086:10d3).

El QEMU no emula ningún I219 (su MAC está en el PCH y el PHY por SMBus/PCIe),
pero sí la 82574L («-nic user,model=e1000e»), que comparte los descriptores y
casi todo el MAC con el I219; así se prueba de verdad el envío y la recepción.
  1. (anfitrión) compila tests/recursos/e1000e_anfitriao.c con el MISMO
     kernel/rede/e1000e_logica.h: modelos, páginas y direcciones del PHY,
     MDIC, ULP, enlace, erratas por velocidad, registros, descriptores y MAC.
  2. (fuentes) enganche como experimental en rede.c, infopc y pcinomes lo
     conocen, código propio (nada del e1000e de Linux) y la detección solo lee.
  3. (QEMU, e1000e) la 82574L se detecta sin encenderse; «ifconfig eth0
     experimental» la enciende; DHCP (10.0.2.15) y ping al anfitrión.
  4. (QEMU, e1000) la red de siempre sigue igual, sin mensajes [E1000E].
  5. (QEMU sin tarjeta) arranca igual, sin [E1000E].

Uso: h617_red_e1000e.py [anfitriao] [fuentes] [e1000e] [e1000] [sin]
"""
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import RAIZ, SAIDA, Maquina, FalhaTeste, imagem_console, verificar  # noqa: E402


def parte_anfitriao():
    os.makedirs(SAIDA, exist_ok=True)
    exe = os.path.join(SAIDA, "e1000e_anfitriao")
    subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-Werror", "-o", exe,
                    os.path.join(RAIZ, "tests", "recursos", "e1000e_anfitriao.c")], check=True)
    r = subprocess.run([exe], capture_output=True, text=True)
    linhas = r.stdout.splitlines()
    for l in linhas:
        if l.startswith("FALHA"):
            print("  " + l)
    verificar(r.returncode == 0 and linhas and linhas[-1] == "TUDO OK",
              f"lógica del e1000e en el anfitrión ({sum(l.startswith('ok') for l in linhas)} comprobaciones)")


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8") as f:
        return f.read()


def parte_fuentes():
    rede = ler("kernel/rede/rede.c")
    verificar("e1000e_procurar(&placa, false)" in rede and "procurar_experimental = e1000e_procurar" in rede,
              "rede.c detecta la e1000e como experimental")
    verificar('0x8086 ? "Intel"' in rede, "la línea de arranque la llama Intel")
    verificar("bool e1000e_procurar(placa_t *p, bool ativar);" in ler("kernel/inc/rede.h"), "rede.h declara e1000e_procurar")
    infopc = ler("userland/programas/infopc.c")
    verificar('{ 0x8086, 0x15FB, 0, 0, 0, SUPORTADO, "e1000e (I219)" }' in infopc, "infopc: 8086:15fb soportada (e1000e, probada en el U7411)")
    verificar('{ 0x8086, 0x10D3, 0, 0, 0, EXPERIMENTAL, "e1000e (82574L)" }' in infopc, "infopc: 8086:10d3 experimental")
    verificar("0x808615FB" in ler("userland/inc/pcinomes.h"), "pcinomes: nombre de la I219-LM")
    drv = ler("kernel/rede/e1000e.c")
    logica = ler("kernel/rede/e1000e_logica.h")
    verificar("p->experimental = !e1000e_confirmado(mod->modelo);" in drv, "solo los modelos confirmados se encienden solos")
    verificar("{ return modelo == 0x15FB; }" in logica.split("e1000e_confirmado")[1][:120], "solo la I219-LM 15fb del U7411 confirmada")
    verificar('p->nome = "e1000e";' in drv and "p->irq = -1;" in drv, "se llama e1000e y funciona por sondeo")
    # Los e1000 viejos siguen en su driver: ninguna ID repetida entre los dos.
    viejos = set(re.findall(r"\{ 0x([0-9A-F]{4}), \"Intel", ler("kernel/rede/e1000.c")))
    nuevos = set(re.findall(r"\{ 0x([0-9A-F]{4}), E1E_FAM", logica))
    verificar(nuevos and not (viejos & nuevos), f"ninguna ID compartida con el e1000 ({len(nuevos)} modelos)")
    for f, txt in (("e1000e.c", drv), ("e1000e_logica.h", logica), ("e1000e_anfitriao.c", ler("tests/recursos/e1000e_anfitriao.c"))):
        verificar(txt.startswith("// SPDX-License-Identifier: GPL-3.0-only"), f"{f}: código propio, GPL-3.0-only")
        # Nada copiado del e1000e de Linux (GPL-2.0-only) ni avisos de terceros.
        for prohibido in ("GPL-2.0-only", "Copyright", "Intel Corporation", "e1000_hw *", "hw->mac.type", "ew32(", "er32(",
                          "e1e_rphy", "terceros/"):
            verificar(prohibido not in txt, f"{f}: sin «{prohibido}»")
    # La detección solo lee: nada de escribir entre «if (!ativar)» y «return ligar(p, d);».
    ini = drv.index("if (!ativar)", drv.index("bool e1000e_procurar("))
    detectar = drv[ini:drv.index("return ligar(p, d);", ini)]
    for escrita in ("escreve(", "pci_escreve32(", "programar(", "reiniciar", "E1E_ICR"):
        verificar(escrita not in detectar, f"e1000e_procurar no escribe al detectar ({escrita})")
    ini = drv.index("static void ler_estado_bios(")
    lectura = drv[ini:drv.index("\n}\n", ini)]
    verificar("escreve(" not in lectura and "E1E_ICR" not in lectura, "ler_estado_bios solo lee (y no el ICR)")
    # D619 (2026-12-20): la flash SPI del PCH solo se LEE (ciclo 0), para la configuración del PHY que pide la NVM.
    usados = set(re.findall(r"E1E_HSFCTL_[A-Z0-9_]+", drv))
    verificar(usados == {"E1E_HSFCTL_FLCGO", "E1E_HSFCTL_4_BYTES"}, f"flash: solo «adelante» y 4 bytes en HSFCTL ({sorted(usados)})")
    ini = drv.index("static bool flash_leitura32(")
    flash = drv[ini:drv.index("\n}\n", ini)]
    verificar("~0x0306u" in flash and "~0x0006u" in flash, "flash: el tipo de ciclo se deja a 0 (leer) antes de «adelante»")
    verificar(drv.count("E1E_FLASH_FADDR") == 1 and "E1E_FLASH_FDATA0" in flash and "escreve(E1E_FLASH_FDATA0" not in drv,
              "flash: nunca se escriben datos (FDATA0 solo se lee)")
    verificar("E1E_PHY_REG(768, 25)" in logica, "bits OEM en la página 768 (dirección 1 del MDIO), como em(4)")
    verificar("[E1000E]" in ler("docs/red.md") and "D619" in ler("docs/red.md"), "docs/red.md explica las líneas [E1000E]")
    verificar("## D619." in ler("docs/decisoes.md"), "D619 en docs/decisoes.md")
    verificar("D619" in ler("docs/terceros.md"), "D619 en docs/terceros.md (referencias de em(4))")


def sin_e1000e(m):
    s = m.serial()
    verificar("[E1000E]" not in s, "ningún mensaje [E1000E] en el arranque")
    return s


def parte_e1000e(imagem):
    with Maquina("h617-e1000e", "ide", imagem=imagem, extras=["-nic", "user,model=e1000e"]) as m:
        m.esperar_serial("sagui:/$", 120)
        s = m.serial()
        verificar("[E1000E]" in s and "8086:10d3" in s and "Intel 82574L Gigabit" in s, "la 82574L se detecta ([E1000E])")
        verificar("experimental, sin activar" in s, "detectada sin encender")
        verificar("estado de la BIOS: CTRL" in s, "la detección deja el estado de la BIOS en el klog")
        verificar("Red: Intel 8086:10d3 sin activar (ifconfig eth0 experimental)" in s, "línea de arranque: Intel, sin activar")
        out = m.comando("ifconfig eth0 experimental", tempo=30)
        verificar("Driver activado" in out, "ifconfig eth0 experimental enciende el e1000e")
        s = m.serial()
        verificar("[E1000E] MAC 52:54:00:12:34:56" in s, "MAC de RAL/RAH (la del QEMU)")
        verificar("[REDE] placa e1000e" in s, "la pila enciende la tarjeta")
        ok = False
        for _ in range(10):
            out = m.comando("dhcp", tempo=30)
            if "10.0.2.15" in out:
                ok = True
                break
            time.sleep(1)
        verificar(ok, "DHCP por la 82574L: 10.0.2.15")
        out = m.comando("ping -c 3 10.0.2.2", tempo=30)
        verificar("3 paquetes enviados, 3 recibidos, 0% perdidos" in out, "e1000e: ping -c 3 10.0.2.2")
        out = m.comando("ifconfig")
        verificar("driver e1000e" in out and "IPv4 10.0.2.15/24" in out, "ifconfig: driver e1000e con 10.0.2.15")
        s = m.serial()
        verificar("[E1000E] enlace: 1000 Mb/s full-duplex" in s, "el sondeo ve el enlace (1000 full)")
        verificar("[E1000E] envio atascado" not in s, "sin envío atascado")


def parte_e1000(imagem):
    with Maquina("h617-e1000", "ide", imagem=imagem, extras=["-nic", "user,model=e1000"]) as m:
        m.esperar_serial("sagui:/$", 120)
        s = sin_e1000e(m)
        verificar("[ ok ] Red: e1000 52:54:00:12:34:56, 10.0.2.15 (DHCP)" in s, "e1000: la misma línea de arranque")
        out = m.comando("ifconfig")
        verificar("driver e1000" in out and "driver e1000e" not in out and "(EXPERIMENTAL)" not in out,
                  "ifconfig: driver e1000, no experimental")
        out = m.comando("ping -c 3 10.0.2.2", tempo=30)
        verificar("3 paquetes enviados, 3 recibidos, 0% perdidos" in out, "e1000: ping -c 3 10.0.2.2")
        sin_e1000e(m)


def parte_sin_tarjeta(imagem):
    with Maquina("h617-sin", "ide", imagem=imagem, extras=["-nic", "none"]) as m:
        m.esperar_serial("sagui:/$", 120)
        s = sin_e1000e(m)
        verificar("[ ok ] Red:" not in s, "sin tarjeta: sin línea de red en el arranque")
        out = m.comando("ifconfig eth0 experimental")
        verificar("Driver activado" not in out, "sin tarjeta: ifconfig eth0 experimental no activa nada")


def main():
    partes = sys.argv[1:] or ["anfitriao", "fuentes", "e1000e", "e1000", "sin"]
    if "anfitriao" in partes:
        parte_anfitriao()
    if "fuentes" in partes:
        parte_fuentes()
    imagem = None
    if any(p in partes for p in ("e1000e", "e1000", "sin")):
        imagem = imagem_console()
    if "e1000e" in partes:
        parte_e1000e(imagem)
    if "e1000" in partes:
        parte_e1000(imagem)
    if "sin" in partes:
        parte_sin_tarjeta(imagem)
    print("H617 ok")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print(f"FALHOU: {e}")
        sys.exit(1)
