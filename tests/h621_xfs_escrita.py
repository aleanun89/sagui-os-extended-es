#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H621 (D623) - XFS: reproducir el diario y escribir (fase 2 de docs/xfs.md).

Imágenes hechas en el PC con mkfs.xfs. El driver del kernel corre primero en el PC
(tools/xfs_anfitriao.c, orden «guion»); después, en QEMU, desde el shell de SaguiOS.
  A  -m reflink=0,rmapbt=0: unas 4000 operaciones al azar (carpetas, ficheros de 0 a 1,5 MB
     escritos a trozos y con huecos, truncar, borrar, renombrar ficheros y carpetas) y una carpeta
     con 3000 entradas (forma node); después se borra todo. Tras cada paso: xfs_repair -n limpio,
     el árbol y cada fichero iguales al modelo, y el XFS de Linux lee lo mismo;
  B  mkfs por defecto (reflink y rmapbt): con -o rw se monta en solo lectura y no cambia un byte;
  C  diario sucio de verdad (Linux escribe y se corta con xfs_godown): SaguiOS lo reproduce; si
     puede escribir, sigue escribiendo; xfs_repair -n limpio y Linux lee lo mismo;
  D  en QEMU: mount -o rw, mkdir, crear, añadir, copiar, renombrar, borrar, umount; en el PC
     xfs_repair -n limpio y los contenidos esperados.
