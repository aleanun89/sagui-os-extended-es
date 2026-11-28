#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H531 - Cipó: la barra de direcciones se puede seleccionar con el ratón, como en Firefox/Chrome (D522).

Criterio (por el registro «cipo: url: seleccion A-B "texto"» y «cipo: url: copiado»):
  1. primer clic sin foco: selecciona toda la URL;
  2. clic y arrastre: selecciona el trozo concreto entre las dos columnas;
  3. Ctrl+C copia exactamente lo seleccionado;
  4. doble clic: la palabra (separadores / . : ? & = # -);
  5. triple clic: toda la URL;
  6. clic y Mayús+Fin: amplía hasta el final; Ctrl+A: todo;
  7. escribir con una selección la sustituye (se navega a lo escrito, sin restos de la URL vieja).
Datos sintéticos (servidor local).
"""
import http.server
import os
import re
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste  # noqa: E402


class Tratador(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def do_GET(self):
        t = "Pagina " + self.path.strip("/").replace("/", "-")
        c = f"<!doctype html><html><head><title>{t}</title></head><body><h1>{t}</h1></body></html>".encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(c)))
        self.end_headers()
        self.wfile.write(c)


def desde(m, patron, marca, tempo=15):
    fim = time.time() + tempo
    while time.time() < fim:
        r = re.search(patron, m.serial().replace("\r", "")[marca:])
        if r:
            return r
        time.sleep(0.3)
    return None


def main():
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Tratador)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    porta = srv.server_address[1]
    url = f"http://10.0.2.2:{porta}/aa/bb.html?x=1"
    img = imagem_de_teste(f"/apps/bin/cipo {url}", ["--vesa"])
    with Maquina("h531url", "ide", imagem=img, extras=["-nic", "user,model=e1000"]) as m:
        m.esperar_serial('cipo: pronto "Pagina aa-bb.html?x=1"', 90)
        s = m.serial().replace("\r", "")
        j = re.search(r'janela \d+ criada por \d+: "Cip.*?" \d+x\d+ em \((\d+),(\d+)\)', s)
        verificar(j is not None, "la ventana del Cipó tiene origen conocido")
        cx, cy = int(j.group(1)) + 2, int(j.group(2)) + 24
        n = len(url)

        def px(col):
            return cx + 145 + col * 8          # borde izquierdo de la columna (140 de la caja + 5 de margen)
        py = cy + 33 + 10

        def sel(marca, patron=r'cipo: url: seleccion (\d+)-(\d+) "([^"]*)"'):
            if not desde(m, patron, marca):
                return None
            time.sleep(0.5)                    # y se toma la última (un triple clic registra también el doble)
            r = list(re.finditer(patron, m.serial().replace("\r", "")[marca:]))[-1]
            return (int(r.group(1)), int(r.group(2)), r.group(3))

        # 1. primer clic: toda la URL
        marca = len(m.serial().replace("\r", ""))
        m.clique(px(5), py)
        verificar(sel(marca) == (0, n, url), "el primer clic sin foco selecciona toda la URL")

        # 2. arrastre: columnas 7 a 12
        marca = len(m.serial().replace("\r", ""))
        m.arrastar(px(7), py, px(12), py)
        verificar(sel(marca) == (7, 12, url[7:12]), f"arrastrar de la columna 7 a la 12 selecciona {url[7:12]!r}")

        # 3. Ctrl+C
        marca = len(m.serial().replace("\r", ""))
        m.tecla("ctrl-c")
        r = desde(m, r'cipo: url: copiado "([^"]*)" \((\d+) bytes\)', marca)
        verificar(r is not None and r.group(1) == url[7:12], "Ctrl+C copia exactamente lo seleccionado")

        # 4. doble clic en «bb» (la palabra entre / y .)
        ib = url.index("bb")
        marca = len(m.serial().replace("\r", ""))
        m.mouse_para(px(ib) + 4, py)
        for _ in range(2):
            m.monitor("mouse_button 1"); time.sleep(0.05)
            m.monitor("mouse_button 0"); time.sleep(0.1)
        time.sleep(0.4)
        verificar(sel(marca) == (ib, ib + 2, "bb"), "doble clic selecciona la palabra «bb»")

        # 5. triple clic: toda la URL
        marca = len(m.serial().replace("\r", ""))
        for _ in range(3):
            m.monitor("mouse_button 1"); time.sleep(0.05)
            m.monitor("mouse_button 0"); time.sleep(0.1)
        time.sleep(0.4)
        verificar(sel(marca) == (0, n, url), "triple clic selecciona todo")

        # 6. clic en la columna 10 y Mayús+Fin; Ctrl+A
        m.clique(px(10), py)
        marca = len(m.serial().replace("\r", ""))
        m.tecla("shift-end")
        verificar(sel(marca) == (10, n, url[10:]), "clic y Mayús+Fin amplía hasta el final")
        marca = len(m.serial().replace("\r", ""))
        m.tecla("ctrl-a")
        verificar(sel(marca) == (0, n, url), "Ctrl+A selecciona todo")

        # 7. escribir sustituye la selección
        marca = len(m.serial().replace("\r", ""))
        m.digitar(f"10.0.2.2:{porta}/dos.html")
        m.tecla("ret")
        r = desde(m, r'cipo: abrindo (\S+)', marca, 30)
        verificar(r is not None and r.group(1) == f"http://10.0.2.2:{porta}/dos.html", "escribir con todo seleccionado sustituye la URL")
        m.esperar_serial('cipo: pronto "Pagina dos.html"', 30)
    print("H531 OK")


if __name__ == "__main__":
    main()
