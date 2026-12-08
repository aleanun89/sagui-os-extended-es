#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H613 - Benteveo, el lector de noticias RSS/Atom (D615, docs/decisoes.md).

Partes (por defecto todas; o las que se pidan: h613_benteveo.py pc consola gui):
  pc        en el anfitrión: el analizador (userland/programas/benteveo_feed.h) con AddressSanitizer y UBSan sobre los
            ejemplos sintéticos de tests/datos_benteveo (RSS 2.0, RDF, Atom, Latin-1, ficheros rotos, OPML, fechas, caché,
            fusión y miles de ficheros cortados o con bytes cambiados), y los ficheros del programa (decisión, ayuda, catálogos).
  consola   QEMU en modo consola con un servidor HTTP del anfitrión (10.0.2.2) que sirve feeds sintéticos: la comprobación
            del analizador en el SaguiOS, errores claros (sin red, 404, no es un feed, respuesta vacía), añadir fuentes (RSS,
            Atom, gzip, redirección, página con <link rel="alternate">), artículos, leído, actualizar con artículos nuevos
            conservando el leído, renombrar, quitar, OPML (exportar e importar) y que todo persiste entre ejecuciones.
  gui       escritorio (--vesa): la ventana con tres fuentes, artículos y texto; teclado (artículo siguiente, M, Espacio,
            Intro abre el navegador), añadir una fuente por el diálogo, F5 actualiza y el estado de leído sobrevive
            a cerrar y abrir la ventana (capturas H613-*.png con datos sintéticos).
