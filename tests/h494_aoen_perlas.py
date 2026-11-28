#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H494 - AoEN: banco de perlas y mejoras del Muelle para los barcos de pesca (D494, v8.5.7).

Partes (por defecto todas; o las que se pidan: h494_aoen_perlas.py calculos generador ia guardar saguios):
  calculos   en el PC (tests/aoen_perlas.c, sin datos del juego original): la recogida de perlas es el 80 % de la de peces, las
             mejoras suman +20 % / +25 % de recogida y +10 % / +15 % de velocidad, el banco tiene 10 000 de oro, como mucho 4 barcos
             recogen a la vez (el resto va a otro banco o espera junto a él), la carga cambia de comida a oro (y se pierde al cambiar),
             el oro llega al jugador por el muelle y el banco desaparece al vaciarse; las dos mejoras del Muelle: costes, edades,
             requisito y tiempos.
  generador  en el PC: los mapas de islas reparten los bancos con justicia (los mismos por jugador, a distancias parecidas, más
             lejos de la costa que los peces); los mapas sin agua no los llevan.
  ia         en el PC: la máquina manda pesqueros a las perlas cuando le falta oro, respeta el límite de 4 e investiga las mejoras.
  guardar    en el PC: los bancos (con su oro restante) y las mejoras se guardan y se cargan; una partida sin ellos (como las de
             antes) también carga; el formato sigue en la versión 6.
  saguios    en SaguiOS con DRS sintéticos (nada del juego original): la escena «perlas» (bahía con muelle, tres bancos y seis
             barcos), la ficha del banco y la ayuda de las mejoras del muelle. Capturas H494-1 a H494-3.
