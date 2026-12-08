#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# actualizar_remoto.sh - cambia por SSH el kernel (y la zona de arranque) de una máquina de pruebas que ya
# corre una imagen de depuración de SaguiOS (D418), sin volver a grabar el pendrive (D492).
#
#   tools/actualizar_remoto.sh [--probar [--confirmar]] MAQUINA IMAGEN [LOCAL[:RUTA_REMOTA] ...]
#
#   MAQUINA  IP o nombre (se entra como root) o usuario@IP
#   IMAGEN   la imagen nueva (.img, la misma variante que la grabada) o su extracto (.sgza)
#   LOCAL    ficheros que reemplazar en la raíz de la máquina (p. ej. una biblioteca o un programa de /apps):
#            «build/apps/raiz/apps/bin/es20demo» va a /apps/bin/es20demo (lo que hay detrás de build/rootfs/ o de
#            build/apps/raiz/ es la ruta remota); con «LOCAL:/ruta/remota», a esa ruta. En las imágenes
#            persistentes la raíz (live) guarda los cambios en SAGUI-PERSIST: se comprueba tras el reinicio.
#
# Sin --probar (actualizar): extrae la zona de arranque (tools/extraer_arranque.py), la copia con scp junto con
# el programa «actualizar-arranque» si la máquina no lo tiene igual, la comprueba allí (--comprobar: misma
# tabla de particiones, cabe, versión de la raíz), copia los ficheros, ejecuta «actualizar-arranque --si
# --reiniciar» y espera a que el SSH vuelva con la cabecera nueva; entonces enseña el estado (kernel y su
# sha256, último cambio) y vuelve a comprobar los ficheros copiados. Queda FIJO: si el kernel nuevo se cuelga,
# la máquina no vuelve sola (hay que regrabar o, si arranca, «actualizar-arranque --volver»). Para deshacer:
#   ssh ... root@MAQUINA actualizar-arranque --volver --si --reiniciar   (o /tmp/actualizar-arranque)
#
# Con --probar (lo prudente con un kernel que puede colgarse): el kernel y el ramdisk de la imagen van a la
# ranura de prueba de D392 («arranque probar»), que la etapa 2 arranca UNA sola vez: si se cuelga, basta con
# reiniciar la máquina (a mano) para volver al de antes. Si vuelve el SSH con el kernel de prueba, enseña
# «arranque estado»; con --confirmar lo deja como último bueno («arranque confirmar»). La etapa 2 y la
# cabecera del disco no cambian. Necesita una etapa 2 de D392 (las imágenes desde la v8.5.4.10r2) o, por UEFI, el
# cargador de D439. El programa «arranque» de esta copia se lleva a /tmp si el de la máquina no es igual.
#
# Discos GPT instalados por UEFI (D620, p. ej. el HP 745 G3): los dos modos valen igual (la cabecera está en la
# partición de SaguiOS y la etapa 2 no se usa). El kernel que corre tiene que ser de D620 o posterior para dejar
# escribir con la raíz del mismo disco montada; con uno de antes, «arranque»/«actualizar-arranque» lo dicen y no
# escriben nada (la primera vez hay que arrancar el modo rescate, M y «4», sin nada montado del disco).
#
# Variables: ACTUALIZAR_CLAVE (~/.ssh/saguios_amilo), ACTUALIZAR_KNOWN_HOSTS (~/SO/private/debug-ssh/known_hosts),
# ACTUALIZAR_PUERTO (22), ACTUALIZAR_PROGRAMA (build/userland/bin/actualizar-arranque de esta copia),
# ACTUALIZAR_ARRANQUE (build/userland/bin/arranque de esta copia), ACTUALIZAR_OPC (más opciones para actualizar-arranque, p. ej. "--sin-ramdisk"), ACTUALIZAR_ESPERA (segundos
# que se espera a que vuelva, 420), ACTUALIZAR_SIN_REINICIAR=1 (escribir y no reiniciar).
set -euo pipefail
RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"

PROBAR=0
CONFIRMAR=0
while [ $# -gt 0 ]; do
    case "$1" in
        --probar) PROBAR=1; shift ;;
        --confirmar) CONFIRMAR=1; shift ;;
        *) break ;;
    esac
