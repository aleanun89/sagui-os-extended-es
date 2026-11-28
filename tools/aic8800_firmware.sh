#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# aic8800_firmware.sh - baja y comprueba el firmware del pincho Wi-Fi 6 + Bluetooth Aicsemi
# AIC8800D80 («88M80», D499) SOLO para las imágenes privadas.
#
# El firmware de Aicsemi no está en linux-firmware y su licencia de redistribución no está
# aclarada (el driver lleva «GPL-2» en debian/copyright de radxa-pkg/aic8800, pero los .bin
# no tienen fuente ni licencia propia; en netdev, 2025-12, los que preparan el driver para
# Linux dicen que aún no está claro). Por eso NO va en git ni en las imágenes públicas
# (D499): este guion lo deja en input_share/firmware/aic8800D80/, que está fuera de git, y
# el Makefile lo copia a /lib/firmware/aic8800D80/ solo cuando hay INPUT_SHARE (privadas).
#
# Origen: github.com/radxa-pkg/aic8800, commit fijo, con el SHA-256 de cada fichero.
#
#   tools/aic8800_firmware.sh [--comprobar] [DESTINO]
set -euo pipefail

COMMIT=5562c254b0231be34588dc608ec28c4f1d613285
BASE="https://raw.githubusercontent.com/radxa-pkg/aic8800/$COMMIT/src/USB/driver_fw/fw/aic8800D80"
RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
COMPROBAR=0
if [ "${1:-}" = "--comprobar" ]; then COMPROBAR=1; shift; fi
DEST="${1:-$RAIZ/input_share/firmware/aic8800D80}"

# Lo que carga kernel/rede/aic8800_logica.h (revisiones U02/U03; la variante H usa el _h_).
TABLA="
    9decb77435b7e9713e33e32da483d683b7329ed93b672b2d1b134031d7da5f67  fw_patch_table_8800d80_u02.bin
    a526cbd02fcdc495f049f3ad6b5933cb08cd984b16790c716a060d582fee1a56  fw_adid_8800d80_u02.bin
    f0e2f5bbc17bc327ca7f1574ff55370dfd863d931514347bb4abc18a74f6218f  fw_patch_8800d80_u02.bin
    ca738f5ea5aca6021c4f48b60ff35e835dfdaf072a8490e3ba8ba0a42440e3e5  fw_patch_8800d80_u02_ext0.bin
    23f2bed2ac0e8f7bda8f36df7defd30d9b928c97867f6f0f01f28d89dd78d670  fmacfw_8800d80_u02.bin
    c5c8c774dfae93aed71f8da7489e35159192135e4929591ea8a945b76deba6bd  fmacfw_8800d80_h_u02.bin
"

comprobar() {
    local f="$1" esperado="$2" real
    [ -f "$DEST/$f" ] || { echo "aic8800_firmware.sh: falta $DEST/$f" >&2; return 1; }
    real="$(sha256sum "$DEST/$f" | cut -d' ' -f1)"
    [ "$real" = "$esperado" ] || { echo "aic8800_firmware.sh: SHA-256 de $f no cuadra ($real)" >&2; return 1; }
}

if [ "$COMPROBAR" = 1 ]; then
    mal=0
    while read -r h f; do
        [ -n "$h" ] || continue
        comprobar "$f" "$h" || mal=1
    done <<< "$TABLA"
    [ "$mal" = 0 ] || exit 1
    echo "aic8800_firmware.sh: firmware del AIC8800 correcto en $DEST"
    exit 0
fi

tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
while read -r h f; do
    [ -n "$h" ] || continue
    curl -sfL -o "$tmp/$f" "$BASE/$f"
    real="$(sha256sum "$tmp/$f" | cut -d' ' -f1)"
    [ "$real" = "$h" ] || { echo "aic8800_firmware.sh: SHA-256 de $f no cuadra ($real)" >&2; exit 1; }
done <<< "$TABLA"
mkdir -p "$DEST"
while read -r h f; do
    [ -n "$h" ] || continue
    cp "$tmp/$f" "$DEST/$f"
done <<< "$TABLA"
cat > "$DEST/LEEME.txt" <<EOF
Firmware del Aicsemi AIC8800D80 (D499), de github.com/radxa-pkg/aic8800 (commit $COMMIT).
Licencia de redistribución SIN ACLARAR: solo para uso propio (imágenes privadas). No subir a git
ni a las imágenes públicas.
EOF
echo "aic8800_firmware.sh: firmware del AIC8800 en $DEST (solo imágenes privadas, D499)"
