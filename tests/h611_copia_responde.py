#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H611 - El sistema sigue respondiendo mientras se copia un fichero grande (D614).

Fallo del HP EliteBook 745 G3 (2026-12-03): copiar un fichero dentro del mismo pendrive (xHCI,
ext2) dejaba la interfaz y la red sin responder hasta que acababa la copia.

En QEMU, con el fichero en un ext2 (bloques de 4 KB) de un pendrive en el qemu-xhci (o de un disco
SATA en el AHCI) y la red e1000 del QEMU:
  1. se lanzan tres "latidos" (/testes/latencia SEGUNDOS RUTA, que dejan cada segundo el mayor
     retraso de una vuelta de 10 ms): uno que solo duerme ("-"), otro que además consulta "/" en
     cada vuelta, como cualquier programa de la interfaz que toca un fichero, y otro que lee 4 KB
     de otro fichero del mismo disco en cada vuelta (como el HP, con / y /home en el pendrive);
  2. /testes/ecotcp atiende en el puerto 7777; desde el anfitrión, por el hostfwd, se manda un byte
     cada 100 ms y se mide cuánto tarda en volver (eco);
  3. se copia el fichero (H611_MB, 96 MB por defecto) dentro del mismo disco con cp y se cronometra;
  4. criterios: durante la copia, el mayor retraso del latido con fichero < 1500 ms, el del latido
     que solo duerme < 1000 ms, el del que lee del mismo disco < 2000 ms, el mayor eco de la red < 1500 ms y ninguno sin respuesta; la copia
     queda íntegra (sha256sum) y la velocidad se anota.
Las cifras quedan en build/testes/h611-resultados.txt. El QEMU no da la velocidad de un pendrive
real, pero sí si un proceso que copia deja sin turno a los demás.
5. travas (2.ª prueba en el HP: el escritorio arrancaba y se quedaba parado): el autotest «travas» del kernel
   (tareas del kernel, a las que el tic quita la CPU en cualquier punto, toman y sueltan un mismo cerrojo: nunca
   dos dentro y el cerrojo libre al final) y «vigia_travas» (un cerrojo que no se suelta nunca: a los 30 s el
   vigía de trava.c deja en el registro el estado de los procesos y del cerrojo).
6. escritorio: la imagen persistente con escritorio, SMP y uACPI, como la del HP, por UEFI (OVMF x64; sin él, por
   la BIOS), con el pendrive de arranque en el xHCI sin interrupción y el EHCI sin línea (--irq-prueba
   xhci-sondeo,ehci-sin-irq), un hub con teclado y tableta en el xHCI, ratón y otro pendrive en el EHCI y la
   e1000: llega al escritorio, la Terminal responde (usb, ps) y el vigía no salta.
Uso: h611_copia_responde.py [xhci] [xhci-irq] [ahci] [travas] [escritorio]   (sin argumentos, todos)
     xhci: el pendrive con el xHCI esperando sin interrupción (cediendo la CPU), como en el HP, donde
     el MSI-X pasa la autoprueba y luego deja de llegar (--irq-prueba xhci-sondeo); xhci-irq: con su
     MSI-X, como en el QEMU; ahci: un disco SATA.
     H611_SEM_CRITERIOS=1: solo mide (para la medida de antes del arreglo).
