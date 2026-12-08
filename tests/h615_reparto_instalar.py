#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H615 (D617) - el reparto del instalador: por defecto todo en «/» y carpetas con su propio sitio.

Desde una live (la raíz en SAGUI-RAIZ, con el cargador UEFI en /sistema/efi), con «instalar» en el terminal:

V. Validación (antes de tocar nada): una carpeta del sistema (/etc), el disco de arranque, una partición nueva demasiado
   pequeña, dos particiones nuevas con GPT (el kernel ve cuatro) y una reserva mayor que medio disco se niegan, y
   el disco de destino no cambia ni un byte.
A. BIOS, disco vacío, por defecto: MBR con SaguiOS y la extendida con SAGUI-RAIZ como única lógica hasta el final del
   disco (menos de 8 GB: sin reserva); sin SAGUI-DATOS ni más particiones; el resumen no tiene nada de 0 MB. Arranca
   solo: «/» es la raíz con escritura, /home no es un montaje (está en la raíz), /jogos lleva los juegos de la base;
   lo escrito en /home y en /jogos sigue tras reiniciar; «particiones ampliar /home» dice que /home está en la raíz;
   e2fsck limpio. Reinstalar encima sin --formatear-home se niega (la raíz de antes lleva /home) y no cambia nada.
B. BIOS con carpetas: «--montar /home=256 --montar /jogos=hdc --reserva 64»: /home es una lógica SAGUI-DATOS de
   256 MB, la raíz la última, 64 MB libres al final fuera de la extendida; el segundo disco lleva una tabla MBR con
   una partición ext2 «SG<id>-JOGOS» con los juegos de la base; /etc/fstab de la raíz las monta por etiqueta. Arranca
   con los dos discos (el de juegos pasa a llamarse hdb): /home y /jogos montados, se escribe en los dos, persiste
   tras reiniciar y los tres ext2 quedan limpios.
C. UEFI (OVMF x64), el caso del HP: un disco con una GPT previa de cuatro particiones (EFI, MSR, datos FAT32 y
   recuperación) se borra entera: el resumen las nombra todas «(todo en una GPT)» y no dice 0 MB; la GPT nueva es
   ESP, SaguiOS y SAGUI-RAIZ hasta el final; arranca por UEFI, escribe en /home y persiste.
D. UEFI con carpetas: «--montar /home=200 --montar /jogos=hdc»: GPT con ESP, SaguiOS, /home y la raíz; el segundo
   disco para /jogos; arranca por UEFI con los dos y monta las dos carpetas.
E. El reparto de antes: «--clasico» crea SAGUI-DATOS (y la raíz) como siempre y el disco arranca y monta /home de su
   partición (las instalaciones de antes siguen arrancando; h387 K prueba además una de la 8.5.3).
F, G. UEFI/GPT todo en /, con la cuenta ana (F) y con sagui (G), copiando preferencias, clave SSH y documentos de una
   sesión cuyo /home tiene además compartido/ y sagui/: /home de root 0755, /home/compartido root 1777, /home/<cuenta>
   0700 de la cuenta solo con lo suyo, /etc/usuarios y /etc/migracion-home; arranca y ssh con la clave copiada entra
   como esa cuenta, que ve su carpeta como /home.