done
if [ $# -lt 2 ]; then
    sed -n '3,38p' "$0" | sed 's/^# \{0,1\}//'
    exit 2
fi
MAQ="$1"
IMG="$2"
shift 2
case "$MAQ" in *@*) DEST="$MAQ" ;; *) DEST="root@$MAQ" ;; esac
PUERTO="${ACTUALIZAR_PUERTO:-22}"
KH="${ACTUALIZAR_KNOWN_HOSTS:-$HOME/SO/private/debug-ssh/known_hosts}"
CLAVE="${ACTUALIZAR_CLAVE:-$HOME/.ssh/saguios_amilo}"
PROG="${ACTUALIZAR_PROGRAMA:-$RAIZ/build/userland/bin/actualizar-arranque}"
PROG_AR="${ACTUALIZAR_ARRANQUE:-$RAIZ/build/userland/bin/arranque}"
ESPERA="${ACTUALIZAR_ESPERA:-420}"
OPC="${ACTUALIZAR_OPC:-}"
[ -f "$IMG" ] || { echo "actualizar_remoto: no existe $IMG" >&2; exit 1; }
[ -f "$CLAVE" ] || { echo "actualizar_remoto: no existe la clave $CLAVE (ACTUALIZAR_CLAVE=...)" >&2; exit 1; }
[ -f "$KH" ] || { echo "actualizar_remoto: no existe $KH (ACTUALIZAR_KNOWN_HOSTS=...; ver docs/debug-ssh.md)" >&2; exit 1; }
[ $PROBAR = 1 ] || [ -f "$PROG" ] || { echo "actualizar_remoto: no existe $PROG (make, o ACTUALIZAR_PROGRAMA=...)" >&2; exit 1; }
[ $PROBAR = 0 ] || [ -f "$PROG_AR" ] || { echo "actualizar_remoto: no existe $PROG_AR (make, o ACTUALIZAR_ARRANQUE=...)" >&2; exit 1; }

OPCS=(-F /dev/null -i "$CLAVE" -o IdentitiesOnly=yes -o IdentityAgent=none -o BatchMode=yes -o LogLevel=ERROR
      -o "UserKnownHostsFile=$KH" -o StrictHostKeyChecking=yes -o ConnectTimeout=15
      -o ServerAliveInterval=5 -o ServerAliveCountMax=4)
remoto() { ssh -p "$PUERTO" "${OPCS[@]}" "$DEST" "$@"; }
# scp por Wi-Fi a veces se corta («Connection reset»); entonces se manda por la entrada de ssh. El sshd de SaguiOS pierde
# el final si el canal se cierra justo tras los datos: se deja abierto unos segundos y se corta en destino con head -c.
copiar() {
    scp -q -P "$PUERTO" "${OPCS[@]}" "$1" "$DEST:$2" 2>/dev/null && return 0
    echo "actualizar_remoto: scp falló; se copia $(basename "$1") por la entrada de ssh" >&2
    local n; n=$(stat -c %s "$1")
    (cat "$1"; sleep 4) | remoto "head -c $n > $2"
}
sha_local() { sha256sum "$1" | cut -d' ' -f1; }
sha_remoto() { remoto "sha256sum $1" 2>/dev/null | head -1 | cut -d' ' -f1; }
paso() { echo; echo "== $*"; }
latin() { iconv -f ISO-8859-1 -t UTF-8 2>/dev/null || cat; }   # SaguiOS escribe en Latin-1

TMP="$(mktemp -d "${TMPDIR:-/tmp}/actualizar-remoto.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT

paso "Zona de arranque de $IMG"
SUELTOS=()
[ $PROBAR = 1 ] && SUELTOS=(--kernel "$TMP/kernel.bin" --ramdisk "$TMP/ramdisk.sgfs")
case "$IMG" in
    *.sgza) ZONA="$IMG"; python3 "$RAIZ/tools/extraer_arranque.py" --info "$ZONA" "${SUELTOS[@]}" | tee "$TMP/info" ;;
    *)      ZONA="$TMP/zona.sgza"; python3 "$RAIZ/tools/extraer_arranque.py" "$IMG" -o "$ZONA" "${SUELTOS[@]}" | tee "$TMP/info" ;;
esac
K_SHA="$(sed -n 's/^kernel .*sha256 \([0-9a-f]*\)$/\1/p' "$TMP/info" | head -1)"
K_VER="$(sed -n 's/^kernel \([^:]*\):.*/\1/p' "$TMP/info" | head -1)"
[ -n "$K_SHA" ] || { echo "actualizar_remoto: no se sabe el sha256 del kernel nuevo" >&2; exit 1; }

paso "Entrar en $DEST (puerto $PUERTO)"
ID="$(remoto id)" || { echo "actualizar_remoto: no se puede entrar por SSH en $DEST" >&2; exit 1; }
echo "$ID"
case "$ID" in *uid=0*) ;; *) echo "actualizar_remoto: hay que entrar como root" >&2; exit 1 ;; esac

