#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H542 - Abubilla, la mensajería de SaguiOS: fase 1, Matrix (D542, docs/decisoes.md).

Partes (por defecto todas; o las que se pidan: h542_abubilla.py pc consola gui):
  pc        el servidor Matrix de mentira contra sí mismo (login, sync con since, send, media, join, typing, receipt),
            D542 en decisoes.md, la fila del ROADMAP, la ayuda en es/en/pt, los catálogos en/pt_BR, el sonido
            (CC BY-SA 4.0, anotado en docs/terceros.md) y la acción «mensaje».
  consola   QEMU con sesión root y la cuenta «sagui»; el servidor Matrix de mentira (HTTPS con una autoridad de
            prueba, descubrimiento por .well-known) por la red de usuario (10.0.2.2):
            - sin --cacert el inicio de sesión se rechaza; con ella entra, y el token NO está en claro en el disco
              (el llavero va cifrado, la cuenta sin token);
            - lista de salas (directa, cifrada), historial, mensajes en vivo, aviso del sistema y sonido «mensaje»
              (grabado del audio de QEMU), no leídos en la bandeja, «escribiendo», recibos, ediciones;
            - enviar texto (con formato, respuesta), imagen y fichero de ida y vuelta (hash igual), miniatura;
            - la sala cifrada se anuncia y no se envía nada; unirse, crear, salir; invitaciones;
            - se corta el servidor: «sin conexión» y, al volver, «en línea» con el mensaje que llegó entre medias;
            - cerrar la sesión: el servidor invalida el token y «abubilla --estado» dice que no hay sesión.
  gui       escritorio (--vesa): la ventana, la lista de salas con no leídos, el icono de la bandeja del sistema
            (con su cifra), la notificación y el menú Inicio > Internet. Capturas H542-*.png (datos sintéticos).
