#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H543b (D543, ampliación) - Cube: el botón «Descargar los datos originales del juego».

El lanzador de Cube baja los datos de la web original, comprueba su suma SHA-256 e instala en /jogos/Cube.
NUNCA se usan los datos reales: aquí se sirve por HTTPS (con una autoridad de pruebas) un paquete SINTÉTICO
pequeño, con su SHA-256, desde un servidor local (10.0.2.2, el anfitrión visto desde QEMU) que imita las
redirecciones de SourceForge.

  fuentes   la URL y la suma de la ventana son las de tools/cube_datos.sh, catálogos en y pt_BR completos,
            decisión y documentación al día, el botón en las dos ventanas del lanzador.
  saguios   en QEMU, desde la ventana (capturas H543-5 a H543-11):
            - sin datos y con el paquete libre se ofrece el botón «Descargar los datos originales del juego»;
            - la ventana muestra el aviso (datos de sus autores, uso propio), la URL, la web, el tamaño y la suma;
            - suma mala: error claro y no queda nada (ni /jogos/Cube ni temporales);
            - sin red (puerto cerrado): error claro y no queda nada;
            - Cancelar a mitad de la descarga: no queda nada;
            - descarga correcta (con redirección): barra de progreso, suma correcta, instalación confinada
              (lo que no es del juego y «..» se descartan) y los datos quedan en /jogos/Cube.

