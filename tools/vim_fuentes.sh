#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# vim_fuentes.sh - trae Vim 9.1.2148 a userland/terceros/vim/fuentes (D627, docs/vim.md).
#
# Vim (https://www.vim.org/, licencia Vim: charityware, con permiso expreso de distribuir los cambios bajo la
# GPL v2 o posterior; ver LICENSE y docs/terceros.md). Las fuentes NO van a git: tarball de GitHub (etiqueta
# v9.1.2148) con SHA-256 fijo + parches de userland/terceros/vim/parches/*.patch (si los hay).
#
#   tools/vim_fuentes.sh [--tarball FICHERO]
#
# Se conservan src/ (sin las interfaces gráficas ni los puertos a otros sistemas), lang/es.po, LICENSE y el
# runtime reducido que usa SaguiOS (ver RUNTIME_SYNTAX abajo). Al final queda fuentes/.preparado.
set -euo pipefail
VERSION=9.1.2148
URL="https://github.com/vim/vim/archive/refs/tags/v${VERSION}.tar.gz"
SHA256=f9ec31df8f1a78e130dd06c395e6626c2a8a8ec2705d8e7b7667bd3ecd499c6b
RAIZ="$(cd "$(dirname "$0")/.." && pwd)"
BASE="$RAIZ/userland/terceros/vim"
DEST="${VIM_DEST:-$BASE/fuentes}"
TARBALL=""
while [ $# -gt 0 ]; do
    case "$1" in
        --tarball) TARBALL="$2"; shift 2 ;;
        -h|--help|--ayuda) sed -n '2,12p' "$0"; exit 0 ;;
        *) echo "vim_fuentes.sh: opción desconocida: $1" >&2; exit 2 ;;
    esac
done
TMP="$(mktemp -d)"; trap 'rm -rf "$TMP"' EXIT
if [ -z "$TARBALL" ]; then
    TARBALL="$TMP/vim.tar.gz"
    echo "vim_fuentes.sh: descargando $URL"
    curl -fsSL -o "$TARBALL" "$URL"
fi
echo "$SHA256  $TARBALL" | sha256sum -c --quiet - || { echo "vim_fuentes.sh: SHA-256 inesperado" >&2; exit 1; }
mkdir -p "$TMP/x"
tar xzf "$TARBALL" -C "$TMP/x" --strip-components=1
rm -rf "$DEST"; mkdir -p "$DEST/runtime" "$DEST/lang"
# el código: sin gui, sin xxd/ctags ni pruebas
mkdir -p "$DEST/src"
cp "$TMP/x/src/"*.c "$TMP/x/src/"*.h "$DEST/src/"
cp -r "$TMP/x/src/proto" "$TMP/x/src/xdiff" "$DEST/src/"
cp "$TMP/x/LICENSE" "$TMP/x/README.txt" "$DEST/"
cp "$TMP/x/lang/README.txt" "$DEST/lang/" 2>/dev/null || true
# el runtime que usa SaguiOS: lo esencial y los lenguajes pedidos (C, C++, Python, sh, Markdown, Makefile, Lua, vim, diff, texto)
R="$TMP/x/runtime"
for f in defaults.vim filetype.vim ftplugin.vim indent.vim menu.vim scripts.vim syntax/syntax.vim optwin.vim \
         ftoff.vim ftplugof.vim indoff.vim; do
    [ -e "$R/$f" ] || continue
    mkdir -p "$DEST/runtime/$(dirname "$f")"; cp "$R/$f" "$DEST/runtime/$f"
done
LEN="c cpp python sh bash markdown make lua vim diff text conf dosini json yaml html xml css javascript help
     gitcommit gitconfig cfg sagui pascal asm nasm tcl perl ruby java awk sed sql"
for d in syntax ftplugin indent; do mkdir -p "$DEST/runtime/$d"; done
for f in synload nosyntax syntax manual colortest syncolor; do cp "$R/syntax/$f.vim" "$DEST/runtime/syntax/" 2>/dev/null || true; done
for l in $LEN; do
    for d in syntax ftplugin indent; do [ -e "$R/$d/$l.vim" ] && cp "$R/$d/$l.vim" "$DEST/runtime/$d/"; done
done
# dependencias de sintaxis por «runtime» (c.vim usa lo suyo; cpp lee c.vim; markdown lee html; bash=sh; sh usa «shell»)
for d in syntax/shared; do [ -d "$R/$d" ] && mkdir -p "$DEST/runtime/$d" && cp -r "$R/$d/." "$DEST/runtime/$d/"; done
cp -r "$R/colors" "$DEST/runtime/colors"
# autoload: filetype.vim llama a dist#ft; plugin: solo el resaltado de paréntesis
mkdir -p "$DEST/runtime/autoload/dist" "$DEST/runtime/plugin"
cp "$R/autoload/dist/"*.vim "$DEST/runtime/autoload/dist/"
for f in ccomplete python3complete htmlcomplete paste; do cp "$R/autoload/$f.vim" "$DEST/runtime/autoload/" 2>/dev/null || true; done
cp "$R/plugin/matchparen.vim" "$DEST/runtime/plugin/"
# la ayuda sin lo que no aplica (otros sistemas, interfaces gráficas, lenguajes externos, historia, desarrollo)
mkdir -p "$DEST/runtime/doc"
for f in "$R/doc/"*.txt; do
    case "$(basename "$f")" in
        os_*|gui*|if_*|version*|todo.txt|develop.txt|remote.txt|vi_diff.txt|sponsor.txt|tags-*|debug.txt|netbeans.txt|channel.txt|terminal.txt) ;;
        *) cp "$f" "$DEST/runtime/doc/" ;;
    esac
done
# doc/tags solo con los ficheros que quedan
python3 - "$R/doc/tags" "$DEST/runtime/doc" <<'PY'
import os, sys
orig, dest = sys.argv[1], sys.argv[2]
buenas = []
for l in open(orig, encoding="utf-8", errors="surrogateescape"):
    p = l.rstrip("\n").split("\t")
    if len(p) >= 3 and os.path.exists(os.path.join(dest, p[1])):
        buenas.append(l)
open(os.path.join(dest, "tags"), "w", encoding="utf-8", errors="surrogateescape").write("".join(buenas))
PY
# los mensajes en español (catálogo .po, se compila con msgfmt si existe: lang/es/LC_MESSAGES/vim.mo)
cp "$TMP/x/src/po/es.po" "$DEST/lang/es.po" 2>/dev/null || true
# xdiff busca ../auto/config.h (el de ./configure); aquí la config.h está en plataforma/ y entra por -I
sed -i 's|"\.\./auto/config\.h"|"auto/config.h"|' "$DEST/src/xdiff/xinclude.h"
echo "$VERSION" > "$DEST/VERSION"
for p in "$BASE"/parches/*.patch; do
    [ -e "$p" ] || continue
    echo "vim_fuentes.sh: aplicando $(basename "$p")"
    (cd "$DEST" && patch -p1 -s < "$p")
done
touch "$DEST/.preparado"
echo "vim_fuentes.sh: listo en $DEST"
