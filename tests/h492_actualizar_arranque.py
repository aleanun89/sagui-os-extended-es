#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H492 (D492) - «actualizar-arranque»: cambiar la zona de arranque de una máquina por SSH, sin regrabar.

Parte A (anfitrión): tools/extraer_arranque.py saca la zona de una imagen (MBR, cabecera, etapa 2, kernel,
  ramdisk y los EBR), la relee con --info y rechaza un extracto estropeado.
Parte B (QEMU, mejor con KVM; la máquina SÍ reinicia, sin -no-reboot, como un portátil):
  imagen A persistente (live con SAGUI-PERSIST y /home en FAT32) con sshd y la clave de prueba (D418);
  imagen B igual con un kernel distinto (la línea «[BOOT] firmware=BIOS» en vez de «bios»); imagen C con
  otra tabla de particiones.
  1. tools/actualizar_remoto.sh con C: se niega («tabla de particiones») y no cambia nada (no reinicia).
  2. tools/actualizar_remoto.sh con B y un fichero de usuario para /apps: escribe, reinicia, vuelve el
     SSH con la cabecera nueva y arranca el kernel de B; /home y el fichero copiado siguen.
  3. «actualizar-arranque --volver --si --reiniciar»: vuelve el kernel de A; /home sigue.
  4. tools/actualizar_remoto.sh --probar con el extracto de B: kernel de prueba de D392 (una vez): arranca B
     y el reinicio siguiente vuelve A solo.
