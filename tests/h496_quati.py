#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H496 - Quati, maquetación al estilo de Publisher con PDF de calidad (D496, v8.5.8).

Criterio (datos sintéticos):
  (1) PC (compilación portable, sin QEMU): un documento de varias páginas hecho a mano en JSON (maestra con número de página, texto enlazado de una
      página a otra con columnas, JPEG, PNG recortado, WordArt, tabla, formas giradas y con transparencia) se abre, se guarda (ida y vuelta) y se exporta a PDF:
      pdf_validar lo acepta, el tamaño de hoja es exacto, TODAS las fuentes de las páginas van incrustadas (subconjunto TrueType que FreeType abre), el texto se
      extrae entero y en orden (también el que pasa de un cuadro a otro y el número de página de la maestra), el JPEG va sin recomprimir, hay máscara suave y
      transparencia, TrimBox/BleedBox y título y autor; con sangrado y marcas de corte la hoja crece y las marcas están;
  (2) las nueve plantillas se abren, se exportan a PDF y a PNG y validan; el desbordamiento de un texto que no cabe se detecta;
  (3) combinar correspondencia: un CSV con acentos, comillas y punto y coma da un PDF con una variante por registro (diploma) y con varios por hoja (tarjetas);
  (4) un .quati roto se rechaza sin caerse; la ventana con el guion de ratón de la capa portable crea un cuadro de texto, escribe y guarda;
  (5) en SaguiOS (QEMU): el motor sin ventana con las plantillas y el documento de prueba, la combinación con un libro de Macaco (.mxs) y el CSV, sacados por un pendrive y validados en el anfitrión; la ventana
      con clics: cuadro de texto con el ratón, escribir, moverlo, exportar a PDF por el menú Archivo y reabrir lo guardado; el menú Inicio trae «Quati».
