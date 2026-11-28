#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H516 (D516) - Intel iwlwifi (AX201 y AX210): reconocimiento, sondeo apagado y fase A del driver.

Sin la tarjeta y sin QEMU (QEMU no emula ninguna Intel iwlwifi). Aqui:
  1. (anfitrion) compila tests/recursos/wifi_iwlwifi_anfitriao.c con kernel/rede/wifi_pcie_logica.h y
     kernel/rede/wifi_iwlwifi_logica.h (ASan y UBSan): catalogo por PCI y decodificacion de CSR_HW_REV/RF_ID.
  2. (fuentes) el sondeo es OPCIONAL: SAGUI_IWLWIFI_SONDA vale 0 por omision; el hook en wifi_pcie.c; el
     driver de la BAR0 solo escribe CSR_HW_IF_CONFIG y CSR_GP_CNTRL; la doc, D516 y terceros.md; el script de firmware.
  3. (fuentes) h410 sigue con su catalogo PCIe (lo ejecuta tests/h410_wifi_pcie.py anfitriao fuentes).
  4. (bt) Bluetooth Intel (tests/bt_intel_unidad.c): versiones, nombres, .sfi, troceado, carga contra un cargador
     simulado, y dos controladores simulados a la vez (Intel + AIC8800).
Uso: h516_wifi_iwlwifi.py [anfitriao] [bt] [fuentes]
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import RAIZ, SAIDA, FalhaTeste, verificar  # noqa: E402


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8", errors="replace") as f:
        return f.read()


def parte_anfitriao():
    os.makedirs(SAIDA, exist_ok=True)
    exe = os.path.join(SAIDA, "wifi_iwlwifi_anfitriao")
    subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", "-o", exe,
                    os.path.join(RAIZ, "tests", "recursos", "wifi_iwlwifi_anfitriao.c")], check=True)
    r = subprocess.run([exe], capture_output=True, text=True, cwd=RAIZ)
    linhas = r.stdout.splitlines()
    for l in linhas:
        if l.startswith("FALHA"):
            print("  " + l)
    verificar(r.returncode == 0 and "TUDO OK" in linhas,
              f"logica de Intel iwlwifi en el anfitrion ({sum(l.startswith('ok') for l in linhas)} comprobaciones, ASan/UBSan)")


