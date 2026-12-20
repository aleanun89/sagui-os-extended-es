#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# openrct2_datos.sh - saca los datos de RollerCoaster Tycoon 2 de su CD para OpenRCT2 (D671).
#
# Los datos de RCT2 (Chris Sawyer / Atari) NO son libres: NUNCA van a git, ni a las imágenes públicas, ni a
# las Releases, ni a capturas que se commiteen. Solo a input_share/ (privado, fuera de git) y, de ahí, a las
# imágenes privadas en /jogos/RCT2, como los de AoEN o Tzar. En las imágenes públicas, cada cual pone su copia
# (rootfs/ayuda/openrct2.txt).
#
# Del CD (una ISO; por defecto la del «Triple Thrill Pack» de input_share/) se copian, sin montar la imagen
# (tools/iso9660_extraer.py), data1.hdr y los .cab de InstallShield, y unshield (https://github.com/twogood/unshield,
# MIT; se compila la primera vez en ~/.local/saguitools/unshield) los descomprime. Queda la instalación de RCT2
# con las carpetas que busca OpenRCT2 (Data, ObjData, Scenarios, Tracks...) en DESTINO (por defecto
# input_share/games/RCT2), más los dos escenarios de Six Flags que el CD trae sueltos.
#
#   tools/openrct2_datos.sh [--iso FICHERO] [--destino CARPETA] [--forzar]
set -euo pipefail

RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
PRINCIPAL="$(cd "$RAIZ" && git worktree list --porcelain 2>/dev/null | sed -n '1s/^worktree //p')"
[ -n "$PRINCIPAL" ] || PRINCIPAL="$RAIZ"
ISO="$PRINCIPAL/input_share/RollerCoaster Tycoon 2 Triple Thrill Pack.iso"
DESTINO="$PRINCIPAL/input_share/games/RCT2"
FORZAR=0
while [ $# -gt 0 ]; do
    case "$1" in
        --iso) ISO="$2"; shift 2 ;;
        --destino) DESTINO="$2"; shift 2 ;;
        --forzar) FORZAR=1; shift ;;
        -h|--help|--ayuda) sed -n '2,17p' "$0"; exit 0 ;;
        *) echo "openrct2_datos.sh: opción desconocida: $1" >&2; exit 2 ;;
    esac
done

if [ -f "$DESTINO/Data/g1.dat" ] && [ "$FORZAR" = 0 ]; then
    echo "openrct2_datos.sh: ya están en $DESTINO (--forzar para rehacer)"
    exit 0
fi
[ -f "$ISO" ] || { echo "openrct2_datos.sh: no está la ISO: $ISO" >&2; exit 1; }

# unshield 1.6.2 (MIT), compilado en el PC.
US_VER=1.6.2
US_SHA256=a937ef596ad94d16e7ed2c8553ad7be305798dcdcfd65ae60210b1e54ab51a2f
US_DIR="$HOME/.local/saguitools/unshield"
UNSHIELD="$US_DIR/bin/unshield"
if [ ! -x "$UNSHIELD" ]; then
    for h in cmake make gcc curl sha256sum tar; do
        command -v "$h" >/dev/null 2>&1 || { echo "openrct2_datos.sh: falta $h" >&2; exit 1; }
    done
    DESC="$HOME/.local/saguitools/descargas"
    mkdir -p "$DESC"
    TB="$DESC/unshield-$US_VER.tar.gz"
    [ -f "$TB" ] || curl -fsSL -o "$TB" "https://github.com/twogood/unshield/archive/refs/tags/$US_VER.tar.gz"
    echo "$US_SHA256  $TB" | sha256sum -c --quiet - || { echo "openrct2_datos.sh: el SHA-256 de $TB no es el esperado" >&2; exit 1; }
    T="$(mktemp -d)"
    tar xzf "$TB" -C "$T"
    ( cd "$T/unshield-$US_VER" && mkdir obra && cd obra \
      && env -u CPATH cmake .. -DCMAKE_INSTALL_PREFIX="$US_DIR" -DBUILD_SHARED_LIBS=OFF -DCMAKE_BUILD_TYPE=Release >/dev/null \
      && make -j2 >/dev/null && make install >/dev/null )
    rm -rf "$T"
fi

T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
python3 -I "$RAIZ/tools/iso9660_extraer.py" "$ISO" extraer "$T/cd" data1.hdr data1.cab data2.cab Scenarios
mkdir -p "$T/inst"
"$UNSHIELD" -d "$T/inst" x "$T/cd/data1.hdr" > "$T/unshield.log"
tail -1 "$T/unshield.log"

# unshield deja una carpeta por grupo de ficheros del instalador. OpenRCT2 quiere las de dentro (Data, ObjData...),
# juntas, en la raíz de la instalación: se juntan sin pisar nada que ya esté.
rm -rf "$T/rct2" && mkdir -p "$T/rct2"
find "$T/inst" -mindepth 1 -maxdepth 1 -type d | sort | while read -r g; do
    cp -rn "$g"/. "$T/rct2/" 2>/dev/null || true
done
# Lo suelto de la raíz es del instalador (DLL de InstallShield, .NET, iconos): fuera, salvo la licencia del juego.
find "$T/rct2" -mindepth 1 -maxdepth 1 -type f ! -iname license.txt -delete
mkdir -p "$T/rct2/Scenarios"
cp -n "$T/cd/Scenarios/"*.SC6 "$T/rct2/Scenarios/" 2>/dev/null || true
if [ ! -f "$T/rct2/Data/g1.dat" ]; then
    echo "openrct2_datos.sh: no salió Data/g1.dat; mire $T/inst (grupos: $(ls "$T/inst" | tr '\n' ' '))" >&2
    trap - EXIT
    exit 1
fi
rm -rf "$DESTINO"
mkdir -p "$(dirname "$DESTINO")"
mv "$T/rct2" "$DESTINO"
echo "openrct2_datos.sh: RCT2 en $DESTINO ($(du -sh "$DESTINO" | cut -f1); $(ls "$DESTINO/Scenarios" | wc -l) escenarios)"
