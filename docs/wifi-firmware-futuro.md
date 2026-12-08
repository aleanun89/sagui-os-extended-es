# Firmware de futuro (D605)

`tools/firmware_futuro.sh` deja en `input_share/firmware/futuro/` el firmware de chips Wi-Fi y tarjetas que **todavía
no tienen driver** en SaguiOS, para que el día que lo tengan el firmware ya esté en las imágenes privadas. Viene de
linux-firmware (commit y SHA-256 fijos), solo lo que `WHENCE` marca como redistribuible, y el Makefile lo vuelca en
`/lib/firmware` con la misma ruta que en linux-firmware. **Nunca entra en las imágenes públicas** (con `INPUT_SHARE=` no
hay nada que volcar). Lo comprueba `tests/h605_firmware.py` (fuentes e imagen). Filas de licencia: `docs/terceros.md`.

| Chip (pincho o tarjeta) | Ficheros en /lib/firmware | Licencia (linux-firmware) | Driver que lo usaría |
| --- | --- | --- | --- |
| MediaTek **MT7601U** (USB, 150 Mbit/s, muy común) | `mediatek/mt7601u.bin` | `LICENCE.ralink_a_mediatek_company_firmware` | mt7601u de Linux; por escribir (referencia: urtwn/run de OpenBSD, `run(4)` lo trae) |
| MediaTek **MT7612U** (USB, 802.11ac) | `mediatek/mt7662u.bin`, `mt7662u_rom_patch.bin` | `LICENCE.mediatek` | mt76x2u de Linux; por escribir |
| MediaTek **MT7921** (M.2/USB, Wi-Fi 6) | `mediatek/WIFI_RAM_CODE_MT7961_1.bin`, `WIFI_MT7961_patch_mcu_1_2_hdr.bin` | `LICENCE.mediatek` | mt7921 de Linux; por escribir (el Bluetooth BT_RAM_CODE no se incluye) |
| Atheros **AR9271** (USB, ath9k_htc) | `ath9k_htc/htc_9271-1.4.0.fw` | `LICENCE.open-ath9k-htc-firmware` (libre) | ath9k_htc: se parte del athn(4) de OpenBSD (`athn` ya existe para AR9485/AR5008) y `athn_usb(4)` |
| Atheros **AR7010** (USB, ath9k_htc) | `ath9k_htc/htc_7010-1.4.0.fw` | `LICENCE.open-ath9k-htc-firmware` (libre) | el mismo |
| Realtek **RTL8192EU** (USB, 2T2R) | `rtlwifi/rtl8192eu_nic.bin` | `LICENCE.rtlwifi_firmware.txt` | rtl8xxxu de Linux; variante de `kernel/rede/rtl8188eu.c` |
| Realtek **RTL8188FU** (USB) | `rtlwifi/rtl8188fufw.bin` | `LICENCE.rtlwifi_firmware.txt` | rtl8xxxu; variante de `rtl8188eu.c` |
| Realtek **RTL8723BU** (USB, con Bluetooth) | `rtlwifi/rtl8723bu_nic.bin` | `LICENCE.rtlwifi_firmware.txt` | rtl8xxxu |
| Realtek **RTL8821AU / RTL8812AU** (USB, 802.11ac) | `rtw88/rtw8821a_fw.bin`, `rtw88/rtw8812a_fw.bin` | `LICENCE.rtlwifi_firmware.txt` | rtw88 de Linux (USB desde 6.13) |
| Realtek **RTL8822BU / RTL8821CU** (USB, 802.11ac) | `rtw88/rtw8822b_fw.bin`, `rtw88/rtw8821c_fw.bin` | `LICENCE.rtlwifi_firmware.txt` | rtw88 |
| Intel **AX200** (M.2 PCIe) | `iwlwifi/iwlwifi-cc-a0-77.ucode` (sin PNVM) | `LICENCE.iwlwifi_firmware` | ampliación de `wifi_iwlwifi.c` (familia cc) |
| Intel **AX211 / familia So** (Alder Lake) | `iwlwifi/iwlwifi-so-a0-gf-a0-77.ucode`, `iwlwifi-so-a0-gf-a0.pnvm` | `LICENCE.iwlwifi_firmware` | ampliación de `wifi_iwlwifi.c` (familia So) |

El PNVM del AX210 (`iwlwifi-ty-a0-gf-a0.pnvm`) ya lo baja `tools/iwlwifi_firmware.sh`.

Quedan fuera por no ser redistribuibles o no existir en linux-firmware: los parches `.hcd` de Broadcom (D411), y los
`rtl_bt/rtl8723b_config.bin`, `rtl8723d_config.bin` y `rtl8821a_config.bin`, que en linux-firmware son enlaces a otros
ficheros (`rtl8723bs_config.bin`, `rtl8821c_config.bin`): el driver Bluetooth sigue con la ROM si faltan. La lista blanca
está en `tests/h605_firmware.py`.
