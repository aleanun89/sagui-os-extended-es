#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H499 (D499) - pincho Wi-Fi 6 + Bluetooth Aicsemi AIC8800D80 («88M80»), EXPERIMENTAL.

  1. anfitrion: kernel/rede/aic8800_logica.h con ASan/UBSan contra un chip simulado
     (tests/recursos/aic8800_anfitriao.c): la orden de cambio de modo, los bytes del mensaje y
     la respuesta tal como fueron en el pincho real, la tabla de parches, la carga entera desde
     la ROM (lo subido, la sección BTMODE, los ajustes, el arranque), el arranque FullMAC (cada
     mensaje con el tamaño del driver de Linux), la búsqueda, la conexión WPA2, las claves, las
     tramas de datos en las dos direcciones y basura al azar. Si hay firmware de verdad
     (input_share/firmware/aic8800D80 o AIC8800_FW), también con él. Además la herramienta
     tools/aic8800_usbfs.c compila sin avisos con el cc del anfitrión.
  2. fuentes: enganches (usb.c, xhci.c, usbbt.c, wifi.c, Makefile), el firmware fuera de git y de
     las públicas, la documentación y el aviso «experimental».
  3. sin: QEMU sin pincho: arranca igual, «wifi» dice que no hay adaptador y «wifi compatibles»
     reconoce los VID:PID del AIC8800 (QEMU no sabe falsear el pincho).

