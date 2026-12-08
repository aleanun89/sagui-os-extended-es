#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""panel_pc.py - un PC de desarrollo informa al panel de la web interna del servidor (panel.html y claude.html).

Uso:
  tools/panel_pc.py maquina                    sube la ficha de este PC (carga, núcleos, memoria, QEMU en marcha)
  tools/panel_pc.py bucle [segundos]           lo mismo cada N segundos (60 por omisión), hasta Ctrl+C
  tools/panel_pc.py bateria LOG [nombre]       sube el registro de una batería (salida de tests/rodar_paralelo.py)
                                               como pruebas/pc-<nombre>.txt; si no lleva cabecera «== fecha rama X
                                               (commit)», se la pone con la rama y el commit de la copia actual
  tools/panel_pc.py tablero ARGS...            pasa ARGS a ~/bin/claude-tablero.py del servidor
                                               (ahora "…", msg ok "…", tarea <rama> <estado> "…", agente …, plan …)
  tools/panel_pc.py synco QUIEN ORDEN ...      pasa la orden a ~/bin/synco.py del servidor (coordinación entre
                                               los Claude: synco.html; QUIEN = pc, pc-sec o servidor)

Variables:
  SAGUI_PANEL_SSH   destino ssh del servidor (alias de ~/.ssh/config); por omisión «vm» (red local)
  SAGUI_PANEL_ID    nombre corto de la máquina (maquina-<id>.json); por omisión el nombre del equipo
  SAGUI_PANEL_NOMBRE  nombre que sale en el panel; por omisión «PC (<procesador>)»

