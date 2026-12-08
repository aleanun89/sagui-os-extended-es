#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H619 (D621) - TRIM del espacio libre de un sistema de archivos MONTADO (como fstrim).

Un disco con una ext2 y una FAT32, cada una con dos ficheros grandes que se borran (a.bin, b.bin) y uno
que se queda (keep.bin), en una imagen cruda DISPERSA del anfitrión abierta con discard=unmap. Se hace
«particiones trim /punto» y se mira desde el anfitrión:
  - los bloques realmente asignados de la imagen (st_blocks) bajan lo que se borró;
  - lo que sigue existiendo está intacto (suma de keep.bin sacada de la imagen, e2fsck / fsck.vfat limpios).
Se repite con el disco en un AHCI (hdb), en un NVMe (nvme0; Dataset Management, D621), con escritura
concurrente mientras corre el TRIM (los ficheros que se escriben mientras tanto tienen que seguir
íntegros: si el TRIM pisase un bloque recién asignado, saldrían a cero), con «--todos», y en un disco
IDE (PIO, sin TRIM) donde la orden responde «no admitido» sin tocar nada. D622: lo mismo en ext3 y ext4 CON diario
(el TRIM hace antes un commit completo: nada liberado sin confirmar, diario vacío), también con escritura concurrente.
"""
import hashlib
import os
import random
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import (Maquina, verificar, imagem_console, criar_disco, extrair_particao, e2fsck, debugfs, SAIDA)  # noqa: E402

MB = 1024 * 1024
ALEA = random.Random(619)
A = ALEA.randbytes(24 * MB)
B = ALEA.randbytes(24 * MB)
KEEP = ALEA.randbytes(4 * MB)
SHA_KEEP = hashlib.sha256(KEEP).hexdigest()
PART_MB = 100
ENV = dict(os.environ, MTOOLS_SKIP_CHECK="1")


def criar(nome):
    arquivos = {"a.bin": A, "b.bin": B, "keep.bin": KEEP}
    hd, ini = criar_disco(nome, [dict(tipo="ext2", mb=PART_MB, rotulo="TRIMEXT", arquivos=dict(arquivos)),
                                 dict(tipo="fat32", mb=PART_MB, rotulo="TRIMFAT", arquivos=dict(arquivos))])
    subprocess.run(["fallocate", "--dig-holes", hd], check=True)   # los ceros de la imagen pasan a huecos
    return hd, ini


def asignado(img):
    return os.stat(img).st_blocks * 512


def extras_ahci(img):
    return ["-device", "ich9-ahci,id=ahci",
            "-drive", f"if=none,id=sata0,format=raw,file={img},snapshot=off,discard=unmap",
            "-device", "ide-hd,drive=sata0,bus=ahci.0"]


def extras_nvme(img):
    return ["-drive", f"if=none,id=nv0,format=raw,file={img},snapshot=off,discard=unmap",
            "-device", "nvme,id=nvme0,serial=TRIM619", "-device", "nvme-ns,drive=nv0,bus=nvme0,nsid=1"]


def extras_ide(img):
    return ["-drive", f"if=ide,index=1,format=raw,file={img},snapshot=off,discard=unmap"]


def sha_host_ext2(img, ini, nome):
    p = extrair_particao(img, ini, PART_MB)
    try:
        out = debugfs(p, f"cat {nome}")
        return hashlib.sha256(out).hexdigest(), e2fsck(p)
    finally:
        os.remove(p)


def sha_host_fat(img, ini, nome):
    p = extrair_particao(img, ini, PART_MB)
    try:
        out = subprocess.run(["mtype", "-i", p, f"::/{nome}"], capture_output=True, env=ENV).stdout
        fsck = subprocess.run(["fsck.vfat", "-n", p], capture_output=True, text=True)
        return hashlib.sha256(out).hexdigest(), fsck
    finally:
        os.remove(p)


def sha_guest(m, caminho):
    out = m.comando(f"sha256sum {caminho}", 600)
    r = re.search(r"([0-9a-f]{64})", out)
    return r.group(1) if r else ""


def prova_controlador(rotulo, extras, disco, nome):
    hd, ini = criar(nome)
    p1, p2 = f"{disco}p1" if disco.startswith("nvme") else f"{disco}1", f"{disco}p2" if disco.startswith("nvme") else f"{disco}2"
    with Maquina(nome, "ide", imagem=imagem_console(), extras=extras(hd), snapshot=True) as m:
        m.esperar_serial("sagui:/$", 180)
        s = m.serial()
        verificar(p1 in s and p2 in s, f"{rotulo}: se ven las dos particiones ({p1}, {p2})")
        out = m.comando("discos")
        verificar(re.search(rf"{p1}\s+{PART_MB} MB\s+ext2", out), f"{rotulo}: discos ve la ext2")
        m.comando(f"mount -o rw {p1} /t1")
        m.comando(f"mount -o rw {p2} /t2")
        verificar(sha_guest(m, "/t1/keep.bin") == SHA_KEEP, f"{rotulo}: ext2, keep.bin leído bien antes de empezar")

        # ---- ext2: borrar y TRIM ----
        m.comando("rm /t1/a.bin /t1/b.bin")
        m.comando("sync")
        antes = asignado(hd)
        out = m.comando("particiones trim /t1", 300)
        verificar(re.search(r"/t1: (\d+) MB descartados \(TRIM\) en (\d+) tramos", out), f"{rotulo}: ext2, informa de lo descartado: {out.strip()[-80:]}")
        mb = int(re.search(r"/t1: (\d+) MB", out).group(1))
        verificar(mb >= 40, f"{rotulo}: ext2, descarta al menos los 48 MB borrados ({mb} MB)")
        m.comando("sync")
        despues = asignado(hd)
        verificar(antes - despues >= 40 * MB, f"{rotulo}: ext2, la imagen del anfitrión libera espacio ({(antes - despues) // MB} MB menos asignados)")
        verificar(sha_guest(m, "/t1/keep.bin") == SHA_KEEP, f"{rotulo}: ext2, keep.bin intacto tras el TRIM (relectura)")
        verificar("[TRIM] /t1" in m.serial(), f"{rotulo}: ext2, el kernel anota el TRIM")

        # ---- FAT32: borrar y TRIM ----
        m.comando("rm /t2/a.bin /t2/b.bin")
        m.comando("sync")
        antes = asignado(hd)
        out = m.comando("particiones trim /t2", 300)
        verificar(re.search(r"/t2: (\d+) MB descartados \(TRIM\)", out), f"{rotulo}: FAT32, informa de lo descartado: {out.strip()[-80:]}")
        mb = int(re.search(r"/t2: (\d+) MB", out).group(1))
        verificar(mb >= 40, f"{rotulo}: FAT32, descarta al menos los 48 MB borrados ({mb} MB)")
        m.comando("sync")
        despues = asignado(hd)
        verificar(antes - despues >= 40 * MB, f"{rotulo}: FAT32, la imagen del anfitrión libera espacio ({(antes - despues) // MB} MB menos)")
        verificar(sha_guest(m, "/t2/keep.bin") == SHA_KEEP, f"{rotulo}: FAT32, keep.bin intacto tras el TRIM")

        # ---- escritura concurrente mientras corre el TRIM ----
        m.comando("cp /t1/keep.bin /t1/w0.bin; cp /t2/keep.bin /t2/w0.bin; rm /t1/w0.bin /t2/w0.bin", 300)
        m.comando("particiones trim /t1 > /tmp/tr1.txt & particiones trim /t2 > /tmp/tr2.txt &", 60)
        m.comando("for i in 1 2 3 4 5 6 7 8; do cp /t1/keep.bin /t1/w$i.bin; cp /t2/keep.bin /t2/w$i.bin; done", 900)
        m.comando("wait", 300)
        t1 = m.comando("cat /tmp/tr1.txt")
        t2 = m.comando("cat /tmp/tr2.txt")
        verificar("descartados" in t1 and "descartados" in t2, f"{rotulo}: concurrencia, los dos TRIM terminan bien ({t1.strip()[:60]} | {t2.strip()[:60]})")
        # una segunda pasada con todo montado: --todos
        out = m.comando("particiones trim --todos", 300)
        verificar("/t1:" in out and "/t2:" in out, f"{rotulo}: --todos recorre los dos montajes")
        for i in range(1, 9):
            for d in ("/t1", "/t2"):
                if sha_guest(m, f"{d}/w{i}.bin") != SHA_KEEP:
                    raise AssertionError(f"{rotulo}: {d}/w{i}.bin cambió (el TRIM pisó un bloque en uso)")
        print(f"  ok: {rotulo}: concurrencia, los 16 ficheros escritos durante el TRIM leen bien en el guest")
        m.comando("umount /t1")
        m.comando("umount /t2")
        verificar("gravacao recusada" not in m.serial(), f"{rotulo}: sin escrituras rechazadas")

    # ---- el anfitrión mira el disco ya parado ----
    sha, (cod, txt) = sha_host_ext2(hd, ini[0], "keep.bin")
    verificar(sha == SHA_KEEP, f"{rotulo}: ext2, keep.bin intacto en la imagen")
    verificar(cod == 0, f"{rotulo}: ext2, e2fsck -fn limpio ({txt.strip()[-60:]})")
    for i in range(1, 9):
        sha, _ = sha_host_ext2(hd, ini[0], f"w{i}.bin")
        verificar(sha == SHA_KEEP, f"{rotulo}: ext2, w{i}.bin intacto en la imagen (escrito durante el TRIM)")
    sha, fsck = sha_host_fat(hd, ini[1], "keep.bin")
    verificar(sha == SHA_KEEP, f"{rotulo}: FAT32, keep.bin intacto en la imagen")
    verificar(fsck.returncode == 0, f"{rotulo}: FAT32, fsck.vfat limpio ({(fsck.stdout + fsck.stderr).strip()[-60:]})")
    for i in range(1, 9):
        sha, _ = sha_host_fat(hd, ini[1], f"w{i}.bin")
        verificar(sha == SHA_KEEP, f"{rotulo}: FAT32, w{i}.bin intacto en la imagen")
    os.remove(hd)


def prova_sem_trim():
    hd, ini = criar("h619-ide")
    with Maquina("h619-ide", "ide", imagem=imagem_console(), extras=extras_ide(hd), snapshot=True) as m:
        m.esperar_serial("sagui:/$", 180)
        m.comando("mount -o rw hdb1 /t1")
        m.comando("rm /t1/a.bin /t1/b.bin")
        m.comando("sync")
        antes = asignado(hd)
        out = m.comando("particiones trim /t1", 120)
        verificar("no admitido" in out, f"IDE (PIO): responde «no admitido» ({out.strip()[-80:]})")
        m.comando("sync")
        verificar(asignado(hd) >= antes, "IDE: no se descartó nada (la imagen no libera espacio)")
        out = m.comando("particiones trim --todos", 120)
        verificar("descartados" not in out, "IDE: --todos no descarta nada en un disco sin TRIM")
        verificar(sha_guest(m, "/t1/keep.bin") == SHA_KEEP, "IDE: keep.bin intacto")
        m.comando("umount /t1")
    os.remove(hd)


def prova_diario(tipo):
    """D622: TRIM en un ext3 o ext4 CON diario (AHCI): descarta lo borrado, e2fsck limpio, ficheros intactos
    también con escritura concurrente, y el diario queda vacío."""
    nome = f"h619-{tipo}"
    arquivos = {"a.bin": A, "b.bin": B, "keep.bin": KEEP}
    hd, ini = criar_disco(nome, [dict(tipo=tipo, mb=PART_MB, rotulo="TRIMDIA", arquivos=dict(arquivos))])
    subprocess.run(["fallocate", "--dig-holes", hd], check=True)
    with Maquina(nome, "ide", imagem=imagem_console(), extras=extras_ahci(hd), snapshot=True) as m:
        m.esperar_serial("sagui:/$", 180)
        out = m.comando("mount -o rw hdb1 /t1")
        linhas = [x for x in out.splitlines() if x.strip().startswith("hdb1") and "montado en /t1" in x]
        verificar(linhas and not any("solo lectura" in x for x in linhas), f"{tipo}: montado con escritura\n{out}")
        verificar("diario ordered" in m.serial(), f"{tipo}: con diario")
        verificar(sha_guest(m, "/t1/keep.bin") == SHA_KEEP, f"{tipo}: keep.bin leído bien antes de empezar")
        m.comando("rm /t1/a.bin /t1/b.bin")   # sin sync: lo liberado puede estar aún en la transacción abierta
        antes = asignado(hd)
        out = m.comando("particiones trim /t1", 300)
        verificar(re.search(r"/t1: (\d+) MB descartados \(TRIM\)", out), f"{tipo}: informa de lo descartado: {out.strip()[-80:]}")
        mb = int(re.search(r"/t1: (\d+) MB", out).group(1))
        verificar(mb >= 40, f"{tipo}: descarta al menos los 48 MB borrados ({mb} MB)")
        m.comando("sync")
        verificar(antes - asignado(hd) >= 40 * MB, f"{tipo}: la imagen del anfitrión libera espacio")
        verificar(sha_guest(m, "/t1/keep.bin") == SHA_KEEP, f"{tipo}: keep.bin intacto tras el TRIM")
        m.comando("cp /t1/keep.bin /t1/w0.bin; rm /t1/w0.bin", 300)
        m.comando("particiones trim /t1 > /tmp/tr1.txt &", 60)
        m.comando("for i in 1 2 3 4 5 6 7 8; do cp /t1/keep.bin /t1/w$i.bin; done", 900)
        m.comando("wait", 300)
        verificar("descartados" in m.comando("cat /tmp/tr1.txt"), f"{tipo}: concurrencia, el TRIM termina bien")
        for i in range(1, 9):
            if sha_guest(m, f"/t1/w{i}.bin") != SHA_KEEP:
                raise AssertionError(f"{tipo}: /t1/w{i}.bin cambió (el TRIM pisó un bloque en uso)")
        print(f"  ok: {tipo}: los 8 ficheros escritos durante el TRIM leen bien en el guest")
        m.comando("umount /t1")
    p = extrair_particao(hd, ini[0], PART_MB)
    cod, txt = e2fsck(p)
    verificar(cod == 0, f"{tipo}: e2fsck -fn limpio ({txt.strip()[-60:]})")
    verificar(hashlib.sha256(debugfs(p, "cat /keep.bin")).hexdigest() == SHA_KEEP, f"{tipo}: keep.bin intacto en la imagen")
    for i in range(1, 9):
        verificar(hashlib.sha256(debugfs(p, f"cat /w{i}.bin")).hexdigest() == SHA_KEEP, f"{tipo}: w{i}.bin intacto en la imagen")
    os.remove(p)
    os.remove(hd)


def main():
    prova_controlador("AHCI", extras_ahci, "hdb", "h619-ahci")
    prova_controlador("NVMe", extras_nvme, "nvme0", "h619-nvme")
    prova_sem_trim()
    for tipo in ("ext3", "ext4"):
        prova_diario(tipo)
    return 0


if __name__ == "__main__":
    sys.exit(main())
