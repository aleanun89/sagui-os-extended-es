#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H522 - Cipó: red por hilos (la interfaz no espera a la red) y el panel Red de desarrollo (D522).

Criterio:
  1. F12 abre el panel lateral «Red» sin recargar la página y lista las peticiones de una página local:
     el documento, su hoja de estilo, las imágenes (con estado HTTP, tamaño y el hilo que las bajó).
  2. Mientras una imagen lenta sigue bajando (el servidor la sirve durante ~20 s), la ventana responde:
     Av Pág desplaza la página en menos de 3 s y la carga aún no ha terminado.
  3. La hoja de estilo se pide antes de maquetar (el gestor de la pestaña la encuentra en el documento).
  4. Un documento lento (4 s) no bloquea la ventana: F12 cierra el panel mientras el documento aún no ha
     llegado; después, la página se cambia sola.
  5. Cambiar de página con otra descarga lenta en curso no espera a la vieja (cancelación sin esperar).
  6. WebSocket (ws://) con eco: el apretón de manos (retrasado 3 s en el servidor) va en un hilo y la ventana
     responde mientras tanto; el panel Red lista la conexión y, al pulsarla, sus tramas enviadas y recibidas.
     (El eco por wss:// está en h59, parte cipo_paralelo, que tiene la CA de prueba.)
Datos sintéticos (servidor local). La captura del panel queda en docs/capturas/H522-cipo-red.png.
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
import ws_eco  # noqa: E402


def png(r, g, b, n=48):
    def trozo(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    fila = b"\x00" + bytes([r, g, b]) * n
    return (b"\x89PNG\r\n\x1a\n" + trozo(b"IHDR", struct.pack(">IIBBBBB", n, n, 8, 2, 0, 0, 0))
            + trozo(b"IDAT", zlib.compress(fila * n)) + trozo(b"IEND", b""))


LENTA = png(200, 60, 60, 160)
PARRAFOS = "".join(f"<p>Párrafo {i} de la página de prueba del panel Red: texto sintético para que la página se pueda desplazar.</p>" for i in range(80))


WS = {}


class Estado:
    lenta_ativa = False
    lenta_fim = False
    doc_lento_respondido = False


class Tratador(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def cabecalho(self, tipo, n):
        self.send_response(200)
        self.send_header("Content-Type", tipo)
        self.send_header("Content-Length", str(n))
        self.send_header("Connection", "close")
        self.end_headers()

    def responder(self, corpo, tipo):
        self.cabecalho(tipo, len(corpo))
        try:
            self.wfile.write(corpo)
        except (BrokenPipeError, ConnectionResetError):
            pass
        self.close_connection = True

    def do_GET(self):
        ruta = self.path.split("?")[0]
        if ruta == "/estilo.css":
            time.sleep(0.3)
            return self.responder(b"body { background: #fbf7ee; } h1 { color: #20508a; } p { margin: 4px 0; }", "text/css")
        if ruta.startswith("/img/"):
            n = int(ruta[5:].split(".")[0])
            time.sleep(0.2)
            return self.responder(png(n * 40 % 256, 140, 255 - n * 40 % 256), "image/png")
        if ruta == "/lenta.png":
            # la imagen lenta: cabecera y luego un trozo cada segundo durante ~20 s
            Estado.lenta_ativa = True
            self.cabecalho("image/png", len(LENTA))
            try:
                paso = len(LENTA) // 20 + 1
                for i in range(0, len(LENTA), paso):
                    self.wfile.write(LENTA[i:i + paso])
                    self.wfile.flush()
                    time.sleep(1.0)
            except (BrokenPipeError, ConnectionResetError):
                pass
            Estado.lenta_fim = True
            self.close_connection = True
            return
        if ruta == "/pagina.html":
            imgs = "".join(f'<img src="/img/{i}.png" width="48" height="48"> ' for i in range(6))
            html = (f'<!doctype html><html><head><title>Pagina Red</title><link rel="stylesheet" href="/estilo.css"></head>'
                    f'<body><h1>Panel Red</h1><p>{imgs}</p><p><img src="/lenta.png" width="160" height="160"></p>{PARRAFOS}</body></html>')
            return self.responder(html.encode("utf-8"), "text/html; charset=utf-8")
        if ruta == "/doc-lento.html":
            time.sleep(4.0)
            Estado.doc_lento_respondido = True
            return self.responder(b"<!doctype html><html><head><title>Doc lento</title></head><body><h1>Lento</h1></body></html>", "text/html; charset=utf-8")
        if ruta == "/muy-lento.html":
            time.sleep(25.0)
            return self.responder(b"<!doctype html><html><head><title>Muy lento</title></head><body><h1>Tarde</h1></body></html>", "text/html; charset=utf-8")
        if ruta == "/ws":
            return ws_eco.atender(self, 3.0, WS)
        if ruta == "/ws.html":
            js = ("var w = new WebSocket('ws://' + location.host + '/ws');"
                  "w.onopen = function () { console.log('ws-open'); w.send('hola eco'); };"
                  "w.onmessage = function (e) { console.log('ws-msg ' + e.data); };")
            return self.responder(f"<!doctype html><html><head><title>WS</title></head><body><h1>WebSocket</h1><script>{js}</script></body></html>".encode(), "text/html; charset=utf-8")
        if ruta == "/dos.html":
            return self.responder(b"<!doctype html><html><head><title>Dos</title></head><body><h1>Dos</h1></body></html>", "text/html; charset=utf-8")
        return self.responder(b"<!doctype html><html><head><title>Inicio</title></head><body><h1>Inicio</h1></body></html>", "text/html; charset=utf-8")


def desde(m, patron, marca, tempo=30):
    fim = time.time() + tempo
    while time.time() < fim:
        r = re.search(patron, m.serial().replace("\r", "")[marca:])
        if r:
            return r
        time.sleep(0.1)
    return None


def ir_a(m, url):
    m.tecla("ctrl-l")
    m.digitar(url + "\n", 0.03)


def main():
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Tratador)
    srv.daemon_threads = True
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    porta = srv.server_address[1]
    base = f"http://10.0.2.2:{porta}"
    img = imagem_de_teste(f"/apps/bin/cipo --hilos 4 {base}/pagina.html", ["--vesa"])
    try:
        with Maquina("h522", "ide", imagem=img, extras=["-nic", "user,model=e1000"]) as m:
            m.esperar_serial('cipo: pronto "Pagina Red"', 120)
            s = m.serial().replace("\r", "")
            verificar("cipo: hojas de estilo pedidas antes de maquetar: 1" in s,
                      "la hoja de estilo se pide en cuanto llega el documento (antes de maquetar)")
            verificar(desde(m, r"cipo: descarga hilo \d+ http://\S+/lenta\.png", 0, 30) is not None, "un hilo hijo baja la imagen lenta")
            # 1. el panel Red, sin recargar
            marca = len(m.serial().replace("\r", ""))
            m.tecla("f12")
            verificar(desde(m, r"cipo: panel Red abierto", marca, 10) is not None, "F12 abre el panel Red")
            filas = {}
            for tipo in ("doc", "css", "img"):
                r = desde(m, rf"cipo: red: fila {tipo} 200 (\d+) bytes (\d+) ms hilo (\w+) (\S+)", 0, 30)
                filas[tipo] = r
                verificar(r is not None, f"el panel lista {tipo} con estado 200" + (f" ({r.group(1)} bytes, {r.group(2)} ms, hilo {r.group(3)})" if r else ""))
            verificar(filas["img"] and filas["img"].group(3) == "hijo", "las imágenes las baja un hilo hijo, no el principal")
            verificar(filas["doc"] and filas["doc"].group(3) == "hijo", "el documento lo baja un hilo de la pestaña")
            s = m.serial().replace("\r", "")
            verificar("cipo: abrindo" in s and s.count("cipo: abrindo") == 1, "abrir el panel no recarga la página")
            # 2. la ventana responde con la descarga lenta en curso
            verificar(Estado.lenta_ativa and not Estado.lenta_fim, "la imagen lenta sigue bajando")
            marca = len(m.serial().replace("\r", ""))
            t0 = time.time()
            m.tecla("pgdn")
            r = desde(m, r"cipo: rolagem para (\d+) px", marca, 8)
            dt = time.time() - t0
            verificar(r is not None and dt < 3.0, f"Av Pág desplaza la página con la descarga en curso ({dt:.2f} s)")
            verificar(not Estado.lenta_fim and "cipo: recursos listos" not in m.serial()[marca:],
                      "la carga aún no ha terminado cuando la ventana responde")
            time.sleep(1.5)
            m.captura("H522-cipo-red")
            # 4. un documento lento no bloquea la ventana
            ir_a(m, f"{base}/doc-lento.html")
            verificar(desde(m, r"cipo: abrindo http://\S+/doc-lento\.html", marca, 10) is not None, "empieza la navegación al documento lento")
            marca = len(m.serial().replace("\r", ""))
            m.tecla("f12")
            r = desde(m, r"cipo: panel Red cerrado", marca, 6)
            verificar(r is not None and not Estado.doc_lento_respondido, "F12 cierra el panel mientras el documento aún no ha llegado")
            verificar(desde(m, r'cipo: pronto "Doc lento"', marca, 30) is not None, "la página cambia sola cuando llega el documento")
            # 5. cancelar sin esperar
            ir_a(m, f"{base}/muy-lento.html")
            verificar(desde(m, r"cipo: abrindo http://\S+/muy-lento\.html", marca, 10) is not None, "empieza la navegación muy lenta")
            time.sleep(1.0)
            t0 = time.time()
            marca = len(m.serial().replace("\r", ""))
            ir_a(m, f"{base}/dos.html")
            r = desde(m, r'cipo: pronto "Dos"', marca, 15)
            dt = time.time() - t0
            verificar(r is not None and dt < 12, f"otra navegación no espera a la lenta ({dt:.1f} s)")
            s = m.serial().replace("\r", "")
            verificar('cipo: pronto "Muy lento"' not in s, "la navegación abandonada no cambia la página")
            # 6. WebSocket: el apretón de manos en un hilo, y el panel con sus tramas
            marca = len(m.serial().replace("\r", ""))
            ir_a(m, f"{base}/ws.html")
            verificar(desde(m, r"cipo: ws: abriendo ws://\S+/ws \(en un hilo\)", marca, 30) is not None, "new WebSocket() abre en un hilo")
            t0 = time.time()
            while WS.get("apreton") != "esperando" and time.time() - t0 < 10:
                time.sleep(0.1)
            marca2 = len(m.serial().replace("\r", ""))
            m.tecla("f12")
            r = desde(m, r"cipo: panel Red abierto", marca2, 4)
            verificar(r is not None and WS.get("apreton") == "esperando", "la ventana responde (F12) mientras el servidor retiene el apretón de manos")
            verificar(desde(m, r"cipo: ws: trama recibida \d+ bytes eco:hola eco", marca, 20) is not None, "el eco llega por el WebSocket (onopen, send y onmessage)")
            fila = desde(m, r"cipo: red: ws en la fila (\d+)", marca, 10)
            verificar(fila is not None, "el panel Red lista la conexión WebSocket")
            sj = re.search(r'janela \d+ criada por \d+: "Cip.*?" (\d+)x(\d+) em \((\d+),(\d+)\)', m.serial().replace("\r", ""))
            larg, ox, oy = int(sj.group(1)), int(sj.group(3)), int(sj.group(4))
            dev_l = max(300, min(470, larg * 46 // 100))
            x = ox + 2 + (larg - dev_l) + 120
            y = oy + 24 + 62 + 22 + 18 + 16 + int(fila.group(1)) * 16 + 8
            m.clique(x, y)
            verificar(desde(m, r"cipo: red: tramas ws \(enviadas 1, recibidas 1\)", marca, 10) is not None,
                      "al pulsar la fila, la sub-vista enseña las tramas (1 enviada, 1 recibida)")
            time.sleep(0.5)
            m.captura("H522-cipo-red-ws")
            s = m.serial().replace("\r", "")
            verificar("Desbordamiento de pila" not in s, "sin desbordamientos de pila en los hilos")
    finally:
        srv.shutdown()
    return 0


if __name__ == "__main__":
    sys.exit(main())
