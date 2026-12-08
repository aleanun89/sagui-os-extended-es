#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H537 - Quati: formato por párrafo, listas, tabuladores, estilos con nombre y lo demás de D537 (v8.5.8).

Criterio (datos sintéticos, sin QEMU salvo la parte de SaguiOS):
  (1) PC, modo sin ventana (`--lineas` vuelca cada línea maquetada, en twips): alineación, interlineado, espacio antes y después y sangrías (primera línea,
      izquierda y derecha) POR PÁRRAFO; viñetas y numeración (1. 1) a) A. i. I.) con niveles; tabuladores izquierda, centro, derecha y decimal con relleno
      y los de por defecto; el formato fluye entre cuadros enlazados (la numeración sigue y el espacio de arriba se pierde al cambiar de cuadro);
  (2) el mismo documento sale a PDF, PDF/X-4 y PDF/X-1a: `pdf_validar` lo acepta y el texto se extrae entero y en orden (viñetas y números incluidos; los
      tabuladores no dejan caracteres), y en X-1a no hay RGB;
  (3) formato del .quati: versión 2 con «parrafos», ida y vuelta exacta y los archivos de la versión 1 se leen (con los estilos básicos ofrecidos);
  (4) estilos con nombre: crear desde un párrafo, aplicar, y cambiar el estilo cambia TODO el documento (varias historias y páginas); estilos de carácter igual;
  (5) con ventana (SDL dummy, guion de ratón): viñetas y numeración con los botones, Tab y Mayús+Tab cambian el nivel, Intro hereda el formato del párrafo, el
      estilo se aplica desde el combo de la barra; capturas.