"""
import gzip
import http.server
import os
import re
import socket
import subprocess
import sys
import threading
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
from qemu import Maquina, imagem_de_teste, verificar, SAIDA  # noqa: E402

TRAB = os.path.join(SAIDA, "h613")


def leer(ruta):
    with open(os.path.join(RAIZ, ruta), encoding="utf-8") as f:
        return f.read()


# ---------------------------------------------------------------- los feeds sintéticos del servidor

def rss(items, titulo="Feed de prueba uno"):
    cuerpo = "".join(
        f"<item><title>{t}</title><link>http://ejemplo.invalid/{i}</link><guid>g-{i}</guid>"
        f"<pubDate>{f}</pubDate><description><![CDATA[<p>{d}</p><p>Segundo p&aacute;rrafo de {i}.</p>]]></description></item>\n"
        for (i, t, f, d) in items)
    return (f'<?xml version="1.0" encoding="UTF-8"?>\n<rss version="2.0"><channel><title>{titulo}</title>'
            f'<link>http://ejemplo.invalid/</link>\n{cuerpo}</channel></rss>\n').encode()


V1 = [(1, "Primero", "Tue, 10 Jun 2025 04:00:00 GMT", "Texto del primero"),
      (2, "Segundo", "Mon, 09 Jun 2025 04:00:00 GMT", "Texto del segundo"),
      (3, "Tercero", "Sun, 08 Jun 2025 04:00:00 GMT", "Texto del tercero")]
V2 = [(4, "Cuarto nuevo", "Wed, 11 Jun 2025 04:00:00 GMT", "Texto del cuarto")] + V1

ATOM = b"""<?xml version="1.0" encoding="utf-8"?>
<feed xmlns="http://www.w3.org/2005/Atom"><title>Blog Atom sintetico</title><link rel="alternate" href="http://atom.invalid/"/>
<entry><title>Entrada A</title><link href="http://atom.invalid/a"/><id>tag:a</id><updated>2025-06-10T10:00:00Z</updated>
<summary type="html">&lt;p&gt;Resumen A&lt;/p&gt;</summary></entry>
<entry><title>Entrada B</title><link href="http://atom.invalid/b"/><id>tag:b</id><updated>2025-06-09T10:00:00Z</updated>
<content type="html">&lt;p&gt;Contenido B&lt;/p&gt;</content></entry></feed>
"""

GZ = rss([(1, "Comprimido uno", "Tue, 10 Jun 2025 04:00:00 GMT", "Texto gzip"), (2, "Comprimido dos", "Mon, 09 Jun 2025 04:00:00 GMT", "Texto gzip dos")],
         "Feed comprimido")


class Servidor(http.server.ThreadingHTTPServer):
    daemon_threads = True

    def __init__(self, puerto):
        super().__init__(("0.0.0.0", puerto), Manejador)
        self.fase = 1
        self.pedidos = []   # (ruta, Accept-Encoding, User-Agent)
        self.puerto = puerto

    def ligar(self):
        threading.Thread(target=self.serve_forever, daemon=True).start()

    def desligar(self):
        self.shutdown()
        self.server_close()


class Manejador(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def enviar(self, codigo, cuerpo=b"", tipo="text/xml; charset=utf-8", extra=()):
        self.send_response(codigo)
        self.send_header("Content-Type", tipo)
        self.send_header("Content-Length", str(len(cuerpo)))
        for k, v in extra:
            self.send_header(k, v)
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(cuerpo)

    def do_GET(self):
        s = self.server
        ruta = self.path
        s.pedidos.append((ruta, self.headers.get("Accept-Encoding", ""), self.headers.get("User-Agent", "")))
        base = f"http://10.0.2.2:{s.puerto}"
        if ruta == "/rss.xml":
            self.enviar(200, rss(V2 if s.fase >= 2 else V1))
        elif ruta == "/atom.xml":
            self.enviar(200, ATOM, "application/atom+xml")
        elif ruta == "/gz.xml":
            self.enviar(200, gzip.compress(GZ), extra=[("Content-Encoding", "gzip")])
        elif ruta == "/trozos.xml":   # Transfer-Encoding: chunked
            datos = rss(V1, "Feed por trozos")
            self.send_response(200)
            self.send_header("Content-Type", "text/xml")
            self.send_header("Transfer-Encoding", "chunked")
            self.send_header("Connection", "close")
            self.end_headers()
            for i in range(0, len(datos), 97):
                trozo = datos[i:i + 97]
                self.wfile.write(b"%x\r\n" % len(trozo) + trozo + b"\r\n")
            self.wfile.write(b"0\r\n\r\n")
        elif ruta == "/redir":
            self.enviar(302, b"", extra=[("Location", "/rss.xml")])
        elif ruta == "/redir-abs":
            self.enviar(301, b"", extra=[("Location", base + "/atom.xml")])
        elif ruta == "/bucle":
            self.enviar(302, b"", extra=[("Location", "/bucle")])
        elif ruta == "/pagina.html":
            self.enviar(200, b'<!DOCTYPE html><html><head><title>Una pagina</title>'
                             b'<link rel="alternate" type="application/atom+xml" title="Atom" href="/atom.xml"></head>'
                             b'<body><p>hola</p></body></html>', "text/html")
        elif ruta == "/nofeed.html":
            self.enviar(200, b"<html><head><title>x</title></head><body>sin feeds</body></html>", "text/html")
        elif ruta == "/roto.xml":
            self.enviar(200, rss(V1, "Feed cortado")[:-170])
        elif ruta == "/vacio.xml":
            self.enviar(200, b"")
        elif ruta == "/error500":
            self.enviar(500, b"boom")
        else:
            self.enviar(404, b"no existe", "text/plain")


def puerto_libre():
    s = socket.socket()
    s.bind(("0.0.0.0", 0))
    p = s.getsockname()[1]
    s.close()
    return p


# ---------------------------------------------------------------- parte pc

def pc():
    os.makedirs(TRAB, exist_ok=True)
    exe = os.path.join(TRAB, "benteveo_unidad")
    r = subprocess.run(["gcc", "-std=gnu11", "-O1", "-g", "-Wall", "-Wextra", "-Wno-unused-parameter", "-DSAGUI_HOST",
                        "-fsanitize=address,undefined", "-fno-sanitize-recover=undefined",
                        "-I", os.path.join(RAIZ, "userland", "inc"), "-I", os.path.join(RAIZ, "kernel", "inc"),
                        "-I", os.path.join(RAIZ, "userland", "programas"),
                        "-o", exe, os.path.join(RAIZ, "tests", "benteveo_unidad.c")], capture_output=True, text=True)
    verificar(r.returncode == 0 and not r.stderr.strip(), "pc: el analizador compila sin avisos (-Wall -Wextra, ASan, UBSan): " + r.stderr[-400:])
    r = subprocess.run([exe, os.path.join(RAIZ, "tests", "datos_benteveo")], capture_output=True, text=True, timeout=300)
    print(r.stdout)
    verificar(r.returncode == 0 and "0 fallos" in r.stdout, "pc: pruebas de unidad del analizador sin fallos\n" + r.stdout[-1500:] + r.stderr[-1500:])
    d = leer("docs/decisoes.md")
    verificar("## D615." in d and "Benteveo" in d, "D615 en decisoes.md")
    for n in ("benteveo.md", "benteveo_EN.md", "benteveo_PT.md"):
        verificar("Benteveo" in leer("rootfs/ayuda/" + n), f"ayuda {n}")
    for cat in ("en", "pt_BR"):
        po = leer(f"idiomas/{cat}/benteveo.po")
        faltan = len(re.findall(r'msgstr ""\n(?:\n|$)', po))
        verificar("Actualizar" in po and faltan <= 0, f"catálogo {cat}/benteveo.po traducido (sin msgstr vacíos: {faltan})")
    verificar("Benteveo" in leer("kernel/gui/barra.c") and "arte_mini_benteveo" in leer("kernel/gui/barra.c"), "entrada en Inicio > Internet")


# ---------------------------------------------------------------- parte consola

def esperar(m, patron, tempo=60, desde=0):
    fim = time.time() + tempo
    while time.time() < fim:
        g = re.search(patron, m.serial()[desde:].replace("\r", ""))
        if g:
            return g
        time.sleep(0.25)
    raise AssertionError(f"tiempo agotado esperando /{patron}/\n" + m.serial()[-3000:])


def orden(m, texto, tempo=90):
    orden.n += 1
    marca = f"FIN-{orden.n:03d}"
    antes = len(m.serial())
    m.digitar(f"{texto}; echo FIN-'{orden.n:03d}'", 0.03)
    m.tecla("ret")
    esperar(m, rf"\n{marca}\b", tempo, antes + len(texto))
    return m.serial()[antes + len(texto):].replace("\r", "")


orden.n = 0


def consola():
    os.makedirs(TRAB, exist_ok=True)
    p = puerto_libre()
    srv = Servidor(p)
    srv.ligar()
    U = f"http://10.0.2.2:{p}"
    img = imagem_de_teste("", ["--console", "--sesion-root", "--home-mb", "32", "--home-fs", "ext2"])
    try:
        with Maquina("h613", "ide", imagem=img, memoria="512M", extras=["-nic", "user,model=e1000"]) as m:
            esperar(m, r"supervisor en marcha", 150)
            esperar(m, r"(root|sagui):\S*\$ ", 60)
            for _ in range(30):
                if "10.0.2." in orden(m, "ifconfig"):
                    break
                time.sleep(1)
            B = "benteveo"
            out = orden(m, f"{B} --prueba")
            verificar("analizador correcto" in out, f"en el SaguiOS el analizador y las fechas dan lo mismo que en el PC ({out[-200:]!r})")
            out = orden(m, f"{B} --fuentes")
            verificar("(sin fuentes)" in out, "empieza sin ninguna fuente")
            # --- errores claros
            out = orden(m, f"{B} --anadir {U}/nofeed.html")
            verificar("No es un feed RSS ni Atom" in out, f"una página sin feed: error claro ({out[-200:]!r})")
            out = orden(m, f"{B} --anadir {U}/no-existe")
            verificar("No se ha encontrado la dirección (404)" in out, f"404 ({out[-200:]!r})")
            out = orden(m, f"{B} --anadir {U}/error500")
            verificar("Error del servidor (500)" in out, f"500 ({out[-200:]!r})")
            out = orden(m, f"{B} --anadir {U}/vacio.xml")
            verificar("respuesta vac" in out.lower() or "No es un feed" in out, f"respuesta vacía ({out[-200:]!r})")
            out = orden(m, f"{B} --anadir {U}/bucle")
            verificar("Demasiadas redirecciones" in out, f"bucle de redirecciones ({out[-200:]!r})")
            out = orden(m, f"{B} --anadir http://10.0.2.2:1/rss.xml")
            verificar("Sin conexi" in out, f"sin conexión ({out[-200:]!r})")
            out = orden(m, f"{B} --anadir ftp://x.invalid/f.xml")
            verificar("ERROR" in out and "no es v" in out.lower(), f"esquema no admitido ({out[-200:]!r})")
            out = orden(m, f"{B} --fuentes")
            verificar("(sin fuentes)" in out, "los errores no dejan fuentes a medias")
            # --- añadir
            out = orden(m, f"{B} --anadir {U}/rss.xml")
            verificar("Anadida: Feed de prueba uno (id 1), 3 articulos" in out, f"añadir un RSS 2.0 ({out[-200:]!r})")
            verificar(any(r == "/rss.xml" and "gzip" in ae and ua.startswith("SaguiOS") for r, ae, ua in srv.pedidos),
                      "pide gzip y se identifica (User-Agent)")
            out = orden(m, f"{B} --anadir {U}/pagina.html")
            verificar("Anadida: Blog Atom sintetico (id 2), 2 articulos" in out, f"una página HTML: busca su feed Atom ({out[-200:]!r})")
            verificar(any(r == "/atom.xml" for r, ae, ua in srv.pedidos), "siguió el enlace relativo del <link rel=alternate>")
            out = orden(m, f"{B} --anadir {U}/gz.xml")
            verificar("Anadida: Feed comprimido (id 3), 2 articulos" in out, f"respuesta con Content-Encoding: gzip ({out[-200:]!r})")
            out = orden(m, f"{B} --anadir {U}/trozos.xml")
            verificar("Anadida: Feed por trozos (id 4), 3 articulos" in out, f"respuesta por trozos (chunked) ({out[-200:]!r})")
            out = orden(m, f"{B} --anadir {U}/redir")
            verificar("Ya estaba: Feed de prueba uno (id 1)" in out, f"una redirección a un feed que ya está no lo duplica ({out[-200:]!r})")
            out = orden(m, f"{B} --anadir {U}/roto.xml Cortado")
            verificar("Anadida: Cortado (id 5)" in out, f"un feed cortado a mitad entrega lo que trae ({out[-200:]!r})")
            out = orden(m, f"{B} --quitar 5")
            verificar("Quitada: Cortado" in out, "quitar")
            out = orden(m, f"{B} --fuentes")
            verificar(out.count("\n") >= 4 and "3/3" in out and "2/2" in out, f"lista de fuentes con sin leer/total ({out[-300:]!r})")
            # --- artículos y leído
            out = orden(m, f"{B} --articulos 1")
            verificar(re.search(r"1 \* 2025-06-10 04:00 +Primero", out) and re.search(r"3 \* 2025-06-08 04:00 +Tercero", out),
                      f"artículos de la fuente 1 con fecha y sin leer ({out[-300:]!r})")
            out = orden(m, f"{B} --leer 1 1")
            verificar("Primero" in out and "http://ejemplo.invalid/1" in out and "Texto del primero" in out and "<p>" not in out
                      and "Segundo p\xe1rrafo de 1." in out, f"el texto sale sin HTML, con entidades y en Latin-1 ({out[-300:]!r})")
            out = orden(m, f"{B} --marcar 1 1")
            verificar("2 sin leer" in out, "marcar leído")
            out = orden(m, f"{B} --articulos 1")
            verificar(re.search(r"1 - 2025-06-10", out) and re.search(r"2 \* 2025-06-09", out), "el leído se guarda")
            # --- actualizar con artículos nuevos
            srv.fase = 2
            antes = len(srv.pedidos)
            out = orden(m, f"{B} --actualizar 1")
            verificar("Feed de prueba uno: 4 articulos, 1 nuevos, 3 sin leer" in out, f"actualizar: llega uno nuevo y se conserva el leído ({out[-200:]!r})")
            out = orden(m, f"{B} --articulos 1")
            verificar(re.search(r"1 \* 2025-06-11 04:00 +Cuarto nuevo", out) and re.search(r"2 - 2025-06-10", out), f"orden por fecha, el leído sigue leído ({out[-300:]!r})")
            out = orden(m, f"{B} --actualizar")
            verificar(out.count("articulos") >= 4 and "ERROR" not in out, f"actualizar todas ({out[-400:]!r})")
            # --- renombrar, OPML
            out = orden(m, f"{B} --renombrar 1 MiFuente")
            verificar("Renombrada: MiFuente" in out, "renombrar")
            out = orden(m, f"{B} --exportar /home/o.opml")
            verificar("Exportadas 4 fuentes" in out, "exportar OPML")
            out = orden(m, "cat /home/o.opml")
            verificar('<opml version="2.0">' in out and f'xmlUrl="{U}/rss.xml"' in out and 'text="MiFuente"' in out, f"el OPML es OPML ({out[-300:]!r})")
            out = orden(m, f"{B} --quitar 3")
            out = orden(m, f"{B} --importar /home/o.opml")
            verificar("Importadas 1 fuentes" in out, f"importar OPML: solo la que faltaba ({out[-200:]!r})")
            out = orden(m, f"{B} --fuentes")
            verificar("MiFuente" in out and "Feed comprimido" in out, "tras importar vuelven las fuentes")
            out = orden(m, f"{B} --auto 30")
            verificar("30 minutos" in out, "actualización automática")
            out = orden(m, "cat /home/.config/benteveo/ajustes; ls /home/.config/benteveo")
            verificar("auto=30" in out and "fuentes" in out and "f1.cache" in out, f"guarda en ~/.config/benteveo ({out[-300:]!r})")
            out = orden(m, f"{B} --opcion-rara")
            verificar("opci" in out and "no v" in out, "una opción rara se rechaza")
            # el servidor nunca recibió nada raro
            verificar(all(ua.startswith("SaguiOS") for r, ae, ua in srv.pedidos), "todas las peticiones llevan el User-Agent del sistema")
    finally:
        srv.desligar()


# ---------------------------------------------------------------- parte gui

def gui():
    import h136_opentyrian as h136
    os.makedirs(TRAB, exist_ok=True)
    p = puerto_libre()
    srv = Servidor(p)
    srv.ligar()
    U = f"http://10.0.2.2:{p}"
    img = imagem_de_teste("", ["--vesa"])
    try:
        with Maquina("h613g", "ide", imagem=img, memoria="512M", extras=["-nic", "user,model=e1000"]) as m:
            esperar(m, r"sagui:/\$", 200)
            time.sleep(4)
            h136.focar_terminal(m)

            def gorden(t, tempo=90):
                marca = len(m.serial())
                m.digitar(t, 0.03)
                m.tecla("ret")
                esperar(m, r"sagui:[^\n]*\$", tempo, marca + len(t))
                time.sleep(0.8)
                return m.serial()[marca:].replace("\r", "")
            for _ in range(30):
                if "10.0.2." in gorden("ifconfig"):
                    break
                time.sleep(1)
            for u in ("rss.xml", "atom.xml", "gz.xml"):
                out = gorden(f"benteveo --anadir {U}/{u}")
                verificar("Anadida" in out, f"GUI: preparada la fuente {u} ({out[-200:]!r})")
            antes = len(m.serial())
            m.digitar("benteveo &", 0.03)
            m.tecla("ret")
            g = esperar(m, r"benteveo: ventana (\d+)x(\d+) lista, 3 fuentes", 60, antes)
            time.sleep(2)
            m.captura("H613-1-ventana")
            verificar(True, f"GUI: la ventana abre con las 3 fuentes ({g.group(0)})")
            # teclado: Tab pasa a los artículos; Abajo elige el primero (y lo marca leído)
            m.tecla("tab")
            m.tecla("down")
            time.sleep(1)
            m.captura("H613-2-articulo")
            # M lo deja sin leer, M otra vez leído; Espacio salta al siguiente sin leer
            m.tecla("m")
            m.tecla("m")
            m.tecla("spc")
            time.sleep(1)
            # Intro abre el artículo en el navegador (http://ejemplo.invalid/N)
            antes = len(m.serial())
            m.tecla("ret")
            esperar(m, r"benteveo: abrir http://ejemplo\.invalid/\d+ en /apps/bin/cipo", 30, antes)
            verificar(True, "GUI: Intro abre el artículo en el navegador del sistema")
            time.sleep(3)
            m.captura("H613-3-navegador", guardar=False)
            # F5 actualiza la fuente elegida
            srv.fase = 2
            antes = len(m.serial())
            pet = len(srv.pedidos)
            h = None
            m.clique(330, 12)   # el botón de Benteveo en la barra de tareas: le devuelve el foco
            time.sleep(1.5)
            m.tecla("f5")
            try:
                esperar(m, r"benteveo: http://10\.0\.2\.2:\d+/\S+: \d+ articulos, \d+ nuevos", 40, antes)
            except AssertionError:
                h = "no llegó el refresco"
            verificar(h is None and len(srv.pedidos) > pet, f"GUI: F5 descarga la fuente ({h})")
            time.sleep(1.5)
            m.captura("H613-4-actualizada")
            # Ctrl+N: el diálogo «Añadir fuente»; se escribe la dirección de un feed y se acepta
            antes = len(m.serial())
            m.tecla("ctrl-n")
            time.sleep(2)
            m.digitar(f"{U}/trozos.xml", 0.03)
            m.captura("H613-5-anadir")
            m.tecla("ret")
            esperar(m, r"benteveo: anadida http://10\.0\.2\.2:\d+/trozos\.xml con 3 articulos", 40, antes)
            verificar(True, "GUI: Ctrl+N añade una fuente (descarga en el hilo, sin bloquear la ventana)")
            time.sleep(2)
            m.captura("H613-6-fuente-nueva")
            m.tecla("ctrl-q")
            time.sleep(2)
            m.clique(150, 12)   # el botón del Terminal en la barra de tareas (el navegador tapa la ventana)
            time.sleep(1.5)
            out = gorden("benteveo --fuentes")
            verificar(re.search(r"\d+\t\d+/\d+\t", out) is not None and "Feed por trozos" in out, f"GUI: tras cerrar, las fuentes (también la añadida) siguen en disco ({out[-200:]!r})")
            out = gorden("benteveo --articulos 1")
            verificar(re.search(r"2 - 2025-06-10", out) and re.search(r"3 - 2025-06-09", out) and re.search(r"1 \* 2025-06-11", out),
                      f"GUI: lo leído en la ventana (y lo nuevo sin leer) está guardado ({out[-250:]!r})")
    finally:
        srv.desligar()


def main():
    partes = sys.argv[1:] or ["pc", "consola", "gui"]
    os.makedirs(TRAB, exist_ok=True)
    if "pc" in partes:
        pc()
    if "consola" in partes:
        consola()
    if "gui" in partes:
        gui()
    print("H613 OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
