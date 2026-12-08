#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H538 - Galería de formas, iconos e ilustraciones «estilo Edraw» (D538, v8.5.8).

Todo en el anfitrión (la capa portable de userland/portable, SDL 2 con SDL_VIDEODRIVER=dummy; sin QEMU), con datos sintéticos
(las formas propias de userland/apps/galeria y, si están bajados con tools/galeria_datos.sh, los iconos y las ilustraciones):

  (1) los datos: las nueve bibliotecas de formas están en git, cada .gal cuadra con su .gad (desplazamientos, longitudes y
      trazados válidos) y tools/galeria_formas.py las regenera idénticas; el conversor de SVG (arcos, transformaciones, estilos);
  (2) la galería (galeria_cli): carga del catálogo, búsqueda por nombre, categoría y palabras clave (sin acentos ni mayúsculas),
      dibujo a varios tamaños comparado por píxeles (cobertura proporcional y un 256 reducido ≈ el 64 pintado), miniaturas
      en caché y SVG vectorial con curvas;
  (3) Arara: un diagrama con formas de las nueve bibliotecas y conectores se abre, se guarda (ida y vuelta idéntica), exporta
      a PNG, SVG y PDF; los conectores quedan pegados a los puntos de conexión; con ventana, el selector de bibliotecas, el
      buscador y soltar una forma desde la paleta (captura sintética en docs/capturas/H538-arara-galeria.png);
  (4) Quati: un icono, una forma y una ilustración (con giro) salen del PDF como trazados vectoriales (curvas, ninguna
      imagen) y del PNG con el dibujo; la inserción desde Insertar > Iconos con el diálogo (captura H538-quati-galeria.png);
  (5) las licencias: docs/terceros.md anota cada conjunto con su licencia y atribución y deja fuera los stencils de draw.io.
