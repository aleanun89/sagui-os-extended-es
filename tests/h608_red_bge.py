#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H608 (D611) - driver bge de la Ethernet Broadcom BCM5762 (PCI 14e4:1687,
del HP EliteBook 745 G3).

El QEMU no emula ninguna Broadcom NetXtreme, así que la tarjeta solo se
prueba en hardware real. Aquí:
  1. (anfitrión) compila tests/recursos/bge_anfitriao.c con el MISMO
     kernel/rede/bge_logica.h: modelo, identificador del chip y revisión,
     MAC (SRAM y registros), cerrojos del APE, descriptores de recepción y
     envío, anillo de retorno, bloque de estado, valores de los registros
     (con las erratas de la 5762) y resolución del enlace del PHY.
  2. (fuentes) el driver está enganchado como experimental en rede.c, infopc
     lo conoce, es código propio (sin nada de tg3 ni de if_bge.c) y la guía
     de la red explica sus líneas [BGE].
  3. (QEMU, e1000) la red sigue igual: la misma línea de arranque, DHCP,
     ping, ningún mensaje [BGE] y «ifconfig eth0 experimental» no toca una
     tarjeta que ya funciona.
  4. (QEMU sin tarjeta) arranca igual, sin [BGE].

Uso: h608_red_bge.py [anfitriao] [fuentes] [e1000] [sin]
"""
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import RAIZ, SAIDA, Maquina, FalhaTeste, imagem_console, verificar  # noqa: E402


def parte_anfitriao():
    os.makedirs(SAIDA, exist_ok=True)
    exe = os.path.join(SAIDA, "bge_anfitriao")
    subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-Werror", "-o", exe,
                    os.path.join(RAIZ, "tests", "recursos", "bge_anfitriao.c")], check=True)
    r = subprocess.run([exe], capture_output=True, text=True)
    linhas = r.stdout.splitlines()
    for l in linhas:
        if l.startswith("FALHA"):
            print("  " + l)
    verificar(r.returncode == 0 and linhas and linhas[-1] == "TUDO OK",
              f"lógica del bge en el anfitrión ({sum(l.startswith('ok') for l in linhas)} comprobaciones)")


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8") as f:
        return f.read()


def parte_fuentes():
    rede = ler("kernel/rede/rede.c")
    verificar("bge_procurar(&placa, false)" in rede and "procurar_experimental = bge_procurar" in rede,
              "rede.c detecta la Broadcom como experimental")
    verificar('0x14E4 ? "Broadcom"' in rede, "la línea de arranque la llama Broadcom")
    verificar("bool bge_procurar(placa_t *p, bool ativar);" in ler("kernel/inc/rede.h"), "rede.h declara bge_procurar")
    infopc = ler("userland/programas/infopc.c")
    verificar('{ 0x14E4, 0x1687, 0, 0, 0, SUPORTADO, "bge (BCM5762)" }' in infopc,
              "infopc: 14e4:1687 soportada, driver bge (probada en el 745 G3)")
    verificar("0x14E41687" in ler("userland/inc/pcinomes.h"), "pcinomes: nombre de la BCM5762")
    bge = ler("kernel/rede/bge.c")
    logica = ler("kernel/rede/bge_logica.h")
    verificar("p->experimental = !bge_revisao_confirmada(chip_id);" in bge,
              "solo la revisión probada (5762 B0) se enciende sola; las demás, experimentales")
    verificar("#define BGE_CHIPID_5762_B0 0x05762100u" in logica and "bge_revisao_confirmada" in logica,
              "bge_logica.h: la 5762 B0 es la revisión confirmada")
    verificar('p->nome = "bge";' in bge, "el driver se llama bge")
    verificar("p->irq = -1;" in bge, "el bge funciona por sondeo (sin IRQ)")
    for f, txt in (("bge.c", bge), ("bge_logica.h", logica), ("bge_anfitriao.c", ler("tests/recursos/bge_anfitriao.c"))):
        verificar(txt.startswith("// SPDX-License-Identifier: GPL-3.0-only"), f"{f}: código propio, GPL-3.0-only")
        # Ni el aviso de Bill Paul (BSD de 4 cláusulas) ni el de Broadcom/tg3 (GPL-2.0-only).
        for prohibido in ("Bill Paul", "Wind River", "David S. Miller", "Jeff Garzik", "Broadcom Corporation.",
                          "GPL-2.0-only", "BSD-4-Clause", "terceros/"):
            verificar(prohibido not in txt, f"{f}: sin «{prohibido}»")
    verificar(not os.path.exists(os.path.join(RAIZ, "kernel", "terceros", "bsd", "bge")), "nada de bge en kernel/terceros")
    verificar("[BGE]" in ler("docs/red.md") and "D611" in ler("docs/red.md"), "docs/red.md explica las líneas [BGE]")
    verificar("## D611." in ler("docs/decisoes.md"), "D611 en docs/decisoes.md")
    # Nada de escribir en la tarjeta al detectarla: la parte de ativar=false solo lee.
    ini = bge.index("if (!ativar)", bge.index("bool bge_procurar("))
    detectar = bge[ini:bge.index("return ligar(p, d);", ini)]
    # «escreve(» cubre también sram_escreve( y ape_escreve( (D611, revisión: antes se buscaba «escrever(»,
    # que no existe, y una escritura MMIO se habría colado).
    for escrita in ("escreve(", "pci_escreve32(", "programar(", "ligar_bloco("):
        verificar(escrita not in detectar, f"bge_procurar no escribe al detectar ({escrita})")


def sin_bge(m):
    s = m.serial()
    verificar("[BGE]" not in s, "ningún mensaje [BGE] en el arranque")
    verificar("sin activar (ifconfig eth0 experimental)" not in s, "no hay tarjeta experimental detectada")
    return s


def parte_e1000(imagem):
    with Maquina("h608-e1000", "ide", imagem=imagem, extras=["-nic", "user,model=e1000"]) as m:
        m.esperar_serial("sagui:/$", 120)
        s = sin_bge(m)
        verificar("[ ok ] Red: e1000 52:54:00:12:34:56, 10.0.2.15 (DHCP)" in s,
                  "e1000: la misma línea de arranque, 10.0.2.15 por DHCP")
        verificar("[REDE] placa e1000" in s, "e1000: la pila la enciende como siempre")
        out = m.comando("ifconfig")
        verificar("driver e1000" in out and "(EXPERIMENTAL)" not in out, "ifconfig: driver e1000, no experimental")
        out = m.comando("ifconfig eth0 experimental")
        verificar("Driver activado" not in out, "ifconfig eth0 experimental no toca una tarjeta que funciona")
        out = m.comando("ping -c 3 10.0.2.2", tempo=30)
        verificar("3 paquetes enviados, 3 recibidos, 0% perdidos" in out, "e1000: ping -c 3 10.0.2.2")
        out = m.comando("ifconfig")
        verificar("driver e1000" in out and "IPv4 10.0.2.15/24" in out, "e1000: sigue igual después")
        sin_bge(m)


def parte_sin_tarjeta(imagem):
    with Maquina("h608-sin", "ide", imagem=imagem, extras=["-nic", "none"]) as m:
        m.esperar_serial("sagui:/$", 120)
        s = sin_bge(m)
        verificar("[ ok ] Red:" not in s, "sin tarjeta: sin línea de red en el arranque")
        out = m.comando("ifconfig eth0 experimental")
        verificar("Driver activado" not in out and "ifconfig:" in out, "sin tarjeta: ifconfig eth0 experimental da error")
        sin_bge(m)


def main():
    partes = sys.argv[1:] or ["anfitriao", "fuentes", "e1000", "sin"]
    if "anfitriao" in partes:
        parte_anfitriao()
    if "fuentes" in partes:
        parte_fuentes()
    imagem = None
    if ("e1000" in partes or "sin" in partes) and imagem is None:
        imagem = imagem_console()
    if "e1000" in partes:
        parte_e1000(imagem)
    if "sin" in partes:
        parte_sin_tarjeta(imagem)
    print("H608 ok")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print(f"FALHOU: {e}")
        sys.exit(1)