"""
import hashlib
import os
import random
import re
import socket
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, FalhaTeste, verificar, imagem_de_teste, criar_disco, achar_ovmf, SAIDA, BUILD, RAIZ  # noqa: E402
import subprocess  # noqa: E402

MB = int(os.environ.get("H611_MB", "96"))
SO_MEDIR = os.environ.get("H611_SEM_CRITERIOS") == "1"
# Como el HP: con las CPU secundarias encendidas (SMP, D164) y uACPI. H611_NUCLEOS=1 para una sola.
NUCLEOS = int(os.environ.get("H611_NUCLEOS", "4"))
# El disco del QEMU graba a la velocidad del anfitrión (cientos de MB/s): así ninguna espera es larga.
# Se frena como un pendrive de verdad (H611_ESCRITA_KBS de escritura, H611_LEITURA_KBS de lectura).
ESCRITA = int(os.environ.get("H611_ESCRITA_KBS", "8000")) * 1000
LEITURA = int(os.environ.get("H611_LEITURA_KBS", "40000")) * 1000
FREIO = f",throttling.bps-write={ESCRITA},throttling.bps-read={LEITURA}" if ESCRITA and LEITURA else ""
ECO = 7777
OUTRO_MB = 128   # el fichero que lee el tercer latido, en el mismo disco que la copia
RE_LATIDO = re.compile(r"latido (\S+): maximo (\d+) ms")
resultados = []


def puerto_libre():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    p = s.getsockname()[1]
    s.close()
    return p


def cronometrar(m, comando, tempo=1800):
    """Escribe la orden y devuelve (segundos hasta que acaba, salida); la marca de fin solo
    aparece en la salida (el eco de la orden lleva comillas en medio)."""
    antes = m.serial()
    m.digitar(comando + " ; echo FI''N611", 0.02)
    m.tecla("ret", 0.02)
    ini = time.time()
    while "\nFIN611" not in m.serial()[len(antes):].replace("\r", ""):
        if time.time() - ini > tempo:
            raise FalhaTeste(f"la orden {comando!r} no ha acabado en {tempo} s")
        if m.proc.poll() is not None:
            raise FalhaTeste("el QEMU ha terminado")
        time.sleep(0.05)
    dt = time.time() - ini
    time.sleep(0.3)
    return dt, m.serial()[len(antes):].replace("\r", "")


class Pulso(threading.Thread):
    """Un byte cada 100 ms por el eco TCP; anota (instante, segundos hasta la vuelta o None)."""

    def __init__(self, porta):
        super().__init__(daemon=True)
        self.porta = porta
        self.medidas = []
        self.parar = threading.Event()
        self.s = socket.create_connection(("127.0.0.1", porta), timeout=30)
        self.s.settimeout(5)

    def run(self):
        while not self.parar.is_set():
            t0 = time.time()
            try:
                self.s.sendall(b"x")
                fim = t0 + 60
                while True:
                    try:
                        if self.s.recv(1):
                            self.medidas.append((t0, time.time() - t0))
                            break
                        self.medidas.append((t0, None))
                        return
                    except socket.timeout:
                        if time.time() > fim or self.parar.is_set():
                            self.medidas.append((t0, None))
                            return
            except OSError:
                self.medidas.append((t0, None))
                return
            resto = 0.1 - (time.time() - t0)
            if resto > 0:
                time.sleep(resto)

    def entre(self, a, b):
        return [r for t, r in self.medidas if a <= t <= b]


def parte(modo):
    dados = random.Random(611).randbytes(MB * 1024 * 1024)
    sha = hashlib.sha256(dados).hexdigest()
    outro = random.Random(612).randbytes(OUTRO_MB * 1024 * 1024)
    hd, _ = criar_disco(f"h611-{modo}", [dict(tipo="ext2", mb=2 * MB + OUTRO_MB + 48, rotulo="COPIAS",
                                              arquivos={"grande.bin": dados, "outro.bin": outro}, opcoes=["-b", "4096"])])
    del outro
    del dados
    porta = puerto_libre()
    extras = ["-nic", f"user,model=e1000,hostfwd=tcp:127.0.0.1:{porta}-:{ECO}"]
    if modo.startswith("xhci"):
        extras += ["-device", "qemu-xhci,id=xhci", "-drive", f"if=none,id=p1,format=raw,file={hd}{FREIO}",
                   "-device", "usb-storage,bus=xhci.0,port=1,drive=p1,removable=on,id=dev-p1"]
        disco = "usb0p1"
    else:
        extras += ["-device", "ich9-ahci,id=ahci", "-drive", f"if=none,id=sata0,format=raw,file={hd}{FREIO}",
                   "-device", "ide-hd,drive=sata0,bus=ahci.0"]
        disco = "hdb1"
    opcoes = ["--vesa", "--console"] + (["--ioapic", "--smp", "--uacpi"] if NUCLEOS > 1 else [])
    if modo == "xhci":
        opcoes += ["--irq-prueba", "xhci-sondeo"]   # D614: como el HP 745 G3 (el MSI-X deja de llegar)
    with Maquina(f"h611-{modo}", "ide", imagem=imagem_de_teste("", opcoes), memoria="1G", extras=extras,
                 nucleos=NUCLEOS) as m:
        m.esperar_serial("sagui:/$", 180)
        if modo.startswith("xhci"):
            m.esperar_serial("[DISCO] usb0", 60)
        if modo == "xhci":
            verificar("como si la interrupcion no llegara" in m.serial(), "xhci: el xHCI espera cediendo la CPU (como el HP)")
        fim = time.time() + 40
        while "10.0.2.15" not in m.serial() and time.time() < fim:
            time.sleep(0.5)
        m.comando(f"mount {'-o rw ' if modo == 'ahci' else ''}{disco} /pen", 60)   # los internos, solo lectura sin -o rw
        out = m.comando("ls /pen", 30)
        verificar("grande.bin" in out, f"{modo}: {disco} montado en /pen con el fichero")
        m.comando(f"/testes/ecotcp {ECO} &", 30)
        fim = time.time() + 20
        while f"escuchando en el puerto {ECO}" not in m.serial() and time.time() < fim:
            time.sleep(0.3)
        pulso = Pulso(porta)
        pulso.start()
        time.sleep(2)
        verificar(pulso.medidas and pulso.medidas[-1][1] is not None, f"{modo}: el eco TCP responde antes de copiar")
        m.comando("/testes/latencia 3600 - &", 30)
        m.comando("/testes/latencia 3600 / &", 30)
        m.comando("/testes/latencia 3600 +/pen/outro.bin &", 30)
        time.sleep(3)
        base = pulso.entre(time.time() - 2.5, time.time())
        verificar(len(m.serial()) and RE_LATIDO.search(m.serial()) is not None, f"{modo}: los latidos escriben en el registro")

        marca = len(m.serial())
        t0 = time.time()
        dt, out = cronometrar(m, "cp /pen/grande.bin /pen/copia.bin")
        t1 = time.time()
        time.sleep(1.5)                     # el latido que estaba esperando escribe su segundo
        trecho = m.serial()[marca:]
        verificar("cp:" not in out, f"{modo}: cp dentro del mismo disco sin error")
        lat = {"-": [], "/": [], "+/pen/outro.bin": []}
        for ruta, v in RE_LATIDO.findall(trecho):
            lat.setdefault(ruta, []).append(int(v))
        ecos = pulso.entre(t0, t1)
        perdidos = sum(1 for r in ecos if r is None)
        ecos_ok = [r for r in ecos if r is not None]
        max_eco = max(ecos_ok) * 1000 if ecos_ok else 99999
        if perdidos:
            max_eco = 99999
        max_dormir = max(lat["-"]) if lat["-"] else 99999
        max_fs = max(lat["/"]) if lat["/"] else 99999
        max_ler = max(lat["+/pen/outro.bin"]) if lat["+/pen/outro.bin"] else 99999
        kbs = MB * 1024 / dt
        dt_sync, _ = cronometrar(m, "sync", 600)
        antes = len(m.serial())
        cronometrar(m, "sync -v", 120)
        cache = re.findall(r"\[CACHE\] bloques[^\n]*", m.serial()[antes:])
        if cache:
            resultados.append(f"{modo}: {cache[-1].strip()}")
        resultados.append(f"{modo} ({NUCLEOS} CPU): cp de {MB} MB en el mismo disco: {dt:.1f} s = {kbs:.0f} KB/s (sync después: "
                          f"{dt_sync:.1f} s); latido sin fichero: maximo {max_dormir} ms ({len(lat['-'])} s); "
                          f"latido con fichero: maximo {max_fs} ms ({len(lat['/'])} s); latido que lee del mismo disco: maximo "
                          f"{max_ler} ms ({len(lat['+/pen/outro.bin'])} s); eco TCP: {len(ecos)} pulsos, "
                          f"maximo {max_eco:.0f} ms, sin respuesta {perdidos}; eco antes: "
                          f"{max(r for r in base if r is not None) * 1000 if any(r is not None for r in base) else -1:.0f} ms")
        print("  medida:", resultados[-1])
        pulso.parar.set()
        _, out = cronometrar(m, "sha256sum /pen/copia.bin", 900)
        verificar(sha in out, f"{modo}: la copia es idéntica (sha256sum)")
        if SO_MEDIR:
            return
        verificar(max_fs < 1500, f"{modo}: un programa que toca ficheros sigue respondiendo durante la copia "
                                 f"(mayor retraso {max_fs} ms < 1500 ms)")
        verificar(max_ler < 2000, f"{modo}: un programa que lee del mismo disco sigue avanzando (mayor retraso "
                                  f"{max_ler} ms < 2000 ms)")
        verificar(max_dormir < 1000, f"{modo}: un programa que solo duerme sigue respondiendo (mayor retraso "
                                     f"{max_dormir} ms < 1000 ms)")
        verificar(perdidos == 0 and max_eco < 1500, f"{modo}: la red sigue respondiendo durante la copia "
                                                    f"(eco mayor {max_eco:.0f} ms < 1500 ms, sin respuesta {perdidos})")


def parte_travas():
    """Los autotests «travas» y «vigia_travas» del kernel (D614)."""
    with Maquina("h611-travas", "ide", imagem=imagem_de_teste("travas")) as m:
        m.esperar_serial("[TESTE] travas ", 240)
        s = m.serial()
        linha = [l for l in s.splitlines() if l.startswith("[TESTE] travas:")]
        print("  medida:", linha[0] if linha else "(sin cifras)")
        verificar("[TESTE] travas ok" in s, "travas: nunca dos dentro de un cerrojo, libre al final, las tareas acaban")
    with Maquina("h611-vigia", "ide", imagem=imagem_de_teste("vigia_travas")) as m:
        m.esperar_serial("[TESTE] vigia_travas ", 240)
        s = m.serial()
        verificar("[D614] vigia: un proceso lleva mas de 30 s esperando un cerrojo" in s,
                  "vigia: a los 30 s deja en el registro que alguien espera un cerrojo")
        verificar(re.search(r"\[D614\]  cerrojo \S+: dueno pid \d+ .*profundidad 1, esperan 1", s) is not None,
                  "vigia: el volcado dice quién tiene el cerrojo y cuántos esperan")
        verificar(re.search(r"\[D614\]  \d+ trava-presa dormido", s) is not None,
                  "vigia: el volcado lista los procesos con su estado")
        verificar("[TESTE] vigia_travas ok" in s, "vigia: el autotest acaba")


def parte_escritorio():
    """Como el HP 745 G3 al arrancar: escritorio, SMP, uACPI, xHCI y EHCI sin interrupción (D614)."""
    img = os.path.join(SAIDA, "h611-escritorio.img")
    b = BUILD
    subprocess.run(["python3", os.path.join(RAIZ, "tools", "mkimagem.py"),
                    "--mbr", f"{b}/boot/mbr.bin", "--estagio2", f"{b}/boot/estagio2.bin",
                    "--kernel", f"{b}/kernel.bin", "--kernel-elf", f"{b}/kernel.elf",
                    "--ramdisk", f"{b}/initramfs.sgfs", "--raiz", f"{b}/rootfs", "--saida", img, "--vesa",
                    "--uefi", f"{b}/boot/uefi", "--smp", "--uacpi", "--dados-mb", "64", "--apps", f"{b}/apps/raiz",
                    "--persist-mb", "256", "--sin-pedir-root", "--sin-migrar-home",
                    "--irq-prueba", "xhci-sondeo,ehci-sin-irq"], check=True, stdout=subprocess.DEVNULL)
    pen2 = os.path.join(SAIDA, "h611-pen2.img")
    with open(pen2, "wb") as f:
        f.truncate(16 << 20)
    fw = "x64" if achar_ovmf("x64") else None
    extras = ["-device", "usb-hub,bus=xhci.0,port=2", "-device", "usb-kbd,bus=xhci.0,port=2.1",
              "-device", "usb-tablet,bus=xhci.0,port=2.2", "-device", "usb-ehci,id=ehci",
              "-device", "usb-mouse,bus=ehci.0", "-drive", f"if=none,id=pen2,format=raw,file={pen2},snapshot=on",
              "-device", "usb-storage,bus=ehci.0,drive=pen2", "-netdev", "user,id=n0", "-device", "e1000,netdev=n0"]
    if fw:   # el xHCI con los registros por debajo de 4 GB (como en el HP), con la q35 del OVMF
        extras += ["-machine", "q35", "-fw_cfg", "name=opt/ovmf/X-PciMmio64Mb,string=0"]
    else:
        print("  aviso: sin OVMF x64: por la BIOS")
    with Maquina("h611-escritorio", "xhci", imagem=img, memoria="2G", nucleos=4, extras=extras, firmware=fw) as m:
        m.esperar_serial("[GUI] area de trabalho pronta", 300)
        verificar("prueba: se espera cediendo la CPU" in m.serial(), "escritorio: el xHCI espera sin interrupción")
        verificar("[EHCI] 0: espera cedendo a CPU (sem IRQ)" in m.serial(), "escritorio: el EHCI espera sin IRQ")
        time.sleep(20)
        for orden in ("usb", "ps"):
            m.digitar(orden + "\n")
            time.sleep(8)
        s = m.serial()
        verificar("sin interrupcion: gira mientras el tic no se atrase" in s, "escritorio: la Terminal responde (usb)")
        verificar(re.search(r"\d+ procesos", s) is not None, "escritorio: la Terminal responde (ps)")
        time.sleep(30)
        s = m.serial()
        verificar("[D614] vigia" not in s, "escritorio: ningún proceso se queda esperando un cerrojo (el vigía no salta)")


def main():
    todos = ("xhci", "xhci-irq", "ahci", "travas", "escritorio")
    modos = [a for a in sys.argv[1:] if a in todos] or list(todos)
    try:
        for modo in modos:
            if modo == "travas":
                parte_travas()
            elif modo == "escritorio":
                parte_escritorio()
            else:
                parte(modo)
    finally:
        if resultados:
            os.makedirs(SAIDA, exist_ok=True)
            with open(os.path.join(SAIDA, "h611-resultados.txt"), "a") as f:
                f.write(time.strftime("%Y-%m-%d %H:%M:%S") + (" (solo medida)" if SO_MEDIR else "") + "\n")
                for r in resultados:
                    f.write("  " + r + "\n")
    print("H611: OK")


if __name__ == "__main__":
    main()