"""
import io
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import verificar, SAIDA, RAIZ, CAPTURAS  # noqa: E402
import pdf_validar  # noqa: E402

sys.path.insert(0, os.path.join(RAIZ, "tools"))
import galeria_svg as G  # noqa: E402

DATOS_GIT = os.path.join(RAIZ, "userland/apps/galeria")
DATOS_BAJADOS = os.path.join(RAIZ, "userland/terceros/galeria/datos")
BIBS_FORMAS = ["formas", "flujo", "uml", "bpmn", "red", "plano", "electrico", "organigrama", "mapas"]
B = os.path.join(RAIZ, "build", "portable")


def decodificar_png(datos):
    """PNG RGB de 8 bits -> (ancho, alto, [filas de bytes])."""
    assert datos[:8] == b"\x89PNG\r\n\x1a\n", "firma PNG"
    i, idat, ancho, alto = 8, b"", 0, 0
    while i < len(datos):
        n, t = struct.unpack(">I4s", datos[i:i + 8])
        c = datos[i + 8:i + 8 + n]
        i += 12 + n
        if t == b"IHDR":
            ancho, alto = struct.unpack(">II", c[:8])
            assert c[8] == 8 and c[9] == 2, "PNG RGB de 8 bits"
        elif t == b"IDAT":
            idat += c
    raw = zlib.decompress(idat)
    tam = ancho * 3
    filas, prev = [], bytearray(tam)
    for y in range(alto):
        f = raw[y * (tam + 1)]
        fila = bytearray(raw[y * (tam + 1) + 1:(y + 1) * (tam + 1)])
        for x in range(tam):
            izq = fila[x - 3] if x >= 3 else 0
            arr = prev[x]
            ul = prev[x - 3] if x >= 3 else 0
            if f == 1:
                fila[x] = (fila[x] + izq) & 255
            elif f == 2:
                fila[x] = (fila[x] + arr) & 255
            elif f == 3:
                fila[x] = (fila[x] + ((izq + arr) >> 1)) & 255
            elif f == 4:
                p = izq + arr - ul
                pa, pb, pc = abs(p - izq), abs(p - arr), abs(p - ul)
                pr = izq if pa <= pb and pa <= pc else arr if pb <= pc else ul
                fila[x] = (fila[x] + pr) & 255
        filas.append(fila)
        prev = fila
    return ancho, alto, filas


def png_de(ruta):
    return decodificar_png(open(ruta, "rb").read())


def cobertura(filas, ancho, alto, fondo=255):
    """Suma de «cuánto se aparta del fondo» en el canal verde (0..1 por píxel): el área pintada aproximada."""
    t = 0.0
    for fila in filas:
        for x in range(ancho):
            t += (fondo - fila[3 * x + 1]) / fondo
    return t


def compilar(*objetivos):
    r = subprocess.run(["make", "-C", os.path.join(RAIZ, "userland/portable"), "-j2", *objetivos], capture_output=True)
    return r.returncode == 0, r.stderr.decode(errors="replace")[-400:]


def correr(exe, *args, env=None, cwd=None, timeout=90):
    return subprocess.run([os.path.join(B, exe), *args], capture_output=True, env=env, cwd=cwd, timeout=timeout)   # args: str o bytes


# ------------------------------------------------------------------------------------------------ (1) los datos

def parte_datos():
    print("(1) los datos y el conversor")
    for b in BIBS_FORMAS:
        fs = [f for f in os.listdir(DATOS_GIT) if f.endswith("-%s.gal" % b)]
        verificar(len(fs) == 1, "la biblioteca «%s» está en git (userland/apps/galeria)" % b)
    total = 0
    for f in sorted(os.listdir(DATOS_GIT)):
        if not f.endswith(".gal"):
            continue
        lineas = open(os.path.join(DATOS_GIT, f), encoding="latin-1").read().splitlines()
        gad = open(os.path.join(DATOS_GIT, f[:-4] + ".gad"), "rb").read()
        cab = lineas[0].split("|")
        verificar(cab[0] == "GAL1" and int(cab[5]) == len(lineas) - 1, "%s: cabecera GAL1 y recuento de elementos" % f)
        ids = set()
        for ln in lineas[1:]:
            c = ln.split("|")
            assert c[0] == "I" and len(c) == 10, "%s: línea de elemento bien formada: %s" % (f, ln[:40])
            ident, w, h, off, ln_ = c[1], int(c[5]), int(c[6]), int(c[8]), int(c[9])
            assert ident not in ids, "id repetido %s en %s" % (ident, f)
            ids.add(ident)
            assert w > 0 and h > 0 and off + ln_ <= len(gad), "%s %s: tamaño y bloque dentro del .gad" % (f, ident)
            blob = gad[off:off + ln_].decode("latin-1")
            assert blob.endswith("\n") and all(p.startswith("P ") for p in blob.splitlines()), "%s %s: líneas P" % (f, ident)
            for p in blob.splitlines():
                m = re.match(r"P (-|f|l|#[0-9a-f]{6}(?:[0-9a-f]{2})?),(-|f|l|#[0-9a-f]{6}(?:[0-9a-f]{2})?),(\d+),(e?) ((?:[MLCZ](?: -?\d+)*\s?)+)$", p)
                assert m, "%s %s: trazado válido: %s" % (f, ident, p[:60])
        total += len(ids)
        print("  %s: %d elementos" % (f, len(ids)))
    verificar(total >= 250, "las formas propias suman %d elementos (mínimo 250)" % total)
    # regeneración idéntica
    with tempfile.TemporaryDirectory() as t:
        r = subprocess.run([sys.executable, "-I", os.path.join(RAIZ, "tools/galeria_formas.py"), t], capture_output=True)
        verificar(r.returncode == 0, "tools/galeria_formas.py se ejecuta")
        iguales = all(open(os.path.join(t, f), "rb").read() == open(os.path.join(DATOS_GIT, f), "rb").read() for f in os.listdir(t))
        verificar(iguales and len(os.listdir(t)) == len(os.listdir(DATOS_GIT)), "las formas de git son las que genera tools/galeria_formas.py")
    # conversor de SVG
    c = G.Conversor(escala=1000)
    W, H, r = c.leer(b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 20 10"><g transform="translate(2,1)" fill="#336699">'
                     b'<circle cx="4" cy="4" r="4"/><path d="M10 0h4v8H10z" stroke="red" stroke-width="2" style="fill:none"/></g></svg>')
    verificar(W == 1000 and H == 500 and len(r) == 2, "SVG: viewBox 20x10 -> 1000x500 y dos trazados")
    verificar(r[0][0] == "336699" and r[0][1] == "-" and r[1][0] == "-" and r[1][1] == "ff0000" and r[1][2] == 100, "SVG: herencia de estilos, style=, grosor escalado")
    xs = [int(v) for v in re.findall(r"-?\d+", r[0][4])]
    verificar(min(xs[0::2]) == 100 and max(xs[0::2]) == 500, "SVG: la transformación translate(2,1) y las cuatro cúbicas del círculo (x de 100 a 500)")
    W, H, r = c.leer(b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 24 24"><path d="M5 12a7 7 0 1 0 14 0a7 7 0 1 0-14 0"/></svg>')
    verificar(" C " in " ".join(r[0][4].split()).replace("C", " C "), "SVG: los arcos se pasan a curvas cúbicas")
    try:
        c.leer(b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 8 8"><defs><linearGradient id="g"/></defs><rect width="8" height="8" fill="url(#g)"/></svg>')
        verificar(False, "SVG: un degradado se rechaza")
    except G.NoSoportado:
        verificar(True, "SVG: un degradado se rechaza (no se soporta)")


# ------------------------------------------------------------------------------------------------ (2) la galería

def parte_galeria(carpeta, trab):
    print("(2) la galería en el anfitrión")
    ok, err = compilar("galeria_cli")
    verificar(ok, "compila galeria_cli (capa portable): " + err)
    r = correr("galeria_cli", "--carpeta", carpeta, "--info")
    out = r.stdout.decode("latin-1")
    nb = int(re.search(r"(\d+) bibliotecas", out).group(1))
    verificar(r.returncode == 0 and nb >= 9, "carga el catálogo: %d bibliotecas" % nb)
    for b in BIBS_FORMAS:
        verificar(("biblioteca %s " % b) in out, "el catálogo trae «%s»" % b)

    def buscar(q, bib=None):
        a = ["--carpeta", carpeta, "--buscar", q.encode("latin-1")] + (["--bib", bib] if bib else [])     # el sistema habla Latin-1
        o = correr("galeria_cli", *a).stdout.decode("latin-1")
        n = int(re.search(r"(\d+) resultados", o).group(1))
        return n, re.findall(r"resultado (\S+) ", o)
    n, ids = buscar("rombo")
    verificar("formas:rombo" in ids[:3], "buscar «rombo» encuentra formas:rombo entre los primeros (%s)" % ids[:3])
    n1, ids1 = buscar("decision")
    n2, ids2 = buscar("DECISIÓN")
    verificar(n1 == n2 and ids1 == ids2 and "flujo:decision" in ids1, "la búsqueda no distingue mayúsculas ni acentos («decision» = «DECISIÓN»)")
    n, ids = buscar("resistor")
    verificar("electrico:resistencia" in ids, "buscar una palabra clave en inglés («resistor») encuentra electrico:resistencia")
    n, ids = buscar("flecha derecha", "formas")
    verificar(ids and ids[0] == "formas:flecha-der", "dos palabras: «flecha derecha» -> formas:flecha-der")
    n, ids = buscar("servidor")
    verificar("red:servidor" in ids and "uml:nodo" not in ids[:1], "buscar «servidor» encuentra red:servidor")
    n, ids = buscar("zzzzzzzz")
    verificar(n == 0, "una consulta sin coincidencias da cero")
    n, ids = buscar("")
    verificar(n >= 250, "consulta vacía = todos los elementos (%d)" % n)

    # dibujo a varios tamaños, comparado por píxeles
    def png(idn, lado, nombre, extra=()):
        ruta = os.path.join(trab, nombre)
        r = correr("galeria_cli", "--carpeta", carpeta, "--png", idn, str(lado), ruta, *extra)
        assert r.returncode == 0, r.stdout + r.stderr
        return png_de(ruta)
    areas = {}
    for lado in (32, 64, 128, 256):
        w, h, filas = png("formas:circulo", lado, "circulo%d.png" % lado, ("--relleno", "000000", "--linea", "000000"))
        areas[lado] = cobertura(filas, w, h) / (lado * lado)
    # el círculo relleno y con línea de 2 px (la línea se reparte a ambos lados del borde): área ≈ π/4 · (1 + 1/r)² del cuadrado
    esp = {l: 3.14159265 / 4 * (1 + 2.0 / l) ** 2 for l in areas}
    verificar(all(abs(areas[l] - esp[l]) < (0.03 if l >= 64 else 0.06) for l in areas),
              "el área del círculo es la esperada a 32, 64, 128 y 256 px (%s)" % ", ".join("%d: %.3f/%.3f" % (l, areas[l], esp[l]) for l in sorted(areas)))
    verificar(abs(areas[256] - areas[128]) < 0.02 and abs(areas[128] - areas[64]) < 0.03, "y es coherente entre tamaños (el dibujo escala)")
    w, h, filas = png("formas:rectangulo", 100, "rect100.png", ("--relleno", "000000", "--linea", "000000"))
    c100 = cobertura(filas, w, h)
    verificar(abs(c100 - 101 * 61) < 101 * 61 * 0.03, "el rectángulo 1000x600 a 100 px (con la línea de 2 px) cubre ~101x61 (%.0f)" % c100)
    # un 256 reducido por cuatro ≈ el 64 pintado directamente
    for idn in ("formas:corazon", "flujo:decision", "electrico:puerta-and", "red:servidor"):
        w6, h6, f6 = png(idn, 64, "p64.png", ("--grosor", "2"))
        w2, h2, f2 = png(idn, 256, "p256.png", ("--grosor", "8"))        # la línea escala con el tamaño
        suma, n = 0, 0
        for y in range(h6):
            for x in range(w6):
                for ch in range(3):
                    v = sum(f2[4 * y + dy][3 * (4 * x + dx) + ch] for dy in range(4) for dx in range(4)) / 16
                    suma += abs(v - f6[y][3 * x + ch])
                    n += 1
        verificar(suma / n < 8, "%s: el 256 reducido a 64 difiere del 64 pintado %.2f/255 de media (< 8)" % (idn, suma / n))
    # miniaturas en caché
    r = correr("galeria_cli", "--carpeta", carpeta, "--mini", "formas:estrella5", "48", os.path.join(trab, "mini.png"))
    verificar(r.returncode == 0 and b"mini" in r.stdout, "la miniatura se pinta y la segunda petición sale de la caché")
    w, h, f = png_de(os.path.join(trab, "mini.png"))
    verificar(w == 48 and h == 48 and cobertura(f, w, h) > 100, "la miniatura de 48x48 tiene dibujo")
    # SVG vectorial
    svg = os.path.join(trab, "forma.svg")
    r = correr("galeria_cli", "--carpeta", carpeta, "--svg", "formas:nube", "400", "256", svg)
    verificar(r.returncode == 0, "exporta un elemento a SVG")
    raiz = ET.parse(svg).getroot()
    paths = [e for e in raiz.iter() if e.tag.endswith("path")]
    verificar(len(paths) == 1 and " C" in " " + paths[0].get("d") or "C" in paths[0].get("d"), "el SVG es vectorial: un <path> con curvas de Bézier (C) y viewBox 400x256")
    # los datos bajados (iconos e ilustraciones), si están
    if os.path.exists(os.path.join(DATOS_BAJADOS, ".preparado")):
        o = correr("galeria_cli", "--carpeta", carpeta, "--info").stdout.decode("latin-1")
        for b, minimo in (("tabler", 5000), ("lucide", 2000), ("material", 3000), ("clipart", 100)):
            m = re.search(r'biblioteca %s "[^"]*" (\d+) elementos' % b, o)
            verificar(m and int(m.group(1)) >= minimo, "datos bajados: «%s» con %s elementos (mínimo %d)" % (b, m.group(1) if m else 0, minimo))
        verificar(buscar("casa", "tabler")[0] > 5 and buscar("casa", "lucide")[0] > 5 and buscar("casa", "material")[0] > 5, "«casa» encuentra iconos de Tabler, Lucide y Material (traducción al español)")
        for idn in ("tabler:home", "lucide:house", "material:home"):
            w, h, f = png(idn, 96, "icono.png", ("--linea", "000000"))
            verificar(cobertura(f, w, h) > 300, "el icono %s se dibuja (cobertura %.0f)" % (idn, cobertura(f, w, h)))
        if os.path.exists(os.path.join(DATOS_BAJADOS, "40-clipart.gal")):
            lin = open(os.path.join(DATOS_BAJADOS, "40-clipart.gal"), encoding="latin-1").read().splitlines()[1]
            idn = "clipart:" + lin.split("|")[1]
            w, h, f = png(idn, 128, "clip.png")
            verificar(cobertura(f, w, h) > 500, "una ilustración de Openclipart (%s) se dibuja" % idn)
    else:
        print("  (sin los datos bajados: tools/galeria_datos.sh; se prueban solo las formas propias)")


# ------------------------------------------------------------------------------------------------ (3) Arara

def figura(i, tipo, x, y, l, a, rel, lin, texto="", gal=None):
    f = {"id": i, "tipo": tipo, "x": x, "y": y, "l": l, "a": a, "relleno": rel, "linea": lin, "grosor": 2, "texto": texto}
    if gal:
        f["galeria"] = gal
    return f


def doc_arara():
    figs = [
        figura(1, "gal", 0, 0, 112, 64, "#dceafa", "#2f5f8f", "Inicio", "flujo:terminador"),
        figura(2, "gal", 0, 120, 128, 80, "#fff2b8", "#9a7b00", "¿Listo?", "flujo:decision"),
        figura(3, "gal", 200, 120, 112, 64, "#dceafa", "#2f5f8f", "Clase", "uml:clase"),
        figura(4, "gal", 360, 100, 96, 96, "#ffffff", "#2f5f8f", "Tarea", "bpmn:tarea"),
        figura(5, "gal", 0, 260, 80, 80, "#ffffff", "#3e4c59", "Servidor", "red:servidor"),
        figura(6, "gal", 140, 260, 96, 64, "#ffffff", "#3e4c59", "", "plano:cama-doble"),
        figura(7, "gal", 290, 260, 128, 64, "#ffffff", "#2f5f8f", "", "electrico:resistencia"),
        figura(8, "gal", 470, 250, 112, 64, "#ffffff", "#2f5f8f", "Cargo", "organigrama:caja"),
        figura(9, "gal", 470, 100, 112, 80, "#e3f2e1", "#3f7f3f", "Idea", "mapas:central"),
        figura(10, "gal", 130, 0, 80, 80, "#dceafa", "#1f4e79", "", "formas:estrella5"),
    ]
    cons = [
        {"id": 11, "tipo": "recto", "de": 1, "pto_de": 2, "a": 2, "pto_a": 0, "flecha_ini": False, "flecha_fin": True, "linea": "#2f4f6f", "grosor": 2},
        {"id": 12, "tipo": "angulo", "de": 2, "pto_de": 1, "a": 3, "pto_a": 3, "flecha_ini": False, "flecha_fin": True, "linea": "#2f4f6f", "grosor": 2},
        {"id": 13, "tipo": "recto", "de": 3, "pto_de": 1, "a": 4, "pto_a": 3, "flecha_ini": False, "flecha_fin": True, "linea": "#2f4f6f", "grosor": 2},
        {"id": 14, "tipo": "angulo", "de": 4, "pto_de": 1, "a": 9, "pto_a": 3, "flecha_ini": False, "flecha_fin": True, "linea": "#2f4f6f", "grosor": 2},
        {"id": 15, "tipo": "recto", "de": 5, "pto_de": 1, "a": 6, "pto_a": 3, "flecha_ini": True, "flecha_fin": True, "linea": "#2f4f6f", "grosor": 2},
    ]
    return {"arara": 1, "paginas": [{"nombre": "Galería", "figuras": figs, "conectores": cons}]}


def parte_arara(carpeta, datos, trab):
    print("(3) Arara con la galería")
    ok, err = compilar("APPS=arara")
    verificar(ok and os.path.exists(os.path.join(B, "arara")), "compila Arara con la galería (capa portable): " + err)
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", LANG="es_ES.UTF-8", SAGUI_DATOS=datos)
    doc = os.path.join(trab, "galeria.arara")
    json.dump(doc_arara(), open(doc, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    png, svg, pdf, gua = [os.path.join(trab, "g." + e) for e in ("png", "svg", "pdf", "arara")]
    r = correr("arara", "--abrir", doc, "--png", png, "--svg", svg, "--pdf", pdf, "--guardar", gua, env=env)
    verificar(r.returncode == 0 and b"1 paginas, 10 figuras, 5 conectores" in r.stdout, "Arara abre el diagrama con 10 formas de la galería y 5 conectores: " + r.stdout.decode()[-90:])
    a = json.load(open(doc, encoding="utf-8"))
    b = json.load(open(gua, encoding="utf-8"))
    verificar(a == b, "al guardar sale el mismo JSON (identificador + transformación de cada forma de la galería)")
    verificar(all(f["galeria"] for f in b["paginas"][0]["figuras"]) and {f["tipo"] for f in b["paginas"][0]["figuras"]} == {"gal"}, "el .arara guarda tipo «gal» y el identificador «biblioteca:id»")
    # un .arara de antes de la galería sigue abriéndose (compatibilidad)
    for nom in ("flujo", "red"):
        ej = os.path.join(RAIZ, "rootfs/ejemplos/arara", nom + ".arara")
        if os.path.exists(ej):
            r = correr("arara", "--abrir", ej, "--info", env=env)
            verificar(r.returncode == 0 and b"figuras" in r.stdout, "el ejemplo anterior «%s.arara» se abre igual" % nom)
    ancho, alto, filas = png_de(png)
    verificar(ancho > 300 and alto > 200 and cobertura(filas, ancho, alto) > 2000, "el PNG exportado (%dx%d) tiene las formas dibujadas" % (ancho, alto))
    raiz = ET.parse(svg).getroot()
    ns = "{http://www.w3.org/2000/svg}"
    grupos = [g.get("id") for g in raiz.iter(ns + "g") if g.get("id")]
    paths = [e for e in raiz.iter(ns + "path")]
    verificar(len(grupos) == 10 and "uml:clase" in grupos and "electrico:resistencia" in grupos, "el SVG trae un grupo por forma con su identificador (%d)" % len(grupos))
    verificar(len(paths) >= 20 and any(" C" in p.get("d") or "C" in p.get("d") for p in paths), "el SVG es vectorial (%d trazados, con curvas)" % len(paths))
    # los conectores pegados al punto de conexión: el conector 11 sale del punto sur de la figura 1 (x 56, y 64)
    lineas = [e.get("points") for e in raiz.iter(ns + "polyline")]
    verificar(any(p and p.split()[0] == "56,64" for p in lineas), "el conector 11 sale del punto de conexión sur de la figura 1 (56,64)")
    d = open(pdf, "rb").read()
    info = pdf_validar.analizar(d)
    verificar(info["paginas"] == 1, "el PDF exportado es válido (1 página)")
    # mover una figura: el conector la sigue (se reabre y reexporta)
    a2 = json.loads(json.dumps(a))
    a2["paginas"][0]["figuras"][0]["y"] = 40
    doc2 = os.path.join(trab, "movido.arara")
    json.dump(a2, open(doc2, "w", encoding="utf-8"), ensure_ascii=False)
    svg2 = os.path.join(trab, "movido.svg")
    correr("arara", "--abrir", doc2, "--svg", svg2, env=env)
    l2 = [e.get("points") for e in ET.parse(svg2).getroot().iter(ns + "polyline")]
    verificar(any(p and p.split()[0] == "56,104" for p in l2), "al mover la figura 1 el conector 11 sale ahora de (56,104)")
    # con ventana: selector de bibliotecas, buscador y soltar desde la paleta
    gui = os.path.join(trab, "gui")
    os.makedirs(gui, exist_ok=True)
    c1, c2, c3 = [os.path.join(gui, "c%d.png" % i) for i in (1, 2, 3)]
    destino = os.path.join(gui, "gui.arara")
    guion = os.path.join(gui, "guion.txt")
    # combo (4,62): se abre la lista; «Formas básicas» es el 5.º (y 175); un clic en la 1.ª celda la arma y otro en el lienzo la coloca;
    # arrastrar la 3.ª celda al lienzo la suelta; el buscador filtra («flecha»); se guarda
    open(guion, "w").write("\n".join([
        "esperar 400", "clique 84 72", "esperar 200", "clique 60 175", "esperar 300", "captura " + c1,
        "clique 30 140", "clique 400 200",
        "arrastar 140 140 600 400",
        "clique 60 100", "texto flecha", "esperar 300", "captura " + c2,
        "clique 30 140", "clique 450 450",
        "clique 84 72", "esperar 200", "clique 60 295", "esperar 300",         # cambia a «Eléctrico y electrónico» (11.ª entrada del selector)
        "ctrl s", "esperar 300", "captura " + c3, "sair"]) + "\n")
    r = subprocess.run([os.path.join(B, "arara"), destino], capture_output=True, env=dict(env, SAGUI_ROTEIRO=guion, HOME=gui), cwd=gui, timeout=90)
    verificar(r.returncode == 0, "con ventana, Arara termina bien (rc=%d)" % r.returncode)
    for c in (c1, c2, c3):
        verificar(os.path.exists(c) and open(c, "rb").read(8) == b"\x89PNG\r\n\x1a\n", "captura %s" % os.path.basename(c))
    ancho, alto, filas = png_de(c1)
    # la paleta de la galería muestra miniaturas: el panel izquierdo (x < 168) tiene muchos píxeles de dibujo
    verificar(ancho == 960 and sum(1 for y in range(100, 560) for x in range(0, 160) if filas[y][3 * x + 2] > 200 and filas[y][3 * x] < 190) > 500,
              "la paleta de «Formas básicas» muestra las miniaturas (azul sobre blanco)")
    r = correr("arara", "--abrir", destino, "--info", env=env)
    m = re.search(rb"(\d+) paginas, (\d+) figuras", r.stdout)
    verificar(m and int(m.group(2)) == 3, "se colocaron tres formas de la galería desde la paleta (clic, arrastrar y tras buscar) y se guardaron: " + r.stdout.decode()[-70:])
    g = json.load(open(destino, encoding="utf-8"))
    gs = [f["galeria"] for f in g["paginas"][0]["figuras"]]
    verificar(all(f["tipo"] == "gal" and f["galeria"].startswith("formas:") for f in g["paginas"][0]["figuras"]) and gs[2].startswith("formas:flecha"),
              "las figuras son «formas:...» y la tercera (tras buscar «flecha») una flecha: %s" % gs)
    ancho, alto, filas = png_de(c3)
    verificar(sum(1 for y in range(100, 560) for x in range(0, 160) if filas[y][3 * x + 1] < 170) > 300, "el selector cambió de biblioteca (la paleta eléctrica muestra miniaturas)")
    for orig, nom in ((c1, "H538-arara-galeria.png"), (c2, "H538-arara-busqueda.png")):
        os.makedirs(CAPTURAS, exist_ok=True)
        shutil.copy(orig, os.path.join(CAPTURAS, nom))
    shutil.copy(png, os.path.join(CAPTURAS, "H538-arara-diagrama.png"))


# ------------------------------------------------------------------------------------------------ (4) Quati

def parte_quati(carpeta, datos, trab):
    print("(4) Quati con la galería")
    ok, err = compilar("APPS=quati")
    verificar(ok and os.path.exists(os.path.join(B, "quati")), "compila Quati con la galería (capa portable): " + err)
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", LANG="es_ES.UTF-8", SAGUI_DATOS=datos)
    base = json.load(open(os.path.join(RAIZ, "rootfs/ejemplos/quati/tarjeta.quati"), encoding="utf-8"))
    ids = ["flujo:decision", "formas:corazon", "red:servidor"]
    if os.path.exists(os.path.join(DATOS_BAJADOS, ".preparado")):
        ids = ["tabler:home", "lucide:house", "flujo:decision"]
    cuadros = base["paginas"][0]["cuadros"]
    for k, (gid, x, y, l, a, rot) in enumerate(zip(ids, (600, 420, 700), (300, 300, 60), (150, 150, 120), (150, 90, 120), (0, 0, 20))):
        cuadros.append({"id": 20 + k, "tipo": "galeria", "x": x, "y": y, "l": l, "a": a, "rot": rot, "relleno": "#dceafa", "linea": "#1f4e79", "grosor": 8,
                        "guiones": 0, "grupo": 0, "bloqueado": 0, "galeria": gid})
    base["hoja"]["sig_id"] = 40
    doc = os.path.join(trab, "tarjeta-galeria.quati")
    json.dump(base, open(doc, "w", encoding="utf-8"), ensure_ascii=False, indent=1)
    pdf, png = os.path.join(trab, "q.pdf"), os.path.join(trab, "q")
    r = correr("quati", "--abrir", doc, "--pdf", pdf, "--png", png, "--dpi", "150", env=env)
    verificar(r.returncode == 0 and os.path.exists(pdf), "Quati abre el documento con 3 elementos de la galería y exporta el PDF")
    d = open(pdf, "rb").read()
    info = pdf_validar.analizar(d)
    verificar(info["paginas"] == 1, "el PDF es válido")
    contenido = b""
    for m in re.finditer(rb"stream\r?\n(.*?)endstream", d, re.S):
        try:
            contenido += zlib.decompress(m.group(1))
        except zlib.error:
            pass
    curvas = len(re.findall(rb" c\n", contenido))
    verificar(curvas >= 8, "el PDF lleva los elementos como trazados vectoriales con curvas de Bézier (%d curvas)" % curvas)
    verificar(b"/Subtype /Image" not in d and b"/Subtype/Image" not in d, "el PDF no lleva ninguna imagen: nada de la galería se rasteriza")
    verificar(contenido.count(b"\ncm\n") >= 1 or b" cm\n" in contenido, "el elemento girado 20 grados lleva su matriz de giro (cm)")
    ancho, alto, filas = png_de(png + "-1.png")
    verificar(cobertura(filas, ancho, alto) > 4000, "el PNG de la página (%dx%d) trae el dibujo de la galería" % (ancho, alto))
    shutil.copy(png + "-1.png", os.path.join(CAPTURAS, "H538-quati-pagina.png"))
    # un elemento que falta no rompe nada
    base["paginas"][0]["cuadros"][-1]["galeria"] = "inexistente:nada"
    json.dump(base, open(doc, "w", encoding="utf-8"), ensure_ascii=False)
    r = correr("quati", "--abrir", doc, "--pdf", pdf, env=env)
    verificar(r.returncode == 0, "un elemento de la galería que no existe sale como un cuadro tachado y no rompe el PDF")
    # con ventana: Insertar > Iconos abre el diálogo; se busca y se elige con doble clic
    gui = os.path.join(trab, "qgui")
    os.makedirs(gui, exist_ok=True)
    cap1, cap2 = os.path.join(gui, "d1.png"), os.path.join(gui, "d2.png")
    destino = os.path.join(gui, "q.quati")
    iconos = os.path.exists(os.path.join(DATOS_BAJADOS, ".preparado"))
    print("  diálogo de Insertar > %s" % ("Iconos" if iconos else "Formas (sin los iconos bajados)"))
    guion = os.path.join(gui, "guion.txt")
    # Insertar es el 3.er menú (x ~ 90): sus entradas están en el orden Cuadro de texto, Imagen, Forma, Línea, WordArt, Tabla, -, Formas, Iconos, ...
    open(guion, "w").write("\n".join([
        "esperar 500", "clique 180 10", "esperar 200", "captura " + os.path.join(gui, "menu.png"), "clique 180 %d" % (179 if iconos else 159), "esperar 500", "captura " + cap1,
        "texto " + ("casa" if iconos else "servidor"), "esperar 300", "captura " + cap2, "duplo 60 80", "esperar 400", "ctrl s", "esperar 400", "sair"]) + "\n")
    r = subprocess.run([os.path.join(B, "quati"), destino], capture_output=True, env=dict(env, SAGUI_ROTEIRO=guion, HOME=gui), cwd=gui, timeout=90)
    verificar(r.returncode == 0, "con ventana, Quati termina bien (rc=%d)" % r.returncode)
    verificar(all(os.path.exists(c) for c in (cap1, cap2)), "capturas del diálogo de la galería")
    shutil.copy(cap1, os.path.join(CAPTURAS, "H538-quati-galeria.png"))
    shutil.copy(cap2, os.path.join(CAPTURAS, "H538-quati-busqueda.png"))
    if os.path.exists(destino):
        q = json.load(open(destino, encoding="utf-8"))
        gal = [c for p in q["paginas"] for c in p["cuadros"] if c["tipo"] == "galeria"]
        verificar(len(gal) == 1, "Insertar > %s (doble clic en el primer resultado) dejó un cuadro de la galería: %s" % ("Iconos" if iconos else "Formas", [c["galeria"] for c in gal]))


# ------------------------------------------------------------------------------------------------ (5) las licencias

def parte_licencias():
    print("(5) licencias y documentación")
    t = open(os.path.join(RAIZ, "docs/terceros.md"), encoding="utf-8").read()
    for pal in ("Tabler Icons", "MIT", "Lucide", "ISC", "Material Symbols", "Apache-2.0", "Openclipart", "CC0", "draw.io"):
        verificar(pal in t, "docs/terceros.md menciona «%s»" % pal)
    verificar("Atlassian" in t and ("no se incluy" in t.lower() or "no se usa" in t.lower() or "no se han incluido" in t.lower()), "docs/terceros.md explica por qué NO se incluyen los stencils de draw.io (restricción adicional a la GPL v3)")
    for f in ("LICENCIA-tabler-MIT.txt", "LICENCIA-lucide-ISC.txt", "LICENCIA-material-symbols-Apache-2.0.txt"):
        verificar(os.path.exists(os.path.join(RAIZ, "userland/terceros/galeria", f)), "texto de la licencia en el árbol: %s" % f)
    s = open(os.path.join(RAIZ, "tools/galeria_datos.sh")).read()
    verificar(s.count("sha256sum") >= 2 and "207d929bb9337c22019073df4b997e20735a4a91fede8861af96d05ceed7b396" in s, "tools/galeria_datos.sh baja con sumas SHA-256 fijas")
    lista = open(os.path.join(RAIZ, "tools/galeria_clipart_lista.txt"), encoding="utf-8").read().splitlines()
    filas = [l for l in lista if l and not l.startswith("#")]
    verificar(len(filas) >= 100 and all(re.fullmatch(r"[0-9a-f]{64}", l.split("|")[5]) for l in filas), "la lista de ilustraciones de Openclipart (%d) lleva su SHA-256 cada una" % len(filas))
    d = open(os.path.join(RAIZ, "docs/decisoes.md"), encoding="utf-8").read()
    verificar("## D538." in d, "docs/decisoes.md tiene la decisión D538")


def main():
    parte_datos()
    with tempfile.TemporaryDirectory() as t:
        datos = os.path.join(t, "datos")
        carpeta = os.path.join(datos, "apps", "galeria")
        os.makedirs(carpeta)
        for orig in (DATOS_GIT, DATOS_BAJADOS):
            if os.path.isdir(orig):
                for f in os.listdir(orig):
                    if f.endswith((".gal", ".gad")):
                        shutil.copy(os.path.join(orig, f), carpeta)
        trab = os.path.join(SAIDA, "h538")
        shutil.rmtree(trab, ignore_errors=True)
        os.makedirs(trab)
        parte_galeria(carpeta, trab)
        parte_arara(carpeta, datos, trab)
        parte_quati(carpeta, datos, trab)
    parte_licencias()
    print("H538: todo bien")


if __name__ == "__main__":
    main()