El panel (panel_estado.py del servidor) lee pruebas/*.txt (origen «pc» si el nombre empieza por «pc-») y
pruebas/maquina-*.json. Nada de tokens, IP ni datos personales en lo que se sube: es la web de la red local, pero sale en
capturas.
"""
import json
import os
import re
import shlex
import socket
import subprocess
import sys
import time

SSH = os.environ.get("SAGUI_PANEL_SSH", "vm")
RAIZ_WEB = "/srv/saguios"


def ssh(orden, entrada=None):
    r = subprocess.run(["ssh", "-o", "BatchMode=yes", "-o", "ConnectTimeout=10", SSH, orden],
                       input=entrada, capture_output=True, text=True, timeout=60)
    if r.returncode != 0:
        sys.stderr.write("panel_pc: ssh %s falló: %s\n" % (SSH, (r.stderr or r.stdout).strip()[:300]))
    return r


def subir(ruta_remota, texto):
    """Escribe el fichero en el servidor de forma atómica (tmp + mv), con permisos 644."""
    q = shlex.quote(ruta_remota)
    return ssh("t=$(mktemp %s.XXXXXX) && cat > \"$t\" && chmod 644 \"$t\" && mv \"$t\" %s" % (q, q), texto).returncode == 0


def procesador():
    try:
        for l in open("/proc/cpuinfo"):
            if l.startswith("model name"):
                return re.sub(r"\s+", " ", l.split(":", 1)[1]).strip().replace(" 12-Core Processor", "").replace(" with Radeon Graphics", "")
    except OSError:
        pass
    return "?"


def qemus():
    out = subprocess.run(["ps", "-eo", "pid=,ppid=,etimes=,pcpu=,rss=,args="], capture_output=True, text=True).stdout
    lista = []
    for l in out.splitlines():
        p = l.split(None, 5)
        if len(p) < 6 or "qemu-system" not in p[5].split()[0]:
            continue
        args = p[5]
        m = re.search(r"saida/([^/]+)/", args) or re.search(r"-name (\S+)", args)
        prueba = m.group(1) if m else ""
        m = re.search(r"/(miniOS_master(?:_os_[^/ ]+)?)/", args)
        copia = m.group(1) if m else ""
        lista.append({
            "pid": int(p[0]), "ppid": int(p[1]), "s": int(p[2]), "cpu": float(p[3]), "mem_mb": int(p[4]) // 1024,
            "nombre": prueba or "qemu", "prueba": prueba, "copia": copia, "dueno": "pc",
            "kvm": "-enable-kvm" in args or "accel=kvm" in args or "-accel kvm" in args,
            "huerfano": p[1] == "1", "sistema": args.split()[0].rsplit("-", 1)[-1],
            # el QEMU que lanza el mantenedor a mano (run_in_qemu.sh) no es de pruebas: que se vea como suyo
            "usuario": "run_in_qemu" in args or (not prueba and "saida/" not in args),
        })
    return lista


def ficha():
    mem = {}
    for l in open("/proc/meminfo"):
        k, v = l.split(":", 1)
        mem[k] = int(v.split()[0]) // 1024
    return {
        "nombre": os.environ.get("SAGUI_PANEL_NOMBRE", "PC (%s)" % procesador()),
        "carga": open("/proc/loadavg").read().split()[:3],
        "nucleos": os.cpu_count(),
        "mem_total_mb": mem.get("MemTotal", 0),
        "mem_libre_mb": mem.get("MemAvailable", 0),
        "qemus": qemus(),
        "actualizado": int(time.time()),
    }


def ident():
    i = os.environ.get("SAGUI_PANEL_ID") or socket.gethostname().split(".")[0].lower()
    return re.sub(r"[^a-z0-9_-]", "-", i.lower()) or "pc"


def maquina():
    return subir("%s/pruebas/maquina-%s.json" % (RAIZ_WEB, ident()), json.dumps(ficha(), ensure_ascii=False))


def git(*args):
    r = subprocess.run(["git"] + list(args), capture_output=True, text=True)
    return r.stdout.strip() if r.returncode == 0 else ""


def bateria(log, nombre=None):
    texto = open(log, encoding="utf-8", errors="replace").read()
    nombre = re.sub(r"[^A-Za-z0-9_.-]", "-", nombre or os.path.basename(log).rsplit(".", 1)[0])
    if not nombre.startswith("pc-"):
        nombre = "pc-" + nombre
    if not re.search(r"^== \d{4}-\d\d-\d\d \d\d:\d\d", texto, re.M):
        rama, commit = git("rev-parse", "--abbrev-ref", "HEAD") or "?", git("rev-parse", "--short=8", "HEAD")
        fecha = time.strftime("%Y-%m-%d %H:%M", time.localtime(os.path.getmtime(log)))
        texto = "== %s %s rama %s (%s)\n%s" % (fecha, ident(), rama, commit, texto)
    ok = subir("%s/pruebas/%s.txt" % (RAIZ_WEB, nombre), texto)
    if ok:
        print("panel_pc: subido pruebas/%s.txt" % nombre)
    return ok


def remoto(programa, args):
    r = ssh("~/bin/%s " % programa + " ".join(shlex.quote(a) for a in args))
    if r.stdout.strip():
        print(r.stdout.strip())
    return r.returncode == 0


def main(argv):
    if not argv or argv[0] in ("-h", "--help", "ayuda"):
        print(__doc__.strip())
        return 0
    o = argv[0]
    if o == "maquina":
        return 0 if maquina() else 1
    if o == "bucle":
        pausa = int(argv[1]) if len(argv) > 1 else 60
        while True:
            try:
                maquina()
            except Exception as e:   # un fallo de red no para el bucle
                sys.stderr.write("panel_pc: %s\n" % e)
            time.sleep(pausa)
    if o == "bateria" and len(argv) >= 2:
        return 0 if bateria(argv[1], argv[2] if len(argv) > 2 else None) else 1
    if o == "tablero" and len(argv) >= 2:
        return 0 if remoto("claude-tablero.py", argv[1:]) else 1
    if o == "synco" and len(argv) >= 2:
        return 0 if remoto("synco.py", argv[1:]) else 1
    sys.stderr.write("panel_pc: orden no válida (tools/panel_pc.py ayuda)\n")
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
