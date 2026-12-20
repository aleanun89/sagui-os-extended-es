#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H679 - Cipó: imágenes WebP, alfa y memoria de las imágenes (D681).

Una página local, sin Internet, sobre fondo oscuro:
  - WebP con pérdida (rojo), sin pérdida con alfa (verde; la mitad derecha transparente), animado (el
    primer cuadro, azul) y un PNG con alfa (magenta; mitad transparente): se ven con su color y lo
    transparente deja ver el fondo oscuro (antes salía una caja blanca);
  - <picture><source type="image/webp" srcset=...>: se pide el WebP y no el PNG de reserva;
  - 20 miniaturas de 120x90 de fotos de 1200x900: los píxeles se reducen al tamaño mostrado;
  - 40 imágenes de 800x600 (77 MB de píxeles, más que el presupuesto de 48 MB): las lejanas se liberan
    y, al bajar al final y volver arriba, se decodifican de nuevo y se ven bien.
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
from jpeg_baseline import jpeg_solido  # noqa: E402
from h123_cipo_imagens import png_pixels, caixa_where  # noqa: E402

DADOS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "webreal", "h679")
N_GRANDES, N_MINI = 40, 20


def png_rgba_meio(larg, alt, r, g, b):
    """PNG RGBA: la mitad izquierda del color, la derecha transparente."""
    linha = b"".join(bytes((r, g, b, 255 if x < larg // 2 else 0)) for x in range(larg))
    bruto = b"".join(b"\0" + linha for _ in range(alt))

    def pedaco(tipo, dados):
        return struct.pack(">I", len(dados)) + tipo + dados + struct.pack(">I", zlib.crc32(tipo + dados) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + pedaco(b"IHDR", struct.pack(">IIBBBBB", larg, alt, 8, 6, 0, 0, 0)) +
            pedaco(b"IDAT", zlib.compress(bruto, 6)) + pedaco(b"IEND", b""))


def cor_grande(i):
    return (90 + (i * 37) % 60, 110 + (i * 23) % 50, 120 + (i * 11) % 40)   # grises azulados: lejos de los colores buscados


ARQ = {}
PEDIDOS = []


def preparar():
    for n in ("h679-rojo.webp", "h679-alfa.webp", "h679-anim.webp"):
        ARQ["/" + n] = (open(os.path.join(DADOS, n), "rb").read(), "image/webp")
    ARQ["/h679-fuente.webp"] = ARQ["/h679-rojo.webp"]
    ARQ["/reserva.png"] = (png_rgba_meio(20, 20, 255, 255, 255), "image/png")
    ARQ["/alfa.png"] = (png_rgba_meio(200, 100, 200, 30, 200), "image/png")
    for i in range(N_MINI):
        ARQ["/mini%d.jpg" % i] = (jpeg_solido(1200, 900, 60 + i * 5, 90, 70), "image/jpeg")
    for i in range(N_GRANDES):
        ARQ["/grande%d.jpg" % i] = (jpeg_solido(800, 600, *cor_grande(i)), "image/jpeg")
    html = ['<!doctype html><html><head><title>WebP y memoria</title>',
            '<style>body{background:#202020;color:#ddd;margin:8px} img{margin:4px} .g img{display:block}</style></head><body>',
            '<div class="m"><img src="/h679-rojo.webp" width="200" height="100">',
            '<img src="/h679-alfa.webp" width="200" height="100">',
            '<img src="/h679-anim.webp" width="160" height="80">',
            '<img src="/alfa.png" width="200" height="100"></div>',
            '<p>Foto con picture:</p><picture><source type="image/webp" srcset="/h679-fuente.webp">',
            '<img src="/reserva.png" width="60" height="30"></picture>',
            '<div class="g">']
    html += ['<img src="/grande%d.jpg" width="800" height="600">' % i for i in range(N_GRANDES)]
    html += ['</div><div>']
    html += ['<img src="/mini%d.jpg" width="120" height="90">' % i for i in range(N_MINI)]
    html += ['</div><p>Fin</p></body></html>']
    ARQ["/"] = ("\n".join(html).encode(), "text/html; charset=utf-8")


class Tratador(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def do_GET(self):
        PEDIDOS.append(self.path)
        corpo, tipo = ARQ.get(self.path, (b"no", "text/plain"))
        self.send_response(200 if self.path in ARQ else 404)
        self.send_header("Content-Type", tipo)
        self.send_header("Content-Length", str(len(corpo)))
        self.end_headers()
        self.wfile.write(corpo)


def estat(s):
    """La última línea «cipo: imagens memoria: ...» como diccionario."""
    m = re.findall(r"cipo: imagens memoria: (\d+) com pixels (\d+) KB, (\d+) arquivos (\d+) KB, (\d+) sem pixels; "
                   r"reduzidas (\d+), liberadas (\d+), decodificadas de novo (\d+)", s)
    if not m:
        return None
    k = ("com_px", "kb_px", "arquivos", "kb_arq", "sem_px", "reduzidas", "liberadas", "redecod")
    return dict(zip(k, map(int, m[-1])))


def main():
    preparar()
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Tratador)
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    porta = srv.server_address[1]
    img = imagem_de_teste(f"/apps/bin/cipo http://10.0.2.2:{porta}/", ["--vesa"])
    try:
        with Maquina("h679", "ide", imagem=img, memoria="1G", extras=["-nic", "user,model=e1000"]) as m:
            m.mouse_para(1000, 740)
            m.esperar_serial("cipo: recursos listos", 400)
            time.sleep(2)
            s = m.serial().replace("\r", "")
            verificar("imagem no decodificada" not in s, "todas las imágenes se decodifican (ninguna «no decodificada»)")
            webp = re.findall(r"cipo: imagem (200x100|160x80), primeiro pixel ([0-9a-f]{8})", s)
            verificar(len(webp) >= 3, f"los WebP y el PNG llegan al motor ({webp})")
            verificar("/h679-fuente.webp" in PEDIDOS and "/reserva.png" not in PEDIDOS,
                      "<picture><source type=image/webp>: se pide el WebP, no la reserva")
            e = estat(s)
            verificar(e is not None, f"sale la línea de memoria de las imágenes ({e})")
            # las miniaturas lejanas pueden liberarse antes de reducirse: se reducen al decodificarse de nuevo (abajo)
            verificar(e["reduzidas"] >= N_MINI // 2, f"las miniaturas se reducen al tamaño mostrado ({e['reduzidas']} reducidas)")
            verificar(e["kb_px"] <= 48 * 1024 + 2048, f"los píxeles quedan en el presupuesto de 48 MB ({e['kb_px']} KB)")
            verificar(e["liberadas"] > 0, f"con 77 MB de fotos, las lejanas se liberan ({e['liberadas']})")
            janela = re.search(r'janela \d+ criada por \d+: "Cip.*?" \d+x\d+ em \((\d+),(\d+)\)', s)
            ox, oy = map(int, janela.groups()) if janela else (0, 0)
            cap = png_pixels(m.captura("H679-1-webp-alfa"))
            zona = (ox, oy + 90, 830, 180)   # la página, sin la barra de direcciones ni los botones de la ventana
            for nome, teste in (("WebP con pérdida (rojo)", lambda r, g, b: r > 180 and g < 80 and b < 80),
                                ("WebP sin pérdida con alfa (verde)", lambda r, g, b: g > 150 and r < 80 and b < 90),
                                ("WebP animado, primer cuadro (azul)", lambda r, g, b: b > 180 and r < 80 and g < 90),
                                ("PNG con alfa (magenta)", lambda r, g, b: r > 160 and b > 160 and g < 80)):
                cx = caixa_where(cap, teste, zona)
                verificar(cx is not None and cx[2] - cx[0] >= 60, f"{nome} se ve ({cx})")
            branco = caixa_where(cap, lambda r, g, b: r > 225 and g > 225 and b > 225, (ox, oy + 90, 830, 110))
            verificar(branco is None, f"lo transparente deja ver el fondo oscuro, sin cajas blancas ({branco})")
            # al final y de vuelta arriba: lo liberado se decodifica de nuevo
            m.clique(ox + 430, oy + 300)
            m.tecla("end")
            time.sleep(4)
            m.captura("H679-2-final")
            m.tecla("home")
            time.sleep(4)
            s = m.serial().replace("\r", "")
            e2 = estat(s)
            verificar(e2 is not None and e2["redecod"] > 0, f"al volver, las imágenes liberadas se decodifican de nuevo ({e2})")
            verificar(e2["reduzidas"] >= N_MINI, f"todas las miniaturas acaban reducidas ({e2['reduzidas']})")
            verificar(e2["kb_px"] <= 48 * 1024 + 2048, f"tras ir y volver, los píxeles siguen en el presupuesto ({e2['kb_px']} KB)")
            cap = png_pixels(m.captura("H679-3-arriba"))
            cx = caixa_where(cap, lambda r, g, b: r > 180 and g < 80 and b < 80, zona)
            verificar(cx is not None, "arriba otra vez, el WebP rojo sigue ahí")
            gx = caixa_where(cap, lambda r, g, b: abs(r - cor_grande(0)[0]) < 12 and abs(g - cor_grande(0)[1]) < 12 and abs(b - cor_grande(0)[2]) < 12,
                             (ox, oy + 200, 860, 400))
            verificar(gx is not None and gx[2] - gx[0] > 300, f"la primera foto grande se ve con su color tras liberarse y volver ({gx})")
            verificar("Fallo de página" not in s and "page fault" not in s.lower(), "sin fallos")
    finally:
        srv.shutdown()


if __name__ == "__main__":
    main()
