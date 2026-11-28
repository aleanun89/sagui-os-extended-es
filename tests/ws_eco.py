# SPDX-License-Identifier: GPL-2.0-or-later
"""Eco WebSocket (RFC 6455) para las pruebas del Cipó (D522): se usa desde un BaseHTTPRequestHandler
(ws:// o, con el socket envuelto en TLS, wss://). Devuelve «eco:» + texto; el apretón de manos puede
retrasarse para comprobar que la interfaz no se congela mientras tanto."""
import base64
import hashlib
import struct
import time

GUID = "258EAFA5-E914-47DA-95CA-C5AB0DC85B11"


def _leer_n(rfile, n):
    b = b""
    while len(b) < n:
        x = rfile.read(n - len(b))
        if not x:
            return None
        b += x
    return b


def _leer_trama(rfile):
    try:
        h = _leer_n(rfile, 2)
        if h is None:
            return None
        op, n = h[0] & 15, h[1] & 0x7F
        if n == 126:
            n = struct.unpack(">H", _leer_n(rfile, 2))[0]
        elif n == 127:
            n = struct.unpack(">Q", _leer_n(rfile, 8))[0]
        mk = _leer_n(rfile, 4) if h[1] & 0x80 else None
        d = _leer_n(rfile, n) if n else b""
        if mk:
            d = bytes(c ^ mk[i % 4] for i, c in enumerate(d))
        return op, d
    except OSError:
        return None


def _trama(wfile, op, datos):
    n = len(datos)
    cab = bytes([0x80 | op]) + (bytes([n]) if n < 126 else b"\x7e" + struct.pack(">H", n) if n < 65536 else b"\x7f" + struct.pack(">Q", n))
    wfile.write(cab + datos)
    wfile.flush()


def atender(handler, atraso=0.0, estado=None):
    """Atiende /ws en un BaseHTTPRequestHandler: espera 'atraso' s, contesta 101 y hace eco."""
    clave = handler.headers.get("Sec-WebSocket-Key", "")
    if estado is not None:
        estado["apreton"] = "esperando"
    time.sleep(atraso)
    acc = base64.b64encode(hashlib.sha1((clave + GUID).encode()).digest()).decode()
    handler.wfile.write(("HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n"
                         "Sec-WebSocket-Accept: %s\r\n\r\n" % acc).encode())
    handler.wfile.flush()
    if estado is not None:
        estado["apreton"] = "hecho"
    while True:
        t = _leer_trama(handler.rfile)
        if t is None:
            break
        op, datos = t
        if op == 8:
            _trama(handler.wfile, 8, datos[:2])
            break
        if op == 9:
            _trama(handler.wfile, 10, datos)
        elif op == 1:
            if estado is not None:
                estado["recibidas"] = estado.get("recibidas", 0) + 1
            _trama(handler.wfile, 1, b"eco:" + datos)
        elif op == 2:
            _trama(handler.wfile, 2, datos[::-1])
    handler.close_connection = True