El Linux de las comprobaciones (tests/xfs_linux.py) es opcional: sin él esa parte se salta.
Sin xfsprogs la prueba no aplica y sale con 0.
"""
import hashlib
import os
import random
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_console, extrair_particao, SAIDA  # noqa: E402
import xfs_lib as X  # noqa: E402
import xfs_linux  # noqa: E402
from h446_xfs import anfitriao, disco  # noqa: E402

MB = 320
SEM_RL = ["-m", "reflink=0,rmapbt=0"]


def mkfs(caminho, opcoes):
    if os.path.exists(caminho):
        os.remove(caminho)
    with open(caminho, "wb") as f:
        f.truncate(MB * 1024 * 1024)
    subprocess.run(["mkfs.xfs", "-q", "-f"] + opcoes + [caminho], check=True)


def limpo(img, que):
    cod, txt = X.repair(img)
    verificar(cod == 0, f"xfs_repair -n limpio: {que}" + ("" if cod == 0 else ": " + txt[-700:]))


class Modelo:
    """Lo que tiene que haber en el volumen, y las órdenes de «guion» que lo hacen."""

    def __init__(self, semente, dados):
        self.rnd = random.Random(semente)
        self.dados = dados
        self.arqs, self.dirs = {}, {""}
        self.n = 0
        os.makedirs(dados, exist_ok=True)

    def conteudo(self, tam):
        self.n += 1
        p = os.path.join(self.dados, "c%d" % self.n)
        b = self.rnd.randbytes(tam)
        open(p, "wb").write(b)
        return p, b

    def nome(self):
        r = self.rnd
        return r.choice(["a", "bb", "fichero", "x" * r.randint(1, 60), "n%d" % r.randint(0, 99999)]) + str(r.randint(0, 999))

    def poner(self, n, tam, pos=0):
        p, b = self.conteudo(tam)
        nb = bytearray(self.arqs.get(n, b""))
        if pos > len(nb) and b:   # escribir 0 bytes no alarga el fichero
            nb += b"\0" * (pos - len(nb))
        nb[pos:pos + len(b)] = b
        self.arqs[n] = bytes(nb)
        return "poner %s %s %d" % (p, n, pos)

    def muchos(self, pasta, k):
        self.dirs.add(pasta)
        lin = ["mkdir " + pasta]
        for i in range(k):
            lin.append(self.poner("%s/e%05d_%s" % (pasta, i, "y" * (i % 30)), self.rnd.randint(0, 300)))
        return lin

    def azar(self, nops, fixas=()):
        r, lin = self.rnd, []
        for _ in range(nops):
            op = r.random()
            d = r.choice(sorted(self.dirs))
            pre = d + "/" if d else ""
            if op < 0.15:
                if d.count("/") >= 10:   # «arbol» de xfs_anfitriao baja 16 niveles como mucho
                    continue
                n = pre + self.nome()
                if n not in self.dirs and n not in self.arqs:
                    lin.append("mkdir " + n)
                    self.dirs.add(n)
            elif op < 0.45:
                n = pre + self.nome()
                if n in self.dirs:
                    continue
                if self.arqs and r.random() < 0.3:
                    n = r.choice(sorted(self.arqs))
                tam = r.choice([0, 1, 100, 4095, 4096, 4097, 20000, 300000, 1500000])
                pos = r.randint(0, len(self.arqs[n]) + 10000) if n in self.arqs and r.random() < 0.6 else 0
                lin.append(self.poner(n, tam, pos))
            elif op < 0.55 and self.arqs:
                n = r.choice(sorted(self.arqs))
                b = self.arqs[n]
                t = r.choice([0, 1, 4096, 5000, len(b) // 2, len(b) + 7000])
                lin.append("truncar %s %d" % (n, t))
                self.arqs[n] = b[:t] if t <= len(b) else b + b"\0" * (t - len(b))
            elif op < 0.75 and self.arqs:
                n = r.choice(sorted(self.arqs))
                lin.append("rm " + n)
                del self.arqs[n]
            elif op < 0.85 and self.arqs:
                n = r.choice(sorted(self.arqs))
                d2 = r.choice(sorted(self.dirs))
                m = (d2 + "/" if d2 else "") + self.nome()
                if m not in self.arqs and m not in self.dirs:
                    lin.append("mv %s %s" % (n, m))
                    self.arqs[m] = self.arqs.pop(n)
            elif op < 0.92:
                vaz = [x for x in self.dirs if x and x not in fixas and not any(y.startswith(x + "/") for y in list(self.arqs) + list(self.dirs))]
                if vaz:
                    x = r.choice(sorted(vaz))
                    lin.append("rmdir " + x)
                    self.dirs.discard(x)
            else:
                cand = [x for x in self.dirs if x and x not in fixas]
                if not cand:
                    continue
                x, d2 = r.choice(sorted(cand)), r.choice(sorted(self.dirs))
                m = (d2 + "/" if d2 else "") + self.nome()
                prof = max(y.count("/") - x.count("/") for y in self.dirs if y == x or y.startswith(x + "/"))
                if d2 == x or d2.startswith(x + "/") or m in self.arqs or m in self.dirs or d2.count("/") + prof >= 11:
                    continue
                lin.append("mv %s %s" % (x, m))
                p = x + "/"
                self.dirs = {(m + y[len(x):]) if (y == x or y.startswith(p)) else y for y in self.dirs}
                self.arqs = {((m + k[len(x):]) if k.startswith(p) else k): v for k, v in self.arqs.items()}
        return lin

    def tudo_fora(self):
        """Borrar todo: los ficheros y las carpetas de dentro hacia fuera."""
        lin = ["rm " + n for n in sorted(self.arqs)]
        lin += ["rmdir " + d for d in sorted(self.dirs - {""}, key=lambda x: -x.count("/"))]
        self.arqs, self.dirs = {}, {""}
        return lin


def guion(xa, img, linhas):
    r = subprocess.run([xa, img, "-w", "guion"], input="\n".join(linhas) + "\n", capture_output=True, text=True,
                       encoding="latin-1")
    return r


def comparar(xa, img, mod, que):
    r = subprocess.run([xa, img, "arbol"], capture_output=True, text=True, encoding="latin-1")
    dirs, arqs = set(), set()
    for l in r.stdout.splitlines():
        t, _, cam = l.split(" ", 2)
        (dirs if t == "d" else arqs).add(cam)
    verificar(dirs == mod.dirs - {""} and arqs == set(mod.arqs),
              f"{que}: el árbol es el esperado ({len(dirs)} carpetas, {len(arqs)} ficheros)")
    nomes = sorted(mod.arqs)
    out = subprocess.run([xa, img, "lote"], input=("\n".join(nomes) + "\n").encode("latin-1"), capture_output=True).stdout
    pos, mal = 0, []
    for n in nomes:
        e = out.index(b"\n", pos)
        t = int(out[pos:e])
        pos = e + 1
        c = out[pos:pos + max(t, 0)]
        pos += max(t, 0)
        if c != mod.arqs[n]:
            mal.append(n)
    verificar(not mal, f"{que}: los {len(nomes)} ficheros con el contenido esperado" + ("" if not mal else ": " + " ".join(mal[:5])))


def linux_md5(img):
    """El XFS de Linux monta el volumen (reproduce el diario si hace falta) y suma cada fichero:
    (terminó bien y sin quejas, {ruta: md5})."""
    g = ("mount -o ro /dev/vda /mnt || exit 3\ncd /mnt && find . -type f | sort | while read f; do md5sum \"$f\"; done\n"
         "cd /\numount /mnt\ndmesg | grep -i 'xfs.*\\(corrupt\\|error\\|bad\\)'\ntrue\n")
    out = xfs_linux.rodar([img], g, 600)
    corpo = out.split("===INICIO===")[-1].split("===FIN")[0]
    vistos = {}
    for l in corpo.splitlines():
        if len(l) > 36 and re.match(r"[0-9a-f]{32}  \./", l):
            vistos[l[36:].strip()] = l[:32]
    return "===FIN 0===" in out and "orrupt" not in corpo, vistos


def linux_le(img, mod, que):
    if not xfs_linux.disponible():
        print(f"  (sin el Linux de pruebas: {xfs_linux.motivo()}; no se comprueba {que} con Linux)")
        return
    ok, vistos = linux_md5(img)
    esp = {n: hashlib.md5(b).hexdigest() for n, b in mod.arqs.items()}
    verificar(ok and vistos == esp, f"{que}: el XFS de Linux lo monta y lee lo mismo ({len(vistos)} ficheros)" +
              ("" if vistos == esp else ": distintos " + " ".join(sorted(k for k in set(vistos) | set(esp) if vistos.get(k) != esp.get(k))[:5])))


def ler_todos(xa, img, nomes):
    out = subprocess.run([xa, img, "lote"], input=("\n".join(nomes) + "\n").encode("latin-1"), capture_output=True).stdout
    pos, res = 0, {}
    for n in nomes:
        e = out.index(b"\n", pos)
        t = int(out[pos:e])
        pos = e + 1
        res[n] = out[pos:pos + max(t, 0)] if t >= 0 else None
        pos += max(t, 0)
    return res


def main():
    if not X.hay_xfsprogs():
        print("H621: no aplica (no hay xfsprogs: bash tools/entorno-local.sh)")
        return 0
    os.makedirs(SAIDA, exist_ok=True)
    xa = anfitriao()
    dados = os.path.join(SAIDA, "h621-dados")
    shutil.rmtree(dados, ignore_errors=True)

    # ---- A: escritura al azar sobre un mkfs sin reflink ni rmapbt
    va = os.path.join(SAIDA, "h621-a.vol")
    mkfs(va, SEM_RL)
    livres0 = X.campos(va, "sb 0", "p fdblocks")["fdblocks"]   # (texto)
    mod = Modelo(621, dados)
    r = guion(xa, va, mod.muchos("grande", 3000) + mod.azar(1500, fixas=("grande",)))
    verificar(r.returncode == 0 and "lectura y escritura" in r.stderr,
              "A: se monta para escribir y el guion no da errores" + ("" if r.returncode == 0 else ": " + r.stdout[-500:]))
    limpo(va, "A tras el guion")
    verificar(X.forma_pasta(va, "/grande") in ("node", "btree"), "A: la carpeta de 3000 entradas está en forma node")
    comparar(xa, va, mod, "A")
    log = subprocess.run(["xfs_logprint", "-t", va], capture_output=True, text=True).stdout
    verificar("CLEAN" in log, "A: xfs_logprint ve el diario limpio tras desmontar")
    linux_le(va, mod, "A")
    lin = mod.azar(1500, fixas=("grande",))
    borr = sorted(n for n in mod.arqs if n.startswith("grande/"))[:2000]
    lin += ["rm " + n for n in borr]
    for n in borr:
        del mod.arqs[n]
    r = guion(xa, va, lin)
    verificar(r.returncode == 0, "A: segundo guion (1500 operaciones y 2000 borrados en la carpeta grande)"
              + ("" if r.returncode == 0 else ": " + r.stdout[-500:]))
    limpo(va, "A tras borrar 2000 entradas de la carpeta grande")
    comparar(xa, va, mod, "A (2)")
    r = guion(xa, va, mod.tudo_fora())
    verificar(r.returncode == 0, "A: se borra todo" + ("" if r.returncode == 0 else ": " + r.stdout[-500:]))
    limpo(va, "A vacío")
    c1 = X.campos(va, "sb 0", "p fdblocks icount ifree inodesize blocksize")
    # los trozos de inodos se quedan (como con ikeep), y algún bloque de árbol de más de un nivel
    trozos = (int(c1["icount"]) - 64) * int(c1["inodesize"]) // int(c1["blocksize"])
    falta = int(livres0) - int(c1["fdblocks"]) - trozos
    verificar(int(c1["icount"]) - int(c1["ifree"]) == 3, "A: vacío, solo quedan los 3 inodos de mkfs")
    verificar(0 <= falta <= 64, f"A: vacío, vuelven los bloques libres ({c1['fdblocks']} de {livres0}; "
              f"{trozos} en trozos de inodos, {falta} en árboles)")

    # ---- B: con reflink y rmapbt, solo lectura
    vb = os.path.join(SAIDA, "h621-b.vol")
    mkfs(vb, [])
    antes = hashlib.sha256(open(vb, "rb").read()).hexdigest()
    r = guion(xa, vb, ["mkdir nueva"])
    verificar("ERR 1 mkdir: -16" in r.stdout and "reflink" in r.stderr, "B: con reflink/rmapbt se monta en solo lectura y se dice por qué")
    verificar(hashlib.sha256(open(vb, "rb").read()).hexdigest() == antes, "B: el volumen no cambió ni un byte")

    # ---- C: diario sucio hecho por Linux
    if xfs_linux.disponible():
        vc = os.path.join(SAIDA, "h621-c.vol")
        mkfs(vc, SEM_RL)
        g = ("mount /dev/vda /mnt || exit 3\nmkdir -p /mnt/d1/d2\n"
             "for i in $(seq 1 300); do echo \"linea $i\" > /mnt/d1/f$i; done\n"
             "dd if=/dev/zero of=/mnt/d1/d2/grande bs=64k count=40 2>/dev/null\n"
             "echo hola > /mnt/hola.txt\nsync\n"
             "for i in $(seq 1 50); do echo \"otra $i\" > /mnt/d1/g$i; done\nmv /mnt/hola.txt /mnt/d1/adios.txt\n"
             "xfs_godown /mnt 1\numount /mnt\n")
        out = xfs_linux.rodar([vc], g, 300)
        verificar("===FIN" in out, "C: Linux escribió y cortó el volumen (xfs_godown)")
        log = subprocess.run(["xfs_logprint", "-t", vc], capture_output=True, text=True).stdout
        verificar("CLEAN" not in log, "C: el diario quedó sucio")
        # lo que ve Linux al reproducir su propio diario (en una copia) es la referencia
        vc2 = vc + ".linux"
        shutil.copyfile(vc, vc2)
        ok, ref = linux_md5(vc2)
        os.remove(vc2)
        verificar(ok and len(ref) == 352, f"C: Linux reproduce su diario en una copia ({len(ref)} ficheros)")
        r = subprocess.run([xa, vc, "-w", "montar"], capture_output=True, text=True, encoding="latin-1")
        escreve = "lectura y escritura" in r.stderr
        verificar(r.returncode == 0 and ("reproducido" in r.stderr), "C: SaguiOS reproduce el diario al montar" +
                  (" y lo deja en el disco" if escreve else " (en memoria; solo lectura)"))
        lidos = ler_todos(xa, vc, sorted(ref))
        mal = [n for n in ref if lidos[n] is None or hashlib.md5(lidos[n]).hexdigest() != ref[n]]
        verificar(not mal, "C: tras reproducir, SaguiOS lee lo mismo que Linux" + ("" if not mal else ": " + " ".join(mal[:5])))
        mc = Modelo(6210, dados)
        mc.dirs |= {"d1", "d1/d2"}
        mc.arqs = dict(lidos)
        comparar(xa, vc, mc, "C tras reproducir")
        if escreve:
            limpo(vc, "C tras reproducir")
            r = guion(xa, vc, mc.azar(300))
            verificar(r.returncode == 0, "C: se sigue escribiendo tras reproducir")
            limpo(vc, "C tras escribir")
            comparar(xa, vc, mc, "C")
        linux_le(vc, mc, "C")

    # ---- D: en QEMU
    vd = os.path.join(SAIDA, "h621-d.vol")
    mkfs(vd, SEM_RL)
    md = Modelo(6211, dados)
    r = guion(xa, vd, md.muchos("lista", 200) + md.azar(100, fixas=("lista",)))
    verificar(r.returncode == 0, "D: volumen preparado en el PC")
    lista = sorted(n for n in md.arqs if n.startswith("lista/") and n.count("/") == 1)
    n_lista = len(lista) + len([d for d in md.dirs if d.startswith("lista/") and d.count("/") == 1])
    l_cp, l_mv, l_rm = lista[5], lista[0], lista[1]
    img, ini = disco("h621", [vd], True)
    extras = ["-drive", f"file={img},if=ide,index=1,format=raw"]
    with Maquina("h621", "ide", imagem=imagem_console(), extras=extras) as m:
        m.esperar_serial("sagui:/$", 180)
        out = m.comando("mount hdb1 /xa")
        verificar("(xfs, solo lectura) montado en /xa" in out, "sin -o rw, XFS se monta en solo lectura")
        out = m.comando("echo x > /xa/no.txt")
        verificar("solo lectura" in out, "en solo lectura no se escribe")
        m.comando("umount /xa")
        out = m.comando("mount -o rw hdb1 /xa")
        verificar("(xfs) montado en /xa" in out, "mount -o rw: XFS para escribir")
        out = m.comando("mount")
        verificar("tipo xfs (lectura y escritura" in out, "mount lista xfs en lectura y escritura")
        m.comando("mkdir /xa/nueva")
        m.comando("mkdir /xa/nueva/sub")
        m.comando("echo hola desde SaguiOS > /xa/nueva/hola.txt")
        m.comando("echo segunda linea >> /xa/nueva/hola.txt")
        m.comando(f"cp /xa/{l_cp} /xa/nueva/sub/copia")
        m.comando(f"mv /xa/{l_mv} /xa/nueva/movido")
        m.comando(f"rm /xa/{l_rm}")
        out = m.comando("ls /xa/lista | conta", 120)
        verificar(f"{n_lista - 2} líneas" in out, f"ls de la carpeta tras mover y borrar ({n_lista - 2})")
        out = m.comando("cat /xa/nueva/hola.txt")
        verificar("hola desde SaguiOS" in out and "segunda linea" in out, "crear y añadir")
        out = m.comando("df")
        verificar(re.search(r"hdb1\s+xfs\s", out), "df con el XFS escrito")
        out = m.comando("umount /xa")
        verificar("rror" not in out, "umount sin errores")
    p = extrair_particao(img, ini[0], MB, img + ".p")
    limpo(p, "D tras escribir desde SaguiOS en QEMU")
    md.dirs |= {"nueva", "nueva/sub"}
    md.arqs["nueva/hola.txt"] = b"hola desde SaguiOS\nsegunda linea\n"
    md.arqs["nueva/sub/copia"] = md.arqs[l_cp]
    md.arqs["nueva/movido"] = md.arqs.pop(l_mv)
    del md.arqs[l_rm]
    comparar(xa, p, md, "D")
    linux_le(p, md, "D")
    for f in (va, vb, vd, img, p, os.path.join(SAIDA, "h621-c.vol")):
        if os.path.exists(f):
            os.remove(f)
    shutil.rmtree(dados, ignore_errors=True)
    return 0


if __name__ == "__main__":
    sys.exit(main())
