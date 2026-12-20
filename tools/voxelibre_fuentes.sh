#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# voxelibre_fuentes.sh - descarga VoxeLibre, el juego libre que acompaña a Luanti en las imágenes privadas (D675).
#
# VoxeLibre (antes MineClone 2; código GPL-3.0-or-later, medios CC BY-SA 3.0/4.0, CC BY y CC0: ver LEGAL.md del juego y
# docs/terceros.md) NO va en git: este guion baja la versión fijada de ContentDB, comprueba su SHA-256 y la deja en
# userland/terceros/luanti/voxelibre/mineclone2 (ignorada por git), lista para luanti.mk (solo con LUANTI=1).
# La carpeta conserva el id del juego («mineclone2», como en ContentDB: valen los mundos de otras instalaciones).
#
# Rutas: el instalador no copia rutas de más de 113 bytes (RUTA_INSTALABLE de tools/mkimagem.py), y el juego va en
# /apps/luanti/games/mineclone2. Por eso las carpetas de modpack (ITEMS, ENTITIES...) pasan a dos letras (Luanti no usa
# su nombre) y un mod con rutas aún largas cambia de carpeta solo si su mod.conf da el nombre (Luanti lo toma de ahí y
# los mods buscan sus ficheros con get_modpath). Lo renombrado queda en RENOMBRADOS.txt. Si algo no cabe, se para.
#
#   tools/voxelibre_fuentes.sh [--forzar]
set -euo pipefail

VERSAO=0.92.4
URL="https://cdn.content.luanti.org/uploads/3e11bd7181.zip"     # ContentDB, Wuzzy/mineclone2, versión 0.92.4 (commit a5078bab)
SHA256=6215d4da27900874959ff586fb266091be3d4161b9d4f5d27ce0d0cdc49f1af2

RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
BASE="$RAIZ/userland/terceros/luanti"
DEST="$BASE/voxelibre"
CACHE="$HOME/.local/saguitools/descargas/luanti"
FORZAR=0
while [ $# -gt 0 ]; do
    case "$1" in
        --forzar) FORZAR=1; shift ;;
        -h|--help|--ayuda) sed -n '3,15p' "$0"; exit 0 ;;
        *) echo "voxelibre_fuentes.sh: opción desconocida: $1" >&2; exit 2 ;;
    esac
done
for h in curl sha256sum unzip python3; do
    command -v "$h" >/dev/null 2>&1 || { echo "voxelibre_fuentes.sh: falta $h" >&2; exit 1; }
done
if [ -f "$DEST/.preparado" ] && [ "$FORZAR" = 0 ]; then
    echo "voxelibre_fuentes.sh: VoxeLibre ya preparado en $DEST (--forzar para rehacer)"
    exit 0
fi
mkdir -p "$CACHE"
Z="$CACHE/voxelibre-${VERSAO}.zip"
if [ ! -f "$Z" ]; then
    echo "voxelibre_fuentes.sh: descargando $URL"
    curl -fL --retry 3 -o "$Z.parcial" "$URL"
    mv "$Z.parcial" "$Z"
fi
if ! echo "$SHA256  $Z" | sha256sum -c --status; then
    echo "voxelibre_fuentes.sh: la suma SHA-256 de $Z no cuadra; se borra" >&2
    rm -f -- "$Z"
    exit 1
fi

# Se extrae a una carpeta nueva y solo después se sustituye la anterior.
TMP="$BASE/voxelibre.nuevo"
rm -rf -- "$TMP"
mkdir -p "$TMP"
unzip -q "$Z" -d "$TMP"
[ -f "$TMP/mineclone2/game.conf" ] || { echo "voxelibre_fuentes.sh: el zip no trae mineclone2/game.conf" >&2; exit 1; }
# Lo que no es del juego: herramientas de desarrollo, notas de versión, la configuración de su forja y documentación de
# programadores (se quedan README, LEGAL, CREDITS y LICENSE).
G="$TMP/mineclone2"
rm -rf -- "$G/tools" "$G/releasenotes" "$G/.gitea" "$G/README_locale"
rm -f -- "$G/API.md" "$G/CODE_OF_CONDUCT.md" "$G/CONTRIBUTING.md" "$G/GETTING_STARTED.md" "$G/GROUPS.md" "$G/HOW_TO_PLAY.md" \
         "$G/MODELS.md" "$G/RELEASE.md" "$G/TEXTURES.md"
python3 -I - "$G" "/apps/luanti/games/mineclone2" 113 <<'EOF'
import os, re, sys
raiz, prefijo, maximo = sys.argv[1], sys.argv[2], int(sys.argv[3])
mods = os.path.join(raiz, "mods")
anotar = []
# 1. modpacks: dos letras (únicas)
usados = set()
for mp in sorted(os.listdir(mods)):
    if not os.path.isdir(os.path.join(mods, mp)):
        continue
    corto = mp[:2].lower()
    if corto in usados:
        corto = (mp[0] + mp[-1]).lower()
    if corto in usados:
        sys.exit("voxelibre: dos modpacks con el mismo nombre corto: " + mp)
    usados.add(corto)
    if corto != mp:
        os.rename(os.path.join(mods, mp), os.path.join(mods, corto))
        anotar.append("mods/%s -> mods/%s (modpack)" % (mp, corto))

def largo(carpeta):
    for r, ds, fs in os.walk(carpeta):
        for n in ds + fs:
            ruta = prefijo + "/" + os.path.relpath(os.path.join(r, n), raiz)
            if len(os.fsencode(ruta)) > maximo:
                return ruta
    return None

# 2. mods con rutas largas: otra carpeta, solo si mod.conf da el nombre
n = 0
for mp in sorted(os.listdir(mods)):
    pm = os.path.join(mods, mp)
    if not os.path.isdir(pm):
        continue
    for m in sorted(os.listdir(pm)):
        pmod = os.path.join(pm, m)
        if not os.path.isdir(pmod) or not largo(pmod):
            continue
        conf = os.path.join(pmod, "mod.conf")
        nome = None
        if os.path.isfile(conf):
            for l in open(conf, encoding="utf-8", errors="replace"):
                g = re.match(r"\s*name\s*=\s*(\S+)", l)
                if g:
                    nome = g.group(1)
        if nome != m:
            sys.exit("voxelibre: %s tiene rutas largas y su mod.conf no da el nombre: no se puede renombrar" % pmod)
        n += 1
        novo = "m%d" % n
        os.rename(pmod, os.path.join(pm, novo))
        anotar.append("mods/%s/%s -> mods/%s/%s (name = %s en mod.conf)" % (mp, m, mp, novo, m))
resta = largo(raiz)
if resta:
    sys.exit("voxelibre: sigue sin caber: " + resta)
with open(os.path.join(raiz, "RENOMBRADOS.txt"), "w", encoding="utf-8") as f:
    f.write("Carpetas renombradas para SaguiOS (tools/voxelibre_fuentes.sh, rutas de hasta %d bytes):\n" % maximo)
    f.write("".join(l + "\n" for l in anotar))
print("voxelibre: %d carpetas renombradas" % len(anotar))
EOF
touch "$TMP/.preparado"
rm -rf -- "$DEST"
mv "$TMP" "$DEST"
echo "voxelibre_fuentes.sh: VoxeLibre $VERSAO en $DEST ($(du -sm "$DEST" | cut -f1) MB)"
