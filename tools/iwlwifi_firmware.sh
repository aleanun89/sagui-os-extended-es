#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# iwlwifi_firmware.sh - baja y comprueba el firmware de las Intel iwlwifi (AX201 y familia, D516; 7265, D612).
#
# Viene de linux-firmware con COMMIT FIJO y SHA-256 comprobado. No va en git: se deja en
# $INPUT_SHARE/firmware/iwlwifi/ (por omision input_share/ de esta copia), y el Makefile lo mete en
# /lib/firmware/iwlwifi solo en las imagenes con INPUT_SHARE (D516). La licencia (LICENCE.iwlwifi_firmware,
# en LICENSES/ de linux-firmware) se baja y se comprueba igual, y va al lado del firmware.
# API 77, la misma que usa iwx(4) de OpenBSD (la secuencia del driver sale de ahi).
#
#   tools/iwlwifi_firmware.sh [--comprobar]
set -euo pipefail

COMMIT=66a9a75560fcb9fa1db6615e7ea3922ce0dbefea
BASE="https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/plain"
RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
DESTINO="${INPUT_SHARE:-$RAIZ/input_share}/firmware/iwlwifi"
DESTINO_BT="${INPUT_SHARE:-$RAIZ/input_share}/firmware/intel"

# ruta en linux-firmware|SHA-256
LISTA="
intel/iwlwifi/iwlwifi-QuZ-a0-hr-b0-77.ucode|8f1b9bb98739a402d8414b7855b2c42256550ede329d06947d0f431f538dde77
intel/iwlwifi/iwlwifi-Qu-c0-hr-b0-77.ucode|71bfd1f64299dcc32a6b3ff068a3b7c189f56a78d9d90add4b79cd463506700e
intel/iwlwifi/iwlwifi-Qu-b0-hr-b0-77.ucode|5e53c77a19f0cfabe039541bad814f90f47a6fec75ca6e3274610167c25897de
intel/iwlwifi/iwlwifi-ty-a0-gf-a0-77.ucode|fd8977dbfacfe50b8a6601479aa9ffd21d01e274e4a9efd13935dd9d667fd45b
intel/iwlwifi/iwlwifi-7265D-29.ucode|c52bcaa0595f64d5fb32b7db3dd4b832ea7bf78f1037bcafc19d9c0f5c5c617e
intel/iwlwifi/iwlwifi-7265-17.ucode|91f699308f102a9ed90217d813bfdb355464ece958a4f8ac96bba5e9d77fe870
intel/iwlwifi/iwlwifi-ty-a0-gf-a0.pnvm|9ec7f36114c68d518f6c34212c3e7959ff60be0d1fae8e774a70cf6d9b7159fd
LICENSES/LICENCE.iwlwifi_firmware|16d5040c7cf851fc693b7542e20870935b99802533ea1bfd231c377a2305e5c5
intel/ibt-19-0-4.sfi|2e6a2027b9eeb3aa94255f10752bb828077739104b8be6769c7500322edddfd6
intel/ibt-19-0-4.ddc|fe272982577efdc289cfe3e8bedafca607c0b7d6c9df1aab1880e22ef930d077
intel/ibt-0041-0041.sfi|568943aa48fbcbfb9018acdc5d95e7680f23db99157d03a1accc7ec2aea44c96
intel/ibt-0041-0041.ddc|fe272982577efdc289cfe3e8bedafca607c0b7d6c9df1aab1880e22ef930d077
LICENSES/LICENCE.ibt_firmware|5181b0b51efc79d5acb2c9bb92042878fdbad97a92114d4ab5e32e2b5b52fce4
"

# Bluetooth de las mismas tarjetas (D516): los ibt-* y su licencia van a firmware/intel (en la imagen,
# /lib/firmware/intel, donde los busca kernel/bluetooth/bt_intel.c); el resto, a firmware/iwlwifi.
# En linux-firmware todos los ibt-19-* (AX201) son enlaces a ibt-19-0-4; el driver usa ese si falta el exacto.
destino_de() {
    case "$1" in
        intel/ibt-*|*LICENCE.ibt_firmware) echo "$DESTINO_BT" ;;
        *) echo "$DESTINO" ;;
    esac
}

comprobar() {
    local f="$1" esperado="$2" real
    [ -f "$f" ] || { echo "iwlwifi_firmware.sh: falta $f" >&2; return 1; }
    real="$(sha256sum "$f" | cut -d' ' -f1)"
    [ "$real" = "$esperado" ] || { echo "iwlwifi_firmware.sh: SHA-256 de $f no cuadra ($real)" >&2; return 1; }
}

if [ "${1:-}" = "--comprobar" ]; then
    while IFS='|' read -r nombre sha; do
        [ -n "$nombre" ] || continue
        comprobar "$(destino_de "$nombre")/$(basename "$nombre")" "$sha"
    done <<< "$LISTA"
    echo "iwlwifi_firmware.sh: firmware correcto en $DESTINO (commit $COMMIT)"
    exit 0
fi

mkdir -p "$DESTINO" "$DESTINO_BT"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
while IFS='|' read -r nombre sha; do
    [ -n "$nombre" ] || continue
    curl -sfL -o "$tmp/f" "$BASE/$nombre?h=$COMMIT"
    comprobar "$tmp/f" "$sha"
    cp "$tmp/f" "$(destino_de "$nombre")/$(basename "$nombre")"
done <<< "$LISTA"
echo "iwlwifi_firmware.sh: firmware de linux-firmware $COMMIT en $DESTINO"
