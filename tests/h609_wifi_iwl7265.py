#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H609 (D612) - Intel Dual Band Wireless-AC 7265 (familia 7000, transporte «gen1»).

Sin la tarjeta y sin QEMU (QEMU no emula ninguna Intel iwlwifi). Aqui:
  1. (anfitrion) compila tests/recursos/wifi_iwl7265_anfitriao.c con los MISMOS ficheros que el kernel (ASan y
     UBSan): variante por CSR_HW_REV, analisis del firmware (imagen INIT, DEF_CALIB, N_SCAN_CHANNELS, FLAGS; el de
     verdad si esta en input_share) y cada estructura que se manda al firmware con sus desplazamientos.
  2. (fuentes) apagado por omision (solo con «iwlwifi 1/2/3»), esperas con plazo, sin interrupciones, BAR0 de 8 KB,
     despacho desde wifi_iwlwifi.c, firmware con commit fijo y SHA-256, D612, docs y terceros.md.
Uso: h609_wifi_iwl7265.py [anfitriao] [fuentes]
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
    exe = os.path.join(SAIDA, "wifi_iwl7265_anfitriao")
    subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-fno-sanitize-recover=all", "-o", exe,
                    os.path.join(RAIZ, "tests", "recursos", "wifi_iwl7265_anfitriao.c")], check=True)
    r = subprocess.run([exe], capture_output=True, text=True, cwd=RAIZ)
    linhas = r.stdout.splitlines()
    for l in linhas:
        if l.startswith("FALHA") or l.startswith("VAL"):
            print("  " + l)
    oks = sum(1 for l in linhas if l.startswith("ok "))
    verificar(r.returncode == 0 and "TUDO OK" in linhas,
              f"logica de la 7265 en el anfitrion ({oks} comprobaciones, ASan/UBSan)")


