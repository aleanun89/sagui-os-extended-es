#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# galeria_datos.sh - baja los iconos e ilustraciones libres de la galería de SaguiOS (D538) y los convierte a su formato.
#
# Van FUERA de git: este guion los baja con SHA-256 fijo, los convierte (tools/galeria_datos.py) y deja los .gal/.gad en
# userland/terceros/galeria/datos/ (ignorada por git). Sin ellos, la galería solo trae las formas propias (userland/apps/galeria/,
# que sí está en git). Licencias comprobadas en el propio repositorio de cada conjunto el 2026-11-28 (ver docs/terceros.md):
#   Tabler Icons 3.53.0         MIT            https://github.com/tabler/tabler-icons          (paquete npm @tabler/icons)
#   Lucide (lucide-static 1.83.0) ISC          https://github.com/lucide-icons/lucide          (lleva además código de Feather, MIT)
#   Material Symbols 0.49.0     Apache-2.0     https://github.com/marella/material-symbols     (paquete npm @material-symbols/svg-400, de Google)
#   Openclipart (selección)     CC0 1.0        https://openclipart.org  (todo su contenido es de dominio público: /faq)
# NO se incluyen las formas de draw.io (jgraph/drawio): el código es Apache-2.0, pero sus bibliotecas de formas e iconos
# (src/main/webapp/stencils y shapes) llevan una restricción de uso añadida (no pueden ir en productos de Atlassian ni de su
# mercado ni en sus derivados), que no es compatible con la GPL v3 («sin restricciones adicionales»). Las formas de diagrama
# son propias (tools/galeria_formas.py). Los iconos de la categoría «Brand» de Tabler y los logotipos de marcas se saltan.
#
#   tools/galeria_datos.sh [--forzar]
set -euo pipefail
RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
DEST="${GALERIA_DEST:-$RAIZ/userland/terceros/galeria/datos}"
LISTA="$RAIZ/tools/galeria_clipart_lista.txt"
# paquete | URL | SHA-256
PAQUETES=(
    "tabler|https://registry.npmjs.org/@tabler/icons/-/icons-3.53.0.tgz|207d929bb9337c22019073df4b997e20735a4a91fede8861af96d05ceed7b396"
    "lucide|https://registry.npmjs.org/lucide-static/-/lucide-static-1.83.0.tgz|20633f31cfc397d1751fffad4c6a4122c7f9f6d52de049082224ba1fa4721f52"
    "material|https://registry.npmjs.org/@material-symbols/svg-400/-/svg-400-0.49.0.tgz|6ff7b8727baecc57c5e0f83e969d440e8fe5dde82ac279b02c98d6c45e67d113"
)
FORZAR=0
while [ $# -gt 0 ]; do
    case "$1" in
        --forzar) FORZAR=1; shift ;;
        -h|--help|--ayuda) sed -n '2,19p' "$0"; exit 0 ;;
        *) echo "galeria_datos.sh: opción desconocida: $1" >&2; exit 2 ;;
    esac
done
if [ -f "$DEST/.preparado" ] && [ "$FORZAR" = 0 ]; then
    echo "galeria_datos.sh: ya preparado en $DEST (--forzar para rehacer)"; exit 0
fi
for h in curl sha256sum tar python3; do
    command -v "$h" >/dev/null 2>&1 || { echo "galeria_datos.sh: falta $h" >&2; exit 1; }
done
TMP="$(mktemp -d)"; trap 'rm -rf "$TMP"' EXIT
for ent in "${PAQUETES[@]}"; do
    IFS='|' read -r nom url sha <<<"$ent"
    curl -fsSL -A "SaguiOS-galeria/1.0" -o "$TMP/$nom.tgz" "$url"
    [ "$(sha256sum "$TMP/$nom.tgz" | cut -d' ' -f1)" = "$sha" ] || { echo "galeria_datos.sh: la suma de $nom no coincide (¿cambió el paquete?)" >&2; exit 1; }
    mkdir -p "$TMP/$nom"; tar xzf "$TMP/$nom.tgz" -C "$TMP/$nom"
done
# ilustraciones de Openclipart: la lista fija (id|slug|...|sha256) y cada SVG se comprueba
mkdir -p "$TMP/clipart"
while IFS='|' read -r id slug cat nombre claves sha resto; do
    case "$id" in ''|\#*) continue ;; esac
    curl -fsSL -A "SaguiOS-galeria/1.0" -o "$TMP/clipart/$id.svg" "https://openclipart.org/download/$id/$slug.svg" || { echo "galeria_datos.sh: no se pudo bajar $id" >&2; continue; }
    [ "$(sha256sum "$TMP/clipart/$id.svg" | cut -d' ' -f1)" = "$sha" ] || { echo "galeria_datos.sh: la suma de la ilustración $id no coincide; se salta" >&2; rm -f "$TMP/clipart/$id.svg"; }
    sleep 0.2
done < "$LISTA"
rm -rf "$DEST"; mkdir -p "$DEST"
python3 -I "$RAIZ/tools/galeria_datos.py" "$DEST" --tabler "$TMP/tabler/package" --lucide "$TMP/lucide/package" --material "$TMP/material/package" \
    --clipart "$TMP/clipart" --lista "$LISTA"
date +%Y-%m-%d > "$DEST/.preparado"
echo "galeria_datos.sh: listo en $DEST ($(du -sh "$DEST" | cut -f1))"
