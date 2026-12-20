#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H677 - TCP con retardo y pérdida, contra la pila TCP de Linux (D679).

El slirp de QEMU termina el TCP él mismo (es una pila BSD vieja, sin escala de ventana ni SACK):
con él no se puede medir cómo se porta nuestro TCP frente a un servidor de Internet. Este banco
hace de «Internet de mentira» sin sudo:

  - la prueba se vuelve a lanzar dentro de un espacio de nombres de usuario y de red
    (`unshare -rn`), donde somos root de mentira y podemos crear interfaces;
  - el QEMU usa una `tap0` (10.77.0.1 el anfitrión, 10.77.0.2 SaguiOS);
  - `tc netem` en la salida de `tap0` (anfitrión -> SaguiOS) y, por un `ifb0` que recibe lo que entra
    por `tap0`, en el otro sentido: retardo, pérdida y ancho de banda en los dos;
  - el servidor es Python con la pila TCP del Linux del anfitrión (CUBIC, SACK, marcas de tiempo),
    como un servidor web de verdad; TCP_INFO dice qué opciones se negociaron y cuánto se reenvió.

Perfiles: «local» (sin netem), «50ms» (25 ms por sentido, 50 Mb/s) y «50ms+1%» (además 1 % de
pérdida en cada sentido). En cada uno: descarga de 8 MB, subida de 4 MB y 30 conexiones cortas de
16 KB (`/testes/vazao`).

Criterio (sin SAGUI_H677_MEDIR):
  1. Todo llega entero en los tres perfiles.
  2. Linux ve SACK, marcas de tiempo y escala de ventana negociados con SaguiOS.
  3. Velocidades mínimas con retardo y con pérdida (muy por debajo de lo medido).
