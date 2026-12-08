#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H603 (D603) - «llamar a casa»: ssh -R / -L / -N del cliente de SaguiOS y el servicio tunel.

El anfitrión no tiene el sshd de OpenSSH ni puede lanzarlo sin root (no está
instalado, y paramiko tampoco): hace de servidor de casa un SSH escrito aquí sobre
el de h317 (biblioteca «cryptography»), con lo que hace el sshd real con
«restrict,port-forwarding,permitlisten="127.0.0.1:PUERTO"»: solo acepta
tcpip-forward en 127.0.0.1 y en los puertos permitidos, abre un canal
forwarded-tcpip por cada conexión que recibe y atiende direct-tcpip (-L) hacia el
propio anfitrión. Por el túnel entra el ssh de OpenSSH del anfitrión al sshd de
SaguiOS y ejecuta órdenes.

En el anfitrión:
  - la imagen normal (build/rootfs, build/saguios.img): el servicio apagado, el
    servidor y el usuario vacíos y sin clave del túnel;
  - debug_conf.py: con --tunel-clave mete la clave y lo activa contra
    aleanun.hopto.org:27624; sin ella, nada del túnel; tunel_clave_prohibida.sh
    lo detecta en el árbol de depuración y no en el repositorio.
En QEMU (imagen con la clave del túnel y tunel.conf apuntando a 10.0.2.2):
  - servicio apagado (activado=no): se inicia, dice «desactivado» y no conecta;
  - ssh -N -R manual: el anfitrión entra por el túnel al sshd de SaguiOS (orden,
    tres a la vez, 1 MB de vuelta y 300 KB de ida íntegros); ServerAliveInterval;
  - -R a un puerto no permitido: error claro y código 255;
  - -L: wget dentro de SaguiOS a un servidor web del anfitrión por el túnel;
  - el servicio: tunel --activar, conectado, se mata el servidor de casa, vuelve a
    llamar solo y el túnel funciona otra vez; tunel --desactivar lo apaga;
  - la clave del túnel no se puede leer sin ser root.
