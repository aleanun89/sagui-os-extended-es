#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H526 - speedtest (D526): reescritura en C de speedtest-cli contra un servidor falso del anfitrión.

El servidor falso imita lo que usa speedtest-cli: speedtest-config.php, speedtest-servers-static.php,
latency.txt, random{N}x{N}.jpg y upload.php. Sin Internet. Criterio:
  - --version y --help;
  - --list ordena por distancia (101 antes que 102 antes que 103);
  - --simple da ping, bajada y subida mayores que cero;
  - --json: servidor elegido por latencia (101; el 102 y el 103 son más lentos), bytes recibidos exactos (10 ficheros de
    500000 bytes), bytes enviados > 0, velocidad coherente con los bytes y el tiempo, cliente y fecha;
  - descarga con varias conexiones a la vez (el servidor ve >= 2 simultáneas) y con --single solo 1;
  - --server 102, --exclude 101, --no-download, --no-upload, --bytes, --csv y --csv-header;
  - el servidor recibe cuerpos de subida que empiezan por «content1=».
"""
import http.server
import json
import os
import re
import socket
import sys
import threading
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar  # noqa: E402

TAM_JPG = 500000
DESCARGAS = 10


class Estado:
    def __init__(self):
        self.lock = threading.Lock()
        self.activas = 0
        self.max_activas = 0
        self.subido = 0
        self.subidas = 0
        self.cuerpos_ok = 0
        self.sirvio_jpg = 0

    def reiniciar_max(self):
        with self.lock:
            self.max_activas = 0
            self.subido = 0
            self.subidas = 0
            self.cuerpos_ok = 0
            self.sirvio_jpg = 0


EST = Estado()
PUERTO = 0

CONFIG = """<?xml version="1.0" encoding="UTF-8"?>
<settings>
<client ip="203.0.113.7" lat="40.4168" lon="-3.7038" isp="Proveedor Falso" isprating="3.7" rating="0" ispdlavg="0" ispulavg="0" loggedin="0" country="ES" />
<server-config threadcount="2" ignoreids="999,998" notonmap="" forcepingid="" preferredserverid=""/>
<download testlength="8" initialtest="250K" mintestsize="250K" threadsperurl="1"/>
<upload testlength="4" ratio="6" initialtest="0" mintestsize="32K" threads="2" maxchunkcount="4" threads_max="2"/>
<times dl1="5000000" dl2="35000000" dl3="800000000" ul1="1000000" ul2="8000000" ul3="125000000"/>
</settings>
"""


def servidores_xml():
    s = '<?xml version="1.0" encoding="UTF-8"?>\n<settings>\n<servers>\n'
    # (id, lat, lon, ruta, nombre, sponsor)
    for i, lat, lon, ruta, nombre, sponsor in [
        (103, "52.5200", "13.4050", "lejos", "Berlín", "Lejos &amp; Cía"),
        (101, "40.5000", "-3.6000", "cerca", "Madrid", "Cerca SA"),
        (102, "41.3874", "2.1686", "lento", "Barcelona", "Lento SL"),
        (999, "40.4000", "-3.7000", "ignorado", "Ignorado", "Ignorado"),
    ]:
        s += ('<server url="http://10.0.2.2:%d/%s/upload.php" lat="%s" lon="%s" name="%s" country="Spain" cc="ES" '
              'sponsor="%s" id="%d" host="10.0.2.2:%d"/>\n' % (PUERTO, ruta, lat, lon, nombre, sponsor, i, PUERTO))
    return s + "</servers>\n</settings>\n"


class Tratador(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *a):
        pass

    def responder(self, cuerpo, tipo="text/plain", codigo=200):
        if isinstance(cuerpo, str):
            cuerpo = cuerpo.encode("utf-8")
        self.send_response(codigo)
        self.send_header("Content-Type", tipo)
        self.send_header("Content-Length", str(len(cuerpo)))
        self.send_header("Connection", "close")
        self.end_headers()
        self.wfile.write(cuerpo)

    def do_GET(self):
        ruta = self.path.split("?")[0]
        if ruta == "/speedtest-config.php":
            return self.responder(CONFIG, "text/xml")
        if ruta == "/speedtest-servers-static.php":
            return self.responder(servidores_xml(), "text/xml")
        m = re.match(r"^/(\w+)/latency\.txt$", ruta)
        if m:
            if m.group(1) == "lento":
                time.sleep(0.4)
            elif m.group(1) == "lejos":
                time.sleep(0.15)
            return self.responder("test=test\n")
        if re.match(r"^/\w+/random\d+x\d+\.jpg$", ruta):
            with EST.lock:
                EST.activas += 1
                EST.max_activas = max(EST.max_activas, EST.activas)
            try:
                time.sleep(0.3)   # para que las conexiones coincidan en el tiempo
                with EST.lock:
                    EST.sirvio_jpg += 1
                self.responder(b"\xff" * TAM_JPG, "image/jpeg")
            finally:
                with EST.lock:
                    EST.activas -= 1
            return
        self.responder("no existe", codigo=404)

    def do_POST(self):
        n = int(self.headers.get("Content-Length") or 0)
        datos = b""
        try:
            while len(datos) < n:
                b = self.rfile.read(min(65536, n - len(datos)))
                if not b:
                    break
                datos += b
        except OSError:
            pass
        with EST.lock:
            EST.subido += len(datos)
            EST.subidas += 1
            if datos.startswith(b"content1=") or not datos:
                EST.cuerpos_ok += 1
        try:
            self.responder("size=%d" % len(datos))
        except OSError:
            pass


def num(texto):
    return float(texto)


def json_de(salida):
    """El JSON de --json en la salida de la consola (sin saltos de línea de pantalla)."""
    plano = salida.replace("\r", "").replace("\n", "")
    m = re.search(r'\{"download".*?"client": \{[^}]*\}\}', plano)
    if not m:
        return None
    return json.loads(m.group(0))


def main():
    global PUERTO
    srv = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Tratador)
    srv.daemon_threads = True
    PUERTO = srv.server_address[1]
    threading.Thread(target=srv.serve_forever, daemon=True).start()
    base = f"--base http://10.0.2.2:{PUERTO}"

    with Maquina("h526", "ide") as m:
        m.esperar_serial("sagui:/$", 120)

        out = m.comando("speedtest --version")
        verificar("speedtest-cli 2.1.4b1" in out, "--version")
        out = m.comando("speedtest --help")
        verificar("--no-download" in out and "--secure" in out and "--server ID" in out, "--help lista las opciones")
        out = m.comando("speedtest --bogus")
        verificar("opción no válida" in out, "una opción desconocida da error")

        out = m.comando(f"speedtest --list {base}", tempo=60)
        ids = re.findall(r"^\s*(\d+)\) ", out, re.M)
        verificar(ids == ["101", "102", "103"], f"--list ordena por distancia y salta los ignorados ({ids}) {out[-400:]!r}")
        verificar("Cerca SA (Madrid, Spain)" in out and "Lejos & C" in out,
                  "--list muestra patrocinador, ciudad y país (con entidades XML decodificadas)")
        km = re.search(r"101\) .*\[(\d+)\.(\d\d) km\]", out)
        verificar(km and 10 <= int(km.group(1)) <= 20, f"distancia a Madrid-cerca coherente (~12 km): {km and km.group(0)}")
        km2 = re.search(r"102\) .*\[(\d+)\.(\d\d) km\]", out)
        verificar(km2 and 450 <= int(km2.group(1)) <= 560, f"distancia a Barcelona coherente (~505 km): {km2 and km2.group(0)}")

        # --- prueba completa con --simple ---
        EST.reiniciar_max()
        out = m.comando(f"speedtest --simple {base}", tempo=120)
        ping = re.search(r"Ping: (\d+\.\d+) ms", out)
        baj = re.search(r"Bajada: (\d+\.\d\d) Mbit/s", out)
        sub = re.search(r"Subida: (\d+\.\d\d) Mbit/s", out)
        verificar(ping and baj and sub, f"--simple da ping, bajada y subida ({out[-160:]!r})")
        verificar(num(baj.group(1)) > 0 and num(sub.group(1)) > 0, f"velocidades > 0 (baja {baj.group(1)}, sube {sub.group(1)} Mbit/s)")
        verificar(EST.max_activas >= 2, f"la bajada usa varias conexiones a la vez (el servidor vio {EST.max_activas})")
        verificar(EST.subidas >= 2 and EST.cuerpos_ok >= 1 and EST.subido > 0,
                  f"la subida llegó al servidor ({EST.subidas} POST, {EST.subido} bytes, cuerpos «content1=» {EST.cuerpos_ok})")

        # --- --json ---
        EST.reiniciar_max()
        out = m.comando(f"speedtest --json {base}", tempo=120)
        j = json_de(out)
        verificar(j is not None, f"--json produce un JSON válido ({out[-200:]!r})")
        if j:
            verificar(j["server"]["id"] == "101", f"mejor servidor por latencia: el 101, no los lentos 102/103 ({j['server']['id']})")
            verificar(j["bytes_received"] == DESCARGAS * TAM_JPG, f"bytes recibidos exactos ({j['bytes_received']})")
            verificar(j["bytes_sent"] > 0 and j["upload"] > 0 and j["download"] > 0, "bytes enviados y velocidades > 0")
            seg = j["bytes_received"] * 8 / j["download"]
            verificar(0.3 <= seg <= 10, f"la velocidad de bajada cuadra con bytes y tiempo ({seg:.2f} s)")
            verificar(j["client"]["ip"] == "203.0.113.7" and j["client"]["isp"] == "Proveedor Falso", "cliente de la configuración")
            verificar(re.match(r"^\d{4}-\d\d-\d\dT\d\d:\d\d:\d\d\.\d+Z$", j["timestamp"]) and j["timestamp"] >= "2026", "marca de tiempo ISO")
            verificar(0 <= j["ping"] < 400, f"ping coherente con el servidor cercano ({j['ping']} ms)")
            verificar(j["share"] is None and j["server"]["name"] == "Madrid", "share nulo y nombre del servidor")
        mx_multi = EST.max_activas

        # --- una sola conexión ---
        EST.reiniciar_max()
        out = m.comando(f"speedtest --json --single --no-upload {base}", tempo=120)
        j = json_de(out)
        verificar(j is not None and j["upload"] == 0, "--single --no-upload: JSON con subida 0")
        verificar(EST.max_activas == 1 and mx_multi >= 2, f"--single usa una sola conexión (1) frente a varias ({mx_multi})")
        verificar(j is not None and j["bytes_received"] == DESCARGAS * TAM_JPG, "--single descarga lo mismo")

        # --- --server, --exclude, --no-download ---
        out = m.comando(f"speedtest --json --no-upload --server 102 {base}", tempo=120)
        j = json_de(out)
        verificar(j is not None and j["server"]["id"] == "102", "--server 102 elige ese servidor aunque sea más lento")
        out = m.comando(f"speedtest --json --no-upload --exclude 101 {base}", tempo=120)
        j = json_de(out)
        verificar(j is not None and j["server"]["id"] in ("102", "103"), "--exclude 101 lo descarta")
        out = m.comando(f"speedtest --json --no-download --server 101 {base}", tempo=120)
        j = json_de(out)
        verificar(j is not None and j["download"] == 0 and j["upload"] > 0, "--no-download: sin bajada y con subida")
        out = m.comando(f"speedtest --server 555 {base}", tempo=60)
        verificar("ERROR" in out and "ningún servidor" in out, "un --server inexistente da error")
        out = m.comando("speedtest --no-download --no-upload")
        verificar("ERROR" in out, "--no-download con --no-upload es un error")

        # --- --bytes, --csv ---
        out = m.comando(f"speedtest --simple --bytes --no-upload {base}", tempo=120)
        verificar(re.search(r"Bajada: \d+\.\d\d Mbyte/s", out) is not None, "--bytes muestra Mbyte/s")
        out = m.comando(f"speedtest --csv --no-upload --csv-delimiter ';' {base}", tempo=120)
        fila = re.search(r"^101;Cerca SA;Madrid;(\S+Z);(\d+\.\d\d);([\d.]+);([1-9]\d+);\d+;;203\.0\.113\.7", out.replace("\r", ""), re.M)
        verificar(fila is not None, f"--csv: fila con servidor, ping, bajada e IP ({out[-160:]!r})")
        out = m.comando("speedtest --csv-header")
        verificar("Server ID,Sponsor,Server Name,Timestamp,Distance,Ping,Download,Upload,Share,IP Address" in out, "--csv-header")
    srv.shutdown()
    print("H526 OK")


if __name__ == "__main__":
    main()