def parte_fuentes():
    drv = ler("kernel/rede/wifi_iwlwifi.c")
    g1 = ler("kernel/rede/wifi_iwlwifi_gen1.inc")
    logica = ler("kernel/rede/wifi_iwlwifi_logica.h")
    wifi = ler("kernel/rede/wifi.c")
    verificar('#include "wifi_iwlwifi_gen1.inc"' in drv and "static bool gen1(void) { return inf.var.familia == IWL_FAM_7000; }" in drv,
              "wifi_iwlwifi.c incluye el transporte gen1 y lo elige por la variante (familia 7000)")
    for f in ("g1_fase_a(bin, motivo)", "g1_iniciar_b(bin, motivo)", "g1_buscar(cb, motivo)", "g1_preparar(bssid, canal, intervalo, motivo)",
              "g1_associado(aid, intervalo, pre_curto, slot_curto)", "g1_enviar(q, n, gestao, eapol)", "g1_desassociar();", "g1_parar();",
              "g1_atender_dentro();", "g1_cmd_enviar(id, dados, n, ms)"):
        verificar(f in drv, f"wifi_iwlwifi.c despacha a la 7265: {f}")
    verificar("iwl_pid_7265(d->modelo) ? IWL_REGS_7265 : IWL_REGS_BYTES" in drv and "#define IWL_REGS_7265  0x2000u" in drv,
              "la BAR0 de la 7265 se mapea con 8 KB (no se pasa de su tamaño)")
    verificar(drv.index("iwl_escolher_variante") < drv.index("g1_fase_a(bin, motivo)"),
              "la variante (CSR_HW_REV) se decide antes de tocar la 7265")
    # el apagado por omision es el de toda la familia (wifi.c, D516): nada nuevo que lo salte
    verificar('"iwlwifi "' in wifi and "if (!W->ajuste_iwlwifi)" in wifi and "iwl_iniciar(W->ajuste_iwlwifi >= 2" in wifi,
              "las Intel experimentales solo se tocan con «iwlwifi 1/2/3» en los ajustes (apagadas por omisión, D516)")
    # D612 (2026-12-08): la 7265, confirmada en el 745 G3, se enciende sola (fase C); «iwlwifi 0» la apaga; las demás, no
    verificar("bool iwl_confirmada(uint16_t modelo) { return iwl_pid_7265(modelo); }" in drv,
              "solo la 7265 es confirmada (MSI y HT de serie)")
    verificar("bool iwl_de_serie(uint16_t modelo) { return iwl_confirmada(modelo) || modelo == 0xa0f0; }" in drv,
              "de serie: las confirmadas y la AX201 8086:a0f0 del U7411 (sin MSI ni HT); las demás, experimentales")
    ai = wifi[wifi.index("static void arrancar_iwl(void)"):]
    verificar(ai.index("bool apagada = ler_detalhe_iwl(arq);") < ai.index("if (!W->ajuste_iwlwifi) {") and
              "if (apagada) W->ajuste_iwlwifi = 0;" in ai and
              "else if (iwl_de_serie(i->pci.modelo) && !W->ajuste_iwlwifi) W->ajuste_iwlwifi = 3;" in ai and '"iwlwifi 0", 9' in wifi,
              "las de serie: fase C sin «iwlwifi N»; «iwlwifi 0» la apaga")
    verificar('iwl_de_serie(i->pci.modelo) ? "" : ", experimental"' in wifi, "las de serie ya no se llaman experimentales")
    verificar("iwl_taxas_chip(&W->chip);" in wifi and "iwl_taxas_chip(c); return; }" in wifi and "if (!gen1()) return;" in drv,
              "la tasa real de la 7265 en el chip (wifi estado y registro); la AX201 sin cambios")
    verificar("iwl_iniciar" not in g1 and "pci_escreve32" not in g1, "el .inc no arranca solo ni toca el PCI")
    # esperas con plazo y sin interrupciones
    verificar("for (;;)" not in g1 and "while (1)" not in g1 and "while (true)" not in g1, "gen1: ningún bucle sin fin (todos con tope)")
    # recepción sin reentrada (revisión de D612): rx_cur avanza antes de tratar el búfer y el que lee el nivel de
    # fuera no se devuelve a la tarjeta
    rx = g1[g1.index("static void g1_rx_atender(void)"):]
    rx = rx[:rx.index("\n}\n")]
    verificar(rx.index("rx_cur = (i + 1) % G1_N;") < rx.index("g1_tratar(&p)") and "g1_rx_ocupado" in rx and
              "for (uint32_t k = 0; k < G1_N; k++)" in rx,
              "gen1: la recepción no reentra en el búfer que el nivel de fuera aún lee (fallo de la AX201 en el U7411)")
    verificar("wr(IWL_G1_FH_TCSR_CONFIG(IWL_G1_FH_CANAL_SRVC), 0);" in g1,
              "gen1: el canal de servicio 9 se pausa al parar o si un trozo de firmware no termina")
    # límites de memoria y de entrada (revisión de D612)
    verificar("dma_alocar(&d_sched, IWL_G1_N_FILAS_SCD * IWL_G1_BC_TAM)" in g1 and "#define IWL_G1_N_FILAS_SCD          31u" in logica,
              "gen1: la tabla de bytes del SCD cubre las 31 colas que puede leer")
    verificar("n < iwl_cab80211(q)) return -1;" in g1, "gen1: una trama más corta que su cabecera no se envía (sin desbordar el búfer)")
    verificar("fw.n_canais_busca > 64" in g1, "gen1: N_SCAN_CHANNELS del firmware acotado al búfer de la búsqueda")
    verificar(g1.index("IWL_CAPA_DQA)) {") < g1.index("if (!g1_dma())"), "gen1: sin DQA en el firmware no se toca la tarjeta")
    verificar("IWL_CSR_INT_MASK" not in g1, "gen1: no toca CSR_INT_MASK (sigue a 0: sin interrupciones)")
    verificar("for (uint32_t us = 0; us < 1000000; us += 10)" in g1, "gen1: cada trozo de firmware espera como mucho 1 s")
    verificar(re.search(r"esperar\(&v_alive, 1000\)", g1) and re.search(r"esperar\(&v_init, 2000\)", g1) and re.search(r"esperar\(&v_busca_fim, 15000\)", g1),
              "gen1: ALIVE 1 s, calibración 2 s y búsqueda 15 s, medidos")
    verificar("g1_parar();" in g1 and "apm_stop();" in g1 and "sw_reset();" in g1 and "IWL_G1_APMG_CLK_DIS" in g1,
              "gen1: parada como iwm_stop_device (DMA de TX y RX, reloj del DMA, apm_stop y reinicio)")
    verificar("IWL_G1_LMPM_CHICK" in g1 and "IWL_G1_SRAM_EXT_INI" in g1, "gen1: la SRAM extendida (0x40000-0x57fff) con LMPM_CHICK")
    verificar("g1_phydb" in g1 and "IWL_G1_PHY_DB" in g1 and "iwl_g1_phy_cfg_montar(b, &fw, 1)" in g1 and "iwl_g1_phy_cfg_montar(b, &fw, 0)" in g1,
              "gen1: calibración de la INIT guardada y devuelta a la imagen normal (PHY_DB)")
    verificar("IWL_G1_SCAN_LMAC" in g1 and "(1u << 1)" in logica[logica.index("iwl_g1_busca_montar"):], "gen1: la búsqueda LMAC es pasiva")
    verificar("ccmp_por_hw() (via_rt() || via_iwl() ? false" in wifi and "IWL_G1_TXC" in logica, "gen1: la tarjeta no cifra (CCMP por software)")
    # catálogo y firmware
    cat = ler("kernel/rede/wifi_pcie_logica.h")
    verificar("0x095a" in cat and "0x095b" in cat and "iwlwifi-7265D-29.ucode" in cat, "catálogo: 8086:095a y 8086:095b con su firmware")
    ftxt = ler("tools/iwlwifi_firmware.sh")
    verificar("intel/iwlwifi/iwlwifi-7265D-29.ucode|c52bcaa0595f64d5fb32b7db3dd4b832ea7bf78f1037bcafc19d9c0f5c5c617e" in ftxt and
              "intel/iwlwifi/iwlwifi-7265-17.ucode|91f699308f102a9ed90217d813bfdb355464ece958a4f8ac96bba5e9d77fe870" in ftxt,
              "el script de firmware baja 7265D-29 y 7265-17 con su SHA-256 (commit fijo)")
    verificar(not any(os.path.exists(os.path.join(RAIZ, "firmware", n)) for n in ("iwlwifi-7265D-29.ucode", "iwlwifi-7265-17.ucode")),
              "el firmware no está en el repositorio")
    r = subprocess.run(["git", "ls-files", "*.ucode"], capture_output=True, text=True, cwd=RAIZ)
    verificar(r.returncode == 0 and not r.stdout.strip(), "git no lleva ningún .ucode")
    # documentación
    dec = ler("docs/decisoes.md")
    verificar("## D612." in dec, "docs/decisoes.md: D612")
    doc = ler("docs/wifi-pcie.md")
    for t in ("7265", "8086:095a", "D612", "iwlwifi-7265D-29.ucode", "iwlwifi 1"):
        verificar(t in doc, f"docs/wifi-pcie.md menciona «{t}»")
    ter = ler("docs/terceros.md")
    verificar("iwm(4)" in ter and "D612" in ter, "docs/terceros.md: cita iwm(4) de OpenBSD (D612)")


def main():
    partes = sys.argv[1:] or ["anfitriao", "fuentes"]
    if "anfitriao" in partes:
        parte_anfitriao()
    if "fuentes" in partes:
        parte_fuentes()
    print("H609 ok")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print(f"FALHOU: {e}")
        sys.exit(1)
