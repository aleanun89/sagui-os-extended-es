#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H620 (D622) - ext3 y ext4 completos: formatear, índice htree mantenido y discos de Linux reciente.

Parte "anfitrion" (en el PC, sin QEMU):
  - userland/libsagui/formatacao.c compilado para el PC (tests/recursos/redimensao_anfitriao) formatea ext3 y
    ext4 de 8 MB a 2,2 GB (bloques de 1 y 4 KB): "e2fsck -fn" limpio, características y diario por "dumpe2fs";
  - sobre un ext3 y un ext4 formateados así, el arnés de tests/ext34_unidad.c (kernel/fs/ext2.c con un disco
    simulado) hace una carga (carpetas, archivos, fragmentados, renombrar, truncar) con cortes de luz y
    "e2fsck -fn" en cada estado: todos limpios;
  - htree: carpetas con 3000 entradas indexadas por "e2fsck -D" (hash half_md4, tea y legacy; bloques de 1 y 4 KB):
    el kernel añade miles de entradas, borra y renombra; "e2fsck -fn" limpio, la carpeta SIGUE con índice y
    tiene todas las entradas.
Parte "qemu": un pendrive con dos particiones sin formato (SaguiOS las formatea en ext3 y ext4 con "particiones
  formatear"), un ext4 de mkfs por defecto con una carpeta de 2500 entradas indexada (más orphan_file) y un ext3 de
  mkfs por defecto. En los cuatro, desde SaguiOS: árboles de archivos, una carpeta con 3000 entradas, copias de
  binarios, y en el tercero 2000 entradas más en la carpeta indexada. En el anfitrión: "e2fsck -fn" limpio, sumas
  de lo escrito (debugfs) y el índice htree. Después un corte: se mata el QEMU en mitad de una escritura grande y el
  volumen se reproduce con Linux (e2fsck) y con SaguiOS (diario al montar), los dos limpios.

Uso: h620_ext34_formatear.py [anfitrion] [qemu]
"""
import hashlib
import os
import re
import shutil
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import (Maquina, verificar, imagem_console, criar_disco, extrair_particao, e2fsck, debugfs,  # noqa: E402
                  pendrive_qemu, DEBUGFS, E2FSCK, SAIDA, RAIZ)

DUMPE2FS = shutil.which("dumpe2fs") or "/usr/sbin/dumpe2fs"


def dumpe2fs(img):
    return subprocess.run([DUMPE2FS, "-h", img], capture_output=True, text=True).stdout


def nomes(p, pasta):
    """Los nombres de una carpeta (debugfs "ls -p"), con "." y ".."."""
    t = debugfs(p, f"ls -p {pasta}").decode("latin-1")
    # (las entradas con inodo 0 son huecos de entradas borradas que debugfs enseña a veces)
    return [l.split("/")[5] for l in t.splitlines() if l.startswith("/") and l.split("/")[1] != "0"]


def fsck_ok(img, rotulo):
    cod, txt = e2fsck(img)
    if cod:
        print(txt[-3000:])
    verificar(cod == 0, f"{rotulo}: e2fsck -fn limpio")


# ------------------------------------------------------------ parte anfitrión

def compilar():
    d = os.path.join(SAIDA, "h620-anfitriao")
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    rec = os.path.join(RAIZ, "tests", "recursos", "redimensao_anfitriao")
    shutil.copy(os.path.join(rec, "sagui.h"), d)
    shutil.copy(os.path.join(RAIZ, "userland", "inc", "particoes.h"), d)
    fmt = os.path.join(d, "redimensao")
    r = subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-I", d, "-o", fmt, os.path.join(rec, "principal.c"),
                        os.path.join(RAIZ, "userland", "libsagui", "redimensao.c"),
                        os.path.join(RAIZ, "userland", "libsagui", "formatacao.c")], capture_output=True, text=True)
    verificar(r.returncode == 0, "[anfitrión] compila formatacao.c para el PC\n" + r.stderr)
    uni = os.path.join(d, "ext34_unidad")
    r = subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Wno-unused-function", "-fsanitize=address,undefined",
                        "-include", os.path.join(RAIZ, "tests", "ext34_simulado.h"), "-I", os.path.join(RAIZ, "kernel", "inc"),
                        "-o", uni, os.path.join(RAIZ, "tests", "ext34_unidad.c"),
                        os.path.join(RAIZ, "kernel", "fs", "jbd2.c"), os.path.join(RAIZ, "kernel", "lib", "crc32c.c")],
                       capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, "[anfitrión] compila el arnés ext34_unidad\n" + r.stderr)
    return fmt, uni, d


def formatear(fmt, img, mb, tipo, rotulo="PRUEBA"):
    with open(img, "wb") as f:
        f.truncate(mb << 20)
    r = subprocess.run([fmt, f"formatear-{tipo}", img, rotulo], capture_output=True, text=True)
    verificar(r.returncode == 0, f"[anfitrión] formatear {tipo} {mb} MB: {r.stdout.strip()}{r.stderr[-300:]}")


def anfitrion():
    fmt, uni, d = compilar()
    img = os.path.join(d, "v.img")
    # 1. e2fsck de lo formateado
    for tipo in ("ext3", "ext4"):
        for mb in (8, 20, 64, 300, 1100, 2200):
            formatear(fmt, img, mb, tipo)
            fsck_ok(img, f"[anfitrión] {tipo} de {mb} MB")
        e = dumpe2fs(img)
        verificar("has_journal" in e and "Journal inode:            8" in e, f"[anfitrión] {tipo}: diario interno (inodo 8)")
        verificar(("extent" in e) == (tipo == "ext4") and ("metadata_csum" in e) == (tipo == "ext4"),
                  f"[anfitrión] {tipo}: extents y metadata_csum solo en ext4")
        verificar(re.search(r"Journal start:\s+0", e) is not None, f"[anfitrión] {tipo}: diario vacío")
    # 2. el kernel sobre volúmenes formateados por SaguiOS, con cortes de luz
    for tipo, mb in (("ext3", 16), ("ext4", 16), ("ext4", 700)):
        formatear(fmt, img, mb, tipo)
        t = os.path.join(d, f"cortes-{tipo}-{mb}")
        os.makedirs(t, exist_ok=True)
        r = subprocess.run([uni, "cortes", img, t, E2FSCK, "cortes" if mb < 100 else "sin-cortes", "20"],
                           capture_output=True, text=True)
        resumo = next((x for x in r.stdout.splitlines() if x.startswith("cortes:")), "")
        print(r.stdout[-1500:], r.stderr[-1500:])
        verificar(r.returncode == 0 and "RESULTADO:" in r.stdout and ", 0 fallos" in r.stdout,
                  f"[anfitrión] {tipo} {mb} MB formateado por SaguiOS: carga y cortes de luz limpios {resumo}")
        shutil.rmtree(t, ignore_errors=True)
    # 2b. la transacción del diario se llena en mitad de un archivo grande (reloj parado: solo se confirma al llenarse):
    # antes se confirmaba a mitad de una operación y un corte dejaba un bloque asignado sin dueño
    formatear(fmt, img, 40, "ext4")
    t = os.path.join(d, "cortes-grande")
    os.makedirs(t, exist_ok=True)
    r = subprocess.run([uni, "cortes", img, t, E2FSCK, "cortes", "200"], capture_output=True, text=True,
                       env=dict(os.environ, RELOJ_LENTO="1", GRANDE="1"))
    print(r.stdout[-800:], r.stderr[-800:])
    verificar(r.returncode == 0 and ", 0 fallos" in r.stdout, "[anfitrión] ext4 40 MB con archivos grandes y el reloj parado: cortes de luz limpios")
    shutil.rmtree(t, ignore_errors=True)
    # 2c. TRIM con diario (D621/D622): descarta lo libre (en el arnés, a ceros) con la transacción abierta
    for tipo, opc in (("ext3", []), ("ext4", []), ("ext4", ["-b", "1024"])):
        a, b = os.path.join(d, "a.img"), os.path.join(d, "b.img")
        with open(a, "wb") as f:
            f.truncate(32 << 20)
        subprocess.run([shutil.which("mkfs." + tipo) or "/usr/sbin/mkfs." + tipo, "-q", "-F", *opc, a], check=True)
        r = subprocess.run([uni, "trim", a, b], capture_output=True, text=True)
        verificar(r.returncode == 0 and ", 0 fallos" in r.stdout, f"[trim] {tipo} {' '.join(opc)}: descartar con diario no rompe nada\n{r.stdout[-400:]}{r.stderr[-400:]}")
        fsck_ok(b, f"[trim] {tipo} {' '.join(opc)}")
    # 3. htree con tres hashes y dos tamaños de bloque
    raiz = os.path.join(d, "raiz")
    os.makedirs(os.path.join(raiz, "lista"))
    for i in range(3000):
        open(os.path.join(raiz, "lista", f"e{i:03d}"), "w").close()
    casos = [("ext4", [], None, 4000), ("ext4", ["-b", "1024"], None, 12000), ("ext4", [], "tea", 4000),
             ("ext3", [], "legacy", 4000), ("ext4", ["-O", "^metadata_csum"], None, 4000)]
    for tipo, opc, hash_alg, n in casos:
        nome = f"{tipo} {' '.join(opc)} {hash_alg or 'half_md4'}"
        a, b = os.path.join(d, "a.img"), os.path.join(d, "b.img")
        with open(a, "wb") as f:
            f.truncate(128 << 20)
        subprocess.run([shutil.which("mkfs." + tipo) or "/usr/sbin/mkfs." + tipo, "-q", "-F", "-N", "60000", *opc, "-d", raiz, a], check=True)
        if hash_alg:
            subprocess.run(["tune2fs", "-E", f"hash_alg={hash_alg}", a], capture_output=True)
        subprocess.run([E2FSCK, "-fyD", a], capture_output=True)
        verificar("Root node dump" in debugfs(a, "htree /lista").decode(), f"[htree] {nome}: /lista con índice antes")
        r = subprocess.run([uni, "htree", a, b, "lista", str(n)], capture_output=True, text=True)
        verificar(r.returncode == 0 and ", 0 fallos" in r.stdout, f"[htree] {nome}: el kernel añade {n}, borra y renombra\n{r.stdout[-500:]}{r.stderr[-500:]}")
        fsck_ok(b, f"[htree] {nome}")
        verificar("Root node dump" in debugfs(b, "htree /lista").decode(), f"[htree] {nome}: /lista sigue con índice")
        ls = nomes(b, "/lista")
        # 3000 antes (más "." y ".."), +n, -n/3 (los de i multiplo de 3), -10 de los e0xx (los que existían)
        verificar(len(ls) == 2 + 3000 + n - (n + 2) // 3 - 10 and "renombrado-00001" in ls and len(set(ls)) == len(ls),
                  f"[htree] {nome}: {len(ls)} entradas, sin repetidas, y lo renombrado está")
    shutil.rmtree(d, ignore_errors=True)


# ------------------------------------------------------------ parte qemu

def seq(a, b):
    return "".join(f"{i}\n" for i in range(a, b + 1)).encode()


def carga(m, pto, n_muchas=3000):
    out = ""
    out += m.comando(f"mkdir {pto}/d")
    out += m.comando(f"seq 1 4000 > {pto}/d/a.txt")
    out += m.comando(f"seq 1 120000 > {pto}/d/grande.txt", 120)
    out += m.comando(f"cp /bin/ls {pto}/d/ls", 60)
    out += m.comando(f"mkdir {pto}/arbol")
    out += m.comando(f"mkdir {pto}/arbol/uno")
    out += m.comando(f"echo hola > {pto}/arbol/uno/h.txt")
    out += m.comando(f"mv {pto}/arbol/uno {pto}/arbol/dos")
    out += m.comando(f"mkdir {pto}/muchas")
    out += m.comando(f"cd {pto}/muchas")
    # (xargs lee como mucho 8 KB de entrada: de 1500 en 1500 números)
    for a in range(1, n_muchas + 1, 1500):
        out += m.comando(f"seq {a} {min(a + 1499, n_muchas)} | xargs -n 100 touch", 240)
    out += m.comando("cd /")
    out += m.comando(f"md5sum {pto}/d/ls {pto}/d/a.txt")
    return out


def qemu():
    # volúmenes de mkfs por defecto (ext4 con orphan_file y una carpeta de 2500 entradas; ext3)
    arq4 = {f"lista/e{i:04d}": f"{i}\n" for i in range(2500)}
    arq4["viejo/b.txt"] = "de antes\n"

    def indexar(p):
        subprocess.run([E2FSCK, "-fyD", p], capture_output=True)

    particoes = [dict(tipo="raw", mb=32, rotulo="x"), dict(tipo="raw", mb=128, rotulo="x"),
                 dict(tipo="ext4", mb=48, rotulo="HOSTEXT4", arquivos=arq4, opcoes=["-O", "orphan_file"], depois=indexar),
                 dict(tipo="ext3", mb=24, rotulo="HOSTEXT3", arquivos={"viejo/b.txt": "de antes\n"})]
    tam = [32, 128, 48, 24]
    img, ini = criar_disco("h620-pen", particoes)
    p3 = extrair_particao(img, ini[2], tam[2])
    verificar("orphan_file" in dumpe2fs(p3) and "Root node dump" in debugfs(p3, "htree /lista").decode(),
              "partición 3: ext4 de mkfs con orphan_file y /lista (2500 entradas) con índice")
    extras = ["-device", "usb-ehci,id=ehci"] + pendrive_qemu(img)
    pontos = ["/e3", "/e4", "/e4b", "/e4c"]
    with Maquina("h620", "ide", imagem=imagem_console(), extras=extras) as m:
        m.esperar_serial("sagui:/$", 120)
        for k, (tipo, rot) in enumerate((("ext3", "SAGUI3"), ("ext4", "SAGUI4"))):
            out = m.comando(f"particiones formatear usb0p{k + 1} {tipo} {rot} -s", 300)
            verificar(f"formateada en {tipo}" in out, f"usb0p{k + 1}: formateada en {tipo} desde SaguiOS\n{out[-600:]}")
        for k, pto in enumerate(pontos):
            dev = f"usb0p{k + 1}"
            out = m.comando(f"mount -o rw {dev} {pto}")
            linhas = [x for x in out.splitlines() if x.strip().startswith(dev) and f"montado en {pto}" in x]
            verificar(linhas and not any("solo lectura" in x for x in linhas), f"{dev}: montado con escritura\n{out}")
            out = carga(m, pto)
            if k == 2:   # la carpeta con índice: 2000 entradas más, y borrar y renombrar
                out += m.comando(f"cd {pto}/lista")
                for a, b in ((10000, 10999), (11000, 11999), (12000, 12000)):
                    out += m.comando(f"seq {a} {b} | xargs -n 100 touch", 240)
                out += m.comando("rm e0100 e0200 e0300")
                out += m.comando("mv e0400 renombrado-0400")
                out += m.comando("cd /")
            verificar("solo lectura" not in out and "rror" not in out, f"{dev}: ninguna operación falla\n{out[-1500:]}")
            md5 = dict(reversed(l.split()[:2]) for l in out.splitlines() if re.match(r"^[0-9a-f]{32}\s", l))
            ls_guest = md5.get(f"{pto}/d/ls")
            if k == 0:
                md5_ls = ls_guest
            m.comando(f"umount {pto}")
            verificar(ls_guest and ls_guest == md5_ls, f"{dev}: md5 de la copia de /bin/ls dentro del guest ({ls_guest})")
        s = m.serial()
        verificar(len(re.findall(r"diario ordered", s)) >= 4, "los cuatro volúmenes se escriben con diario")
        verificar("Kernel panic" not in s and "PANICO" not in s, "sin pánicos")
    for k in range(4):
        p = extrair_particao(img, ini[k], tam[k], img + f".p{k}-depois")
        n = f"partición {k + 1}"
        fsck_ok(p, n)
        e = dumpe2fs(p)
        verificar("has_journal" in e, f"{n}: con diario")
        verificar(debugfs(p, "cat /d/a.txt") == seq(1, 4000), f"{n}: /d/a.txt (suma)")
        verificar(debugfs(p, "cat /d/grande.txt") == seq(1, 120000), f"{n}: /d/grande.txt (suma)")
        ls = hashlib.md5(debugfs(p, "cat /d/ls")).hexdigest()
        verificar(ls == md5_ls, f"{n}: /d/ls igual a lo que vio el guest")
        verificar(debugfs(p, "cat /arbol/dos/h.txt") == b"hola\n", f"{n}: /arbol/dos/h.txt (renombrada la carpeta)")
        muchas = nomes(p, "/muchas")
        verificar(len([x for x in muchas if x.isdigit()]) == 3000, f"{n}: /muchas con 3000 entradas ({len(muchas)})")
        if k < 2:
            verificar(("extent" in e) == (k == 1) and ("metadata_csum" in e) == (k == 1), f"{n}: formato de {'ext4' if k else 'ext3'}")
        if k == 2:
            lista = nomes(p, "/lista")
            verificar("Root node dump" in debugfs(p, "htree /lista").decode(), f"{n}: /lista sigue con índice htree")
            verificar(len(lista) == 2 + 2500 + 2001 - 3 and "renombrado-0400" in lista and "e0100" not in lista and "e0400" not in lista,
                      f"{n}: /lista con 2001 entradas más, 3 borradas y una renombrada ({len(lista)})")
        if k == 3:
            verificar(debugfs(p, "cat /viejo/b.txt") == b"de antes\n", f"{n}: lo de antes sigue ahí")

    # corte: se mata el QEMU en mitad de una escritura grande y se reproduce el diario
    with Maquina("h620-corte", "ide", imagem=imagem_console(), extras=extras) as m:
        m.esperar_serial("sagui:/$", 120)
        out = m.comando("mount -o rw usb0p2 /e4")
        verificar("montado en /e4" in out, "corte: usb0p2 montado con escritura")
        n0 = m.serial().count("sagui:")
        m.digitar("for i in 1 2 3 4; do seq 1 3000000 > /e4/corte$i.txt; done; cp /bin/ls /e4/d/ls2; echo hecho > /e4/fin.txt", 0.04)
        m.tecla("ret", 0.04)
        time.sleep(5)
        verificar(m.serial().count("hecho") == 1 and m.serial().count("sagui:") == n0,   # "hecho" solo en la línea tecleada
                  "corte: la escritura sigue en marcha cuando se mata el QEMU")
        m.proc.kill()
        m.proc.wait()
    cortado = img + ".cortado"
    shutil.copy(img, cortado)
    # con Linux: e2fsck reproduce el diario y el resultado es limpio
    pc = extrair_particao(cortado, ini[1], tam[1], cortado + ".linux")
    subprocess.run([E2FSCK, "-fy", pc], capture_output=True)
    fsck_ok(pc, "corte: tras reproducirlo e2fsck (Linux)")
    # con SaguiOS: se vuelve a montar (reproduce) y se comprueba
    with Maquina("h620-corte2", "ide", imagem=imagem_console(), extras=extras) as m:
        m.esperar_serial("sagui:/$", 120)
        out = m.comando("mount -o rw usb0p2 /e4")
        linhas = [x for x in out.splitlines() if x.strip().startswith("usb0p2") and "montado en /e4" in x]
        verificar(linhas and not any("solo lectura" in x for x in linhas), f"corte: usb0p2 vuelve a montarse con escritura\n{out}")
        verificar("diario reproducido" in m.serial(), "corte: SaguiOS reproduce el diario al montar")
        out = m.comando("echo despues > /e4/despues.txt")
        out += m.comando("cat /e4/despues.txt")
        verificar("despues" in out, "corte: se puede escribir tras reproducir el diario")
        m.comando("umount /e4")
        s = m.serial()
        verificar("diario reproducido" in s or "diario" in s, "corte: el kernel abre el diario")
        print(re.findall(r"\[EXT2\][^\n]*diario[^\n]*", s)[:5])
    pc = extrair_particao(img, ini[1], tam[1], img + ".sagui")   # el pendrive que SaguiOS volvió a montar
    fsck_ok(pc, "corte: tras volver a montar con SaguiOS")
    verificar(debugfs(pc, "cat /despues.txt") == b"despues\n", "corte: lo escrito tras el corte está")
    return 0


def main():
    partes = set(sys.argv[1:]) or {"anfitrion", "qemu"}
    if "anfitrion" in partes:
        anfitrion()
    if "qemu" in partes:
        qemu()
    print("H620: todo ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