# Un programa: el de la máquina (/bin/NOMBRE) si es el mismo; si no, una copia en /tmp (estático: no depende de
# sus .so). Deja la ruta en la variable VAR.
asegurar() {
    local local_="$1" nome="$2" var="$3" s
    s="$(sha_local "$local_")"
    if [ "$(sha_remoto "/bin/$nome")" = "$s" ]; then printf -v "$var" '%s' "/bin/$nome"; return; fi
    if [ "$(sha_remoto "/tmp/$nome")" != "$s" ]; then
        copiar "$local_" "/tmp/$nome" || return 1
        remoto "chmod 755 /tmp/$nome" >/dev/null || return 1
        [ "$(sha_remoto "/tmp/$nome")" = "$s" ] || { echo "actualizar_remoto: la copia de $nome no llegó bien" >&2; return 1; }
    fi
    printf -v "$var" '%s' "/tmp/$nome"
}
asegurar_programa() { asegurar "$PROG" actualizar-arranque AA; }
asegurar_arranque() { asegurar "$PROG_AR" arranque AR; }

if [ $PROBAR = 0 ]; then
    asegurar_programa || exit 1
    echo "programa: $AA"
    paso "Copiar la zona ($(($(stat -c %s "$ZONA") / 1024)) KB) y comprobarla allí"
    copiar "$ZONA" /tmp/actualizar-zona.sgza
    [ "$(sha_remoto /tmp/actualizar-zona.sgza)" = "$(sha_local "$ZONA")" ] || { echo "actualizar_remoto: la zona no llegó bien" >&2; exit 1; }
    ok=1
    # shellcheck disable=SC2086
    remoto "$AA --comprobar $OPC /tmp/actualizar-zona.sgza" > "$TMP/comp" 2>&1 || ok=0
    latin < "$TMP/comp"
    [ $ok = 1 ] || { echo "actualizar_remoto: la máquina no acepta la zona nueva (arriba, el motivo): no se ha cambiado nada" >&2; exit 1; }
else
    paso "Comprobar la versión y copiar el kernel y el ramdisk de prueba"
    RV="$(remoto "cat /sistema/raiz/versao" 2>/dev/null | head -1 | tr -d '\r ' || true)"
    if [ -n "$RV" ] && [ "$RV" != "$K_VER" ]; then
        echo "actualizar_remoto: el kernel nuevo es $K_VER y la raíz de la máquina es $RV: no la montaría (modo rescate, sin sshd). No se ha cambiado nada" >&2
        exit 1
    fi
    asegurar_arranque || exit 1
    echo "programa: $AR"
    remoto "$AR estado" > "$TMP/antes" 2>&1 || { latin < "$TMP/antes"; echo "actualizar_remoto: «arranque estado» falla en la máquina" >&2; exit 1; }
    if grep -q "ANTIGUA" "$TMP/antes"; then
        latin < "$TMP/antes"
        echo "actualizar_remoto: la etapa 2 de la máquina es antigua (sin el kernel de prueba de D392): usa el modo sin --probar" >&2
        exit 1
    fi
    for p in kernel.bin ramdisk.sgfs; do
        copiar "$TMP/$p" "/tmp/actualizar-$p"
        [ "$(sha_remoto "/tmp/actualizar-$p")" = "$(sha_local "$TMP/$p")" ] || { echo "actualizar_remoto: /tmp/actualizar-$p no llegó bien" >&2; exit 1; }
    done
fi

# Los ficheros de usuario: a RUTA.actualizar-nuevo y luego «mv» (en el mismo sistema de archivos).
declare -a LOCAIS=() REMOTOS=()
for f in "$@"; do
    case "$f" in
        *:/*) l="${f%%:/*}"; r="/${f#*:/}" ;;
        *)    l="$f"; abs="$(realpath "$f")"
              case "$abs" in
                  */build/rootfs/*)    r="/${abs#*/build/rootfs/}" ;;
                  */build/apps/raiz/*) r="/${abs#*/build/apps/raiz/}" ;;
                  *) echo "actualizar_remoto: no se sabe adónde va $f: usa LOCAL:/ruta/remota" >&2; exit 1 ;;
              esac ;;
    esac
    [ -f "$l" ] || { echo "actualizar_remoto: no existe $l" >&2; exit 1; }
    LOCAIS+=("$l"); REMOTOS+=("$r")
