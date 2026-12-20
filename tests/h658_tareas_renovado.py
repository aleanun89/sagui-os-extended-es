#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H658 - Administrador de tareas renovado (D658).

QEMU con el girar (consume CPU) y el Administrador (ventana de 880x580):
  - Procesos: la lista sale agrupada por tipo (Aplicaciones / Procesos en segundo plano / Procesos del sistema) con su
    número; el girar cae en «segundo plano»; el buscador filtra; ordenar por CPU pone al girar el primero de su grupo;
    pulsar una cabecera de grupo la pliega y la despliega;
  - botón derecho en la cabecera: columna Usuario (el dueño sale en Detalles con su ruta) y árbol con grupos plegables
    (clic en el signo o flecha izquierda/derecha);
  - Rendimiento: CPU, Memoria y Red con datos (historial de 60 s) en un tema que sale de los colores del sistema;
  - terminar un proceso desde el menú contextual de la fila / el botón.
Capturas en docs/capturas/H658-*.png."""
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, FalhaTeste, verificar, imagem_de_teste  # noqa: E402

TAB_Y = 20
ABA_X = {"procesos": 60, "rendimiento": 170}
LINHA0_Y = 65 + 9
LIN_A = 18
EXTRA = 880 - 674
COL_CPU = 313 + EXTRA + 32
SB_X, SB_Y0, SB_A = 12 + 80, 42, 56


def janela(serial, titulo):
    g = re.findall(rf'criada por \d+: "{re.escape(titulo)}" (\d+)x(\d+) em \((\d+),(\d+)\)', serial)[-1]
    return dict(l=int(g[0]), a=int(g[1]), x=int(g[2]) + 2, y=int(g[3]) + 24, fx=int(g[2]), fy=int(g[3]))


def contar(m, padrao):
    return len(re.findall(padrao, m.serial()))


def esperar_novo(m, padrao, n_antes, tempo=20):
    fim = time.time() + tempo
    while time.time() < fim:
        achados = re.findall(padrao, m.serial())
        if len(achados) > n_antes:
            return achados[-1]
        time.sleep(0.2)
    raise FalhaTeste(f"tiempo agotado esperando {padrao!r}")


def filas(m):
    """Las filas mostradas (el último log «filas»): pid, o «G0-:2» = cabecera del grupo 0 desplegada con 2 procesos."""
    g = re.findall(r"tareas: filas (\d+) orden (\d+) (\w+) arbol (\d) agrupar (\d): ([^\r\n]*)", m.serial())[-1]
    return dict(n=int(g[0]), col=int(g[1]), arbol=int(g[3]), agrupar=int(g[4]), t=g[5].split(" ") if g[5] else [])


def esperar_filas(m, cond, tempo=15, msg="filas"):
    fim = time.time() + tempo
    while time.time() < fim:
        f = filas(m)
        if cond(f):
            return f
        time.sleep(0.3)
    raise FalhaTeste(f"tiempo agotado: {msg}: {filas(m)}")


def main():
    img = imagem_de_teste("", ["--vesa"])
    with Maquina("h658", "ide", imagem=img, memoria="512M") as m:
        m.esperar_serial("sagui:/$", 240)
        time.sleep(1)
        m.comando("/testes/girar &")
        m.esperar_serial("girar: comecando", 20)
        pid_g = int(re.findall(r"girar: comecando \(pid (\d+)\)", m.serial())[-1])
        m.comando("tareas &")
        m.esperar_serial("tareas: pronto", 60)
        pid_t = int(re.findall(r"tareas: pronto \(pid (\d+)\)", m.serial())[-1])
        j = janela(m.serial(), "Administrador de tareas")
        verificar((j["l"], j["a"]) == (880, 580) or (j["l"] > 800 and j["a"] > 500), f"la ventana nace grande: {j['l']}x{j['a']}")
        ox, oy = j["x"], j["y"]
        t = janela(m.serial(), "Terminal")
        m.arrastar(t["fx"] + 30, t["fy"] + 8, t["fx"] + 30, t["fy"] + 8 + 600)   # el Terminal se baja: no tapa
        time.sleep(1)
        m.clique(j["fx"] + 300, j["fy"] + 10)   # foco al Administrador (barra de título)
        time.sleep(1.5)

        # --- Procesos agrupados por tipo
        f = esperar_filas(m, lambda f: f["agrupar"] == 1 and any(x.startswith("G2") for x in f["t"]), msg="grupos")
        g = [x for x in f["t"] if x.startswith("G")]
        verificar(len(g) == 3 and g[0].startswith("G0") and g[1].startswith("G1") and g[2].startswith("G2"),
                  f"tres grupos con su número: {g}")
        i1, i2 = [f["t"].index(x) for x in g[1:]]
        verificar(str(pid_g) in f["t"][i1 + 1:i2], f"el girar (pid {pid_g}) está en «Procesos en segundo plano»")
        verificar(str(pid_t) in f["t"][1:i1], f"el propio Administrador (pid {pid_t}) está en «Aplicaciones» (tiene ventana)")
        time.sleep(1.2)
        m.captura("H658-procesos-grupos")

        # --- Buscador (visible arriba a la derecha) y filtro
        n = contar(m, r"tareas: buscar")
        m.digitar("gir")
        esperar_novo(m, r'tareas: buscar "(.*)"', n + 2)
        f = esperar_filas(m, lambda f: f["n"] == 2, msg="el filtro deja el grupo y el girar")
        verificar(f["t"][1] == str(pid_g), f"buscar «gir» deja solo al girar: {f['t']}")
        time.sleep(1)
        m.captura("H658-procesos-busqueda")
        m.tecla("esc")
        time.sleep(0.8)
        esperar_filas(m, lambda f: f["n"] > 5, msg="Esc borra la búsqueda")

        # --- Ordenar por CPU: el girar queda el primero de su grupo
        n = contar(m, r"tareas: ordenar por")
        m.clique(ox + COL_CPU, oy + 42 + 10)
        o = esperar_novo(m, r"tareas: ordenar por (.*)", n)
        verificar(o.strip() == "CPU % desc", f"clic en la cabecera ordena: {o.strip()}")
        f = esperar_filas(m, lambda f: f["col"] == 5 and f["t"], msg="orden por CPU")
        i1 = [k for k, x in enumerate(f["t"]) if x.startswith("G1")][0]
        verificar(f["t"][i1 + 1] == str(pid_g), f"con la CPU en orden, el girar encabeza su grupo: {f['t']}")

        # --- Plegar y desplegar un grupo de tipo (clic en su cabecera)
        n = contar(m, r"tareas: plegar grupo tipo")
        m.clique(ox + 125, oy + LINHA0_Y + i1 * LIN_A)
        esperar_novo(m, r"tareas: plegar grupo tipo (\d)", n)
        f = esperar_filas(m, lambda f: any(x.startswith("G1+") for x in f["t"]), msg="grupo plegado")
        verificar(str(pid_g) not in f["t"], "el grupo plegado esconde sus procesos")
        m.captura("H658-procesos-plegado")
        n = contar(m, r"tareas: desplegar grupo tipo")
        m.clique(ox + 125, oy + LINHA0_Y + i1 * LIN_A)
        esperar_novo(m, r"tareas: desplegar grupo tipo (\d)", n)
        f = esperar_filas(m, lambda f: str(pid_g) in f["t"], msg="grupo desplegado")

        # --- Columna Usuario y árbol por el menú de la cabecera (flechas + Intro)
        def menu_cabecera(abajos):
            n = contar(m, r"tareas: menu columnas")
            m.clique(ox + 60, oy + 42 + 10, botao=2)
            esperar_novo(m, r"tareas: menu columnas", n)
            time.sleep(0.6)
            for _ in range(abajos):
                m.tecla("down")
            m.tecla("ret")
            time.sleep(0.6)
        n = contar(m, r"tareas: columnas")
        menu_cabecera(1)   # la primera fila del menú es Usuario
        c = esperar_novo(m, r"tareas: columnas (0x[0-9a-f]+)", n)
        verificar(int(c, 16) & 4, f"columna Usuario activada: {c}")
        time.sleep(1.5)
        m.captura("H658-procesos-usuario")
        n = contar(m, r"tareas: arbol")
        menu_cabecera(11)  # Usuario ... Prior. (10), «Árbol de procesos» es la 11.ª
        a = esperar_novo(m, r"tareas: arbol (\w+)", n)
        verificar(a == "si", "árbol de procesos activado")
        f = esperar_filas(m, lambda f: f["arbol"] == 1 and any(x.endswith("-") for x in f["t"]), msg="árbol con grupos")
        padres = [x for x in f["t"] if x.endswith("-")]
        pad = int(padres[0][:-1])
        verificar(pad >= 0, f"filas con hijos marcadas con «-»: {padres}")
        i = f["t"].index(f"{pad}-")
        n = contar(m, r"tareas: seleccionado pid")
        m.clique(ox + 220, oy + LINHA0_Y + i * LIN_A)
        s = esperar_novo(m, r"tareas: seleccionado pid (\d+)", n)
        verificar(int(s) == pad, f"seleccionado el padre {pad}")
        n = contar(m, r"tareas: plegar grupo \d+")
        m.tecla("left")
        esperar_novo(m, r"tareas: plegar grupo (\d+)", n)
        f2 = esperar_filas(m, lambda f: f"{pad}+" in f["t"], msg="grupo del árbol plegado")
        verificar(f2["n"] < f["n"], f"plegar esconde a los hijos ({f['n']} -> {f2['n']} filas)")
        m.captura("H658-procesos-arbol")
        m.tecla("right")
        esperar_filas(m, lambda f: f"{pad}-" in f["t"], msg="grupo del árbol desplegado")
        menu_cabecera(11)   # fuera el árbol
        esperar_filas(m, lambda f: f["arbol"] == 0, msg="sin árbol")

        # --- Detalles: usuario y ruta del Administrador
        f = filas(m)
        i = f["t"].index(str(pid_t))
        n = contar(m, r"tareas: detalles pid")
        m.clique(ox + 125, oy + LINHA0_Y + i * LIN_A, duplo=True)
        m.esperar_serial("tareas: pestana detalles", 10)
        d = esperar_novo(m, r"tareas: detalles pid (\d+) hilos \S+ extra \S+ nice \S+ usuario (\S+) ruta (\S+)", n)
        verificar(int(d[0]) == pid_t and d[1] == "root" and d[2] == "/bin/tareas", f"Detalles: pid {d[0]}, usuario {d[1]}, ruta {d[2]}")
        time.sleep(1.2)
        m.captura("H658-detalles")

        # --- Rendimiento: CPU, memoria y red con historial
        m.clique(ox + ABA_X["rendimiento"], oy + TAB_Y)
        m.esperar_serial("tareas: pestana rendimiento", 10)
        time.sleep(4)
        for r, nombre in enumerate(["cpu", "memoria", "swap", "disco", "red"]):
            if nombre != "cpu":
                n = contar(m, rf"tareas: recurso {nombre}")
                m.clique(ox + SB_X, oy + SB_Y0 + r * SB_A + 22)
                esperar_novo(m, rf"tareas: recurso {nombre}", n, 10)
            time.sleep(1.5)
            if nombre in ("cpu", "memoria", "red"):
                m.captura(f"H658-rendimiento-{nombre}")
        r = re.findall(r"tareas: rendimiento cpu (\d+)% mem (\d+)/(\d+) KB \(\d+%\) procesos \d+ muestras (\d+)", m.serial())
        verificar(r and int(r[-1][3]) >= 5 and int(r[-1][0]) >= 50 and 0 < int(r[-1][1]) <= int(r[-1][2]),
                  f"Rendimiento con historial: {r[-1] if r else None}")

        # --- Terminar el girar desde el botón Finalizar proceso
        m.clique(ox + ABA_X["procesos"], oy + TAB_Y)
        m.esperar_serial("tareas: pestana procesos", 10)
        time.sleep(1.5)
        f = esperar_filas(m, lambda f: str(pid_g) in f["t"], msg="girar en la lista")
        i = f["t"].index(str(pid_g))
        n = contar(m, r"tareas: seleccionado pid")
        m.clique(ox + 125, oy + LINHA0_Y + i * LIN_A)
        esperar_novo(m, r"tareas: seleccionado pid (\d+)", n)
        k = contar(m, r"tareas: confirmar finalizar")
        m.tecla("delete")
        esperar_novo(m, r"tareas: confirmar finalizar pid (\d+)", k)
        time.sleep(0.8)
        dlg = janela(m.serial(), "Finalizar proceso")
        m.clique(dlg["x"] + dlg["l"] - 16 - 45, dlg["y"] + dlg["a"] - 40 + 13)   # «Sí»
        m.esperar_serial(f"tareas: finalizar pid {pid_g} (girar) -> 0", 10)
        verificar(True, "Finalizar proceso (confirmado) mata al girar")
    return 0


if __name__ == "__main__":
    sys.exit(main())