"""
import os
import shutil
import socket
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import verificar, RAIZ, SAIDA, BUILD, opcoes_ramdisk, qemu_binario, FalhaTeste  # noqa: E402

TRAB = os.path.join(SAIDA, "h492")
KERNEL = os.path.join(BUILD, "kernel.bin")
MARCA_A = b"[BOOT] firmware=bios\n"
MARCA_B = b"[BOOT] firmware=BIOS\n"
EXTRAER = os.path.join(RAIZ, "tools", "extraer_arranque.py")
REMOTO = os.path.join(RAIZ, "tools", "actualizar_remoto.sh")


def run(*a, **k):
    return subprocess.run(list(a), capture_output=True, text=True, errors="replace", **k)


def cab(img):
    with open(img, "rb") as f:
        f.seek(512)
        return f.read(512)


def preparar_conf():
    clave = os.path.join(TRAB, "clave")
    run("ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", "h492", "-f", clave)
    priv = os.path.join(TRAB, "privado")
    conf = os.path.join(TRAB, "conf")
    r = run("python3", os.path.join(RAIZ, "tools", "debug_conf.py"), "--salida", conf, "--clave", clave + ".pub", "--privado", priv)
    verificar(r.returncode == 0, "debug_conf.py prepara SAGUI-CONF con sshd y la clave\n" + r.stdout + r.stderr)
    return clave, os.path.join(priv, "known_hosts"), conf


def imagem(nome, kernel, conf, home_mb=40):
    saida = os.path.join(TRAB, nome + ".img")
    r = run("python3", os.path.join(RAIZ, "tools", "mkimagem.py"),
            "--mbr", os.path.join(BUILD, "boot", "mbr.bin"), "--estagio2", os.path.join(BUILD, "boot", "estagio2.bin"),
            "--kernel", kernel, "--kernel-elf", os.path.join(BUILD, "kernel.elf"), *opcoes_ramdisk(),
            "--saida", saida, "--vesa", "--conf-extra", conf, "--persist-mb", "32", "--home-mb", str(home_mb),
            "--home-fs", "fat32", "--sin-pedir-root", "--sin-migrar-home")
    verificar(r.returncode == 0, f"mkimagem hace la imagen {nome}\n{r.stdout[-800:]}{r.stderr[-800:]}")
    return saida


def puerto_libre():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def parte_a(img_b):
    z = os.path.join(TRAB, "b.sgza")
    r = run("python3", EXTRAER, img_b, "-o", z, "--nota", "h492 B")
    verificar(r.returncode == 0 and os.path.getsize(z) < 16 << 20, f"extraer_arranque.py saca la zona de B ({r.stdout}{r.stderr})")
    k = open(KERNEL, "rb").read().replace(MARCA_A, MARCA_B)
    import hashlib
    verificar(hashlib.sha256(k).hexdigest() in r.stdout, "dice el sha256 del kernel de la imagen")
    r = run("python3", EXTRAER, "--info", z)
    verificar(r.returncode == 0 and "h492 B" in r.stdout and "v" in r.stdout, f"--info relee el extracto ({r.stdout}{r.stderr})")
    with open(z, "rb") as f:
        d = bytearray(f.read())
    verificar(d[:8] == b"SGZONA1\0" and struct.unpack_from("<I", d, 12)[0] >= 2, "cabecera SGZONA1 con piezas (zona y EBR)")
    d[len(d) // 2] ^= 0x40
    mal = os.path.join(TRAB, "mal.sgza")
    open(mal, "wb").write(bytes(d))
    r = run("python3", EXTRAER, "--info", mal)
    verificar(r.returncode != 0 and "sha256" in r.stderr, "un extracto estropeado se rechaza por su sha256")
    return z


class Pc:
    """El QEMU de la máquina de pruebas: reinicia de verdad (sin -no-reboot) y el SSH por un puerto local."""

    def __init__(self, img, porta):
        self.img, self.porta = img, porta
        self.serial = os.path.join(TRAB, "pc.serial")

    def __enter__(self):
        if os.path.exists(self.serial):
            os.remove(self.serial)
        cmd = [qemu_binario(None), "-m", os.environ.get("SAGUI_MEM") or "1G", "-display", "none",
               "-serial", "file:" + self.serial, "-monitor", "none", "-machine", "vmport=off",
               "-drive", f"format=raw,file={self.img},if=ide,index=0",
               "-nic", f"user,model=e1000,hostfwd=tcp:127.0.0.1:{self.porta}-:22"]
        if os.environ.get("SAGUI_KVM") == "1":
            cmd += ["-accel", "kvm"]
        self.proc = subprocess.Popen(cmd, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        return self

    def __exit__(self, *a):
        self.proc.terminate()
        try:
            self.proc.wait(timeout=10)
        except subprocess.TimeoutExpired:
            self.proc.kill()
            self.proc.wait(timeout=10)

    def texto(self):
        try:
            with open(self.serial, "rb") as f:
                return f.read().decode("latin-1")
        except OSError:
            return ""

    def esperar(self, texto, vezes=1, tempo=240):
        fim = time.time() + tempo
        while time.time() < fim:
            if self.texto().count(texto) >= vezes:
                return
            if self.proc.poll() is not None:
                raise FalhaTeste(f"el QEMU terminó esperando {texto!r}")
            time.sleep(0.5)
        raise FalhaTeste(f"tiempo agotado esperando {texto!r} ({vezes} veces) en la serie")


def main():
    shutil.rmtree(TRAB, ignore_errors=True)
    os.makedirs(TRAB)
    clave, kh, conf = preparar_conf()
    k = open(KERNEL, "rb").read()
    verificar(k.count(MARCA_A) == 1, "el kernel lleva una vez «[BOOT] firmware=bios»")
    kb = os.path.join(TRAB, "kernel-b.bin")
    open(kb, "wb").write(k.replace(MARCA_A, MARCA_B))
    img_a = imagem("a", KERNEL, conf)
    img_b = imagem("b", kb, conf)
    img_c = imagem("c", kb, conf, home_mb=48)
    zona_b = parte_a(img_b)
    if "--sin-qemu" in sys.argv:
        print("H492 OK (sin QEMU)")
        return
    porta = puerto_libre()
    env = dict(os.environ, ACTUALIZAR_CLAVE=clave, ACTUALIZAR_KNOWN_HOSTS=kh, ACTUALIZAR_PUERTO=str(porta),
               ACTUALIZAR_PROGRAMA=os.path.join(BUILD, "userland", "bin", "actualizar-arranque"), ACTUALIZAR_ESPERA="300")
    base = ["ssh", "-p", str(porta), "-F", "/dev/null", "-i", clave, "-o", "IdentitiesOnly=yes", "-o", "IdentityAgent=none",
            "-o", "BatchMode=yes", "-o", "LogLevel=ERROR", "-o", f"UserKnownHostsFile={kh}", "-o", "StrictHostKeyChecking=yes",
            "-o", "ConnectTimeout=20", "-o", "ServerAliveInterval=5", "-o", "ServerAliveCountMax=4", "root@127.0.0.1"]

    def ssh(orden, tempo=120):
        try:
            return run(*base, orden, timeout=tempo)
        except subprocess.TimeoutExpired as e:   # un reinicio puede dejar la conexión colgada
            return subprocess.CompletedProcess(e.cmd, 255, (e.stdout or b"").decode("latin-1") if isinstance(e.stdout, bytes) else (e.stdout or ""), "")

    def esperar_ssh(pc, vezes):
        pc.esperar("sshd: escuchando", vezes)
        fim = time.time() + 120
        while time.time() < fim:
            if ssh("id", 30).returncode == 0:
                return
            time.sleep(2)
        raise FalhaTeste("el SSH no contesta")

    cab_a = cab(img_a)
    with Pc(img_a, porta) as pc:
        esperar_ssh(pc, 1)
        verificar(MARCA_A.decode().strip() in pc.texto() and MARCA_B.decode().strip() not in pc.texto(), "A arranca su kernel")
        r = ssh("echo dato-h492 > /home/h492.txt && sync && cat /home/h492.txt")
        verificar("dato-h492" in r.stdout, f"un fichero en /home ({r.stdout!r} {r.stderr!r})")

        # 1. Otra tabla de particiones: se niega sin tocar nada.
        r = run("bash", REMOTO, "127.0.0.1", img_c, env=env, timeout=600)
        print(r.stdout[-1500:], r.stderr[-800:])
        verificar(r.returncode != 0 and "tabla de particiones" in r.stdout + r.stderr, "C (otra tabla): actualizar_remoto.sh se niega")
        verificar("Hecho:" not in r.stdout, "C: no llega a escribir")
        time.sleep(3)
        verificar(cab(img_a) == cab_a and pc.texto().count("sshd: escuchando") == 1, "C: la cabecera del disco no cambia y no reinicia")
        r = ssh("actualizar-arranque --comprobar /tmp/actualizar-zona.sgza")
        verificar(r.returncode != 0 and "No se ha escrito nada" in r.stderr, f"C: --comprobar se niega igual ({r.stderr[-300:]!r})")

        # 2. B, con un fichero de usuario para /apps: reinicia y vuelve con el kernel de B.
        dato = os.path.join(TRAB, "h492-fichero.txt")
        open(dato, "w").write("fichero de usuario de h492\n")
        r = run("bash", REMOTO, "127.0.0.1", img_b, f"{dato}:/apps/h492-fichero.txt", env=env, timeout=900)
        print(r.stdout[-3000:], r.stderr[-800:])
        verificar(r.returncode == 0 and "actualizar_remoto: hecho" in r.stdout, "B: actualizar_remoto.sh termina bien")
        verificar(pc.texto().count("sshd: escuchando") >= 2 and MARCA_B.decode().strip() in pc.texto(),
                  "B: la máquina reinició y arrancó el kernel de B")
        c = cab(img_a)
        verificar(c[16:20] != cab_a[16:20] and c[256:] == bytes(256), "B: la cabecera apunta a otro sitio (A/B) y sin ranuras")
        r = ssh("cat /home/h492.txt /apps/h492-fichero.txt; ls /home/actualizar-arranque")
        verificar("dato-h492" in r.stdout and "fichero de usuario de h492" in r.stdout, f"B: /home y el fichero copiado siguen ({r.stdout!r})")
        verificar("anterior.sgza" in r.stdout and "historial.txt" in r.stdout, "B: la copia de la zona de A está en /home/actualizar-arranque")
        r = ssh("actualizar-arranque --estado")
        print(r.stdout)
        verificar("con la cabecera que hay ahora" in r.stdout and " actualizar hd" in r.stdout and "SUMA MAL" not in r.stdout,
                  "B: «--estado» dice que arrancó con la cabecera del disco y anota el cambio")

        # 3. --volver: vuelve el kernel de A.
        n_ssh = pc.texto().count("sshd: escuchando")
        r = ssh("actualizar-arranque --volver --si --reiniciar", 180)
        print(r.stdout[-1500:], r.stderr[-500:])
        esperar_ssh(pc, n_ssh + 1)
        verificar("actualizar-arranque: " in pc.texto() and " volver hd" in pc.texto(), "--volver escribe la zona de antes (lo anota)")
        s = pc.texto()
        verificar(s.rfind(MARCA_A.decode().strip()) > s.rfind(MARCA_B.decode().strip()), "--volver: arranca otra vez el kernel de A")
        r = ssh("cat /home/h492.txt; actualizar-arranque --estado")
        verificar("dato-h492" in r.stdout and "con la cabecera que hay ahora" in r.stdout, f"--volver: /home sigue y el estado cuadra ({r.stdout!r})")
        c = cab(img_a)
        verificar(c[24:28] == cab_a[24:28] and c[56:64] == cab_a[56:64], "--volver: el kernel de la cabecera es otra vez el de A")

        # 4. --probar: B como kernel de prueba de D392 (una vez); el reinicio siguiente vuelve A.
        n_ssh = pc.texto().count("sshd: escuchando")
        r = run("bash", REMOTO, "--probar", "127.0.0.1", zona_b, env=env, timeout=900)
        print(r.stdout[-2500:], r.stderr[-800:])
        verificar(r.returncode == 0 and "Arrancó UNA vez el kernel de prueba" in r.stdout, "--probar: arranca B una vez")
        s = pc.texto()
        verificar(s.count("sshd: escuchando") == n_ssh + 1 and s.rfind(MARCA_B.decode().strip()) > s.rfind(MARCA_A.decode().strip()),
                  "--probar: la máquina arrancó el kernel de B")
        verificar(cab(img_a)[:256] == c[:256], "--probar: la cabecera de la zona (bytes 0-255) no cambia")
        ssh("sync; reiniciar", 60)
        esperar_ssh(pc, n_ssh + 2)
        s = pc.texto()
        verificar(s.rfind(MARCA_A.decode().strip()) > s.rfind(MARCA_B.decode().strip()), "--probar: el reinicio siguiente vuelve el kernel de A")
    print("H492 OK")


if __name__ == "__main__":
    main()
