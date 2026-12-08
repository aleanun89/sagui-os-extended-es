# SPDX-License-Identifier: GPL-3.0-only
"""xfs_linux.py - un Linux pequeño en QEMU para escribir y ensuciar discos XFS en las pruebas
(h621, D623), sin root en el PC.

El kernel de Ubuntu (paquetes linux-image y linux-modules), su módulo xfs.ko y busybox se bajan
con `apt-get download` (no hace falta sudo) y se guardan en ~/.local/saguitools/linux-xfs. No van
dentro de SaguiOS: son herramientas del PC, como xfsprogs (D446), y solo se ejecutan en la máquina
virtual de la prueba.

- `disponible()`: True si se pudo preparar todo (si no, la prueba se salta esa parte y lo dice).
- `rodar(imagens, guion, segundos)`: arranca el Linux con las imágenes como /dev/vda, /dev/vdb...
  y ejecuta `guion` (sh de busybox). Devuelve la salida de la consola serie. Para ensuciar el
  diario de verdad, el guion monta, escribe y llama a `xfs_godown /mnt 1` (tools/xfs_godown.c):
  el diario queda en el disco y los metadatos no.
"""
import glob
import os
import shutil
import subprocess
import tempfile

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIR = os.path.expanduser("~/.local/saguitools/linux-xfs")
PAQUETES = ["linux-image-6.8.0-151-generic", "linux-modules-6.8.0-151-generic", "busybox-static", "zstd"]


def _kernel():
    k = sorted(glob.glob(os.path.join(DIR, "root/boot/vmlinuz-*")))
    return k[-1] if k else None


def _preparar():
    os.makedirs(DIR, exist_ok=True)
    if not _kernel():
        r = subprocess.run(["apt-get", "download"] + PAQUETES, cwd=DIR, capture_output=True, text=True, timeout=600)
        if r.returncode != 0:
            return "apt-get download falló: " + r.stderr[-300:]
        for deb in glob.glob(os.path.join(DIR, "*.deb")):
            subprocess.run(["dpkg-deb", "-x", deb, os.path.join(DIR, "root")], check=True)
    zstd = os.path.join(DIR, "root/usr/bin/zstd")
    for nome in ("xfs.ko", "libcrc32c.ko"):
        dst = os.path.join(DIR, nome)
        if os.path.exists(dst):
            continue
        src = glob.glob(os.path.join(DIR, "root/lib/modules/*/kernel/**/" + nome + ".zst"), recursive=True)
        if not src or not os.path.exists(zstd):
            return "no está " + nome
        subprocess.run([zstd, "-qdf", src[0], "-o", dst], check=True)
    god = os.path.join(DIR, "xfs_godown")
    fonte = os.path.join(RAIZ, "tools/xfs_godown.c")
    if not os.path.exists(god) or os.path.getmtime(god) < os.path.getmtime(fonte):
        r = subprocess.run(["gcc", "-static", "-O1", "-o", god, fonte], capture_output=True, text=True)
        if r.returncode != 0:
            return "no compila xfs_godown: " + r.stderr[-300:]
    if not _kernel() or not os.path.exists(os.path.join(DIR, "root/usr/bin/busybox")):
        return "falta el kernel o busybox"
    return None


_motivo = []


def disponible():
    if not _motivo:
        try:
            _motivo.append(_preparar())
        except Exception as e:  # noqa: BLE001
            _motivo.append(str(e))
    return _motivo[0] is None


def motivo():
    disponible()
    return _motivo[0]


def _cpio(entradas):
    """Un archivo cpio «newc» con [(nombre, modo, datos, rdev_mayor, rdev_menor)]."""
    out = bytearray()
    ino = 1
    for nome, modo, dados, ma, mi in entradas + [("TRAILER!!!", 0, b"", 0, 0)]:
        n = nome.encode() + b"\0"
        cab = "070701" + "".join("%08X" % x for x in (ino, modo, 0, 0, 1, 0, len(dados), 0, 0, ma, mi, len(n), 0))
        out += cab.encode() + n
        out += b"\0" * ((4 - len(out) % 4) % 4)
        out += dados
        out += b"\0" * ((4 - len(out) % 4) % 4)
        ino += 1
    return bytes(out)


INIT = """#!/bin/busybox sh
/bin/busybox --install -s /bin
mount -t proc p /proc
mount -t sysfs s /sys
mount -t devtmpfs d /dev
insmod /libcrc32c.ko
insmod /xfs.ko
mkdir -p /mnt /mnt2 /tmp
echo ===INICIO===
sh /guion.sh
echo "===FIN $?==="
sync
poweroff -f
"""


def rodar(imagens, guion, segundos=180):
    if not disponible():
        raise RuntimeError("Linux de pruebas no disponible: " + str(motivo()))
    ler = lambda p: open(p, "rb").read()  # noqa: E731
    ent = [("bin", 0o40755, b"", 0, 0), ("dev", 0o40755, b"", 0, 0), ("proc", 0o40755, b"", 0, 0),
           ("sys", 0o40755, b"", 0, 0), ("mnt", 0o40755, b"", 0, 0), ("dev/console", 0o20600, b"", 5, 1),
           ("init", 0o100755, INIT.encode(), 0, 0),
           ("bin/busybox", 0o100755, ler(os.path.join(DIR, "root/usr/bin/busybox")), 0, 0),
           ("bin/xfs_godown", 0o100755, ler(os.path.join(DIR, "xfs_godown")), 0, 0),
           ("xfs.ko", 0o100644, ler(os.path.join(DIR, "xfs.ko")), 0, 0),
           ("libcrc32c.ko", 0o100644, ler(os.path.join(DIR, "libcrc32c.ko")), 0, 0),
           ("guion.sh", 0o100644, guion.encode(), 0, 0)]
    with tempfile.TemporaryDirectory() as t:
        initrd = os.path.join(t, "initrd")
        open(initrd, "wb").write(_cpio(ent))
        qemu = shutil.which("qemu-system-x86_64") or os.path.expanduser("~/.local/saguitools/bin/qemu-system-x86_64")
        cmd = [qemu, "-m", "768", "-nographic", "-no-reboot", "-kernel", _kernel(), "-initrd", initrd,
               "-append", "console=ttyS0 panic=-1 quiet loglevel=4"]
        if os.access("/dev/kvm", os.R_OK | os.W_OK):
            cmd += ["-enable-kvm", "-cpu", "host"]
        for im in imagens:
            cmd += ["-drive", "file=%s,if=virtio,format=raw,cache=writeback" % im]
        try:
            r = subprocess.run(cmd, capture_output=True, timeout=segundos, stdin=subprocess.DEVNULL)
            saida = r.stdout.decode("latin-1", "replace")
        except subprocess.TimeoutExpired as e:
            saida = (e.stdout or b"").decode("latin-1", "replace") + "\n===TIEMPO AGOTADO==="
    return saida


if __name__ == "__main__":
    import sys
    if not disponible():
        print("no disponible:", motivo())
        sys.exit(1)
    print(rodar(sys.argv[2:], open(sys.argv[1]).read()))
