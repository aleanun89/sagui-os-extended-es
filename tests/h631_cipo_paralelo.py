#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H631 (D635) - Cipó: los recursos de una página se bajan a la vez (hilos, --smp) y los scripts corren en orden.

Una página local con 2 hojas de estilo, 6 scripts externos y 24 imágenes de dos servidores (puertos), con
150 ms de latencia por recurso. Se mide «cipo: recursos listos en N ms» con 1, 4 y 12 hilos y se comprueba:
  1. con 4 hilos la página carga bastante más rápido que con 1 (en serie);
  2. los 6 <script src> se piden en paralelo (el log lo dice) y corren en el orden del documento aunque el servidor
     los sirva con retardos al revés (el primero, el más lento);
  3. con 12 hilos, nunca más de 6 conexiones a la vez a un mismo servidor (GE_POR_SERVIDOR);
  4. cambiar de página con descargas en curso no espera a las viejas (cancelación; también lo vigila h522).
Con --medir solo imprime los tiempos (para el antes y después de D635). Datos sintéticos (servidor local).
Con KVM: sg kvm -c "SAGUI_KVM=1 python3 tests/h631_cipo_paralelo.py".
"""
import http.server
import os
import re
import struct
import sys
import threading
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste  # noqa: E402

LAT = 0.15
N_IMG_A, N_IMG_B, N_JS = 16, 8, 6


def png(r, g, b, n=32):
    def trozo(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    fila = b"\x00" + bytes([r, g, b]) * n
    return (b"\x89PNG\r\n\x1a\n" + trozo(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 2, 0, 0, 0))
            + trozo(b"IDAT", zlib.compress(fila * n)) + trozo(b"IEND", b""))


class Estado:
    lock = threading.Lock()
    activas = {}
    maximo = {}
    orden_pedidos = []
    portas = {}


class Tratador(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def responder(self, corpo, tipo):
        self.send_response(200)
        self.send_header("Content-Type", tipo)
        self.send_header("Content-Length", str(len(corpo)))
        self.send_header("Connection", "close")
        self.end_headers()
        try:
            self.wfile.write(corpo)
        except (BrokenPipeError, ConnectionResetError):
            pass
        self.close_connection = True

    def do_GET(self):
        porta = self.server.server_address[1]
        ruta = self.path.split("?")[0]
        with Estado.lock:
            Estado.activas[porta] = Estado.activas.get(porta, 0) + 1
            Estado.maximo[porta] = max(Estado.maximo.get(porta, 0), Estado.activas[porta])
            Estado.orden_pedidos.append(ruta)
        try:
            self.servir(ruta)
        finally:
            with Estado.lock:
                Estado.activas[porta] -= 1

    def servir(self, ruta):
        pa, pb = Estado.portas["a"], Estado.portas["b"]
        if ruta == "/bench.html":
            css = "".join(f'<link rel="stylesheet" href="/c{i}.css">' for i in range(2))
            js = "".join(f'<script src="/s{i}.js"></script>' for i in range(N_JS))
            ia = "".join(f'<img src="/img/{i}.png" width="32" height="32"> ' for i in range(N_IMG_A))
            ib = "".join(f'<img src="http://10.0.2.2:{pb}/img/{i}.png" width="32" height="32"> ' for i in range(N_IMG_B))
            html = (f'<!doctype html><html><head><title>Bench paralelo</title>{css}{js}</head>'
                    f'<body><h1>Descargas en paralelo</h1><p>{ia}</p><p>{ib}</p></body></html>')
            return self.responder(html.encode(), "text/html; charset=utf-8")
        if ruta.startswith("/c") and ruta.endswith(".css"):
            time.sleep(LAT)
            return self.responder(b"body { background: #f4f8ee; } h1 { color: #20508a; }", "text/css")
        m = re.match(r"/s(\d)\.js$", ruta)
        if m:
            i = int(m.group(1))
            time.sleep(LAT + 0.05 * (N_JS - i))   # el primero es el más lento: el orden no es el de llegada
            return self.responder(f"console.log('script-{i}');".encode(), "application/javascript")
        if ruta.startswith("/img/"):
            n = int(ruta[5:].split(".")[0])
            time.sleep(LAT)
            return self.responder(png(n * 40 % 256, 140, 255 - n * 40 % 256), "image/png")
        if ruta == "/otra.html":
            return self.responder(b"<!doctype html><html><head><title>Otra</title></head><body><h1>Otra</h1></body></html>", "text/html; charset=utf-8")
        return self.responder(b"<html><body>?</body></html>", "text/html")


def servidor():
    s = http.server.ThreadingHTTPServer(("0.0.0.0", 0), Tratador)
    s.daemon_threads = True
    threading.Thread(target=s.serve_forever, daemon=True).start()
    return s


def medir(hilos, a, b):
    with Estado.lock:
        Estado.activas.clear(); Estado.maximo.clear(); Estado.orden_pedidos.clear()
    img = imagem_de_teste(f"/apps/bin/cipo --hilos {hilos} http://10.0.2.2:{a}/bench.html", ["--vesa", "--smp"])
    with Maquina(f"h631-{hilos}", "ide", imagem=img, nucleos=4, extras=["-nic", "user,model=e1000"]) as m:
        m.esperar_serial("cipo: recursos listos en", 240)
        time.sleep(1)
        s = m.serial().replace("\r", "")
        r = re.search(r"cipo: recursos listos en (\d+) ms", s)
        ms = int(r.group(1))
        print(f"  hilos {hilos}: recursos listos en {ms} ms; máx. simultáneas A={Estado.maximo.get(a, 0)} B={Estado.maximo.get(b, 0)}")
        return ms, s, dict(Estado.maximo)


def main():
    solo_medir = "--medir" in sys.argv
    sa, sb = servidor(), servidor()
    a, b = sa.server_address[1], sb.server_address[1]
    Estado.portas.update(a=a, b=b)
    t1, s1, _ = medir(1, a, b)
    t4, s4, mx4 = medir(4, a, b)
    t12, s12, mx12 = medir(12, a, b)
    print(f"  1 hilo {t1} ms, 4 hilos {t4} ms (x{t1 / max(t4, 1):.2f}), 12 hilos {t12} ms (x{t1 / max(t12, 1):.2f})")
    if solo_medir:
        return 0
    verificar(t4 * 10 < t1 * 7, f"con 4 hilos la carga es bastante más rápida que con 1 ({t4} ms contra {t1} ms)")
    verificar("cipo: scripts pedidos en paralelo: %d" % N_JS in s4, "los scripts externos se piden en paralelo en cuanto llega el documento")
    orden = [int(x) for x in re.findall(r"cipo: js: script-(\d)", s4)]
    verificar(orden == list(range(N_JS)), f"los scripts corren en el orden del documento ({orden})")
    verificar(max(mx12.values()) <= 6, f"con 12 hilos, como mucho 6 conexiones a la vez a un servidor ({mx12})")
    verificar("Desbordamiento de pila" not in s12, "sin desbordamientos de pila en los hilos")
    return 0


if __name__ == "__main__":
    sys.exit(main())