En otra máquina, la imagen normal: tunel --estado (desactivado, vacío), --activar
se niega, y Configuración > Red > Acceso remoto de pruebas (captura H603-*).
"""
import base64
import hashlib
import http.server
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, RAIZ, SAIDA, FalhaTeste  # noqa: E402
import h248_ssh as base  # noqa: E402
import h317_ssh_cliente as h317  # noqa: E402

TRAB = os.path.join(SAIDA, "h603")
_u32, _str, Leitor = h317._u32, h317._str, h317.Leitor


# ------------------------------------------------------------ el servidor de casa (anfitrión)

class Canal:
    def __init__(self, con, local_id, sk):
        self.con, self.id, self.sk = con, local_id, sk
        self.remoto = None
        self.jan = 0
        self.maxp = 32768
        self.cv = threading.Condition()
        self.aberto = threading.Event()
        self.recusado = False
        self.fechado = False

    def ler_socket(self):
        """Del socket del anfitrión al canal, respetando la ventana del cliente."""
        try:
            while True:
                d = self.sk.recv(16384)
                if not d:
                    break
                while d:
                    with self.cv:
                        while self.jan == 0 and not self.fechado:
                            self.cv.wait(1)
                        if self.fechado:
                            return
                        n = min(len(d), self.jan, self.maxp)
                        self.jan -= n
                    self.con.enviar(bytes([94]) + _u32(self.remoto) + _str(d[:n]))
                    d = d[n:]
            if not self.fechado:
                self.con.enviar(bytes([96]) + _u32(self.remoto))
        except OSError:
            pass
        self.fechar()

    def fechar(self):
        with self.cv:
            if self.fechado:
                return
            self.fechado = True
            self.cv.notify_all()
        try:
            self.con.enviar(bytes([97]) + _u32(self.remoto))
        except Exception:  # noqa: BLE001
            pass
        try:
            self.sk.close()
        except OSError:
            pass


class ConexaoCasa(h317.Conexao):
    """Una conexión del portátil: transporte y autenticación de h317; aquí lo de los túneles."""

    def __init__(self, srv, s):
        super().__init__(srv, s)
        self.trava = threading.Lock()
        self.canais = {}
        self.prox = 100
        self.escutas = []
        srv.conexoes.append(self)

    def enviar(self, conteudo=None, cru=None):
        with self.trava:
            super().enviar(conteudo, cru)

    def escutar(self, porta):
        ls = socket.socket()
        ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        ls.bind(("127.0.0.1", porta))
        ls.listen(8)
        self.escutas.append(ls)
        threading.Thread(target=self.aceitar, args=(ls, ls.getsockname()[1]), daemon=True).start()
        return ls.getsockname()[1]

    def aceitar(self, ls, porta):
        while True:
            try:
                s, de = ls.accept()
            except OSError:
                return
            c = Canal(self, self.prox, s)
            self.prox += 1
            self.canais[c.id] = c
            self.log(f"forwarded-tcpip {porta} desde {de[1]}")
            try:
                self.enviar(bytes([90]) + _str(b"forwarded-tcpip") + _u32(c.id) + _u32(1 << 20) + _u32(32768) +
                            _str(b"127.0.0.1") + _u32(porta) + _str(b"127.0.0.1") + _u32(de[1]))
            except OSError:
                s.close()
                return
            threading.Thread(target=self.esperar_abertura, args=(c,), daemon=True).start()

    def esperar_abertura(self, c):
        if not c.aberto.wait(30) or c.recusado:
            c.sk.close()
            return
        c.ler_socket()

    def conexoes(self):
        while True:
            r = self.receber()
            t = r[0]
            l = Leitor(r, 1)
            if t == 80:
                nome, quer = l.str(), l.u8()
                if nome == b"tcpip-forward":
                    end, porta = l.str(), l.u32()
                    ok = end == b"127.0.0.1" and porta in self.srv.permitidos
                    if ok:
                        try:
                            real = self.escutar(porta)
                        except OSError as e:
                            self.log(f"forward {end.decode()}:{porta} no se puede escuchar: {e}")
                            ok = False
                    self.log(f"forward {'ok' if ok else 'rechazado'} {end.decode('latin-1')}:{porta}")
                    if quer:
                        self.enviar(bytes([81]) + (_u32(real) if ok and porta == 0 else b"") if ok else bytes([82]))
                    continue
                self.log("global " + nome.decode("latin-1"))
                if quer:
                    self.enviar(bytes([82]))
                continue
            if t == 90:
                tipo, rem, jan, maxp = l.str(), l.u32(), l.u32(), l.u32()
                if tipo == b"direct-tcpip" and self.srv.permitir_l:
                    host, porta, _o, _po = l.str(), l.u32(), l.str(), l.u32()
                    try:
                        s = socket.create_connection((host.decode(), porta), timeout=5)
                    except OSError:
                        self.enviar(bytes([92]) + _u32(rem) + _u32(2) + _str(b"no conecta") + _str(b""))
                        continue
                    c = Canal(self, self.prox, s)
                    self.prox += 1
                    c.remoto, c.jan, c.maxp = rem, jan, min(maxp, 32768)
                    self.canais[c.id] = c
                    self.enviar(bytes([91]) + _u32(rem) + _u32(c.id) + _u32(1 << 20) + _u32(32768))
                    self.log(f"direct-tcpip {host.decode()}:{porta}")
                    threading.Thread(target=c.ler_socket, daemon=True).start()
                else:
                    self.log("canal rechazado " + tipo.decode("latin-1"))
                    self.enviar(bytes([92]) + _u32(rem) + _u32(1) + _str(b"administratively prohibited") + _str(b""))
                continue
            if t in (91, 92, 93, 94, 95, 96, 97, 98):
                c = self.canais.get(l.u32())
                if c is None:
                    continue
                if t == 91:
                    c.remoto, jan, maxp = l.u32(), l.u32(), l.u32()
                    with c.cv:
                        c.jan, c.maxp = jan, min(maxp, 32768)
                    c.aberto.set()
                elif t == 92:
                    c.recusado = True
                    self.log("forwarded-tcpip rechazado por el cliente")
                    c.aberto.set()
                elif t == 93:
                    with c.cv:
                        c.jan += l.u32()
                        c.cv.notify_all()
                elif t == 94:
                    d = l.str()
                    try:
                        c.sk.sendall(d)
                    except OSError:
                        pass
                    self.enviar(bytes([93]) + _u32(c.remoto) + _u32(len(d)))
                elif t == 96:
                    try:
                        c.sk.shutdown(socket.SHUT_WR)
                    except OSError:
                        pass
                elif t == 97:
                    c.fechar()
                continue
            if t == 1:
                return

    def atender(self):
        try:
            self.kex()
            if self.autenticar():
                self.log(f"dentro {self.usuario.decode()}")
                self.conexoes()
        except (EOFError, OSError, struct.error, IndexError):
            pass
        except FalhaTeste as e:
            self.log("error: " + str(e))
        except Exception as e:  # noqa: BLE001
            self.log(f"excepción: {type(e).__name__}: {e}")
        finally:
            self.cortar()

    def cortar(self):
        for ls in self.escutas:
            try:
                ls.shutdown(socket.SHUT_RDWR)   # despierta el accept() que lo tiene abierto
            except OSError:
                pass
            try:
                ls.close()
            except OSError:
                pass
        for c in list(self.canais.values()):
            try:
                c.sk.close()
            except OSError:
                pass
        try:
            self.s.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        try:
            self.s.close()
        except OSError:
            pass
        self.log("conexión cerrada")


class Casa(h317.Servidor):
    """El servidor de casa: como el sshd del usuario «tunel» (permitlisten)."""

    def __init__(self, chave, autorizada, porta=0, permitidos=()):
        self.chave = chave
        self.autorizada = autorizada
        self.senha = None
        self.modo = None
        self.eventos = []
        self.arquivos = {}
        self.conexoes = []
        self.permitidos = set(permitidos)
        self.permitir_l = True
        self.ls = socket.socket()
        self.ls.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.ls.bind(("127.0.0.1", porta))
        self.porta = self.ls.getsockname()[1]
        self.ls.listen(4)
        threading.Thread(target=self.bucle, daemon=True).start()

    def bucle(self):
        while True:
            try:
                s, _ = self.ls.accept()
            except OSError:
                return
            self.eventos.append("conexión nueva")
            threading.Thread(target=ConexaoCasa(self, s).atender, daemon=True).start()

    def matar(self):
        """Como matar el sshd del PC: fuera la escucha y todas las conexiones."""
        try:
            self.ls.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        try:
            self.ls.close()
        except OSError:
            pass
        for c in list(self.conexoes):
            c.cortar()

    def contar(self, texto):
        return sum(1 for e in self.eventos if texto in e)


# ------------------------------------------------------------ anfitrión

def comprobar_imagen_normal():
    rf = os.path.join(RAIZ, "build", "rootfs")
    conf = open(os.path.join(rf, "etc", "ssh", "tunel.conf"), encoding="utf-8").read()
    valores = dict(l.split("=", 1) for l in conf.splitlines() if "=" in l and not l.startswith("#"))
    verificar(valores.get("activado") == "no" and valores.get("servidor") == "" and valores.get("usuario") == "",
              "imagen normal: /etc/ssh/tunel.conf con activado=no y el servidor y el usuario vacíos")
    verificar("aleanun" not in conf and "hopto" not in conf, "imagen normal: ningún servidor de casa por defecto")
    serv = open(os.path.join(rf, "etc", "servicios", "tunel.conf"), encoding="utf-8").read()
    verificar("arrancar=no" in serv and "comando=/bin/tunel" in serv, "imagen normal: el servicio tunel no arranca solo")
    malos = [os.path.join(d, n) for d, _s, ns in os.walk(rf) for n in ns if n.startswith(("tunel_ed25519", "saguios_tunel"))]
    verificar(not malos, f"imagen normal: sin clave del túnel en el rootfs ({malos[:2]})")
    act = os.path.join(rf, "etc", "servicios", "activados")
    verificar(not os.path.exists(act) or "tunel=si" not in open(act).read(), "imagen normal: tunel no está en activados")
    img = os.path.join(RAIZ, "build", "saguios.img")
    if os.path.exists(img):
        r = subprocess.run([os.path.join(RAIZ, "tools", "tunel_clave_prohibida.sh"), "--imagen", img], capture_output=True)
        verificar(r.returncode == 0, "build/saguios.img no lleva la marca del túnel de depuración ni la de D418")
    r = subprocess.run([os.path.join(RAIZ, "tools", "tunel_clave_prohibida.sh"), "--arbol", RAIZ], capture_output=True, text=True)
    verificar(r.returncode == 0, f"el repositorio no tiene la clave ni la configuración del túnel de depuración {r.stderr[-300:]}")


def comprobar_debug_conf():
    d = os.path.join(TRAB, "debug")
    shutil.rmtree(d, ignore_errors=True)
    os.makedirs(d)
    pc = base.gerar_chave("pc_debug")
    fuera = tempfile.mkdtemp(prefix="h603_clave_")   # la clave del túnel va FUERA del repositorio
    tun = os.path.join(fuera, "tunel_debug")
    for f in (tun, tun + ".pub"):
        if os.path.exists(f):
            os.remove(f)
    subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", tun], check=True)
    dbg = os.path.join(RAIZ, "tools", "debug_conf.py")
    sem = os.path.join(d, "sin")
    subprocess.run(["python3", dbg, "--salida", sem, "--clave", pc + ".pub", "--privado", os.path.join(d, "priv")],
                   check=True, stdout=subprocess.DEVNULL)
    verificar(not os.path.exists(os.path.join(sem, "etc", "ssh", "tunel_ed25519")) and
              not os.path.exists(os.path.join(sem, "etc", "ssh", "tunel.conf")) and
              "tunel" not in open(os.path.join(sem, "etc", "servicios", "activados")).read(),
              "debug_variantes sin DEBUG_TUNEL_CLAVE: nada del túnel (apagado y sin clave)")
    con = os.path.join(d, "con")
    hk = os.path.join(TRAB, "hostkey_debug")
    for f in (hk, hk + ".pub"):
        if os.path.exists(f):
            os.remove(f)
    subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", hk], check=True)
    subprocess.run(["python3", dbg, "--salida", con, "--clave", pc + ".pub", "--privado", os.path.join(d, "priv"),
                    "--tunel-clave", tun, "--tunel-hostkey", hk + ".pub"], check=True, stdout=subprocess.DEVNULL)
    t = open(os.path.join(con, "etc", "ssh", "tunel.conf")).read()
    verificar(open(os.path.join(con, "etc", "ssh", "tunel_ed25519")).read() == open(tun).read() and
              (os.stat(os.path.join(con, "etc", "ssh", "tunel_ed25519")).st_mode & 0o077) == 0,
              "con DEBUG_TUNEL_CLAVE: la clave privada en SAGUI-CONF (modo 600)")
    verificar("activado=si" in t and "servidor=aleanun.hopto.org" in t and "puerto=27624" in t and "usuario=tunel" in t and
              "puerto_remoto=2222" in t and "TUNEL-DEPURACION-D603-NO-DISTRIBUIR" in t and
              "tunel=si" in open(os.path.join(con, "etc", "servicios", "activados")).read(),
              "con DEBUG_TUNEL_CLAVE: activado contra aleanun.hopto.org:27624, usuario tunel, -R 2222, con la marca")
    kh = open(os.path.join(con, "etc", "ssh", "tunel_known_hosts")).read()
    verificar(kh.startswith("[aleanun.hopto.org]:27624 ssh-ed25519 ") and open(hk + ".pub").read().split()[1] in kh,
              "con DEBUG_TUNEL_HOSTKEY: la clave del servidor de casa fija en tunel_known_hosts")
    r = subprocess.run([os.path.join(RAIZ, "tools", "tunel_clave_prohibida.sh"), "--arbol", con], capture_output=True)
    verificar(r.returncode == 1, "tunel_clave_prohibida.sh detecta la clave y la marca en el árbol de depuración")
    r = subprocess.run(["python3", dbg, "--salida", os.path.join(d, "mal"), "--clave", pc + ".pub", "--privado",
                        os.path.join(d, "priv"), "--tunel-clave", tun + ".pub"], capture_output=True, text=True)
    verificar(r.returncode != 0 and "PRIVADA" in r.stderr, "debug_conf rechaza una clave del túnel que no es privada")


# ------------------------------------------------------------ QEMU

def construir_imagen(pub_root, chave_tunel, casa, porta_r):
    b = os.path.join(RAIZ, "build")
    raiz = os.path.join(TRAB, "rootfs")
    shutil.rmtree(raiz, ignore_errors=True)
    shutil.copytree(os.path.join(b, "rootfs"), raiz)
    ssh = os.path.join(raiz, "etc", "ssh")
    with open(os.path.join(ssh, "authorized_keys"), "w") as f:
        f.write("# clave del anfitrión (h603): entra por el túnel\n" + open(pub_root).read())
    shutil.copy(chave_tunel, os.path.join(ssh, "tunel_ed25519"))
    from cryptography.hazmat.primitives import serialization as ser
    import base64
    pub = casa.chave.public_key().public_bytes(ser.Encoding.Raw, ser.PublicFormat.Raw)
    with open(os.path.join(ssh, "tunel_known_hosts"), "w") as f:
        f.write(f"[10.0.2.2]:{casa.porta} ssh-ed25519 " + base64.b64encode(_str(b"ssh-ed25519") + _str(pub)).decode() + "\n")
    with open(os.path.join(ssh, "tunel.conf"), "w") as f:
        f.write(f"# prueba h603\nactivado=no\nservidor=10.0.2.2\npuerto={casa.porta}\nusuario=tunel\n"
                f"escucha_remota=127.0.0.1\npuerto_remoto={porta_r}\nvivo=5\nespera_max=20\n")
    sgfs = os.path.join(TRAB, "h603.sgfs")
    subprocess.run(["python3", os.path.join(RAIZ, "tools", "mksgfs.py"), raiz, sgfs], check=True, stdout=subprocess.DEVNULL)
    img = os.path.join(TRAB, "h603.img")
    subprocess.run(["python3", os.path.join(RAIZ, "tools", "mkimagem.py"),
                    "--mbr", os.path.join(b, "boot", "mbr.bin"), "--estagio2", os.path.join(b, "boot", "estagio2.bin"),
                    "--kernel", os.path.join(b, "kernel.bin"), "--kernel-elf", os.path.join(b, "kernel.elf"),
                    "--ramdisk", sgfs, "--saida", img, "--vesa", "--console", "--dados-mb", "16"],
                   check=True, stdout=subprocess.DEVNULL)
    return img


def esperar(cond, texto, tempo=40):
    fim = time.time() + tempo
    while time.time() < fim:
        if cond():
            return
        time.sleep(0.3)
    raise FalhaTeste(texto)


class Web(http.server.BaseHTTPRequestHandler):
    CUERPO = b"servido por el anfitrion para h603\n" * 40

    def do_GET(self):  # noqa: N802
        self.send_response(200)
        self.send_header("Content-Length", str(len(self.CUERPO)))
        self.end_headers()
        self.wfile.write(self.CUERPO)

    def log_message(self, *a):
        pass


def maquina():
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey
    import base64
    pc = base.gerar_chave("pc_h603")
    tun = os.path.join(TRAB, "tunel_h603")
    for f in (tun, tun + ".pub"):
        if os.path.exists(f):
            os.remove(f)
    subprocess.run(["ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-C", "tunel@h603", "-f", tun], check=True)
    pub_tunel = base64.b64decode(open(tun + ".pub").read().split()[1])[-32:]
    R = base.puerto_libre()
    casa = Casa(Ed25519PrivateKey.generate(), pub_tunel, permitidos=[R])
    P = casa.porta
    img = construir_imagen(pc + ".pub", tun, casa, R)
    web = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Web)
    threading.Thread(target=web.serve_forever, daemon=True).start()
    W = web.server_address[1]
    cl = base.Cliente(R, pc)
    ssh_opc = f"-i /etc/ssh/tunel_ed25519 -o UserKnownHostsFile=/etc/ssh/tunel_known_hosts -o StrictHostKeyChecking=yes -p {P}"
    with Maquina("h603", "ide", imagem=img, snapshot=True, extras=["-nic", "user,model=e1000"]) as m:
        m.esperar_serial("sagui:/$", 120)
        base.esperar_log(m, "10.0.2.15 (DHCP)", 40)
        m.comando("servicio iniciar sshd", 30)
        base.esperar_log(m, "sshd: escuchando en el puerto 22", 40)

        # --- apagado: se inicia y no conecta
        m.comando("servicio iniciar tunel", 30)
        base.esperar_log(m, "tunel: desactivado", 30)
        time.sleep(6)
        out = h317.comando_ate(m, "tunel --estado", 30)
        verificar("estado: desactivado" in out and "activado: no" in out and not casa.eventos,
                  f"servicio apagado (activado=no): dice «desactivado» y no se conecta a nada ({casa.eventos[:3]})")
        out = h317.comando_ate(m, "ssh --help", 30)
        verificar("-R [dir:]puerto:destino:puerto" in out and "-N " in out and "tunel --ayuda" in out,
                  "ssh --help explica -R, -L, -N y remite a tunel --ayuda")

        # --- ssh -N -R a mano
        marca = len(m.serial())
        m.digitar(f"ssh -N -v -o ServerAliveInterval=3 {ssh_opc} -R 127.0.0.1:{R}:127.0.0.1:22 tunel@10.0.2.2 &\n", 0.03)
        casa.esperar(f"forward ok 127.0.0.1:{R}", 60)
        verificar(casa.contar("publickey ok tunel") == 1, "ssh -N -R: entra con la clave del túnel (ed25519 de OpenSSH)")
        r = cl.ssh("echo por-el-tunel; uname", tempo=90)
        verificar(r.returncode == 0 and b"por-el-tunel" in r.stdout,
                  f"desde el anfitrión, por el túnel, al sshd de SaguiOS: orden ejecutada ({r.stdout[:80]!r} {r.stderr[-200:]!r})")
        res = {}

        def uno(i):
            res[i] = cl.ssh(f"echo hilo-{i}; cat /etc/ssh/tunel.conf", tempo=120)
        hs = [threading.Thread(target=uno, args=(i,)) for i in range(3)]
        for h in hs:
            h.start()
        for h in hs:
            h.join(150)
        verificar(all(res.get(i) is not None and res[i].returncode == 0 and b"hilo-%d" % i in res[i].stdout and
                      b"usuario=tunel" in res[i].stdout for i in range(3)),
                  "tres conexiones a la vez por el mismo túnel, cada una con lo suyo")
        verificar(casa.contar("forwarded-tcpip") >= 4, "cada conexión es un canal forwarded-tcpip")
        # el sshd de SaguiOS convierte la salida de las órdenes entre Latin-1 y UTF-8 (texto), así que un binario
        # no sale byte a byte con «cat»: se baja en base64 y se compara con el sha256 que calcula el propio SaguiOS
        t0 = time.time()
        r = cl.ssh("base64 /bin/sshd", tempo=240)
        r2 = cl.ssh("sha256sum /bin/sshd", tempo=120)
        try:
            bajado = base64.b64decode(r.stdout)
        except ValueError:
            bajado = b""
        verificar(r.returncode == 0 and len(bajado) > 100 * 1024 and r2.returncode == 0 and
                  hashlib.sha256(bajado).hexdigest().encode() in r2.stdout,
                  f"vuelta: /bin/sshd ({len(bajado) // 1024} KB) llega íntegro por el túnel ({time.time() - t0:.1f} s)")
        datos = os.urandom(300 * 1024)
        t0 = time.time()
        r = cl.ssh("base64 -d > /tmp/subido.bin; sha256sum /tmp/subido.bin", entrada=base64.encodebytes(datos), tempo=240)
        verificar(r.returncode == 0 and hashlib.sha256(datos).hexdigest().encode() in r.stdout,
                  f"ida: 300 KB del anfitrión a SaguiOS por el túnel, íntegros ({time.time() - t0:.1f} s)")
        n0 = casa.contar("global keepalive@openssh.com")
        time.sleep(8)
        verificar(casa.contar("global keepalive@openssh.com") > n0, "ServerAliveInterval=3: «¿sigues ahí?» con el túnel parado")
        n_cerr = casa.contar("conexión cerrada")
        for c in list(casa.conexoes):
            c.cortar()
        esperar(lambda: "el servidor cerró la conexión" in m.serial()[marca:], "el ssh -N no vio el corte", 30)
        verificar(True, "si el servidor corta, ssh -N termina con un mensaje")
        h317.comando_ate(m, "echo vuelve", 30)

        # --- forward rechazado (permitlisten)
        out = h317.comando_ate(m, f"ssh -N {ssh_opc} -R 127.0.0.1:{R + 1}:127.0.0.1:22 tunel@10.0.2.2; echo codigo=$?", 60)
        verificar("rechazó la redirección remota 127.0.0.1:%d" % (R + 1) in out and "codigo=255" in out,
                  "-R a un puerto que el servidor no permite: error claro y código 255")
        casa.esperar(f"forward rechazado 127.0.0.1:{R + 1}", 10)

        # --- -L hacia un servidor web del anfitrión
        m.digitar(f"ssh -N -v {ssh_opc} -L 7001:127.0.0.1:{W} tunel@10.0.2.2 &\n", 0.03)
        esperar(lambda: casa.contar("dentro tunel") >= 3, "el ssh -L no entró", 60)
        time.sleep(2)
        out = h317.comando_ate(m, "wget -q -O /tmp/web.txt http://127.0.0.1:7001/h603; sha256sum /tmp/web.txt", 90)
        verificar(hashlib.sha256(Web.CUERPO).hexdigest() in out and casa.contar(f"direct-tcpip 127.0.0.1:{W}") >= 1,
                  f"ssh -L: wget en SaguiOS a 127.0.0.1:7001 llega al servidor web del anfitrión por el túnel")
        for c in list(casa.conexoes):
            c.cortar()
        time.sleep(2)

        # --- el servicio: activar, conectado, matar el servidor de casa, vuelve a llamar
        n_ok = casa.contar(f"forward ok 127.0.0.1:{R}")
        out = h317.comando_ate(m, "tunel --activar", 60)
        verificar("activado" in out, f"tunel --activar ({out[-200:]!r})")
        try:
            esperar(lambda: casa.contar(f"forward ok 127.0.0.1:{R}") > n_ok, "el servicio no abrió el túnel", 60)
        except FalhaTeste:
            diag = h317.comando_ate(m, "tunel --estado; cat /logs/servicios/tunel.log /tmp/.servicios/servicios/tunel.log", 30)
            raise FalhaTeste(f"el servicio no abrió el túnel ({diag[-900:]!r} {casa.eventos[-5:]})")
        r = cl.ssh("echo servicio-ok", tempo=90)
        verificar(r.returncode == 0 and b"servicio-ok" in r.stdout, "el servicio abre el túnel y se entra por él")
        time.sleep(1.5)
        out = h317.comando_ate(m, "tunel --estado", 30)
        verificar("estado: conectado" in out and f"-R 127.0.0.1:{R}:127.0.0.1:22" in out,
                  f"tunel --estado: conectado, con la redirección ({out[-300:]!r})")
        casa.matar()
        base.esperar_log(m, "tunel: la conexión terminó", 40)
        time.sleep(2)
        casa2 = Casa(casa.chave, pub_tunel, porta=P, permitidos=[R])   # el sshd de casa vuelve (misma clave y puerto)
        casa2.esperar(f"forward ok 127.0.0.1:{R}", 60)
        r = cl.ssh("echo otra-vez", tempo=90)
        verificar(r.returncode == 0 and b"otra-vez" in r.stdout,
                  "tras matar el servidor de casa, el servicio vuelve a llamar solo y el túnel funciona otra vez")
        out = h317.comando_ate(m, "cat /logs/servicios/tunel.log /tmp/.servicios/servicios/tunel.log", 30)
        verificar("se vuelve a llamar en 5 s" in out and "aceptada por el servidor" in out,
                  f"registro del servicio: la llamada, el corte y la espera antes de volver a llamar ({out[-700:]!r})")
        out = h317.comando_ate(m, "tunel --desactivar; sleep 3; tunel --estado", 60)
        verificar("estado: desactivado" in out and "activado: no" in out, "tunel --desactivar lo apaga")
        casa2.esperar("conexión cerrada", 20)
        n = casa2.contar("conexión nueva")
        time.sleep(12)
        verificar(casa2.contar("conexión nueva") == n, "apagado: ya no vuelve a llamar")

        # --- la clave solo la lee root
        out = h317.comando_ate(m, "su sagui -c 'cat /etc/ssh/tunel_ed25519'; echo leido=$?", 30)
        verificar("PRIVATE KEY" not in out.split("leido=")[0].split("tunel_ed25519'")[-1],
                  "la clave del túnel no la puede leer una cuenta normal")
        casa2.matar()
    web.shutdown()


def maquina_normal():
    """La imagen normal: apagado, vacío, sin clave; la página de Configuración."""
    with Maquina("h603n", "ide", memoria="1G", snapshot=True, extras=["-nic", "user,model=e1000"]) as m:
        m.esperar_serial("sagui:/$", 180)
        time.sleep(3)
        out = h317.comando_ate(m, "tunel --estado; ls /etc/ssh", 30)
        verificar("estado: desactivado" in out and "servidor: (vacío)" in out and "usuario: (vacío)" in out and
                  "NO HAY" in out and "tunel_ed25519" not in out.split("estado: desactivado")[-1],   # lo que lista ls
                  f"imagen normal arrancada: desactivado, servidor y usuario vacíos, sin clave")
        out = h317.comando_ate(m, "tunel --activar; echo codigo=$?", 30)
        verificar("no se puede activar" in out and "falta el servidor" in out and "codigo=1" in out,
                  "imagen normal: --activar se niega sin servidor, usuario y clave")
        m.comando("configuracion --ventana tunel &", 20)
        esperar(lambda: "configuracion: tunel activado=0 servidor=[] usuario=[] clave=0" in m.serial(),
                "Configuración no abrió la página del túnel", 60)
        verificar(True, "Configuración > Red > Acceso remoto de pruebas: apagado, sin servidor ni clave")
        time.sleep(3)
        m.captura("H603-1-acceso-remoto")


def main():
    os.makedirs(TRAB, exist_ok=True)
    base.TRAB = TRAB
    comprobar_imagen_normal()
    comprobar_debug_conf()
    try:
        import cryptography  # noqa: F401
    except ImportError:
        print("  AVISO: sin la biblioteca cryptography no se puede montar el servidor de casa")
        return
    maquina()
    maquina_normal()


if __name__ == "__main__":
    try:
        main()
        print("H603 OK")
    except FalhaTeste as e:
        print("FALHOU:", e)
        sys.exit(1)
