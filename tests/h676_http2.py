#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H676 (D676) - Cipó con HTTP/2: ALPN, HPACK, multiplexado y vuelta a HTTP/1.1.

Partes (sin argumentos, todas menos «real»):
  anfitrion  userland/libtls/hpack.c en el PC (tests/h676_unidad.c): enteros (RFC 7541 C.1), los
             vectores C.2-C.6 (literales, peticiones y respuestas con y sin Huffman, tabla de 256 que
             desaloja), Huffman de ida y vuelta, rellenos malos, índices fuera de la tabla,
             actualización de tamaño a destiempo, la traducción de una petición HTTP/1.1 a HPACK
             (sin Connection/Host/Upgrade, :authority con el puerto) y la validación de cabeceras
             (mayúsculas, CR/LF en valores: no se pueden colar cabeceras). El código de Huffman de
             hpack_huffman.h se comprueba canónico.
  qemu       Cipó (--hilos 4) abre una página HTTPS de tests/h2_servidor.py (ALPN h2): 40 imágenes,
             CSS y JS por UNA conexión HTTP/2 con varios flujos a la vez; el panel Red dice «h2» por
             petición; y un script hace fetch() contra rutas con trucos: cookies y redirección, gzip,
             POST con cuerpo, 600 KB (ventanas de 64 KB del servidor y la nuestra de 256 KB), relleno,
             trailers, 103, CONTINUATION, tabla HPACK a 0, PING del servidor, REFUSED_STREAM y GOAWAY
             (se repiten por HTTP/1.1), cabecera mal formada (RST y repetición) y un error de protocolo
             (GOAWAY PROTOCOL_ERROR del Cipó; desde ahí, ese servidor va por HTTP/1.1).
  h1         un servidor que solo sabe HTTP/1.1 (ALPN http/1.1): todo sigue igual.
  medir      tiempo de carga de la página de 40 imágenes + 4 CSS + 4 JS (150 ms de latencia por
             recurso) con HTTP/1.1 (--http1) y con HTTP/2, con 4 y 12 hilos.
  real       (opcional, con red) Wikipedia, GitHub y Google por HTTP/2; se omite si no hay red.
