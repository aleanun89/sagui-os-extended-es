#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# tunel_clave_prohibida.sh: la clave PRIVADA del túnel «llamar a casa» (D603) solo va en las imágenes de
# depuración privadas (make debug_variantes DEBUG_TUNEL_CLAVE=...). Nunca a git, al repositorio público ni a
# una imagen normal.
#
#   tools/tunel_clave_prohibida.sh --indice        lo que está en el índice de git (lo llama el gancho pre-commit)
#   tools/tunel_clave_prohibida.sh --arbol DIR     un árbol (tools/publicar.sh, las pruebas)
#   tools/tunel_clave_prohibida.sh --imagen IMG    una imagen (.img, .img.xz, .vdi, .iso)
# Sale con 1 si encuentra algo. Criterios: ficheros llamados tunel_ed25519* o saguios_tunel*; ficheros que
# empiezan como una clave privada de OpenSSH en una ruta con «tunel»; la marca TUNEL-DEPURACION-D603-NO-DISTRIBUIR (la lleva el tunel.conf
# de las imágenes de depuración) fuera de los guiones que la escriben o la buscan; y, en una imagen, esa marca o
# la de depuración de D418.
set -u
RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
MARCA="TUNEL-DEPURACION-D603-NO-DISTRIBUIR"
PAT_NOMBRE='(^|/)(tunel_ed25519[^/]*|saguios_tunel[^/]*)$'
# los que escriben o buscan la marca (no la llevan como dato)
PERMITIDOS='^(tools/debug_conf\.py|tools/publicar\.sh|tools/tunel_clave_prohibida\.sh|tests/h603_[^/]*\.py|docs/[^/]*\.md)$'

malos=""
mirar_contenido() {   # $1 = ruta relativa, $2 = fichero
    case "$1" in *.png|*.jpg|*.gif|*.img|*.xz|*.o|*.a) return;; esac
    if grep -a -q -F "$MARCA" "$2" 2>/dev/null && ! echo "$1" | grep -q -E "$PERMITIDOS"; then
        malos="$malos"$'\n'"$1 (marca de imagen de depuración del túnel)"
    fi
    if echo "$1" | grep -qi tunel && head -c 35 "$2" 2>/dev/null | grep -a -q -F -- "-----BEGIN OPENSSH PRIVATE"" KEY-----"; then
        malos="$malos"$'\n'"$1 (clave privada de OpenSSH)"
    fi
}
case "${1:-}" in
    --indice)
        lista="$(git -C "$RAIZ" diff --cached --name-only --diff-filter=AM)"
        malos="$(echo "$lista" | grep -E "$PAT_NOMBRE" || true)"
        while IFS= read -r f; do
            [ -n "$f" ] && [ -f "$RAIZ/$f" ] && mirar_contenido "$f" "$RAIZ/$f"
        done <<< "$lista" ;;
    --arbol)
        d="${2:?uso: --arbol DIR}"
        malos="$(cd "$d" && find . -path ./.git -prune -o -path ./build -prune -o -type f -print | sed 's#^\./##' | grep -E "$PAT_NOMBRE" || true)"
        while IFS= read -r f; do
            [ -n "$f" ] && mirar_contenido "$f" "$d/$f"
        done < <(cd "$d" && find . -path ./.git -prune -o -path ./build -prune -o -type f -size -2M -print | sed 's#^\./##' |
                 { grep -v -E '(^|/)(terceros|micropython)/' || true; }) ;;
    --imagen)
        im="${2:?uso: --imagen IMG}"
        case "$im" in
            *.xz) xz -dc "$im" 2>/dev/null | grep -a -q -F -e "$MARCA" -e "IMAGEN-DE-DEPURACION-D418-NO-DISTRIBUIR" && malos="$im" ;;
            *) grep -a -q -F -e "$MARCA" -e "IMAGEN-DE-DEPURACION-D418-NO-DISTRIBUIR" "$im" && malos="$im" ;;
        esac ;;
    *) sed -n 2,14p "${BASH_SOURCE[0]}" | sed 's/^# \{0,1\}//'; exit 2 ;;
esac
malos="$(echo "$malos" | sed '/^$/d')"
if [ -n "$malos" ]; then
    echo "CLAVE O CONFIGURACIÓN DEL TÚNEL DE DEPURACIÓN (D603) DONDE NO PUEDE IR:" >&2
    echo "$malos" | head -20 | sed 's/^/  /' >&2
    exit 1
fi
exit 0
