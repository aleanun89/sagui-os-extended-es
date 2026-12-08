#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Un servidor Matrix de mentira (D542) para probar Abubilla: solo los puntos de la API cliente-servidor que el
programa usa, con estado en memoria y ganchos para que la prueba haga llegar mensajes, imágenes, «escribiendo»,
recibos e invitaciones. Todos los datos son sintéticos (nada de conversaciones reales).

  login (m.login.password), .well-known, /versions, /sync (long polling con since), send, join, createRoom, leave,
  forget, typing, receipt, media (subida, descarga autenticada v1 y miniatura), logout.
"""
import http.server
import json
import os
import re
import secrets
import socket
import ssl
import struct
import threading
import time
import urllib.parse
import zlib

DOMINIO = "abubilla.test"
USUARIO, CLAVE = "ana", "Clave-De-Prueba-542"
YO = f"@{USUARIO}:{DOMINIO}"


def png_sintetico(w=96, h=64):
    """Un PNG pequeño de colores (sin dependencias)."""
    filas = b""
    for y in range(h):
        fila = b"\0"
        for x in range(w):
            fila += bytes((40 + x * 2 % 200, 120 + y * 2 % 120, 200 - (x + y) % 150))
        filas += fila

    def trozo(t, d):
        c = struct.pack(">I", len(d)) + t + d
        return c + struct.pack(">I", zlib.crc32(t + d) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + trozo(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
            trozo(b"IDAT", zlib.compress(filas)) + trozo(b"IEND", b""))


class Matrix:
    def __init__(self):
        self.cond = threading.Condition()
        self.seq = 0
        self.salas = {}
        self.dm = []
        self.tokens = set()
        self.pedidos = []          # (metodo, ruta, cuerpo_json_o_len)
        self.media = {}
        self.nombres = {YO: "Ana"}
        self.invitaciones = {}
        self.base_url = ""
        self.fallos_sync = 0
        self.ca_pem = b""
        self.pres = []           # (seq, usuario, estado, mensaje)
        self.mi_presencia = None
        self.tags = {}           # sala -> (seq, favorita)

    # ------------------------------------------------------------ estado
    def _ev(self, tipo, sender, content, state_key=None):
        self.seq += 1
        ev = {"type": tipo, "sender": sender, "content": content, "event_id": f"$ev{self.seq}:{DOMINIO}",
              "origin_server_ts": 1700000000000 + self.seq * 1000, "_seq": self.seq}
        if state_key is not None:
            ev["state_key"] = state_key
        return ev

    def sala(self, rid, nombre=None, cifrada=False, directa=False, con=("@beto:" + DOMINIO,)):
        with self.cond:
            s = {"id": rid, "nombre": nombre, "cifrada": cifrada, "eventos": [], "efim": [], "leido_seq": 0,
                 "miembros": list(con)}
            self.salas[rid] = s
            if directa:
                self.dm.append(rid)
            s["eventos"].append(self._ev("m.room.member", YO, {"membership": "join", "displayname": "Ana"}, YO))
            for u in con:
                s["eventos"].append(self._ev("m.room.member", u, {"membership": "join", "displayname": self.nombres.get(u, u.split(":")[0][1:].capitalize())}, u))
            if nombre:
                s["eventos"].append(self._ev("m.room.name", YO, {"name": nombre}, ""))
            if cifrada:
                s["eventos"].append(self._ev("m.room.encryption", YO, {"algorithm": "m.megolm.v1.aes-sha2"}, ""))
            self.cond.notify_all()
            return s

    def mensaje(self, rid, de, texto, **extra):
        with self.cond:
            c = {"msgtype": "m.text", "body": texto}
            c.update(extra)
            ev = self._ev("m.room.message", de, c)
            self.salas[rid]["eventos"].append(ev)
            self.cond.notify_all()
            return ev

    def cifrado(self, rid, de):
        with self.cond:
            ev = self._ev("m.room.encrypted", de, {"algorithm": "m.megolm.v1.aes-sha2", "ciphertext": "AwgA...", "session_id": "x"})
            self.salas[rid]["eventos"].append(ev)
            self.cond.notify_all()

    def adjunto(self, rid, de, nombre, datos, mime, tipo="m.file"):
        mid = secrets.token_hex(8)
        self.media[mid] = (datos, mime)
        return self.mensaje(rid, de, nombre, msgtype=tipo, url=f"mxc://{DOMINIO}/{mid}", filename=nombre,
                            info={"size": len(datos), "mimetype": mime})

    def escribiendo(self, rid, usuarios):
        with self.cond:
            self.seq += 1
            self.salas[rid]["efim"].append((self.seq, {"type": "m.typing", "content": {"user_ids": usuarios}}))
            self.cond.notify_all()

    def recibo(self, rid, usuario, evid):
        with self.cond:
            self.seq += 1
            self.salas[rid]["efim"].append((self.seq, {"type": "m.receipt", "content": {evid: {"m.read": {usuario: {"ts": 1}}}}}))
            self.cond.notify_all()

    def invitar(self, rid, nombre, de="@beto:" + DOMINIO):
        with self.cond:
            self.seq += 1
            self.invitaciones[rid] = (self.seq, nombre, de)
            self.cond.notify_all()

    def presencia_de(self, usuario, estado, msg=""):
        with self.cond:
            self.seq += 1
            self.pres.append((self.seq, usuario, estado, msg))
            self.cond.notify_all()

    def favorita(self, rid, si=True):
        with self.cond:
            self.seq += 1
            self.tags[rid] = (self.seq, si)
            self.cond.notify_all()

    def editar(self, rid, de, evid, nuevo):
        with self.cond:
            ev = self._ev("m.room.message", de, {"msgtype": "m.text", "body": "* " + nuevo, "m.new_content": {"msgtype": "m.text", "body": nuevo},
                                                 "m.relates_to": {"rel_type": "m.replace", "event_id": evid}})
            self.salas[rid]["eventos"].append(ev)
            self.cond.notify_all()

    # ------------------------------------------------------------ /sync
    def _no_leidos(self, s):
        return sum(1 for e in s["eventos"] if e["_seq"] > s["leido_seq"] and e["sender"] != YO and e["type"] in ("m.room.message", "m.room.encrypted"))

    def sync(self, desde, espera):
        fin = time.time() + espera
        with self.cond:
            while True:
                r = self._sync(desde)
                if r["_cambio"] or desde == 0 or time.time() >= fin:
                    del r["_cambio"]
                    return r
                self.cond.wait(timeout=max(0.05, min(0.5, fin - time.time())))

    def _sync(self, desde):
        join, invite, cambio = {}, {}, False
        for rid, s in self.salas.items():
            evs = [e for e in s["eventos"] if e["_seq"] > desde]
            efim = [e for q, e in s["efim"] if q > desde]
            nuevo_leido = s.get("leido_nuevo", 0) > desde
            tag = self.tags.get(rid)
            tag_nuevo = tag is not None and (tag[0] > desde or desde == 0)
            if desde and not (evs or efim or nuevo_leido or tag_nuevo):
                continue
            if desde == 0:
                evs = s["eventos"][-30:]
            cambio = True
            limpio = lambda e: {k: v for k, v in e.items() if k != "_seq"}
            sala = {"state": {"events": []}, "timeline": {"events": [limpio(e) for e in evs], "limited": False},
                    "ephemeral": {"events": efim}, "unread_notifications": {"notification_count": self._no_leidos(s), "highlight_count": 0}}
            if tag_nuevo and tag[1]:
                sala["account_data"] = {"events": [{"type": "m.tag", "content": {"tags": {"m.favourite": {"order": 0.5}}}}]}
            elif tag_nuevo:
                sala["account_data"] = {"events": [{"type": "m.tag", "content": {"tags": {}}}]}
            if desde == 0:
                sala["summary"] = {"m.heroes": [u for u in s["miembros"]], "m.joined_member_count": len(s["miembros"]) + 1}
            join[rid] = sala
        for rid, (q, nombre, de) in self.invitaciones.items():
            if q > desde:
                cambio = True
                invite[rid] = {"invite_state": {"events": [
                    {"type": "m.room.name", "content": {"name": nombre}, "state_key": "", "sender": de},
                    {"type": "m.room.member", "content": {"membership": "invite", "displayname": "Ana"}, "state_key": YO, "sender": de}]}}
        r = {"next_batch": f"s{self.seq}", "rooms": {"join": join, "invite": invite, "leave": {}}, "_cambio": cambio}
        pe = [{"type": "m.presence", "sender": u, "content": {"presence": e, "status_msg": m}} for q, u, e, m in self.pres if q > desde]
        if pe:
            r["presence"] = {"events": pe}
            r["_cambio"] = True
        if desde == 0 and self.dm:
            r["account_data"] = {"events": [{"type": "m.direct", "content": {"@beto:" + DOMINIO: self.dm}}]}
            r["_cambio"] = True
        return r

    # ------------------------------------------------------------ peticiones del cliente
    def enviar(self, rid, cuerpo):
        with self.cond:
            ev = self._ev("m.room.message", YO, cuerpo)
            self.salas[rid]["eventos"].append(ev)
            self.cond.notify_all()
            return ev["event_id"]


def crear_manejador(M):
    class H(http.server.BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, *a):
            pass

        def _json(self, cod, obj):
            d = json.dumps(obj).encode()
            self._bytes(cod, d, "application/json")

        def _bytes(self, cod, d, tipo):
            self.send_response(cod)
            self.send_header("Content-Type", tipo)
            self.send_header("Content-Length", str(len(d)))
            self.send_header("Connection", "close")
            self.end_headers()
            if self.command != "HEAD":
                self.wfile.write(d)
            self.close_connection = True

        def _auth(self):
            a = self.headers.get("Authorization", "")
            if a.startswith("Bearer ") and a[7:] in M.tokens:
                return True
            self._json(401, {"errcode": "M_UNKNOWN_TOKEN", "error": "Token desconocido"})
            return False

        def _cuerpo(self):
            n = int(self.headers.get("Content-Length", "0") or 0)
            return self.rfile.read(n) if n else b""

        def _tratar(self):
            u = urllib.parse.urlparse(self.path)
            ruta = urllib.parse.unquote(u.path)
            q = urllib.parse.parse_qs(u.query)
            raw = self._cuerpo()
            m = self.command
            try:
                js = json.loads(raw) if raw and self.headers.get("Content-Type", "").startswith("application/json") else None
            except ValueError:
                js = None
            M.pedidos.append((m, ruta, js if js is not None else len(raw), self.headers.get("Content-Type", "")))
            if ruta == "/ca.pem":
                return self._bytes(200, M.ca_pem, "text/plain")
            if ruta == "/.well-known/matrix/client":
                return self._json(200, {"m.homeserver": {"base_url": M.base_url}})
            if ruta == "/_matrix/client/versions":
                return self._json(200, {"versions": ["v1.1", "v1.5"]})
            if ruta == "/_matrix/client/v3/login" and m == "POST":
                i = (js or {}).get("identifier", {})
                if (js or {}).get("type") == "m.login.password" and i.get("user") == USUARIO and js.get("password") == CLAVE:
                    tk = "syt_abubilla_" + secrets.token_hex(16)
                    M.tokens.add(tk)
                    return self._json(200, {"access_token": tk, "user_id": YO, "device_id": "ABUBILLA" + secrets.token_hex(3).upper()})
                return self._json(403, {"errcode": "M_FORBIDDEN", "error": "Usuario o contraseña no válidos"})
            if not self._auth():
                return None
            if ruta == "/_matrix/client/v3/logout":
                M.tokens.discard(self.headers["Authorization"][7:])
                return self._json(200, {})
            if ruta == "/_matrix/client/v3/sync":
                if M.fallos_sync > 0:
                    M.fallos_sync -= 1
                    return self._json(500, {"errcode": "M_UNKNOWN", "error": "fallo de prueba"})
                since = q.get("since", [""])[0]
                desde = int(since[1:]) if since.startswith("s") and since[1:].isdigit() else 0
                espera = int(q.get("timeout", ["0"])[0]) / 1000.0
                return self._json(200, M.sync(desde, espera))
            g = re.match(r"^/_matrix/client/v3/rooms/([^/]+)/send/m\.room\.message/([^/]+)$", ruta)
            if g and m == "PUT":
                rid = g.group(1)
                if rid not in M.salas:
                    return self._json(404, {"errcode": "M_NOT_FOUND", "error": "Sala desconocida"})
                if M.salas[rid]["cifrada"]:
                    return self._json(403, {"errcode": "M_FORBIDDEN", "error": "la sala exige cifrado"})
                return self._json(200, {"event_id": M.enviar(rid, js)})
            g = re.match(r"^/_matrix/client/v3/presence/([^/]+)/status$", ruta)
            if g and m == "PUT":
                M.mi_presencia = (js or {}).get("presence"), (js or {}).get("status_msg", "")
                return self._json(200, {})
            g = re.match(r"^/_matrix/client/v3/user/([^/]+)/rooms/([^/]+)/tags/m\.favourite$", ruta)
            if g and m in ("PUT", "DELETE"):
                M.favorita(g.group(2), m == "PUT")
                return self._json(200, {})
            g = re.match(r"^/_matrix/client/v3/rooms/([^/]+)/typing/([^/]+)$", ruta)
            if g and m == "PUT":
                return self._json(200, {})
            g = re.match(r"^/_matrix/client/v3/rooms/([^/]+)/receipt/m\.read/([^/]+)$", ruta)
            if g and m == "POST":
                with M.cond:
                    s = M.salas.get(g.group(1))
                    if s:
                        s["leido_seq"] = M.seq
                        s["leido_nuevo"] = M.seq
                return self._json(200, {})
            g = re.match(r"^/_matrix/client/v3/join/(.+)$", ruta)
            if g and m == "POST":
                alias = g.group(1)
                with M.cond:
                    if alias in M.invitaciones or alias.startswith("#"):
                        rid = alias if alias.startswith("!") else "!" + secrets.token_hex(4) + ":" + DOMINIO
                        nombre = M.invitaciones.pop(alias, (0, alias.split(":")[0][1:].capitalize(), ""))[1]
                        M.sala(rid, nombre)
                        return self._json(200, {"room_id": rid})
                return self._json(404, {"errcode": "M_NOT_FOUND", "error": "Sala no encontrada"})
            if ruta == "/_matrix/client/v3/createRoom" and m == "POST":
                rid = "!" + secrets.token_hex(4) + ":" + DOMINIO
                M.sala(rid, (js or {}).get("name"), con=())
                return self._json(200, {"room_id": rid})
            g = re.match(r"^/_matrix/client/v3/rooms/([^/]+)/(leave|forget)$", ruta)
            if g and m == "POST":
                if g.group(2) == "leave":
                    with M.cond:
                        M.salas.pop(g.group(1), None)
                return self._json(200, {})
            if ruta == "/_matrix/media/v3/upload" and m == "POST":
                mid = secrets.token_hex(8)
                M.media[mid] = (raw, self.headers.get("Content-Type", "application/octet-stream"))
                M.ultima_subida = (mid, q.get("filename", [""])[0])
                return self._json(200, {"content_uri": f"mxc://{DOMINIO}/{mid}"})
            g = re.match(r"^/_matrix/client/v1/media/(download|thumbnail)/([^/]+)/([^/]+)$", ruta)
            if g and m == "GET":
                d = M.media.get(g.group(3))
                if not d:
                    return self._json(404, {"errcode": "M_NOT_FOUND", "error": "Sin fichero"})
                if g.group(1) == "thumbnail" and d[1].startswith("image/"):
                    return self._bytes(200, png_sintetico(48, 32), "image/png")
                return self._bytes(200, d[0], d[1])
            if ruta.startswith("/_matrix/media/v3/"):   # la ruta antigua: este servidor ya no la sirve
                return self._json(404, {"errcode": "M_UNRECOGNIZED", "error": "ruta antigua desactivada"})
            return self._json(404, {"errcode": "M_UNRECOGNIZED", "error": "ruta desconocida: " + ruta})

        do_GET = do_POST = do_PUT = do_DELETE = _tratar

    return H


class Servidor:
    def __init__(self, M, puerto, ctx=None):
        self.M, self.puerto, self.ctx, self.srv = M, puerto, ctx, None

    def ligar(self):
        http.server.ThreadingHTTPServer.allow_reuse_address = True
        http.server.ThreadingHTTPServer.daemon_threads = True
        self.srv = http.server.ThreadingHTTPServer(("0.0.0.0", self.puerto), crear_manejador(self.M))
        if self.ctx:
            self.srv.socket = self.ctx.wrap_socket(self.srv.socket, server_side=True)
        threading.Thread(target=self.srv.serve_forever, daemon=True).start()

    def desligar(self):
        if self.srv:
            self.srv.shutdown()
            self.srv.server_close()
            self.srv = None


def puerto_libre():
    s = socket.socket()
    s.bind(("0.0.0.0", 0))
    p = s.getsockname()[1]
    s.close()
    return p
