#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Diagnóstico de Cipó con webs reales (docs/cipo-web-real.md).

Uso:
  python3 tests/cipo_web_real.py --local            # autoprueba con un servidor local (sin Internet)
  python3 tests/cipo_web_real.py NOMBRE URL [...]   # webs reales por la red de usuario de QEMU
Para cada web: arranca el SaguiOS con `cipo URL`, espera «pronto» y «recursos listos», captura la
pantalla y resume el registro serie (tiempos, memoria libre, errores de JavaScript, recursos que
fallan). El resultado en bruto va a SAIDA_WEB_REAL (por defecto build/testes/web-real).
"""
import http.server
import json
import os
import re
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste  # noqa: E402

SAIDA = os.environ.get("SAIDA_WEB_REAL", os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "build", "testes", "web-real"))


def resumir(serie):
    """Extrae del registro serie las medidas y los fallos."""
    r = {}
    for k in ("inicio", "pronto", "recursos"):
        m = re.search(r"cipo: medida %s (\d+) ms, memoria libre (\d+) KB(?:, mont\S+ (\d+) KB)?" % k, serie)
        if m:
            r[k + "_ms"], r[k + "_kb"] = int(m.group(1)), int(m.group(2))
            if m.group(3):
                r[k + "_heap_kb"] = int(m.group(3))   # D681: el montón de Cipó
    m = re.findall(r"cipo: imagens memoria: (\d+) com pixels (\d+) KB, (\d+) arquivos (\d+) KB", serie)
    if m:
        r["img_px_kb"], r["img_arq_kb"] = int(m[-1][1]), int(m[-1][3])
    r["abrio"] = "cipo: pronto" in serie
    m = re.search(r'cipo: pronto "([^"]*)" \((\d+) linhas, (\d+) links\)', serie)
    r["titulo"], r["lineas"], r["enlaces"] = (m.group(1), int(m.group(2)), int(m.group(3))) if m else ("", 0, 0)
    r["erro_doc"] = re.findall(r"cipo: erro: (.*)", serie)
    # cipo: rec EST CODIGO MIME [ERROR] DETALLE URL   (EST 1 = ok, 2 = error, 3 = cancelado)
    recs = []
    for l in serie.splitlines():
        m = re.search(r"cipo: rec (\d) (-?\d+) (\S+) \[(.*?)\] (.*?) (\S+)$", l)
        if m:
            recs.append({"est": int(m.group(1)), "cod": int(m.group(2)), "mime": m.group(3), "erro": m.group(4),
                         "det": m.group(5), "url": m.group(6)})
    r["recursos"] = recs
    r["js_erros"] = re.findall(r"qjs: erro em ([^\n]*)", serie)
    r["js_script_erro"] = len(re.findall(r"cipo: js: .*(?:deu erro|dio error)", serie))
    r["img_fallo"] = {}
    for f in re.findall(r"cipo: imagem no decodificada: .*?, formato (.*?), \d+ bytes", serie):
        r["img_fallo"][f] = r["img_fallo"].get(f, 0) + 1
    r["imagenes_ok"] = len(re.findall(r"cipo: imagem \d+x\d+", serie))
    r["colapso"] = bool(re.search(r"(?i)page fault|excepci|panic|kernel:.*falha|pantalla roja", serie))
    return r


class Redireccion(http.server.BaseHTTPRequestHandler):
    destino = ""

    def log_message(self, *a):
        pass

    def do_GET(self):
        self.send_response(302)
        self.send_header("Location", self.destino)
        self.send_header("Content-Length", "0")
        self.end_headers()


def medir(nome, url, tempo_pronto=120, tempo_recursos=120, imagen=None):
    """La orden de prueba del arranque es corta (~60 caracteres): las direcciones largas entran por una
    redirección 302 desde un servidor local (el Cipó la sigue como cualquier otra)."""
    os.makedirs(SAIDA, exist_ok=True)
    if len(url) > 40:
        tr = type("R", (Redireccion,), {"destino": url})
        srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), tr)
        threading.Thread(target=srv.serve_forever, daemon=True).start()
        try:
            return medir(nome, "http://10.0.2.2:%d/" % srv.server_address[1], tempo_pronto, tempo_recursos, imagen)
        finally:
            srv.shutdown()
    img = imagen or imagem_de_teste(f"/apps/bin/cipo {os.environ.get('CIPO_ARGS', '')} {url}".replace("  ", " "), ["--vesa"])
    t0 = time.time()
    t_pronto = t_rec = None
    with Maquina("webreal-" + nome, "ide", imagem=img, memoria="1G", extras=["-nic", "user,model=e1000"]) as m:
        m.mouse_para(1000, 740)
        fin = time.time() + tempo_pronto
        while time.time() < fin and "cipo: pronto" not in m.serial_bruto() and "cipo: erro:" not in m.serial_bruto():
            time.sleep(0.2)
        t_pronto = time.time() - t0
        fin = time.time() + tempo_recursos
        while time.time() < fin and "cipo: medida recursos" not in m.serial_bruto():
            if m.proc.poll() is not None:
                break
            time.sleep(0.3)
        t_rec = time.time() - t0
        time.sleep(1.5)
        serie = m.serial_bruto()
        vivo = m.proc.poll() is None
        png = None
        if vivo:
            png = m.captura("HCIPO-REAL-" + nome, guardar=False)
            os.replace(png, os.path.join(SAIDA, "HCIPO-REAL-%s.png" % nome))
    r = resumir(serie)
    r.update(nome=nome, url=url, seg_pronto=round(t_pronto, 1), seg_recursos=round(t_rec, 1), vivo=vivo,
             termino="cipo: medida recursos" in serie)
    with open(os.path.join(SAIDA, nome + ".serial"), "w", errors="replace") as f:
        f.write(serie)
    with open(os.path.join(SAIDA, nome + ".json"), "w") as f:
        json.dump(r, f, indent=1)
    return r


# ---- autoprueba local: comprueba que las líneas de medida y de recursos salen ----
class Tratador(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        if self.path == "/":
            cuerpo = b'<html><head><title>Medida</title><link rel=stylesheet href="/falta.css"></head><body><h1>Hola</h1><img src="/falta.png"></body></html>'
            tipo, cod = "text/html", 200
        else:
            cuerpo, tipo, cod = b"no", "text/plain", 404
        self.send_response(cod)
        self.send_header("Content-Type", tipo)
        self.send_header("Content-Length", str(len(cuerpo)))
        self.end_headers()
        self.wfile.write(cuerpo)


def local():
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Tratador)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    try:
        r = medir("local", "http://10.0.2.2:%d/" % srv.server_address[1], 90, 60)
    finally:
        srv.shutdown()
    verificar(r["abrio"] and r["titulo"] == "Medida", "la página local se abre")
    verificar("pronto_ms" in r and "inicio_kb" in r and "recursos_kb" in r, "salen las medidas (tiempo y memoria libre)")
    verificar(any(x["cod"] == 404 and x["url"].endswith("/falta.css") for x in r["recursos"]), "el CSS que falta queda en la lista de recursos con su 404")
    verificar(any(x["url"].endswith("/falta.png") for x in r["recursos"]), "la imagen que falta también")
    return 0


def apis():
    """Sonda de APIs de JavaScript/DOM (tests/webreal/apis.html): imprime la lista exacta de las que faltan."""
    import functools
    carpeta = os.path.join(os.path.dirname(os.path.abspath(__file__)), "webreal")
    tr = functools.partial(http.server.SimpleHTTPRequestHandler, directory=carpeta)
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), tr)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    try:
        r = medir("apis", "http://10.0.2.2:%d/apis.html" % srv.server_address[1], 90, 60)
    finally:
        srv.shutdown()
    serie = open(os.path.join(SAIDA, "apis.serial"), errors="replace").read()
    falta = " ".join(re.findall(r"cipo: js: APIS FALTA (.*)", serie)).split()
    t = re.search(r"cipo: js: APIS total (\d+) faltan (\d+)", serie)
    print("APIS", t.groups() if t else None)
    print("FALTAN:", " ".join(falta))
    verificar(t is not None, "la sonda de APIs termina y cuenta las que faltan")
    return 0


def arreglos():
    """Los arreglos de JavaScript de la fase 0: scripts que no son JS no se ejecutan; attributes por nombre,
    document.implementation, Image/Option/NodeFilter, performance.timing."""
    import functools
    carpeta = os.path.join(os.path.dirname(os.path.abspath(__file__)), "webreal")
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), functools.partial(http.server.SimpleHTTPRequestHandler, directory=carpeta))
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    try:
        r = medir("arreglos", "http://10.0.2.2:%d/arreglos.html" % srv.server_address[1], 90, 60)
    finally:
        srv.shutdown()
    serie = open(os.path.join(SAIDA, "arreglos.serial"), errors="replace").read()
    verificar(r["abrio"] and r["titulo"] == "Arreglos", "la página se abre")
    verificar(not r["js_erros"], "ni JSON ni importmap se ejecutan como JavaScript (sin SyntaxError): %s" % r["js_erros"])
    verificar("ARREGLOS inline-js-corre" in serie, "el script en línea normal sí corre")
    m = re.search(r"ARREGLOS attr-por-nombre=(\S+) \| impl=(\S+) \| image=(\S+) \| timing=(\S+) ready=(\S+)", serie)
    verificar(m is not None, "la línea de resultados sale: %s" % (m.group(0) if m else "nada"))
    verificar(m.group(1) == "true,true", "el.attributes['nombre'] y getNamedItem")
    verificar(m.group(2) == "2", "document.implementation.createHTMLDocument + innerHTML (como jQuery)")
    verificar(m.group(3) == "IMG,OPTION,4", "Image, Option y NodeFilter")
    verificar("cipo: imagem 120x80" in serie and "imagem no decodificada" not in serie, "el JPEG progresivo se decodifica en el navegador")
    m2 = re.search(r"ARREGLOS2 intl=(\S+) \| clone=(\S+) \| crypto=(\S+) \| walker=(\S+) \| css=(.*?) \| ce=(\S+) \| canal=(\S+)", serie)
    verificar(m2 is not None, "la línea de APIs extra sale: %s" % (m2.group(0) if m2 else "nada"))
    verificar(m2.group(1) == "1234,50,one,1,234.5", "Intl.NumberFormat es-ES, PluralRules y toLocaleString (%s)" % m2.group(1))
    verificar(m2.group(2) == "true", "structuredClone con Map, Date y ciclos")
    verificar(m2.group(3) == "true,4", "crypto.randomUUID y getRandomValues")
    verificar(m2.group(4) == "3", "createTreeWalker recorre los 3 textos (%s)" % m2.group(4))
    verificar(m2.group(5) == "a\\ b,hola", "CSS.escape y DOMParser (%s)" % m2.group(5))
    verificar(m2.group(6) == "function" and m2.group(7) == "ok", "customElements.define/get y MessageChannel")
    verificar("ARREGLOS2 mensaje=7" in serie, "el mensaje de MessageChannel llega de forma asíncrona")
    verificar(m.group(4) == "number" and m.group(5) == "loading", "performance.timing y document.readyState en la carga")
    return 0


class TratadorRedir(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        if self.path == "/":
            self.send_response(301)
            self.send_header("Location", "/carpeta/final.html")   # Location relativo desde una página HTTPS
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        cuerpo = b"<html><head><title>Final HTTPS</title></head><body><h1>Llegue</h1></body></html>"
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.send_header("Content-Length", str(len(cuerpo)))
        self.end_headers()
        self.wfile.write(cuerpo)


def redir_https():
    """Una redirección con Location relativo desde HTTPS (MDN) debe seguirse (juntar_url solo entendía http://).
    Autoridad de prueba propia en /etc/ssl/certs del ramdisk (como h59_tls.py)."""
    import shutil
    import ssl
    import subprocess
    import tempfile
    from qemu import BUILD, RAIZ
    d = tempfile.mkdtemp()
    f = lambda n: os.path.join(d, n)
    o = lambda *a: subprocess.run(["openssl", *a], check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    o("ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", f("ca.k"))
    o("req", "-x509", "-new", "-key", f("ca.k"), "-sha256", "-days", "3", "-subj", "/CN=Autoridad cipo-real", "-out", f("ca.pem"))
    o("ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", f("s.k"))
    o("req", "-new", "-key", f("s.k"), "-subj", "/CN=10.0.2.2", "-out", f("s.csr"))
    open(f("ext"), "w").write("subjectAltName=IP:10.0.2.2\nbasicConstraints=CA:FALSE\n")
    o("x509", "-req", "-in", f("s.csr"), "-CA", f("ca.pem"), "-CAkey", f("ca.k"), "-CAcreateserial", "-days", "3", "-sha256", "-extfile", f("ext"), "-out", f("s.pem"))
    raiz = f("rootfs")
    shutil.copytree(os.path.join(BUILD, "rootfs"), raiz)
    shutil.copy(f("ca.pem"), os.path.join(raiz, "etc", "ssl", "certs", "prueba.pem"))
    subprocess.run(["python3", os.path.join(RAIZ, "tools", "mksgfs.py"), raiz, f("r.sgfs")], check=True, stdout=subprocess.DEVNULL)
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), TratadorRedir)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(f("s.pem"), f("s.k"))
    srv.socket = ctx.wrap_socket(srv.socket, server_side=True)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    url = "https://10.0.2.2:%d/" % srv.server_address[1]
    img = f("r.img")
    subprocess.run(["python3", os.path.join(RAIZ, "tools", "mkimagem.py"),
                    "--mbr", os.path.join(BUILD, "boot", "mbr.bin"), "--estagio2", os.path.join(BUILD, "boot", "estagio2.bin"),
                    "--kernel", os.path.join(BUILD, "kernel.bin"), "--kernel-elf", os.path.join(BUILD, "kernel.elf"),
                    "--ramdisk", f("r.sgfs"), "--saida", img, "--vesa", "--sin-pedir-root", "--sin-migrar-home",
                    "--teste", "/apps/bin/cipo " + url, "--apps", os.path.join(BUILD, "apps", "raiz")],
                   check=True, stdout=subprocess.DEVNULL)
    try:
        r = medir("redir-https", url, 90, 60, imagen=img)
    finally:
        srv.shutdown()
        shutil.rmtree(d, ignore_errors=True)
    verificar(r["abrio"] and r["titulo"] == "Final HTTPS", "la redirección relativa desde HTTPS llega a la página (%s)" % (r["erro_doc"] or r["titulo"]))
    return 0


def muchas_vars():
    """Una regla con 2000 propiedades personalizadas (el tema de GitHub): la última tiene que valer."""
    n = 2000
    css = "html{" + "".join("--v%d:#%06x;" % (i, i) for i in range(n - 1)) + "--ultima:#00ff00;--v%d:#123456}" % (n - 1)
    css += "body{background:var(--ultima,red);color:var(--v1500,black)}"
    pagina = ("<!DOCTYPE html><html><head><meta charset=utf-8><title>Muchas variables</title><style>" + css + "</style></head><body><p>hola</p>"
              "<script>var s=getComputedStyle(document.body);console.log('VARS bg='+s.backgroundColor+' fg='+s.color);</script></body></html>").encode()

    class T(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def do_GET(self):
            self.send_response(200 if self.path == "/" else 404)
            self.send_header("Content-Type", "text/html")
            self.send_header("Content-Length", str(len(pagina) if self.path == "/" else 0))
            self.end_headers()
            if self.path == "/":
                self.wfile.write(pagina)

    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), T)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    try:
        r = medir("muchasvars", "http://10.0.2.2:%d/" % srv.server_address[1], 90, 60)
    finally:
        srv.shutdown()
    serie = open(os.path.join(SAIDA, "muchasvars.serial"), errors="replace").read()
    m = re.search(r"VARS bg=(rgb\([^)]*\)|\S+) fg=(rgb\([^)]*\)|\S+)", serie)
    verificar(r["abrio"] and m is not None, "la página con 2000 variables se abre y calcula el estilo (%s)" % (m.group(0) if m else "sin línea VARS"))
    verificar(m.group(1) in ("rgb(0, 255, 0)", "#00ff00", "rgb(0,255,0)"), "var(--ultima) se resuelve (fondo %s)" % m.group(1))
    verificar(m.group(2) not in ("black", "rgb(0, 0, 0)"), "var(--v1500) (la 1501.ª propiedad) se resuelve (color %s)" % m.group(2))
    return 0


def muchas_hojas():
    """30 hojas de estilo (GitHub trae 31; el motor aplicaba solo 12): las 30 tienen que valer."""
    n = 30
    enlaces = "".join('<link rel="stylesheet" href="/h%d.css">' % i for i in range(n))
    cuerpo = "".join('<p class="c%d">x</p>' % i for i in range(n))
    pagina = ("<!DOCTYPE html><html><head><meta charset=utf-8><title>Muchas hojas</title>" + enlaces + "</head><body>" + cuerpo +
              "<script>var r=[];for(var i=0;i<%d;i++){var c=getComputedStyle(document.querySelector('.c'+i)).color;if(c!=='rgb(0, 128, 0)')r.push(i);}"
              "console.log('HOJAS mal='+r.join(','));</script></body></html>" % n).encode()

    class T(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def do_GET(self):
            m = re.match(r"/h(\d+)\.css", self.path)
            if self.path == "/":
                cuerpo, tipo = pagina, "text/html"
            elif m:
                cuerpo, tipo = (".c%s{color:green}" % m.group(1)).encode(), "text/css"
            else:
                self.send_response(404)
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            self.send_response(200)
            self.send_header("Content-Type", tipo)
            self.send_header("Content-Length", str(len(cuerpo)))
            self.end_headers()
            self.wfile.write(cuerpo)

    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), T)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    try:
        r = medir("muchashojas", "http://10.0.2.2:%d/" % srv.server_address[1], 90, 60)
    finally:
        srv.shutdown()
    serie = open(os.path.join(SAIDA, "muchashojas.serial"), errors="replace").read()
    m = re.search(r"HOJAS mal=(\S*)", serie)
    verificar(r["abrio"] and m is not None, "la página con 30 hojas se abre y calcula el estilo")
    verificar(m.group(1) == "", "las 30 hojas se aplican (fallan: %s)" % m.group(1))
    return 0


def capas():
    """@layer: una regla en capa pierde frente a una de autor sin capa aunque tenga más especificidad y vaya después."""
    pagina = (b"<!DOCTYPE html><html><head><meta charset=utf-8><title>Capas</title><style>"
              b".a{position:static;color:green} p.a.a#x{color:red}"
              b"@layer base{p#x.a{position:absolute;color:blue} .solo{color:green}}"
              b"</style></head><body><p id=x class=a>uno</p><p class=solo>dos</p>"
              b"<script>var s=getComputedStyle(document.getElementById('x'));console.log('CAPAS pos='+s.position+' color='+s.color+' solo='+getComputedStyle(document.querySelector('.solo')).color);</script>"
              b"</body></html>")
    pagina = pagina.replace(b"p.a.a#x{color:red}", b"")

    class T(http.server.BaseHTTPRequestHandler):
        def log_message(self, *a):
            pass

        def do_GET(self):
            self.send_response(200 if self.path == "/" else 404)
            self.send_header("Content-Type", "text/html")
            self.send_header("Content-Length", str(len(pagina) if self.path == "/" else 0))
            self.end_headers()
            if self.path == "/":
                self.wfile.write(pagina)

    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), T)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    try:
        r = medir("capas", "http://10.0.2.2:%d/" % srv.server_address[1], 90, 60)
    finally:
        srv.shutdown()
    serie = open(os.path.join(SAIDA, "capas.serial"), errors="replace").read()
    m = re.search(r"CAPAS pos=(\S+) color=(rgb\([^)]*\)|\S+) solo=(rgb\([^)]*\)|\S+)", serie)
    verificar(r["abrio"] and m is not None, "la página con @layer se abre y calcula el estilo")
    verificar(m.group(1) == "static" and m.group(2) == "rgb(0, 128, 0)", "la regla sin capa (.a) gana a la de la capa aunque tenga menos especificidad (%s, %s)" % (m.group(1), m.group(2)))
    verificar(m.group(3) == "rgb(0, 128, 0)", "una regla en capa sin competencia sí se aplica (%s)" % m.group(3))
    return 0


def main():
    if len(sys.argv) > 1 and sys.argv[1] == "--capas":
        return capas()
    if len(sys.argv) > 1 and sys.argv[1] == "--muchas-hojas":
        return muchas_hojas()
    if len(sys.argv) > 1 and sys.argv[1] == "--muchas-vars":
        return muchas_vars()
    if len(sys.argv) > 1 and sys.argv[1] == "--redir-https":
        return redir_https()
    if len(sys.argv) > 1 and sys.argv[1] == "--arreglos":
        return arreglos()
    if len(sys.argv) > 1 and sys.argv[1] == "--local":
        return local()
    if len(sys.argv) > 1 and sys.argv[1] == "--apis":
        return apis()
    a = sys.argv[1:]
    for i in range(0, len(a) - 1, 2):
        r = medir(a[i], a[i + 1])
        print(a[i], {k: v for k, v in r.items() if k not in ("recursos",)})
    return 0


if __name__ == "__main__":
    sys.exit(main())