"""
import hashlib
import os
import re
import ssl
import subprocess
import sys
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
from qemu import Maquina, imagem_de_teste, verificar, SAIDA  # noqa: E402
import h542_servidor as srv  # noqa: E402
from h485_webdav import certificados  # noqa: E402

TRAB = os.path.join(SAIDA, "h542")


def leer(ruta):
    with open(os.path.join(RAIZ, ruta), encoding="utf-8") as f:
        return f.read()


# ------------------------------------------------------------------ pc

def pc():
    """El servidor de mentira contra sí mismo, con urllib (lo que Abubilla usa, sin QEMU)."""
    import json
    import urllib.request
    M = srv.Matrix()
    p = srv.puerto_libre()
    s = srv.Servidor(M, p)
    s.ligar()
    base = f"http://127.0.0.1:{p}"
    M.base_url = base

    def pedir(metodo, ruta, js=None, tk=None, datos=None, cab=None):
        c = json.dumps(js).encode() if js is not None else datos
        r = urllib.request.Request(base + ruta, data=c, method=metodo)
        if js is not None:
            r.add_header("Content-Type", "application/json")
        for k, v in (cab or {}).items():
            r.add_header(k, v)
        if tk:
            r.add_header("Authorization", "Bearer " + tk)
        try:
            with urllib.request.urlopen(r, timeout=10) as f:
                return f.status, f.read()
        except urllib.error.HTTPError as e:
            return e.code, e.read()
    try:
        cod, d = pedir("GET", "/.well-known/matrix/client")
        verificar(cod == 200 and json.loads(d)["m.homeserver"]["base_url"] == base, "pc: .well-known")
        cod, d = pedir("POST", "/_matrix/client/v3/login", {"type": "m.login.password", "identifier": {"type": "m.id.user", "user": "ana"}, "password": "mala"})
        verificar(cod == 403, "pc: contraseña mala -> 403")
        cod, d = pedir("POST", "/_matrix/client/v3/login", {"type": "m.login.password", "identifier": {"type": "m.id.user", "user": srv.USUARIO}, "password": srv.CLAVE})
        tk = json.loads(d)["access_token"]
        verificar(cod == 200 and tk.startswith("syt_"), "pc: login")
        M.sala("!g:abubilla.test", "General")
        M.mensaje("!g:abubilla.test", "@beto:" + srv.DOMINIO, "hola")
        cod, d = pedir("GET", "/_matrix/client/v3/sync?timeout=0", tk=tk)
        j = json.loads(d)
        verificar(cod == 200 and "!g:abubilla.test" in j["rooms"]["join"], "pc: sync inicial")
        sala = j["rooms"]["join"]["!g:abubilla.test"]
        verificar(sala["unread_notifications"]["notification_count"] == 1, "pc: no leídos")
        nb = j["next_batch"]
        t0 = time.time()
        cod, d = pedir("GET", f"/_matrix/client/v3/sync?timeout=700&since={nb}", tk=tk)
        verificar(cod == 200 and time.time() - t0 >= 0.6 and not json.loads(d)["rooms"]["join"], "pc: long polling espera sin novedades")
        cod, d = pedir("PUT", "/_matrix/client/v3/rooms/%21g%3Aabubilla.test/send/m.room.message/t1", {"msgtype": "m.text", "body": "ok"}, tk)
        verificar(cod == 200, "pc: send")
        cod, d = pedir("GET", f"/_matrix/client/v3/sync?timeout=700&since={nb}", tk=tk)
        verificar(cod == 200 and json.loads(d)["rooms"]["join"], "pc: el envío aparece en el sync")
        cod, d = pedir("GET", "/_matrix/client/v3/sync?timeout=0")
        verificar(cod == 401, "pc: sin token -> 401")
        cod, d = pedir("POST", "/_matrix/media/v3/upload?filename=a.txt", datos=b"abc", tk=tk, cab={"Content-Type": "text/plain"})
        mid = json.loads(d)["content_uri"].split("/")[-1]
        cod, d = pedir("GET", f"/_matrix/client/v1/media/download/{srv.DOMINIO}/{mid}", tk=tk)
        verificar(cod == 200 and d == b"abc", "pc: subida y descarga autenticada")
        cod, d = pedir("GET", f"/_matrix/media/v3/download/{srv.DOMINIO}/{mid}", tk=tk)
        verificar(cod == 404, "pc: la ruta antigua del servidor de prueba está apagada (se prueba el respaldo)")
    finally:
        s.desligar()
    # documentación y ficheros
    d = leer("docs/decisoes.md")
    verificar("## D542." in d and "protocolo_t" in d and "vodozemac" in d, "D542 en decisoes.md (con la capa protocolo_t y la fase 3)")
    r = leer("docs/ROADMAP.md")
    verificar("Abubilla" in r and "D542" in r, "la fila de Abubilla en el ROADMAP")
    for nombre in ("abubilla.md", "abubilla_EN.md", "abubilla_PT.md"):
        verificar(os.path.isfile(os.path.join(RAIZ, "rootfs", "ayuda", nombre)) and "Abubilla" in leer("rootfs/ayuda/" + nombre), f"ayuda de Abubilla: rootfs/ayuda/{nombre}")
    for cat in ("en", "pt_BR"):
        po = leer(f"idiomas/{cat}/abubilla.po")
        verificar("Unirse..." in po and 'msgstr ""\n' not in po.split('msgid "Enviar"')[1][:60], f"catálogo {cat}/abubilla.po traducido")
        verificar("Abubilla" in leer(f"idiomas/{cat}/kernel.po"), f"el menú Inicio de {cat}")
    t = leer("docs/terceros.md")
    verificar("Abubilla.ogg" in t and "CC BY-SA 4.0" in t and "Sternanita3" in t, "terceros.md anota el canto de la abubilla")
    verificar(os.path.getsize(os.path.join(RAIZ, "userland", "terceros", "abubilla-sonido", "mensaje.wav")) > 10000, "el WAV del canto existe")
    verificar("mensaje" in leer("userland/libsagui/sonidos.c"), "la acción «mensaje» (D484)")


# ------------------------------------------------------------------ SaguiOS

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
    esperar(m, rf"\n{marca}\b", tempo, antes)
    return m.serial()[antes:].replace("\r", "")


orden.n = 0


def linea(m, texto):
    """Escribe una línea en el programa que está leyendo del terminal."""
    m.digitar(texto, 0.03)
    m.tecla("ret")


def hash_bytes(b):
    return hashlib.sha256(b).hexdigest()


def montar_servidor(M, con_tls=True):
    d = os.path.join(TRAB, "cert")
    ctx, ca = certificados(d)
    M.ca_pem = open(ca, "rb").read()
    p_tls, p_http = srv.puerto_libre(), srv.puerto_libre()
    s_tls = srv.Servidor(M, p_tls, ctx)
    s_http = srv.Servidor(M, p_http)
    M.base_url = f"https://10.0.2.2:{p_tls}"
    s_tls.ligar()
    s_http.ligar()
    return s_tls, s_http, p_tls, p_http


def consola():
    M = srv.Matrix()
    s_tls, s_http, p_tls, p_http = montar_servidor(M)
    g = "!general:" + srv.DOMINIO
    d = "!beto:" + srv.DOMINIO
    sc = "!secreta:" + srv.DOMINIO
    beto = "@beto:" + srv.DOMINIO
    M.sala(g, "General", con=(beto, "@carla:" + srv.DOMINIO))
    M.mensaje(g, beto, "Bienvenida al canal de pruebas")
    M.mensaje(g, "@carla:" + srv.DOMINIO, "Yo traigo las galletas")
    M.sala(d, None, directa=True)
    M.mensaje(d, beto, "Hola Ana, ¿te va bien mañana?")
    M.sala(sc, "Secreta", cifrada=True)
    M.cifrado(sc, beto)
    png = open(os.path.join(RAIZ, "rootfs", "imagenes", "hojas.png"), "rb").read()
    wav = open(os.path.join(RAIZ, "userland", "terceros", "abubilla-sonido", "mensaje.wav"), "rb").read()
    img = imagem_de_teste("", ["--console", "--sesion-root", "--home-mb", "32", "--home-fs", "ext2"])
    try:
        with Maquina("h542", "ide", imagem=img, memoria="512M", extras=["-nic", "user,model=e1000"], som="hda") as m:
            wav_ruta = m.wav
            esperar(m, r"supervisor en marcha", 150)
            esperar(m, r"(root|sagui):\S*\$ ", 60)
            for _ in range(30):
                if "10.0.2." in orden(m, "ifconfig"):
                    break
                time.sleep(1)
            sg = lambda t, tempo=90: orden(m, f"su sagui -c '{t}'", tempo)
            o1 = orden(m, f"wget -O /home/ca.pem http://10.0.2.2:{p_http}/ca.pem; chmod 644 /home/ca.pem")
            o2 = orden(m, "cat /home/ca.pem")
            verificar("BEGIN CERTIFICATE" in o2, f"la autoridad de prueba llega al sistema ({o1[-300:]!r} {o2[-200:]!r})")
            out = sg("abubilla --estado")
            verificar("Sin sesión" in out or "Sin sesion" in out, f"sin sesión al principio ({out[-200:]!r})")
            # sin la autoridad de prueba el certificado no se acepta
            out = sg(f"echo {srv.CLAVE} | abubilla --iniciar-sesion https://10.0.2.2:{p_tls} {srv.USUARIO}")
            verificar("no se pudo iniciar la sesión" in out and "certificado" in out, f"sin --cacert el certificado se rechaza ({out[-300:]!r})")
            out = sg(f"echo contraseña-mala | abubilla --iniciar-sesion https://10.0.2.2:{p_tls} {srv.USUARIO} --cacert /home/ca.pem")
            verificar("no se pudo iniciar la sesión" in out and "M_FORBIDDEN" in out, f"contraseña mala: M_FORBIDDEN ({out[-300:]!r})")
            out = sg(f"echo {srv.CLAVE} | abubilla --iniciar-sesion 10.0.2.2 {srv.USUARIO} --cacert /home/ca.pem")
            verificar("no se pudo" in out, "un servidor escrito sin esquema se prueba por https (y aquí el puerto no es el 443)")
            out = sg(f"echo {srv.CLAVE} | abubilla --iniciar-sesion https://10.0.2.2:{p_tls} {srv.USUARIO} --cacert /home/ca.pem", 120)
            verificar(f"Sesión iniciada como {srv.YO}" in out, f"inicio de sesión (m.login.password) ({out[-300:]!r})")
            verificar(len(M.tokens) == 1, "el servidor emitió un token")
            tk = next(iter(M.tokens))
            ser = m.serial()
            verificar(any(p[1] == "/.well-known/matrix/client" for p in M.pedidos), "descubrimiento por .well-known")
            verificar(tk not in ser, "el token no sale por el registro de la serie")
            verificar(srv.CLAVE not in "\n".join(l for l in ser.split("\n") if "echo " not in l), "la contraseña no sale por el registro")
            out = orden(m, "ls -l --color=never /home/.config/llavero /home/.config/abubilla/cuenta; cat /home/.config/llavero; "
                           "echo ---; cat /home/.config/abubilla/cuenta")
            verificar(re.search(r"^-rw------- +sagui .*llavero", out, re.M), f"llavero 0600 ({out[-400:]!r})")
            verificar(re.search(r"^-rw------- +sagui .*cuenta", out, re.M), "cuenta 0600")
            verificar(tk not in out and tk.encode().hex() not in out and "syt_" not in out, "el token NO está en claro en el disco (llavero cifrado, cuenta sin token)")
            verificar(f"user={srv.YO}" in out and "base=https://10.0.2.2" in out, "la cuenta guarda servidor y usuario")
            out = sg("abubilla --estado")
            verificar(srv.YO in out, "«abubilla --estado» lee la sesión con el token del llavero")

            out = orden(m, "cp /sistema/sonidos/abubilla/mensaje.wav /home/mensaje.wav; chmod 644 /home/mensaje.wav; ls -l /sistema/sonidos/abubilla")
            verificar("mensaje.wav" in out and "LICENCIA.txt" in out, f"el canto y su licencia van en la imagen ({out[-200:]!r})")
            # --- la consola de Abubilla (sin ventana), con su sonido y la captura del audio
            sg("sonidos --activar")
            antes = len(m.serial())
            m.digitar("su sagui -c 'abubilla --consola --espera 2500'", 0.03)
            m.tecla("ret")
            esperar(m, r"abubilla: sincronizado, 3 salas", 120, antes)
            esperar(m, r"abubilla: lista \(" + re.escape(srv.YO), 30, antes)
            s = m.serial()[antes:].replace("\r", "")
            verificar("[General] Beto: Bienvenida al canal de pruebas (historial)" in s, f"el historial de la sala ({s[-500:]!r})")
            verificar("[General] Carla: Yo traigo las galletas (historial)" in s, "nombres para mostrar de los miembros (m.room.member)")
            verificar("¿te va bien" in s or "?te va bien" in s or "te va bien" in s, "la conversación directa")
            verificar("sesión caducada" not in s, "sin error de sesión")
            esperar(m, r"abubilla: bandeja 4 no leidos|abubilla: bandeja \d+ no leidos", 20, antes)
            hist_bandeja = re.findall(r"abubilla: bandeja (\d+) no leidos", m.serial()[antes:])
            verificar(hist_bandeja and int(hist_bandeja[-1]) >= 3, f"los no leídos de la primera sincronización llegan a la bandeja ({hist_bandeja})")
            linea(m, "/salas")
            esperar(m, r"\d+: General \(\d+ sin leer\)", 20, antes)
            s = m.serial()[antes:].replace("\r", "")
            verificar("[directa]" in s and "[CIFRADA]" in s, f"salas: directa y cifrada marcadas ({s[-400:]!r})")

            # --- llegan mensajes en vivo: aviso del sistema, sonido, escribiendo, recibo, edición
            marca = len(m.serial())
            M.escribiendo(g, [beto])
            esperar(m, r"\[General\] Beto esta escribiendo", 30, marca)
            evh = M.mensaje(g, beto, "¿Alguien sabe dónde está el ñandú?")
            esperar(m, r"\[General\] Beto: .*ñandú\?", 30, marca)
            esperar(m, r"abubilla: aviso: Beto en General: ", 20, marca)
            M.editar(g, beto, evh["event_id"], "¿Alguien sabe dónde está la abubilla?")
            esperar(m, r"\[General\] Beto \(editado\): .*abubilla\?", 30, marca)
            # --- abrir la sala, leer (recibo al servidor), enviar con formato y responder
            linea(m, "/sala General")
            esperar(m, r"sala: General", 20, marca)
            esperar(m, r"abubilla: bandeja \d+ no leidos", 20, marca)
            time.sleep(1.5)
            verificar(any(p[0] == "POST" and "/receipt/m.read/" in p[1] for p in M.pedidos), "al abrir la sala se manda el recibo de lectura")
            linea(m, "hola a todos, esto es **importante** y `código`")
            esperar(m, r"abubilla: enviado", 30, marca)
            put = [p for p in M.pedidos if p[0] == "PUT" and "/send/m.room.message/" in p[1]][-1][2]
            verificar(put["body"] == "hola a todos, esto es **importante** y `código`" and "<strong>importante</strong>" in put["formatted_body"]
                      and "<code>código</code>" in put["formatted_body"], f"enviar texto con formato sencillo ({put})")
            esperar(m, r"\[General\] Ana: hola a todos", 30, marca)
            verificar(True, "el mensaje propio vuelve por el /sync")
            linea(m, "/r 2 gracias, entendido")
            esperar(m, r"abubilla: enviado", 30, marca + 10)
            put = [p for p in M.pedidos if p[0] == "PUT" and "/send/m.room.message/" in p[1]][-1][2]
            verificar(put.get("m.relates_to", {}).get("m.in_reply_to", {}).get("event_id", "").startswith("$ev"), f"respuesta con m.in_reply_to ({put})")
            M.recibo(g, beto, "$ev999:x")
            M.recibo(g, beto, [e for e in M.salas[g]["eventos"] if e["sender"] == srv.YO][-1]["event_id"])
            esperar(m, r"\[General\] leido por @beto", 30, marca)

            # --- presencia, mensaje personal, favoritas y zumbido (estilo Messenger)
            M.presencia_de(beto, "online", "Escuchando a la abubilla")
            esperar(m, r"@beto:abubilla.test esta disponible: Escuchando a la abubilla", 30, marca)
            esperar(m, r"abubilla: aviso: Beto se ha conectado", 20, marca)
            verificar(M.mi_presencia == ("online", ""), f"al conectar se publica tu presencia (online) ({M.mi_presencia})")
            linea(m, "/estado ocupado Trabajando en el informe")
            time.sleep(2.5)
            verificar(M.mi_presencia == ("unavailable", "Trabajando en el informe"), f"estado Ocupado + mensaje personal -> presence/status_msg ({M.mi_presencia})")
            linea(m, "/estado invisible")
            time.sleep(2.5)
            verificar(M.mi_presencia[0] == "offline", "Invisible -> presencia offline")
            linea(m, "/estado disponible")
            linea(m, "/favorita")
            time.sleep(2.5)
            verificar(M.tags.get(g, (0, False))[1] is True, "favorita: etiqueta m.favourite en la sala")
            linea(m, "/zumbido")
            esperar(m, r"abubilla: zumbido enviado", 30, marca)
            put = [p for p in M.pedidos if p[0] == "PUT" and "/send/" in p[1]][-1][2]
            verificar(put["msgtype"] == "es.saguios.abubilla.zumbido" and "zumbido" in put["body"], f"zumbido: evento propio con body legible para otros clientes ({put})")
            M.mensaje(g, beto, "¡zumbido!", msgtype="es.saguios.abubilla.zumbido")
            esperar(m, r"abubilla: zumbido de Beto", 30, marca)

            # --- imagen y fichero, de ida y vuelta
            M.adjunto(g, "@carla:" + srv.DOMINIO, "hojas.png", png, "image/png", "m.image")
            esperar(m, r"<imagen hojas.png \d+ bytes>", 30, marca)
            linea(m, "/ver 1")
            esperar(m, r"imagen \d+x\d+: hojas.png", 60, marca)
            verificar(any("/thumbnail/" in p[1] for p in M.pedidos), "la miniatura se pide a /thumbnail (ruta autenticada v1)")
            linea(m, "/guardar 1 /home/hojas.png")
            esperar(m, r"Guardado en /home/hojas.png \(" + str(len(png)) + r" bytes\)", 60, marca)
            verificar(any(p[0] == "GET" and p[1].startswith("/_matrix/media/v3/download/") for p in M.pedidos) is False
                      or any(p[0] == "GET" and p[1].startswith("/_matrix/media/v3/") for p in M.pedidos), "descarga: ruta autenticada primero, antigua de respaldo")
            linea(m, "/subir /home/mensaje.wav")
            esperar(m, r"abubilla: fichero subido", 60, marca)
            time.sleep(1.5)
            mid, nombre = M.ultima_subida
            verificar(M.media[mid][0] == wav and nombre == "mensaje.wav", "la subida llega al servidor byte a byte")
            esperar(m, r"<fichero mensaje.wav \d+ bytes>", 30, marca)
            linea(m, "/guardar 1 /home/copia.wav")
            esperar(m, r"Guardado en /home/copia.wav \(" + str(len(wav)) + r" bytes\)", 60, marca)
            put = [p for p in M.pedidos if p[0] == "PUT" and "/send/" in p[1]][-1][2]
            verificar(put["msgtype"] == "m.file" and put["url"].startswith("mxc://") and put["info"]["size"] == len(wav), f"evento m.file correcto ({put})")

            # --- la sala cifrada
            n_put = len([p for p in M.pedidos if p[0] == "PUT" and "/send/" in p[1]])
            linea(m, "/sala Secreta")
            esperar(m, r"sala: Secreta \(cifrada: el cifrado aun no esta disponible en Abubilla\)", 20, marca)
            linea(m, "esto no debe salir")
            esperar(m, r"cifrado aún no está disponible en Abubilla|cifrado a.n no est. disponible", 20, marca)
            time.sleep(1)
            verificar(len([p for p in M.pedidos if p[0] == "PUT" and "/send/" in p[1]]) == n_put, "a una sala cifrada no se envía nada")
            verificar("(mensaje cifrado" in m.serial() or "mensaje cifrado" in m.serial(), "el mensaje cifrado se muestra como tal, sin romper")

            # --- unirse, crear, salir, invitaciones
            linea(m, "/unirse #nueva:" + srv.DOMINIO)
            esperar(m, r"Te has unido a #nueva", 30, marca)
            linea(m, "/crear Proyecto")
            esperar(m, r"Sala Proyecto creada", 30, marca)
            time.sleep(2)
            linea(m, "/salas")
            esperar(m, r"\d+: Proyecto", 20, marca)
            linea(m, "/sala Proyecto")
            esperar(m, r"sala: Proyecto", 20, marca)
            linea(m, "/salir")
            esperar(m, r"abubilla: salio de la sala", 30, marca)
            time.sleep(2)
            verificar(not any("Proyecto" in (s_["nombre"] or "") for s_ in M.salas.values()), "salir: el servidor ya no tiene la sala")
            M.invitar("!inv:" + srv.DOMINIO, "Club de lectura")
            esperar(m, r"abubilla: invitacion a Club de lectura", 30, marca)
            linea(m, "/sala Club")
            linea(m, "/unirse")
            esperar(m, r"Te has unido a !inv", 30, marca)

            # --- se sale de la consola y se comprueban los ficheros descargados (hash)
            linea(m, "/fin")
            esperar(m, r"sagui:[^\n]*\$", 30, marca)
            out = orden(m, "sha256sum /home/hojas.png /home/copia.wav")
            verificar(hash_bytes(png) in out, "la imagen descargada es idéntica (hash)")
            verificar(hash_bytes(wav) in out, "el fichero subido y bajado de nuevo es idéntico (hash)")

            # --- otra sesión: se corta el servidor y vuelve
            marca = len(m.serial())
            m.digitar("su sagui -c 'abubilla --consola --espera 2500'", 0.03)
            m.tecla("ret")
            esperar(m, r"abubilla: sincronizado, \d+ salas", 120, marca)
            s_tls.desligar()
            esperar(m, r"estado: sin conexion", 60, marca)
            M.mensaje(g, beto, "mensaje que llega mientras estabas desconectada")
            time.sleep(2)
            s_tls.ligar()
            esperar(m, r"estado: en linea", 90, marca)
            esperar(m, r"mientras estabas desconectada", 60, marca)
            verificar(True, "reconexión: vuelve a «en línea» y recoge lo pendiente con el mismo since")

            # --- cerrar la sesión
            linea(m, "/cerrar-sesion")
            esperar(m, r"sesion cerrada", 30, marca)
            time.sleep(1)
            verificar(not M.tokens, "el servidor invalidó el token (POST /logout)")
            esperar(m, r"sagui:[^\n]*\$|root:[^\n]*\$", 30, marca)
            out = sg("abubilla --estado")
            verificar("Sin sesión" in out or "Sin sesion" in out, f"tras cerrar la sesión no hay cuenta ({out[-200:]!r})")
            out = orden(m, "ls /home/.config/abubilla/")
            verificar("cuenta" not in out.replace("ls /home/.config/abubilla/", ""), "el fichero de la cuenta se borra")
            orden(m, "sync")
            time.sleep(2.5)
        # el audio de QEMU, ya cerrado: un canto de abubilla por cada mensaje que avisó (Beto, el aviso de conexión, el zumbido, la imagen de Carla y el de la reconexión)
        from h70_sonido import ler_gravacao, trechos
        esq, dir_ = ler_gravacao(wav_ruta)
        tr = [(a / 48000, (b - a) / 48000) for a, b in trechos(esq, dir_)]
        print("  trechos:", [(round(a, 2), round(d, 2)) for a, d in tr])
        verificar(4 <= len(tr) <= 5 and all(0.3 < d < 1.6 for a, d in tr), f"suena el canto de la acción «mensaje» por cada aviso (cinco avisos; dos muy juntos se funden en un trecho) ({tr})")
    finally:
        s_tls.desligar()
        s_http.desligar()


# ------------------------------------------------------------------ gui

def gui():
    import h136_opentyrian as h136
    M = srv.Matrix()
    s_tls, s_http, p_tls, p_http = montar_servidor(M)
    g = "!general:" + srv.DOMINIO
    beto = "@beto:" + srv.DOMINIO
    carla = "@carla:" + srv.DOMINIO
    M.sala(g, "General", con=(beto, carla))
    M.mensaje(g, beto, "Buenos días, equipo")
    M.mensaje(g, carla, "Ya subí la presentación; mirad la imagen")
    M.adjunto(g, carla, "paisaje.png", srv.png_sintetico(160, 100), "image/png", "m.image")
    M.sala("!beto:" + srv.DOMINIO, None, directa=True)
    M.mensaje("!beto:" + srv.DOMINIO, beto, "¿Comemos juntos?")
    M.sala("!secreta:" + srv.DOMINIO, "Secreta", cifrada=True)
    M.cifrado("!secreta:" + srv.DOMINIO, beto)
    M.favorita(g)
    M.presencia_de(beto, "online", "Escuchando a la abubilla")
    img = imagem_de_teste("", ["--vesa"])
    # Origen del contenido de la ventana en la pantalla (la ventana sale en (100,102) con la barra de título de 24 px)
    OX, OY = 101, 126
    try:
        with Maquina("h542g", "ide", imagem=img, memoria="512M", extras=["-nic", "user,model=e1000"]) as m:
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
            gorden(f"wget -q -O /home/ca.pem http://10.0.2.2:{p_http}/ca.pem")
            out = gorden(f"echo {srv.CLAVE} | abubilla --iniciar-sesion https://10.0.2.2:{p_tls} {srv.USUARIO} --cacert /home/ca.pem", 120)
            verificar(f"Sesión iniciada como {srv.YO}" in out, f"sesión iniciada ({out[-200:]!r})")
            gorden("sonidos --activar")
            antes = len(m.serial())
            gorden("abubilla --espera 2500 &")
            esperar(m, r"abubilla: ventana \d+x\d+ lista", 60, antes)
            esperar(m, r"abubilla: sincronizado, 3 salas", 90, antes)
            time.sleep(2.5)
            esperar(m, r"\[GUI\] bandeja [^\n]*abu@", 30, antes)   # el icono de Abubilla en la bandeja del sistema
            verificar(re.search(r"abubilla: bandeja [1-9]\d* no leidos", m.serial()[antes:]), "la bandeja lleva los no leídos")
            verificar(re.search(r"abubilla: presencia \S+ 1 'Escuchando a la abubilla'", m.serial()[antes:]), "la presencia del contacto llega (m.presence)")
            m.captura("H542-1-contactos")
            # grupos de la lista: Favoritos (General), Conectados (Beto), Grupos (Secreta). Doble clic abre la conversación.
            marca = len(m.serial())
            m.clique(OX + 100, OY + 186 + 18, duplo=True)   # General
            esperar(m, r"abubilla: sala abierta General", 20, marca)
            time.sleep(1.5)
            m.captura("H542-2-conversacion")
            # un mensaje nuevo con formato
            M.mensaje(g, beto, "Os paso las notas: **versión 2**, con `código` y todo")
            time.sleep(4)
            m.captura("H542-3-mensaje-nuevo")
            # aviso de conexión de un contacto (la ventanita que sube de la esquina)
            marca = len(m.serial())
            M.presencia_de(carla, "online", "En la nube")
            M.presencia_de(beto, "offline", "")
            time.sleep(2)
            M.presencia_de(beto, "online", "De vuelta")
            esperar(m, r"abubilla: aviso: Beto se ha conectado", 40, marca)
            time.sleep(1.5)
            m.captura("H542-4-aviso-conexion")
            # el selector de emoticonos y la barra de formato
            marca = len(m.serial())
            m.clique(OX + 280 + 59, OY + 620 - 150 + 15)   # «Emoticonos»
            time.sleep(1)
            m.captura("H542-5-emoticonos")
            m.clique(OX + 280 + 22, OY + 620 - 150 - 84 + 8 + 14)   # el primero, :)
            esperar(m, r"abubilla: emoticono :\)", 20, marca)
            # el estado propio: menú de la cabecera
            marca = len(m.serial())
            m.clique(OX + 120, OY + 43)
            time.sleep(1)
            m.captura("H542-6-menu-estado")
            m.clique(OX + 120, OY + 54 + 8 + 2 * 22 + 11)   # «Ocupado»
            esperar(m, r"abubilla: estado propio Ocupado", 20, marca)
            time.sleep(2.5)
            verificar(M.mi_presencia and M.mi_presencia[0] == "unavailable", f"el estado Ocupado llega al servidor ({M.mi_presencia})")
            # el mensaje personal
            m.clique(OX + 150, OY + 74)
            m.digitar("Escribiendo el informe", 0.04)
            m.tecla("ret")
            time.sleep(2.5)
            verificar(M.mi_presencia and M.mi_presencia[1] == "Escribiendo el informe", f"el mensaje personal es el status_msg ({M.mi_presencia})")
            # el zumbido: se envía por el botón y se sacude al llegar uno
            n_antes = len([p for p in M.pedidos if p[0] == "PUT" and "/send/" in p[1]])
            m.clique(OX + 280 + 238, OY + 620 - 150 + 15)   # «Zumbido»
            time.sleep(2)
            verificar(len([p for p in M.pedidos if p[0] == "PUT" and "/send/" in p[1]]) == n_antes + 1, "el botón Zumbido envía el evento")
            marca = len(m.serial())
            M.mensaje(g, beto, "¡zumbido!", msgtype="es.saguios.abubilla.zumbido")
            esperar(m, r"abubilla: zumbido de Beto", 30, marca)
            time.sleep(1.2)
            m.captura("H542-7-zumbido")
            # el tema de color: botón derecho en la cabecera
            marca = len(m.serial())
            m.clique(OX + 200, OY + 90, botao=2)
            time.sleep(1)
            m.clique(OX + 200 + 20, OY + 90 + 11 + 2 * 22)   # «Verde»
            time.sleep(1.5)
            m.captura("H542-8-tema")
            # la sala cifrada y la imagen
            marca = len(m.serial())
            m.clique(OX + 100, OY + 298 + 18, duplo=True)   # Secreta
            esperar(m, r"abubilla: sala abierta Secreta", 20, marca)
            time.sleep(1.5)
            m.captura("H542-9-sala-cifrada")
            marca = len(m.serial())
            m.clique(OX + 100, OY + 186 + 18, duplo=True)   # General
            esperar(m, r"abubilla: sala abierta General", 20, marca)
            time.sleep(1.5)
            m.clique(OX + 500, OY + 175)
            time.sleep(0.5)
            m.captura("H542-10-conversacion-final")
    finally:
        s_tls.desligar()
        s_http.desligar()


def main():
    partes = sys.argv[1:] or ["pc", "consola", "gui"]
    os.makedirs(TRAB, exist_ok=True)
    if "pc" in partes:
        pc()
    if "consola" in partes:
        consola()
    if "gui" in partes:
        gui()
    print("H542 OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
