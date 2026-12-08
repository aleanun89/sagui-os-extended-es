#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H575 - Lince, el estado de los repositorios de GitHub (D575, docs/decisoes.md). Aplicación opcional de /apps, deshabilitada de serie.

Partes (por defecto todas; o las que se pidan: h575_lince.py pc consola gui):
  pc        el servidor de la API de mentira contra sí mismo, y los ficheros: D575, ROADMAP, ayuda es/EN/PT, catálogos en/pt_BR,
            la página de Configuración y el arranque con la sesión en widgets.c.
  consola   QEMU con sesión root y la cuenta «sagui»; el servidor de mentira (HTTPS con una autoridad de prueba) por 10.0.2.2:
            - DESHABILITADA (de serie): --refrescar, --servicio y «widgets --arrancar» no abren ninguna conexión ni dejan procesos;
            - habilitada: sin la autoridad el certificado se rechaza; con ella entra; CI verde/ámbar/rojo, issues y PR (sin contar los PR
              dos veces), versiones, commits, mapa de actividad; el repositorio privado da error sin token y entra con él;
            - el token NO está en claro en disco (llavero cifrado) ni en el registro; solo el repositorio privado lleva Authorization;
            - la cuota: sin cuota no se hacen más peticiones y se avisa;
            - la copia local (git de SaguiOS): rama y archivos con cambios;
            - el servicio: bandeja con el total y el semáforo, refresco a petición, y al deshabilitar se va y no vuelve a conectar.
  gui       escritorio (--vesa): el icono de la bandeja, el widget, la ventana y la página de Configuración (capturas H575-*.png).