"""
import json
import os
import re
import subprocess
import sys
import time
import hashlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import (Maquina, verificar, imagem_de_teste, extrair_particao, particoes_img, e2fsck, debugfs,  # noqa: E402
                  FalhaTeste, BUILD, SAIDA)

UEFI_DIR = os.path.join(BUILD, "boot", "uefi")
MB = 1024 * 1024
ESP = "C12A7328-F81F-11D2-BA4B-00A0C93EC93B"
LINUX = "0FC63DAF-8483-4772-8E79-3D69D8477DE4"


def disco_vazio(nome, mb):
    img = os.path.join(SAIDA, nome + ".img")
    if os.path.exists(img):
        os.remove(img)
    with open(img, "wb") as f:
        f.truncate(mb * MB)
    return img


def rotulo_ext2(img, ini):
    with open(img, "rb") as f:
        f.seek(ini * 512 + 1024)
        sb = f.read(136)
    if sb[56:58] != b"\x53\xef":
        return None
    return sb[120:136].split(b"\0")[0].decode("latin-1", "replace")


def gpt(img):
    r = subprocess.run(["sfdisk", "--json", img], capture_output=True, text=True)
    t = json.loads(r.stdout)["partitiontable"]
    return t, [(p["start"], p["size"], p["type"].upper()) for p in t["partitions"]]


def reiniciar(m):
    m.digitar("reiniciar\n", 0.04)
    fim = time.time() + 90
    while m.proc.poll() is None and time.time() < fim:
        time.sleep(0.5)


def esperar_prompt(m, rot, tempo=300):
    fim = time.time() + tempo
    while "sagui:/$" not in m.serial():
        if "no puede arrancar por UEFI" in m.serial() or time.time() > fim:
            print(m.serial()[-3000:])
            raise FalhaTeste(f"{rot}: no se llegó al terminal")
        time.sleep(0.5)


def sha(img):
    h = hashlib.sha256()
    with open(img, "rb") as f:
        for b in iter(lambda: f.read(1 << 20), b""):
            h.update(b)
    return h.hexdigest()


def montagens(m):
    """{punto: (dispositivo, tipo)} según «mount»."""
    out = m.comando("mount")
    r = {}
    for mm in re.finditer(r"^\s*(\S+)\s+en\s+(\S+)\s+tipo\s+(\S+)", out, re.M):
        r[mm.group(2)] = (mm.group(1), mm.group(3))
    return r, out


def instalar(m, args, rot, tempo=2400):
    out = m.comando(f"instalar {args}", tempo)
    verificar("SaguiOS instalado en" in out and "verificado" in out, f"{rot}: «instalar {args}» termina y verifica ({out.strip()[-500:]})")
    plano = re.search(r"^\s+SaguiOS \d.*$", out, re.M)   # la línea del reparto (descrever_plano)
    verificar(plano and not re.search(r"\b0 MB\b", plano.group(0)), f"{rot}: el resumen no tiene particiones de 0 MB ({plano.group(0).strip() if plano else '?'})")
    return out


def comprobar_arranque(dest, rot, extras=(), firmware=None, home_propio=False, jogos_propio=False):
    """Arranca el disco instalado, comprueba los montajes, escribe, reinicia y comprueba que sigue."""
    marca = f"h615-{rot}-{int(time.time())}"
    extras = list(extras)
    for vez in (1, 2):
        with Maquina(f"h615-{rot}-arranca{vez}", "ide", imagem=dest, snapshot=False, firmware=firmware, extras=extras,
                     memoria="512M") as m:
            esperar_prompt(m, f"{rot} (arranque {vez})")
            s = m.serial()
            verificar(re.search(r"\[RAIZ\] hda\d+ \(LABEL=SAGUI-RAIZ, ext2\) montada en / \[rw\]", s),
                      f"{rot} ({vez}): arranca del disco instalado con su raíz (rw)")
            mt, out = montagens(m)
            if vez == 1:
                print(out)
            if home_propio:
                verificar("/home" in mt and mt["/home"][1].startswith("ext"), f"{rot} ({vez}): /home montado en su partición ({mt.get('/home')})")
            else:
                verificar("/home" not in mt, f"{rot} ({vez}): /home no es un montaje: está dentro de la raíz")
            if jogos_propio:
                verificar("/jogos" in mt and mt["/jogos"][1].startswith("ext") and mt["/jogos"][0].startswith("hdb"),
                          f"{rot} ({vez}): /jogos montado del segundo disco ({mt.get('/jogos')})")
            else:
                verificar("/jogos" not in mt, f"{rot} ({vez}): /jogos no es un montaje: está dentro de la raíz")
            verificar("chip8" in m.comando("ls /jogos"), f"{rot} ({vez}): /jogos lleva los juegos de la base")
            if vez == 1:
                m.comando(f"echo {marca} > /home/h615.txt")
                m.comando(f"echo {marca} > /jogos/h615.txt")
                m.comando("sync")
                if not home_propio:
                    out = m.comando("particiones ampliar /home")
                    verificar("dentro de la raíz" in out, f"{rot}: «particiones ampliar /home» dice que /home está en la raíz ({out.strip()[-200:]})")
            else:
                verificar(marca in m.comando("cat /home/h615.txt"), f"{rot}: lo escrito en /home sigue tras reiniciar")
                verificar(marca in m.comando("cat /jogos/h615.txt"), f"{rot}: lo escrito en /jogos sigue tras reiniciar")
            reiniciar(m)


def e2fsck_rotulos(img, rot, particoes=None):
    """e2fsck -fn de cada ext2 del disco (MBR o GPT); devuelve {etiqueta: (inicio, sectores)}."""
    if particoes is None:
        particoes = [(ini, q) for _n, tipo, ini, q in particoes_img(img) if tipo in (0x83, 0x0C)]
    r = {}
    for ini, q in particoes:
        e = rotulo_ext2(img, ini)
        if e is None:
            continue
        p = extrair_particao(img, ini, q // 2048, os.path.join(SAIDA, "h615-fsck.part"))
        cod, txt = e2fsck(p)
        verificar(cod == 0, f"{rot}: e2fsck de {e} limpio ({txt.strip().splitlines()[-1] if txt.strip() else ''})")
        r[e] = (ini, q)
    return r


def parte_v(m, dest):
    antes = sha(dest)
    for args, esperado, rot in (("hdb --montar /etc=100 -s", "es del sistema", "una carpeta del sistema"),
                                ("hdb --montar /home=hda -s", "disco de arranque", "el disco de arranque"),
                                ("hdb --montar /datos=8 -s", "al menos 16 MB", "una partición nueva demasiado pequeña"),
                                ("hdb --gpt --montar /home=64 --montar /datos=64 -s", "cuatro primeras", "dos nuevas con GPT"),
                                ("hdb --reserva 100000 -s", "mitad del disco", "una reserva enorme")):
        out = m.comando(f"instalar {args}", 120)
        verificar(esperado in out and "instalado" not in out, f"V: se niega {rot} ({out.strip()[-200:]})")
    verificar(sha(dest) == antes, "V: el disco de destino no ha cambiado")


def parte_a(origem):
    dest = disco_vazio("h615-a", 1536)
    with Maquina("h615-a-inst", "ide", imagem=origem, extras=["-drive", f"file={dest},if=ide,index=1,format=raw"]) as m:
        esperar_prompt(m, "A (origen)")
        parte_v(m, dest)
        out = instalar(m, "hdb -s", "A")
        verificar("Reparto: todo en / (SAGUI-RAIZ" in out and "/home incluido" in out, "A: el resumen dice «todo en /»")
        # reinstalar encima: la SAGUI-RAIZ de antes lleva /home dentro; sin --formatear-home no se toca
        antes = sha(dest)
        out = m.comando("instalar hdb -s", 300)
        verificar("--formatear-home" in out and "instalado en" not in out, f"A: reinstalar no borra la raíz con /home sin --formatear-home ({out.strip()[-250:]})")
        verificar(sha(dest) == antes, "A: el disco instalado no ha cambiado")
    ps = particoes_img(dest)
    print("    A:", ps)
    tipos = [(n, t) for n, t, _i, _q in ps]
    verificar(tipos[0] == (1, 0xDA) and [t for _n, t in tipos[1:]] == [0x83], f"A: SaguiOS y una sola lógica ({tipos})")
    n, t, ini, q = ps[-1]
    verificar(rotulo_ext2(dest, ini) == "SAGUI-RAIZ", "A: la lógica es SAGUI-RAIZ")
    total = os.path.getsize(dest) // 512
    verificar(total - (ini + q) < 2048 * 2, f"A: la raíz llega al final del disco ({total - ini - q} sectores libres)")
    fs = e2fsck_rotulos(dest, "A")
    raiz = extrair_particao(dest, ini, q // 2048, os.path.join(SAIDA, "h615-a-raiz.part"))
    verificar(b"/home" in debugfs(raiz, "cat /etc/fstab") and not re.search(rb"^arranque\s+/home", debugfs(raiz, "cat /etc/fstab"), re.M),
              "A: el /etc/fstab de la raíz ya no monta «arranque» en /home (lo deja comentado)")
    verificar(b"leeme.txt" in debugfs(raiz, "ls -l /home/sagui") and re.search(rb"User:\s+1000\b", debugfs(raiz, "stat /home/sagui")),
              "A: /home dentro de la raíz; sagui en /home/sagui, suya y con su leeme")
    verificar("SAGUI-DATOS" not in fs, "A: no hay SAGUI-DATOS")
    comprobar_arranque(dest, "A")
    e2fsck_rotulos(dest, "A (tras usarlo)")
    os.remove(dest)


def parte_b(origem):
    dest = disco_vazio("h615-b", 1536)
    jogos = disco_vazio("h615-b-jogos", 256)
    extras = ["-drive", f"file={dest},if=ide,index=1,format=raw", "-drive", f"file={jogos},if=ide,index=2,format=raw"]
    with Maquina("h615-b-inst", "ide", imagem=origem, extras=extras) as m:
        esperar_prompt(m, "B (origen)")
        out = instalar(m, "hdb --montar /home=256 --montar /jogos=hdc --reserva 64 -s", "B")
        verificar("hdc entero" in out, "B: el resumen dice que el disco hdc se borra entero")
        idm = re.search(r"/jogos -> disco hdc \((SG[0-9A-F]{8}-JOGOS),", m.serial())
        verificar(idm, "B: la partición de /jogos lleva la etiqueta SG<id>-JOGOS")
    ps = particoes_img(dest)
    print("    B:", ps)
    rots = [(rotulo_ext2(dest, i), q) for _n, t, i, q in ps if t == 0x83]
    verificar([r for r, _q in rots] == ["SAGUI-DATOS", "SAGUI-RAIZ"] and rots[0][1] == 256 * 2048,
              f"B: lógicas: /home (SAGUI-DATOS, 256 MB) y la raíz la última ({rots})")
    total = os.path.getsize(dest) // 512
    ini, q = ps[-1][2], ps[-1][3]
    verificar(62 * 2048 <= total - (ini + q) <= 66 * 2048, f"B: 64 MB libres al final ({(total - ini - q) // 2048} MB)")
    with open(dest, "rb") as f:
        mbr = f.read(512)
    ext = [int.from_bytes(mbr[446 + 16 * k + 8:446 + 16 * k + 12], "little") + int.from_bytes(mbr[446 + 16 * k + 12:446 + 16 * k + 16], "little")
           for k in range(4) if mbr[446 + 16 * k + 4] in (0x05, 0x0F)]
    verificar(ext and ext[0] == ini + q, "B: la reserva queda fuera de la extendida (sin repartir)")
    pj = particoes_img(jogos)
    verificar(len(pj) == 1 and pj[0][1] == 0x83 and rotulo_ext2(jogos, pj[0][2]) == idm.group(1),
              f"B: el disco de juegos: una partición ext2 {idm.group(1)} ({pj})")
    pjp = extrair_particao(jogos, pj[0][2], pj[0][3] // 2048, os.path.join(SAIDA, "h615-b-jogos.part"))
    verificar(b"chip8" in debugfs(pjp, "ls /"), "B: los juegos de la base están en el disco de /jogos")
    raiz = extrair_particao(dest, ini, q // 2048, os.path.join(SAIDA, "h615-b-raiz.part"))
    fstab = debugfs(raiz, "cat /etc/fstab").decode("latin-1")
    verificar(re.search(r"^LABEL=SAGUI-DATOS\s+/home\s+auto\s+rw", fstab, re.M) and
              re.search(rf"^LABEL={idm.group(1)}\s+/jogos\s+auto\s+rw", fstab, re.M), "B: /etc/fstab de la raíz monta /home y /jogos por etiqueta")
    e2fsck_rotulos(dest, "B")
    e2fsck_rotulos(jogos, "B (juegos)")
    comprobar_arranque(dest, "B", extras=["-drive", f"file={jogos},if=ide,index=1,format=raw"], home_propio=True, jogos_propio=True)
    e2fsck_rotulos(dest, "B (tras usarlo)")
    e2fsck_rotulos(jogos, "B (juegos, tras usarlo)")
    os.remove(dest)
    os.remove(jogos)


def disco_hp(nome, mb=2048):
    """Como el SSD del HP: GPT con EFI (FAT32), MSR, datos (FAT32) y recuperación."""
    img = disco_vazio(nome, mb)
    subprocess.run(["sgdisk", "-Z", img], capture_output=True)
    subprocess.run(["sgdisk", "-a", "2048", "-n", "1:2048:+52M", "-t", "1:EF00", "-n", "2:0:+16M", "-t", "2:0C01",
                    "-n", f"3:0:+{mb - 52 - 16 - 300 - 4}M", "-t", "3:0700", "-n", "4:0:0", "-t", "4:2700", img],
                   check=True, capture_output=True)
    _t, ps = gpt(img)
    for k in (0, 2):
        ini, q, _ty = ps[k]
        p = os.path.join(SAIDA, f"{nome}.part")
        if os.path.exists(p):
            os.remove(p)
        with open(p, "wb") as f:
            f.truncate(q * 512)
        subprocess.run(["mkfs.vfat", "-F", "32", p], check=True, stdout=subprocess.DEVNULL)
        subprocess.run(["dd", f"of={img}", f"if={p}", "bs=512", f"seek={ini}", "conv=notrunc", "status=none"], check=True)
    return img


def parte_c(origem):
    dest = disco_hp("h615-c")
    with Maquina("h615-c-inst", "ide", imagem=origem, firmware="x64", memoria="512M",
                 extras=["-drive", f"file={dest},if=ide,index=1,format=raw"]) as m:
        esperar_prompt(m, "C (origen UEFI)")
        verificar("firmware=uefi-x64" in m.serial(), "C: el origen arrancó por UEFI x64")
        out = instalar(m, "hdb -s", "C")
        se_borra = re.search(r"Se borra: (.*)", out)
        print("    C:", se_borra.group(1) if se_borra else out[-600:])
        verificar(se_borra and all(f"hdb{k} (" in se_borra.group(1) for k in (1, 2, 3, 4)) and "(todo en una GPT)" in se_borra.group(1),
                  "C: el resumen nombra las cuatro particiones de la GPT que se borran")
        verificar("Tabla de particiones: GPT" in out and "Reparto: todo en /" in out, "C: GPT (arrancó por UEFI) y todo en /")
    t, ps = gpt(dest)
    print("    C:", ps)
    verificar([ty for _i, _q, ty in ps][0] == ESP and len(ps) == 3 and ps[2][2] == LINUX, f"C: GPT nueva: ESP, SaguiOS y la raíz ({ps})")
    verificar(rotulo_ext2(dest, ps[2][0]) == "SAGUI-RAIZ", "C: la tercera es SAGUI-RAIZ")
    verificar(t["lastlba"] - (ps[2][0] + ps[2][1]) < 2 * 2048, "C: la raíz llega al final del disco")
    e2fsck_rotulos(dest, "C", [(ps[2][0], ps[2][1])])
    comprobar_arranque(dest, "C", firmware="x64")
    os.remove(dest)


def parte_d(origem):
    dest = disco_vazio("h615-d", 1536)
    jogos = disco_vazio("h615-d-jogos", 200)
    extras = ["-drive", f"file={dest},if=ide,index=1,format=raw", "-drive", f"file={jogos},if=ide,index=2,format=raw"]
    with Maquina("h615-d-inst", "ide", imagem=origem, firmware="x64", memoria="512M", extras=extras) as m:
        esperar_prompt(m, "D (origen UEFI)")
        instalar(m, "hdb --montar /home=200 --montar /jogos=hdc -s", "D")
    _t, ps = gpt(dest)
    print("    D:", ps)
    verificar(len(ps) == 4 and [rotulo_ext2(dest, i) for i, _q, _t2 in ps[2:]] == ["SAGUI-DATOS", "SAGUI-RAIZ"] and ps[2][1] == 200 * 2048,
              f"D: GPT: ESP, SaguiOS, /home (200 MB) y la raíz la última ({ps})")
    e2fsck_rotulos(dest, "D", [(i, q) for i, q, _ty in ps[2:]])
    comprobar_arranque(dest, "D", firmware="x64", extras=["-drive", f"file={jogos},if=ide,index=1,format=raw"],
                       home_propio=True, jogos_propio=True)
    os.remove(dest)
    os.remove(jogos)


def parte_e(origem):
    dest = disco_vazio("h615-e", 1536)
    with Maquina("h615-e-inst", "ide", imagem=origem, extras=["-drive", f"file={dest},if=ide,index=1,format=raw"]) as m:
        esperar_prompt(m, "E (origen)")
        out = instalar(m, "hdb --clasico -s", "E")
        verificar("Reparto: todo en /" not in out, "E: con --clasico no es «todo en /»")
    rots = [rotulo_ext2(dest, i) for _n, t, i, _q in particoes_img(dest) if t == 0x83]
    verificar("SAGUI-DATOS" in rots and "SAGUI-RAIZ" in rots and rots[-1] == "SAGUI-DATOS", f"E: el reparto de antes ({rots})")
    with Maquina("h615-e-arranca", "ide", imagem=dest, snapshot=False, memoria="512M") as m:
        esperar_prompt(m, "E (arranque)")
        mt, _out = montagens(m)
        verificar("/home" in mt and mt["/home"][1].startswith("ext"), "E: el reparto de antes arranca y monta /home de SAGUI-DATOS")
        reiniciar(m)
    os.remove(dest)


def stat_de(img_part, ruta):
    st = debugfs(img_part, f"stat {ruta}").decode("latin-1")
    u, mo = re.search(r"User:\s+(\d+)", st), re.search(r"Mode:\s+0?([0-7]+)", st)
    return (int(u.group(1)), int(mo.group(1), 8)) if u and mo else None


def parte_cuentas(origem, conta):
    """F (ana) y G (sagui): UEFI, GPT y todo en /, con la configuración de la sesión copiada. /home de root 0755,
    /home/compartido root 1777, la cuenta en /home/<cuenta> (0700, uid 1000) solo con lo suyo (sin compartido ni una
    carpeta «sagui» dentro, sin /home/.ssh suelto), /etc/usuarios y /etc/migracion-home; arranca, el sshd deja entrar con
    la clave copiada como esa cuenta, que ve su carpeta como /home; y sin «Instalar SaguiOS» en el menú."""
    import h254_usuarios as h254
    rot = "F" if conta != "sagui" else "G"
    os.makedirs(h254.TRAB, exist_ok=True)
    chave = h254.gerar_chave(f"h615_{conta}")
    pub = open(chave + ".pub").read().strip()
    dest = disco_vazio(f"h615-{rot.lower()}", 1536)
    with Maquina(f"h615-{rot.lower()}-inst", "ide", imagem=origem, firmware="x64",
                 extras=["-drive", f"file={dest},if=ide,index=1,format=raw"]) as m:
        esperar_prompt(m, f"{rot} (origen)")
        for c in ("mkdir -p /home/.config /home/.ssh /home/compartido/modelos /home/sagui/.config",
                  "echo fondo=h615 > /home/.config/h615.conf", f"echo '{pub}' > /home/.ssh/authorized_keys",
                  "chmod 700 /home/.ssh", "chmod 600 /home/.ssh/authorized_keys", "echo doc615 > /home/doc615.txt",
                  "echo comun > /home/compartido/modelos/x.txt", "echo ajeno > /home/sagui/.config/ajeno"):
            m.comando(c)
        cuenta = f"--cuenta {conta} --clave-usuario clave615 " if conta != "sagui" else ""
        out = instalar(m, f"hdb {cuenta}--clave-root clave615 --sshd --copiar-config prefs,ssh,docs -s", rot)
    _t, ents = gpt(dest)
    verificar(len(ents) == 3, f"{rot}: GPT con ESP, SaguiOS y la raíz ({ents})")
    raiz = extrair_particao(dest, ents[2][0], ents[2][1] // 2048, os.path.join(SAIDA, f"h615-{rot.lower()}-raiz.part"))
    casa = f"/home/{conta}"
    verificar(stat_de(raiz, "/home") == (0, 0o755), f"{rot}: /home de root 0755 ({stat_de(raiz, '/home')})")
    verificar(stat_de(raiz, "/home/compartido") == (0, 0o1777), f"{rot}: /home/compartido de root 1777 ({stat_de(raiz, '/home/compartido')})")
    verificar(stat_de(raiz, casa) == (1000, 0o700), f"{rot}: {casa} de la cuenta (1000) y 0700 ({stat_de(raiz, casa)})")
    ls = debugfs(raiz, f"ls {casa}").decode("latin-1")
    verificar("doc615.txt" in ls and "compartido" not in ls and (conta == "sagui" or not re.search(r"\bsagui\b", ls)),
              f"{rot}: en {casa} los documentos, sin compartido ni la carpeta de otra cuenta ({ls.split()})")
    verificar(b"fondo=h615" in debugfs(raiz, f"cat {casa}/.config/h615.conf"), f"{rot}: las preferencias en {casa}/.config")
    verificar(pub.encode() in debugfs(raiz, f"cat {casa}/.ssh/authorized_keys"), f"{rot}: la clave SSH en {casa}/.ssh")
    verificar(stat_de(raiz, f"{casa}/sagui") is None and stat_de(raiz, f"{casa}/compartido") is None and stat_de(raiz, "/home/.ssh") is None,
              f"{rot}: nada de /home/sagui de la sesión ni un /home/.ssh suelto")
    usu = debugfs(raiz, "cat /etc/usuarios").decode("latin-1")
    verificar(re.search(rf"^{conta}:1000:1000:/home/{conta}:", usu, re.M), f"{rot}: /etc/usuarios con /home/{conta}")
    verificar(debugfs(raiz, "cat /etc/migracion-home").startswith(b"hecha"), f"{rot}: /etc/migracion-home hecha")
    porta = h254.puerto_libre()
    with Maquina(f"h615-{rot.lower()}-arranca", "ide", imagem=dest, snapshot=False, firmware="x64", memoria="512M",
                 extras=["-nic", f"user,model=e1000,hostfwd=tcp:127.0.0.1:{porta}-:22"]) as m:
        fim = time.time() + 300
        while not re.search(r"escuchando en el puerto \d+", m.serial()) and time.time() < fim:
            time.sleep(1)
        s = m.serial()
        verificar(re.search(r"\[RAIZ\] hda\d+ \(LABEL=SAGUI-RAIZ, ext2\) montada en / \[rw\]", s), f"{rot}: arranca por UEFI con su raíz")
        verificar("/home: de root" in s or "/home: de root (cada cuenta" in s, f"{rot}: el kernel ve /home de root (cada cuenta en su carpeta)")
        r = h254.ssh(porta, chave, conta, "id; cat /home/doc615.txt; cat /home/.config/h615.conf; ls /home/compartido")
        verificar(f"uid=1000({conta})".encode() in r.stdout and b"doc615" in r.stdout and b"fondo=h615" in r.stdout,
                  f"{rot}: ssh con la clave copiada entra como {conta} y ve su carpeta como /home ({r.stdout!r} {r.stderr!r})")
        verificar(b"modelos" in r.stdout, f"{rot}: y /home/compartido es la común")
    os.remove(dest)


def main():
    partes = sys.argv[1:] or ["a", "b", "c", "d", "e", "f", "g"]
    origem = imagem_de_teste("", ["--vesa", "--console", "--uefi", UEFI_DIR])
    for p in partes:
        print(f"== H615 parte {p.upper()}")
        if p in ("f", "g"):
            parte_cuentas(origem, "ana" if p == "f" else "sagui")
            continue
        {"a": parte_a, "b": parte_b, "c": parte_c, "d": parte_d, "e": parte_e}[p](origem)
    print("H615 OK")


if __name__ == "__main__":
    main()
