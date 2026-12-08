#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H539 - Arara 2: conectores inteligentes, organización automática, capas, plantillas, temas, draw.io y mosaico (D539, v8.5.8).

Criterio (datos sintéticos; el modo sin ventana imprime el estado con `--cmd info`):
  (1) conectores que esquivan figuras: la ruta en ángulo recto no atraviesa ninguna figura, tiene pocas esquinas y acaba en los
      puntos de conexión; dos conectores que se cruzan hacen un salto; la etiqueta sigue a la línea cuando se mueve una figura;
  (2) organización automática: un árbol (arriba-abajo y izquierda-derecha), un flujo con un ciclo (capas) y un círculo con posiciones comprobadas;
      las guías inteligentes alinean con bordes e igualan separaciones;
  (3) capas (ocultar, bloquear, orden), grupos con estilo propio y bloqueo de figuras; el .arara usa «arara»: 2 solo si hace falta y
      los de antes se leen y se guardan idénticos;
  (4) las siete plantillas se abren y el Gantt coloca las barras según las fechas; (5) los temas de color;
  (6) .drawio: un fichero hecho aquí (sin comprimir y comprimido) se importa con formas, colores, conectores con puntos, etiquetas, capas y avisos;
      la ida y vuelta Arara -> .drawio -> Arara es exacta y el XML es válido (también el comprimido, con zlib de Python); un .vsdx sencillo;
  (7) mosaico: un diagrama grande en varias hojas A4, A3 y Carta, validado con pdf_validar;
  (8) SaguiOS: el mismo motor sin ventana dentro del sistema (los ficheros salen por un pendrive y se validan aquí) y la ventana con clics
      (organizar, agrupar, guías, tema y plantilla) con capturas.