SAGUI_H677_MEDIR=1: solo mide e imprime la tabla (para comparar ramas).
SAGUI_H677_PERFILES=local,50ms: solo esos perfiles. SAGUI_H677_REPETIR=n: repite cada medida.
"""
import os
import re
import socket
import struct
import subprocess
import sys
import threading
import time

AQUI = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, AQUI)

KVM = os.environ.get("SAGUI_KVM") == "1"
SO_MEDIR = os.environ.get("SAGUI_H677_MEDIR") == "1"
REPETIR = int(os.environ.get("SAGUI_H677_REPETIR", "1"))
TAM_BAIXAR = 8 * 1024 * 1024
TAM_SUBIR = 4 * 1024 * 1024
CORTAS, TAM_CORTA = 30, 16384
IP_ANF, IP_SAGUI, PORTA = "10.77.0.1", "10.77.0.2", 9677
BLOCO = bytes((i * 7 + 3) & 0xFF for i in range(65536))
LINHA = re.compile(r"VAZAO (\w+): (\d+) bytes en (\d+) ms, (\d+) KB/s; RX (\d+) paquetes, TX (\d+) paquetes")
# (nombre, retardo por sentido en ms, pérdida %, Mb/s); None = sin netem
PERFIS = [("local", None, None, None), ("50ms", 25, 0, 50), ("50ms+1%", 25, 1, 50)]


def sh(cmd, ok=False):
    r = subprocess.run(cmd, shell=True, capture_output=True, text=True)
    if r.returncode and not ok:
        raise RuntimeError("%s: %s" % (cmd, r.stderr.strip()))
    return r.stdout


def preparar_rede():
    sh("ip link set lo up")
    sh("ip tuntap add dev tap0 mode tap")
    sh("ip addr add %s/24 dev tap0" % IP_ANF)
    sh("ip link set tap0 up")
    # Lo que entra por tap0 (SaguiOS -> anfitrión) pasa por ifb0, donde se le aplica el netem.
    sh("ip link add ifb0 type ifb")
    sh("ip link set ifb0 up")
    sh("tc qdisc add dev tap0 handle ffff: ingress")
    sh("tc filter add dev tap0 parent ffff: matchall action mirred egress redirect dev ifb0")


def perfil(retardo, perda, mbits):
    for dev in ("tap0", "ifb0"):
        sh("tc qdisc del dev %s root" % dev, ok=True)
        if retardo is None:
            continue
        # La cola: el doble del producto ancho de banda x ida y vuelta, en tramas de 1500 bytes.
        fila = max(100, int(mbits * 1e6 / 8 * (2 * retardo / 1000.0) * 2 / 1500))
        sh("tc qdisc add dev %s root netem delay %dms loss %g%% rate %dmbit limit %d" % (dev, retardo, perda, mbits, fila))


def tcp_info(c):
    """De TCP_INFO: opciones negociadas, escalas, reenvíos y segmentos repetidos recibidos (DSACK)."""
    try:
        b = c.getsockopt(socket.IPPROTO_TCP, socket.TCP_INFO, 232)
    except OSError:
        return {}
    d = {"opcoes": b[5], "esc_dele": b[6] & 15, "esc_nossa": b[6] >> 4,
         "reenvios": struct.unpack_from("<I", b, 100)[0], "rtt_us": struct.unpack_from("<I", b, 68)[0]}
    if len(b) >= 220:
        d["dsack"] = struct.unpack_from("<I", b, 216)[0]
        d["segs_in"] = struct.unpack_from("<I", b, 152)[0]
    return d


class Servidor:
    """«DAME\\n» -> TAM_BAIXAR bytes; «CORTA n\\n» -> n bytes; otra cosa -> cuenta y contesta «RECIBIDO n»."""

    def __init__(self):
        self.infos = []   # (tipo, tcp_info)
        self.recebidos = []
        self.parar = threading.Event()
        self.s = socket.socket()
        self.s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.s.bind((IP_ANF, PORTA))
        self.s.listen(16)
        self.s.settimeout(0.5)
        threading.Thread(target=self.laco, daemon=True).start()

    def laco(self):
        while not self.parar.is_set():
            try:
                c, _ = self.s.accept()
            except socket.timeout:
                continue
            except OSError:
                return
            threading.Thread(target=self.atender, args=(c,), daemon=True).start()

    def atender(self, c):
        c.settimeout(120)
        try:
            ini = c.recv(5)
            if ini == b"DAME\n":
                falta = TAM_BAIXAR
                while falta:
                    k = min(falta, len(BLOCO))
                    c.sendall(BLOCO[:k])
                    falta -= k
                c.shutdown(socket.SHUT_WR)
                c.recv(1)   # espera el FIN de SaguiOS: así TCP_INFO cuenta todos los reenvíos
                self.infos.append(("baixar", tcp_info(c)))
            elif ini == b"CORTA":
                resto = b""
                while not resto.endswith(b"\n"):
                    p = c.recv(32)
                    if not p:
                        break
                    resto += p
                n = int(resto.strip() or b"0")
                c.sendall(BLOCO[:n] if n <= len(BLOCO) else (BLOCO * (n // len(BLOCO) + 1))[:n])
                self.infos.append(("corta", tcp_info(c)))
            else:
                total = len(ini)
                while True:
                    b = c.recv(65536)
                    if not b:
                        break
                    total += len(b)
                self.recebidos.append(total)
                self.infos.append(("subir", tcp_info(c)))
                c.sendall(b"RECIBIDO %d\n" % total)
        except OSError:
            pass
        c.close()

    def fechar(self):
        self.parar.set()
        self.s.close()


def medir(m, cmd, tempo=400):
    out = m.comando(cmd, tempo)
    r = LINHA.search(out)
    if not r:
        print("    salida: %s" % out.strip()[-400:])
        return None, out
    modo, total, ms, kbs, rx, tx = r.groups()
    return {"modo": modo, "total": int(total), "ms": int(ms), "kbs": int(kbs), "rx": int(rx), "tx": int(tx)}, out


def dentro():
    from qemu import Maquina, verificar, imagem_console  # noqa: E402
    preparar_rede()
    srv = Servidor()
    nomes = os.environ.get("SAGUI_H677_PERFILES")
    perfis = [p for p in PERFIS if not nomes or p[0] in nomes.split(",")]
    tabla = []
    extras = ["-netdev", "tap,id=n0,ifname=tap0,script=no,downscript=no", "-device", "e1000,netdev=n0"]
    try:
        with Maquina("h677", "ide", imagem=imagem_console(), extras=extras) as m:
            m.esperar_serial("sagui:/$", 180)
            m.comando("ifconfig eth0 %s/24" % IP_SAGUI)
            for nome, retardo, perda, mbits in perfis:
                perfil(retardo, perda, mbits)
                for rep in range(REPETIR):
                    n0 = len(srv.infos)
                    d, out = medir(m, "/testes/vazao baixar %s %d" % (IP_ANF, PORTA))
                    verificar(d is not None and d["total"] == TAM_BAIXAR,
                              "%s: descarga de %d bytes entera (%s)" % (nome, TAM_BAIXAR, d and d["total"]))
                    time.sleep(0.5)
                    info = next((i for t, i in srv.infos[n0:] if t == "baixar"), {})
                    if d:
                        tabla.append((nome, "bajar", d, info))
                    d, out = medir(m, "/testes/vazao subir %s %d %d" % (IP_ANF, PORTA, TAM_SUBIR))
                    verificar(d is not None and ("RECIBIDO %d" % TAM_SUBIR) in out, "%s: subida de %d bytes entera" % (nome, TAM_SUBIR))
                    info = next((i for t, i in srv.infos[n0:] if t == "subir"), {})
                    if d:
                        tabla.append((nome, "subir", d, info))
                    d, out = medir(m, "/testes/vazao muchas %s %d %d %d" % (IP_ANF, PORTA, CORTAS, TAM_CORTA))
                    verificar(d is not None and "%d conexiones, 0 fallidas" % CORTAS in out,
                              "%s: %d conexiones cortas sin fallos" % (nome, CORTAS))
                    if d:
                        tabla.append((nome, "cortas", d, {}))
            s = m.serial()
            abertura = False
            for l in s.split("\n"):
                if "[REDE] TCP 10.77" in l and ("fin:" in l or not abertura):
                    print("    %s" % l.strip()[:220])
                    abertura = abertura or "fin:" not in l
            verificar("EXCECAO" not in s and "PANICO" not in s, "sin excepciones del kernel")
    finally:
        srv.fechar()
    print("    %-9s %-7s %8s %8s %7s %7s %6s %6s %5s %s" % ("perfil", "sentido", "KB/s", "ms", "RX", "TX",
                                                         "reenv", "dsack", "rtt", "opciones (Linux)"))
    for nome, sentido, d, i in tabla:
        op = i.get("opcoes", 0)
        ops = "%s%s%s esc %s/%s" % ("TS " if op & 1 else "", "SACK " if op & 2 else "", "WS" if op & 4 else "",
                                    i.get("esc_dele", "-"), i.get("esc_nossa", "-")) if i else ""
        print("    %-9s %-7s %8d %8d %7d %7d %6s %6s %5s %s" % (
            nome, sentido, d["kbs"], d["ms"], d["rx"], d["tx"], i.get("reenvios", "-"), i.get("dsack", "-"),
            "%d" % (i["rtt_us"] // 1000) if "rtt_us" in i else "-", ops))
    if SO_MEDIR:
        return 0
    infos = [i for _, s_, _, i in tabla if s_ == "bajar" and i]
    verificar(infos and all(i["opcoes"] & 2 for i in infos), "Linux ve SACK negociado (RFC 2018)")
    verificar(infos and all(i["opcoes"] & 1 for i in infos), "Linux ve las marcas de tiempo negociadas (RFC 7323)")
    verificar(infos and all(i["opcoes"] & 4 and i["esc_dele"] >= 3 for i in infos),
              "Linux ve la escala de ventana de SaguiOS (>= 3: anillo de 256 KB o más)")
    # Medido (KVM): 50ms bajar ~5000 KB/s y subir ~4000 (antes 2250 y 1250, el anillo de 128/64 KB); con 1 %
    # de pérdida bajar 390-1080 (lo limita el CUBIC del Linux que envía; antes 105) y subir 350-440 (NewReno).
    minimos = {("50ms", "bajar"): 3500, ("50ms+1%", "bajar"): 250, ("50ms", "subir"): 2500, ("50ms+1%", "subir"): 200}
    if not KVM:
        minimos = {k: v // 3 for k, v in minimos.items()}
    for nome, sentido, d, _ in tabla:
        mn = minimos.get((nome, sentido))
        if mn:
            verificar(d["kbs"] >= mn, "%s: %s a %d KB/s (mínimo %d)" % (nome, sentido, d["kbs"], mn))
    return 0


def main():
    if os.environ.get("SAGUI_H677_DENTRO") == "1":
        return dentro()
    # Fuera: se vuelve a lanzar en un espacio de nombres de red propio (sin sudo). Sin espacios de nombres
    # de usuario (núcleo que no los deja) o sin tc/netem, no hay banco: se avisa y no se da por fallo.
    prova = subprocess.run(["unshare", "-rn", "sh", "-c", "ip tuntap add dev t0 mode tap && tc qdisc add dev t0 root netem delay 1ms"],
                           capture_output=True, text=True)
    if prova.returncode:
        print("  AVISO: sin unshare -rn, tap o netem (%s): se salta H677" % prova.stderr.strip()[:200])
        return 0
    env = dict(os.environ, SAGUI_H677_DENTRO="1")
    r = subprocess.run(["unshare", "-rn", sys.executable, os.path.abspath(__file__)], env=env)
    return r.returncode


if __name__ == "__main__":
    try:
        sys.exit(main())
    except Exception as e:  # noqa: BLE001
        print("FALHA: %s" % e)
        sys.exit(1)