"""
import os
import re
import subprocess
import sys
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
from qemu import Maquina, imagem_de_teste, verificar, SAIDA  # noqa: E402
import h575_servidor as srv  # noqa: E402
from h485_webdav import certificados  # noqa: E402

TRAB = os.path.join(SAIDA, "h575")


def leer(ruta):
    with open(os.path.join(RAIZ, ruta), encoding="utf-8") as f:
        return f.read()


def pc():
    import json
    import urllib.request
    G = srv.GitHub()
    p = srv.puerto_libre() if hasattr(srv, "puerto_libre") else 0
    import socket
    s = socket.socket(); s.bind(("0.0.0.0", 0)); p = s.getsockname()[1]; s.close()
    sv = srv.Servidor(G, p)
    sv.ligar()
    try:
        def get(ruta, tk=None):
            r = urllib.request.Request(f"http://127.0.0.1:{p}{ruta}")
            if tk:
                r.add_header("Authorization", "Bearer " + tk)
            try:
                with urllib.request.urlopen(r, timeout=10) as f:
                    return f.status, json.loads(f.read()), f.headers
            except urllib.error.HTTPError as e:
                return e.code, json.loads(e.read()), e.headers
        c, d, h = get("/repos/ana/sagui")
        verificar(c == 200 and d["open_issues_count"] == 4 and h["X-RateLimit-Remaining"], "pc: repositorio con cuota")
        c, d, h = get("/repos/ana/privado")
        verificar(c == 404, "pc: el privado no se ve sin token")
        c, d, h = get("/repos/ana/privado", srv.TOKEN)
        verificar(c == 200, "pc: con token sí")
        c, d, h = get("/repos/ana/sagui/issues")
        verificar(len(d) == 4 and sum(1 for x in d if "pull_request" in x) == 1, "pc: la lista de issues incluye los PR (como GitHub)")
        c, d, h = get("/repos/ana/sagui/actions/runs?branch=main")
        verificar(d["workflow_runs"][0]["conclusion"] == "success", "pc: CI")
        c, d, h = get("/repos/ana/sagui/stats/commit_activity")
        verificar(len(d) == 28, "pc: actividad")
        c, d, h = get("/repos/ana/sagui", "token-malo")
        verificar(c == 401, "pc: token malo -> 401")
    finally:
        sv.desligar()
    d = leer("docs/decisoes.md")
    verificar("## D575." in d and "SIS_BANDEJA_APP" in d, "D575 en decisoes.md")
    verificar("Lince" in leer("docs/ROADMAP.md") and "D575" in leer("docs/ROADMAP.md"), "la fila de Lince en el ROADMAP")
    for n in ("lince.md", "lince_EN.md", "lince_PT.md"):
        verificar("Lince" in leer("rootfs/ayuda/" + n), f"ayuda {n}")
    for cat in ("en", "pt_BR"):
        po = leer(f"idiomas/{cat}/lince.po")
        verificar("Actualizar" in po and po.count('msgstr ""\n') == 1, f"catálogo {cat}/lince.po traducido")
        verificar("Lince" in leer(f"idiomas/{cat}/kernel.po") and "Lince" in leer(f"idiomas/{cat}/configuracion.po"), f"textos de Lince en kernel/configuracion {cat}")
    verificar("S_LINCE" in leer("userland/programas/configuracion.c"), "la página de Configuración")
    verificar("lince" in leer("userland/programas/widgets.c") and "habilitado=1" in leer("userland/programas/widgets.c"), "widgets --arrancar solo lanza Lince habilitado")
    verificar("bandeja_lince" in leer("userland/inc/sagui.h"), "la bandeja usa SIS_BANDEJA_APP (sin llamada nueva)")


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


def montar_servidor(G):
    d = os.path.join(TRAB, "cert")
    ctx, ca = certificados(d)
    G.ca_pem = open(ca, "rb").read()
    import socket

    def libre():
        s = socket.socket(); s.bind(("0.0.0.0", 0)); p = s.getsockname()[1]; s.close(); return p
    p_tls, p_http = libre(), libre()
    s_tls, s_http = srv.Servidor(G, p_tls, ctx), srv.Servidor(G, p_http)
    s_tls.ligar()
    s_http.ligar()
    return s_tls, s_http, p_tls, p_http


def consola():
    G = srv.GitHub()
    s_tls, s_http, p_tls, p_http = montar_servidor(G)
    img = imagem_de_teste("", ["--console", "--sesion-root", "--home-mb", "32", "--home-fs", "ext2"])
    try:
        with Maquina("h575", "ide", imagem=img, memoria="512M", extras=["-nic", "user,model=e1000"]) as m:
            esperar(m, r"supervisor en marcha", 150)
            esperar(m, r"(root|sagui):\S*\$ ", 60)
            for _ in range(30):
                if "10.0.2." in orden(m, "ifconfig"):
                    break
                time.sleep(1)
            sg = lambda t, tempo=90: orden(m, f"su sagui -c '{t}'", tempo)
            orden(m, f"wget -O /home/ca.pem http://10.0.2.2:{p_http}/ca.pem; chmod 644 /home/ca.pem")
            G.pedidos.clear()
            # --- deshabilitada de serie
            out = sg("lince --estado")
            verificar("deshabilitado" in out, f"de serie está deshabilitado ({out[-300:]!r})")
            sg(f"lince --ajuste servidor=https://10.0.2.2:{p_tls}")
            sg("lince --ajuste cacert=/home/ca.pem")
            sg("lince --repos añadir ana/sagui; lince --repos añadir ana/rana; lince --repos añadir beto/herramientas; lince --repos añadir ana/privado")
            out = sg("lince --refrescar")
            verificar("deshabilitado" in out, f"deshabilitado: --refrescar no hace nada ({out[-200:]!r})")
            out = sg("lince --servicio")
            verificar("deshabilitado" in out, "deshabilitado: --servicio sale sin arrancar")
            sg("lince --arrancar-sesion si")
            out = orden(m, "su sagui -c 'widgets --arrancar'; sleep 3; ps")
            verificar("lince" not in out, f"deshabilitado con «arrancar=1»: widgets --arrancar no lanza nada ({out[-300:]!r})")
            time.sleep(3)
            verificar(G.n() == 0, f"deshabilitado: ninguna conexión al servidor ({G.n()})")
            # --- habilitada: el certificado
            sg("lince --habilitar")
            sg("lince --ajuste cacert=")
            sg("lince --ajuste intervalo=20")
            out = sg("lince --refrescar", 120)
            verificar("certificado" in out, f"sin la autoridad de prueba el certificado se rechaza ({out[-400:]!r})")
            verificar(G.n() == 0, "con el certificado rechazado no llega ninguna petición HTTP")
            sg("lince --ajuste cacert=/home/ca.pem")
            # --- sin token
            out = sg("lince --refrescar", 180)
            verificar("ana/privado -> error" in out and "token" in out, f"el privado da error sin token ({out[-500:]!r})")
            out = sg("lince --estado")
            verificar(re.search(r"repo ana/sagui ci=1 issues=3 prs=1 rama=main", out), f"sagui: CI verde, 3 issues y 1 PR ({out[-1500:]!r})")
            verificar("repo ana/rana ci=2 issues=0 prs=1" in out, "rana: CI en curso")
            verificar("repo beto/herramientas ci=3 issues=1 prs=0" in out, "herramientas: CI rojo")
            verificar("repo ana/privado" in out and "error=" in out, "el privado queda con su error")
            verificar("total=6 semaforo=3" in out, f"total de issues+PR y semáforo (el peor) ({out[-200:]!r})")
            verificar(re.search(r"  v: 2 \(primero: 0 Versi", out) and re.search(r"  m: 3 ", out) and re.search(r"  c: 1 ", out), "versiones, commits y CI guardados")
            verificar("act: 5 6 8 3 2 10 4 7 1" in out or re.search(r"act:( \d+){26}", out), "mapa de actividad (26 semanas)")
            verificar(all(not c for _, c, _ in G.pedidos), "sin token, ninguna petición lleva Authorization")
            verificar("cuota 4" in out or re.search(r"cuota \d+/5000", out), f"la cuota se guarda ({out[:300]!r})")
            # --- token
            n0 = G.n()
            out = sg(f"echo {srv.TOKEN} | lince --token")
            verificar("Token guardado" in out, f"el token va al llavero ({out[-200:]!r})")
            out = sg("lince --refrescar", 180)
            verificar("ana/privado -> ok" in out, f"con token entra el privado ({out[-500:]!r})")
            verificar(any(c for _, c, _ in G.pedidos[n0:]), "las peticiones llevan el token")
            verificar(any("privado" in r for r, c, _ in G.pedidos[n0:] if c), "el repositorio privado se pide con token")
            ser = m.serial()
            verificar(srv.TOKEN not in "\n".join(l for l in ser.split("\n") if "echo " not in l), "el token no sale por el registro de la serie")
            out = orden(m, "ls -l --color=never /home/.config/llavero; cat /home/.config/llavero /home/.config/lince/ajustes /home/.config/lince/cache.db /home/.config/lince/trabajo.db")
            verificar(re.search(r"^-rw------- +sagui .*llavero", out, re.M), "llavero 0600")
            verificar(srv.TOKEN not in out and srv.TOKEN.encode().hex() not in out, "el token NO está en claro en el disco (llavero cifrado)")
            # --- cuota
            n0 = G.n()
            G.restante = 2
            out = sg("lince --refrescar", 120)
            verificar(G.n() - n0 <= 3, f"con la cuota casi agotada no se siguen pidiendo cosas ({G.n() - n0} peticiones)")
            out = sg("lince --estado")
            verificar("cuota" in out, f"se avisa de la cuota ({out[:400]!r})")
            G.restante = 4990
            # --- copia local
            out = orden(m, "ls /apps/bin/git")
            if "No such" not in out and "no existe" not in out.lower():
                sg("mkdir -p /home/proy/sagui && cd /home/proy/sagui && git init && echo hola > a.txt && echo mas > b.txt; ls -a /home/proy/sagui; git -C /home/proy/sagui status")
                sg("lince --carpeta /home/proy")
                sg("lince --refrescar", 180)
                out = sg("lince --estado")
                verificar(re.search(r"local ana/sagui ruta=/home/proy/sagui rama=\S+ cambios=2", out), f"copia local con rama y 2 archivos con cambios ({out[-600:]!r})")
            # --- el servicio
            antes = len(m.serial())
            m.digitar("su sagui -c 'lince --servicio' &", 0.03)
            m.tecla("ret")
            esperar(m, r"lince: servicio en marcha", 60, antes)
            esperar(m, r"lince: bandeja 6 abiertos, semaforo 3", 60, antes)
            G.reinicia = G.reinicia
            n0 = G.n()
            G.repos["beto/herramientas"]["ci"] = ("completed", "success")
            G.repos["ana/rana"]["ci"] = ("completed", "success")
            out = sg("lince --refrescar", 120)
            verificar("actualizado por el servicio" in out, f"--refrescar con el servicio en marcha se lo pide a él ({out[-300:]!r})")
            esperar(m, r"lince: bandeja 6 abiertos, semaforo 1", 30, antes)
            out = sg("lince --estado")
            verificar("servicio en marcha" in out, "--estado ve el servicio")
            out = sg("lince --deshabilitar")
            verificar("deshabilitado" in out, "deshabilitar")
            esperar(m, r"lince: servicio parado|lince: deshabilitado", 20, antes)
            time.sleep(3)
            out = orden(m, "ps")
            verificar("lince" not in out, f"deshabilitado: ningún proceso lince queda ({out[-400:]!r})")
            n1 = G.n()
            time.sleep(25)
            verificar(G.n() == n1, "deshabilitado: no vuelve a conectar nunca")
    finally:
        s_tls.desligar()
        s_http.desligar()


def gui():
    import h136_opentyrian as h136
    G = srv.GitHub()
    s_tls, s_http, p_tls, p_http = montar_servidor(G)
    img = imagem_de_teste("", ["--vesa"])
    try:
        with Maquina("h575g", "ide", imagem=img, memoria="512M", extras=["-nic", "user,model=e1000"]) as m:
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
            m.captura("H575-0-escritorio-sin-lince")
            G.pedidos.clear()
            for c in (f"lince --ajuste servidor=https://10.0.2.2:{p_tls}", "lince --ajuste cacert=/home/ca.pem", "lince --ajuste intervalo=20",
                      "lince --repos añadir ana/sagui", "lince --repos añadir ana/rana", "lince --repos añadir beto/herramientas"):
                gorden(c)
            gorden("configuracion --ventana lince &")
            esperar(m, r"configuracion: pagina Lince", 60)
            time.sleep(2)
            m.captura("H575-1-configuracion-deshabilitado")
            verificar(G.n() == 0, "deshabilitado: sin conexiones")
            # la casilla «Habilitar Lince» arranca el servicio
            antes = len(m.serial())
            m.clique(377, 283)
            esperar(m, r"lince: bandeja 6 abiertos, semaforo 3", 90, antes)
            esperar(m, r"\[GUI\] bandeja [^\n]*lin@", 30, antes)
            esperar(m, r"lince: widget listo", 30, antes)
            time.sleep(1.5)
            m.clique(377, 309)   # «Abrir al iniciar la sesión»
            time.sleep(1.5)
            m.captura("H575-2-configuracion-habilitado")
            m.clique(870, 740)   # Cancelar: cierra Configuración
            time.sleep(1.5)
            h136.focar_terminal(m)
            m.captura("H575-3-bandeja-y-widget")
            antes = len(m.serial())
            gorden("lince --ventana &")
            esperar(m, r"lince: ventana \d+x\d+ lista", 60, antes)
            time.sleep(1.5)
            m.captura("H575-4-ventana")
            m.tecla("esc")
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
    print("H575 OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
