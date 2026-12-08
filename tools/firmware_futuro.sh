#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# firmware_futuro.sh - baja y comprueba firmware de chips que AUN NO tienen driver en SaguiOS (D605), para que el
# día que lo tengan el firmware ya esté en las imágenes privadas.
#
# Viene de linux-firmware con COMMIT FIJO y SHA-256 comprobado (como tools/iwlwifi_firmware.sh). No va en git: se deja
# en $INPUT_SHARE/firmware/futuro/ (por omisión input_share/ de esta copia) con la misma ruta que en linux-firmware,
# y el Makefile lo vuelca en /lib/firmware solo en las imágenes con INPUT_SHARE (nunca en las públicas). Las licencias
# (LICENSES/ de linux-firmware) van en futuro/LICENCE.* al lado. Solo lo REDISTRIBUIBLE según WHENCE. Lo de Intel
# (iwlwifi) va a firmware/iwlwifi, donde ya lo busca el driver y lo recoge el Makefile.
# Qué es cada uno y qué driver lo usaría: docs/wifi-firmware-futuro.md.
#
#   tools/firmware_futuro.sh [--comprobar]
set -euo pipefail

COMMIT=66a9a75560fcb9fa1db6615e7ea3922ce0dbefea
BASE="https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/plain"
RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
FW="${INPUT_SHARE:-$RAIZ/input_share}/firmware"

# ruta en linux-firmware|SHA-256|destino dentro de input_share/firmware
LISTA="
mediatek/mt7601u.bin|4511b1d840e22aea2bf5fdca419c91c0d94cbfb291b9ac4f8be6d9100d1a7046|futuro/mediatek/mt7601u.bin
mediatek/mt7662u.bin|527dc38380b698330a6f5300bfd70278c45c0b6c60596e6ef6ac9828a84628fb|futuro/mediatek/mt7662u.bin
mediatek/mt7662u_rom_patch.bin|3c358bb8feebfa124e809891a9d8efc27c69efa8a3169f3061f625f6b25d2870|futuro/mediatek/mt7662u_rom_patch.bin
mediatek/WIFI_RAM_CODE_MT7961_1.bin|b94217a951518a9c14095765f367bc5dd7698f2dc033941d6f18fc2ebd6a2ab9|futuro/mediatek/WIFI_RAM_CODE_MT7961_1.bin
mediatek/WIFI_MT7961_patch_mcu_1_2_hdr.bin|a276c06c2b772adb50b86639d33c82824ff4c21d617feb78caea74c040b873f6|futuro/mediatek/WIFI_MT7961_patch_mcu_1_2_hdr.bin
ath9k_htc/htc_9271-1.4.0.fw|78f7d592a95b419a02fde7440f30c606fc31a871cf0ce150ced40d4857173eb0|futuro/ath9k_htc/htc_9271-1.4.0.fw
ath9k_htc/htc_7010-1.4.0.fw|737850aaf66ca13f82e0f5ca5e758f606f840c2f23c291350ab916bbf88e6f75|futuro/ath9k_htc/htc_7010-1.4.0.fw
rtlwifi/rtl8192eu_nic.bin|b15bc955fba2fc3abc093affe62c9f7284a0b84d4f13f8ce55366488dc9aad8b|futuro/rtlwifi/rtl8192eu_nic.bin
rtlwifi/rtl8188fufw.bin|e6189d6d7032b83f0ed4284629c43db66262449a866f33fd329e611239f62e1f|futuro/rtlwifi/rtl8188fufw.bin
rtlwifi/rtl8723bu_nic.bin|a52b5a7be4841b4b2839eddf5122b3300a3610866abe4bb3c3c9e444c8ab7969|futuro/rtlwifi/rtl8723bu_nic.bin
rtw88/rtw8821a_fw.bin|4693ece655044d96f81bd3f3e8db14dc352b493219c4fd0a75788a6fbd9eac3c|futuro/rtw88/rtw8821a_fw.bin
rtw88/rtw8812a_fw.bin|abdcca4e8bf76ebfba23d433de310ffefebd0ff9d01990639d4cd9602b32b71a|futuro/rtw88/rtw8812a_fw.bin
rtw88/rtw8822b_fw.bin|a72da690597bfa99d8eb6fc2ab090d18d8ad92ac2befd35db1c9e3662d8d8418|futuro/rtw88/rtw8822b_fw.bin
rtw88/rtw8821c_fw.bin|2ef409bc418549fcf294061dd0cae1fc22fd9da79b60524950b25de18732f3f0|futuro/rtw88/rtw8821c_fw.bin
intel/iwlwifi/iwlwifi-cc-a0-77.ucode|19db22bb74427b2be3490ea3dcd19f1a4f1821233c9bfdec822be5a10cf8d335|iwlwifi/iwlwifi-cc-a0-77.ucode
intel/iwlwifi/iwlwifi-so-a0-gf-a0-77.ucode|87590ea9535a8939fddb296bc7622f3a900f28f47b45cb4e435a2a1d5f496ccd|iwlwifi/iwlwifi-so-a0-gf-a0-77.ucode
intel/iwlwifi/iwlwifi-so-a0-gf-a0.pnvm|1597d11ad821a8e0c313c8bcac6201522407b10f60c78740bc057fac7f148d62|iwlwifi/iwlwifi-so-a0-gf-a0.pnvm
LICENSES/LICENCE.rtlwifi_firmware.txt|a61351665b4f264f6c631364f85b907d8f8f41f8b369533ef4021765f9f3b62e|futuro/LICENCE.rtlwifi_firmware.txt
LICENSES/LICENCE.ralink_a_mediatek_company_firmware|8568352b57f3574f9d5b2753cdb7c6e5eb2b79e82fbb9c9ba6566947467ef508|futuro/LICENCE.ralink_a_mediatek_company_firmware
LICENSES/LICENCE.mediatek|a90d3f66704d85889945fec5525ea77622549da83aced1aac99828383f8f1805|futuro/LICENCE.mediatek
LICENSES/LICENCE.open-ath9k-htc-firmware|83870e84c54aa76be973a78387b342c80ef0908b8cb82edde6d54c511b18c16c|futuro/LICENCE.open-ath9k-htc-firmware
"

comprobar() {
    local f="$1" esperado="$2" real
    [ -f "$f" ] || { echo "firmware_futuro.sh: falta $f" >&2; return 1; }
    real="$(sha256sum "$f" | cut -d' ' -f1)"
    [ "$real" = "$esperado" ] || { echo "firmware_futuro.sh: SHA-256 de $f no cuadra ($real)" >&2; return 1; }
}

if [ "${1:-}" = "--comprobar" ]; then
    while IFS='|' read -r nombre sha destino; do
        [ -n "$nombre" ] || continue
        comprobar "$FW/$destino" "$sha"
    done <<< "$LISTA"
    echo "firmware_futuro.sh: firmware correcto en $FW (commit $COMMIT)"
    exit 0
fi

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
while IFS='|' read -r nombre sha destino; do
    [ -n "$nombre" ] || continue
    curl -sfL -o "$tmp/f" "$BASE/$nombre?h=$COMMIT"
    comprobar "$tmp/f" "$sha"
    mkdir -p "$(dirname "$FW/$destino")"
    cp "$tmp/f" "$FW/$destino"
done <<< "$LISTA"
echo "firmware_futuro.sh: firmware de linux-firmware $COMMIT en $FW"