Uso: h499_aic8800.py [anfitrion] [fuentes] [sin]
"""
import os
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import RAIZ, SAIDA, Maquina, FalhaTeste, imagem_console, verificar  # noqa: E402


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8", errors="replace") as f:
        return f.read()


def parte_anfitriao():
    os.makedirs(SAIDA, exist_ok=True)
    exe = os.path.join(SAIDA, "aic8800_anfitriao")
    subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", "-o", exe, os.path.join(RAIZ, "tests", "recursos", "aic8800_anfitriao.c")],
                   check=True)
    args = [exe]
    fw = os.environ.get("AIC8800_FW") or os.path.join(RAIZ, "input_share", "firmware", "aic8800D80")
    if os.path.isfile(os.path.join(fw, "fw_patch_table_8800d80_u02.bin")):
        args.append(fw)
        print("  con el firmware real de", fw)
    r = subprocess.run(args, capture_output=True, text=True)
    for l in r.stdout.splitlines():
        if l.startswith("FALLO"):
            print("  " + l)
    verificar(r.returncode == 0 and "aic8800 ok" in r.stdout, "lógica del AIC8800 (C, ASan/UBSan): " + (r.stdout + r.stderr)[-400:])
    n = sum(1 for l in r.stdout.splitlines() if l.startswith("ok "))
    print("  %d comprobaciones en C" % n)
    herr = os.path.join(SAIDA, "aic8800_usbfs")
    r = subprocess.run(["cc", "-O1", "-Wall", "-Wextra", "-Werror", "-o", herr, os.path.join(RAIZ, "tools", "aic8800_usbfs.c")],
                       capture_output=True, text=True)
    verificar(r.returncode == 0, "tools/aic8800_usbfs.c compila con el cc del anfitrión: " + r.stderr[-300:])


def parte_fuentes():
    usb = ler("kernel/usb/usb.c")
    verificar("usb_interface_vendor_primeiro(" in usb and "d->extra[d->n_extra]" in usb and "int usb_bulk_ep(" in usb and
              "int usb_rx_abrir_ep(" in usb, "usb.c: interfaz del fabricante como principal y endpoints de más (D499)")
    verificar("d->n_extra" in ler("kernel/usb/xhci.c") and "xhci_bulk_ep(" in ler("kernel/usb/xhci.c") and
              "xhci_rx_abrir_ep(" in ler("kernel/usb/xhci.c"), "xhci.c configura los endpoints de más y habla por uno cualquiera")
    verificar("ehci_bulk_plazo(" in ler("kernel/usb/ehci.c"), "ehci.c: transferencia con plazo propio")
    bt = ler("kernel/usb/usbbt.c")
    verificar("bt_usb_reconhecer_composto(" in bt and "acl_in" in bt and "usb_rx_ler_ep(" in bt, "usbbt.c: el Bluetooth de un compuesto")
    wifi = ler("kernel/rede/wifi.c")
    verificar("via_aic()" in wifi and "aic8800_trocar_cd(d)" in wifi and "conectar_aic()" in wifi and
              "bt_usb_reconhecer_composto(d)" in wifi and "aic_resultado(" in wifi, "wifi.c: el AIC8800 (FullMAC) en la pila")
    verificar("trocar_modo(d)" in wifi, "wifi.c: los Realtek 1111:1111 siguen con la expulsión de siempre")
    logica = ler("kernel/rede/aic8800_logica.h")
    verificar("0xFD" in logica and "0xF2" in logica and "olamellberg" in logica, "la orden FD..F2 y su origen")
    verificar("radxa-pkg/aic8800" in logica and "propio" in logica, "aic8800_logica.h cita el driver de Linux y dice que el código es propio")
    for f in ("kernel/rede/aic8800.c", "kernel/rede/aic8800_logica.h", "tools/aic8800_usbfs.c", "tools/aic8800_firmware.sh",
              "tests/recursos/aic8800_anfitriao.c", "docs/wifi_usb.md"):
        verificar(os.path.exists(os.path.join(RAIZ, f)), "existe " + f)
    drv = ler("kernel/rede/aic8800.c")
    verificar("EXPERIMENTAL" in drv and "SAGUI_SEM_FIRMWARE" in drv, "aic8800.c: experimental y SEM_FIRMWARE")
    # El firmware: nunca en git, nunca en las públicas.
    r = subprocess.run(["git", "ls-files"], cwd=RAIZ, capture_output=True, text=True)
    verificar(not any("fmacfw" in l or "aic8800D80/" in l for l in r.stdout.splitlines()), "ningún firmware del AIC8800 en git")
    mk = ler("Makefile")
    verificar("FIRMWARE_AIC8800 = $(if $(INPUT_SHARE)," in mk and "tools/aic8800_firmware.sh" in mk,
              "Makefile: el firmware solo con INPUT_SHARE (privadas) y priv_descargas lo baja")
    sh = ler("tools/aic8800_firmware.sh")
    verificar("input_share/firmware/aic8800D80" in sh and "sha256sum" in sh and "COMMIT=" in sh, "aic8800_firmware.sh: commit fijo, SHA-256, a input_share")
    ter = ler("docs/terceros.md")
    verificar("AIC8800" in ter and "D499" in ter and "sin aclarar" in ter, "docs/terceros.md: el código y el firmware (licencia sin aclarar)")
    dec = ler("docs/decisoes.md")
    verificar("## D499." in dec and "FD..F2" in dec, "D499 en docs/decisoes.md")
    verificar("D499" in ler("docs/ROADMAP.md"), "fila del AIC8800 en el ROADMAP")
    guia = ler("docs/wifi_usb.md")
    verificar("AIC8800" in guia and "a69c:8d81" in guia and "aic8800_usbfs" in guia, "docs/wifi_usb.md: la prueba en hardware real")
    # D515: arreglos de la prueba en el portátil
    verificar("AIC_MM_AVISO_PERIODICO" in logica and "AIC_MM_AVISO_PERIODICO" in wifi and "ind_ignoradas" in wifi,
              "D515: el aviso MM 0x004f se atiende en silencio y se cuenta")
    verificar("fullmac" in ler("kernel/inc/abi.h") and "la elige el firmware" in ler("userland/programas/wifi.c") and
              "los lleva el firmware" in ler("userland/programas/wifi.c"), "D515: wifi dice que la tasa y las balizas las lleva el firmware")
    drv2 = ler("kernel/rede/aic8800.c")
    verificar("aic_reiniciar(&aic)" in drv2 and "reinicios < 2" in drv2 and "se repite una vez" in drv2,
              "D515: el 8d81 mudo se manda a la ROM (hasta 2 veces) y la carga a medias se repite")
    verificar("la raíz sin montar" in drv2 and "esperar_ms(0, 2000)" in drv2, "D515: sin el firmware (raíz sin montar) se espera hasta 60 s antes de cargar")
    verificar("hash_log" in ler("kernel/gui/barra.c"), "D515: la bandeja solo escribe en el registro si cambia algo (no la temperatura)")
    verificar("WUSB_AIC8800" in ler("kernel/rede/wifi_usb_logica.h"), "wifi_usb_logica.h: la familia del AIC8800")


def parte_sin(imagem):
    with Maquina("h499-sin", "ide", imagem=imagem) as m:
        m.esperar_serial("sagui:/$", 150)
        out = m.comando("wifi")
        verificar("no hay ningún adaptador" in out, "sin pincho: wifi dice que no hay adaptador")
        verificar("AIC8800" not in m.serial(), "sin pincho: ningún mensaje del AIC8800")
        for idp in ("a69c:8d80", "a69c:8d81", "a69c:8d83"):
            out = m.comando("wifi compatibles " + idp)
            verificar("AIC8800" in out and "experimental" in out, "wifi compatibles %s -> AIC8800 (experimental)" % idp)
        out = m.comando("wifi compatibles")
        verificar("AIC8800" in out, "wifi compatibles: el AIC8800 en la lista")


def main():
    partes = sys.argv[1:] or ["anfitrion", "fuentes", "sin"]
    if "anfitrion" in partes:
        parte_anfitriao()
    if "fuentes" in partes:
        parte_fuentes()
    if "sin" in partes:
        parte_sin(imagem_console())
    print("H499 ok")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