Con KVM: sg kvm -c "SAGUI_KVM=1 python3 tests/h676_http2.py".
"""
import datetime
import gzip
import ipaddress
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, RAIZ, SAIDA, opcoes_apps  # noqa: E402
import h2_servidor as H  # noqa: E402

PASTA = os.path.join(SAIDA, "h676")
LAT = 0.15
N_IMG = 40
IMAGENES = [0]   # imágenes pedidas al servidor (la página espera a que estén antes de romper la conexión)

# ------------------------------------------------------------------ parte 1: en el anfitrión

# RFC 7541, apéndice C (C.2 a C.6): (bloque, cabeceras, tamaño de la tabla después)
C2 = [("400a637573746f6d2d6b65790d637573746f6d2d686561646572", [("custom-key", "custom-header")], 55),
      ("040c2f73616d706c652f70617468", [(":path", "/sample/path")], 0),
      ("100870617373776f726406736563726574", [("password", "secret")], 0),
      ("82", [(":method", "GET")], 0)]
REQ = [(":method", "GET"), (":scheme", "http"), (":path", "/"), (":authority", "www.example.com")]
REQ2 = REQ + [("cache-control", "no-cache")]
REQ3 = [(":method", "GET"), (":scheme", "https"), (":path", "/index.html"), (":authority", "www.example.com"), ("custom-key", "custom-value")]
C3 = [("828684410f7777772e6578616d706c652e636f6d", REQ, 57),
      ("828684be58086e6f2d6361636865", REQ2, 110),
      ("828785bf400a637573746f6d2d6b65790c637573746f6d2d76616c7565", REQ3, 164)]
C4 = [("828684418cf1e3c2e5f23a6ba0ab90f4ff", REQ, 57),
      ("828684be5886a8eb10649cbf", REQ2, 110),
      ("828785bf408825a849e95ba97d7f8925a849e95bb8e8b4bf", REQ3, 164)]
R1 = [(":status", "302"), ("cache-control", "private"), ("date", "Mon, 21 Oct 2013 20:13:21 GMT"), ("location", "https://www.example.com")]
R2 = [(":status", "307")] + R1[1:]
R3 = [(":status", "200"), ("cache-control", "private"), ("date", "Mon, 21 Oct 2013 20:13:22 GMT"), ("location", "https://www.example.com"),
      ("content-encoding", "gzip"), ("set-cookie", "foo=ASDJKHQKBZXOQWEOPIUAXQWEOIU; max-age=3600; version=1")]
C5 = [("4803333032580770726976617465611d4d6f6e2c203231204f637420323031332032303a31333a323120474d546e1768747470733a2f2f7777772e6578616d706c652e636f6d", R1, 222),
      ("4803333037c1c0bf", R2, 222),
      ("88c1611d4d6f6e2c203231204f637420323031332032303a31333a323220474d54c05a04677a69707738666f6f3d4153444a4b48514b425a584f5157454f50495541585157454f49553b206d61782d6167653d333630303b2076657273696f6e3d31", R3, 215)]
C6 = [("488264025885aec3771a4b6196d07abe941054d444a8200595040b8166e082a62d1bff6e919d29ad171863c78f0b97c8e9ae82ae43d3", R1, 222),
      ("4883640effc1c0bf", R2, 222),
      ("88c16196d07abe941054d444a8200595040b8166e084a62d1bffc05a839bd9ab77ad94e7821dd7f2e6c7b335dfdfcd5b3960d5af27087f3672c1ab270fb5291f9587316065c003ed4ee5b1063d5007", R3, 215)]


def compilar_unidad():
    d = tempfile.mkdtemp(dir=SAIDA, prefix="h676-")
    exe = os.path.join(d, "unidad")
    r = subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-DSAGUI_HOST", "-I", os.path.join(RAIZ, "userland", "inc"),
                        "-I", os.path.join(RAIZ, "kernel", "inc"), "-I", os.path.join(RAIZ, "userland", "libtls"),
                        "-o", exe, os.path.join(RAIZ, "tests", "h676_unidad.c"), os.path.join(RAIZ, "userland", "libtls", "hpack.c")],
                       capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, "hpack.c compila en el anfitrión sin avisos " + r.stderr[:1500])
    return exe


def rodar(exe, ordens):
    r = subprocess.run([exe], input="\n".join(ordens) + "\n", capture_output=True, text=True, encoding="latin-1")
    return r.stdout


def bloques(saida):
    """La salida en grupos: las líneas de cabecera hasta cada «=...»."""
    out, cur = [], []
    for l in saida.split("\n"):
        if l.startswith("="):
            out.append((cur, l[1:]))
            cur = []
        elif l:
            k, v = l.split(": ", 1) if ": " in l else (l.rstrip(":"), "")
            cur.append((k, v))
    return out


def parte_anfitrion():
    # El código de Huffman: canónico y completo (cada longitud, códigos seguidos en el orden de los símbolos).
    huff = H.HUFF
    orden = sorted(range(257), key=lambda s: (huff[s][1], s))
    cod, ln, ok = None, None, True
    for s in orden:
        c, l = huff[s]
        if cod is not None:
            cod = (cod + 1) << (l - ln)
            ok = ok and cod == c
        else:
            cod = c
        ln = l
    kraft = sum(2 ** -huff[s][1] for s in range(257))
    verificar(ok and abs(kraft - 1.0) < 1e-12 and huff[ord("/")] == (0x18, 6) and huff[256] == (0x3fffffff, 30),
              "el código de Huffman de hpack_huffman.h es canónico y completo (Kraft = 1; '/' = 011000, EOS = 30 unos)")
    exe = compilar_unidad()
    # C.1: enteros
    s = rodar(exe, ["I 5 10", "I 5 1337", "I 8 42", "I 7 127", "I 4 268435455"]).split("\n")
    verificar(s[:4] == ["0a", "1f9a0a", "2a", "7f00"] and s[4] == "0ff0ffff7f",
              f"enteros con prefijo (RFC 7541 C.1: 10, 1337 y 42) de ida y vuelta: {s[:5]}")
    # C.2 a C.6
    for nome, casos, lim in (("C.2", C2, 4096), ("C.3", C3, 4096), ("C.4", C4, 4096), ("C.5", C5, 256), ("C.6", C6, 256)):
        ordens = [f"T {lim}"] if nome != "C.2" else []
        for hx, _, _ in casos:
            if nome == "C.2":
                ordens.append("T 4096")
            ordens.append("D " + hx)
        res = [b for b in bloques(rodar(exe, ordens)) if not b[1].startswith("ok")]
        bien = len(res) == len(casos) and all(r[0] == c[1] and r[1].startswith(f"tam {c[2]} ") for r, c in zip(res, casos))
        verificar(bien, f"RFC 7541 {nome}: {len(casos)} bloques, cabeceras y tamaño de la tabla dinámica {[r[1] for r in res]}")
    # Huffman de ida y vuelta (todos los bytes) y C.4.1 suelto
    todos = "".join(chr(i) for i in range(1, 256) if chr(i) not in "\n\r")
    e = rodar(exe, ["E www.example.com", "E " + todos]).split("\n")
    d = rodar(exe, ["H " + e[0], "H " + e[1]]).split("\n")
    verificar(e[0] == "f1e3c2e5f23a6ba0ab90f4ff" and d[0] == "=www.example.com" and d[1] == "=" + todos,
              "Huffman: «www.example.com» como en C.4.1 y los 253 bytes de ida y vuelta")
    # errores: relleno de 8 bits, relleno con un cero, EOS dentro, índice fuera de la tabla, tamaño a destiempo,
    # tamaño mayor que el anunciado, entero que no acaba, longitud que se sale del bloque
    malos = rodar(exe, ["H f1e3c2e5f23a6ba0ab90f4ffff", "H fe", "H ffffffff", "T 4096", "D be", "D 823fe11f", "D 3fe21f",
                        "D 1f", "D 0085f1e3c2e5"]).split("\n")
    malos = [m for m in malos if m.startswith("=") and m != "=ok"]
    verificar(len(malos) == 8 and all(m.startswith("=erro") for m in malos),
              f"HPACK rechaza: relleno largo, relleno con ceros, EOS, índice 62 sin tabla, tamaño a destiempo y mayor que 4096, entero y cadena cortados: {malos}")
    # una tabla de 4096 llena y desalojada: 200 cabeceras con índice
    ordens = ["T 4096"]
    for i in range(200):
        n, v = f"x-cab-{i}", "v" * (i % 50)
        ordens.append("D 40" + bytes([len(n)]).hex() + n.encode().hex() + bytes([len(v)]).hex() + v.encode().hex())
    ordens.append("D " + (0x80 | 62).to_bytes(1, "big").hex())   # la más nueva
    res = bloques(rodar(exe, ordens))
    ult = res[-1]
    verificar(ult[0] == [("x-cab-199", "v" * 49)] and all(int(r[1].split()[1]) <= 4096 for r in res[1:]),
              f"tabla dinámica: 200 entradas que desalojan sin pasar de 4096 bytes; el índice 62 es la última ({ult[1]})")
    # petición HTTP/1.1 -> HTTP/2
    ped = ("POST /api/x?y=1 HTTP/1.1\r\nHost: ejemplo.org:8443\r\nUser-Agent: Cipo\r\nAccept: */*\r\nCookie: a=1; b=2\r\n"
           "Content-Type: text/plain\r\nContent-Length: 5\r\nTE: gzip\r\nUpgrade: h2c\r\nKeep-Alive: 5\r\nConnection: close\r\n\r\n")
    res = bloques(rodar(exe, ["P " + ped.encode().hex()]))[0]
    esperado = [(":method", "POST"), (":scheme", "https"), (":authority", "ejemplo.org:8443"), (":path", "/api/x?y=1"),
                ("user-agent", "Cipo"), ("accept", "*/*"), ("cookie", "a=1; b=2"), ("content-type", "text/plain"), ("content-length", "5")]
    verificar(res[0] == esperado and res[1].startswith("metodo POST") and "erro 0" in res[1],
              f"petición HTTP/1.1 -> HPACK: seudo-cabeceras primero, minúsculas, sin Host/TE/Upgrade/Keep-Alive/Connection ({res[1]})")
    # validación de cabeceras de respuesta
    v = rodar(exe, ["V content-type\ttext/html", "V :status\t200", "V Content-Type\ttext/html", "V x-a\tuno\\r\\nset-cookie: b=2",
                    "V x-b\tcero\\0", "V connection\tclose", "V transfer-encoding\tchunked", "V x c\tespacio", "V x-d\t  con espacios  "]).split("\n")
    verificar(v[:9] == ["=0", "=1", "=-1", "=-1", "=-1", "=-1", "=-1", "=-1", "=0"],
              f"cabeceras de respuesta: mayúsculas, CR/LF y NUL en el valor (no se cuelan cabeceras), Connection y Transfer-Encoding rechazadas {v[:9]}")


# ------------------------------------------------------------------ certificados y servidor

def gerar_pki():
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec
    from cryptography.x509.oid import ExtendedKeyUsageOID, NameOID
    if os.path.exists(PASTA):
        shutil.rmtree(PASTA)
    os.makedirs(PASTA)
    agora = datetime.datetime.now(datetime.timezone.utc)

    def nome(cn):
        return x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn), x509.NameAttribute(NameOID.ORGANIZATION_NAME, "SaguiOS pruebas")])
    ca_k = ec.generate_private_key(ec.SECP256R1())
    ca = (x509.CertificateBuilder().subject_name(nome("CA h676")).issuer_name(nome("CA h676")).public_key(ca_k.public_key())
          .serial_number(x509.random_serial_number()).not_valid_before(agora - datetime.timedelta(days=1))
          .not_valid_after(agora + datetime.timedelta(days=30))
          .add_extension(x509.BasicConstraints(ca=True, path_length=None), critical=True)
          .add_extension(x509.KeyUsage(False, False, False, False, False, True, True, False, False), critical=True)
          .sign(ca_k, hashes.SHA256()))
    k = ec.generate_private_key(ec.SECP256R1())
    c = (x509.CertificateBuilder().subject_name(nome("servidor h2")).issuer_name(ca.subject).public_key(k.public_key())
         .serial_number(x509.random_serial_number()).not_valid_before(agora - datetime.timedelta(days=1))
         .not_valid_after(agora + datetime.timedelta(days=30))
         .add_extension(x509.BasicConstraints(ca=False, path_length=None), critical=True)
         .add_extension(x509.ExtendedKeyUsage([ExtendedKeyUsageOID.SERVER_AUTH]), critical=False)
         .add_extension(x509.SubjectAlternativeName([x509.IPAddress(ipaddress.ip_address("10.0.2.2"))]), critical=False)
         .sign(ca_k, hashes.SHA256()))
    with open(os.path.join(PASTA, "ca.pem"), "wb") as f:
        f.write(ca.public_bytes(serialization.Encoding.PEM))
    with open(os.path.join(PASTA, "servidor.pem"), "wb") as f:
        f.write(c.public_bytes(serialization.Encoding.PEM))
        f.write(k.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))


def png(r, g, b, n=24):
    def trozo(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    fila = b"\x00" + bytes([r, g, b]) * n
    return (b"\x89PNG\r\n\x1a\n" + trozo(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 2, 0, 0, 0))
            + trozo(b"IDAT", zlib.compress(fila * n)) + trozo(b"IEND", b""))


GRANDE = bytes((i * 7 + (i >> 9)) & 0xFF for i in range(600 * 1024))

JS_PRUEBAS = r"""
function espera(ms) { return new Promise(function (ok) { setTimeout(ok, ms); }); }
function t(n, ok, d) { console.log('H676 ' + n + ' ' + (ok ? 'OK' : 'FALHA ' + (d === undefined ? '' : String(d).slice(0, 160)))); }
async function pruebas() {
  try {
    var r = await fetch('/eco?a=1'); var x = await r.text(); t('eco', r.status === 200 && x === 'eco GET /eco?a=1 h2', x);
    r = await fetch('/galleta'); x = await r.text();
    r = await fetch('/redir'); x = await r.text(); t('cookie-redir', r.status === 200 && x === 'galleta=h2ok' && r.redirected, x + ' ' + r.url);
    r = await fetch('/gzip'); x = await r.text(); t('gzip', x.length === 6000 && x.slice(0, 12) === 'comprimido h', x.length);
    r = await fetch('/post', { method: 'POST', body: 'cuerpo de prueba 12345', headers: { 'Content-Type': 'text/plain' } });
    x = await r.text(); t('post', x === 'post 22 cuerpo de prueba 12345', x);
    r = await fetch('/grande'); var ab = await r.arrayBuffer(); var u = new Uint8Array(ab); var bien = u.length === 614400;
    for (var i = 0; bien && i < u.length; i += 997) if (u[i] !== (((i * 7) + (i >> 9)) & 255)) bien = false;
    t('grande', bien, u.length);
    r = await fetch('/relleno'); x = await r.text(); t('relleno', x === 'con relleno', x);
    r = await fetch('/trailers'); x = await r.text(); t('trailers', x === 'con trailers', x);
    r = await fetch('/info103'); x = await r.text(); t('103', r.status === 200 && x === 'tras 103', r.status + ' ' + x);
    r = await fetch('/continuation'); x = await r.text(); t('continuation', x === 'cabeceras largas' && r.headers.get('x-larga-12') === 'z'.repeat(400), x);
    r = await fetch('/tabla0'); x = await r.text(); t('tabla0', x === 'tabla vaciada' && r.headers.get('x-tabla') === 'cero', x);
    r = await fetch('/eco?b=2'); x = await r.text(); t('tras-tabla0', x === 'eco GET /eco?b=2 h2', x);
    r = await fetch('/ping'); x = await r.text(); t('ping', x === 'ping enviado', x);
    // lo que sigue rompe la conexión a propósito: antes, que acaben las imágenes (van por la misma conexión)
    for (var i = 0; i < 150; i++) { r = await fetch('/imagenes'); x = await r.text(); if (+x >= 40) break; await espera(200); }
    await espera(1500);
    t('imagenes', +x >= 40, x);
    r = await fetch('/rechazado'); x = await r.text(); t('rechazado', x === 'rechazado http/1.1', x);
    r = await fetch('/goaway'); x = await r.text(); t('goaway', x === 'goaway http/1.1', x);
    r = await fetch('/eco?c=3'); x = await r.text(); t('tras-goaway', x === 'eco GET /eco?c=3 h2', x);
    r = await fetch('/mayusculas'); x = await r.text(); t('mayusculas', x === 'mayusculas http/1.1', x);
    r = await fetch('/protocolo'); x = await r.text(); t('protocolo', x === 'protocolo http/1.1', x);
    r = await fetch('/eco?d=4'); x = await r.text(); t('tras-protocolo', x === 'eco GET /eco?d=4 http/1.1', x);
  } catch (e) { console.log('H676 EXCEPCION ' + e + ' ' + (e && e.stack)); }
  console.log('H676 FIN');
}
pruebas();
"""


def ruta(metodo, camino, cabs, corpo, proto):
    d = dict(cabs)
    html = [("content-type", "text/html; charset=utf-8")]
    txt = [("content-type", "text/plain")]
    if camino in ("/muchos.html", "/pruebas.html", "/m"):
        css = "".join(f'<link rel="stylesheet" href="/c{i}.css">' for i in range(4))
        js = "".join(f'<script src="/s{i}.js"></script>' for i in range(4))
        imgs = "".join(f'<img src="/img/{i}.png" width="24" height="24"> ' for i in range(N_IMG))
        extra = f"<script>{JS_PRUEBAS}</script>" if camino == "/pruebas.html" else ""
        h = (f"<!doctype html><html><head><title>Muchos recursos</title>{css}{js}</head><body><h1>HTTP/2</h1>"
             f"<p>{imgs}</p>{extra}</body></html>")
        return H.Respuesta(200, html, h.encode())
    if re.match(r"/c\d\.css$", camino):
        return H.Respuesta(200, [("content-type", "text/css")], b"body { background: #f4f8ee; } h1 { color: #20508a; }", LAT)
    m = re.match(r"/s(\d)\.js$", camino)
    if m:
        return H.Respuesta(200, [("content-type", "application/javascript")], f"console.log('script-{m.group(1)}');".encode(), LAT)
    if camino == "/imagenes":
        return H.Respuesta(200, txt + [("cache-control", "no-store")], str(IMAGENES[0]).encode())
    m = re.match(r"/img/(\d+)\.png$", camino)
    if m:
        IMAGENES[0] += 1
        n = int(m.group(1))
        return H.Respuesta(200, [("content-type", "image/png"), ("cache-control", "no-store")], png(n * 40 % 256, 140, 255 - n * 40 % 256), LAT)
    if camino.startswith("/eco"):
        return H.Respuesta(200, txt, f"eco {metodo} {camino} {proto}".encode())
    if camino == "/galleta":
        return H.Respuesta(200, txt + [("set-cookie", "galleta=h2ok; Path=/; Secure")], b"puesta")
    if camino == "/redir":
        return H.Respuesta(302, [("location", "/ver-galleta")], b"")
    if camino == "/ver-galleta":
        return H.Respuesta(200, txt, d.get("cookie", "sin cookie").encode())
    if camino == "/gzip":
        cuerpo = ("comprimido h2 " * 500)[:6000].encode()
        return H.Respuesta(200, txt + [("content-encoding", "gzip")], gzip.compress(cuerpo))
    if camino == "/post":
        return H.Respuesta(200, txt, f"post {len(corpo)} ".encode() + corpo)
    if camino == "/grande":
        return H.Respuesta(200, [("content-type", "application/octet-stream")], GRANDE)
    if camino == "/relleno":
        return H.Respuesta(200, txt, b"con relleno", truco="relleno")
    if camino == "/trailers":
        return H.Respuesta(200, txt, b"con trailers", truco="trailers")
    if camino == "/info103":
        return H.Respuesta(200, txt, b"tras 103", truco="103")
    if camino == "/continuation":
        return H.Respuesta(200, txt + [(f"x-larga-{i}", "z" * 400) for i in range(40)], b"cabeceras largas", truco="continuation")
    if camino == "/tabla0":
        return H.Respuesta(200, txt + [("x-tabla", "cero")], b"tabla vaciada", truco="tabla0")
    if camino == "/ping":
        return H.Respuesta(200, txt, b"ping enviado", truco="ping")
    for k in ("rechazado", "goaway", "mayusculas", "protocolo"):
        if camino == "/" + k:
            if proto != "h2":
                return H.Respuesta(200, txt, f"{k} {proto}".encode())
            truco = {"rechazado": "rst_recusado", "goaway": "goaway", "mayusculas": "maiusculas", "protocolo": "protocolo"}[k]
            return H.Respuesta(200, txt, b"no deberia llegar", truco=truco)
    return H.Respuesta(404, html, b"<html><body>?</body></html>")


def imagem(nome, comando):
    b = os.path.join(RAIZ, "build")
    raiz = os.path.join(SAIDA, f"{nome}-rootfs")
    if os.path.exists(raiz):
        shutil.rmtree(raiz)
    shutil.copytree(os.path.join(b, "rootfs"), raiz)
    shutil.copy(os.path.join(PASTA, "ca.pem"), os.path.join(raiz, "etc", "ssl", "certs", "prueba-h676.pem"))
    sgfs = os.path.join(SAIDA, f"{nome}.sgfs")
    subprocess.run(["python3", os.path.join(RAIZ, "tools", "mksgfs.py"), raiz, sgfs], check=True, stdout=subprocess.DEVNULL)
    img = os.path.join(SAIDA, f"{nome}.img")
    subprocess.run(["python3", os.path.join(RAIZ, "tools", "mkimagem.py"),
                    "--mbr", os.path.join(b, "boot", "mbr.bin"), "--estagio2", os.path.join(b, "boot", "estagio2.bin"),
                    "--kernel", os.path.join(b, "kernel.bin"), "--kernel-elf", os.path.join(b, "kernel.elf"),
                    "--ramdisk", sgfs, "--saida", img, "--vesa", "--smp", "--teste", comando, *opcoes_apps()],
                   check=True, stdout=subprocess.DEVNULL)
    shutil.rmtree(raiz, ignore_errors=True)
    return img


def abrir_cipo(nome, srv, pagina, extra="", tempo=240, f12=False):
    img = imagem(nome, f"/apps/bin/cipo --hilos 4 {extra} https://10.0.2.2:{srv.porta}/{pagina}")
    m = Maquina(nome, "ide", imagem=img, nucleos=4)
    m.__enter__()
    m.esperar_serial("cipo: pronto", tempo)
    if f12:
        time.sleep(1)
        m.tecla("f12")
    return m


def parte_qemu():
    IMAGENES[0] = 0
    srv = H.Servidor(os.path.join(PASTA, "servidor.pem"), ruta, max_fluxos=100)
    m = abrir_cipo("h676-h2", srv, "pruebas.html", f12=True)
    try:
        m.esperar_serial("H676 FIN", 240)
        time.sleep(2)
        s = m.serial().replace("\r", "")
        res = dict(re.findall(r"H676 ([\w-]+) (OK|FALHA[^\n]*)", s))
        print("  resultados:", res)
        verificar('cipo: pronto "Muchos recursos"' in s, "Cipó abre la página por HTTPS")
        verificar("h2: 10.0.2.2:%d: conexión HTTP/2 (ALPN h2)" % srv.porta in s, "ALPN: el servidor elige h2 y el Cipó habla HTTP/2")
        imgs = len(re.findall(r"cipo: imagem 24x24", s))
        ped_h2 = [p for p in srv.est.pedidos if p[0] == "h2" and p[2].startswith("/img/")]
        verificar(imgs >= N_IMG and len(ped_h2) >= N_IMG, f"las {N_IMG} imágenes llegan por HTTP/2 ({imgs} decodificadas, {len(ped_h2)} pedidas por h2)")
        conex = srv.est.conexoes
        verificar(srv.est.max_ativos >= 3, f"varios flujos a la vez por la misma conexión (máximo {srv.est.max_ativos} en curso)")
        filas = re.findall(r"cipo: red: fila (\w+) (\d+) \d+ bytes \d+ ms hilo \w+ (\S+) proto (\S+)", s)
        h2f = [f for f in filas if f[3] == "h2"]
        verificar(len(h2f) >= 20 and any(f[0] == "img" for f in h2f) and any(f[0] == "css" for f in h2f),
                  f"el panel Red marca el protocolo por petición: {len(h2f)} filas «h2» de {len(filas)}")
        for k in ("eco", "cookie-redir", "gzip", "post", "grande", "relleno", "trailers", "103", "continuation", "tabla0",
                  "tras-tabla0", "ping", "imagenes"):
            verificar(res.get(k) == "OK", f"fetch por HTTP/2: {k} ({res.get(k)})")
        verificar(srv.est.ping_ack >= 1, "el PING del servidor recibe su ACK")
        verificar(res.get("rechazado") == "OK", f"REFUSED_STREAM: el pedido se repite por HTTP/1.1 ({res.get('rechazado')})")
        verificar(res.get("goaway") == "OK" and res.get("tras-goaway") == "OK" and conex.get("h2", 0) >= 2,
                  f"GOAWAY: el flujo no procesado se repite por HTTP/1.1 y el siguiente abre otra conexión HTTP/2 ({res.get('goaway')}, {res.get('tras-goaway')}, {conex})")
        verificar(res.get("mayusculas") == "OK" and srv.est.rst_cliente >= 1,
                  f"cabecera en mayúsculas: RST_STREAM del Cipó y repetición por HTTP/1.1 ({res.get('mayusculas')}, {srv.est.rst_cliente} RST)")
        verificar(res.get("protocolo") == "OK" and 1 in srv.est.goaway_cliente and res.get("tras-protocolo") == "OK",
                  f"error de protocolo: GOAWAY PROTOCOL_ERROR del Cipó, repetición por HTTP/1.1 y el servidor queda en HTTP/1.1 ({res.get('protocolo')}, {res.get('tras-protocolo')}, {srv.est.goaway_cliente})")
        verificar("EXCEPCION" not in s and "Desbordamiento de pila" not in s and "cipo: erro" not in s, "sin excepciones ni desbordamientos de pila")
        m.captura("H676-1-panel-red-h2")
    finally:
        m.__exit__(None, None, None)


def parte_h1():
    srv = H.Servidor(os.path.join(PASTA, "servidor.pem"), ruta, alpn=("http/1.1",))
    m = abrir_cipo("h676-h1", srv, "muchos.html")
    try:
        m.esperar_serial("cipo: recursos listos en", 240)
        s = m.serial().replace("\r", "")
        imgs = len(re.findall(r"cipo: imagem 24x24", s))
        verificar(imgs >= N_IMG and srv.est.conexoes.get("h2", 0) == 0 and srv.est.conexoes.get("http/1.1", 0) >= N_IMG,
                  f"un servidor sin HTTP/2: todo por HTTP/1.1 como antes ({imgs} imágenes, {srv.est.conexoes})")
    finally:
        m.__exit__(None, None, None)


def medir_uma(proto, hilos):
    srv = H.Servidor(os.path.join(PASTA, "servidor.pem"), ruta)
    extra = "--http1" if proto == "h1" else ""
    # La orden de --teste se corta a 64 caracteres: la página se pide por su nombre corto «/m»
    img = imagem(f"h676-medir-{proto}-{hilos}", f"/apps/bin/cipo --hilos {hilos} {extra} https://10.0.2.2:{srv.porta}/m")
    with Maquina(f"h676-medir-{proto}-{hilos}", "ide", imagem=img, nucleos=4) as m:
        m.esperar_serial("cipo: recursos listos en", 300)
        s = m.serial().replace("\r", "")
        ms = int(re.search(r"cipo: recursos listos en (\d+) ms", s).group(1))
        verificar(len(re.findall(r"cipo: imagem 24x24", s)) >= N_IMG, f"{proto} con {hilos} hilos: la página carga sus {N_IMG} imágenes")
    return ms, dict(srv.est.conexoes), srv.est.max_ativos


def parte_medir():
    tab = {}
    for hilos in (4, 12):
        for proto in ("h1", "h2"):
            ms, con, mx = medir_uma(proto, hilos)
            tab[(proto, hilos)] = ms
            print(f"  {proto} con {hilos} hilos: recursos listos en {ms} ms; conexiones {con}; máx. en curso {mx}")
    for hilos in (4, 12):
        a, b = tab[("h1", hilos)], tab[("h2", hilos)]
        print(f"  {hilos} hilos: HTTP/1.1 {a} ms, HTTP/2 {b} ms (x{a / max(b, 1):.2f})")
    verificar(tab[("h2", 12)] < tab[("h1", 12)], f"con 12 hilos HTTP/2 carga antes que HTTP/1.1 ({tab[('h2', 12)]} contra {tab[('h1', 12)]} ms)")
    return tab


def parte_real():
    """Webs reales (si hay red): la página llega y el registro dice HTTP/2."""
    hay = subprocess.run(["curl", "-sI", "-m", "8", "--http2", "https://www.wikipedia.org/"], capture_output=True)
    if hay.returncode != 0:
        print("  sin red: se omite la parte «real»")
        return
    # Direcciones cortas: la orden de --teste se corta a 64 caracteres
    for url in ("https://es.wikipedia.org/", "https://github.com/", "https://www.google.com/"):
        for extra in ("--http1", ""):
            nome = "h676-real-" + re.sub(r"[^a-z]", "", url.split("/")[2])[:12] + ("-h1" if extra else "-h2")
            img = imagem(nome, f"/apps/bin/cipo --hilos 4 {extra} {url}")
            with Maquina(nome, "ide", imagem=img, nucleos=4) as m:
                try:
                    m.esperar_serial("cipo: recursos listos en", 240)
                except Exception:
                    pass
                s = m.serial().replace("\r", "")
                r = re.search(r"cipo: recursos listos en (\d+) ms", s)
                t = re.search(r'cipo: pronto "([^"]*)"', s)
                h2 = len(re.findall(r"h2: [^\n]*conexi.n HTTP/2 \(ALPN", s))
                print(f"  {url} {'HTTP/1.1' if extra else 'HTTP/2'}: {r.group(1) if r else '?'} ms, título {t.group(1) if t else '?'!r}, "
                      f"conexiones h2 {h2}, repetidos {s.count('se repite el pedido por HTTP/1.1')}, errores h2 {len(re.findall('conexi.n HTTP/2 termina', s))}")


def main():
    os.makedirs(SAIDA, exist_ok=True)
    partes = sys.argv[1:] or ["anfitrion", "qemu", "h1", "medir"]
    if "anfitrion" in partes:
        parte_anfitrion()
    if any(p in partes for p in ("qemu", "h1", "medir", "real")):
        gerar_pki()
    if "qemu" in partes:
        parte_qemu()
    if "h1" in partes:
        parte_h1()
    if "medir" in partes:
        parte_medir()
    if "real" in partes:
        parte_real()
    return 0


if __name__ == "__main__":
    sys.exit(main())