"""
import base64
import json
import os
import re
import shutil
import subprocess
import sys
import time
import urllib.parse
import xml.etree.ElementTree as ET
import zipfile
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, criar_pendrive, pendrive_qemu, mtools, SAIDA, RAIZ, CAPTURAS  # noqa: E402
import pdf_validar  # noqa: E402

EJEMPLOS = os.path.join(RAIZ, "rootfs/ejemplos/arara")
ENV = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", LANG="es_ES.UTF-8")


# ---------------------------------------------------------------- utilidades del modo sin ventana

class Arara:
    """Ejecuta el motor sin ventana; `exe` es el binario (portable o de SaguiOS vía `ejecutar`)."""

    def __init__(self, exe, cwd, ejecutar=None):
        self.exe, self.cwd, self.ejecutar = exe, cwd, ejecutar

    def correr(self, *args, rc=0):
        if self.ejecutar:
            out = self.ejecutar(list(args))
        else:
            r = subprocess.run([self.exe] + list(args), capture_output=True, env=ENV, cwd=self.cwd, timeout=120)
            out = (r.stdout + r.stderr).decode("latin-1")
            if rc is not None:
                verificar(r.returncode == rc, f"arara {' '.join(args)[:80]} terminó con {r.returncode}: {out[-200:]}")
        return out

    def cmds(self, *ordenes, base=()):
        args = list(base)
        for o in ordenes:
            args += ["--cmd", o]
        return self.correr(*args, "--cmd", "info")


def leer_info(out):
    """Texto de `--cmd info` -> dict con figs {id: {...}}, cons {id: {...}}, capas, grupos."""
    figs, cons, capas, grupos = {}, {}, {}, {}
    for l in out.splitlines():
        m = re.match(r'arara: fig (\d+) (\S+) (-?\d+) (-?\d+) (\d+) (\d+) capa (\d+) grupo (\d+) bloq (\d+) relleno ([0-9a-f]+) linea ([0-9a-f]+) texto "(.*)"', l)
        if m:
            i = int(m.group(1))
            figs[i] = dict(id=i, tipo=m.group(2), x=int(m.group(3)), y=int(m.group(4)), l=int(m.group(5)), a=int(m.group(6)), capa=int(m.group(7)),
                           grupo=int(m.group(8)), bloq=int(m.group(9)), relleno=int(m.group(10), 16), linea=int(m.group(11), 16), texto=m.group(12))
            continue
        m = re.match(r'arara: con (\d+) (\S+) de (\d+)/(\d+) a (\d+)/(\d+) capa (\d+) grosor (\d+) linea ([0-9a-f]+) saltos (\d+) etiqueta "(.*)" ruta (.*)', l)
        if m:
            i = int(m.group(1))
            ruta = [tuple(int(v) for v in p.split(",")) for p in m.group(12).split()]
            cons[i] = dict(id=i, tipo=m.group(2), de=int(m.group(3)), pde=int(m.group(4)), a=int(m.group(5)), pa=int(m.group(6)), capa=int(m.group(7)),
                           grosor=int(m.group(8)), linea=int(m.group(9), 16), saltos=int(m.group(10)), etq=m.group(11), ruta=ruta)
            continue
        m = re.match(r'arara: capa (\d+) "(.*)" visible (\d) bloqueada (\d)', l)
        if m:
            capas[int(m.group(1))] = dict(nombre=m.group(2), vis=int(m.group(3)), bloq=int(m.group(4)))
            continue
        m = re.match(r'arara: grupo (\d+) "(.*)" marco (\d) relleno ([0-9a-f]+) linea ([0-9a-f]+)', l)
        if m:
            grupos[int(m.group(1))] = dict(nombre=m.group(2), marco=int(m.group(3)), relleno=int(m.group(4), 16), linea=int(m.group(5), 16))
    return dict(figs=figs, cons=cons, capas=capas, grupos=grupos)


def punto_con(f, pt):
    """Punto de conexión (0 N, 1 E, 2 S, 3 O) de una figura simple (rectángulo, proceso...)."""
    cx, cy = f["x"] + f["l"] // 2, f["y"] + f["a"] // 2
    return [(cx, f["y"]), (f["x"] + f["l"], cy), (cx, f["y"] + f["a"]), (f["x"], cy)][pt]


def tramo_dentro(p, q, f, margen=0):
    """¿El tramo ortogonal pq pisa el interior de la figura f (con margen)?"""
    x0, x1 = sorted((p[0], q[0]))
    y0, y1 = sorted((p[1], q[1]))
    return x1 > f["x"] - margen and x0 < f["x"] + f["l"] + margen and y1 > f["y"] - margen and y0 < f["y"] + f["a"] + margen


def esquinas(ruta):
    return max(0, len(ruta) - 2)


def segmentos_ortogonales(ruta):
    return all(a[0] == b[0] or a[1] == b[1] for a, b in zip(ruta, ruta[1:]))


# ---------------------------------------------------------------- partes del anfitrión

def parte_enrutado(A):
    # un obstáculo entre dos figuras: la ruta lo rodea
    o = A.cmds("agregar rect 0 0 112 64 A", "agregar rect 400 0 112 64 B", "agregar rect 200 -20 96 100 Obstaculo",
               "conectar 1 1 2 3 angulo", "conectar 1 2 2 2 angulo")
    I = leer_info(o)
    f = I["figs"]
    for cid, (p0, p1) in ((4, (punto_con(f[1], 1), punto_con(f[2], 3))), (5, (punto_con(f[1], 2), punto_con(f[2], 2)))):
        c = I["cons"][cid]
        verificar(segmentos_ortogonales(c["ruta"]), f"conector {cid}: todos los tramos son horizontales o verticales {c['ruta']}")
        verificar(c["ruta"][0] == p0 and c["ruta"][-1] == p1, f"conector {cid}: empieza y acaba en los puntos de conexión ({c['ruta'][0]}, {c['ruta'][-1]})")
        malos = [(a, b) for a, b in zip(c["ruta"], c["ruta"][1:]) if tramo_dentro(a, b, f[3])]
        verificar(not malos, f"conector {cid}: no atraviesa el obstáculo ({malos})")
        verificar(esquinas(c["ruta"]) <= 6, f"conector {cid}: pocas esquinas ({esquinas(c['ruta'])})")
    # sin obstáculo, la ruta es la sencilla (dos esquinas como mucho)
    o = A.cmds("agregar rect 0 0 112 64 A", "agregar rect 300 160 112 64 B", "conectar 1 2 2 0 angulo")
    c = leer_info(o)["cons"][3]
    verificar(esquinas(c["ruta"]) <= 2 and segmentos_ortogonales(c["ruta"]), f"sin obstáculos la ruta es sencilla ({c['ruta']})")
    # varios obstáculos en fila y un conector que debe dar la vuelta por arriba o por abajo
    o = A.cmds("agregar rect 0 100 80 64 A", "agregar rect 600 100 80 64 B", "agregar rect 160 40 80 190 M1", "agregar rect 300 -20 80 190 M2", "agregar rect 440 40 80 190 M3",
               "conectar 1 1 2 3 angulo")
    I = leer_info(o)
    c = I["cons"][6]
    malos = [(a, b) for a, b in zip(c["ruta"], c["ruta"][1:]) for k in (3, 4, 5) if tramo_dentro(a, b, I["figs"][k])]
    verificar(not malos and segmentos_ortogonales(c["ruta"]), f"tres obstáculos seguidos: la ruta los esquiva ({c['ruta']})")
    verificar(esquinas(c["ruta"]) <= 8, f"tres obstáculos seguidos: no se llena de esquinas ({esquinas(c['ruta'])})")
    # al mover una figura, la ruta se recalcula y sigue sin atravesarla
    o = A.cmds("agregar rect 0 0 112 64 A", "agregar rect 400 0 112 64 B", "agregar rect 200 200 96 64 C", "conectar 1 1 2 3 angulo", "mover 3 0 -180")
    I = leer_info(o)
    c = I["cons"][4]
    malos = [(a, b) for a, b in zip(c["ruta"], c["ruta"][1:]) if tramo_dentro(a, b, I["figs"][3])]
    verificar(I["figs"][3]["y"] == 20 and not malos, f"al mover C hacia el conector, este lo esquiva ({c['ruta']})")


def parte_saltos_y_etiquetas(A, trab):
    # un conector horizontal y otro vertical que se cruzan: el horizontal salta
    o = A.cmds("agregar rect 0 100 80 48 A", "agregar rect 400 100 80 48 B", "agregar rect 200 0 80 48 C", "agregar rect 200 300 80 48 D",
               "conectar 1 1 2 3 angulo", "conectar 3 2 4 0 angulo")
    I = leer_info(o)
    hor, ver = I["cons"][5], I["cons"][6]
    verificar(segmentos_ortogonales(hor["ruta"]) and segmentos_ortogonales(ver["ruta"]), "los dos conectores son ortogonales")
    verificar(hor["saltos"] + ver["saltos"] == 1, f"el cruce de los dos conectores hace un salto ({hor['saltos']}+{ver['saltos']})")
    verificar(hor["saltos"] == 1, "salta el conector de tramos horizontales (por encima del vertical)")
    # sin cruce no hay salto
    o = A.cmds("agregar rect 0 100 80 48 A", "agregar rect 400 100 80 48 B", "agregar rect 200 300 80 48 D", "agregar rect 200 400 80 48 E", "conectar 1 1 2 3 angulo", "conectar 3 2 4 0 angulo")
    verificar(sum(k["saltos"] for k in leer_info(o)["cons"].values()) == 0, "sin cruce no hay saltos")
    # SVG: la poligonal del que salta lleva los puntos del arco
    svg = os.path.join(trab, "saltos.svg")
    A.correr("--cmd", "agregar rect 0 100 80 48 A", "--cmd", "agregar rect 400 100 80 48 B", "--cmd", "agregar rect 200 0 80 48 C", "--cmd", "agregar rect 200 300 80 48 D",
             "--cmd", "conectar 1 1 2 3 angulo", "--cmd", "conectar 3 2 4 0 angulo", "--svg", svg)
    raiz = ET.parse(svg).getroot()
    ns = "{http://www.w3.org/2000/svg}"
    pts = [len(p.get("points").split()) for p in raiz.iter(ns + "polyline")]
    verificar(max(pts) >= 7, f"SVG: el conector que salta lleva los puntos del arco ({pts})")
    # etiquetas: siguen a la línea
    base = ["--cmd", "agregar rect 0 0 112 64 A", "--cmd", "agregar rect 400 0 112 64 B", "--cmd", "conectar 1 1 2 3 recto", "--cmd", "etiqueta 3 Si acepta"]
    svg1, svg2 = os.path.join(trab, "etq1.svg"), os.path.join(trab, "etq2.svg")
    A.correr(*base, "--svg", svg1)
    A.correr(*base, "--cmd", "mover 2 0 200", "--svg", svg2)

    def pos_texto(f):
        r = ET.parse(f).getroot()
        for t in r.iter(ns + "text"):
            if "".join(t.itertext()) == "Si acepta":
                return int(float(t.get("x"))), int(float(t.get("y")))
        return None

    p1, p2 = pos_texto(svg1), pos_texto(svg2)
    verificar(p1 is not None and p2 is not None, f"SVG: la etiqueta del conector está ({p1}, {p2})")
    verificar(p1[1] < p2[1] - 40, f"al mover la figura B hacia abajo, la etiqueta baja con la línea ({p1} -> {p2})")
    o = A.cmds(*[b for b in base[1::2]])
    verificar(leer_info(o)["cons"][3]["etq"] == "Si acepta", "la etiqueta se guarda en el conector")


def centro(f):
    return f["x"] + f["l"] / 2, f["y"] + f["a"] / 2


def parte_organizar(A):
    # árbol: raíz, tres hijos y dos nietos bajo el segundo
    cmds = ["agregar rect 500 500 112 64 raiz", "agregar rect 0 0 112 64 h1", "agregar rect 50 700 112 64 h2", "agregar rect 900 30 112 64 h3",
            "agregar rect 10 10 112 64 n1", "agregar rect 400 400 112 64 n2",
            "conectar 1 2 2 0 recto", "conectar 1 2 3 0 recto", "conectar 1 2 4 0 recto", "conectar 3 2 5 0 recto", "conectar 3 2 6 0 recto"]
    I = leer_info(A.cmds(*cmds, "organizar arbol"))
    f = I["figs"]
    verificar(f[2]["y"] == f[3]["y"] == f[4]["y"] and f[1]["y"] < f[2]["y"], "árbol: los tres hijos en el mismo nivel, debajo de la raíz")
    verificar(f[5]["y"] == f[6]["y"] and f[5]["y"] > f[3]["y"], "árbol: los nietos un nivel más abajo")
    verificar(f[2]["x"] < f[3]["x"] < f[4]["x"], "árbol: los hijos van en el orden en que se crearon")
    verificar(abs(centro(f[1])[0] - (centro(f[2])[0] + centro(f[4])[0]) / 2) <= 1, "árbol: la raíz queda centrada sobre sus hijos")
    verificar(abs(centro(f[3])[0] - (centro(f[5])[0] + centro(f[6])[0]) / 2) <= 1, "árbol: el segundo hijo queda centrado sobre sus dos hijos")
    ordenadas = sorted([f[5], f[6]], key=lambda q: q["x"])
    verificar(ordenadas[1]["x"] - (ordenadas[0]["x"] + ordenadas[0]["l"]) >= 16, "árbol: los nietos no se pisan")
    verificar(f[3]["x"] - (f[2]["x"] + f[2]["l"]) >= 16 and f[4]["x"] - (f[3]["x"] + f[3]["l"]) >= 16, "árbol: los hijos no se pisan")
    verificar(f[2]["y"] - (f[1]["y"] + f[1]["a"]) >= 32, "árbol: hay separación entre niveles")
    # izquierda a derecha
    I = leer_info(A.cmds(*cmds, "organizar arbol-h"))
    f = I["figs"]
    verificar(f[1]["x"] < f[2]["x"] == f[3]["x"] == f[4]["x"] and f[5]["x"] == f[6]["x"] > f[3]["x"], "árbol de izquierda a derecha: un nivel por columna")
    verificar(abs(centro(f[1])[1] - (centro(f[2])[1] + centro(f[4])[1]) / 2) <= 1, "árbol de izquierda a derecha: la raíz centrada junto a sus hijos")
    # solo la selección: lo que no se elige no se mueve
    I0 = leer_info(A.cmds(*cmds))
    I = leer_info(A.cmds(*cmds, "sel 2 3 4", "organizar arbol sel"))
    verificar(I["figs"][1]["x"] == I0["figs"][1]["x"] and I["figs"][5]["y"] == I0["figs"][5]["y"], "organizar la selección no mueve lo que no se eligió")
    # bloqueada: no se mueve
    I = leer_info(A.cmds(*cmds, "bloquear 5", "organizar arbol"))
    verificar(I["figs"][5]["x"] == I0["figs"][5]["x"] and I["figs"][5]["y"] == I0["figs"][5]["y"], "una figura bloqueada no se mueve al organizar")
    # flujo con un ciclo: inicio -> a -> decisión -> b -> fin y decisión -> c -> a (retroceso)
    fl = ["agregar rect 300 300 100 50 ini", "agregar rect 10 10 100 50 a", "agregar rect 500 20 100 50 dec", "agregar rect 40 400 100 50 b",
          "agregar rect 700 700 100 50 fin", "agregar rect 90 90 100 50 c",
          "conectar 1 2 2 0 angulo", "conectar 2 2 3 0 angulo", "conectar 3 2 4 0 angulo", "conectar 4 2 5 0 angulo", "conectar 3 1 6 0 angulo", "conectar 6 3 2 1 angulo"]
    I = leer_info(A.cmds(*fl, "organizar flujo"))
    f = I["figs"]
    verificar(f[1]["y"] < f[2]["y"] < f[3]["y"] < f[4]["y"] < f[5]["y"], "flujo: la secuencia principal baja capa por capa")
    verificar(f[6]["y"] > f[3]["y"], "flujo: la rama del ciclo va en una capa posterior a la decisión")
    verificar(f[4]["y"] == f[6]["y"], "flujo: figuras de la misma capa en la misma altura")
    cajas = list(f.values())
    pisan = [(a["id"], b["id"]) for i, a in enumerate(cajas) for b in cajas[i + 1:]
             if a["x"] < b["x"] + b["l"] and b["x"] < a["x"] + a["l"] and a["y"] < b["y"] + b["a"] and b["y"] < a["y"] + a["a"]]
    verificar(not pisan, f"flujo: ninguna figura pisa a otra ({pisan})")
    I = leer_info(A.cmds(*fl, "organizar flujo-h"))
    f = I["figs"]
    verificar(f[1]["x"] < f[2]["x"] < f[3]["x"] < f[4]["x"] < f[5]["x"], "flujo de izquierda a derecha: la secuencia avanza por columnas")
    # círculo: todos a la misma distancia del centro, repartidos
    I = leer_info(A.cmds(*fl, "organizar circulo"))
    f = list(I["figs"].values())
    cx = sum(centro(q)[0] for q in f) / len(f)
    cy = sum(centro(q)[1] for q in f) / len(f)
    r = [((centro(q)[0] - cx) ** 2 + (centro(q)[1] - cy) ** 2) ** 0.5 for q in f]
    verificar(max(r) - min(r) <= 3 and min(r) > 80, f"círculo: radios iguales ({min(r):.1f}..{max(r):.1f})")
    verificar(len({(q["x"], q["y"]) for q in f}) == len(f), "círculo: cada figura en un sitio distinto")


def parte_guias(A):
    # alinear bordes: B a 3 de alinearse con la izquierda de A
    o = A.correr("--cmd", "agregar rect 0 0 100 50 A", "--cmd", "agregar rect 300 200 100 50 B", "--cmd", "mover 2 -297 0")
    m = re.search(r"mover 2 ajuste (-?\d+) (-?\d+) guias (\d+) en (-?\d+) (-?\d+)", o)
    verificar(m and int(m.group(4)) == 0 and int(m.group(1)) == -3, f"guías: el borde izquierdo de B se alinea con el de A ({m.group(0) if m else o[-120:]})")
    verificar(int(m.group(3)) >= 1 and re.search(r"arara: guia 0,", o), "guías: sale la línea de alineación")
    # centros: B (60 de ancho) a 3 de que su centro coincida con el de A
    o = A.correr("--cmd", "agregar rect 0 0 100 50 A", "--cmd", "agregar rect 300 200 60 50 B", "--cmd", "mover 2 -277 0")
    m = re.search(r"mover 2 ajuste (-?\d+) (-?\d+) guias (\d+) en (-?\d+) (-?\d+)", o)
    verificar(m and int(m.group(4)) == 20 and int(m.group(1)) == -3, f"guías: el centro de B se alinea con el de A ({m.group(0) if m else o[-120:]})")
    # lejos: no hay ajuste
    o = A.correr("--cmd", "agregar rect 0 0 100 50 A", "--cmd", "agregar rect 300 200 100 50 B", "--cmd", "mover 2 -150 -77")
    m = re.search(r"mover 2 ajuste (-?\d+) (-?\d+) guias (\d+)", o)
    verificar(m and m.group(1) == "0" and m.group(2) == "0", f"guías: sin figuras cerca no hay ajuste ({m.group(0) if m else o[-100:]})")
    # igualar separaciones: A y B en fila con hueco 40; C a 37 de B -> 40
    o = A.correr("--cmd", "agregar rect 0 0 100 50 A", "--cmd", "agregar rect 140 0 100 50 B", "--cmd", "agregar rect 400 300 100 50 C",
                 "--cmd", "mover 3 -123 -300")
    m = re.search(r"mover 3 ajuste (-?\d+) (-?\d+) guias (\d+) en (-?\d+) (-?\d+)", o)
    verificar(m and int(m.group(4)) == 280 and int(m.group(5)) == 0, f"guías: la separación con B pasa a ser la misma que entre A y B (x=280: {m.group(0) if m else o[-120:]})")


def parte_capas_grupos(A, trab):
    base = ["--cmd", "agregar rect 0 0 100 50 uno", "--cmd", "agregar rect 200 0 100 50 dos", "--cmd", "agregar rect 400 0 100 50 tres", "--cmd", "capa+ Notas",
            "--cmd", "capa-de 2 1"]
    # ocultar capa: la figura desaparece del SVG y del PNG, y de los límites
    svg1, svg2 = os.path.join(trab, "capas1.svg"), os.path.join(trab, "capas2.svg")
    A.correr(*base, "--svg", svg1)
    A.correr(*base, "--cmd", "capa-vis 1 0", "--svg", svg2)

    def textos(f):
        r = ET.parse(f).getroot()
        return ["".join(t.itertext()) for t in r.iter("{http://www.w3.org/2000/svg}text")]

    verificar(sorted(textos(svg1)) == ["dos", "tres", "uno"], f"capas: con todo visible salen las tres figuras ({textos(svg1)})")
    verificar(sorted(textos(svg2)) == ["tres", "uno"], f"capas: la capa oculta no se dibuja ({textos(svg2)})")
    I = leer_info(A.correr(*base, "--cmd", "info"))
    verificar(len(I["capas"]) == 2 and I["figs"][2]["capa"] == 1 and I["figs"][1]["capa"] == 0, "capas: la figura va en la capa elegida")
    # orden de capas: subir/bajar cambia el índice de las figuras
    I = leer_info(A.correr(*base, "--cmd", "capa-subir 0 1", "--cmd", "info"))
    verificar(I["figs"][2]["capa"] == 0 and I["figs"][1]["capa"] == 1 and I["capas"][0]["nombre"] == "Notas", "capas: cambiar el orden mueve las figuras con su capa")
    # borrar capa: sus figuras pasan a la anterior
    I = leer_info(A.correr(*base, "--cmd", "capa-borrar 1", "--cmd", "info"))
    verificar(len(I["capas"]) == 1 and I["figs"][2]["capa"] == 0, "capas: al borrar una capa sus figuras pasan a la primera")
    # bloquear la capa: organizar no la toca
    cmds = ["agregar rect 0 0 100 50 a", "agregar rect 500 400 100 50 b", "agregar rect 90 90 100 50 c", "conectar 1 2 2 0 recto", "conectar 1 2 3 0 recto", "capa+ Fija", "capa-de 3 1", "capa-bloq 1 1"]
    I0 = leer_info(A.cmds(*cmds))
    I = leer_info(A.cmds(*cmds, "organizar arbol"))
    verificar((I["figs"][3]["x"], I["figs"][3]["y"]) == (I0["figs"][3]["x"], I0["figs"][3]["y"]) and (I["figs"][2]["x"], I["figs"][2]["y"]) != (I0["figs"][2]["x"], I0["figs"][2]["y"]),
              "capas: lo de una capa bloqueada no se mueve y lo demás sí")
    # grupos
    o = A.cmds("agregar rect 0 0 100 50 a", "agregar rect 200 0 100 50 b", "agregar rect 400 0 100 50 c", "agrupar 1 2", "grupo-estilo 1 ff00aa88 ff224466")
    I = leer_info(o)
    verificar(I["figs"][1]["grupo"] == I["figs"][2]["grupo"] == 1 and I["figs"][3]["grupo"] == 0, "grupos: dos figuras agrupadas y la tercera suelta")
    verificar(I["figs"][1]["relleno"] == 0xFF00AA88 == I["figs"][2]["relleno"] and I["figs"][3]["relleno"] != 0xFF00AA88, "grupos: el estilo del grupo llega a sus figuras")
    verificar(I["grupos"][1]["marco"] == 1 and I["grupos"][1]["linea"] == 0xFF224466, "grupos: el grupo guarda su propio estilo")
    I = leer_info(A.cmds("agregar rect 0 0 100 50 a", "agregar rect 200 0 100 50 b", "agrupar 1 2", "desagrupar 1"))
    verificar(not I["grupos"] and I["figs"][1]["grupo"] == 0, "grupos: desagrupar los deshace")
    # formato: v2 solo cuando hace falta
    f2 = os.path.join(trab, "v2.arara")
    A.correr(*base, "--cmd", "agrupar 1 3", "--cmd", "bloquear 3", "--guardar", f2)
    doc = json.load(open(f2, encoding="utf-8"))
    verificar(doc["arara"] == 2 and len(doc["paginas"][0]["capas"]) == 2 and doc["paginas"][0]["grupos"][0]["id"] == 1, "formato: con capas y grupos se guarda «arara»: 2")
    figs = doc["paginas"][0]["figuras"]
    verificar(figs[2].get("bloqueada") is True and figs[1].get("capa") == 1 and figs[0].get("grupo") == 1, "formato: la capa, el grupo y el bloqueo de cada figura")
    r = A.correr("--abrir", f2, "--info")
    verificar("1 paginas, 3 figuras, 0 conectores" in r, "formato: el archivo 2 se vuelve a abrir")
    f2b = os.path.join(trab, "v2b.arara")
    A.correr("--abrir", f2, "--guardar", f2b)
    verificar(json.load(open(f2b, encoding="utf-8")) == doc, "formato: abrir y guardar un archivo 2 lo deja igual")
    for nom in ("flujo", "red", "organigrama"):
        dst = os.path.join(trab, nom + ".rt.arara")
        A.correr("--abrir", os.path.join(EJEMPLOS, nom + ".arara"), "--guardar", dst)
        verificar(open(dst, "rb").read() == open(os.path.join(EJEMPLOS, nom + ".arara"), "rb").read(), f"formato: el ejemplo {nom}.arara (formato 1) se lee y se guarda idéntico")
    # un archivo con «arara»: 3 (futuro) se rechaza sin romper nada
    malo = os.path.join(trab, "futuro.arara")
    open(malo, "w").write('{"arara": 3, "paginas": [{"nombre": "x", "figuras": [], "conectores": []}]}')
    r = subprocess.run([A.exe, "--abrir", malo], capture_output=True, env=ENV, cwd=trab)
    verificar(r.returncode != 0, "formato: un «arara»: 3 desconocido se rechaza")


PLANTILLAS = {"flujo": (6, 6), "organigrama": (10, 9), "red": (7, 6), "plano": (25, 0), "mapa": (16, 15), "cronograma": (16, 5), "gantt": (15, 0)}


def parte_plantillas(A, trab):
    for nom, (nf, nc) in PLANTILLAS.items():
        png = os.path.join(trab, f"pl-{nom}.png")
        arch = os.path.join(trab, f"pl-{nom}.arara")
        out = A.correr("--cmd", f"plantilla {nom}", "--png", png, "--guardar", arch)
        verificar(f"plantilla {nom} {nf} figuras {nc} conectores" in out, f"plantilla {nom}: {nf} figuras y {nc} conectores ({out.strip()[:90]})")
        verificar(os.path.getsize(png) > 1500, f"plantilla {nom}: se dibuja (PNG de {os.path.getsize(png)} bytes)")
        r = A.correr("--abrir", arch, "--info")
        verificar(f"1 paginas, {nf} figuras, {nc} conectores" in r, f"plantilla {nom}: el archivo guardado se vuelve a abrir")
    # el plano usa dos capas (paredes y mobiliario)
    I = leer_info(A.correr("--abrir", os.path.join(trab, "pl-plano.arara"), "--cmd", "info"))
    verificar(len(I["capas"]) == 2, "plantilla plano: dos capas (paredes y mobiliario)")
    # el organigrama sale organizado: hijos de un mismo nivel alineados
    I = leer_info(A.correr("--abrir", os.path.join(trab, "pl-organigrama.arara"), "--cmd", "info"))
    ys = sorted({f["y"] for f in I["figs"].values()})
    verificar(len(ys) == 3, f"plantilla organigrama: tres niveles ({ys})")
    # Gantt a medida: las barras siguen las fechas (14 unidades por día)
    o = A.cmds("gantt Uno;2026-12-01;2026-12-05|Dos;2026-12-04;2026-12-13|Tres;2026-12-20;2026-12-20")
    I = leer_info(o)
    barras = sorted([f for f in I["figs"].values() if f["tipo"] == "redond"], key=lambda f: f["y"])
    verificar(len(barras) == 3, f"gantt: una barra por tarea ({len(barras)})")
    verificar([b["l"] for b in barras] == [5 * 14, 10 * 14, 1 * 14], f"gantt: el ancho de cada barra son sus días por 14 ({[b['l'] for b in barras]})")
    verificar(barras[1]["x"] - barras[0]["x"] == 3 * 14 and barras[2]["x"] - barras[0]["x"] == 19 * 14, "gantt: la posición de cada barra es su día de inicio por 14")
    nombres = sorted([f for f in I["figs"].values() if f["tipo"] == "texto"], key=lambda f: f["y"])
    verificar([n["texto"] for n in nombres] == ["Uno", "Dos", "Tres"], "gantt: los nombres de las tareas, una fila cada uno")
    verificar("04/12" in " ".join(f["texto"] for f in I["figs"].values()), "gantt: la cabecera lleva las semanas")


def parte_temas(A):
    base = ["agregar proceso 0 0 100 50 p", "agregar decision 200 0 100 60 d", "agregar inicio 400 0 100 50 i", "agregar texto 0 200 100 30 t", "agregar proceso 0 100 100 50 p2",
            "conectar 1 1 2 3 recto"]
    vistos = set()
    for t in range(6):
        I = leer_info(A.cmds(*base, f"tema {t}"))
        f, c = I["figs"], I["cons"][6]
        verificar(f[1]["relleno"] == f[5]["relleno"] and f[1]["linea"] == f[5]["linea"], f"tema {t}: las figuras del mismo tipo comparten estilo")
        verificar(len({f[1]["relleno"], f[2]["relleno"], f[3]["relleno"]}) == 3, f"tema {t}: proceso, decisión e inicio se distinguen")
        verificar(f[4]["relleno"] != f[1]["relleno"] and (f[4]["relleno"] >> 24) == 0, f"tema {t}: el texto suelto no se recolorea")
        vistos.add((f[1]["relleno"], f[1]["linea"], c["linea"]))
    verificar(len(vistos) == 6, f"los seis temas fijos son distintos entre sí ({len(vistos)})")
    I = leer_info(A.cmds(*base, "tema 6"))
    f = I["figs"]
    verificar(f[1]["relleno"] == f[5]["relleno"] and f[1]["relleno"] >> 24 == 0xFF and (f[1]["relleno"], f[1]["linea"]) not in {(v[0], v[1]) for v in vistos},
              "tema del color del sistema: sale de su acento, distinto de los demás")


# ---------------------------------------------------------------- draw.io y vsdx

def drawio_xml():
    """Un diagrama como los que guarda diagrams.net: figuras con estilos, un contenedor con un hijo, conectores con puntos y etiquetas, dos capas."""
    return """<mxGraphModel dx="1000" dy="600" grid="1" gridSize="10" page="1" pageWidth="827" pageHeight="1169">
  <root>
    <mxCell id="0"/>
    <mxCell id="1" parent="0"/>
    <mxCell id="L2" value="Notas" parent="0"/>
    <mxCell id="a" value="Inicio" style="rounded=1;whiteSpace=wrap;html=1;fillColor=#dae8fc;strokeColor=#6c8ebf;strokeWidth=3;" vertex="1" parent="1">
      <mxGeometry x="40" y="40" width="120" height="60" as="geometry"/>
    </mxCell>
    <mxCell id="b" value="¿Listo?&lt;br&gt;&lt;b&gt;seguro&lt;/b&gt;" style="rhombus;whiteSpace=wrap;html=1;fillColor=#fff2cc;strokeColor=#d6b656;" vertex="1" parent="1">
      <mxGeometry x="260" y="30" width="140" height="80" as="geometry"/>
    </mxCell>
    <mxCell id="c" value="Fin" style="ellipse;whiteSpace=wrap;html=1;fillColor=none;strokeColor=#b85450;" vertex="1" parent="1">
      <mxGeometry x="520" y="40" width="100" height="60" as="geometry"/>
    </mxCell>
    <mxCell id="d" value="Datos" style="shape=cylinder3;whiteSpace=wrap;html=1;boundedLbl=1;backgroundOutline=1;size=15;fillColor=#d5e8d4;strokeColor=#82b366;" vertex="1" parent="1">
      <mxGeometry x="270" y="200" width="80" height="100" as="geometry"/>
    </mxCell>
    <mxCell id="e" value="Rótulo suelto" style="text;html=1;strokeColor=none;fillColor=none;align=center;verticalAlign=middle;whiteSpace=wrap;" vertex="1" parent="1">
      <mxGeometry x="40" y="200" width="120" height="30" as="geometry"/>
    </mxCell>
    <mxCell id="f" value="Router" style="shape=mxgraph.cisco.routers.router;html=1;" vertex="1" parent="1">
      <mxGeometry x="520" y="200" width="90" height="60" as="geometry"/>
    </mxCell>
    <mxCell id="g" value="Contenedor" style="rounded=0;whiteSpace=wrap;html=1;fillColor=#f5f5f5;" vertex="1" parent="1">
      <mxGeometry x="40" y="340" width="300" height="140" as="geometry"/>
    </mxCell>
    <mxCell id="h" value="Dentro" style="rounded=0;whiteSpace=wrap;html=1;" vertex="1" parent="g">
      <mxGeometry x="20" y="40" width="90" height="50" as="geometry"/>
    </mxCell>
    <mxCell id="n" value="Nota capa 2" style="rounded=1;whiteSpace=wrap;html=1;" vertex="1" parent="L2">
      <mxGeometry x="420" y="340" width="120" height="50" as="geometry"/>
    </mxCell>
    <mxCell id="e1" value="sí" style="edgeStyle=orthogonalEdgeStyle;rounded=0;html=1;strokeColor=#333333;strokeWidth=2;exitX=1;exitY=0.5;entryX=0;entryY=0.5;" edge="1" parent="1" source="a" target="b">
      <mxGeometry relative="1" as="geometry"/>
    </mxCell>
    <mxCell id="e2" value="" style="endArrow=none;startArrow=classic;html=1;" edge="1" parent="1" source="b" target="c">
      <mxGeometry relative="1" as="geometry">
        <Array as="points"><mxPoint x="460" y="150"/></Array>
      </mxGeometry>
    </mxCell>
    <mxCell id="e3" value="suelto" style="html=1;" edge="1" parent="1">
      <mxGeometry relative="1" as="geometry">
        <mxPoint x="100" y="560" as="sourcePoint"/>
        <mxPoint x="300" y="620" as="targetPoint"/>
      </mxGeometry>
    </mxCell>
    <mxCell id="e4" value="" style="edgeStyle=orthogonalEdgeStyle;html=1;" edge="1" parent="1" source="b" target="d">
      <mxGeometry relative="1" as="geometry"/>
    </mxCell>
    <mxCell id="e4l" value="datos" style="edgeLabel;html=1;" vertex="1" connectable="0" parent="e4">
      <mxGeometry x="-0.2" relative="1" as="geometry"><mxPoint as="offset"/></mxGeometry>
    </mxCell>
  </root>