Uso: h543b_cube_descarga.py [fuentes] [saguios]   (sin nada: todo)
"""
import gzip
import hashlib
import io
import os
import re
import shutil
import ssl
import struct
import subprocess
import sys
import tarfile
import threading
import time
import zlib
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, FalhaTeste, RAIZ, APPS_RAIZ, SAIDA  # noqa: E402

TRAB = os.path.join(SAIDA, "h543b")
CUBE = os.path.join(RAIZ, "userland", "terceros", "cube")


def lee(*partes):
    return open(os.path.join(RAIZ, *partes), encoding="utf-8").read()


def fuentes():
    h = lee("userland", "terceros", "cube", "plataforma", "descarga_cube.h")
    sh = lee("tools", "cube_datos.sh")
    url_h = re.search(r'CUBE_DATOS_URL\s+"([^"]+)"', h).group(1)
    sha_h = re.search(r'CUBE_DATOS_SHA256\s+"([0-9a-f]{64})"', h).group(1)
    verificar(re.search(r'^URL="%s"' % re.escape(url_h), sh, re.M) is not None, "la URL de la ventana es la de tools/cube_datos.sh")
    verificar(re.search(r"^SHA256=%s" % sha_h, sh, re.M) is not None, "la suma de la ventana es la de tools/cube_datos.sh")
    verificar("sourceforge.net/projects/cube/" in url_h and "cubeengine.com" in h, "origen: SourceForge y cubeengine.com")
    c = lee("userland", "terceros", "cube", "plataforma", "principal_cube.c")
    verificar(c.count("Descargar los datos originales del juego") >= 2, "el botón está en las dos ventanas del lanzador")
    verificar("--descargar" in c and "SOLO PARA PRUEBAS" in c, "las opciones de origen alternativo están marcadas solo para pruebas")
    d = lee("userland", "terceros", "cube", "plataforma", "descarga_cube.c")
    verificar("sha256_fim" in d and "apagar_arvore" in d and "ruta_permitida" in d, "suma, limpieza y rutas confinadas")
    for idioma in ("en", "pt_BR"):
        po = lee("idiomas", idioma, "cube.po")
        verificar("Descargar los datos originales del juego" in po, "catálogo %s: el botón" % idioma)
        verificar(not re.search(r'msgid "(?!")[^\n]+"\nmsgstr ""\n', po), "catálogo %s: sin cadenas sin traducir" % idioma)
    verificar("D543" in lee("docs", "decisoes.md") and "Descargar los datos originales" in lee("docs", "decisoes.md"), "decisión: ampliación de D543")
    verificar("Descargar los datos originales" in lee("docs", "cube.md"), "docs/cube.md al día")
    for sufijo in ("", "_EN", "_PT"):
        verificar("SHA-256" in lee("rootfs", "ayuda", "cube%s.md" % sufijo) or "sha-256" in lee("rootfs", "ayuda", "cube%s.md" % sufijo).lower(),
                  "ayuda cube%s.md habla de la descarga" % sufijo)
    verificar(not re.search("[Ͱ-ӿ　-鿿]", c + d + h), "sin otros alfabetos")


# ------------------------------------------------------------------ el paquete sintético y el servidor

def png_minimo():
    def trozo(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xffffffff)
    fila = b"\x00" + b"\x20\x40\x80" * 4
    return b"\x89PNG\r\n\x1a\n" + trozo(b"IHDR", struct.pack(">IIBBBBB", 4, 4, 8, 2, 0, 0, 0)) + \
        trozo(b"IDAT", zlib.compress(fila * 4)) + trozo(b"IEND", b"")


def paquete(malo=False):
    """Un tar.gz como el de Cube (carpeta «cube/»), con datos inventados, más trampas que NO deben instalarse."""
    import random
    rnd = random.Random(543)
    mapa = bytes(rnd.getrandbits(8) for _ in range(256)) * 20000   # ~5 MB que se comprimen poco por la repetición larga: da tiempo a ver la barra
    mapa = bytes(rnd.getrandbits(8) for _ in range(1 << 21)) + mapa[:1 << 20]
    miembros = {
        "cube/data/newchars.png": png_minimo(),
        "cube/data/menus.cfg": b"// sintetico\n",
        "cube/packages/base/metl3.cgz": mapa,
        "cube/packages/aard/nota.txt": b"textura inventada\n",
        "cube/autoexec.cfg": b"// vacio\n",
        "cube/readme.html": b"<html>sintetico</html>\n",
        "cube/otra/cosa.txt": b"no es del juego: no debe instalarse\n",
        "cube/../../escapa.txt": b"fuera del destino: no debe instalarse\n",
    }
    if malo:
        miembros["cube/packages/base/metl3.cgz"] = mapa[:-1] + b"X"
    b = io.BytesIO()
    with tarfile.open(fileobj=b, mode="w") as t:
        for n, d in miembros.items():
            ti = tarfile.TarInfo(n)
            ti.size = len(d)
            ti.mtime = 1124000000
            t.addfile(ti, io.BytesIO(d))
    z = io.BytesIO()
    with gzip.GzipFile(fileobj=z, mode="wb", mtime=0) as g:
        g.write(b.getvalue())
    return z.getvalue(), hashlib.sha256(mapa).hexdigest()


def certificados(d):
    os.makedirs(d, exist_ok=True)
    ca_k, ca_c = os.path.join(d, "ca.key"), os.path.join(d, "ca.pem")
    k, csr, c, ext = (os.path.join(d, x) for x in ("srv.key", "srv.csr", "srv.pem", "ext.cnf"))
    run = lambda *a: subprocess.run(a, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    run("openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", ca_k)
    run("openssl", "req", "-x509", "-new", "-key", ca_k, "-sha256", "-days", "30", "-subj", "/CN=Autoridad H543b", "-out", ca_c)
    run("openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", k)
    run("openssl", "req", "-new", "-key", k, "-subj", "/CN=10.0.2.2", "-out", csr)
    open(ext, "w").write("subjectAltName=IP:10.0.2.2\nbasicConstraints=CA:FALSE\nkeyUsage=digitalSignature\nextendedKeyUsage=serverAuth\n")
    run("openssl", "x509", "-req", "-in", csr, "-CA", ca_c, "-CAkey", ca_k, "-CAcreateserial", "-days", "30", "-sha256",
        "-extfile", ext, "-out", c)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(c, k)
    return ctx, ca_c


class Servidor:
    """Imita SourceForge: /download redirige (302) a un «espejo» que sirve el paquete, despacio, para ver la barra."""

    def __init__(self, ctx, bueno, malo):
        peticiones = self.peticiones = []

        class H(BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *a):
                pass

            def do_GET(self):
                peticiones.append(self.path)
                if self.path in ("/download", "/malo/download"):
                    self.send_response(302)
                    self.send_header("Location", "/espejo" + self.path.replace("/download", "") + "/paquete.tar.gz?viasf=1&e=1")
                    self.send_header("Content-Length", "0")
                    self.send_header("Connection", "close")
                    self.end_headers()
                    return
                if self.path.startswith("/espejo/malo/paquete.tar.gz"):
                    datos = malo
                elif self.path.startswith("/espejo/paquete.tar.gz"):
                    datos = bueno
                else:
                    self.send_error(404)
                    return
                self.send_response(200)
                self.send_header("Content-Length", str(len(datos)))
                self.send_header("Connection", "close")
                self.end_headers()
                try:
                    for i in range(0, len(datos), 65536):
                        self.wfile.write(datos[i:i + 65536])
                        time.sleep(0.08)
                except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
                    pass

        self.srv = ThreadingHTTPServer(("0.0.0.0", 0), H)
        self.srv.socket = ctx.wrap_socket(self.srv.socket, server_side=True)
        self.puerto = self.srv.server_address[1]
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()

    def cerrar(self):
        self.srv.shutdown()


# ------------------------------------------------------------------ en QEMU

def jogos_con_ca(ca):
    d = os.path.join(TRAB, "jogos")
    shutil.rmtree(d, ignore_errors=True)
    shutil.copytree(os.path.join(RAIZ, "rootfs", "jogos", "CubeLibre"), os.path.join(d, "CubeLibre"))
    shutil.copy(ca, os.path.join(d, "ca.pem"))   # un archivo suelto en /jogos: el lanzador solo mira subcarpetas
    return d


def saguios():
    from h60_barra_tareas import esperar
    import h136_opentyrian as h136
    os.makedirs(TRAB, exist_ok=True)
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "cube")):
        raise FalhaTeste("la imagen no lleva cube (make)")
    ctx, ca = certificados(os.path.join(TRAB, "pki"))
    bueno, sha_mapa = paquete()
    malo, _ = paquete(malo=True)
    suma = hashlib.sha256(bueno).hexdigest()
    srv = Servidor(ctx, bueno, malo)
    base = "https://10.0.2.2:%d" % srv.puerto
    print("    paquete sintético: %d bytes, SHA-256 %s" % (len(bueno), suma))
    opciones = "--descarga-suma %s --descarga-tam %d --descarga-cacert /jogos/ca.pem" % (suma, len(bueno))
    img = imagem_de_teste("h543b", ["--vesa", "--jogos", jogos_con_ca(ca), "--jogos-mb", "64", "--apps", APPS_RAIZ])
    try:
        with Maquina("h543b", "ide", imagem=img, memoria="768M") as m:
            esperar(m, r"sagui:/\$", 150)
            time.sleep(4)
            h136.focar_terminal(m)

            def lanzar(args, patron, tiempo=120):
                marca = len(m.serial())
                m.digitar("/apps/bin/cube " + args, 0.04)
                m.tecla("ret")
                esperar(m, patron, tiempo, desde=marca)
                return marca

            def salir(marca):
                esperar(m, r"processo \d+ \(cube\) terminou com codigo (\d+)", 120, desde=marca)
                time.sleep(1)
                h136.focar_terminal(m)

            def nada_a_medias(que):
                out = m.comando("ls -a /jogos", 30)
                verificar("Cube-descarga" not in out and not re.search(r"(^|\s)Cube(\s|$)", out.replace("CubeLibre", "")), que + ": no queda nada a medias en /jogos (%r)" % out[-120:])

            # 1. solo el paquete libre: la ventana de oferta trae el botón
            marca = lanzar("", r"\[CUBE\] solo el paquete libre")
            time.sleep(1.5)
            m.captura("H543-5-cube-oferta")
            verificar(True, "con solo el paquete libre el lanzador ofrece «Descargar los datos originales del juego»")
            m.tecla("esc", 1.0)
            salir(marca)

            # 1a. la segunda vez la oferta NO sale: Cube arranca directo con el paquete libre (queda la marca)
            marca = lanzar("", r"\[CUBE\] datos en /jogos/CubeLibre", 120)
            verificar("solo el paquete libre" not in m.serial()[marca:], "la segunda vez no se vuelve a ofrecer la descarga")
            time.sleep(8)
            m.tecla("alt-f4", 1.0)
            salir(marca)
            verificar(".oferta_vista" in m.comando("ls -a /jogos/CubeLibre", 30), "queda la marca .oferta_vista en la carpeta del paquete libre")

            # 1b. la ventana con el origen REAL (URL y suma de verdad); no se pulsa «Descargar»: no se baja nada
            marca = lanzar("--descargar", r"\[CUBE-DESCARGA\] ventana abierta")
            time.sleep(1.5)
            m.captura("H543-11-cube-descarga-origen")
            m.tecla("esc", 1.0)
            salir(marca)
            verificar("bajando" not in m.serial()[marca:], "con el origen real solo se muestra la ventana (no se baja nada)")

            # 2. suma mala
            marca = lanzar("--descargar --descarga-url %s/malo/download %s" % (base, opciones), r"\[CUBE-DESCARGA\] ventana abierta")
            time.sleep(1.5)
            m.captura("H543-6-cube-descarga-aviso")
            m.tecla("ret", 0.3)
            esperar(m, r"\[CUBE-DESCARGA\] error: ([^\r\n]*)", 180, desde=marca)
            time.sleep(1)
            m.captura("H543-7-cube-descarga-suma-mala")
            err = re.findall(r"\[CUBE-DESCARGA\] error: ([^\r\n]*)", m.serial()[marca:])[-1]
            verificar("SHA-256" in err, "suma mala: error claro (%s)" % err)
            verificar(any(p.startswith("/espejo/malo/") for p in srv.peticiones), "se siguió la redirección del servidor")
            m.tecla("esc", 1.0)
            salir(marca)
            nada_a_medias("suma mala")

            # 3. sin red (nadie escucha en ese puerto)
            marca = lanzar("--descargar --descarga-url https://10.0.2.2:1/download %s --descarga-auto" % opciones, r"\[CUBE-DESCARGA\] error: ([^\r\n]*)", 120)
            time.sleep(1)
            m.captura("H543-8-cube-descarga-sin-red")
            err = re.findall(r"\[CUBE-DESCARGA\] error: ([^\r\n]*)", m.serial()[marca:])[-1]
            verificar("conexi" in err, "sin red: error claro (%s)" % err)
            m.tecla("esc", 1.0)
            salir(marca)
            nada_a_medias("sin red")

            # 4. Cancelar a mitad de la descarga
            marca = lanzar("--descargar --descarga-url %s/download %s --descarga-auto" % (base, opciones), r"\[CUBE-DESCARGA\] bajando")
            time.sleep(2.0)
            m.captura("H543-9-cube-descarga-progreso")
            m.tecla("esc", 1.0)
            esperar(m, r"\[CUBE-DESCARGA\] cancelada", 30, desde=marca)
            verificar(True, "Cancelar a mitad de la descarga")
            time.sleep(1)
            m.tecla("esc", 1.0)
            salir(marca)
            nada_a_medias("cancelar")

            # 5. descarga correcta
            marca = lanzar("--descargar --descarga-url %s/download %s" % (base, opciones), r"\[CUBE-DESCARGA\] ventana abierta")
            time.sleep(1)
            m.tecla("ret", 0.3)
            esperar(m, r"\[CUBE-DESCARGA\] suma SHA-256 correcta", 240, desde=marca)
            verificar(True, "la suma SHA-256 del paquete coincide")
            esperar(m, r"\[CUBE-DESCARGA\] instalado en /jogos/Cube", 240, desde=marca)
            time.sleep(1)
            m.captura("H543-10-cube-descarga-lista")
            verificar("EXCECAO" not in m.serial()[marca:] and "PANICO" not in m.serial()[marca:], "sin excepciones ni pánico")
            m.tecla("esc", 1.0)   # Cerrar
            salir(marca)
            out = m.comando("ls /jogos/Cube /jogos/Cube/data /jogos/Cube/packages/base; ls -a /jogos; ls /escapa.txt /jogos/otra /jogos/Cube/otra", 30)
            verificar("newchars.png" in out and "metl3.cgz" in out and "autoexec.cfg" in out and "savegames" in out, "los datos quedan en /jogos/Cube (%r)" % out[-300:])
            verificar("Cube-descarga" not in out, "sin temporales")
            verificar(out.count("no existe") >= 3, "nada fuera de las carpetas del juego (sin /escapa.txt ni /jogos/otra)")
            out = m.comando("sha256sum /jogos/Cube/packages/base/metl3.cgz", 60)
            verificar(sha_mapa in out, "el mapa instalado es el del paquete (SHA-256 %s)" % sha_mapa[:12])
            out = m.comando("cat /jogos/Cube/otra/cosa.txt; cat /escapa.txt; cat /jogos/escapa.txt", 30)
            verificar("no debe instalarse" not in out.replace("cat ", ""), "lo que no es del juego y «..» no se instalan")
            # 6. ya instalado: el lanzador lo encuentra (nota 2) y no ofrece nada
            marca = len(m.serial())
            m.digitar("/apps/bin/cube --descargar --descarga-url %s/download %s" % (base, opciones), 0.04)
            m.tecla("ret")
            esperar(m, r"\[CUBE-DESCARGA\] ventana abierta", 60, desde=marca)
            m.tecla("ret", 0.3)
            esperar(m, r"\[CUBE-DESCARGA\] error: Ya existe", 30, desde=marca)
            verificar(True, "si ya hay datos en /jogos/Cube no se pisan")
            m.tecla("esc", 1.0)
            salir(marca)
    finally:
        srv.cerrar()


def main():
    pedidas = sys.argv[1:] or ["fuentes", "saguios"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H543b OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
