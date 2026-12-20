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
    verificar("ajuste_iwlwifi < 3" in wifi and "iwl_preparar(W->alvo.bssid" in wifi and "iwl_associado(W->aid" in wifi,   # D604: W->
              "fase C: conectar con la Intel solo con «iwlwifi 3»; preparar antes de autenticar y asociado después")
    verificar("IWL_TX_ENCRYPT_DIS" in ler("kernel/rede/wifi_iwlwifi_logica.h") and "#define ccmp_por_hw() (via_rt() || via_iwl() ? false" in wifi,   # D604: macro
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
    verificar(mascaras and set(mascaras) == {"0", "IWL_INT_USO"}, "CSR_INT_MASK: 0 o IWL_INT_USO (MSI) y nada más")
    usos = [m.start() for m in re.finditer(r"wr\(IWL_CSR_INT_MASK,\s*IWL_INT_USO\)", drv)]
    verificar(all("msi_h >= 0" in drv[max(0, u - 200):u] or "msi_h = h;" in drv[max(0, u - 200):u] for u in usos),
              "MSI: las interrupciones solo se piden con el MSI encendido (2026-12-04); sin él, sondeo como en la fase A")
    verificar("wr(IWL_CSR_INT_MASK, 0);" in drv[drv.index("static bool iwl_isr"):drv.index("static void msi_soltar")] and
              "MSI_SO_MSI" in drv and "msi_soltar();" in drv[drv.index("void iwl_parar(void)"):],
              "MSI: la interrupción apaga la máscara y despierta a la tarea; MSI sin X; al parar se suelta")
    # Revisión de v8.5.9.1: MSI y HT de serie solo en las Intel confirmadas (la 7265); la AX201, con «iwlwifi_msi 1» e
    # «iwlwifi_ht 1». El RTL8188EU y el AR9485 siguen saliendo como USB en ip (bus y dispositivo a 0 por el memset).
    wf = ler("kernel/rede/wifi.c")
    verificar("if (!iwl_sondeo && (confirmada || iwl_msi_pedido)) iwl_irq_ligar(iwl_acordar_tarefa);" in wf and
              "W->iwl_ht = confirmada || iwl_ht_pedido;" in wf and
              "if (W->via_pci && !(via_iwl() && W->iwl_ht)) return false;" in wf,
              "MSI y HT de la Intel: de serie solo en las confirmadas; la AX201, con iwlwifi_msi 1 / iwlwifi_ht 1")
    rp = wf[wf.index("static void registrar_placa("):]
    rp = rp[:rp.index("\n}\n")]
    verificar(rp.index("memset(&W->placa_wifi, 0,") < rp.index("if (via_iwl()) W->placa_wifi.pci = iwl_info()->pci;") and
              "v->usb = f->tipo == IF_USB || (f->tipo == IF_WIFI && !p->pci.barramento && !p->pci.dispositivo);" in ler("kernel/rede/rede.c"),
              "ip: solo la Intel da bus y dispositivo; el RTL8188EU (CF-WU810N) sigue como USB")
    verificar("while (1)" not in drv and "for (;;)" in drv and drv.count("for (;;)") == 2,
              "fase A: los dos bucles sin fin (sondar, esperar) salen por plazo")
    # D612 (745 G3): antes de identificar solo se permite encender la decodificación de memoria si la BIOS dejó la BAR0
    # asignada y la memoria apagada (como pci_enable_device); el bus master y lo demás, después.
    hw = drv.index("inf.hw_rev = rd(IWL_CSR_HW_REV)")
    antes = drv[:hw]
    verificar("iwl_escolher_variante" in drv and antes.count("pci_escreve32(") == 1 and
              "pci_escreve32(d, 0x04, (cmd | 0x2u) & 0xffffu);" in antes and hw < drv.index("pci_escreve32(d, 0x04, (cmd | 0x4u"),
              "fase A: identifica la variante ANTES de escribir nada (en el PCI, solo encender la memoria de la BAR0 si hace falta)")
    verificar("if (hw_tocado) parar();" in drv and "& ~0x4u" in drv, "fase A: al salir para la tarjeta y quita el bus master")
    wifi = ler("kernel/rede/wifi.c")
    verificar('"iwlwifi "' in wifi and "if (!W->ajuste_iwlwifi)" in wifi, "wifi.c: la Intel solo se toca con «iwlwifi 1» o «iwlwifi 2» en los ajustes")
    verificar("#define via_iwl() (W->via_pci && W->pci_iwl)" in wifi and wifi.count("via_iwl()") >= 10,
              "wifi.c: con la Intel no se llama a nada del AR9485 (PCI(...)) ni se transmite")
    verificar("IWL_SCAN_PASSIVA" in ler("kernel/rede/wifi_iwlwifi_logica.h") and "FORCE_PASSIVE" in ler("kernel/rede/wifi_iwlwifi_logica.h"),
              "fase B: la búsqueda es pasiva (no se manda nada al aire)")
    # fase C (2026-11-30): las versiones de cada orden salen de CMD_VERSIONS en tiempo de ejecución
    logica = ler("kernel/rede/wifi_iwlwifi_logica.h")
    verificar("f->cmdv[f->n_cmdv++]" in logica and "iwl_fw_cmd_ver(" in logica and "iwl_ordens[IWL_O_N]" in logica,
              "fase C: la tabla CMD_VERSIONS se guarda entera y cada orden busca su versión (como Linux e iwx)")
    prep = drv[drv.index("int iwl_preparar("):drv.index("int iwl_associado(")]
    verificar(prep.index("ordem_sabe(precisa[i]") < prep.index("phy_adicionar(canal)") and "cmd_enviar(" not in prep,
              "fase C: antes de mandar nada se comprueba que el driver sabe todas las versiones; cada orden pasa por «ordem»")
    verificar("REPLY_ERROR: tipo" in drv and "el firmware anuncia" in drv and "enviada v%u" in drv,
              "fase C: si una orden falla, el registro dice la versión enviada, la que anuncia el firmware y el REPLY_ERROR")
    verificar('"iwlwifi detalle"' in wifi and "iwl_registro_detalhado(sim)" in wifi and "ler_detalhe_iwl(arq);" in wifi, "wifi.c: «iwlwifi detalle» enciende el registro de cada orden")
    # 2026-12-04 (U7411, «ejecución NX» en wifi1): la recepción no reentra y la Intel tiene interfaz en la pila IP
    at = drv[drv.index("static void atender(void)"):drv.index("static void atender_dentro(void)\n{")]
    verificar("iwl_rep_entrar(&rep)" in at and "iwl_rep_sair(&rep, cb_atual)" in at and "iwl_rep_quadro(&rep, cb_atual()" in drv
              and "cb_busca(q" not in drv and "cb_rx(q" not in drv,
              "fase C: las tramas se entregan solo desde el atender() de fuera (los anidados las aplazan: iwl_repartidor_t)")
    rx = drv[drv.index("static void rx_atender(void)"):drv.index("static volatile bool v_sw_err")]
    verificar("iwl_rb_pacote(" in rx and "rx_cur = (i + 1) % IWL_RX_N;" in rx
              and rx.index("rx_cur = (i + 1)") < rx.index("tratar(&p)") and "rx_cur != (hw = rx_indice_hw())" in rx,
              "RX multicola: el índice se reclama antes de tratar y el del hardware se relee (U7411)")
    # U7411 (2026-12-20): en la 22000 se leen todos los paquetes del búfer (el que diga el rbid) y se borra al acabar
    verificar("if (ax210())" in rx and "while ((off = iwl_pacote_ler(b, IWL_RBUF, off, &p)) != 0)" in rx
              and "uint8_t *b = (uint8_t *)rxb[vid];" in rx and "memset(b, 0, IWL_RBUF);" in rx
              and rx.index("iwl_pacote_ler(b,") < rx.index("memset(b, 0, IWL_RBUF);")
              and rx.index("if (ax210())") < rx.index("iwl_pacote_ler(b,"),
              "RX 22000: todos los paquetes del búfer (como Linux), el búfer lo dice el rbid y se borra después (U7411)")
    verificar("cb_rx = antigo;" in drv, "fase C: iwl_receber deja cb_rx como estaba (por si se llama desde una entrega)")
    # U7411 (2026-12-20): con la raíz en un pincho USB, la tarea arranca la Intel antes de montarse /sistema/conf y
    # /home: el fichero de ajustes no se veía y la AX201 se quedaba apagada aunque llevase «iwlwifi 3».
    ai = wifi[wifi.index("static void arrancar_iwl(void)"):wifi.index("static void arrancar_chip(void)")]
    tw = wifi[wifi.index("static void tarefa_wifi(void *arg)"):]
    verificar("if (!apagada && !existe)" in ai and "W->iwl_ajuste_espera = true;" in ai and "120 * TIQUES_POR_SEGUNDO" in ai
              and "W->iwl_ajuste_espera && W->estado == WIFI_FALHOU && passou(W->iwl_ajuste_prox)" in tw
              and "W->iwl_ajuste_espera = false;" in tw and "passou(W->iwl_ajuste_ate)" in tw,
              "wifi.c: sin fichero de ajustes, la Intel vuelve a mirarlo cada segundo durante 2 minutos (raíz en un pincho USB)")
    verificar("sizeof W->erro);" in ai and "iwlwifi 3» en wifi-desempenho.conf" in ai,
              "wifi.c: el aviso corto de la Intel apagada cabe en W->erro (80 bytes)")
    verificar('registrar_placa("iwlwifi"' in wifi, "wifi.c: con «iwlwifi 3» la Intel se da de alta en la pila IP (wlanN, DHCP)")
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