def parte_bt():
    """D516: Bluetooth Intel (AX201/AX210) y varios controladores a la vez, en el PC con ASan/UBSan."""
    os.makedirs(SAIDA, exist_ok=True)
    exe = os.path.join(SAIDA, "bt_intel_unidad")
    kb = os.path.join(RAIZ, "kernel", "bluetooth")
    fuentes = [os.path.join(RAIZ, "tests", "bt_intel_unidad.c"), os.path.join(RAIZ, "tests", "bt_sim.c")]
    fuentes += sorted(os.path.join(kb, f) for f in os.listdir(kb) if f.endswith(".c"))
    subprocess.run(["gcc", "-Wall", "-Wextra", "-Werror", "-DBT_ANFITRION", "-I", kb, "-g", "-O1", "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", "-o", exe, *fuentes], check=True)
    r = subprocess.run([exe], capture_output=True, text=True, cwd=RAIZ)
    for l in r.stdout.splitlines():
        if l.startswith("FALLA") or l.startswith("VAL"):
            print("  " + l)
    verificar(r.returncode == 0 and "TUDO OK" in r.stdout, "Bluetooth Intel y varios controladores en el anfitrion (" +
              (r.stdout.strip().splitlines()[-2] if r.stdout.strip() else "?") + ")")
    usb = ler("kernel/usb/usbbt.c")
    verificar("static bt_ads_t ads = { .ativo = -1 }" in usb,
              "usbbt.c: la lista de controladores empieza sin activo (a cero el primero se creía activo y no se abría)")
    verificar("firmware_esperar_raiz(ruta)" in usb and "montagem_da_raiz()" in usb,
              "usbbt.c: si falta el firmware del Bluetooth se espera (una vez, hasta 60 s) a que se monte la raíz")
    wifi = ler("kernel/rede/wifi.c")
    verificar("ajuste_iwlwifi < 3" in wifi and "iwl_preparar(alvo.bssid" in wifi and "iwl_associado(aid" in wifi,
              "fase C: conectar con la Intel solo con «iwlwifi 3»; preparar antes de autenticar y asociado después")
    verificar("IWL_TX_ENCRYPT_DIS" in ler("kernel/rede/wifi_iwlwifi_logica.h") and "ccmp_por_hw(void) { return via_rt() || via_iwl() ? false" in wifi,
              "fase C: la tarjeta no cifra (CCMP por software de wifi.c)")
    verificar("IWL_MCC_TAM         28u" in ler("kernel/rede/wifi_iwlwifi_logica.h"), "MCC_UPDATE de 28 bytes (LAR_UPDATE_MCC_CMD_API_S_VER_2)")
    verificar("bt_ad_juntar" in usb and "ya hay un controlador: este no se usa" not in usb,
              "usbbt.c: cada controlador entra en la lista (ya no se ignora el segundo)")
    verificar(usb.index("bt_intel_cargar(&plat)") < usb.index("bt_hci_iniciar(&plat);\n}"),
              "usbbt.c: el firmware Intel va antes del HCI y solo para el activo")
    ftxt = ler("tools/iwlwifi_firmware.sh")
    for t in ("intel/ibt-19-0-4.sfi", "intel/ibt-0041-0041.sfi", "LICENSES/LICENCE.ibt_firmware"):
        verificar(t in ftxt, f"el script de firmware baja {t}")
    mk = ler("Makefile")
    verificar("FIRMWARE_IBT = $(if $(INPUT_SHARE)" in mk, "Makefile: los ibt-* solo con INPUT_SHARE")