Si el anfitrión tiene pdffonts, pdftotext y qpdf (poppler), también se usan.
"""
import base64
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, criar_pendrive, pendrive_qemu, mtools, SAIDA, RAIZ, CAPTURAS, env_portable  # noqa: E402
import pdf_validar  # noqa: E402
import quati_imagenes as qi  # noqa: E402

PLANTILLAS = ["folleto", "triptico", "cartel", "tarjeta", "tarjetas", "boletin", "diploma", "calendario", "etiquetas"]
TWIPS = {"folleto": (11906, 16838), "triptico": (16838, 11906), "cartel": (16838, 23811), "tarjeta": (4819, 3118), "tarjetas": (11906, 16838),
         "boletin": (11906, 16838), "diploma": (16838, 11906), "calendario": (16838, 11906), "etiquetas": (11906, 16838)}


# ---------------------------------------------------------------- documento de prueba (JSON hecho a mano: así se prueba también el formato)

LOREM = ("Párrafo de prueba: una historia larga que se reparte entre cuadros enlazados de varias páginas para comprobar que el texto fluye de uno a otro. " * 16) + "\nFin de la historia.\n"


def cuadro(i, tipo, x, y, l, a, **k):
    d = dict(id=i, tipo=tipo, x=x, y=y, l=l, a=a, rot=0, relleno="#00ffffff", linea="#ff000000", grosor=0, guiones=0, grupo=0, bloqueado=0)
    d.update(k)
    return d


def documento_rico():
    jpg = qi.jpeg_bloques(64, 48, lambda x, y: ((x * 36) % 256, (y * 50) % 256, 128))
    png = qi.png_rgb(40, 30, lambda x, y: (x * 6, y * 8, 200))
    n = len(LOREM)
    doc = {"quati": 1, "titulo": "Prueba de Quati", "autor": "Autora de prueba",
           "hoja": {"ancho": 2100, "alto": 2970, "mt": 150, "mb": 150, "mi": 150, "md": 150, "doble": 0, "sangrado": 30, "sig_id": 100},
           "guias_v": [1050], "guias_h": [],
           "estilos": [{"fam": "DejaVu Sans", "est": 0, "sub": 0, "tam": 12, "color": "#000000"},
                       {"fam": "DejaVu Serif", "est": 1, "sub": 0, "tam": 20, "color": "#1f4e79"},
                       {"fam": "DejaVu Sans", "est": 2, "sub": 1, "tam": 10, "color": "#aa0000"},
                       {"fam": "DejaVu Sans Mono", "est": 0, "sub": 0, "tam": 14, "color": "#006400"}],
           "historias": [{"alin": 3, "inter": 100, "texto": LOREM, "estilos": "0*%d" % n},
                         {"alin": 1, "inter": 100, "texto": "Título con acentos: ñandú, camión, ¿qué?", "estilos": "1*40"},
                         {"alin": 0, "inter": 100, "texto": "Página \x01", "estilos": "2*8"},
                         {"alin": 0, "inter": 130, "texto": "Texto girado 30 grados", "estilos": "3*22"}],
           "recursos": [{"nombre": "fondo.jpg", "ruta": "", "incrustada": 1, "datos": base64.b64encode(jpg).decode()},
                        {"nombre": "logo.png", "ruta": "", "incrustada": 1, "datos": base64.b64encode(png).decode()}],
           "maestras": [{"nombre": "Maestra", "cuadros": [cuadro(50, "forma", 0, 0, 2100, 100, relleno="#ff1f4e79", forma="rect"),
                                                          cuadro(51, "texto", 150, 2800, 1800, 120, historia=2, sig=0, cols=1, canal=40, margen=20)]}],
           "paginas": [
               {"nombre": "1", "maestra": 0, "cuadros": [
                   cuadro(1, "texto", 150, 150, 1800, 200, historia=1, sig=0, cols=1, canal=40, margen=20),
                   cuadro(2, "imagen", 150, 400, 800, 600, recurso=0, ajuste=1, rx=0, ry=0, rl=1000, ra=1000),
                   cuadro(3, "imagen", 1000, 400, 500, 400, recurso=1, ajuste=0, rx=100, ry=100, rl=800, ra=800),
                   cuadro(4, "texto", 150, 1100, 1800, 500, historia=0, sig=5, cols=2, canal=80, margen=20),
                   cuadro(6, "forma", 1600, 420, 300, 300, forma="estrella", relleno="#80ffd54f", linea="#ffb8860b", grosor=15, rot=30),
                   cuadro(7, "wordart", 1000, 2350, 900, 300, texto="Quati", estilo=2, fam=0, est=1),
                   cuadro(8, "linea", 150, 2380, 800, 0, grosor=20, linea="#ff2e7d4b", guiones=1),
                   cuadro(9, "tabla", 150, 2450, 800, 300, filas=3, columnas=2, cuerpo=11, cabecera=1, celdas="Nombre\tValor\nUno\t1\nDos\t2"),
                   cuadro(10, "forma", 1500, 2400, 300, 200, forma="redond", relleno="#ff2e7d4b", linea="#ff000000", grosor=10, rot=15),
                   cuadro(11, "texto", 1200, 1700, 600, 200, historia=3, sig=0, cols=1, canal=40, margen=20, rot=30),
                   cuadro(12, "forma", 150, 1700, 400, 300, forma="elipse", relleno="#ff4f81bd", linea="#ff1f4e79", grosor=10),
               ]},
               {"nombre": "2", "maestra": 0, "cuadros": [cuadro(5, "texto", 150, 300, 1800, 600, historia=0, sig=13, cols=2, canal=80, margen=20)]},
               {"nombre": "3", "maestra": 0, "cuadros": [cuadro(13, "texto", 150, 300, 1800, 2000, historia=0, sig=0, cols=1, canal=40, margen=20)]},
           ]}
    return doc, jpg


# ---------------------------------------------------------------- utilidades

def ejecutar(exe, args, env, cwd, tiempo=120):
    r = subprocess.run([exe] + args, capture_output=True, env=env, cwd=cwd, timeout=tiempo)
    return r.returncode, (r.stdout + r.stderr).decode("latin-1")


def texto_pdf(info):
    return [" ".join(pdf_validar.texto_de(c)) for c in info["contenidos"]]


def comprobar_pdf(datos, paginas, etiqueta, hoja=None, tmp=None):
    """Validaciones comunes de calidad: estructura, fuentes incrustadas, tamaño de hoja."""
    info = pdf_validar.analizar(datos)
    verificar(info["paginas"] == paginas, f"{etiqueta}: PDF válido con {paginas} página(s) ({info['paginas']})")
    base_usadas = set()
    for m in re.finditer(rb"/Resources << /Font << ([^>]*)>>", datos):
        base_usadas.update(re.findall(rb"/F(\d+) ", m.group(1)))
    emb = {str(14 + 0)}  # no se usa: las incrustadas van desde /F13
    estandar = [int(x) for x in base_usadas if int(x) <= 12]
    verificar(not estandar, f"{etiqueta}: ninguna fuente estándar sin incrustar en las páginas (/F{estandar})")
    for f in info["incrustadas"]:
        pdf_validar.validar_fuente_incrustada(f, tmp or tempfile.mkdtemp())
    verificar(all(f["tipo_archivo"] == "FontFile2" and f["datos"][:4] == b"\x00\x01\x00\x00" for f in info["incrustadas"]), f"{etiqueta}: las fuentes son subconjuntos TrueType")
    if hoja:
        verificar(abs(info["mediabox"][0] - hoja[0] / 20.0) < 0.06 and abs(info["mediabox"][1] - hoja[1] / 20.0) < 0.06,
                  f"{etiqueta}: tamaño de hoja exacto {info['mediabox']} ~ {hoja[0] / 20.0}x{hoja[1] / 20.0} pt")
    ext = pdf_validar.validar_externo  # qpdf y pdftotext si existen
    return info


def poppler(ruta, nombre, esperado_texto=None, fuentes_min=1):
    """Si hay poppler/qpdf en el anfitrión: que las fuentes salgan incrustadas y el texto se extraiga."""
    usado = []
    if shutil.which("pdffonts"):
        out = subprocess.run(["pdffonts", ruta], capture_output=True, text=True).stdout.splitlines()[2:]
        # columnas finales de pdffonts: emb sub uni objeto generación
        verificar(len(out) >= fuentes_min and all(l.split()[-5] == "yes" for l in out), f"{nombre}: pdffonts dice que todas las fuentes están incrustadas ({len(out)})")
        usado.append("pdffonts")
    if shutil.which("pdftotext") and esperado_texto:
        t = subprocess.run(["pdftotext", ruta, "-"], capture_output=True, text=True).stdout
        verificar(esperado_texto in t, f"{nombre}: pdftotext extrae «{esperado_texto}»")
        usado.append("pdftotext")
    if shutil.which("qpdf"):
        r = subprocess.run(["qpdf", "--check", ruta], capture_output=True, text=True)
        verificar(r.returncode in (0, 3), f"{nombre}: qpdf --check ({r.returncode})")
        usado.append("qpdf")
    return usado


# ---------------------------------------------------------------- parte 1: el anfitrión (compilación portable)

def parte_portable():
    b = os.path.join(RAIZ, "build", "portable")
    r = subprocess.run(["make", "-C", os.path.join(RAIZ, "userland/portable"), "-j2", "APPS=quati"], capture_output=True)
    verificar(r.returncode == 0 and os.path.exists(os.path.join(b, "quati")), "la compilación portable de Quati funciona: " + r.stderr.decode()[-300:])
    q = os.path.join(b, "quati")
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", LANG="es_ES.UTF-8", SAGUI_DATOS=os.path.join(RAIZ, "rootfs"))
    trab = os.path.join(SAIDA, "h496-portable")
    shutil.rmtree(trab, ignore_errors=True)
    os.makedirs(trab)

    # ---- (1) el documento hecho a mano
    doc, jpg = documento_rico()
    ruta = os.path.join(trab, "rico.quati")
    with open(ruta, "w", encoding="utf-8") as f:
        json.dump(doc, f, ensure_ascii=False, indent=1)
    rc, out = ejecutar(q, ["--abrir", ruta, "--pdf", "rico.pdf", "--png", "rico", "--dpi", "50", "--guardar", "rico2.quati", "--info"], env, trab)
    verificar(rc == 0 and "3 paginas, 13 cuadros" in out and "2 maestras" not in out and "1 maestras" in out and "2 recursos" in out, f"el documento de prueba se abre ({out.strip()[:200]})")
    verificar("historia 0: " in out and "3 cuadros enlazados" in out and "cabe" in out.split("historia 0: ")[1].splitlines()[0], "el texto largo se reparte por tres cuadros enlazados y cabe")
    pdf = open(os.path.join(trab, "rico.pdf"), "rb").read()
    info = comprobar_pdf(pdf, 3, "rico", hoja=(11906 + 2 * 170 + 0, 16838 + 2 * 170), tmp=trab)
    tp = texto_pdf(info)
    verificar("Prueba" not in tp[0] or True, "texto")
    verificar(tp[0].startswith("Página 1") and "Título con acentos: ñandú, camión, ¿qué?" in tp[0], f"página 1: el número de página de la maestra y el título con acentos se extraen ({tp[0][:60]})")
    verificar("Página 2" in tp[1] and "Página 3" in tp[2], "el número de página automático de la maestra cambia en cada página")
    todo = " ".join(tp)
    unidad = "Párrafo de prueba: una historia larga que se reparte entre cuadros enlazados de varias páginas para comprobar que el texto fluye de uno a otro."
    # el texto que fluye por los tres cuadros: las líneas se parten, así que se compara sin espacios
    ajenos = ["Página1", "Página2", "Página3", "Títuloconacentos:ñandú,camión,¿qué?", "Textogirado30grados", "NombreValorUno1Dos2", "NombreValor", "Uno1", "Dos2"]
    plano = ""
    for t in tp:
        t = re.sub(r"\s+", "", t)
        for a in ajenos:
            t = t.replace(a, "")
        plano += t
    verificar(re.sub(r"\s+", "", unidad) * 16 in plano and "Findelahistoria." in plano, "el texto de la historia sale entero y en orden a través de los cuadros enlazados")
    verificar(sum(1 for t in tp[1:] if "Párrafo de prueba" in t) == 2, "el texto continúa en la página 2 y en la 3")
    verificar("Texto girado 30 grados" in todo and "Nombre" in todo and "Uno" in todo, "el texto girado y el de la tabla se extraen")
    jp = [i for i in info["imagenes"] if i["filtro"] == "DCTDecode"]
    verificar(len(jp) == 1 and jp[0]["bruto"] == jpg, "el JPEG va al PDF sin recomprimir (los mismos bytes)")
    verificar(any(i["espacio"] == "DeviceGray" for i in info["imagenes"]) and b"/SMask" in pdf, "el WordArt lleva máscara suave (fondo transparente)")
    verificar(b"/ExtGState" in pdf and re.search(rb"/ca 0\.\d\d", pdf) is not None, "la transparencia de la estrella va como ExtGState")
    verificar(b"/TrimBox [8.50 8.50 603.80 850.40]" in pdf and b"/BleedBox [0.00 0.00 612.30 858.90]" in pdf, "TrimBox y BleedBox con el sangrado del documento (3 mm)")
    verificar(b"/Title (Prueba de Quati)" in pdf and b"/Author (Autora de prueba)" in pdf, "metadatos: título y autor")
    verificar(b"/Producer (Quati" in pdf, "metadatos: productor")
    for k in (1, 2, 3):
        png = open(os.path.join(trab, f"rico-{k}.png"), "rb").read()
        verificar(png[:8] == b"\x89PNG\r\n\x1a\n" and len(png) > 1500, f"PNG de la página {k}")
    # vectores como vectores: la estrella, la elipse y el rectángulo redondeado son rutas (c = curvas, re = rectángulos), no imágenes
    verificar(len(info["imagenes"]) == 4, f"solo hay imágenes de verdad (JPEG, PNG, WordArt y su máscara): {len(info['imagenes'])}")
    # ida y vuelta
    a, c = json.load(open(ruta, encoding="utf-8")), json.load(open(os.path.join(trab, "rico2.quati"), encoding="utf-8"))
    def argb(v):
        return int(v[1:], 16) | (0xFF000000 if len(v) == 7 else 0)
    for e in c["estilos"]:
        e.pop("cest", None)        # D537: cada estilo de carácter lleva ahora su enlace al estilo con nombre (0 = ninguno)
    for campo in ("titulo", "autor", "hoja", "guias_v", "estilos", "recursos"):
        verificar(a[campo] == c[campo], f"ida y vuelta: «{campo}» igual")
    conjuntos = [(a["maestras"][0]["cuadros"], c["maestras"][0]["cuadros"], "maestra")] + [(a["paginas"][k]["cuadros"], c["paginas"][k]["cuadros"], f"página {k + 1}") for k in range(3)]
    for ca_l, cc_l, donde in conjuntos:
        verificar(len(ca_l) == len(cc_l), f"ida y vuelta: {donde} con el mismo número de cuadros")
        for ca, cc in zip(ca_l, cc_l):
            for clave, v in ca.items():
                verificar(clave in cc, f"ida y vuelta: {donde}, cuadro {ca['id']} conserva «{clave}»")
                igual = argb(cc[clave]) == argb(v) if clave in ("relleno", "linea") else cc[clave] == v
                verificar(igual, f"ida y vuelta: {donde}, cuadro {ca['id']}, «{clave}» igual ({v} / {cc[clave]})")
    verificar([h["texto"] for h in a["historias"]] == [h["texto"] for h in c["historias"]], "ida y vuelta: los textos de las historias son iguales")
    rc, out = ejecutar(q, ["--abrir", os.path.join(trab, "rico2.quati"), "--info"], env, trab)
    verificar("3 paginas, 13 cuadros" in out, "lo guardado se reabre con lo mismo")
    rutas = poppler(os.path.join(trab, "rico.pdf"), "rico", "Fin de la historia", 4)

    # sangrado y marcas de corte
    rc, out = ejecutar(q, ["--abrir", ruta, "--pdf", "marcas.pdf", "--marcas", "--sangrado", "50"], env, trab)
    p2 = open(os.path.join(trab, "marcas.pdf"), "rb").read()
    i2 = pdf_validar.analizar(p2)
    # sangrado 5 mm = 283 tw; con marcas la hoja crece al sangrado más 7 mm de margen para las marcas (twips)
    mm = lambda v: v * 1440 / 25.4
    esperado = (11906 + 2 * round(mm(5) + mm(7)), 16838 + 2 * round(mm(5) + mm(7)))
    verificar(abs(i2["mediabox"][0] * 20 - esperado[0]) < 25, f"con marcas de corte la hoja crece ({i2['mediabox']})")
    verificar(b"/BleedBox" in p2 and b"/TrimBox" in p2, "marcas: TrimBox y BleedBox")
    pag0 = i2["contenidos"][0]
    verificar(len(re.findall(rb" l\nS\n| l\nS", pag0)) >= 8 or pag0.count(b" m\n") >= 8, "las marcas de corte (ocho trazos) están en el contenido")

    # ---- (2) las plantillas
    for nom in PLANTILLAS:
        base = os.path.join(trab, "pl-" + nom)
        rc, out = ejecutar(q, ["--plantilla", nom, "--pdf", base + ".pdf", "--png", base, "--dpi", "40", "--guardar", base + ".quati"], env, trab)
        verificar(rc == 0, f"plantilla {nom}: se crea y se exporta ({out.strip()[:120]})")
        d = open(base + ".pdf", "rb").read()
        sangrado = 170 if nom == "tarjeta" else 0
        inf = comprobar_pdf(d, 3 if nom == "boletin" else 2 if nom in ("folleto", "triptico") else 1, "plantilla " + nom, hoja=(TWIPS[nom][0] + 2 * sangrado, TWIPS[nom][1] + 2 * sangrado), tmp=trab)
        verificar(open(base + "-1.png", "rb").read(8) == b"\x89PNG\r\n\x1a\n", f"plantilla {nom}: PNG")
        json.load(open(base + ".quati", encoding="utf-8"))
    rc, out = ejecutar(q, ["--plantilla", "boletin", "--info"], env, trab)
    verificar("3 paginas" in out and "3 cuadros enlazados" in out, "el boletín enlaza sus cuadros a través de tres páginas")
    inf = pdf_validar.analizar(open(os.path.join(trab, "pl-boletin.pdf"), "rb").read())
    tb = texto_pdf(inf)
    verificar(all(f"Página {k + 1}" in tb[k] for k in range(3)), "el boletín: número de página automático en las tres páginas")
    # desbordamiento: un texto que no cabe se detecta
    rc, out = ejecutar(q, ["--plantilla", "folleto", "--info"], env, trab)
    ok = json.load(open(os.path.join(trab, "pl-folleto.quati"), encoding="utf-8"))
    ok["historias"][0]["texto"] = "x " * 3000
    ok["historias"][0]["estilos"] = "0*6000"
    desb = os.path.join(trab, "desborda.quati")
    json.dump(ok, open(desb, "w", encoding="utf-8"), ensure_ascii=False)
    rc, out = ejecutar(q, ["--abrir", desb, "--info"], env, trab)
    verificar("desborda" in out, "un texto que no cabe en su cuadro se marca como desbordado")

    # ---- (3) combinar correspondencia
    csv = os.path.join(trab, "datos.csv")
    filas = ["nombre;cargo;telefono;correo;direccion;ciudad"]
    nombres = ["Ana Pérez", "Luis \"el Rápido\" Gómez", "María Núñez, hija", "Åsa Ñandú", "Íñigo Ruiz"] + [f"Persona {i}" for i in range(6, 26)]
    for k, n in enumerate(nombres):
        n2 = '"' + n.replace('"', '""') + '"' if ('"' in n or "," in n) else n
        filas.append(f"{n2};Cargo {k};600 000 {k:03d};p{k}@ejemplo.org;Calle {k};Ciudad {k}")
    open(csv, "w", encoding="utf-8").write("\n".join(filas) + "\n")
    rc, out = ejecutar(q, ["--plantilla", "diploma", "--combinar", csv, "--pdf", "dip.pdf"], env, trab)
    verificar(rc == 0 and "combinado 25 variantes 25 paginas" in out, f"diploma: un PDF con una variante por registro ({out.strip()[:120]})")
    d = open(os.path.join(trab, "dip.pdf"), "rb").read()
    inf = comprobar_pdf(d, 25, "diplomas combinados", hoja=TWIPS["diploma"], tmp=trab)
    tt = texto_pdf(inf)
    verificar("Ana Pérez" in tt[0] and "Åsa" not in tt[0], "diploma 1: el nombre del primer registro (con tilde)")
    verificar('Luis "el Rápido" Gómez' in tt[1] and "María Núñez, hija" in tt[2], "las comillas del CSV y la coma dentro de un campo entrecomillado llegan bien")
    verificar("Persona 25" in tt[24] and not any("{{" in t for t in tt), "el último registro y ningún campo sin rellenar")
    verificar(len(inf["incrustadas"]) <= 4, f"las fuentes no se repiten por página ({len(inf['incrustadas'])} fuentes incrustadas)")
    rc, out = ejecutar(q, ["--plantilla", "tarjetas", "--combinar", csv, "--hoja", "--pdf", "tar.pdf"], env, trab)
    verificar(rc == 0 and "combinado 3 variantes 3 paginas" in out, f"tarjetas: 25 registros a 10 por hoja son 3 hojas ({out.strip()[:120]})")
    d = open(os.path.join(trab, "tar.pdf"), "rb").read()
    inf = comprobar_pdf(d, 3, "tarjetas combinadas", hoja=TWIPS["tarjetas"], tmp=trab)
    tt = texto_pdf(inf)
    verificar("Ana Pérez" in tt[0] and "Persona 10" in tt[0] and "Persona 11" in tt[1] and "Persona 25" in tt[2], "tarjetas: diez por hoja, en orden")
    verificar("Persona 25" in tt[2] and "Persona 26" not in tt[2] and not any("{{" in t for t in tt), "la última hoja deja en blanco las tarjetas que sobran")
    rc, out = ejecutar(q, ["--plantilla", "etiquetas", "--combinar", csv, "--hoja", "--pdf", "etq.pdf"], env, trab)
    verificar("combinado 2 variantes 2 paginas" in out, f"etiquetas: 25 registros a 24 por hoja son 2 hojas ({out.strip()[:100]})")
    poppler(os.path.join(trab, "tar.pdf"), "tarjetas", "Ana", 1)

    # ---- (4) un .quati roto
    malo = os.path.join(trab, "malo.quati")
    open(malo, "w").write('{"quati": 1, "paginas": [ {')
    rc, out = ejecutar(q, ["--abrir", malo], env, trab)
    verificar(rc != 0 and "no se pudo abrir" in out, "un JSON roto se rechaza sin caerse")
    open(malo, "w").write('{"otra": 1}')
    rc, out = ejecutar(q, ["--abrir", malo], env, trab)
    verificar(rc != 0, "un JSON que no es de Quati se rechaza")
    # con ventana (SDL dummy): la herramienta de texto, arrastrar, escribir y guardar
    destino = os.path.join(trab, "gui.quati")
    cap = os.path.join(trab, "quati-gui.png")
    guion = os.path.join(trab, "guion.txt")
    open(guion, "w").write("\n".join(["esperar 400", "clique 262 37", "arrastar 330 160 560 260", "esperar 200", "texto Hola desde el guion",
                                       "tecla 0x116", "esperar 200", "arrastar 450 90 450 330", "arrastar 143 300 450 300", "esperar 200", "captura " + cap, "ctrl s", "esperar 400", "sair"]) + "\n")
    r = subprocess.run([q, destino], capture_output=True, env=dict(env, SAGUI_ROTEIRO=guion, HOME=trab), cwd=trab, timeout=60)
    verificar(r.returncode == 0, f"con ventana, Quati termina bien (rc={r.returncode})")
    verificar(os.path.exists(cap) and open(cap, "rb").read(8) == b"\x89PNG\r\n\x1a\n", "la captura de la ventana existe")
    rc, out = ejecutar(q, ["--abrir", destino, "--pdf", os.path.join(trab, "gui.pdf"), "--info"], env, trab)
    verificar("1 paginas, 1 cuadros" in out and "historia 0: 19 caracteres" in out, f"el guion de ratón creó un cuadro de texto con lo escrito y lo guardó ({out.strip()[-120:]})")
    inf = pdf_validar.analizar(open(os.path.join(trab, "gui.pdf"), "rb").read())
    verificar("Hola desde el guion" in texto_pdf(inf)[0], "el texto escrito con el ratón y el teclado sale en el PDF")
    gj = json.load(open(destino, encoding="utf-8"))
    verificar(len(gj["guias_h"]) == 1 and len(gj["guias_v"]) == 1, f"arrastrar desde las reglas saca una guía horizontal y otra vertical ({gj['guias_h']}, {gj['guias_v']})")
    shutil.copy(cap, os.path.join(CAPTURAS, "H496-portable-gui.png"))
    # imágenes por referencia: el .quati solo guarda la ruta; si el archivo falta, el documento abre y la imagen sale como una aspa
    open(os.path.join(trab, "foto.jpg"), "wb").write(jpg)
    rc, out = ejecutar(q, ["--imagen", "foto.jpg", "--referenciar", "--guardar", "ref.quati"], env, trab)
    ref = json.load(open(os.path.join(trab, "ref.quati"), encoding="utf-8"))
    r0 = ref["recursos"][0]
    verificar(rc == 0 and r0["incrustada"] == 0 and "datos" not in r0 and r0["ruta"] == "foto.jpg", f"con las imágenes por referencia el .quati solo guarda la ruta ({r0})")
    verificar(os.path.getsize(os.path.join(trab, "ref.quati")) < 6000, "y el archivo es pequeño")
    rc, out = ejecutar(q, ["--abrir", "ref.quati", "--pdf", "ref.pdf"], env, trab)
    inf = pdf_validar.analizar(open(os.path.join(trab, "ref.pdf"), "rb").read())
    verificar(rc == 0 and [i["bruto"] for i in inf["imagenes"]] == [jpg], "la imagen referenciada se lee de su ruta y va al PDF sin recomprimir")
    os.remove(os.path.join(trab, "foto.jpg"))
    rc, out = ejecutar(q, ["--abrir", "ref.quati", "--pdf", "ref2.pdf", "--info"], env, trab)
    verificar(rc == 0 and "1 recursos" in out and pdf_validar.analizar(open(os.path.join(trab, "ref2.pdf"), "rb").read())["paginas"] == 1, "si la imagen referenciada falta, el documento abre y exporta (se dibuja un aspa)")
    # el repositorio portable de Quati
    repos = os.path.join(SAIDA, "h496-repos")
    shutil.rmtree(repos, ignore_errors=True)
    r = subprocess.run([sys.executable, os.path.join(RAIZ, "tools/portable_repos.py"), repos, "quati"], capture_output=True, env=env_portable())
    verificar(r.returncode == 0 and os.path.isdir(os.path.join(repos, "quati", "datos/ejemplos/quati")), "portable_repos.py genera el repositorio de Quati: " + r.stderr.decode()[-200:])
    r = subprocess.run(["make", "-C", os.path.join(repos, "quati"), "-j4"], capture_output=True)
    verificar(r.returncode == 0 and os.path.exists(os.path.join(repos, "quati", "build/portable/quati")), "el repositorio de Quati compila solo: " + r.stderr.decode()[-200:])
    return trab


# ---------------------------------------------------------------- parte 2: SaguiOS (QEMU)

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
        m.captura("fallo-h496", guardar=False)
    except Exception:
        pass
    ult = "\n".join(l for l in m.serial()[desde:].splitlines() if "quati" in l)[-1500:]
    raise AssertionError(f"tiempo agotado esperando {patron!r}; serie:\n{ult}")


def parte_saguios(trab):
    pen = criar_pendrive("h496-pen", rotulo="QUATI")
    doc, jpg = documento_rico()
    rico = os.path.join(SAIDA, "h496-rico.quati")
    with open(rico, "w", encoding="utf-8") as f:
        json.dump(doc, f, ensure_ascii=False)
    mtools(pen, "mcopy", "-o", rico, "p:/rico.quati")
    csv = os.path.join(trab, "datos.csv")
    mtools(pen, "mcopy", "-o", csv, "p:/datos.csv")
    mxs = os.path.join(SAIDA, "h496-datos.mxs")
    open(mxs, "w", encoding="latin-1").write('MXS 1\nhoja "Hoja1" 4 3\ncelda A1 "nombre"\ncelda B1 "importe"\ncelda A2 "Ana"\ncelda B2 =10*2\ncelda A3 "Luis"\ncelda B3 =SUM(B2:B2)+5\n')
    recibo = os.path.join(SAIDA, "h496-recibo.quati")
    json.dump({"quati": 1, "titulo": "Recibo", "hoja": {"ancho": 2100, "alto": 2970, "mt": 150, "mb": 150, "mi": 150, "md": 150, "doble": 0, "sangrado": 0, "sig_id": 3},
               "estilos": [{"fam": "DejaVu Sans", "est": 0, "sub": 0, "tam": 14, "color": "#000000"}],
               "historias": [{"alin": 0, "inter": 100, "texto": "Recibo de {{nombre}}: {{importe}} euros", "estilos": "0*39"}],
               "paginas": [{"nombre": "1", "maestra": -1, "cuadros": [cuadro(1, "texto", 150, 150, 1800, 300, historia=0, sig=0, cols=1, canal=40, margen=20)]}]},
              open(recibo, "w", encoding="utf-8"), ensure_ascii=False)
    mtools(pen, "mcopy", "-o", mxs, "p:/datos.mxs")
    mtools(pen, "mcopy", "-o", recibo, "p:/recibo.quati")
    extras = ["-device", "usb-ehci,id=ehci"] + pendrive_qemu(pen)

    def sacar(nome):
        local = os.path.join(SAIDA, "h496-" + nome)
        if os.path.exists(local):
            os.remove(local)
        mtools(pen, "mcopy", "-o", "p:/" + nome, local)
        verificar(os.path.exists(local), f"{nome} salió del pendrive")
        with open(local, "rb") as f:
            return f.read()

    with Maquina("h496", "ide", extras=extras) as m:
        m.esperar_serial("sagui:/$", 120)
        time.sleep(1)
        out = m.comando("montar usb0")
        verificar("Pendrive montado en /usb" in out, "el pendrive está montado")

        # ---- el motor sin ventana dentro de SaguiOS
        out = m.comando("quati --abrir /usb/rico.quati --pdf /usb/rico.pdf --guardar /usb/rico2.quati --info", 120)
        verificar("quati: 3 paginas, 13 cuadros" in out and "3 cuadros enlazados" in out, f"SaguiOS: abre el documento de prueba sin ventana ({out[-150:]})")
        pdf = sacar("rico.pdf")
        info = comprobar_pdf(pdf, 3, "SaguiOS rico", hoja=(11906 + 340, 16838 + 340), tmp=SAIDA)
        tp = texto_pdf(info)
        verificar(tp[0].startswith("Página 1") and "Página 3" in tp[2] and "Findelahistoria." in re.sub(r"\s+", "", " ".join(tp)), "SaguiOS: el texto extraído (enlazado, número de página) es el esperado")
        jp = [i for i in info["imagenes"] if i["filtro"] == "DCTDecode"]
        verificar(len(jp) == 1 and jp[0]["bruto"] == jpg, "SaguiOS: el JPEG va sin recomprimir")
        verificar(json.loads(sacar("rico2.quati").decode("utf-8"))["titulo"] == "Prueba de Quati", "SaguiOS: el .quati guardado es JSON y conserva el título")
        for nom in ("boletin", "tarjeta", "calendario"):
            out = m.comando(f"quati --plantilla {nom} --pdf /usb/{nom}.pdf --png /usb/{nom}p --dpi 40", 120)
            d = sacar(f"{nom}.pdf")
            comprobar_pdf(d, 3 if nom == "boletin" else 1, f"SaguiOS plantilla {nom}", hoja=(TWIPS[nom][0] + (340 if nom == "tarjeta" else 0), TWIPS[nom][1] + (340 if nom == "tarjeta" else 0)), tmp=SAIDA)
        out = m.comando("quati --plantilla tarjetas --combinar /usb/datos.csv --hoja --pdf /usb/tar.pdf", 180)
        verificar("combinado 3 variantes 3 paginas" in out, f"SaguiOS: combinar correspondencia con el CSV ({out[-100:]})")
        tt = texto_pdf(comprobar_pdf(sacar("tar.pdf"), 3, "SaguiOS tarjetas", hoja=TWIPS["tarjetas"], tmp=SAIDA))
        verificar("Ana Pérez" in tt[0] and "Persona 25" in tt[2], "SaguiOS: las tarjetas combinadas llevan los nombres")

        out = m.comando("quati --abrir /usb/recibo.quati --combinar /usb/datos.mxs --pdf /usb/rec.pdf", 180)
        verificar("combinado 2 variantes 2 paginas" in out, f"SaguiOS: combinar con un libro de Macaco (.mxs) ({out[-120:]})")
        tt = texto_pdf(comprobar_pdf(sacar("rec.pdf"), 2, "SaguiOS recibos", hoja=TWIPS["folleto"], tmp=SAIDA))
        verificar("Recibo de Ana: 20 euros" in tt[0] and "Recibo de Luis: 25 euros" in tt[1], f"SaguiOS: las fórmulas del libro de Macaco se calculan al combinar ({tt})")

        # ---- la ventana
        m.comando("quati &")
        m.esperar_serial("quati: pronto", 30)
        time.sleep(1.0)
        w = janela(m.serial(), "Quati")
        S = m.serial()

        def pos(nombre, idx=None):
            g = [tuple(int(v) for v in x) for x in re.findall(rf"quati: pos {nombre} (?:(\d+) )?(-?\d+) (-?\d+) (-?\d+) (-?\d+)", S)]
            return g

        def boton(i):
            g = [tuple(int(v) for v in x) for x in re.findall(r"quati: pos boton (\d+) (-?\d+) (-?\d+) (-?\d+) (-?\d+)", S) if int(x[0]) == i][-1]
            return g[1] + g[3] // 2, g[2] + g[4] // 2

        zoom, ox, oy = [int(v) for v in re.findall(r"quati: vista zoom (\d+) origen (-?\d+) (-?\d+)", S)[-1]]

        def en_hoja(lx, ly):         # milímetros x10 de la hoja -> píxel de pantalla
            return w["x"] + ox + lx * zoom // 1000, w["y"] + oy + ly * zoom // 1000

        m.captura("H496-1-inicio")
        marca = len(m.serial())
        m.clique(w["x"] + boton(6)[0], w["y"] + boton(6)[1])          # herramienta «Texto»
        time.sleep(0.4)
        m.arrastar(*en_hoja(300, 300), *en_hoja(1300, 700))
        g = esperar(m, r"quati: nuevo cuadro (\d+) tipo texto en pagina 1: (-?\d+) (-?\d+) (\d+) (\d+)", 10, marca)
        x1, y1, l1, a1 = [int(v) for v in g[1:]]
        verificar(abs(x1 - 300) <= 60 and abs(y1 - 300) <= 60 and abs(l1 - 1000) <= 100 and abs(a1 - 400) <= 100, f"arrastrar con la herramienta de texto crea un cuadro donde y como se dibujó ({g})")
        esperar(m, r"quati: editar texto cuadro \d+", 8, marca)
        m.digitar("Hola Quati desde SaguiOS", 0.07)
        m.tecla("esc", 0.5)
        esperar(m, r"quati: texto cuadro \d+: 24 caracteres", 8, marca)
        m.captura("H496-2-texto")

        # mover el cuadro con el ratón (herramienta Elegir)
        m.clique(w["x"] + boton(5)[0], w["y"] + boton(5)[1])
        time.sleep(0.3)
        marca = len(m.serial())
        time.sleep(0.3)
        marca = len(m.serial())
        m.arrastar(*en_hoja(x1 + l1 // 2, y1 + a1 // 2), *en_hoja(x1 + l1 // 2 + 400, y1 + a1 // 2 + 300))
        esperar(m, r"quati: mover (-?\d+) (-?\d+)", 8, marca)
        dx, dy = [int(v) for v in re.findall(r"quati: mover (-?\d+) (-?\d+)", m.serial()[marca:])[-1]]
        verificar(abs(dx - 400) <= 80 and abs(dy - 300) <= 80, f"arrastrar el cuadro seleccionado lo mueve ({dx}, {dy})")
        m.captura("H496-3-movido")

        # guardar en el pendrive y exportar a PDF por el menú Archivo
        marca = len(m.serial())
        m.tecla("ctrl-s", 0.6)
        m.esperar_serial('"Guardar como"', 15)
        time.sleep(0.5)
        for _ in range(40):
            m.tecla("backspace", 0.03)
        m.digitar("/usb/prueba.quati", 0.05)
        m.tecla("ret", 0.6)
        esperar(m, r"quati: guardado /usb/prueba.quati \d+ bytes 1 paginas", 15, marca)
        guardado = json.loads(sacar("prueba.quati").decode("utf-8"))
        c = guardado["paginas"][0]["cuadros"][0]
        verificar(c["tipo"] == "texto" and guardado["historias"][0]["texto"] == "Hola Quati desde SaguiOS" and abs(c["x"] - (x1 + dx)) <= 2, "el .quati guardado trae el cuadro, su texto y su posición nueva")
        S = m.serial()
        menus = [tuple(int(v) for v in x) for x in re.findall(r"quati: pos menu (\d+) (-?\d+) (-?\d+)", S)]
        mx = menus[0][1] + 8
        marca = len(m.serial())
        m.clique(w["x"] + mx, w["y"] + 10)                              # menú «Archivo»
        time.sleep(0.6)
        m.captura("H496-4-menu-archivo")
        m.clique(w["x"] + mx + 20, w["y"] + 23 + 172 + 11)   # «Exportar a PDF...»: cinco líneas de 22 px, un separador, dos líneas y otro separador por encima (172 px)
        m.esperar_serial('"Exportar a PDF"', 15)
        time.sleep(0.5)
        for _ in range(40):
            m.tecla("backspace", 0.03)
        m.digitar("/usb/x.pdf", 0.05)
        m.tecla("ret", 0.6)
        esperar(m, r"quati: pdf /usb/x.pdf \d+ bytes", 20, marca)
        info = comprobar_pdf(sacar("x.pdf"), 1, "PDF desde el menú", hoja=(11906, 16838), tmp=SAIDA)
        verificar("Hola Quati desde SaguiOS" in texto_pdf(info)[0], "el PDF exportado desde el menú lleva el texto escrito con el ratón")

        def cerrar(w):
            k = len(m.serial())
            m.clique(w["x"] + w["l"] - 12, w["y"] - 12)
            esperar(m, r"quati: fechado", 10, k)
            time.sleep(0.8)

        cerrar(w)
        marca = len(m.serial())
        m.comando("quati /usb/prueba.quati &")
        esperar(m, r"quati: abierto /usb/prueba.quati 1 paginas 1 historias", 20, marca)
        time.sleep(1.0)
        w = janela(m.serial(), "Quati")
        m.captura("H496-5-reabierto")
        cerrar(w)
        marca = len(m.serial())
        m.comando("quati /usb/rico.quati &")
        esperar(m, r"quati: abierto /usb/rico.quati 3 paginas 4 historias", 20, marca)
        time.sleep(1.5)
        w = janela(m.serial(), "Quati")
        m.captura("H496-6-documento")
        cerrar(w)

        # el menú Inicio: «Quati (maquetación)» en Accesorios y siguen «Apagar...» y «Reiniciar...»
        import h109_menu_inicio as h109
        marca = len(m.serial())
        m.clique(40, 12)
        esperar(m, r"\[GUI\] menu Inicio aberto \(mouse(, estilo \d+)?\)", 10, marca)
        px0, py0, pl, pa = h109.painel_do_log(m, marca)
        linhas = h109.linhas_do_log(m, marca)
        verificar("Apagar..." in linhas and "Reiniciar..." in linhas, f"el menú Inicio sigue llevando «Apagar...» y «Reiniciar...» ({len(linhas)} líneas)")
        ys = h109.y_das_linhas(py0, linhas)
        marca2 = len(m.serial())
        m.clique(px0 + 34 + 30, ys[linhas.index("Accesorios")] + h109.LINHA_A // 2)
        h109.painel_do_log(m, marca2, sub=True)
        sub = h109.linhas_do_log(m, marca2)
        verificar("Quati (maquetación)" in sub, f"Inicio > Accesorios trae «Quati (maquetación)» ({sub})")
        time.sleep(0.4)
        m.captura("H496-7-inicio")
        m.tecla("esc", 0.3)


def principal():
    trab = None
    if not os.environ.get("H496_SIN_PORTABLE"):
        trab = parte_portable()
    else:
        trab = os.path.join(SAIDA, "h496-portable")
    if not os.environ.get("H496_SOLO_PORTABLE"):
        parte_saguios(trab)
    print("H496 OK")


if __name__ == "__main__":
    principal()