Las capturas solo llevan gráficos sintéticos y propios (nunca datos del juego original).
"""
import os
import re
import subprocess
import sys
import tempfile
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))


def compilar():
    from qemu import SAIDA
    os.makedirs(SAIDA, exist_ok=True)
    exe = os.path.join(SAIDA, "aoen_perlas")
    d0 = os.path.join(RAIZ, "userland", "juegos", "aoen")
    fuentes = [os.path.join(d0, f) for f in sorted(os.listdir(d0)) if f.endswith(".c") and f not in ("aoen_config.c", "puente.c", "main.c", "rendimiento.c") and not f.startswith("ui_")]
    sdl = subprocess.run(["sdl2-config", "--cflags"], capture_output=True, text=True).stdout.split()
    libs = subprocess.run(["sdl2-config", "--libs"], capture_output=True, text=True).stdout.split()
    subprocess.run(["gcc", "-std=gnu99", "-O2", "-w", "-I", d0, "-I", os.path.join(RAIZ, "userland", "terceros", "stbimage")] + sdl +
                   ["-o", exe, os.path.join(RAIZ, "tests", "aoen_perlas.c")] + fuentes + libs + ["-lm"], check=True)
    return exe


def correr(exe, *args, timeout=900, **entorno):
    r = subprocess.run([exe] + [str(a) for a in args], capture_output=True, text=True, timeout=timeout, env=dict(os.environ, **entorno))
    if r.returncode != 0:
        raise RuntimeError("aoen_perlas %s salió con %d: %s" % (args, r.returncode, r.stderr[-500:]))
    return r.stdout


def pares(linea):
    return {k: v for k, v in re.findall(r"(\w+)=(\S+)", linea)}


def lineas(salida, prefijo):
    return [pares(l) for l in salida.splitlines() if l.startswith(prefijo)]


def cerca(a, b, tol):
    return abs(a - b) <= tol


def calculos():
    from qemu import verificar
    exe = compilar()

    # tasas: perlas = 80 % de peces; mejoras +20 % y +25 % de recogida y +10 % y +15 % de velocidad (se suman)
    s = correr(exe, "tasas")
    f = lineas(s, "formula")
    verificar(len(f) == 3, "hay tres conjuntos de mejoras en las fórmulas")
    for c, (rec, vel) in enumerate(((1.0, 1.0), (1.2, 1.1), (1.45, 1.25))):
        verificar(cerca(float(f[c]["ratio"]), 0.8, 1e-4), "conjunto %d: la perla se recoge al 80 %% de los peces (%s)" % (c, f[c]["ratio"]))
        verificar(cerca(float(f[c]["pez"]), 0.8 * rec, 1e-3), "conjunto %d: recogida de peces x%.2f (%s por segundo)" % (c, rec, f[c]["pez"]))
        verificar(cerca(float(f[c]["perla"]), 0.64 * rec, 1e-3), "conjunto %d: recogida de perlas x%.2f (%s por segundo)" % (c, rec, f[c]["perla"]))
        verificar(cerca(float(f[c]["mult_rec"]), rec, 1e-3) and cerca(float(f[c]["mult_vel"]), vel, 1e-3), "conjunto %d: multiplicadores de recogida %.2f y de velocidad %.2f" % (c, rec, vel))
    verificar("banco_oro=10000" in s, "un banco de perlas nace con 10 000 de oro")
    m = {(d["conjunto"], d["recurso"]): float(d["tasa"]) for d in lineas(s, "medida")}
    for c, rec in enumerate((1.0, 1.2, 1.45)):
        verificar(cerca(m[(str(c), "pez")], 0.8 * rec, 0.03), "simulación, conjunto %d: pesca %.3f por segundo (esperado %.3f)" % (c, m[(str(c), "pez")], 0.8 * rec))
        verificar(cerca(m[(str(c), "perla")], 0.64 * rec, 0.03), "simulación, conjunto %d: perlas %.3f por segundo (esperado %.3f)" % (c, m[(str(c), "perla")], 0.64 * rec))
        verificar(cerca(m[(str(c), "perla")] / m[(str(c), "pez")], 0.8, 0.03), "simulación, conjunto %d: la perla va al 80 %% de la pesca" % c)
    v = {d["conjunto"]: float(d["distancia"]) for d in lineas(s, "velocidad")}
    # el multiplicador exacto lo dan las fórmulas (arriba); en la simulación el barco «salta» al centro de cada casilla de la ruta al
    # pasar a menos de 0,4 de él, así que la distancia recorrida crece algo menos que el multiplicador
    verificar(1.07 <= v["1"] / v["0"] <= 1.12 and 1.18 <= v["2"] / v["0"] <= 1.27,
              "el barco navega más rápido con las mejoras (x%.3f y x%.3f; multiplicadores 1.10 y 1.25)" % (v["1"] / v["0"], v["2"] / v["0"]))

    # límite de 4 barcos por banco
    l = {int(d["caso"]): d for d in lineas(correr(exe, "limite"), "limite")}
    verificar(all(int(d["max0"]) <= 4 and int(d["max1"]) <= 4 for d in l.values()), "en ningún momento recogen más de 4 barcos en un banco")
    verificar(int(l[0]["max0"]) == 4 and int(l[0]["esperan10"]) == 3, "7 barcos y un banco: recogen 4 y 3 esperan (%s esperan)" % l[0]["esperan10"])
    verificar(int(l[0]["max1"]) == 0 and cerca(float(l[0]["espera_lejos"]), 0, 3.0), "los que esperan se quedan junto al banco (a %s casillas)" % l[0]["espera_lejos"])
    verificar(int(l[1]["max0"]) == 4 and int(l[1]["max1"]) == 3, "7 barcos y dos bancos: 4 en el primero y 3 pasan al segundo (%s y %s)" % (l[1]["max0"], l[1]["max1"]))
    verificar(int(l[2]["max0"]) == 4 and int(l[2]["max1"]) == 4 and int(l[2]["esperan10"]) == 1, "9 barcos y dos bancos: 4 y 4 y uno espera")
    verificar(int(l[3]["max0"]) == 4 and int(l[3]["esperan10"]) == 1, "el quinto barco de un banco solo espera junto a él")

    # vaciar, conservación y cambio de recurso
    s = correr(exe, "vaciar")
    d = lineas(s, "vaciar")[0]
    verificar(d["banco_vivo"] == "0" and d["oro_ganado"] == "30" and d["recogido_k"] == "30", "un banco con 30 de oro se vacía, desaparece y todo el oro llega al jugador (%s)" % d)
    d = lineas(s, "conserva")[0]
    verificar(int(d["banco"]) == int(d["entregado"]) + int(d["lleva"]) and d["comida"] == "0" and d["kind"] == "2", "el oro que baja del banco es el entregado en el muelle más lo que lleva el barco (%s)" % d)
    c = {k: pares(l) for k, l in ((l.split()[1], l) for l in correr(exe, "cambio").splitlines() if l.startswith("cambio "))}
    verificar(c["de_comida_a_oro"]["carga"] == "0" and c["de_comida_a_oro"]["clase"] == "2", "al pasar de peces a perlas la carga de comida se pierde y pasa a ser oro")
    verificar(c["de_oro_a_comida"]["carga"] == "0" and c["de_oro_a_comida"]["clase"] == "1", "al pasar de perlas a peces la carga de oro se pierde y pasa a ser comida")
    verificar(c["mismo_recurso"]["carga"] == "4", "con el mismo recurso la carga se conserva")
    s = correr(exe, "cambio")
    verificar("cambio aldeano_estado=1" in s, "un aldeano al que se manda a un banco de perlas solo anda hasta él (no recoge)")

    # mejoras del muelle
    s = correr(exe, "mejoras")
    verificar("edad_herramientas_redes=0" in s and "bronce_cascos=0" in s, "ninguna se puede investigar antes de su edad")
    verificar("bronce_redes=1" in s, "Redes de lino trenzado se investiga en la Edad del Bronce")
    d = lineas(s, "mejoras coste_redes")[0]
    verificar((d["comida"], d["madera"], d["oro"], d["piedra"]) == ("150", "100", "0", "0"), "Redes: 150 de comida y 100 de madera (%s)" % d)
    verificar(d["edad"] == "2" and cerca(float(d["tiempo"]), 40, 0.1), "Redes: Edad del Bronce y 40 s de investigación")
    d = lineas(s, "mejoras redes_tarda")[0]
    verificar(cerca(float(d["redes_tarda"]), 40, 0.5) and d["mult_rec"] == "1.20" and d["mult_vel"] == "1.10", "al acabar, +20 %% de recogida y +10 %% de velocidad (%s)" % d)
    verificar("bronce_cascos_con_redes=0" in s, "Cascos de cedro no se puede en el Bronce ni con las Redes")
    verificar("hierro_cascos=1" in s, "Cascos de cedro y buzos de apnea se investiga en la Edad del Hierro con las Redes")
    d = lineas(s, "mejoras coste_cascos")[0]
    verificar((d["comida"], d["madera"], d["oro"], d["piedra"]) == ("250", "150", "100", "0"), "Cascos: 250 de comida, 150 de madera y 100 de oro (%s)" % d)
    verificar(d["edad"] == "3" and d["requisito"] == "27" and cerca(float(d["tiempo"]), 50, 0.1), "Cascos: Edad del Hierro, requiere las Redes y 50 s")
    d = lineas(s, "mejoras cascos_tarda")[0]
    verificar(d["mult_rec"] == "1.45" and d["mult_vel"] == "1.25", "las dos mejoras se acumulan: +45 %% de recogida y +25 %% de velocidad (%s)" % d)
    verificar("otra_vez=0" in s and "hierro_cascos_sin_redes=0" in s, "no se repite una mejora ni se salta el requisito")
    verificar("redes_en_almacen=0" in s, "las mejoras solo se investigan en el Muelle")


def generador():
    from qemu import verificar
    exe = compilar()
    for mapa, nombre in ((0, "islas"), (1, "continentes"), (2, "costa")):
        for tam, np in ((100, 2), (100, 4), (160, 6), (160, 8), (100, 12), (160, 12)):
            if mapa and tam > 100:
                continue
            for semilla in (1, 2, 3, 4):
                s = correr(exe, "generador", mapa, tam, np, semilla)
                r = lineas(s, "resumen")[0]
                cuenta = [int(r["j%d" % j]) for j in range(np)]
                if mapa == 0 and np > 8:
                    # D530: con 12 jugadores en 100x100 las islas son pequeñas: todos tienen mar y casi todos sus dos bancos (se reparte por vueltas)
                    verificar(min(cuenta) >= 1 and max(cuenta) == 2 and sum(cuenta) >= 2 * np - 2, "%s %dx%d, %d jugadores, semilla %d: todos tienen banco y casi todos dos (%s)" % (nombre, tam, tam, np, semilla, cuenta))
                elif mapa == 0:
                    verificar(min(cuenta) == 2 and max(cuenta) == 2, "%s %dx%d, %d jugadores, semilla %d: 2 bancos para cada uno (%s)" % (nombre, tam, tam, np, semilla, cuenta))
                else:
                    verificar(max(cuenta) <= 2 and max(cuenta) - min(cuenta) <= 2, "%s %dx%d, %d jugadores, semilla %d: hasta 2 por jugador (%s)" % (nombre, tam, tam, np, semilla, cuenta))
                for b in lineas(s, "banco"):
                    verificar(b["oro"] == "10000" and b["agua"] == "1", "banco en agua con 10 000 de oro")
                    verificar(float(b["dist_inicio"]) >= 14.0 and float(b["dist_tierra"]) >= 2.0, "banco a %s casillas del inicio y %s de la tierra" % (b["dist_inicio"], b["dist_tierra"]))
                if int(r["bancos"]):
                    verificar(float(r["min_costa_perlas"]) >= 2.0 > float(r["min_costa_peces"]), "los bancos están más lejos de la costa (%s) que los peces (%s)" % (r["min_costa_perlas"], r["min_costa_peces"]))
    # los mapas sin agua no llevan bancos
    for mapa in (3, 4):
        r = lineas(correr(exe, "generador", mapa, 100, 4, 1), "resumen")[0]
        verificar(r["bancos"] == "0", "mapa %d sin mar: sin bancos de perlas" % mapa)
    # las distancias de los dos primeros bancos de cada jugador son iguales (24 y 34 ± 8)
    dist = {}
    for b in lineas(correr(exe, "generador", 0, 160, 8, 3), "banco"):
        dist.setdefault(b["dueno"], []).append(float(b["dist_inicio"]))
    todas = [sorted(v) for v in dist.values()]
    verificar(all(abs(t[0] - todas[0][0]) <= 12 and abs(t[-1] - todas[0][-1]) <= 14 for t in todas), "las distancias del primer y el segundo banco son parecidas para los 8 jugadores (%s)" % todas[:3])
    # y con 12 jugadores (D530), en dos semillas: ningún jugador con el primer banco a más de 18 casillas del de otro
    for semilla in (2, 3):
        dist = {}
        for b in lineas(correr(exe, "generador", 0, 160, 12, semilla), "banco"):
            dist.setdefault(b["dueno"], []).append(float(b["dist_inicio"]))
        primeros = [min(v) for v in dist.values()]
        verificar(len(dist) == 12 and max(primeros) - min(primeros) <= 18, "12 jugadores, semilla %d: los primeros bancos están a distancias parecidas (%s)" % (semilla, sorted(round(x) for x in primeros)))


def ia():
    from qemu import verificar
    exe = compilar()
    pesca = 0
    for semilla in (1, 2):
        s = correr(exe, "ia", semilla, 25, timeout=1200)
        h = lineas(s, "ia semilla")[0]
        jug = lineas(s, "ia jugador")
        v = lineas(s, "ia max_barcos")[0]
        verificar(int(v["excesos"]) == 0 and int(v["max_barcos_por_banco"]) <= 4, "semilla %d: la máquina nunca pone más de 4 barcos en un banco (%s)" % (semilla, v["max_barcos_por_banco"]))
        verificar(any(int(j["barcos_en_perlas_max"]) >= 1 for j in jug), "semilla %d: algún pesquero de la máquina recoge perlas (%s)" % (semilla, [j["barcos_en_perlas_max"] for j in jug]))
        verificar(float(h["oro_extraido"]) > 500, "semilla %d: la máquina saca %s de oro de los bancos en 25 minutos" % (semilla, h["oro_extraido"]))
        for j in jug:
            if int(j["barcos_max"]) >= 3 and j["redes"] == "1":
                pesca += 1
    verificar(pesca >= 1, "la máquina con flota pesquera investiga Redes de lino trenzado (%d casos)" % pesca)
    # D530: 12 jugadores (mapa de 160, 24 bancos): sin oro, la máquina manda sus barcos a las perlas, sin pasar de 4 por banco ni salirse de los arrays
    s = correr(exe, "ia", 1, 20, 12, timeout=1500, PERLAS_SIN_ORO="1")
    h = lineas(s, "ia semilla")[0]
    jug = lineas(s, "ia jugador")
    v = lineas(s, "ia max_barcos")[0]
    verificar(len(jug) == 12 and h["bancos"] == "24", "12 jugadores: 24 bancos de perlas y 12 jugadores en la partida (%s)" % h["bancos"])
    verificar(int(v["excesos"]) == 0 and int(v["max_barcos_por_banco"]) <= 4, "12 jugadores: nunca más de 4 barcos en un banco (%s)" % v["max_barcos_por_banco"])
    verificar(sum(1 for j in jug if int(j["barcos_en_perlas_max"]) >= 1) >= 3 and float(h["oro_extraido"]) > 500, "12 jugadores: varios (%d) recogen perlas y se extraen %s de oro" % (sum(1 for j in jug if int(j["barcos_en_perlas_max"]) >= 1), h["oro_extraido"]))


def guardar():
    from qemu import verificar
    exe = compilar()
    s = correr(exe, "guardar")
    verificar("guardar guarda=1" in s and "guardar carga=1" in s, "la partida con perlas se guarda y se carga")
    d = lineas(s, "guardar banco_amount")[0]
    verificar(d["banco_amount_antes"] == d["despues"] and float(d["despues"]) < 10000, "el oro que queda en el banco se conserva (%s)" % d["despues"])
    a, b = d["perlas"].split("/")
    verificar(a == b and int(a) >= 1 and d["techs"] == "1/1" and d["kind"] == "2/2", "el banco, las mejoras y la carga de oro se conservan (%s)" % d)
    verificar("sigue_recogiendo=1" in s, "tras cargar, el barco sigue recogiendo del banco")
    verificar("vieja_guarda=1" in s and "vieja_carga=1" in s, "una partida sin perlas ni mejoras del Muelle (como las de antes) se guarda y se carga")
    s12 = correr(exe, "guardar12")
    verificar("guardar12 guarda=1 carga=1 jugadores=12 perlas=24/24" in s12 and re.search(r"jugador11=(\d+)/\1 oro11=777 techs11=1 aliado=1 color11=1", s12), "12 jugadores: la partida con perlas se guarda y carga con los datos del jugador 12 (%s)" % s12.strip().splitlines()[0])
    verificar("guardar12 sigue=1" in s12, "la partida de 12 jugadores cargada sigue simulándose")
    verificar("guardar version=9" in s, "el formato de partida es el 9 (D530: 12 jugadores; D495: tipos y tecnologías en un solo orden; las anteriores se rechazan)")


def saguios():
    from qemu import Maquina, imagem_de_teste, verificar, APPS_RAIZ
    from h60_barra_tareas import esperar
    import h136_opentyrian as h136
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "aoen")):
        print("AVISO: la imagen no lleva aoen (make): se salta la parte «saguios»")
        return
    jogos = tempfile.mkdtemp(prefix="aoen-jogos-")
    subprocess.run([sys.executable, os.path.join(RAIZ, "tools", "aoen_drs_sintetico.py"), os.path.join(jogos, "AOE", "DATA")], check=True, stdout=subprocess.DEVNULL)
    img = imagem_de_teste("h494-perlas", ["--vesa", "--apps", APPS_RAIZ, "--jogos", jogos, "--jogos-mb", "64"])

    def correr_juego(m, extra, frames, espera, captura=None, ffwd=0):
        marca = len(m.serial())
        m.digitar("AOEN_SCENE=game AOEN_SIZE=4 AOEN_PLAYERS=2 AOEN_SEED=6 AOEN_EFECTOS=1 AOEN_FFWD=%d AOEN_SHOT=/tmp/aoen.bmp AOEN_FRAMES=%d %s /apps/bin/aoen" % (ffwd, frames, extra), 0.04)
        m.tecla("ret")
        g = esperar(m, espera, 300, desde=marca)
        if not isinstance(g, tuple):
            g = (g,)   # findall con un solo grupo devuelve la cadena
        if captura:
            time.sleep(1.5)
            m.captura(captura)
        esperar(m, r"sagui:/\$", 500, desde=marca)
        return m.serial()[marca:], g

    with Maquina("h494-perlas", "ide", imagem=img, memoria="256M") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        h136.focar_terminal(m)

        t, g = correr_juego(m, "AOEN_ESCENA=perlas AOEN_PRUEBA=bahia", 900, r"\[AOEN\] escena perlas: t=\d+ recogen (\d)/(\d)/(\d), esperan (\d), en camino o entregando (\d), oro entregado (\d+)", "H494-1-perlas", ffwd=40)
        filas = re.findall(r"escena perlas: t=(\d+) recogen (\d)/(\d)/(\d), esperan (\d), en camino o entregando (\d), oro entregado (\d+)", t)
        verificar(len(filas) >= 2, "la escena informa varias veces (%d informes)" % len(filas))
        verificar(all(int(f[1]) <= 4 and int(f[2]) <= 4 and int(f[3]) <= 4 for f in filas), "nunca hay más de 4 barcos recogiendo en un banco (%s)" % [f[1:4] for f in filas])
        verificar(any(int(f[1]) == 4 for f in filas), "el primer banco llega a tener 4 barcos recogiendo")
        verificar(int(filas[-1][6]) > 0, "el oro de las perlas llega al muelle (%s de oro entregado)" % filas[-1][6])

        t, g = correr_juego(m, "AOEN_ESCENA=perlas AOEN_PRUEBA=perlas", 260, r"\[AOEN\] prueba perlas: banco \d+ con (\d+) de oro", "H494-2-banco", ffwd=0)
        verificar(g[0] == "10000", "la ficha enseña el banco con sus 10 000 de oro (%s)" % g[0])

        t, g = correr_juego(m, "AOEN_ESCENA=perlas AOEN_PRUEBA=muelle", 300, r"\[AOEN\] prueba muelle: botones redes=(-?\d+) cascos=(-?\d+), redes investig\S+ndose=(\d)", "H494-3-muelle")
        verificar(int(g[0]) >= 0 and int(g[1]) >= 0, "el muelle ofrece las dos mejoras (botones %s y %s)" % (g[0], g[1]))
        verificar("ayuda: Investigar Redes de lino trenzado | coste 100/150/0/0 | disponible" in t, "la ayuda de Redes dice su coste (100 de madera, 150 de comida)")
        verificar(re.search(r"ayuda: Investigar Cascos de cedro y buzos de apnea \| coste 150/250/100/0 \| Necesitas la Edad del Hierro", t) is not None,
                  "la ayuda de Cascos dice su coste y que hace falta la Edad del Hierro")
        verificar(g[2] == "1", "el clic en el botón empieza a investigar las Redes")


if __name__ == "__main__":
    partes = sys.argv[1:] or ["calculos", "generador", "ia", "guardar", "saguios"]
    for p in partes:
        print("== " + p)
        {"calculos": calculos, "generador": generador, "ia": ia, "guardar": guardar, "saguios": saguios}[p]()
    print("H494 ok")
