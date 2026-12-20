#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Servidor HTTP/2 mínimo para las pruebas (D676), sin bibliotecas de fuera.

TLS con el módulo ssl de Python y ALPN («h2» y «http/1.1», o solo «http/1.1»). HTTP/2 propio
(RFC 9113): preámbulo, SETTINGS, HEADERS/CONTINUATION, DATA con control de flujo, WINDOW_UPDATE,
RST_STREAM, PING, GOAWAY. HPACK propio (RFC 7541) con tabla dinámica y Huffman; el código de
Huffman se lee de userland/libtls/hpack_huffman.h (los vectores del RFC lo comprueban en la prueba,
y curl, que usa nghttp2, comprueba este servidor).

Las rutas las decide una función: ruta(metodo, camino, cabeceras, cuerpo) -> Respuesta. Cada flujo
se contesta en su hilo (con su retardo), así que varias respuestas van a la vez por la conexión.
Las respuestas pueden pedir trucos para probar la robustez del cliente (ver Respuesta.truco).

Uso suelto (para mirarlo con curl): python3 tests/h2_servidor.py cert.pem [puerto]
"""
import os
import re
import select
import socket
import ssl
import struct
import sys
import threading
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# ------------------------------------------------------------------ HPACK

ESTATICA = [None,
            (":authority", ""), (":method", "GET"), (":method", "POST"), (":path", "/"), (":path", "/index.html"),
            (":scheme", "http"), (":scheme", "https"), (":status", "200"), (":status", "204"), (":status", "206"),
            (":status", "304"), (":status", "400"), (":status", "404"), (":status", "500"), ("accept-charset", ""),
            ("accept-encoding", "gzip, deflate"), ("accept-language", ""), ("accept-ranges", ""), ("accept", ""),
            ("access-control-allow-origin", ""), ("age", ""), ("allow", ""), ("authorization", ""),
            ("cache-control", ""), ("content-disposition", ""), ("content-encoding", ""), ("content-language", ""),
            ("content-length", ""), ("content-location", ""), ("content-range", ""), ("content-type", ""),
            ("cookie", ""), ("date", ""), ("etag", ""), ("expect", ""), ("expires", ""), ("from", ""),
            ("host", ""), ("if-match", ""), ("if-modified-since", ""), ("if-none-match", ""), ("if-range", ""),
            ("if-unmodified-since", ""), ("last-modified", ""), ("link", ""), ("location", ""), ("max-forwards", ""),
            ("proxy-authenticate", ""), ("proxy-authorization", ""), ("range", ""), ("referer", ""), ("refresh", ""),
            ("retry-after", ""), ("server", ""), ("set-cookie", ""), ("strict-transport-security", ""),
            ("transfer-encoding", ""), ("user-agent", ""), ("vary", ""), ("via", ""), ("www-authenticate", "")]


def ler_huffman():
    t = open(os.path.join(RAIZ, "userland", "libtls", "hpack_huffman.h"), encoding="utf-8").read()
    t = t[t.index("hpack_huff[257]"):t.index("};")]
    codigos = [(int(c, 16), int(b)) for c, b in re.findall(r"\{ 0x([0-9a-f]+)u,\s*(\d+) \}", t)]
    assert len(codigos) == 257
    return codigos


HUFF = ler_huffman()
HUFF_DEC = {(b, c): s for s, (c, b) in enumerate(HUFF)}


def huff_cod(dados):
    acc, bits, out = 0, 0, bytearray()
    for x in dados:
        c, b = HUFF[x]
        acc = acc << b | c
        bits += b
        while bits >= 8:
            bits -= 8
            out.append((acc >> bits) & 0xFF)
    if bits:
        out.append(((acc << (8 - bits)) | (0xFF >> bits)) & 0xFF)
    return bytes(out)


def huff_dec(dados):
    out, cod, bits = bytearray(), 0, 0
    for x in dados:
        for i in range(7, -1, -1):
            cod = cod << 1 | (x >> i) & 1
            bits += 1
            s = HUFF_DEC.get((bits, cod))
            if s is not None:
                if s == 256:
                    raise ValueError("EOS")
                out.append(s)
                cod, bits = 0, 0
            elif bits > 30:
                raise ValueError("huffman")
    if bits > 7 or cod != (1 << bits) - 1:
        raise ValueError("relleno")
    return bytes(out)


def int_cod(v, prefixo, primeiro=0):
    lim = (1 << prefixo) - 1
    if v < lim:
        return bytes([primeiro | v])
    out = bytearray([primeiro | lim])
    v -= lim
    while v >= 128:
        out.append(v % 128 + 128)
        v //= 128
    out.append(v)
    return bytes(out)


def int_dec(b, i, prefixo):
    lim = (1 << prefixo) - 1
    v = b[i] & lim
    i += 1
    if v < lim:
        return v, i
    m = 0
    while True:
        x = b[i]
        i += 1
        v += (x & 127) << m
        m += 7
        if not x & 128:
            return v, i


class Tabela:
    def __init__(self, maximo=4096):
        self.ent = []      # la más nueva primero
        self.maximo = maximo

    def tam(self):
        return sum(len(n) + len(v) + 32 for n, v in self.ent)

    def ajustar(self):
        while self.ent and self.tam() > self.maximo:
            self.ent.pop()

    def juntar(self, n, v):
        self.ent.insert(0, (n, v))
        self.ajustar()

    def ler(self, i):
        if i <= 61:
            return ESTATICA[i]
        return self.ent[i - 62]


def cadeia_dec(b, i):
    huff = b[i] & 0x80
    n, i = int_dec(b, i, 7)
    s = bytes(b[i:i + n])
    return (huff_dec(s) if huff else s).decode("latin-1"), i + n


def cadeia_cod(s, huff=True):
    d = s.encode("latin-1")
    if huff:
        h = huff_cod(d)
        return int_cod(len(h), 7, 0x80) + h
    return int_cod(len(d), 7) + d


def hpack_dec(tab, b):
    i, out = 0, []
    while i < len(b):
        x = b[i]
        if x & 0x80:
            idx, i = int_dec(b, i, 7)
            out.append(tab.ler(idx))
        elif x & 0xE0 == 0x20:
            m, i = int_dec(b, i, 5)
            tab.maximo = m
            tab.ajustar()
        else:
            indexar = x & 0xC0 == 0x40
            idx, i = int_dec(b, i, 6 if indexar else 4)
            if idx:
                n = tab.ler(idx)[0]
            else:
                n, i = cadeia_dec(b, i)
            v, i = cadeia_dec(b, i)
            if indexar:
                tab.juntar(n, v)
            out.append((n, v))
    return out


def hpack_cod(tab, cabs, indexar=True):
    """Codifica con la tabla dinámica (para que el cliente tenga que llevarla)."""
    out = bytearray()
    for n, v in cabs:
        tudo = [i for i in range(1, 62) if ESTATICA[i] == (n, v)]
        din = [62 + k for k, e in enumerate(tab.ent) if e == (n, v)]
        if tudo or din:
            out += int_cod((tudo or din)[0], 7, 0x80)
            continue
        nome = [i for i in range(1, 62) if ESTATICA[i][0] == n]
        if indexar and len(n) + len(v) + 32 <= tab.maximo:
            out += int_cod(nome[0] if nome else 0, 6, 0x40)
            if not nome:
                out += cadeia_cod(n)
            out += cadeia_cod(v, huff=len(v) % 2 == 0)   # mitad con Huffman, mitad sin
            tab.juntar(n, v)
        else:
            out += int_cod(nome[0] if nome else 0, 4, 0x00)
            if not nome:
                out += cadeia_cod(n)
            out += cadeia_cod(v)
    return bytes(out)


# ------------------------------------------------------------------ servidor

DATA, HEADERS, PRIORITY, RST, SETTINGS, PUSH, PING, GOAWAY, WINDOW, CONT = range(10)


class Respuesta:
    def __init__(self, status=200, cabs=None, corpo=b"", retardo=0.0, truco=None):
        self.status = status
        self.cabs = cabs or []
        self.corpo = corpo
        self.retardo = retardo
        # trucos: "goaway" (GOAWAY NO_ERROR sin procesar este flujo y cierre), "rst_recusado",
        # "maiusculas" (cabecera mal formada), "protocolo" (DATA en el flujo 0), "relleno",
        # "trailers", "103", "ping", "continuation", "tabla0" (actualización de tamaño de tabla a 0 y luego 4096)
        self.truco = truco


class Estat:
    def __init__(self):
        self.lock = threading.Lock()
        self.conexoes = {"h2": 0, "http/1.1": 0}
        self.ativos = 0
        self.max_ativos = 0
        self.pedidos = []     # (proto, metodo, camino)
        self.ping_ack = 0
        self.goaway_cliente = []
        self.rst_cliente = 0


class ConexaoH2:
    def __init__(self, srv, s):
        self.srv, self.s = srv, s
        self.wlock = threading.Lock()
        self.cond = threading.Condition(self.wlock)
        self.tab_dec = Tabela()
        self.tab_cod = Tabela()
        self.jan_con = 65535
        self.jan_ini = 65535
        self.jan = {}
        self.max_quadro = 16384
        self.vivo = True
        self.ult_proc = 0
        self.buf = bytearray()

    def enviar(self, tipo, flags, sid, dados=b""):
        q = struct.pack(">I", len(dados))[1:] + bytes([tipo, flags]) + struct.pack(">I", sid) + dados
        self.s.sendall(q)

    def ler_exato(self, n):
        # Un SSLSocket de Python no admite recv y sendall a la vez desde hilos distintos (OpenSSL no es
        # reentrante por conexión): toda la E/S va bajo wlock y solo se lee cuando hay algo (select).
        while len(self.buf) < n:
            if not self.vivo:
                raise EOFError
            if not self.s.pending():
                r, _, _ = select.select([self.s], [], [], 0.2)
                if not r:
                    continue
            with self.wlock:
                try:
                    x = self.s.recv(65536)
                except (socket.timeout, ssl.SSLWantReadError):
                    continue
            if not x:
                raise EOFError
            self.buf += x
        d = bytes(self.buf[:n])
        del self.buf[:n]
        return d

    def correr(self):
        try:
            pre = self.ler_exato(24)
            if pre != b"PRI * HTTP/2.0\r\n\r\nSM\r\n\r\n":
                return
            with self.wlock:
                # MAX_FRAME_SIZE de serie; ventana de serie
                self.enviar(SETTINGS, 0, 0, struct.pack(">HI", 3, self.srv.max_fluxos))
            bloco, bloco_sid, bloco_fim = b"", 0, False
            while self.vivo:
                h = self.ler_exato(9)
                n = int.from_bytes(h[:3], "big")
                tipo, flags, sid = h[3], h[4], int.from_bytes(h[5:9], "big") & 0x7FFFFFFF
                d = self.ler_exato(n)
                if tipo == SETTINGS:
                    if not flags & 1:
                        for i in range(0, len(d), 6):
                            k, v = struct.unpack(">HI", d[i:i + 6])
                            if k == 4:
                                with self.wlock:
                                    delta = v - self.jan_ini
                                    self.jan_ini = v
                                    for x in self.jan:
                                        self.jan[x] += delta
                                    self.cond.notify_all()
                            if k == 2 and v != 0:
                                print("h2_servidor: el cliente no desactivó el push", file=sys.stderr)
                        with self.wlock:
                            self.enviar(SETTINGS, 1, 0)
                elif tipo == WINDOW:
                    inc = struct.unpack(">I", d)[0] & 0x7FFFFFFF
                    with self.wlock:
                        if sid == 0:
                            self.jan_con += inc
                        elif sid in self.jan:
                            self.jan[sid] += inc
                        self.cond.notify_all()
                elif tipo == PING:
                    if flags & 1:
                        with self.srv.est.lock:
                            self.srv.est.ping_ack += 1
                    else:
                        with self.wlock:
                            self.enviar(PING, 1, 0, d)
                elif tipo == GOAWAY:
                    with self.srv.est.lock:
                        self.srv.est.goaway_cliente.append(struct.unpack(">I", d[4:8])[0])
                    self.vivo = False
                elif tipo == RST:
                    with self.srv.est.lock:
                        self.srv.est.rst_cliente += 1
                    with self.wlock:
                        self.jan.pop(sid, None)
                        self.cond.notify_all()
                elif tipo in (HEADERS, CONT):
                    if tipo == HEADERS:
                        i, f = 0, len(d)
                        if flags & 8:
                            i, f = 1, len(d) - d[0]
                        if flags & 0x20:
                            i += 5
                        bloco, bloco_sid, bloco_fim = d[i:f], sid, bool(flags & 1)
                    else:
                        bloco += d
                    if flags & 4:
                        cabs = hpack_dec(self.tab_dec, bloco)
                        self.pedido(bloco_sid, cabs, bloco_fim)
                elif tipo == DATA:
                    i, f = 0, len(d)
                    if flags & 8:
                        i, f = 1, len(d) - d[0]
                    st = self.srv.corpos.setdefault((id(self), sid), bytearray())
                    st += d[i:f]
                    if n:
                        with self.wlock:
                            self.enviar(WINDOW, 0, 0, struct.pack(">I", n))
                            self.enviar(WINDOW, 0, sid, struct.pack(">I", n))
                    if flags & 1:
                        ev = self.srv.esperando_corpo.pop((id(self), sid), None)
                        if ev:
                            ev.set()
        except (EOFError, OSError, ssl.SSLError) as e:
            if os.environ.get("H2_DEPURAR"):
                print("h2_servidor: conexión terminada:", repr(e), file=sys.stderr)
        finally:
            self.vivo = False
            with self.wlock:
                self.cond.notify_all()
            try:
                self.s.close()
            except OSError:
                pass

    def pedido(self, sid, cabs, fim):
        d = dict(cabs)
        metodo, camino = d.get(":method"), d.get(":path")
        with self.srv.est.lock:
            self.srv.est.pedidos.append(("h2", metodo, camino))
        with self.wlock:
            self.jan[sid] = self.jan_ini
        ev = None
        if not fim:
            ev = threading.Event()
            self.srv.esperando_corpo[(id(self), sid)] = ev
        threading.Thread(target=self.responder, args=(sid, metodo, camino, cabs, ev), daemon=True).start()

    def responder(self, sid, metodo, camino, cabs, ev):
        est = self.srv.est
        with est.lock:
            est.ativos += 1
            est.max_ativos = max(est.max_ativos, est.ativos)
        try:
            corpo_ped = b""
            if ev:
                ev.wait(10)
                corpo_ped = bytes(self.srv.corpos.pop((id(self), sid), b""))
            r = self.srv.ruta(metodo, camino, cabs, corpo_ped, "h2")
            if r.retardo:
                time.sleep(r.retardo)
            if not self.vivo:
                return
            t = r.truco
            if t == "goaway":
                with self.wlock:
                    self.enviar(GOAWAY, 0, 0, struct.pack(">II", max(0, sid - 2), 0))
                time.sleep(0.2)
                self.vivo = False
                self.s.shutdown(socket.SHUT_RDWR)
                return
            if t == "rst_recusado":
                with self.wlock:
                    self.enviar(RST, 0, sid, struct.pack(">I", 7))
                return
            if t == "protocolo":
                with self.wlock:
                    self.enviar(DATA, 0, 0, b"x")
                return
            if t == "ping":
                with self.wlock:
                    self.enviar(PING, 0, 0, b"saguipng")
            cabs_r = [(":status", str(r.status))] + [(k.lower(), v) for k, v in r.cabs]
            if r.corpo and not any(k == "content-length" for k, _ in cabs_r) and t != "sin_longitud":
                cabs_r.append(("content-length", str(len(r.corpo))))
            if t == "maiusculas":
                cabs_r.append(("X-Mayusculas", "mal"))
            with self.wlock:
                if t == "103":
                    self.enviar(HEADERS, 4, sid, hpack_cod(self.tab_cod, [(":status", "103"), ("link", "</a.css>; rel=preload")]))
                if t == "tabla0":   # la tabla a 0 (se vacía) y otra vez a 4096, al principio del bloque
                    self.tab_cod = Tabela()
                    bloco = int_cod(0, 5, 0x20) + int_cod(4096, 5, 0x20) + hpack_cod(self.tab_cod, cabs_r)
                else:
                    bloco = hpack_cod(self.tab_cod, cabs_r)
                fim_cab = 1 if not r.corpo and t != "trailers" else 0
                if t == "continuation" or len(bloco) > self.max_quadro:
                    partes = [bloco[i:i + 1000] for i in range(0, len(bloco), 1000)]
                    self.enviar(HEADERS, fim_cab, sid, partes[0])
                    for k, p in enumerate(partes[1:]):
                        self.enviar(CONT, 4 if k == len(partes) - 2 else 0, sid, p)
                    if len(partes) == 1:
                        self.enviar(CONT, 4, sid, b"")
                elif t == "relleno":
                    self.enviar(HEADERS, 4 | 8 | fim_cab, sid, bytes([7]) + bloco + b"\0" * 7)
                else:
                    self.enviar(HEADERS, 4 | fim_cab, sid, bloco)
            pos = 0
            corpo = r.corpo
            while pos < len(corpo):
                with self.wlock:
                    while self.vivo and sid in self.jan and min(self.jan_con, self.jan[sid]) <= 0:
                        self.cond.wait(1)
                    if not self.vivo or sid not in self.jan:
                        return
                    k = min(self.jan_con, self.jan[sid], self.max_quadro - (9 if t == "relleno" else 0), len(corpo) - pos, 16000)
                    ult = pos + k == len(corpo) and t != "trailers"
                    if t == "relleno":
                        self.enviar(DATA, (1 if ult else 0) | 8, sid, bytes([8]) + corpo[pos:pos + k] + b"\0" * 8)
                        gasto = k + 9
                    else:
                        self.enviar(DATA, 1 if ult else 0, sid, corpo[pos:pos + k])
                        gasto = k
                    self.jan_con -= gasto
                    self.jan[sid] -= gasto
                    pos += k
                if self.srv.ritmo:
                    time.sleep(self.srv.ritmo)
            with self.wlock:
                if t == "trailers":
                    self.enviar(HEADERS, 4 | 1, sid, hpack_cod(self.tab_cod, [("x-suma", "ok")]))
                self.jan.pop(sid, None)
        except OSError:
            pass
        finally:
            with est.lock:
                est.ativos -= 1


class Servidor:
    def __init__(self, certfile, ruta, alpn=("h2", "http/1.1"), max_fluxos=100, ritmo=0.0):
        self.ruta = ruta
        self.alpn = list(alpn)
        self.max_fluxos = max_fluxos
        self.ritmo = ritmo
        self.est = Estat()
        self.corpos = {}
        self.esperando_corpo = {}
        self.ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        self.ctx.load_cert_chain(certfile)
        self.ctx.set_alpn_protocols(self.alpn)
        self.sock = socket.socket()
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("0.0.0.0", 0))
        self.sock.listen(64)
        self.porta = self.sock.getsockname()[1]
        threading.Thread(target=self.aceitar, daemon=True).start()

    def aceitar(self):
        while True:
            try:
                c, _ = self.sock.accept()
            except OSError:
                return
            threading.Thread(target=self.atender, args=(c,), daemon=True).start()

    def atender(self, c):
        try:
            c.settimeout(60)
            s = self.ctx.wrap_socket(c, server_side=True)
        except (ssl.SSLError, OSError):
            c.close()
            return
        proto = s.selected_alpn_protocol() or "http/1.1"
        with self.est.lock:
            self.est.conexoes[proto] = self.est.conexoes.get(proto, 0) + 1
        if proto == "h2":
            ConexaoH2(self, s).correr()
        else:
            self.http1(s)

    def http1(self, s):
        """HTTP/1.1 sencillo: una petición por conexión (el Cipó manda Connection: close)."""
        est = self.est
        try:
            dados = b""
            while b"\r\n\r\n" not in dados:
                x = s.recv(65536)
                if not x:
                    return
                dados += x
            cab, resto = dados.split(b"\r\n\r\n", 1)
            linhas = cab.decode("latin-1").split("\r\n")
            metodo, camino, _ = linhas[0].split(" ", 2)
            cabs = []
            for l in linhas[1:]:
                k, v = l.split(":", 1)
                cabs.append((k.strip().lower(), v.strip()))
            n = int(dict(cabs).get("content-length", "0"))
            while len(resto) < n:
                x = s.recv(65536)
                if not x:
                    break
                resto += x
            with est.lock:
                est.pedidos.append(("http/1.1", metodo, camino))
                est.ativos += 1
                est.max_ativos = max(est.max_ativos, est.ativos)
            try:
                r = self.ruta(metodo, camino, cabs, resto[:n], "http/1.1")
                if r.retardo:
                    time.sleep(r.retardo)
                motivo = {200: "OK", 302: "Found", 404: "Not Found"}.get(r.status, "X")
                out = f"HTTP/1.1 {r.status} {motivo}\r\n"
                for k, v in r.cabs:
                    out += f"{k}: {v}\r\n"
                out += f"Content-Length: {len(r.corpo)}\r\nConnection: close\r\n\r\n"
                s.sendall(out.encode("latin-1") + r.corpo)
            finally:
                with est.lock:
                    est.ativos -= 1
        except (OSError, ValueError, ssl.SSLError):
            pass
        finally:
            try:
                s.close()
            except OSError:
                pass


if __name__ == "__main__":
    def ruta(m, c, cabs, corpo, proto):
        return Respuesta(200, [("content-type", "text/plain")], f"hola {proto} {m} {c}\n".encode())
    srv = Servidor(sys.argv[1], ruta)
    print("puerto", srv.porta, flush=True)
    time.sleep(3600)
