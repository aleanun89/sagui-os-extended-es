#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H605 (D605) - comprobación del firmware.

  fuentes   saca de kernel/ todos los nombres de firmware que piden los drivers (literales .bin .fw .ucode .sfi
            .ddc .pnvm .hcd .dfu y los que se forman con patrón: radeon/<CHIP>_pfp.bin, ar3k/AthrBT_*, ibt-*) y
            comprueba que cada uno está en firmware/ (git) o en un guion de descarga (tools/*firmware*.sh), con
            su licencia al lado. Un nombre nuevo sin catalogar falla (hay que añadirlo al CATALOGO). Los opcionales
            que no se distribuyen van en la LISTA_BLANCA con su motivo.
  imagen    comprueba que una imagen (build/saguios*.img), el ramdisk (build/ramdisk.sgfs) o una carpeta raíz lleva
            todo ese firmware en /lib/firmware/..., y sobre todo rtl8188eufw.bin (el pincho de uso diario), el del
            AIC8800 y el de Intel. Compara también el SHA-256 con el de la fuente.

Uso:
  h605_firmware.py                   fuentes y, si hay INPUT_SHARE y build/ramdisk.sgfs, imagen (si no, aviso)
  h605_firmware.py fuentes
  h605_firmware.py imagen RUTA [--publica]   RUTA: imagen .img, ramdisk .sgfs o carpeta. --publica: solo el
                                     firmware de git (lo que llevan las imágenes públicas), sin input_share
Variables: INPUT_SHARE (por omisión input_share/; vacío = sin él). Sale con 1 si falta firmware.
"""
import glob
import hashlib
import json
import mmap
import os
import re
import struct
import subprocess
import sys

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXT = r"(?:bin|fw|ucode|sfi|ddc|pnvm|hcd|dfu)"
CRITICOS = ["rtl8188eufw.bin", "aic8800D80/fmacfw_8800d80_u02.bin", "iwlwifi/iwlwifi-QuZ-a0-hr-b0-77.ucode"]

# Opcionales que el kernel pide y que NO se distribuyen: motivo.
LISTA_BLANCA = {
    "rtl_bt/rtl8723b_config.bin": "en linux-firmware es un enlace a rtl8723bs_config.bin; el driver sigue con la ROM si falta (bt_fw.c)",
    "rtl_bt/rtl8723d_config.bin": "en linux-firmware es un enlace a rtl8821c_config.bin; el driver sigue con la ROM si falta",
    "rtl_bt/rtl8821a_config.bin": "en linux-firmware es un enlace a rtl8821c_config.bin; el driver sigue con la ROM si falta",
    "(sufijo).hcd": "parches de Broadcom: no están en linux-firmware con licencia de redistribución; los pone el usuario (D411)",
}
# Cadenas que parecen firmware y no lo son.
NO_FIRMWARE = {"tabla.bin"}   # tabla de bloqueo DNS (kernel/rede/bloqueo.c)

# nombre en /lib/firmware -> (donde está la fuente, licencia). La fuente 'git' es firmware/<ruta>;
# 'input_share' es input_share/firmware/<ruta> (lo baja el guion).
LIC_REALTEK = "LICENCE.rtlwifi_firmware.txt (Realtek: redistribuible sin cambios)"
LIC_RALINK = "LICENCE.ralink-firmware.txt (Ralink: redistribuible sin cambios)"
LIC_ATHEROS = "LICENCE.atheros_firmware (Atheros: redistribuible sin cambios)"
LIC_RADEON = "LICENSE.radeon.txt (AMD: redistribuible solo en binario)"
LIC_AMDGPU = "LICENSE.amdgpu.txt (AMD: redistribuible solo en binario)"
LIC_AIC = "licencia sin aclarar: solo privadas (D499)"
LIC_IWL = "LICENCE.iwlwifi_firmware (Intel: redistribuible)"
LIC_IBT = "LICENCE.ibt_firmware (Intel: redistribuible)"


def cargar_catalogo():
    """Devuelve {ruta en /lib/firmware: (origen, ruta_fuente_relativa, licencia, privada)}."""
    c = {}

    def git(ruta, fuente, lic):
        c[ruta] = ("git", fuente, lic, False)

    def priv(ruta, fuente, lic):
        c[ruta] = ("input_share", fuente, lic, True)
    git("rtl8188eufw.bin", "realtek/rtl8188eufw.bin", LIC_REALTEK)
    git("rtl8192cufw_A.bin", "realtek/rtl8192cufw_A.bin", LIC_REALTEK)
    git("rtl8192cufw_TMSC.bin", "realtek/rtl8192cufw_TMSC.bin", LIC_REALTEK)
    git("LICENCE.rtlwifi_firmware.txt", "realtek/LICENCE.rtlwifi_firmware.txt", LIC_REALTEK)
    git("rt2870.bin", "ralink/rt2870.bin", LIC_RALINK)
    git("LICENCE.ralink-firmware.txt", "ralink/LICENCE.ralink-firmware.txt", LIC_RALINK)
    git("ath3k-1.fw", "atheros/ath3k-1.fw", LIC_ATHEROS)
    git("LICENCE.atheros_firmware", "atheros/LICENCE.atheros_firmware", LIC_ATHEROS)
    for p in sorted(glob.glob(os.path.join(RAIZ, "firmware/realtek/rtl_bt/*.bin"))):
        n = os.path.basename(p)
        git("rtl_bt/" + n, "realtek/rtl_bt/" + n, LIC_REALTEK)
    for p in sorted(glob.glob(os.path.join(RAIZ, "firmware/atheros/ar3k/*.dfu"))):
        n = os.path.basename(p)
        git("ar3k/" + n, "atheros/ar3k/" + n, LIC_ATHEROS)
    for p in sorted(glob.glob(os.path.join(RAIZ, "firmware/radeon/*.bin"))):
        n = os.path.basename(p)
        git("radeon/" + n, "radeon/" + n, LIC_RADEON)
    git("radeon/LICENSE.radeon.txt", "radeon/LICENSE.radeon.txt", LIC_RADEON)
    # D608: microcódigo del SDMA de las Radeon GCN (firmware/amdgpu/*.bin, gcn_sdma.c)
    for p in sorted(glob.glob(os.path.join(RAIZ, "firmware/amdgpu/*.bin"))):
        n = os.path.basename(p)
        git("amdgpu/" + n, "amdgpu/" + n, LIC_AMDGPU)
    git("amdgpu/LICENSE.amdgpu.txt", "amdgpu/LICENSE.amdgpu.txt", LIC_AMDGPU)
    for n in ("fw_patch_table_8800d80_u02.bin", "fw_adid_8800d80_u02.bin", "fw_patch_8800d80_u02.bin",
              "fw_patch_8800d80_u02_ext0.bin", "fmacfw_8800d80_u02.bin", "fmacfw_8800d80_h_u02.bin"):
        priv("aic8800D80/" + n, "aic8800D80/" + n, LIC_AIC)
    for n in ("iwlwifi-QuZ-a0-hr-b0-77.ucode", "iwlwifi-Qu-c0-hr-b0-77.ucode", "iwlwifi-Qu-b0-hr-b0-77.ucode",
              "iwlwifi-ty-a0-gf-a0-77.ucode", "iwlwifi-ty-a0-gf-a0.pnvm", "LICENCE.iwlwifi_firmware",
              "iwlwifi-7265D-29.ucode", "iwlwifi-7265-17.ucode"):   # D612
        priv("iwlwifi/" + n, "iwlwifi/" + n, LIC_IWL)
    for n in ("ibt-19-0-4.sfi", "ibt-19-0-4.ddc", "ibt-0041-0041.sfi", "ibt-0041-0041.ddc", "LICENCE.ibt_firmware"):
        priv("intel/" + n, "intel/" + n, LIC_IBT)
    # firmware de futuro (tools/firmware_futuro.sh): sin driver, no lo pide el kernel; solo se exige en la imagen
    for ruta_lf, _sha, destino in lista_futuro():
        if destino.startswith("futuro/"):
            c[destino[len("futuro/"):]] = ("input_share", destino, "ver docs/wifi-firmware-futuro.md", True)
        else:
            c[destino] = ("input_share", destino, LIC_IWL, True)
    return c


def lista_futuro():
    """(ruta en linux-firmware, sha256, destino) de tools/firmware_futuro.sh."""
    t = open(os.path.join(RAIZ, "tools/firmware_futuro.sh"), encoding="utf-8").read()
    return re.findall(r"^([^\s|#]+)\|([0-9a-f]{64})\|(\S+)$", t, re.M)


def pedidos_del_kernel():
    """Nombres (con su carpeta si el literal la lleva) que piden los drivers de kernel/ (sin kernel/terceros)."""
    nombres = {}
    lit = re.compile(r'"([A-Za-z0-9_./%-]*\.' + EXT + r')"')
    for dp, ds, fs in os.walk(os.path.join(RAIZ, "kernel")):
        ds[:] = [d for d in ds if d != "terceros"]
        for f in fs:
            if not f.endswith((".c", ".h")):
                continue
            ruta = os.path.join(dp, f)
            txt = open(ruta, encoding="utf-8", errors="replace").read()
            for m in lit.finditer(txt):
                nombres.setdefault(m.group(1), os.path.relpath(ruta, RAIZ))
    return nombres


def nombres_radeon():
    """Chips radeon que piden el microcódigo: fw_nome[] de r600 y el segundo campo de la tabla de evergreen."""
    n = set()
    t = open(os.path.join(RAIZ, "kernel/dispositivos/gpu3d_r600.c"), encoding="utf-8", errors="replace").read()
    m = re.search(r"fw_nome\[[^\]]*\]\s*=\s*\{([^}]*)\}", t)
    n.update(re.findall(r'"([A-Z0-9]+)"', m.group(1)) if m else [])
    t = open(os.path.join(RAIZ, "kernel/dispositivos/evergreen_3d_pacotes.c"), encoding="utf-8", errors="replace").read()
    n.update(re.findall(r'=\s*\{\s*"[A-Za-z0-9 ]+",\s*"([A-Z0-9]+)",', t))
    return n


def scripts_firmware():
    t = ""
    for p in glob.glob(os.path.join(RAIZ, "tools/*firmware*.sh")):
        t += open(p, encoding="utf-8", errors="replace").read()
    return t


def fuente_existe(origen, ruta):
    if origen == "git":
        return os.path.isfile(os.path.join(RAIZ, "firmware", ruta))
    return None   # input_share no se puede exigir en las fuentes


def comprobar_fuentes():
    fallos = []
    cat = cargar_catalogo()
    scripts = scripts_firmware()
    # 1) todo lo que está catalogado como git existe, y lo de input_share lo nombra un guion de descarga
    for ruta, (origen, fuente, lic, priv) in sorted(cat.items()):
        if origen == "git":
            if not fuente_existe(origen, fuente):
                fallos.append("falta en git: firmware/%s (/lib/firmware/%s)" % (fuente, ruta))
        elif os.path.basename(ruta) not in scripts:
            fallos.append("ningún tools/*firmware*.sh descarga %s" % ruta)
    # 2) la licencia está al lado de cada familia en git
    for lic in ("realtek/LICENCE.rtlwifi_firmware.txt", "ralink/LICENCE.ralink-firmware.txt",
                "atheros/LICENCE.atheros_firmware", "radeon/LICENSE.radeon.txt"):
        if not os.path.isfile(os.path.join(RAIZ, "firmware", lic)):
            fallos.append("falta la licencia firmware/" + lic)
    # 3) cada literal del kernel está catalogado (por nombre completo o por nombre base)
    pedidos = pedidos_del_kernel()
    bases = {os.path.basename(r) for r in cat}
    for lit, donde in sorted(pedidos.items()):
        base = os.path.basename(lit)
        if base in NO_FIRMWARE or lit in LISTA_BLANCA:
            continue
        if lit.startswith("%") or "%" in lit:
            continue   # patrones: se comprueban abajo
        if lit.startswith("."):
            continue   # solo el sufijo (".dfu", ".hcd"): el nombre se forma por patrón
        if lit in cat or base in bases:
            continue
        # prefijos de calendario como "ar3k/AthrBT_0x" no terminan en extensión: no llegan aquí
        fallos.append("el kernel pide «%s» (%s) y no está catalogado en h605 ni en la lista blanca" % (lit, donde))
    # 4) la lista blanca sigue siendo cierta: cada opcional se pide de verdad (si no, sobra) y de hecho no está en git
    for lit, motivo in LISTA_BLANCA.items():
        if lit.startswith("("):
            continue
        if lit not in pedidos:
            fallos.append("lista blanca: «%s» ya no lo pide el kernel; quitarlo" % lit)
        if lit in cat:
            fallos.append("lista blanca: «%s» ya está en el catálogo; quitarlo de la lista blanca" % lit)
    # 5) patrones: radeon, ar3k, ibt-*
    rad = nombres_radeon()
    if len(rad) < 10:
        fallos.append("no se pudieron sacar los chips radeon de kernel/ (%s)" % sorted(rad))
    for chip in sorted(rad):
        for suf in ("pfp", "me"):
            if chip == "R520":
                continue
            if "radeon/%s_%s.bin" % (chip, suf) not in cat:
                fallos.append("radeon: el kernel pide %s_%s.bin y no está en firmware/radeon" % (chip, suf))
    if "radeon/R520_cp.bin" not in cat:
        fallos.append("radeon: falta R520_cp.bin")
    if not any(k.startswith("ar3k/AthrBT_") for k in cat) or not any(k.startswith("ar3k/ramps_") for k in cat):
        fallos.append("ar3k: faltan AthrBT_*.dfu o ramps_*.dfu")
    bt_intel = open(os.path.join(RAIZ, "kernel/bluetooth/bt_intel.c"), encoding="utf-8", errors="replace").read()
    if '"intel/ibt-"' not in bt_intel:
        fallos.append("bt_intel.c ya no forma los nombres «intel/ibt-…»: revisar el catálogo de h605")
    for n in ("intel/ibt-19-0-4.sfi", "intel/ibt-19-0-4.ddc", "intel/ibt-0041-0041.sfi", "intel/ibt-0041-0041.ddc"):
        if n not in cat:
            fallos.append("falta en el catálogo " + n)
    # 6) lo de futuro: SHA-256 con 64 hex y licencia de la familia en la lista
    lf = lista_futuro()
    if len(lf) < 15:
        fallos.append("tools/firmware_futuro.sh: lista demasiado corta (%d)" % len(lf))
    for fam, lic in (("rtlwifi/", "LICENCE.rtlwifi_firmware.txt"), ("rtw88/", "LICENCE.rtlwifi_firmware.txt"),
                     ("mediatek/", "LICENCE.mediatek"), ("ath9k_htc/", "LICENCE.open-ath9k-htc-firmware")):
        if any(d.startswith("futuro/" + fam) for _a, _b, d in lf) and not any(d == "futuro/" + lic for _a, _b, d in lf):
            fallos.append("firmware_futuro.sh: %s sin %s" % (fam, lic))
    return fallos, len(cat), len(pedidos)


# ---------------------------------------------------------------- imagen

def leer_sgfs(datos, base=0):
    """Tabla de un SGFS en datos[base:]: {ruta: (tipo, tamaño, desplazamiento absoluto)} o None."""
    if datos[base:base + 4] != b"SGFS":
        return None
    try:
        _m, ver, tam_e, n, tab, dat, total, soma, _r = struct.unpack("<4sHHIIIIII", datos[base:base + 32])
    except struct.error:
        return None
    if ver != 1 or tam_e != 72 or n == 0 or total > len(datos) - base or tab != 32:
        return None
    t = {}
    for i in range(n):
        o = base + tab + 72 * i
        cam, tipo, tam, desl, _r = struct.unpack("<56sB3xIII", datos[o:o + 72])
        t[cam.split(b"\0")[0].decode("latin-1")] = (tipo, tam, base + desl)
    return t


def sgfs_de_imagen(ruta):
    """Todos los SGFS (alineados a 512) que encuentra en una imagen."""
    res = []
    with open(ruta, "rb") as f:
        mm = mmap.mmap(f.fileno(), 0, access=mmap.ACCESS_READ)
        pos = 0
        while True:
            pos = mm.find(b"SGFS\x01\x00\x48\x00", pos)
            if pos < 0:
                break
            if pos % 512 == 0:
                total = struct.unpack("<I", mm[pos + 20:pos + 24])[0]
                if 32 < total <= len(mm) - pos:
                    corte = bytes(mm[pos:pos + total])
                    t = leer_sgfs(corte)
                    if t:
                        res.append((t, corte, pos))
            pos += 512
        mm.close()
    return res


def sha_fuente(origen, fuente, input_share):
    base = os.path.join(RAIZ, "firmware") if origen == "git" else os.path.join(input_share, "firmware")
    p = os.path.join(base, fuente)
    if not os.path.isfile(p):
        return None
    return hashlib.sha256(open(p, "rb").read()).hexdigest()


def tem_raiz_particao(ruta):
    """¿La imagen tiene SAGUI-RAIZ en partición (ext2 con esa etiqueta, o la comprimida 0x5A del CD)? (MBR, leída con sfdisk)."""
    try:
        r = subprocess.run(["sfdisk", "-J", ruta], capture_output=True, text=True, timeout=60)
        partes = json.loads(r.stdout)["partitiontable"]["partitions"]
    except Exception:
        return False
    # El CD (D379 P5) lleva SAGUI-RAIZ comprimida en una partición 0x5A, hecha del mismo árbol build/rootfs.
    if any(str(pt.get("type", "")).lower() == "5a" for pt in partes):
        return True
    with open(ruta, "rb") as f:
        for pt in partes:
            f.seek(pt["start"] * 512 + 1024)
            sb = f.read(136)
            if len(sb) == 136 and sb[56:58] == b"\x53\xef" and sb[120:136].rstrip(b"\0") == b"SAGUI-RAIZ":
                return True
    return False


def comprobar_imagen(ruta, publica, input_share):
    """Devuelve (fallos, avisos, n_comprobados)."""
    fallos, avisos = [], []
    cat = cargar_catalogo()
    contenido = {}   # ruta lib/firmware/... -> función que devuelve los bytes
    if os.path.isdir(ruta):
        for dp, _ds, fs in os.walk(os.path.join(ruta, "lib", "firmware")):
            for f in fs:
                p = os.path.join(dp, f)
                rel = os.path.relpath(p, os.path.join(ruta, "lib", "firmware"))
                contenido[rel] = (lambda p=p: open(p, "rb").read())
    else:
        with open(ruta, "rb") as f:
            cab = f.read(4)
        if cab == b"SGFS":
            lotes = [(leer_sgfs(open(ruta, "rb").read()), open(ruta, "rb").read())]
        elif ruta.endswith((".xz", ".gz", ".zip")):
            return [], ["%s: comprimida, no se comprueba (descomprimir antes)" % ruta], 0
        else:
            lotes = [(t, d) for t, d, _p in sgfs_de_imagen(ruta)]
            if not lotes:
                return ["%s: no se encuentra ningún ramdisk SGFS en la imagen" % ruta], [], 0
        for t, d in lotes:
            if not t:
                continue
            for cam, (tipo, tam, desl) in t.items():
                if cam.startswith("lib/firmware/") and tipo != 2:
                    contenido.setdefault(cam[len("lib/firmware/"):], (lambda d=d, desl=desl, tam=tam: bytes(d[desl:desl + tam])))
        hermana = os.path.join(os.path.dirname(os.path.abspath(ruta)), "rootfs")
        if contenido and os.path.isdir(hermana) and tem_raiz_particao(ruta):
            # Raíz en partición (SAGUI-RAIZ) y un initramfs que solo lleva parte del firmware (el que hace falta antes
            # de montar la raíz): lo demás va en la partición, hecha del árbol build/rootfs; se juntan los dos.
            for dp, _ds, fs in os.walk(os.path.join(hermana, "lib", "firmware")):
                for f in fs:
                    q = os.path.join(dp, f)
                    rel = os.path.relpath(q, os.path.join(hermana, "lib", "firmware"))
                    contenido.setdefault(rel, (lambda q=q: open(q, "rb").read()))
            avisos.append("%s: raíz en partición; el firmware de fuera del initramfs se comprueba en %s" % (ruta, hermana))
        if not contenido:
            # Con la raíz en partición (SAGUI-RAIZ, ext2) el ramdisk de la imagen es un initramfs sin /lib/firmware:
            # el firmware va en la partición, hecha del árbol build/rootfs (la carpeta hermana de la imagen).
            hermana = os.path.join(os.path.dirname(os.path.abspath(ruta)), "rootfs")
            if os.path.isdir(hermana):
                f2, a2, n2 = comprobar_imagen(hermana, publica, input_share)
                return f2, ["%s: raíz en partición; se comprueba su árbol %s" % (ruta, hermana)] + a2, n2
            return [], ["%s: sin /lib/firmware en el ramdisk y sin carpeta rootfs al lado: raíz en partición "
                        "(ext2), no se puede comprobar; usa build/ramdisk.sgfs o build/rootfs" % ruta], 0
    n = 0
    for ruta_fw, (origen, fuente, lic, priv) in sorted(cat.items()):
        if priv and publica:
            continue
        n += 1
        if ruta_fw not in contenido:
            fallos.append("falta /lib/firmware/%s%s" % (ruta_fw, "  <-- CRITICO" if ruta_fw in CRITICOS else ""))
            continue
        datos = contenido[ruta_fw]()
        if len(datos) == 0:
            fallos.append("/lib/firmware/%s está vacío" % ruta_fw)
            continue
        if ruta_fw.endswith(".txt"):
            continue   # los .txt se pasan a Latin-1 al montar el SGFS
        esperado = sha_fuente(origen, fuente, input_share)
        if esperado is None:
            avisos.append("sin fuente para comparar %s" % ruta_fw)
        elif hashlib.sha256(datos).hexdigest() != esperado:
            fallos.append("/lib/firmware/%s no coincide con su fuente (SHA-256)" % ruta_fw)
    return fallos, avisos, n


def hay_input_share(input_share):
    return bool(input_share) and os.path.isdir(os.path.join(input_share, "firmware", "aic8800D80"))


def main():
    a = sys.argv[1:]
    input_share = os.environ.get("INPUT_SHARE", os.path.join(RAIZ, "input_share"))
    if input_share and not os.path.isabs(input_share):
        input_share = os.path.join(RAIZ, input_share)
    modo = a[0] if a else "todo"
    codigo = 0
    if modo in ("todo", "fuentes"):
        fallos, ncat, nped = comprobar_fuentes()
        for f in fallos:
            print("FALLO fuentes:", f)
        print("h605 fuentes: %s (%d ficheros catalogados, %d literales del kernel)" %
              ("MAL" if fallos else "OK", ncat, nped))
        codigo |= 1 if fallos else 0
    if modo == "imagen":
        rest = [x for x in a[1:] if not x.startswith("--")]
        if not rest:
            sys.exit(__doc__)
        publica = "--publica" in a
        for r in rest:
            if not publica and not hay_input_share(input_share):
                print("h605 imagen: AVISO: sin INPUT_SHARE (%r): no se comprueba %s" % (input_share, r))
                continue
            fallos, avisos, n = comprobar_imagen(r, publica, input_share)
            for x in avisos:
                print("AVISO imagen:", x)
            for f in fallos:
                print("FALLO imagen:", f)
            print("h605 imagen %s: %s (%d ficheros de firmware comprobados%s)" %
                  (r, "MAL" if fallos else ("OK" if n else "SIN COMPROBAR"), n, ", solo públicos" if publica else ""))
            codigo |= 1 if fallos else 0
    elif modo == "todo":
        r = os.path.join(RAIZ, "build", "ramdisk.sgfs")
        if hay_input_share(input_share) and os.path.isfile(r):
            fallos, avisos, n = comprobar_imagen(r, False, input_share)
            for x in avisos:
                print("AVISO imagen:", x)
            for f in fallos:
                print("FALLO imagen:", f)
            print("h605 imagen %s: %s (%d ficheros)" % (r, "MAL" if fallos else "OK", n))
            codigo |= 1 if fallos else 0
        else:
            print("h605 imagen: AVISO: sin INPUT_SHARE o sin build/ramdisk.sgfs: parte de imagen omitida")
    sys.exit(codigo)


if __name__ == "__main__":
    main()