def parte_fuentes():
    sonda = ler("kernel/inc/wifi_iwlwifi.h")
    verificar(re.search(r"#define SAGUI_IWLWIFI_SONDA 0\b", sonda) is not None, "el sondeo iwlwifi esta APAGADO por defecto (D516)")
    pcie = ler("kernel/rede/wifi_pcie.c")
    verificar("SAGUI_IWLWIFI_SONDA && c->fam == WPCI_FAM_INTEL_IWL" in pcie, "wifi_pcie.c llama al sondeo solo con SAGUI_IWLWIFI_SONDA")
    verificar("driver experimental" in pcie and "Intel iwlwifi" in pcie and "-59.ucode" not in ler("kernel/rede/wifi_pcie_logica.h"),
              "wifi_pcie.c y el catálogo: driver experimental de la Intel con el firmware 77 (D516)")
    drv = ler("kernel/rede/wifi_iwlwifi.c")
    sonda_txt = drv[drv.index("int wifi_iwlwifi_sondar"):]
    escrituras = re.findall(r"\bswr\((IWL_\w+)", sonda_txt)   # la sonda (fase 2) usa swr
    verificar(escrituras and set(escrituras) <= {"IWL_CSR_HW_IF_CONFIG", "IWL_CSR_GP_CNTRL"},
              "la sonda solo escribe CSR_HW_IF_CONFIG y CSR_GP_CNTRL")
    # fase A: nunca se piden interrupciones (CSR_INT_MASK solo a 0) y todas las esperas tienen plazo
    mascaras = re.findall(r"wr\(IWL_CSR_INT_MASK,\s*([^)]*)\)", drv)
    verificar(mascaras and set(mascaras) == {"0"}, "fase A: CSR_INT_MASK siempre a 0 (sin interrupciones, por sondeo)")
    verificar("while (1)" not in drv and "for (;;)" in drv and drv.count("for (;;)") == 2,
              "fase A: los dos bucles sin fin (sondar, esperar) salen por plazo")
    verificar("iwl_escolher_variante" in drv and drv.index("inf.hw_rev = rd(IWL_CSR_HW_REV)") < drv.index("pci_escreve32(d, 0x04"),
              "fase A: identifica la variante ANTES de escribir nada (ni el PCI)")
    verificar("if (hw_tocado) parar();" in drv and "& ~0x4u" in drv, "fase A: al salir para la tarjeta y quita el bus master")
    wifi = ler("kernel/rede/wifi.c")
    verificar('"iwlwifi "' in wifi and "if (!ajuste_iwlwifi)" in wifi, "wifi.c: la Intel solo se toca con «iwlwifi 1» o «iwlwifi 2» en los ajustes")
    verificar("static bool via_iwl(void)" in wifi and wifi.count("via_iwl()") >= 10,
              "wifi.c: con la Intel no se llama a nada del AR9485 (PCI(...)) ni se transmite")
    verificar("IWL_SCAN_PASSIVA" in ler("kernel/rede/wifi_iwlwifi_logica.h") and "FORCE_PASSIVE" in ler("kernel/rede/wifi_iwlwifi_logica.h"),
              "fase B: la búsqueda es pasiva (no se manda nada al aire)")
    mk = ler("Makefile")
    verificar("FIRMWARE_IWLWIFI = $(if $(INPUT_SHARE)" in mk and "FIRMWARE_IWLWIFI :=" in mk,
              "Makefile: el firmware de Intel solo con INPUT_SHARE (calculado con «=») y nada con SEM_FIRMWARE")
    verificar("pci_escreve32" not in sonda_txt, "la sonda no cambia la configuracion PCI")
    user = ler("userland/programas/wifi.c")
    verificar("wpci_buscar((uint16_t)vid" in user and "wifi_pcie_logica.h" in user, "wifi compatibles VID:PID mira el catalogo PCI")
    doc = ler("docs/wifi-pcie.md")
    for t in ("AX201", "8086:a0f0", "8086:2723", "8086:2725", "66a9a75560fcb9fa1db6615e7ea3922ce0dbefea", "D516", "CSR_HW_REV"):
        verificar(t in doc, f"docs/wifi-pcie.md menciona «{t}»")
    dec = ler("docs/decisoes.md")
    verificar("## D516." in dec, "docs/decisoes.md: D516")
    ter = ler("docs/terceros.md")
    verificar("iwl-csr.h" in ter and "D516" in ter, "docs/terceros.md: cita iwl-csr.h (D516)")
    fw = os.path.join(RAIZ, "tools", "iwlwifi_firmware.sh")
    verificar(os.path.isfile(fw) and os.access(fw, os.X_OK), "tools/iwlwifi_firmware.sh existe y es ejecutable")
    ftxt = ler("tools/iwlwifi_firmware.sh")
    verificar("66a9a75560fcb9fa1db6615e7ea3922ce0dbefea" in ftxt and "sha256sum" in ftxt,
              "el script de firmware fija el commit y comprueba SHA-256")
    for t in ("iwlwifi-QuZ-a0-hr-b0-77.ucode", "iwlwifi-ty-a0-gf-a0-77.ucode", "iwlwifi-ty-a0-gf-a0.pnvm", "LICENSES/LICENCE.iwlwifi_firmware"):
        verificar(t in ftxt, f"el script de firmware baja {t}")
    r = subprocess.run(["bash", "-n", fw], capture_output=True, text=True)
    verificar(r.returncode == 0, "tools/iwlwifi_firmware.sh: sintaxis de bash")


def main():
    partes = sys.argv[1:] or ["anfitriao", "bt", "fuentes"]
    if "anfitriao" in partes:
        parte_anfitriao()
    if "bt" in partes:
        parte_bt()
    if "fuentes" in partes:
        parte_fuentes()
    print("H516 ok")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print(f"FALHOU: {e}")
        sys.exit(1)
