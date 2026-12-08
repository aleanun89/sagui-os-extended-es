#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# firmware_amdgpu.sh - baja y comprueba el microcódigo del SDMA de las Radeon GCN 1.1-1.2 (D608) para el 2D por
# la GPU: Bonaire, Hawaii, Kaveri, Kabini y Mullins (SDMA v2, 4456 bytes, los cinco iguales) y Tonga, Fiji,
# Carrizo y Stoney (SDMA v3, unos 10,6 KB). De Carrizo va también el del SDMA 1 (los mismos bytes; para la r3) y,
# para el 3D de la r3c (D618), el del CP (PFP, ME, CE) y el del RLC.
#
# Los archivos son de AMD y vienen de linux-firmware (carpeta amdgpu): se pueden redistribuir sin cambios, solo en
# binario (LICENSE.amdgpu), pero no son libres. Van en git, en firmware/amdgpu/, con su licencia al lado (D073
# punto 5, D284, D608), para que la imagen se construya sin red; este guion sirve para rehacerlos o comprobarlos
# desde la etiqueta fija de linux-firmware, con su SHA-256. `make SEM_FIRMWARE=1` no los mete en la imagen y el 2D
# de esas tarjetas dice que falta el microcódigo. El kernel comprueba además tamaño y CRC-32 (gcn_sdma.c).
#
#   tools/firmware_amdgpu.sh [--comprobar]
#
#   --comprobar  solo comprueba los SHA-256 de lo que hay en firmware/amdgpu/
set -euo pipefail

ETIQUETA=20241110
BASE="https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/plain"
RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
DEST="$RAIZ/firmware/amdgpu"

# archivo de destino, ruta en linux-firmware, SHA-256
LISTA="
carrizo_sdma.bin amdgpu/carrizo_sdma.bin c8d3eadacddbaf54557690610dcedefb0445eadd3b6e8dbd3cb67602e90110ac
carrizo_sdma1.bin amdgpu/carrizo_sdma1.bin c8d3eadacddbaf54557690610dcedefb0445eadd3b6e8dbd3cb67602e90110ac
stoney_sdma.bin amdgpu/stoney_sdma.bin c23d03726ffdfb1fe253cfbfe36ab82ce5e69bede0d6c4157de71edb967a5fbb
tonga_sdma.bin amdgpu/tonga_sdma.bin 6f5c9c79bdfd263dc95e83cdccc6ff0e262b7d0f08ef02cff8e8f43aa0f0384d
fiji_sdma.bin amdgpu/fiji_sdma.bin b5cf6b3a3b7e6839a68a92ac8651d53d0ae41e1caee28c68155b2d7865f1cf4c
bonaire_sdma.bin amdgpu/bonaire_sdma.bin 638602157d38a25e584e81710c9c3a36731c52599d92e010b77dd53890dc662a
hawaii_sdma.bin amdgpu/hawaii_sdma.bin 638602157d38a25e584e81710c9c3a36731c52599d92e010b77dd53890dc662a
kaveri_sdma.bin amdgpu/kaveri_sdma.bin 638602157d38a25e584e81710c9c3a36731c52599d92e010b77dd53890dc662a
kabini_sdma.bin amdgpu/kabini_sdma.bin 638602157d38a25e584e81710c9c3a36731c52599d92e010b77dd53890dc662a
mullins_sdma.bin amdgpu/mullins_sdma.bin 638602157d38a25e584e81710c9c3a36731c52599d92e010b77dd53890dc662a
carrizo_pfp.bin amdgpu/carrizo_pfp.bin 1b49b4f0bc61c12901e4d5d09fa63c4a7b27a8474ce6424da99e80f581e9783a
carrizo_me.bin amdgpu/carrizo_me.bin adb926ea4fc46a329d198ea690d8d5e98eb55d7511985561047566b6f80d7a9e
carrizo_ce.bin amdgpu/carrizo_ce.bin 332db9aa5d5cd3c20c464036713d68fc7ed0a4d57fad0db5f8c0843c10398e99
carrizo_rlc.bin amdgpu/carrizo_rlc.bin 873b4de251ed22f3d106f23aad3588be53afd44bde658422208327be88439a0d
LICENSE.amdgpu.txt LICENSE.amdgpu 572872598565dc3513470de971a32bf9db301f47afeef3636345eadae33b2eee
"

comprobar() {
    local f="$1" esperado="$2"
    [ -f "$f" ] || { echo "firmware_amdgpu.sh: falta $f" >&2; return 1; }
    local real
    real="$(sha256sum "$f" | cut -d' ' -f1)"
    if [ "$real" != "$esperado" ]; then
        echo "firmware_amdgpu.sh: SHA-256 de $f no cuadra ($real)" >&2
        return 1
    fi
}

if [ "${1:-}" = "--comprobar" ]; then
    echo "$LISTA" | while read -r nome ruta sha; do
        [ -n "$nome" ] || continue
        comprobar "$DEST/$nome" "$sha"
    done
    echo "firmware_amdgpu.sh: microcódigo del SDMA, del CP y del RLC y licencia correctos"
    exit 0
fi

mkdir -p "$DEST"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"' EXIT
echo "$LISTA" | while read -r nome ruta sha; do
    [ -n "$nome" ] || continue
    curl -sfL -o "$tmp/$nome" "$BASE/$ruta?h=$ETIQUETA"
    comprobar "$tmp/$nome" "$sha"
    cp "$tmp/$nome" "$DEST/"
done
echo "firmware_amdgpu.sh: microcódigo de linux-firmware $ETIQUETA en $DEST"