"""
import json
import time
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, criar_pendrive, pendrive_qemu, mtools, SAIDA, RAIZ, CAPTURAS  # noqa: E402
import h496_quati as h496  # noqa: E402
import pdf_validar  # noqa: E402


def tw(d):
    """dmm -> twips, como el programa (redondeo de 720/127)."""
    return (d * 720 + 63) // 127 if d >= 0 else -((-d * 720 + 63) // 127)


def cuadro(i, x, y, l, a, his, sig=0, cols=1, margen=20, **k):
    c = {"id": i, "tipo": "texto", "x": x, "y": y, "l": l, "a": a, "rot": 0, "relleno": "#00000000", "linea": "#ff000000", "grosor": 0, "guiones": 0,
         "grupo": 0, "bloqueado": 0, "historia": his, "sig": sig, "cols": cols, "canal": 40, "margen": margen}
    c.update(k)
    return c


def par(**k):
    p = {"al": 0, "inter": 0, "antes": 0, "desp": 0, "s1": 0, "si": 0, "sd": 0, "lista": 0, "nivel": 0, "estilo": 0, "tabs": ""}
    p.update(k)
    return p


def doc(historias, paginas, estilos=None, version=2, **extra):
    d = {"quati": version, "titulo": "H537", "autor": "prueba",
         "hoja": {"ancho": 2100, "alto": 2970, "mt": 150, "mb": 150, "mi": 150, "md": 150, "doble": 0, "sangrado": 0, "sig_id": 100},
         "estilos": estilos or [{"fam": "DejaVu Sans", "est": 0, "sub": 0, "tam": 12, "color": "#000000"}],
         "historias": historias, "recursos": [], "maestras": [], "paginas": paginas}
    d.update(extra)
    return d


def historia(parrafos, props=None, alin=0, inter=100, est="0"):
    t = "\n".join(parrafos)
    h = {"alin": alin, "inter": inter, "texto": t, "estilos": f"{est}*{len(t)}"}
    if props is not None:
        h["parrafos"] = props
    return h


def ejecutar(exe, args, env, cwd, tiempo=120):
    r = subprocess.run([exe] + args, capture_output=True, env=env, cwd=cwd, timeout=tiempo)
    return r.returncode, (r.stdout + r.stderr).decode("latin-1")


def lineas(out):
    """Las líneas maquetadas: lista de diccionarios (historia, número, campos)."""
    res = []
    for m in re.finditer(r"quati: linea (\d+)\.(\d+) fid=(\d+) ini=(\d+) fin=(\d+) x=(-?\d+) y=(-?\d+) w=(\d+) extra=(\d+) lista=(\d+) mk=(\S*) mx=(-?\d+) tabs=(\S*)", out):
        g = m.groups()
        res.append({"h": int(g[0]), "n": int(g[1]), "fid": int(g[2]), "ini": int(g[3]), "fin": int(g[4]), "x": int(g[5]), "y": int(g[6]), "w": int(g[7]),
                    "extra": int(g[8]), "lista": int(g[9]), "mk": g[10], "mx": int(g[11]), "tabs": [tuple(int(v) for v in t.split("/")) for t in g[12].split(",") if t]})
    return res


def cerca(a, b, tol=2):
    return abs(a - b) <= tol


def texto_pdf(info):
    return [" ".join(pdf_validar.texto_de(c)) for c in info["contenidos"]]


def principal_portable():
    b = os.path.join(RAIZ, "build", "portable")
    r = subprocess.run(["make", "-C", os.path.join(RAIZ, "userland/portable"), "-j2", "APPS=quati"], capture_output=True)
    verificar(r.returncode == 0 and os.path.exists(os.path.join(b, "quati")), "la compilación portable de Quati funciona: " + r.stderr.decode()[-300:])
    q = os.path.join(b, "quati")
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", LANG="es_ES.UTF-8", SAGUI_DATOS=os.path.join(RAIZ, "rootfs"))
    trab = os.path.join(SAIDA, "h537-portable")
    shutil.rmtree(trab, ignore_errors=True)
    os.makedirs(trab)

    def abrir(d, nombre, extra=()):
        ruta = os.path.join(trab, nombre + ".quati")
        json.dump(d, open(ruta, "w", encoding="utf-8"), ensure_ascii=False)
        rc, out = ejecutar(q, ["--abrir", ruta, "--lineas"] + list(extra), env, trab)
        verificar(rc == 0, f"{nombre}: se abre ({out.strip()[:100]})")
        return ruta, out, lineas(out)

    M = tw(20)              # margen interior del cuadro (twips)
    # ---------------------------------------------------------------- (1) alineación, sangrías, espacios e interlineado por párrafo
    largo = "palabra " * 40
    pars = [par(al=3), par(al=2), par(al=4, s1=100, si=50, sd=50), par(antes=100, desp=200, inter=200), par()]
    textos = ["Derecha", "Centro", largo.strip(), "Doble interlineado y espacios", "Normal"]
    d = doc([historia(textos, pars)], [{"nombre": "1", "maestra": -1, "cuadros": [cuadro(1, 150, 150, 900, 2600, 0)]}])
    ruta, out, L = abrir(d, "parrafos")
    W = tw(900) - 2 * M
    historia_txt = "\n".join(textos)
    l0, l1 = L[0], L[1]
    verificar(cerca(l0["x"] + l0["w"], M + W), f"alineación a la derecha del primer párrafo ({l0['x']}+{l0['w']} = {M + W})")
    verificar(cerca(l1["x"] + l1["w"] / 2, M + W / 2, 3), "centrado del segundo párrafo")
    ini_largo = len(textos[0]) + 1 + len(textos[1]) + 1
    just = [l for l in L if ini_largo <= l["ini"] < ini_largo + len(largo.strip())]
    verificar(len(just) >= 3 and cerca(just[0]["x"], M + tw(50) + tw(100)), f"primera línea con sangría de primera línea + izquierda ({just[0]['x']} vs {M + tw(150)})")
    verificar(all(cerca(l["x"], M + tw(50)) for l in just[1:]), "las demás líneas solo con la sangría izquierda")
    ancho_util = W - tw(50) - tw(50)
    for k, l in enumerate(just[:-1]):
        sp = historia_txt[l["ini"]:l["fin"]].count(" ")
        esperado = ancho_util - (tw(100) if k == 0 else 0)
        verificar(abs(l["w"] + l["extra"] * sp - esperado) <= sp + 1, f"justificado, línea {k + 1}: {l['w']} + {l['extra']}x{sp} = {l['w'] + l['extra'] * sp} (ancho {esperado})")
    verificar(just[-1]["extra"] == 0 and just[-1]["w"] < ancho_util, "la última línea del párrafo justificado no se estira")
    verificar(all(l["x"] + l["w"] + l["extra"] * historia_txt[l["ini"]:l["fin"]].count(" ") <= M + W - tw(50) + 2 for l in just), "la sangría derecha se respeta")
    ini3 = ini_largo + len(largo.strip()) + 1
    p3 = [l for l in L if ini3 <= l["ini"] < ini3 + len(textos[3])]
    p4 = [l for l in L if l["ini"] >= ini3 + len(textos[3]) + 1]
    # 12 pt = 240 twips: ascendente 93 % = 223, alto de línea 117 % = 280; con interlineado 200 % el alto es 560 y el ascendente 223 + 140
    verificar(cerca(p3[0]["y"] - just[-1]["y"], (280 - 223) + tw(100) + 363), f"espacio antes (1 cm) e interlineado 200 % solo en su párrafo (Δ={p3[0]['y'] - just[-1]['y']})")
    verificar(cerca(p4[0]["y"] - p3[-1]["y"], (560 - 363) + tw(200) + 223), f"espacio después (2 cm) y el siguiente párrafo vuelve a interlineado 100 % (Δ={p4[0]['y'] - p3[-1]['y']})")

    # ---------------------------------------------------------------- viñetas y numeración con niveles
    pars = [par(lista=6), par(lista=6), par(lista=8, nivel=1), par(lista=8, nivel=1), par(lista=6), par(lista=11), par(lista=11), par(lista=11), par(lista=11),
            par(lista=1), par(lista=4, nivel=2), par(), par(lista=7), par(lista=9), par(lista=10)]
    textos = ["uno", "dos", "sub a", "sub b", "tres", "x", "y", "z", "w", "disco", "guion", "sin", "n1", "A", "i"]
    d = doc([historia(textos, pars)], [{"nombre": "1", "maestra": -1, "cuadros": [cuadro(1, 150, 150, 900, 2600, 0)]}])
    ruta, out, L = abrir(d, "listas")
    marcas = [l["mk"] for l in L]
    verificar(marcas == ["1.", "2.", "a)", "b)", "3.", "I.", "II.", "III.", "IV.", "", "-", "", "1)", "A.", "i."], f"numeración 1. a) con niveles, romanos y viñetas de texto ({marcas})")
    verificar([l["lista"] for l in L][9] == 1 and L[9]["mk"] == "", "el disco se dibuja como forma (sin texto)")
    verificar(L[0]["x"] == M + 360 and L[2]["x"] == M + 720 and L[10]["x"] == M + 1080, f"cada nivel sangra 18 pt ({L[0]['x']}, {L[2]['x']}, {L[10]['x']})")
    verificar(L[0]["mx"] == M and L[2]["mx"] == M + 360, "la viñeta queda 18 pt a la izquierda del texto (sangría francesa)")
    verificar(L[11]["lista"] == 0 and L[11]["x"] == M, "un párrafo sin lista vuelve al margen")
    # la numeración se reinicia tras un párrafo sin lista
    pars = [par(lista=6), par(lista=6), par(), par(lista=6)]
    d = doc([historia(["a", "b", "c", "d"], pars)], [{"nombre": "1", "maestra": -1, "cuadros": [cuadro(1, 150, 150, 900, 2600, 0)]}])
    _, _, L = abrir(d, "listas2")
    verificar([l["mk"] for l in L] == ["1.", "2.", "", "1."], "la numeración vuelve a empezar tras un párrafo sin lista")

    # ---------------------------------------------------------------- tabuladores
    base = abrir(doc([historia(["A", "B", "12", ",50", "A\tB", "A\tB", "A\tB", "A\t12,50", "A\tB"],
                               [par(), par(), par(), par(), par(tabs="400:0:0"), par(tabs="800:2:1"), par(tabs="600:1:2"), par(tabs="700:3:3"), par()])],
                     [{"nombre": "1", "maestra": -1, "cuadros": [cuadro(1, 150, 150, 1700, 2600, 0)]}]), "tabs")[2]
    wA, wB, w12, w50 = base[0]["w"], base[1]["w"], base[2]["w"], base[3]["w"]
    izq, der, cen, dec, defecto = base[4], base[5], base[6], base[7], base[8]
    verificar(cerca(izq["w"], tw(400) + wB, 3) and izq["tabs"][0][1] == 0, f"tabulador izquierdo a 40 mm: el texto sigue en la posición ({izq['w']} vs {tw(400) + wB})")
    verificar(cerca(der["w"], tw(800), 3) and der["tabs"][0][1] == 1, f"tabulador derecho a 80 mm con puntos: el texto acaba en la posición ({der['w']} vs {tw(800)})")
    verificar(cerca(cen["w"], tw(600) + wB // 2, 3) and cen["tabs"][0][1] == 2, f"tabulador centrado a 60 mm con guiones: el texto queda centrado en la posición ({cen['w']} vs {tw(600) + wB // 2})")
    verificar(cerca(dec["w"], tw(700) + w50, 4) and dec["tabs"][0][1] == 3, f"tabulador decimal a 70 mm con línea: alinea por la coma ({dec['w']} vs {tw(700) + w50})")
    verificar(cerca(defecto["w"], tw(125) + wB, 3) and defecto["tabs"][0][1] == 0, f"sin tabuladores, saltos por defecto cada 12,5 mm ({defecto['w']} vs {tw(125) + wB})")

    # ---------------------------------------------------------------- fluir entre cuadros enlazados
    pars = [par(lista=6, antes=50, desp=30) for _ in range(14)]
    textos = [f"elemento {i} con algo más de texto" for i in range(14)]
    d = doc([historia(textos, pars)], [{"nombre": "1", "maestra": -1, "cuadros": [cuadro(1, 150, 150, 700, 500, 0, sig=2), cuadro(2, 1000, 150, 700, 2700, 0)]}])
    ruta, out, L = abrir(d, "flujo")
    f1, f2 = [l for l in L if l["fid"] == 1], [l for l in L if l["fid"] == 2]
    verificar(f1 and f2 and len(f1) + len(f2) == len(L), f"el texto pasa del primer cuadro al segundo ({len(f1)} + {len(f2)})")
    n1 = sum(1 for l in f1 if l["mk"])
    verificar(f2[0]["mk"] in ("", f"{n1 + 1}.") and [l["mk"] for l in L if l["mk"]] == [f"{i + 1}." for i in range(14)], "la numeración continúa de un cuadro al siguiente")
    verificar(cerca(f2[0]["y"], f1[0]["y"], 1),
              f"el espacio de arriba no cuenta al empezar un cuadro: la primera línea de cada cuadro está a la misma altura ({f1[0]['y']} / {f2[0]['y']})")
    par2 = [l for l in f1 if l["mk"]]
    verificar(cerca(par2[1]["y"] - par2[0]["y"], 280 * sum(1 for l in f1 if l["ini"] < par2[1]["ini"] and l["ini"] >= par2[0]["ini"]) + tw(30) + tw(50), 3),
              f"entre párrafos: líneas + después + antes ({par2[1]['y'] - par2[0]['y']})")
    verificar("desborda" not in out.split("historia 0:")[1].splitlines()[0], "todo el texto cabe en los dos cuadros")
    return q, env, trab, ruta, textos


# ---------------------------------------------------------------- (2) PDF, PDF/X-4 y PDF/X-1a
def parte_pdf(q, env, trab, ruta_flujo, textos):
    esperado = "".join(f"{i + 1}." + t.replace(" ", "") for i, t in enumerate(textos))
    ruta_tabs = os.path.join(trab, "tabs.quati")
    for nombre, args, perfil in (("normal", [], None), ("x4", ["--pdfx", "x4"], "x4"), ("x1a", ["--pdfx", "x1a"], "x1a")):
        rc, out = ejecutar(q, ["--abrir", ruta_flujo, "--pdf", f"flujo-{nombre}.pdf"] + args, env, trab)
        verificar(rc == 0, f"flujo {nombre}: se exporta ({out.strip()[-80:]})")
        d = open(os.path.join(trab, f"flujo-{nombre}.pdf"), "rb").read()
        info = pdf_validar.validar_pdfx(d, perfil) if perfil else pdf_validar.analizar(d)
        texto = re.sub(r"\s+", "", "".join(texto_pdf(info)))
        verificar(texto == esperado, f"flujo {nombre}: el texto (números de la lista incluidos) sale entero y en orden ({texto[:60]}...)")
        verificar(info["incrustadas"] and all(f["tipo_archivo"] == "FontFile2" for f in info["incrustadas"]), f"flujo {nombre}: fuentes incrustadas")
        if perfil == "x1a":
            verificar(not re.search(rb"\d+(?:\.\d+)? \d+(?:\.\d+)? \d+(?:\.\d+)? (?:rg|RG)\b", d) and b"/SMask" not in d, "flujo x1a: sin colores RGB ni transparencia")
        if perfil is None:
            verificar(b"/Type /Page" in d, "PDF normal")
        # los discos se dibujan como curvas (vectores), no como texto
        verificar(b" c\n" in d or b" c " in d or re.search(rb"\bc\b", d), f"flujo {nombre}: las viñetas son formas vectoriales")
    # tabuladores: el PDF no lleva caracteres de tabulación y el texto sale en orden
    rc, out = ejecutar(q, ["--abrir", ruta_tabs, "--pdf", "tabs-x1a.pdf", "--pdfx", "x1a"], env, trab)
    d = open(os.path.join(trab, "tabs-x1a.pdf"), "rb").read()
    info = pdf_validar.validar_pdfx(d, "x1a")
    t = " ".join(texto_pdf(info))
    verificar("\t" not in t and "\x09" not in t and t.replace(" ", "").startswith("AB12,50ABABAB"), f"tabuladores: no dejan caracteres en el PDF/X-1a ({t[:50]})")
    verificar(d.count(b" d\n") + d.count(b"[") >= 3, "los rellenos de los tabuladores (puntos, guiones y línea) son trazos")


# ---------------------------------------------------------------- (3) el formato .quati
def parte_formato(q, env, trab):
    ruta = os.path.join(trab, "listas.quati")
    rc, out = ejecutar(q, ["--abrir", ruta, "--guardar", "listas2.quati"], env, trab)
    a = json.load(open(ruta, encoding="utf-8"))
    c = json.load(open(os.path.join(trab, "listas2.quati"), encoding="utf-8"))
    verificar(c["quati"] == 2 and c["historias"][0]["parrafos"] == a["historias"][0]["parrafos"], "ida y vuelta exacta de los formatos de párrafo (versión 2)")
    ruta_t = os.path.join(trab, "tabs.quati")
    rc, out = ejecutar(q, ["--abrir", ruta_t, "--guardar", "tabs2.quati"], env, trab)
    a = json.load(open(ruta_t, encoding="utf-8"))
    c = json.load(open(os.path.join(trab, "tabs2.quati"), encoding="utf-8"))
    verificar([p["tabs"] for p in c["historias"][0]["parrafos"]] == [p["tabs"] for p in a["historias"][0]["parrafos"]], "los tabuladores (posición, tipo y relleno) se guardan y se leen")
    # un archivo de la versión 1 (sin párrafos ni estilos con nombre) se lee y se ofrecen los estilos básicos
    d1 = doc([historia(["Texto antiguo", "segundo párrafo"], None, alin=3, inter=130)],
             [{"nombre": "1", "maestra": -1, "cuadros": [cuadro(1, 150, 150, 900, 600, 0)]}], version=1)
    r1 = os.path.join(trab, "v1.quati")
    json.dump(d1, open(r1, "w", encoding="utf-8"), ensure_ascii=False)
    rc, out = ejecutar(q, ["--abrir", r1, "--guardar", "v1-2.quati", "--pdf", "v1.pdf", "--lineas"], env, trab)
    n = json.load(open(os.path.join(trab, "v1-2.quati"), encoding="utf-8"))
    verificar(rc == 0 and n["quati"] == 2 and [e["nombre"] for e in n["estilos_parrafo"]][:5] == ["Título", "Subtítulo", "Cuerpo", "Pie de foto", "Cita"],
              "un .quati de la versión 1 se lee y ofrece los estilos básicos al guardarlo como versión 2")
    L = lineas(out)
    verificar(len(L) == 2 and all(l["lista"] == 0 for l in L) and cerca(L[1]["y"] - L[0]["y"], 280 * 130 // 100, 1), f"el interlineado de la historia vale para los párrafos antiguos ({L[1]['y'] - L[0]['y']} = 364)")
    h = n["historias"][0]
    verificar(h["alin"] == 3 and h["inter"] == 130, "la alineación y el interlineado de la historia siguen valiendo para los párrafos sin formato propio")


# ---------------------------------------------------------------- (4) estilos con nombre
def parte_estilos(q, env, trab):
    estilos = [{"fam": "DejaVu Sans", "est": 0, "sub": 0, "tam": 12, "color": "#000000"}]
    d = doc([historia(["Título uno", "cuerpo uno", "cuerpo dos"], None), historia(["Título dos de otra página"], None)],
            [{"nombre": "1", "maestra": -1, "cuadros": [cuadro(1, 150, 150, 900, 600, 0)]},
             {"nombre": "2", "maestra": -1, "cuadros": [cuadro(2, 150, 150, 900, 600, 1)]}], estilos)
    ruta = os.path.join(trab, "estilos.quati")
    json.dump(d, open(ruta, "w", encoding="utf-8"), ensure_ascii=False)
    # crear un estilo desde un párrafo ya formateado, aplicarlo a otros y cambiarlo
    d["historias"][0]["parrafos"] = [par(al=2, antes=50, desp=100), par(), par()]
    d["historias"][0]["estilos"] = "0*10,0*1,0*10,0*1,0*10"
    json.dump(d, open(ruta, "w", encoding="utf-8"), ensure_ascii=False)
    out = ejecutar(q, ["--abrir", ruta, "--lineas", "--estilo-desde", "0.0", "Mi titulo", "--aplicar-estilo", "1.0", "Mi titulo",
                       "--redefinir-estilo", "Mi titulo", "tam=30,color=aa0000,est=1", "--guardar", "est2.quati"], env, trab)[1]
    L = lineas(out)
    # tam 30 pt = 600 twips: alto de línea 117 % = 702; los dos títulos (historias 0 y 1, páginas distintas) cambian a la vez
    t0 = [l for l in L if l["h"] == 0 and l["n"] == 0][0]
    t1 = [l for l in L if l["h"] == 1][0]
    verificar(cerca(t0["y"], tw(20) + 600 * 93 // 100, 2) and cerca(t1["y"], tw(20) + 600 * 93 // 100, 2),
              f"el estilo se aplica a otra historia (otra página) y los dos títulos pasan a 30 pt ({t0['y']}, {t1['y']})")
    g = json.load(open(os.path.join(trab, "est2.quati"), encoding="utf-8"))
    ps = [e for e in g["estilos_parrafo"] if e["nombre"] == "Mi titulo"][0]
    verificar(ps["car"]["tam"] == 30 and ps["car"]["color"] == "#aa0000" and ps["car"]["est"] == 1 and ps["par"]["al"] == 2 and ps["par"]["desp"] == 100, f"el estilo guarda formato de carácter y de párrafo ({ps})")
    enlaces = [p["estilo"] for h in g["historias"][:2] for p in h.get("parrafos", [])]
    idx = [e["nombre"] for e in g["estilos_parrafo"]].index("Mi titulo") + 1
    verificar(enlaces.count(idx) == 2, f"los dos párrafos quedan enlazados al estilo ({enlaces})")
    tams = {e["tam"] for e in g["estilos"]}
    verificar(30 in tams, "la tabla de estilos de carácter lleva el nuevo tamaño")
    # cambiar otra vez: el segundo título también
    out = ejecutar(q, ["--abrir", os.path.join(trab, "est2.quati"), "--lineas", "--redefinir-estilo", "Mi titulo", "tam=20,alin=0"], env, trab)[1]
    L2 = lineas(out)
    a0 = [l for l in L2 if l["h"] == 0 and l["n"] == 0][0]
    a1 = [l for l in L2 if l["h"] == 1][0]
    verificar(cerca(a0["y"], tw(20) + 20 * 20 * 93 // 100, 2) and cerca(a1["y"], tw(20) + 20 * 20 * 93 // 100, 2) and cerca(a1["x"], tw(20), 1) and cerca(a0["x"], tw(20), 1),
              f"cambiar el estilo (20 pt, alineado a la izquierda) cambia los dos títulos a la vez ({a0['y']}/{a1['y']}, x {a0['x']}/{a1['x']})")
    # estilos de carácter
    d["historias"] = [historia(["una palabra importante en medio"], None)]
    d["paginas"] = d["paginas"][:1]
    ruta = os.path.join(trab, "car.quati")
    json.dump(d, open(ruta, "w", encoding="utf-8"), ensure_ascii=False)
    out = ejecutar(q, ["--abrir", ruta, "--lineas", "--estilo-car-desde", "0.12.22", "Fuerte", "--redefinir-estilo-car", "Fuerte", "tam=24,est=1,color=0000aa", "--guardar", "car2.quati"], env, trab)[1]
    g = json.load(open(os.path.join(trab, "car2.quati"), encoding="utf-8"))
    cs = [e for e in g["estilos_caracter"] if e["nombre"] == "Fuerte"][0]
    usados = [e for e in g["estilos"] if e.get("cest")]
    verificar(cs["tam"] == 24 and cs["est"] == 1 and usados and usados[0]["tam"] == 24 and usados[0]["color"] == "#0000aa", f"el estilo de carácter cambia todo el texto que lo usa ({usados})")
    L = lineas(out)
    verificar(cerca(L[0]["y"], tw(20) + 24 * 20 * 93 // 100, 2), f"el tamaño nuevo se nota en la maquetación: línea más alta ({L[0]['y']})")


# ---------------------------------------------------------------- (6) tablas
def tabla(i, x, y, l, a, filas, cols, celdas, formato="", **k):
    c = {"id": i, "tipo": "tabla", "x": x, "y": y, "l": l, "a": a, "rot": 0, "relleno": "#00000000", "linea": "#ff666666", "grosor": 0, "guiones": 0, "grupo": 0,
         "bloqueado": 0, "filas": filas, "columnas": cols, "cuerpo": 11, "cabecera": 1, "celdas": celdas}
    if formato:
        c["formato_celdas"] = formato
    c.update(k)
    return c


def forma(i, x, y, l, a, relleno, linea="#ff000000", grosor=0, forma="rect", **k):
    c = {"id": i, "tipo": "forma", "x": x, "y": y, "l": l, "a": a, "rot": 0, "relleno": relleno, "linea": linea, "grosor": grosor, "guiones": 0, "grupo": 0,
         "bloqueado": 0, "forma": forma}
    c.update(k)
    return c


def parte_tablas(q, env, trab):
    larga = "Esta celda tiene un texto bastante largo que obliga a partir las líneas varias veces dentro de la celda"
    celdas = "Nombre\tNotas\n" + larga + "\tUno\u000bdos\u000btres\nunida\ttapada\nfin\tfin2"
    d = doc([historia(["x"], None)], [{"nombre": "1", "maestra": -1, "cuadros": [
        tabla(1, 150, 150, 900, 700, 4, 2, celdas, "u,2,0,1,2;f,1,0,ffd0d0;b,1,1,30,aa0000")]}])
    ruta = os.path.join(trab, "tabla.quati")
    json.dump(d, open(ruta, "w", encoding="utf-8"), ensure_ascii=False)
    rc, out = ejecutar(q, ["--abrir", ruta, "--pdf", "tabla.pdf", "--guardar", "tabla2.quati"], env, trab)
    pdf = open(os.path.join(trab, "tabla.pdf"), "rb").read()
    info = pdf_validar.analizar(pdf)
    piezas = pdf_validar.texto_de(info["contenidos"][0])
    texto = " ".join(piezas)
    verificar(rc == 0 and "Nombre" in texto and "Notas" in texto, "la tabla se exporta a PDF")
    verificar(len(piezas) >= 9 and sum(1 for t in piezas if t in ("Uno", "dos", "tres")) == 3, f"el texto de la celda se ajusta a varias líneas y el salto interno separa «Uno», «dos» y «tres» ({len(piezas)} trozos)")
    verificar("tapada" not in texto and "unida" in texto, "la celda unida (1x2) tapa el texto de la celda de su derecha")
    cont = info["contenidos"][0]
    verificar(b"1.000 0.815 0.815 rg" in cont, "fondo por celda (ffd0d0)")
    verificar(b"0.666 0.000 0.000 RG" in cont, "borde por celda (aa0000)")
    orden = [texto.index(t) for t in ("Nombre", "Notas", "Esta", "Uno", "unida", "fin")]
    verificar(orden == sorted(orden), "el texto de la tabla sale en orden de filas y columnas")
    g = json.load(open(os.path.join(trab, "tabla2.quati"), encoding="utf-8"))
    verificar(g["paginas"][0]["cuadros"][0]["formato_celdas"] == "u,2,0,1,2;f,1,0,ffd0d0;b,1,1,30,aa0000" and g["paginas"][0]["cuadros"][0]["celdas"] == celdas, "el formato de celdas y los saltos internos se guardan y se leen")
    # alto de fila automático y aviso de tabla más larga que su cuadro
    d["paginas"][0]["cuadros"][0]["a"] = 300
    json.dump(d, open(ruta, "w", encoding="utf-8"), ensure_ascii=False)
    out = ejecutar(q, ["--abrir", ruta, "--preflight", "--pdfx", "x4"], env, trab)[1]
    verificar("más altas que su cuadro" in out, f"una tabla que no cabe en su cuadro da aviso en el preflight ({[l for l in out.splitlines() if 'tabla' in l][:1]})")
    d["paginas"][0]["cuadros"][0]["a"] = 1500
    json.dump(d, open(ruta, "w", encoding="utf-8"), ensure_ascii=False)
    out = ejecutar(q, ["--abrir", ruta, "--preflight", "--pdfx", "x4"], env, trab)[1]
    verificar("más altas que su cuadro" not in out, "y si cabe no hay aviso")


# ---------------------------------------------------------------- (7) imprenta: aplanado, límite de tinta y comprobar el PDF escrito
def parte_imprenta(q, env, trab):
    # aplanar solo la zona transparente que tiene algo debajo
    solo = doc([historia(["x"], None)], [{"nombre": "1", "maestra": -1, "cuadros": [forma(1, 300, 300, 1200, 800, "#80ff0000")]}])
    solap = doc([historia(["x"], None)], [{"nombre": "1", "maestra": -1, "cuadros": [forma(1, 300, 300, 600, 400, "#ff2e7d4b"), forma(2, 600, 500, 1200, 800, "#80ff0000")]}])
    res = {}
    for nombre, d in (("solo", solo), ("solap", solap)):
        ruta = os.path.join(trab, f"aplanar-{nombre}.quati")
        json.dump(d, open(ruta, "w", encoding="utf-8"), ensure_ascii=False)
        rc, out = ejecutar(q, ["--abrir", ruta, "--pdfx", "x1a", "--pdf", f"aplanar-{nombre}.pdf"], env, trab)
        pdf = open(os.path.join(trab, f"aplanar-{nombre}.pdf"), "rb").read()
        res[nombre] = (pdf, pdf_validar.validar_pdfx(pdf, "x1a"))
    verificar(len(res["solo"][1]["imagenes"]) == 0, "una transparencia sin nada debajo no se rasteriza: sale como color mezclado con el papel, en vectores")
    im = res["solap"][1]["imagenes"]
    verificar(len(im) == 1, f"con algo debajo se aplana ({len(im)} imagen)")
    # el solape mide 300x200 dmm (30x20 mm) a 300 ppp: unos 354x236 px; el cuadro entero (120x80 mm) serían 1417x945
    verificar(im and im[0]["ancho"] < 500 and im[0]["alto"] < 330, f"solo se rasteriza la zona solapada, no el cuadro entero ({im[0]['ancho']}x{im[0]['alto']} px)")
    # límite de tinta total y negro enriquecido
    txt = doc([historia(["Negro enriquecido"], None)], [{"nombre": "1", "maestra": -1, "cuadros": [cuadro(1, 150, 150, 900, 300, 0), forma(2, 150, 600, 600, 300, "#ffff0000")]}])
    ruta = os.path.join(trab, "tinta.quati")
    json.dump(txt, open(ruta, "w", encoding="utf-8"), ensure_ascii=False)

    def tintas(extra):
        rc, out = ejecutar(q, ["--abrir", ruta, "--pdfx", "x1a", "--pdf", "tinta.pdf"] + extra, env, trab)
        pdf = open(os.path.join(trab, "tinta.pdf"), "rb").read()
        pdf_validar.validar_pdfx(pdf, "x1a")
        info = pdf_validar.analizar(pdf)
        c = info["contenidos"][0]
        return [tuple(float(v) for v in m) for m in re.findall(rb"(\d\.\d{3}) (\d\.\d{3}) (\d\.\d{3}) (\d\.\d{3}) k\b", c)]
    base = tintas([])
    verificar((0.0, 0.0, 0.0, 1.0) in base and (0.0, 1.0, 1.0, 0.0) in base, f"por defecto el negro es solo K y el rojo C0 M100 Y100 ({base})")
    rico = tintas(["--negro-rico"])
    verificar((0.6, 0.4, 0.4, 1.0) in rico and max(sum(t) for t in rico) <= 3.0 + 0.003, f"negro enriquecido C60 M40 Y40 K100 (240 %), dentro del 300 % por defecto ({rico})")
    for tope in (200, 150, 100):
        t = tintas(["--negro-rico", "--tac", str(tope)])
        verificar(max(sum(v) for v in t) <= tope / 100 + 0.004, f"límite de tinta total {tope} %: ningún color pasa ({max(sum(v) for v in t):.3f} <= {tope / 100})")
    t = tintas(["--tac", "150"])
    verificar(any(v[3] == 1.0 for v in t) and all(sum(v) <= 1.504 for v in t), "con el límite se quita tinta a CMY y el negro de K se mantiene")
    # comprobar el PDF ya escrito: lo bueno pasa y lo roto se detecta, igual que pdf_validar
    for perfil in ("x4", "x1a"):
        rc, out = ejecutar(q, ["--abrir", os.path.join(trab, "tabla.quati"), "--pdfx", perfil, "--pdf", f"ok-{perfil}.pdf"], env, trab)
        rc, out = ejecutar(q, ["--comprobar-pdf", os.path.join(trab, f"ok-{perfil}.pdf"), "--pdfx", perfil], env, trab)
        verificar(rc == 0 and "pdf comprobado 0 errores" in out, f"comprobar el PDF escrito ({perfil}): el bueno pasa ({out.strip()[-70:]})")
    ok4 = open(os.path.join(trab, "ok-x4.pdf"), "rb").read()
    ok1a = open(os.path.join(trab, "ok-x1a.pdf"), "rb").read()
    def rompe(datos, nombre, perfil, texto):
        ruta_r = os.path.join(trab, nombre)
        open(ruta_r, "wb").write(datos)
        rc, out = ejecutar(q, ["--comprobar-pdf", ruta_r, "--pdfx", perfil], env, trab)
        try:
            pdf_validar.validar_pdfx(datos, perfil) if perfil != "ninguno" else pdf_validar.analizar(datos)
            valida = True
        except Exception:
            valida = False
        verificar(rc != 0 and not valida, f"comprobar el PDF escrito: {texto} (Quati: rc {rc}; pdf_validar: {'acepta' if valida else 'rechaza'})")
    rompe(ok1a[:len(ok1a) - 40], "roto-corte.pdf", "x1a", "un PDF cortado se rechaza")
    rompe(ok4.replace(b"%PDF-1.6\n", b"%PDF-1.6\n%", 1), "roto-xref.pdf", "x4", "un desplazamiento xref que ya no coincide se rechaza")
    i = ok4.index(b"/Length ")
    rompe(ok4[:i] + b"/Length 9" + ok4[i + 8:].lstrip(b"0123456789")[0:0] + ok4[i + 8:] if False else ok4.replace(b"/Length ", b"/Length 1", 1), "roto-length.pdf", "x4", "un /Length que no coincide se rechaza")
    # un PDF normal (RGB) no pasa como X-1a
    rc, out = ejecutar(q, ["--abrir", os.path.join(trab, "tabla.quati"), "--pdf", "normal.pdf"], env, trab)
    rc, out = ejecutar(q, ["--comprobar-pdf", os.path.join(trab, "normal.pdf"), "--pdfx", "x1a"], env, trab)
    verificar(rc != 0 and "RGB" in out, f"un PDF normal no pasa como PDF/X-1a ({out.strip()[:80]})")
    rc, out = ejecutar(q, ["--comprobar-pdf", os.path.join(trab, "normal.pdf")], env, trab)
    verificar(rc == 0 and "0 errores" in out, "pero como PDF normal sí")


# ---------------------------------------------------------------- (5) con ventana
def parte_ventana(q, env, trab):
    def guion(nombre, lineas_g, destino):
        g = os.path.join(trab, nombre + ".txt")
        open(g, "w").write("\n".join(lineas_g) + "\n")
        r = subprocess.run([q, destino], capture_output=True, env=dict(env, SAGUI_ROTEIRO=g, HOME=trab), cwd=trab, timeout=60)
        verificar(r.returncode == 0, f"{nombre}: con ventana, Quati termina bien (rc={r.returncode})")
        return json.load(open(destino, encoding="utf-8"))
    # viñetas y numeración con los botones, niveles con Tab y Mayús+Tab, Intro hereda el formato
    cap1 = os.path.join(trab, "listas.png")
    g = guion("gui-listas", ["esperar 400", "clique 262 37", "arrastar 330 160 700 360", "esperar 200",
                             "texto Uno", "tecla 10", "texto Dos", "tecla 10", "texto Tres", "clique 527 69", "tecla 9",
                             "tecla 10", "texto Cuatro", "tecla 9 1", "tecla 10", "texto Cinco", "clique 561 69", "tecla 10", "texto Seis",
                             "tecla 10", "texto A", "tecla 9", "texto \tB", "esperar 200", "captura " + cap1, "ctrl s", "esperar 400", "sair"],
              os.path.join(trab, "gui-listas.quati"))
    h = g["historias"][0]
    verificar(h["texto"].startswith("Uno\nDos\nTres\nCuatro\nCinco\nSeis\nA"), f"el texto escrito con el teclado ({h['texto']!r})")
    ps = [(p["lista"], p["nivel"]) for p in h["parrafos"]]
    verificar(ps[:6] == [(0, 0), (0, 0), (1, 1), (1, 0), (6, 0), (6, 0)],
              f"el botón de viñetas la pone, Tab baja de nivel, Mayús+Tab sube, Intro hereda el formato y el botón de numeración cambia de clase ({ps})")
    verificar(os.path.exists(cap1) and open(cap1, "rb").read(8) == b"\x89PNG\r\n\x1a\n", "captura de las listas")
    shutil.copy(cap1, os.path.join(CAPTURAS, "H537-listas.png"))
    # un estilo desde el combo de la barra
    cap2 = os.path.join(trab, "estilo.png")
    g = guion("gui-estilo", ["esperar 400", "clique 262 37", "arrastar 330 160 700 360", "esperar 200", "texto Titulo de prueba",
                             "clique 700 69", "clique 712 91", "esperar 300", "captura " + cap2, "ctrl s", "esperar 400", "sair"],
              os.path.join(trab, "gui-estilo.quati"))
    pa = g["historias"][0]["parrafos"][0]
    nombre = g["estilos_parrafo"][pa["estilo"] - 1]["nombre"] if pa["estilo"] else None
    tam = g["estilos"][-1]["tam"]
    verificar(nombre == "T\u00edtulo" and tam == 28 and pa["desp"] == 150, f"elegir «Título» en el combo de la barra aplica el estilo al párrafo ({nombre}, {tam} pt)")
    shutil.copy(cap2, os.path.join(CAPTURAS, "H537-estilo.png"))
    # editar el texto de un cuadro girado en la propia página (edición en el espacio girado)
    d = doc([historia(["Texto girado inicial"], None)], [{"nombre": "1", "maestra": -1, "cuadros": [cuadro(1, 300, 300, 800, 300, 0, rot=30, linea="#ff1f4e79", grosor=10)]}])
    rot = os.path.join(trab, "rot.quati")
    json.dump(d, open(rot, "w", encoding="utf-8"), ensure_ascii=False)
    cap3 = os.path.join(trab, "giro.png")
    g = guion("gui-giro", ["esperar 400", "duplo 397 196", "esperar 200", "texto  y se edita girado", "esperar 200", "captura " + cap3, "ctrl s", "esperar 400", "sair"], rot)
    t = g["historias"][0]["texto"]
    ins = " y se edita girado"
    pos = t.index(ins) if ins in t else -1
    verificar(pos > 0 and t.replace(ins, "") == "Texto girado inicial" and pos < len("Texto girado inicial"),
              f"el doble clic en un cuadro girado 30 grados entra a escribir y el cursor cae donde se pulsó (pos {pos}: {t!r})")
    shutil.copy(cap3, os.path.join(CAPTURAS, "H537-giro.png"))


# ---------------------------------------------------------------- (8) SaguiOS (QEMU)
def parte_saguios(trab):
    pen = criar_pendrive("h537-pen", rotulo="QUATI")
    for nombre in ("listas", "tabs", "tabla", "flujo", "estilos"):
        mtools(pen, "mcopy", "-o", os.path.join(trab, nombre + ".quati"), f"p:/{nombre}.quati")
    extras = ["-device", "usb-ehci,id=ehci"] + pendrive_qemu(pen)

    def sacar(nome):
        local = os.path.join(SAIDA, "h537-" + nome)
        if os.path.exists(local):
            os.remove(local)
        mtools(pen, "mcopy", "-o", "p:/" + nome, local)
        verificar(os.path.exists(local), f"{nome} salió del pendrive")
        return open(local, "rb").read()

    with Maquina("h537", "ide", extras=extras) as m:
        m.esperar_serial("sagui:/$", 120)
        time.sleep(1)
        out = m.comando("montar usb0")
        verificar("Pendrive montado en /usb" in out, "el pendrive está montado")
        # el motor sin ventana dentro de SaguiOS: las mismas líneas que en el anfitrión
        out = m.comando("quati --abrir /usb/listas.quati --lineas --pdf /usb/l.pdf", 120)
        L = lineas(out)
        verificar([l["mk"] for l in L] == ["1.", "2.", "a)", "b)", "3.", "I.", "II.", "III.", "IV.", "", "-", "", "1)", "A.", "i."], f"SaguiOS: la numeración con niveles sale igual ({[l['mk'] for l in L]})")
        out = m.comando("quati --abrir /usb/tabs.quati --lineas", 120)
        T = lineas(out)
        verificar(len(T) == 9 and T[5]["tabs"][0][1] == 1 and T[6]["tabs"][0][1] == 2 and T[7]["tabs"][0][1] == 3 and T[4]["tabs"][0][1] == 0, "SaguiOS: tabuladores (izquierdo, derecho con relleno, centrado y decimal)")
        out = m.comando("quati --abrir /usb/flujo.quati --pdfx x1a --pdf /usb/f.pdf", 180)
        out = m.comando("quati --comprobar-pdf /usb/f.pdf --pdfx x1a", 60)
        verificar("pdf comprobado 0 errores" in out, f"SaguiOS: comprobar el PDF/X-1a escrito ({out[-80:]})")
        pdf = sacar("f.pdf")
        info = pdf_validar.validar_pdfx(pdf, "x1a")
        textos = [f"elemento {i} con algo más de texto" for i in range(14)]
        esperado = "".join(f"{i + 1}." + t.replace(" ", "") for i, t in enumerate(textos))
        verificar(re.sub(r"\s+", "", "".join(texto_pdf(info))) == esperado, "SaguiOS: PDF/X-1a con listas: el texto sale entero y en orden")
        out = m.comando("quati --abrir /usb/tabla.quati --pdf /usb/t.pdf", 120)
        tp = " ".join(texto_pdf(pdf_validar.analizar(sacar("t.pdf"))))
        verificar("Nombre" in tp and "unida" in tp and "tapada" not in tp, "SaguiOS: tabla con celdas unidas y texto ajustado")

        # la ventana con clics: viñetas con el botón, estilo con el combo de la barra y una tabla con su diálogo
        m.comando("quati &")
        m.esperar_serial("quati: pronto", 30)
        time.sleep(1.0)
        w = h496.janela(m.serial(), "Quati")
        S = m.serial()
        def boton(i):
            g = [tuple(int(v) for v in x) for x in re.findall(r"quati: pos boton (\d+) (-?\d+) (-?\d+) (-?\d+) (-?\d+)", S) if int(x[0]) == i][-1]
            return g[1] + g[3] // 2, g[2] + g[4] // 2
        def formato(i):
            g = [tuple(int(v) for v in x) for x in re.findall(r"quati: pos formato (\d+) (-?\d+) (-?\d+) (-?\d+) (-?\d+)", S) if int(x[0]) == i][-1]
            return g[1] + g[3] // 2, g[2] + g[4] // 2
        ex, ey, el, ea = [int(v) for v in re.findall(r"quati: pos estilo (-?\d+) (-?\d+) (-?\d+) (-?\d+)", S)[-1]]
        zoom, ox, oy = [int(v) for v in re.findall(r"quati: vista zoom (\d+) origen (-?\d+) (-?\d+)", S)[-1]]
        en_hoja = lambda lx, ly: (w["x"] + ox + lx * zoom // 1000, w["y"] + oy + ly * zoom // 1000)
        marca = len(m.serial())
        m.clique(w["x"] + boton(6)[0], w["y"] + boton(6)[1])
        time.sleep(0.4)
        m.arrastar(*en_hoja(300, 300), *en_hoja(1500, 900))
        h496.esperar(m, r"quati: editar texto cuadro \d+", 10, marca)
        m.digitar("Titulo del boletin", 0.07)
        m.clique(w["x"] + ex + 20, w["y"] + ey + 10)                   # abre el combo de estilos
        time.sleep(0.6)
        m.clique(w["x"] + ex + 20, w["y"] + ey + ea + 10)               # el primero: «Título»
        time.sleep(0.6)
        m.captura("H537-saguios-estilo")
        marca = len(m.serial())
        m.tecla("ret", 0.2)
        m.digitar("Primer punto", 0.07)
        m.clique(w["x"] + formato(8)[0], w["y"] + formato(8)[1])       # botón de viñetas
        m.tecla("ret", 0.2)
        m.digitar("Segundo punto", 0.07)
        m.tecla("tab", 0.3)                                             # Tab: baja de nivel
        m.tecla("esc", 0.5)
        m.captura("H537-saguios-listas")
        m.tecla("ctrl-s", 0.6)
        m.esperar_serial('"Guardar como"', 15)
        time.sleep(0.5)
        for _ in range(40):
            m.tecla("backspace", 0.03)
        m.digitar("/usb/gui537.quati", 0.05)
        m.tecla("ret", 0.6)
        h496.esperar(m, r"quati: guardado /usb/gui537.quati \d+ bytes 1 paginas", 15, marca)
        g = json.loads(sacar("gui537.quati").decode("utf-8"))
        h = g["historias"][0]
        ps = [(p["lista"], p["nivel"], p["estilo"]) for p in h["parrafos"]]
        verificar(h["texto"] == "Titulo del boletin\nPrimer punto\nSegundo punto" and ps[0][2] == 1 and ps[1][0] == 1 and ps[2][:2] == (1, 1),
                  f"SaguiOS: el estilo del combo, la viñeta del botón y el nivel con Tab se guardan ({ps})")
        verificar(g["estilos_parrafo"][0]["nombre"] == "T\u00edtulo", "SaguiOS: los estilos básicos viajan en el .quati")
        # tabla con el diálogo de la celda
        marca = len(m.serial())
        m.clique(w["x"] + boton(11)[0], w["y"] + boton(11)[1])          # herramienta «Tabla»
        time.sleep(0.4)
        m.arrastar(*en_hoja(300, 1200), *en_hoja(1600, 1800))
        h496.esperar(m, r"quati: nuevo cuadro \d+ tipo tabla", 10, marca)
        time.sleep(0.5)
        m.clique(w["x"] + boton(5)[0], w["y"] + boton(5)[1])
        time.sleep(0.3)
        m.clique(*en_hoja(516, 1300), duplo=True)                       # doble clic en la primera celda
        m.esperar_serial('"Celda de la tabla"', 15)
        time.sleep(0.5)
        for _ in range(30):
            m.tecla("backspace", 0.03)
        m.digitar("Hola celda", 0.06)
        m.tecla("ret", 0.8)
        m.captura("H537-saguios-tabla")
        marca = len(m.serial())
        m.tecla("ctrl-s", 1.0)
        h496.esperar(m, r"quati: guardado /usb/gui537.quati \d+ bytes 1 paginas", 15, marca)
        g = json.loads(sacar("gui537.quati").decode("utf-8"))
        tabla_g = [c for c in g["paginas"][0]["cuadros"] if c["tipo"] == "tabla"]
        verificar(tabla_g and tabla_g[0]["celdas"].startswith("Hola celda\t"), f"SaguiOS: el diálogo de la celda de una tabla guarda su texto ({tabla_g[0]['celdas'][:30]!r})")


def principal():
    q, env, trab, ruta_flujo, textos_flujo = principal_portable()
    parte_pdf(q, env, trab, ruta_flujo, textos_flujo)
    parte_formato(q, env, trab)
    parte_estilos(q, env, trab)
    parte_tablas(q, env, trab)
    parte_imprenta(q, env, trab)
    parte_ventana(q, env, trab)
    if not os.environ.get("H537_SOLO_PORTABLE"):
        parte_saguios(trab)
    print("H537 OK")


if __name__ == "__main__":
    principal()