done
if [ ${#LOCAIS[@]} -gt 0 ]; then
    paso "Ficheros de usuario"
    for i in "${!LOCAIS[@]}"; do
        l="${LOCAIS[$i]}"; r="${REMOTOS[$i]}"
        copiar "$l" "$r.actualizar-nuevo" || { echo "actualizar_remoto: no se puede escribir $r.actualizar-nuevo (¿raíz de solo lectura?)" >&2; exit 1; }
        modo=644; [ -x "$l" ] && modo=755
        remoto "mv -f $r.actualizar-nuevo $r && chmod $modo $r" >/dev/null
        [ "$(sha_remoto "$r")" = "$(sha_local "$l")" ] || { echo "actualizar_remoto: $r no quedó igual que $l" >&2; exit 1; }
        echo "  $l -> $r"
    done
    remoto sync >/dev/null || true
fi

if [ $PROBAR = 0 ]; then
    paso "Escribir la zona de arranque"
    REI="--reiniciar"; [ "${ACTUALIZAR_SIN_REINICIAR:-0}" = 1 ] && REI=""
    # shellcheck disable=SC2086
    remoto "$AA --si $REI $OPC /tmp/actualizar-zona.sgza" > "$TMP/salida" 2>&1 || true
    latin < "$TMP/salida"
    grep -q "^Hecho:" "$TMP/salida" || { echo "actualizar_remoto: actualizar-arranque no terminó bien (arriba, el motivo)" >&2; exit 1; }
    if [ -z "$REI" ]; then echo "Escrito; sin reiniciar (ACTUALIZAR_SIN_REINICIAR=1)."; exit 0; fi
else
    paso "Preparar el kernel de prueba (arranque probar) y reiniciar"
    remoto "$AR probar /tmp/actualizar-kernel.bin /tmp/actualizar-ramdisk.sgfs" > "$TMP/salida" 2>&1 || true
    latin < "$TMP/salida"
    grep -q "Kernel de prueba preparado" "$TMP/salida" || { echo "actualizar_remoto: «arranque probar» no terminó bien (arriba, el motivo)" >&2; exit 1; }
    [ "${ACTUALIZAR_SIN_REINICIAR:-0}" = 1 ] && { echo "Preparado; sin reiniciar (ACTUALIZAR_SIN_REINICIAR=1)."; exit 0; }
    remoto "sync; reiniciar" >/dev/null 2>&1 || true
fi

paso "Esperando a que $DEST vuelva (hasta $ESPERA s)"
t0=$SECONDS
sleep 8
vuelto=0
while [ $((SECONDS - t0)) -lt "$ESPERA" ]; do
    if [ $PROBAR = 0 ]; then
        if remoto id >/dev/null 2>&1 && asegurar_programa 2>/dev/null &&
           remoto "$AA --estado" > "$TMP/estado" 2>&1 && grep -q "^Este arranque: con la cabecera que hay ahora" "$TMP/estado"; then
            vuelto=1; break
        fi
    elif remoto id >/dev/null 2>&1 && asegurar_arranque 2>/dev/null &&
         remoto "$AR estado" > "$TMP/estado" 2>&1 && grep -q "^Este arranque: el KERNEL DE PRUEBA" "$TMP/estado"; then
        vuelto=1; break
    fi
    sleep 5
done
if [ $vuelto = 0 ]; then
    if [ $PROBAR = 1 ]; then
        echo "actualizar_remoto: no ha vuelto con el kernel de prueba en $ESPERA s. Si se ha colgado, reiniciar la máquina (botón):" \
             "el siguiente arranque es el kernel de antes (D392)" >&2
    else
        echo "actualizar_remoto: no ha vuelto con la cabecera nueva en $ESPERA s (si se ha colgado, hay que estar delante:" \
             "volver a grabar el pendrive; ver docs/debug-ssh.md)" >&2
    fi
    exit 1
fi
echo "ha vuelto tras $((SECONDS - t0)) s"

paso "Estado"
latin < "$TMP/estado"
remoto "uname -a" | latin || true
grep -q "sha256 $K_SHA" "$TMP/estado" || { echo "actualizar_remoto: el kernel que arranca no es el nuevo (sha256 distinto)" >&2; exit 1; }
for i in "${!LOCAIS[@]}"; do
    [ "$(sha_remoto "${REMOTOS[$i]}")" = "$(sha_local "${LOCAIS[$i]}")" ] || { echo "actualizar_remoto: ${REMOTOS[$i]} no ha sobrevivido al reinicio (¿raíz sin persistencia?)" >&2; exit 1; }
done
if [ ${#LOCAIS[@]} -gt 0 ]; then echo "ficheros de usuario: siguen tras el reinicio"; fi
echo
if [ $PROBAR = 0 ]; then
    echo "actualizar_remoto: hecho. Arranca el kernel $K_SHA. Para volver: ssh ... $DEST $AA --volver --si --reiniciar"
elif [ $CONFIRMAR = 1 ]; then
    remoto "$AR confirmar" 2>&1 | latin
    echo "actualizar_remoto: hecho. El kernel $K_SHA queda como último bueno (arranque original vuelve al de la imagen)"
else
    echo "actualizar_remoto: hecho. Arrancó UNA vez el kernel de prueba $K_SHA; el siguiente reinicio vuelve al de antes."
    echo "  Para quedárselo: ssh ... $DEST $AR confirmar"
fi