</mxGraphModel>
"""


def drawio_comprimido(xml):
    """Como diagrams.net: encodeURIComponent, deflate crudo y base64."""
    cod = urllib.parse.quote(xml, safe="-_.!~*'()")
    c = zlib.compressobj(9, zlib.DEFLATED, -15)
    return base64.b64encode(c.compress(cod.encode()) + c.flush()).decode()


def parte_drawio(A, trab):
    xml = drawio_xml()
    sin = os.path.join(trab, "hecho.drawio")
    open(sin, "w", encoding="utf-8").write(f'<?xml version="1.0" encoding="UTF-8"?>\n<mxfile host="app.diagrams.net"><diagram id="x" name="Mi página">{xml}</diagram></mxfile>\n')
    con = os.path.join(trab, "hecho-z.drawio")
    open(con, "w", encoding="utf-8").write(f'<mxfile host="app.diagrams.net"><diagram id="x" name="Mi página">{drawio_comprimido(xml)}</diagram></mxfile>')
    solo = os.path.join(trab, "modelo.drawio")
    open(solo, "w", encoding="utf-8").write(xml)
    refs = None
    for nom, arch in (("sin comprimir", sin), ("comprimido", con), ("solo el modelo", solo)):
        out = A.correr("--abrir", arch, "--cmd", "info")
        I = leer_info(out)
        f, c = I["figs"], I["cons"]
        verificar(len(f) == 9 and len(c) == 4, f".drawio {nom}: 9 figuras y 4 conectores ({len(f)}, {len(c)})")
        por_texto = {q["texto"].split("|")[0]: q for q in f.values()}
        inicio = por_texto["Inicio"]
        verificar((inicio["x"], inicio["y"], inicio["l"], inicio["a"], inicio["tipo"]) == (40, 40, 120, 60, "redond"), f".drawio {nom}: rectángulo redondeado con su posición y tamaño ({inicio})")
        verificar(inicio["relleno"] == 0xFFDAE8FC and inicio["linea"] == 0xFF6C8EBF, f".drawio {nom}: colores de relleno y línea ({inicio['relleno']:08x} {inicio['linea']:08x})")
        verificar(por_texto["¿Listo?"]["tipo"] == "rombo" and "|" in por_texto["¿Listo?"]["texto"] and "seguro" in por_texto["¿Listo?"]["texto"] and "<" not in por_texto["¿Listo?"]["texto"],
                  f".drawio {nom}: rombo con el texto HTML pasado a texto plano con salto ({por_texto['¿Listo?']['texto']})")
        verificar(por_texto["Fin"]["tipo"] == "elipse" and por_texto["Fin"]["relleno"] >> 24 == 0, f".drawio {nom}: elipse sin relleno")
        verificar(por_texto["Datos"]["tipo"] == "bd", f".drawio {nom}: cilindro como base de datos")
        verificar(por_texto["Rótulo suelto"]["tipo"] == "texto", f".drawio {nom}: texto suelto")
        verificar(por_texto["Router"]["tipo"] == "rect" and "forma no admitida" in por_texto["Router"]["texto"], f".drawio {nom}: la forma sin equivalente es un rectángulo con aviso ({por_texto['Router']['texto']})")
        verificar((por_texto["Dentro"]["x"], por_texto["Dentro"]["y"]) == (60, 380), f".drawio {nom}: lo que está dentro de un contenedor suma su posición ({por_texto['Dentro']['x']},{por_texto['Dentro']['y']})")
        verificar(por_texto["Nota capa 2"]["capa"] == 1 and len(I["capas"]) == 2 and I["capas"][1]["nombre"] == "Notas", f".drawio {nom}: las capas de draw.io pasan a capas")
        ids = {q["texto"]: q["id"] for q in f.values()}
        e1 = [k for k in c.values() if k["de"] == ids["Inicio"]][0]
        verificar(e1["tipo"] == "angulo" and e1["etq"] == "sí" and e1["grosor"] == 2 and e1["linea"] == 0xFF333333 and (e1["pde"], e1["pa"]) == (1, 3),
                  f".drawio {nom}: conector ortogonal con etiqueta, grosor, color y puntos de salida y entrada ({e1})")
        e2 = [k for k in c.values() if k["a"] == ids["Fin"]][0]
        verificar((460, 150) in e2["ruta"], f".drawio {nom}: el punto intermedio del conector se conserva ({e2['ruta']})")
        e3 = [k for k in c.values() if k["de"] == 0][0]
        verificar(e3["ruta"][0] == (100, 560) and e3["ruta"][-1] == (300, 620) and e3["etq"] == "suelto", f".drawio {nom}: conector con extremos sueltos ({e3['ruta']})")
        e4 = [k for k in c.values() if k["a"] == ids["Datos"]][0]
        verificar(e4["etq"] == "datos", f".drawio {nom}: la etiqueta que es un hijo del conector ({e4['etq']})")
        info = [(q["tipo"], q["x"], q["y"], q["l"], q["a"], q["texto"]) for q in f.values()]
        if refs is None:
            refs = info
        else:
            verificar(info == refs, f".drawio {nom}: el mismo resultado que el sin comprimir")
    # el aviso se cuenta
    out = A.correr("--abrir", sin, "--info")
    verificar("arara: avisos 1" in out, f".drawio: el aviso de la forma sin equivalente se cuenta ({out.strip()[-60:]})")
    # ida y vuelta Arara -> .drawio -> Arara: exacta (ejemplos, plantillas con capas y un diagrama con grupos, etiquetas y bloqueos)
    fuentes = [os.path.join(EJEMPLOS, n + ".arara") for n in ("flujo", "red", "organigrama")]
    for nom in PLANTILLAS:
        fuentes.append(os.path.join(trab, f"pl-{nom}.arara"))
    fuentes.append(os.path.join(trab, "v2.arara"))
    for src in fuentes:
        nombre = os.path.basename(src)
        orig = A.correr("--abrir", src, "--cmd", "info")
        for z, flag in ((False, "--drawio"), (True, "--drawio-z")):
            dst = os.path.join(trab, nombre + (".z" if z else "") + ".drawio")
            A.correr("--abrir", src, flag, dst)
            vuelta = A.correr("--abrir", dst, "--cmd", "info")
            quitar = lambda s: [l for l in s.splitlines() if not l.startswith(("arara: pagina", "arara: avisos")) and "paginas," not in l]  # noqa: E731
            verificar(quitar(orig) == quitar(vuelta), f"ida y vuelta {nombre} por .drawio{' comprimido' if z else ''}: figuras, conectores, capas y grupos idénticos")
    # el XML exportado es válido y tiene lo que draw.io espera
    exp = os.path.join(trab, "exp.drawio")
    A.correr("--abrir", os.path.join(trab, "pl-plano.arara"), "--drawio", exp)
    raiz = ET.parse(exp).getroot()
    verificar(raiz.tag == "mxfile" and raiz.find("diagram") is not None, "export: <mxfile><diagram>")
    celdas = list(raiz.iter("mxCell"))
    ids = [c.get("id") for c in celdas]
    verificar(len(ids) == len(set(ids)) and "0" in ids and "1" in ids, "export: identificadores únicos con la raíz y la capa por defecto")
    verificar(all(c.get("parent") in ids for c in celdas if c.get("id") != "0"), "export: todos los padres existen")
    verificar(sum(1 for c in celdas if c.get("vertex") == "1") == 25, "export: una celda de vértice por figura")
    exp2 = os.path.join(trab, "exp-z.drawio")
    A.correr("--abrir", os.path.join(trab, "pl-flujo.arara"), "--drawio-z", exp2)
    d = ET.parse(exp2).getroot().find("diagram").text.strip()
    modelo = urllib.parse.unquote(zlib.decompress(base64.b64decode(d), -15).decode())
    m2 = ET.fromstring(modelo)
    verificar(m2.tag == "mxGraphModel" and len(list(m2.iter("mxCell"))) >= 14, "export comprimido: Python (zlib, base64, URL) lo descomprime a un mxGraphModel válido")
    aristas = [c for c in m2.iter("mxCell") if c.get("edge") == "1"]
    verificar(len(aristas) == 6 and all(c.get("source") and c.get("target") for c in aristas), "export: los conectores llevan source y target")


def vsdx_bytes(ruta):
    """Un .vsdx pequeño hecho aquí: tres formas (maestros Process, Decision y Terminator) y dos conectores pegados, página de 8,5 pulgadas de alto."""
    ns = 'xmlns="http://schemas.microsoft.com/office/visio/2012/main" xmlns:r="http://schemas.openxmlformats.org/officeDocument/2006/relationships"'
    pages = f'<?xml version="1.0"?><Pages {ns}><Page ID="0" Name="Flujo"><PageSheet><Cell N="PageWidth" V="11"/><Cell N="PageHeight" V="8.5"/></PageSheet></Page></Pages>'
    masters = (f'<?xml version="1.0"?><Masters {ns}><Master ID="2" NameU="Process"/><Master ID="3" NameU="Decision"/><Master ID="4" NameU="Terminator"/>'
               f'<Master ID="5" NameU="Dynamic connector"/></Masters>')

    def forma(i, m, x, y, w, h, texto, color):
        return (f'<Shape ID="{i}" Type="Shape" Master="{m}"><Cell N="PinX" V="{x}"/><Cell N="PinY" V="{y}"/><Cell N="Width" V="{w}"/><Cell N="Height" V="{h}"/>'
                f'<Cell N="LocPinX" V="{w / 2}"/><Cell N="LocPinY" V="{h / 2}"/><Cell N="FillForegnd" V="{color}"/><Cell N="LineColor" V="#333333"/>'
                f'<Text><cp IX="0"/>{texto}</Text></Shape>')

    def conector(i, x0, y0, x1, y1):
        return (f'<Shape ID="{i}" Type="Shape" Master="5"><Cell N="BeginX" V="{x0}"/><Cell N="BeginY" V="{y0}"/><Cell N="EndX" V="{x1}"/><Cell N="EndY" V="{y1}"/>'
                f'<Cell N="EndArrow" V="13"/></Shape>')

    shapes = (forma(1, 4, 2, 7, 1.5, 0.75, "Inicio", "#d5e8d4") + forma(2, 2, 5, 7, 1.5, 0.75, "Hacer", "#dae8fc") + forma(3, 3, 8, 7, 1.5, 1.0, "&#191;Bien?", "#fff2cc")
              + conector(4, 2.75, 7, 4.25, 7) + conector(5, 5.75, 7, 7.25, 7))
    connects = ('<Connects><Connect FromSheet="4" FromCell="BeginX" ToSheet="1" ToCell="PinX"/><Connect FromSheet="4" FromCell="EndX" ToSheet="2" ToCell="PinX"/>'
                '<Connect FromSheet="5" FromCell="BeginX" ToSheet="2" ToCell="PinX"/><Connect FromSheet="5" FromCell="EndX" ToSheet="3" ToCell="PinX"/></Connects>')
    pagina = f'<?xml version="1.0"?><PageContents {ns}><Shapes>{shapes}</Shapes>{connects}</PageContents>'
    with zipfile.ZipFile(ruta, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("[Content_Types].xml", '<?xml version="1.0"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/content-types"/>')
        z.writestr("visio/pages/pages.xml", pages)
        z.writestr("visio/pages/page1.xml", pagina)
        z.writestr("visio/masters/masters.xml", masters)


def parte_vsdx(A, trab):
    ruta = os.path.join(trab, "hecho.vsdx")
    vsdx_bytes(ruta)
    I = leer_info(A.correr("--abrir", ruta, "--cmd", "info"))
    f, c = I["figs"], I["cons"]
    verificar(len(f) == 3 and len(c) == 2, f".vsdx: tres formas y dos conectores ({len(f)}, {len(c)})")
    por = {q["texto"]: q for q in f.values()}
    verificar(por["Inicio"]["tipo"] == "inicio" and por["Hacer"]["tipo"] == "proceso" and por["¿Bien?"]["tipo"] == "decision", f".vsdx: los maestros dan el tipo de figura ({[q['tipo'] for q in f.values()]})")
    # Visio mide en pulgadas con el origen abajo a la izquierda: 96 unidades por pulgada y y invertida (página de 8,5 pulgadas)
    ini = por["Inicio"]
    verificar((ini["x"], ini["l"], ini["a"]) == (int(2 * 96 - 0.75 * 96), 144, 72) and ini["y"] == int(8.5 * 96 - 7 * 96 - 36), f".vsdx: posición y tamaño pasados a unidades del lienzo ({ini})")
    verificar(ini["relleno"] == 0xFFD5E8D4, ".vsdx: el color de relleno")
    verificar(all(k["tipo"] == "angulo" and k["de"] and k["a"] for k in c.values()), ".vsdx: los conectores quedan pegados a sus formas")
    k = [k for k in c.values() if k["de"] == por["Inicio"]["id"]][0]
    verificar(k["a"] == por["Hacer"]["id"] and (k["pde"], k["pa"]) == (1, 3), f".vsdx: el conector va del lado derecho de Inicio al izquierdo de Hacer ({k['pde']},{k['pa']})")


# ---------------------------------------------------------------- mosaico

def parte_mosaico(A, trab):
    # un diagrama grande: un organigrama, un Gantt de muchas tareas y dos figuras lejanas
    base = ["--cmd", "plantilla organigrama", "--cmd", "agregar rect 2200 1500 100 60 lejos"]
    hojas = {}
    for papel, (pw, ph) in (("a4", (11906, 16838)), ("a3", (16838, 23811)), ("carta", (12240, 15840))):
        pdf = os.path.join(trab, f"mosaico-{papel}.pdf")
        out = A.correr(*base, "--hoja", papel, "--mosaico", pdf)
        m = re.search(r"arara: mosaico (\S+) (\d+) columnas (\d+) filas (\d+) hojas", out)
        verificar(m is not None, f"mosaico {papel}: informa de las hojas ({out.strip()[-100:]})")
        cols, filas, n = int(m.group(2)), int(m.group(3)), int(m.group(4))
        info = pdf_validar.analizar(open(pdf, "rb").read())
        verificar(info["paginas"] == n == cols * filas and n > 1, f"mosaico {papel}: pdf_validar acepta el PDF de {n} hojas ({cols}x{filas}) ({info['paginas']})")
        hojas[papel] = n
        # las cuentas coinciden con las del cálculo (15 twips por unidad, 10 mm de margen y 38 unidades de solape)
        I = leer_info(A.correr(*base, "--cmd", "info"))
        xs = [f["x"] for f in I["figs"].values()] + [f["x"] + f["l"] for f in I["figs"].values()] + [p[0] for k in I["cons"].values() for p in k["ruta"]]
        ys = [f["y"] for f in I["figs"].values()] + [f["y"] + f["a"] for f in I["figs"].values()] + [p[1] for k in I["cons"].values() for p in k["ruta"]]
        w, h = max(xs) - min(xs) + 32, max(ys) - min(ys) + 32
        ancho_h, alto_h = (ph, pw) if w > h else (pw, ph)
        tl, ta = (ancho_h - 2 * 567) // 15, (alto_h - 2 * 567) // 15
        c = 1 if w <= tl else 1 + -(-(w - tl) // (tl - 38))
        r = 1 if h <= ta else 1 + -(-(h - ta) // (ta - 38))
        verificar((c, r) == (cols, filas), f"mosaico {papel}: {cols}x{filas} hojas coincide con el cálculo {(c, r)} (contenido {w}x{h})")
        verificar(abs(info["mediabox"][0] - ancho_h / 20) < 0.3 and abs(info["mediabox"][1] - alto_h / 20) < 0.3, f"mosaico {papel}: tamaño de hoja {info['mediabox']} (orientación según la forma del diagrama)")
        textos = b"".join(info["contenidos"])
        verificar(len(info["imagenes"]) >= 1 and textos.count(b" Do") == n, f"mosaico {papel}: cada hoja dibuja su trozo de diagrama ({textos.count(b' Do')} imágenes dibujadas)")
        verificar(b"Hoja 1,1 \\(1/%d\\)" % n in textos and b"Hoja %d,%d \\(%d/%d\\)" % (filas, cols, n, n) in textos, f"mosaico {papel}: rótulos «Hoja fila,columna (n/total)» en la primera y la última hoja")
        verificar(textos.count(b" l\nS") >= 8 * n, f"mosaico {papel}: marcas de corte en las esquinas de cada hoja")
        if cols > 1:
            verificar(b"1,2 >" in textos and b"< 1,1" in textos, f"mosaico {papel}: rótulos de unión con la hoja vecina")
    verificar(hojas["a3"] < hojas["a4"], f"mosaico: con A3 hacen falta menos hojas que con A4 ({hojas})")
    # un diagrama pequeño cabe en una sola hoja
    out = A.correr("--cmd", "plantilla flujo", "--mosaico", os.path.join(trab, "una.pdf"))
    verificar("1 columnas 1 filas 1 hojas" in out, "mosaico: un diagrama que cabe usa una sola hoja")
    verificar(pdf_validar.analizar(open(os.path.join(trab, "una.pdf"), "rb").read())["paginas"] == 1, "mosaico: la hoja única valida")


def violaciones_texto(out):
    """Líneas `arara: texto id lineas N partidas P fuera F` con alguna palabra partida sin necesidad o texto fuera de su caja."""
    r = re.findall(r"arara: texto (\d+) lineas (\d+) partidas (\d+) fuera (\d+)", out)
    return len(r), [(i, p, f) for i, n, p, f in r if int(p) or int(f)]


def parte_texto(A, trab):
    # las plantillas: ninguna palabra partida si cabe y ningún texto fuera de su caja
    for nom in PLANTILLAS:
        n, mal = violaciones_texto(A.correr("--cmd", f"plantilla {nom}", "--cmd", "textoinfo"))
        verificar(n > 0 and not mal, f"texto: plantilla {nom}: ninguna palabra partida y ningún texto fuera de su caja ({n} figuras, fallos {mal})")
    # la organización automática dimensiona las cajas según su texto (palabras largas en cajas estrechas)
    cmds = ["agregar proceso 0 0 64 32 Administracion general", "agregar decision 0 0 80 48 Comprobacion final", "agregar elipse 0 0 60 40 Contabilidad de clientes",
            "agregar persona 0 0 100 40 Atencion al cliente internacional", "agregar rect 0 0 40 24 Extraordinariamente",
            "conectar 1 2 2 0 recto", "conectar 1 2 3 0 recto", "conectar 1 2 4 0 recto", "conectar 4 2 5 0 recto"]
    out = A.correr(*sum([["--cmd", c] for c in cmds], []), "--cmd", "textoinfo")
    n, mal = violaciones_texto(out)
    verificar(mal, "texto: sin ajustar, las cajas pequeñas sí se quedan cortas (la comprobación detecta fallos)")
    out = A.correr(*sum([["--cmd", c] for c in cmds], []), "--cmd", "organizar arbol", "--cmd", "textoinfo")
    n, mal = violaciones_texto(out)
    verificar(n == 5 and not mal, f"texto: tras organizar, cada caja crece lo que pide su texto (sin palabras partidas ni texto fuera) {mal}")
    I = leer_info(A.cmds(*cmds, "organizar arbol"))
    verificar(I["figs"][5]["l"] >= len("Extraordinariamente") * 8 + 8, f"texto: la caja de la palabra más larga ocupa al menos su ancho ({I['figs'][5]['l']})")
    # una palabra más larga que la caja: se parte con guion (solo ella)
    svg = os.path.join(trab, "guion.svg")
    A.correr("--cmd", "agregar rect 0 0 56 40 Extraordinariamente", "--svg", svg)
    ns = "{http://www.w3.org/2000/svg}"
    lineas = ["".join(t.itertext()) for t in ET.parse(svg).getroot().iter(ns + "text")]
    verificar(len(lineas) >= 2 and lineas[0].endswith("-") and "".join(l.rstrip("-") for l in lineas) == "Extraordinariamente", f"texto: una palabra que no cabe sola se parte con guion ({lineas})")
    # SVG de las plantillas: cada palabra de las figuras aparece entera en alguna línea
    for nom in ("organigrama", "flujo", "red", "plano"):
        sv = os.path.join(trab, f"txt-{nom}.svg")
        A.correr("--cmd", f"plantilla {nom}", "--svg", sv)
        I = leer_info(A.correr("--cmd", f"plantilla {nom}", "--cmd", "info"))
        lins = ["".join(t.itertext()) for t in ET.parse(sv).getroot().iter(ns + "text")]
        palabras = {w for f in I["figs"].values() for w in f["texto"].replace("|", " ").split()}
        sueltas = {w for w in palabras if not any(w in l.split() for l in lins)}
        verificar(not sueltas, f"texto: SVG de la plantilla {nom}: ninguna palabra partida ({sorted(sueltas)})")
    # Gantt: la cabecera de la última semana cabe y el texto de las barras no se parte
    I = leer_info(A.cmds("gantt Uno;2026-12-01;2026-12-05|Dos;2026-12-04;2026-12-13|Tres;2026-12-20;2026-12-31|Cuatro;2026-12-29;2026-12-29"))
    cab = [f for f in I["figs"].values() if f["tipo"] == "rect"]
    verificar(cab and all(len(f["texto"]) * 8 + 8 <= f["l"] for f in cab) and any(f["texto"] == "29/12" for f in cab), f"gantt: todas las celdas de semana caben ({[(f['texto'], f['l']) for f in cab]})")
    barras = [f for f in I["figs"].values() if f["tipo"] == "redond"]
    verificar(all(len(f["texto"]) * 8 + 8 <= f["l"] for f in barras), f"gantt: el texto de cada barra cabe en una línea ({[(f['texto'], f['l']) for f in barras]})")
    verificar([f["texto"] for f in sorted(barras, key=lambda f: f["y"])]== ["5d", "04/12 - 13/12", "20/12 - 31/12", ""], f"gantt: fecha larga si cabe, días si no ({[f['texto'] for f in sorted(barras, key=lambda f: f['y'])]})")
    I = leer_info(A.cmds("gantt Siete;2026-12-01;2026-12-07"))
    verificar([f["texto"] for f in I["figs"].values() if f["tipo"] == "redond"] == ["01/12-07/12"], "gantt: una barra de siete días usa la fecha abreviada «01/12-07/12»")
    n, mal = violaciones_texto(A.correr("--cmd", "gantt Uno;2026-12-01;2026-12-05|Dos;2026-12-04;2026-12-13|Tres;2026-12-20;2026-12-31|Cuatro;2026-12-29;2026-12-29", "--cmd", "textoinfo"))
    verificar(not mal, f"gantt: ningún texto fuera de su caja ({mal})")
    # .drawio: la caja ajustada viaja con su tamaño
    A.correr("--cmd", "plantilla organigrama", "--drawio", os.path.join(trab, "txt.drawio"))
    I2 = leer_info(A.correr("--abrir", os.path.join(trab, "txt.drawio"), "--cmd", "info"))
    I1 = leer_info(A.correr("--cmd", "plantilla organigrama", "--cmd", "info"))
    verificar({k: (v["l"], v["a"]) for k, v in I1["figs"].items()} == {k: (v["l"], v["a"]) for k, v in I2["figs"].items()}, "texto: el .drawio conserva el tamaño de las cajas ajustadas")


def parte_anfitrion():
    b = os.path.join(RAIZ, "build", "portable")
    r = subprocess.run(["make", "-C", os.path.join(RAIZ, "userland/portable"), "-j2", "APPS=arara"], capture_output=True)
    verificar(r.returncode == 0 and os.path.exists(os.path.join(b, "arara")), "la compilación portable de Arara funciona: " + r.stderr.decode()[-300:])
    trab = os.path.join(SAIDA, "h539-portable")
    shutil.rmtree(trab, ignore_errors=True)
    os.makedirs(trab)
    A = Arara(os.path.join(b, "arara"), trab)
    parte_enrutado(A)
    parte_saltos_y_etiquetas(A, trab)
    parte_organizar(A)
    parte_guias(A)
    parte_capas_grupos(A, trab)
    parte_plantillas(A, trab)
    parte_temas(A)
    parte_texto(A, trab)
    parte_drawio(A, trab)
    parte_vsdx(A, trab)
    parte_mosaico(A, trab)
    return A, trab


# ---------------------------------------------------------------- SaguiOS (QEMU)

TITULO = "Arara"
MENUS = {  # líneas de cada menú desplegable (None = separador): para calcular dónde hacer clic
    "Archivo": [1, 1, 1, 1, None, 1, 1, 1, 1, 1, 1, None, 1, 1, 1, 1, None, 1],
    "Organizar": [1, 1, None, 1, 1, 1, 1, 1, 1, None, 1, 1, None, 1, 1, 1, 1, 1, None, 1],
    "Capas": [1, 1, 1, 1, None, 1, 1, 1, 1, 1, 1, 1],
    "Plantillas": [1, 1, 1, 1, 1, 1, 1, 1],
    "Tema": [1, 1, 1, 1, 1, 1, 1],
}
ORDEN_MENUS = ["Archivo", "Edición", "Organizar", "Capas", "Conector", "Plantillas", "Tema", "Ver", "Página", "Ayuda"]


def y_linea(menu, k):
    """Distancia al borde de la ventana (su y útil) del centro de la línea k del menú: 22 px por línea y 9 por separador, desde 23."""
    y = 23
    for q in MENUS[menu][:k]:
        y += 9 if q is None else 22
    return y + 11


def janela(serial, titulo):
    g = re.findall(rf'criada por \d+: "{re.escape(titulo)}" (\d+)x(\d+) em \((\d+),(\d+)\)', serial)[-1]
    return dict(l=int(g[0]), a=int(g[1]), x=int(g[2]) + 2, y=int(g[3]) + 24)


def esperar(m, patron, tempo=15, desde=0):
    fim = time.time() + tempo
    while time.time() < fim:
        g = re.findall(patron, m.serial()[desde:])
        if g:
            return g[-1]
        time.sleep(0.2)
    try:
        m.captura("fallo-h539", guardar=False)
    except Exception:
        pass
    ult = "\n".join(l for l in m.serial()[desde:].splitlines() if "arara" in l)[-1500:]
    raise AssertionError(f"tiempo agotado esperando {patron!r}; serie:\n{ult}")


def parte_os(trab):
    host = Arara(os.path.join(RAIZ, "build", "portable", "arara"), trab)
    pen = criar_pendrive("h539-pen", rotulo="ARARA2")
    for nom in ("hecho.drawio", "hecho-z.drawio", "hecho.vsdx"):                      # los ficheros hechos en el anfitrión van dentro del pendrive
        mtools(pen, "mcopy", "-o", os.path.join(trab, nom), "p:/" + nom)
    extras = ["-device", "usb-ehci,id=ehci"] + pendrive_qemu(pen)

    def sacar(nome):
        local = os.path.join(SAIDA, "h539-" + nome)
        if os.path.exists(local):
            os.remove(local)
        mtools(pen, "mcopy", "-o", "p:/" + nome, local)
        verificar(os.path.exists(local), f"{nome} salió del pendrive")
        return local

    with Maquina("h539", "ide", extras=extras) as m:
        m.esperar_serial("sagui:/$", 120)
        time.sleep(1)
        out = m.comando("montar usb0")
        verificar("Pendrive montado en /usb" in out, "el pendrive está montado")

        # ---------------------------------------------------------------- el mismo motor dentro de SaguiOS
        out = m.comando('arara --cmd "plantilla organigrama" --cmd "organizar circulo" --cmd info --guardar /usb/o.arara --drawio /usb/o.drawio', 120)
        I_os = leer_info(out)
        I_host = leer_info(host.cmds("plantilla organigrama", "organizar circulo"))
        verificar(len(I_os["figs"]) == 10 and len(I_os["cons"]) == 9, f"SaguiOS: la plantilla del organigrama trae 10 figuras y 9 conectores ({len(I_os['figs'])}, {len(I_os['cons'])})")
        verificar({k: (v["x"], v["y"]) for k, v in I_os["figs"].items()} == {k: (v["x"], v["y"]) for k, v in I_host["figs"].items()}, "SaguiOS: organizar en círculo da las mismas posiciones que en el anfitrión")
        verificar({k: v["ruta"] for k, v in I_os["cons"].items()} == {k: v["ruta"] for k, v in I_host["cons"].items()}, "SaguiOS: las rutas de los conectores (búsqueda A*) son las mismas que en el anfitrión")
        d = sacar("o.drawio")
        vuelta = host.correr("--abrir", d, "--cmd", "info")
        verificar(leer_info(vuelta)["figs"].keys() == I_os["figs"].keys() and "arara: avisos 0" in vuelta, "SaguiOS: el .drawio exportado se vuelve a abrir en el anfitrión con las mismas figuras")
        out = m.comando('arara --cmd "plantilla gantt" --cmd "organizar flujo" --cmd info --drawio /usb/g.drawio', 120)
        verificar(len(leer_info(out)["figs"]) == 15, "SaguiOS: el Gantt de la plantilla sale con 15 figuras")
        out = m.comando('arara --cmd "plantilla organigrama" --cmd "agregar rect 2200 1500 100 60 lejos" --hoja a4 --mosaico /usb/m.pdf', 120)
        mm = re.search(r"mosaico a4 (\d+) columnas (\d+) filas (\d+) hojas", out)
        verificar(mm is not None and int(mm.group(3)) == 9, f"SaguiOS: el diagrama grande ocupa 9 hojas A4 ({mm.group(0) if mm else out[-100:]})")
        info = pdf_validar.analizar(open(sacar("m.pdf"), "rb").read())
        verificar(info["paginas"] == 9, f"SaguiOS: el PDF en mosaico valida con pdf_validar ({info['paginas']} hojas)")
        out = m.comando("arara --abrir /usb/hecho.drawio --cmd info", 90)
        Ih = leer_info(host.correr("--abrir", os.path.join(trab, "hecho.drawio"), "--cmd", "info"))
        Io = leer_info(out)
        verificar("arara: avisos 1" in out and {k: (v["tipo"], v["x"], v["y"], v["l"], v["a"]) for k, v in Io["figs"].items()} == {k: (v["tipo"], v["x"], v["y"], v["l"], v["a"]) for k, v in Ih["figs"].items()},
                  "SaguiOS: importa el .drawio hecho en el anfitrión igual que el anfitrión (y cuenta el aviso)")
        out = m.comando("arara --abrir /usb/hecho-z.drawio --cmd info", 90)
        verificar({k: (v["tipo"], v["x"], v["y"]) for k, v in leer_info(out)["figs"].items()} == {k: (v["tipo"], v["x"], v["y"]) for k, v in Ih["figs"].items()},
                  "SaguiOS: importa el .drawio comprimido (deflate + base64) igual")
        out = m.comando("arara --abrir /usb/hecho.vsdx --info", 90)
        verificar("1 paginas, 3 figuras, 2 conectores" in out, f"SaguiOS: importa el .vsdx sencillo ({out.strip()[-70:]})")
        out = m.comando("arara --abrir /ejemplos/arara/flujo.arara --info", 90)
        verificar("2 paginas, 11 figuras, 7 conectores" in out, "SaguiOS: el ejemplo del diagrama de flujo (formato 1) sigue abriéndose")

        # ---------------------------------------------------------------- la ventana
        # un organigrama organizado en árbol (el motor sin ventana lo guarda en el pendrive)
        m.comando('arara --cmd "plantilla organigrama" --guardar /usb/pl.arara', 90)
        orig = leer_info(host.cmds("plantilla organigrama"))
        m.comando("arara /usb/pl.arara &")
        m.esperar_serial("arara: pronto", 30)
        time.sleep(1.0)
        w = janela(m.serial(), TITULO)
        S = m.serial()
        zoom, ox, oy = [int(v) for v in re.findall(r"arara: vista zoom (\d+) origen (-?\d+) (-?\d+)", S)[-1]]
        menus = [tuple(int(v) for v in x) for x in re.findall(r"arara: pos menu (\d+) (-?\d+) (-?\d+)", S)]
        verificar(len(menus) >= 10, f"la barra de menús trae diez menús ({len(menus)})")

        def mundo(wx, wy):
            return w["x"] + ox + wx * zoom // 1000, w["y"] + oy + wy * zoom // 1000

        def menu(nombre, k):
            i = ORDEN_MENUS.index(nombre)
            x = menus[i][1] + 8
            m.clique(w["x"] + x, w["y"] + 10)
            time.sleep(0.6)
            m.clique(w["x"] + x + 20, w["y"] + y_linea(nombre, k))

        def figuras(desde):
            return {int(g[0]): (int(g[2]), int(g[3]), int(g[4]), int(g[5])) for g in re.findall(r"arara: fig (\d+) (\S+) (-?\d+) (-?\d+) (\d+) (\d+)", m.serial()[desde:])}

        m.captura("H539-1-organigrama")
        # Ctrl+A y Organizar > Organizar en círculo
        marca = len(m.serial())
        m.tecla("ctrl-a", 0.5)
        esperar(m, r"arara: seleccion 10 figuras 9 conectores", 8, marca)
        marca = len(m.serial())
        menu("Organizar", 17)
        esperar(m, r"arara: organizar circulo 10", 10, marca)
        esperar(m, r"arara: orden Organizar", 8, marca)
        pos = figuras(marca)
        esperado = {k: (v["x"], v["y"]) for k, v in leer_info(host.cmds("plantilla organigrama", "organizar circulo"))["figs"].items()}
        verificar({k: (v[0], v[1]) for k, v in pos.items()} == esperado, "ventana: Organizar > en círculo coloca las figuras como el motor sin ventana")
        m.captura("H539-2-circulo")
        marca = len(m.serial())
        m.tecla("ctrl-z", 0.8)
        esperar(m, r"arara: deshacer", 8, marca)
        pos = figuras(marca)
        verificar({k: (v[0], v[1]) for k, v in pos.items()} == {k: (v["x"], v["y"]) for k, v in orig["figs"].items()}, "ventana: Ctrl+Z devuelve las figuras al árbol")
        m.captura("H539-3-deshecho")

        # guías: se arrastra una hoja del árbol hasta la fila de los hijos (y = 120, que no está en la rejilla de 16): el ajuste la deja alineada
        filas_y = sorted({v["y"] for v in orig["figs"].values()})
        hoja = [k for k, v in orig["figs"].items() if v["y"] == filas_y[2]][0]
        fila_hijos = filas_y[1]
        hx, hy, hl, ha = orig["figs"][hoja]["x"], orig["figs"][hoja]["y"], orig["figs"][hoja]["l"], orig["figs"][hoja]["a"]
        marca = len(m.serial())
        m.arrastar(*mundo(hx + hl // 2, hy + ha // 2), *mundo(hx + hl // 2, hy + ha // 2 - (filas_y[2] - fila_hijos)))
        g = esperar(m, r"arara: guias (\d+) ajuste (-?\d+) (-?\d+)", 10, marca)
        pos = figuras(marca)
        verificar(int(g[0]) >= 1 and pos[hoja][1] == fila_hijos, f"guías: la figura arrastrada se alinea con la fila de los hijos (y={pos[hoja][1]}, líneas {g[0]}, ajuste {g[1]},{g[2]})")
        m.captura("H539-4-guias")
        m.tecla("ctrl-z", 0.8)

        # agrupar todo (Ctrl+A, Ctrl+G): se dibuja el marco del grupo
        marca = len(m.serial())
        m.tecla("ctrl-a", 0.5)
        m.tecla("ctrl-g", 0.8)
        esperar(m, r"arara: orden Agrupar", 8, marca)
        m.captura("H539-5-grupo")
        m.tecla("ctrl-z", 0.8)
        # tema de color: Tema > Océano, y después el del color del sistema
        marca = len(m.serial())
        menu("Tema", 1)
        esperar(m, r"arara: tema 1 10 figuras", 10, marca)
        m.captura("H539-6-tema-oceano")
        marca = len(m.serial())
        menu("Tema", 3)
        esperar(m, r"arara: tema 3 10 figuras", 10, marca)
        m.captura("H539-7-tema-atardecer")
        # Capas > Capa nueva..., y las capas en el inspector de la página
        marca = len(m.serial())
        menu("Capas", 5)
        m.esperar_serial('"Capa nueva"', 15)
        time.sleep(0.5)
        for _ in range(12):
            m.tecla("backspace", 0.03)
        m.digitar("Notas", 0.05)
        m.tecla("ret", 0.6)
        esperar(m, r"arara: capa \d+ capas 2 activa 1", 10, marca)
        clique_vacio = mundo(1500, 700)
        m.clique(*clique_vacio)
        time.sleep(0.5)
        m.captura("H539-8-capas")
        # Plantillas > Gantt sencillo: una página nueva con las barras
        marca = len(m.serial())
        menu("Plantillas", 6)
        esperar(m, r"arara: plantilla gantt 15 figuras 0 conectores", 15, marca)
        time.sleep(0.8)
        m.captura("H539-9-gantt")
        # Archivo > Exportar a PDF en hojas A4 y a draw.io
        S = m.serial()
        marca = len(S)
        menu("Archivo", 8)
        m.esperar_serial('"Exportar"', 15)
        time.sleep(0.5)
        for _ in range(40):
            m.tecla("backspace", 0.03)
        m.digitar("/usb/v.pdf", 0.05)
        m.tecla("ret", 0.6)
        esperar(m, r"arara: mosaico /usb/v.pdf a4 \d+ bytes (\d+) hojas", 30, marca)
        marca = len(m.serial())
        menu("Archivo", 14)
        m.esperar_serial('"Exportar"', 15)
        time.sleep(0.5)
        for _ in range(40):
            m.tecla("backspace", 0.03)
        m.digitar("/usb/v.drawio", 0.05)
        m.tecla("ret", 0.6)
        esperar(m, r"arara: drawio /usb/v.drawio \d+ bytes", 30, marca)
        info = pdf_validar.analizar(open(sacar("v.pdf"), "rb").read())
        verificar(info["paginas"] >= 2, f"ventana: Archivo > PDF en hojas A4 da un PDF válido con las hojas de las dos páginas ({info['paginas']})")
        d = sacar("v.drawio")
        raiz = ET.parse(d).getroot()
        verificar(len(raiz.findall("diagram")) == 2, "ventana: Archivo > Exportar a draw.io lleva las dos páginas del diagrama")
        vuelta = leer_info(host.correr("--abrir", d, "--cmd", "info"))
        verificar(len(vuelta["capas"]) >= 1 and len(vuelta["figs"]) == 15, "ventana: el .drawio exportado desde la ventana se abre en el anfitrión")
        m.captura("H539-10-final")


def principal():
    A, trab = parte_anfitrion()
    if os.environ.get("H539_SIN_QEMU"):
        print("H539 OK (solo el anfitrión)")
        return
    parte_os(trab)
    print("H539 OK")


if __name__ == "__main__":
    principal()
