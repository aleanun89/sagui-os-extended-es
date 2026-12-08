#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H498 - Quati: PDF/X-4 y PDF/X-1a para imprenta, con perfil ICC, conversión a CMYK y comprobador previo (D498, v8.5.8).

Criterio (datos sintéticos; no hay un validador libre oficial de PDF/X: se comprueba con las reglas que sí se pueden verificar, ver tests/pdf_validar.py):
  (1) PC (compilación portable): el documento de prueba de h496 se exporta con `--pdfx x4` y `--pdfx x1a`. `pdf_validar.validar_pdfx` comprueba la versión del PDF,
      /ID, Info (Title, CreationDate, ModDate, Trapped /False, GTS_PDFXVersion y, en X-1a, GTS_PDFXConformance), el OutputIntent con su DestOutputProfile ICC bien
      formado (cabecera, etiquetas, tablas lut8), el XMP (XML correcto con pdfxid:GTS_PDFXVersion), TrimBox y BleedBox en cada página, todas las fuentes incrustadas,
      nada prohibido (cifrado, JavaScript, anotaciones...) y, según el perfil, DefaultRGB con perfil sRGB y grupo de transparencia (X-4) o solo CMYK, sin RGB, sin máscaras
      suaves ni transparencia (X-1a);
  (2) X-1a: el negro de texto es K 100 %, un color de texto sale con la conversión esperada, la imagen JPEG y la PNG pasan a CMYK con los valores esperados, lo que tenía
      transparencia (WordArt, estrella con alfa) está aplanado en una imagen CMYK, y `--sobreimprimir` pone el estado OP en el texto negro;
  (3) un perfil ICC propio (`--icc`, `--condicion FOGRA39`) se incrusta tal cual con su RegistryName; el perfil de Quati sale idéntico al que genera tools/gerar_icc.py;
  (4) el comprobador previo avisa de imágenes de poca resolución, fuentes sin incrustar, transparencia en X-1a, objetos fuera del sangrado, falta de sangrado, texto
      pequeño en cuatricromía, líneas finas, imágenes perdidas y título vacío;
  (5) el PDF normal no cambia (sin OutputIntent) y las herramientas externas (qpdf, Ghostscript, poppler) se usan si están;
  (6) en SaguiOS (QEMU): lo mismo con el motor sin ventana, y la ventana: Archivo > Exportar a PDF para imprenta con sus diálogos (sangrado, marcas, perfil, ICC,
      comprobación previa) y el PDF/X-4 que sale se valida en el anfitrión.
"""
import json
import os
import re
import shutil
import struct
import subprocess
import sys
import time
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, criar_pendrive, pendrive_qemu, mtools, SAIDA, RAIZ  # noqa: E402
import pdf_validar  # noqa: E402
import h496_quati as h496  # noqa: E402


def rgb_a_cmyk(r, g, b):
    """La misma conversión que pdfw_rgb_a_cmyk (libsagui), en enteros: devuelve 0..1000."""
    mx = max(r, g, b)
    k = 1000 - mx * 1000 // 255
    if k >= 1000:
        return 0, 0, 0, 1000
    den = 1000 - k
    return tuple(max(0, (1000 - v * 1000 // 255 - k) * 1000 // den) for v in (r, g, b)) + (k,)


def cmyk_texto(r, g, b):
    c, m, y, k = rgb_a_cmyk(r, g, b)
    return "%d.%03d %d.%03d %d.%03d %d.%03d" % (c // 1000, c % 1000, m // 1000, m % 1000, y // 1000, y % 1000, k // 1000, k % 1000)


def ejecutar(exe, args, env, cwd, tiempo=180):
    return h496.ejecutar(exe, args, env, cwd, tiempo)


def doc_simple(**cambios):
    """Un documento mínimo para el comprobador previo."""
    d = {"quati": 1, "titulo": cambios.pop("titulo", "Prueba"), "hoja": {"ancho": 2100, "alto": 2970, "mt": 150, "mb": 150, "mi": 150, "md": 150, "doble": 0,
                                                                         "sangrado": cambios.pop("sangrado", 30), "sig_id": 50},
         "estilos": cambios.pop("estilos", [{"fam": "DejaVu Sans", "est": 0, "sub": 0, "tam": 12, "color": "#000000"}]),
         "historias": cambios.pop("historias", [{"alin": 0, "inter": 100, "texto": "Hola mundo", "estilos": "0*10"}]),
         "recursos": cambios.pop("recursos", []),
         "paginas": [{"nombre": "1", "maestra": -1, "cuadros": cambios.pop("cuadros", [h496.cuadro(1, "texto", 150, 150, 1800, 300, historia=0, sig=0, cols=1, canal=40, margen=20)])}]}
    d.update(cambios)
    return d


def preflight(q, env, trab, doc, perfil="x1a", extra=()):
    ruta = os.path.join(trab, "pf.quati")
    json.dump(doc, open(ruta, "w", encoding="utf-8"), ensure_ascii=False)
    rc, out = ejecutar(q, ["--abrir", ruta, "--preflight", "--pdfx", perfil] + list(extra), env, trab)
    return [l for l in out.splitlines() if "preflight" in l], out


def parte_portable():
    b = os.path.join(RAIZ, "build", "portable")
    r = subprocess.run(["make", "-C", os.path.join(RAIZ, "userland/portable"), "-j2", "APPS=quati"], capture_output=True)
    verificar(r.returncode == 0 and os.path.exists(os.path.join(b, "quati")), "la compilación portable de Quati funciona: " + r.stderr.decode()[-300:])
    q = os.path.join(b, "quati")
    env = dict(os.environ, SDL_VIDEODRIVER="dummy", SDL_AUDIODRIVER="dummy", LANG="es_ES.UTF-8", SAGUI_DATOS=os.path.join(RAIZ, "rootfs"))
    trab = os.path.join(SAIDA, "h498-portable")
    shutil.rmtree(trab, ignore_errors=True)
    os.makedirs(trab)
    doc, jpg = h496.documento_rico()
    ruta = os.path.join(trab, "rico.quati")
    json.dump(doc, open(ruta, "w", encoding="utf-8"), ensure_ascii=False)
    hoja = (11906 + 340, 16838 + 340)

    # ---- (1) los dos perfiles
    resultados = {}
    for perfil in ("x4", "x1a"):
        rc, out = ejecutar(q, ["--abrir", ruta, "--pdfx", perfil, "--pdf", f"{perfil}.pdf"], env, trab)
        verificar(rc == 0 and "preflight" in out, f"{perfil}: se exporta ({out.strip()[-100:]})")
        d = open(os.path.join(trab, f"{perfil}.pdf"), "rb").read()
        info = pdf_validar.validar_pdfx(d, perfil)
        resultados[perfil] = (d, info)
        verificar(info["paginas"] == 3 and abs(info["mediabox"][0] * 20 - hoja[0]) < 1, f"{perfil}: PDF/X válido con 3 páginas de la hoja con sangrado ({info['mediabox']})")
        verificar(info["condicion"] == "Quati CMYK" and info["icc"]["clase"] == b"prtr" and info["icc"]["version"] == 2, f"{perfil}: OutputIntent con el perfil CMYK de Quati ({info['condicion']})")
        verificar(all(f["tipo_archivo"] == "FontFile2" for f in info["incrustadas"]) and info["incrustadas"], f"{perfil}: todas las fuentes incrustadas ({len(info['incrustadas'])})")
        tp = h496.texto_pdf(info)
        verificar(tp[0].startswith("Página 1") and "Título con acentos: ñandú, camión, ¿qué?" in tp[0], f"{perfil}: el texto sigue siendo texto seleccionable")
        verificar(b"/Title (Prueba de Quati)" in d and b"/Author (Autora de prueba)" in d and b"Autora de prueba" in info["xmp"], f"{perfil}: título y autor en Info y en el XMP")
    d4, i4 = resultados["x4"]
    d1, i1 = resultados["x1a"]
    verificar(any(i["filtro"] == "DCTDecode" and i["bruto"] == jpg for i in i4["imagenes"]), "X-4: el JPEG va con los mismos bytes")
    verificar(any(i["espacio"] == "DeviceGray" for i in i4["imagenes"]) and b"/SMask" in d4 and b"/ca 0." in d4, "X-4: sigue la transparencia (máscara suave y ExtGState)")
    verificar(d4.startswith(b"%PDF-1.6") and d1.startswith(b"%PDF-1.4"), "versiones: X-4 es PDF 1.6 y X-1a:2003 es PDF 1.4")

    # ---- (2) X-1a: CMYK, negro K, aplanado
    c1 = b"".join(i1["contenidos"])
    verificar(b" 0.000 0.000 0.000 1.000 k" in c1 or b"0.000 0.000 0.000 1.000 k" in c1, "X-1a: el texto en negro es K 100 % (0 0 0 1 k)")
    verificar(cmyk_texto(0x1f, 0x4e, 0x79).encode() + b" k" in c1 or cmyk_texto(0x1f, 0x4e, 0x79).encode() in c1, f"X-1a: el azul del título (#1f4e79) se convierte con la fórmula esperada ({cmyk_texto(0x1f, 0x4e, 0x79)})")
    verificar(not re.search(rb"\b(rg|RG)\b", c1) and re.search(rb"\b(k|K)\b", c1), "X-1a: ningún operador RGB en las páginas")
    cmyk_img = [i for i in i1["imagenes"] if i["espacio"] == "DeviceCMYK"]
    verificar(len(cmyk_img) == len(i1["imagenes"]) and len(cmyk_img) == 3, f"X-1a: las tres imágenes (JPEG, PNG y el WordArt aplanado sobre la forma) son CMYK ({len(cmyk_img)})")
    j = [i for i in cmyk_img if (i["ancho"], i["alto"]) == (64, 48)][0]
    px = j["datos"][(3 * 64 + 3) * 4:(3 * 64 + 3) * 4 + 4]                     # el bloque (0,0) del JPEG es (0, 0, 128)
    esperado = [round(v * 255 / 1000) for v in rgb_a_cmyk(0, 0, 128)]
    verificar(all(abs(a - e) <= 12 for a, e in zip(px, esperado)), f"X-1a: el JPEG se convirtió a CMYK con la fórmula ({list(px)} ~ {esperado})")
    plano = [i for i in cmyk_img if (i["ancho"], i["alto"]) not in ((64, 48), (40, 30))]
    # D537: solo se aplana la zona transparente que tiene algo debajo. La estrella con alfa y el WordArt no tienen nada debajo: la estrella sale en vectores, mezclada con el
    # papel, y el WordArt como su propia imagen CMYK mezclada con el papel (sin máscara suave), a 300 ppp.
    verificar(len(plano) == 1 and plano[0]["ancho"] > 900 and b"/SMask" not in d1, f"X-1a: el WordArt sin nada debajo es una imagen CMYK a 300 ppp y la estrella con alfa va en vectores ({[(i['ancho'], i['alto']) for i in plano]})")
    verificar(b"/GSOP" not in d1, "X-1a: sin --sobreimprimir no hay estado de sobreimpresión")
    rc, out = ejecutar(q, ["--abrir", ruta, "--pdfx", "x1a", "--sobreimprimir", "--pdf", "x1a-op.pdf"], env, trab)
    d = open(os.path.join(trab, "x1a-op.pdf"), "rb").read()
    pdf_validar.validar_pdfx(d, "x1a")
    verificar(b"/OP true /op true /OPM 1" in d and b"/GSOP gs" in b"".join(pdf_validar.analizar(d)["contenidos"]), "X-1a con --sobreimprimir: el texto negro lleva /GSOP gs (OP, op y OPM 1)")

    # ---- (3) perfil propio y el de Quati idéntico al generado
    icc = [o for o in i4["objetos"].values() if b"/N 4 /Alternate /DeviceCMYK" in o][0]
    prop = pdf_validar._flujo(icc)
    open(os.path.join(trab, "mio.icc"), "wb").write(prop)
    rc, out = ejecutar(q, ["--abrir", ruta, "--pdfx", "x4", "--icc", "mio.icc", "--condicion", "FOGRA39", "--pdf", "icc.pdf"], env, trab)
    d = open(os.path.join(trab, "icc.pdf"), "rb").read()
    ii = pdf_validar.validar_pdfx(d, "x4")
    verificar(ii["condicion"] == "FOGRA39" and b"/RegistryName (http://www.color.org)" in d and pdf_validar._flujo([o for o in ii["objetos"].values() if b"/N 4 /Alternate" in o][0]) == prop,
              "--icc y --condicion: el perfil propio se incrusta tal cual y la condición queda registrada (FOGRA39, color.org)")
    rc, out = ejecutar(q, ["--abrir", ruta, "--pdfx", "x4", "--icc", "mio.icc", "--pdf", "icc2.pdf"], env, trab)
    d = open(os.path.join(trab, "icc2.pdf"), "rb").read()
    verificar(pdf_validar.validar_pdfx(d, "x4")["condicion"] == "Custom" and b"/RegistryName" not in d, "un perfil propio sin condición queda como «Custom», sin registro")
    gen = os.path.join(trab, "quati_icc.h")
    subprocess.check_call([sys.executable, os.path.join(RAIZ, "tools/gerar_icc.py"), gen], stdout=subprocess.DEVNULL)
    verificar(open(gen).read() == open(os.path.join(RAIZ, "userland/programas/quati_icc.h")).read(), "userland/programas/quati_icc.h es exactamente lo que genera tools/gerar_icc.py (determinista)")
    ri = pdf_validar.analizar_icc(prop)
    verificar(ri["espacio"] == b"CMYK" and ri["pcs"] == b"Lab " and len(prop) > 20000, f"el perfil CMYK es un ICC v2.1 de salida con PCS Lab ({len(prop)} bytes)")
    rgbp = [pdf_validar._flujo(o) for o in i4["objetos"].values() if b"/N 3 /Alternate /DeviceRGB" in o][0]
    verificar(pdf_validar.analizar_icc(rgbp)["espacio"] == b"RGB ", "el perfil sRGB para el RGB por defecto del X-4 es un ICC de monitor válido")
    # el perfil CMYK, comparado con su modelo: el blanco (0,0,0,0) tiene L* alto y el negro 100 % K, L* bajo
    t = pdf_validar.analizar_icc(prop)
    a2b = [o for o in [prop[struct.unpack(">I", prop[132 + 12 * i + 4:136 + 12 * i + 4])[0]:] for i in range(t["etiquetas"].__len__())] if o[:4] == b"mft1"][0]
    clut = a2b[48 + 256 * 4:]
    L_blanco = clut[0] * 100 / 255
    L_negro = clut[(8 * 1) * 3] * 100 / 255                      # índice (c=0, m=0, y=0, k=8)
    verificar(L_blanco > 90 and L_negro < 25, f"A2B0: papel L*={L_blanco:.0f}, K 100 % L*={L_negro:.0f}")

    # ---- (4) el comprobador previo
    msgs, _ = preflight(q, env, trab, doc, "x1a")
    txt = "\n".join(msgs)
    verificar("20 ppp efectivos" in txt and "15 ppp efectivos" in txt, "preflight: avisa de las imágenes de poca resolución (con sus ppp)")
    verificar("2 objeto(s) se aplanarán" in txt and "convertirán a CMYK" in txt, "preflight X-1a: informa del aplanado y de la conversión a CMYK")
    msgs, _ = preflight(q, env, trab, doc, "x4")
    verificar("aplanar" not in "\n".join(msgs) and "PDF/X-4" in "\n".join(msgs), "preflight X-4: no habla de aplanar")
    d2 = doc_simple(estilos=[{"fam": "TipografiaQueNoExiste", "est": 0, "sub": 0, "tam": 12, "color": "#000000"}])
    msgs, out = preflight(q, env, trab, d2, "x4")
    verificar(any("error" in m and "TipografiaQueNoExiste" in m and "incrustar" in m for m in msgs) and "1 errores" in out, "preflight: una fuente que no se puede incrustar es un error")
    d3 = doc_simple(sangrado=0)
    msgs, _ = preflight(q, env, trab, d3, "x4")
    verificar(any("Sin sangrado" in m for m in msgs), "preflight: avisa de que no hay sangrado")
    d4_ = doc_simple(titulo="", sangrado=30, estilos=[{"fam": "DejaVu Sans", "est": 0, "sub": 0, "tam": 3, "color": "#000000"}, {"fam": "DejaVu Sans", "est": 0, "sub": 0, "tam": 7, "color": "#aa2200"}],
                     historias=[{"alin": 0, "inter": 100, "texto": "diminuto rojo", "estilos": "0*8,1*5"}])
    msgs, _ = preflight(q, env, trab, d4_, "x1a")
    txt = "\n".join(msgs)
    verificar("no tiene título" in txt and "menos de 5 pt" in txt and "cuatricromía" in txt, "preflight: título vacío, texto de menos de 5 pt y texto pequeño en cuatricromía")
    msgs, _ = preflight(q, env, trab, d4_, "x4")
    verificar("cuatricromía" in "\n".join(msgs) and "menos de 5 pt" in "\n".join(msgs), "preflight: el texto pequeño también se avisa con X-4 (se imprime en cuatricromía igual)")
    d5 = doc_simple(cuadros=[h496.cuadro(1, "texto", 150, 150, 1800, 300, historia=0, sig=0, cols=1, canal=40, margen=20),
                             h496.cuadro(2, "forma", 2500, 100, 300, 300, forma="rect", relleno="#ff336699", grosor=0),
                             h496.cuadro(3, "forma", 2050, 2900, 300, 300, forma="rect", relleno="#ff336699", grosor=0),
                             h496.cuadro(4, "forma", 0, 0, 2100, 200, forma="rect", relleno="#ff336699", grosor=0),
                             h496.cuadro(5, "linea", 200, 800, 800, 0, grosor=0, linea="#ff000000"),
                             h496.cuadro(6, "imagen", 100, 1000, 400, 400, recurso=0, ajuste=1, rx=0, ry=0, rl=1000, ra=1000)],
                    recursos=[{"nombre": "perdida.png", "ruta": "no-existe.png", "incrustada": 0}])
    msgs, out = preflight(q, env, trab, d5, "x1a", ["--sangrado", "0"])
    txt = "\n".join(msgs)
    verificar("fuera de la hoja" in txt, "preflight: un cuadro fuera de la hoja no se imprimirá")
    verificar("llegan al borde" in txt, "preflight: cuadros con fondo que llegan al borde sin sangrado suficiente")
    verificar("más finas de 0,1 mm" in txt, "preflight: líneas demasiado finas")
    verificar("no se encuentran" in txt and "error" in txt, "preflight: una imagen que falta es un error")
    msgs, _ = preflight(q, env, trab, d5, "x1a")
    verificar("sobresale del sangrado" in "\n".join(msgs), "preflight: un cuadro que sobresale del sangrado se recortará")
    msgs, out = preflight(q, env, trab, doc_simple(), "x4")
    verificar("0 errores, 0 avisos" in out, "preflight: un documento correcto no da errores ni avisos (solo notas)")

    # ---- (5) el PDF normal no cambia; herramientas externas
    rc, out = ejecutar(q, ["--abrir", ruta, "--pdf", "normal.pdf"], env, trab)
    dn = open(os.path.join(trab, "normal.pdf"), "rb").read()
    h496.comprobar_pdf(dn, 3, "normal", hoja=(11906 + 340, 16838 + 340), tmp=trab)
    verificar(b"/OutputIntents" not in dn and b"/ID [" not in dn and dn.startswith(b"%PDF-1.4"), "el PDF normal no lleva OutputIntent ni ID: no cambia")
    usadas = []
    for perfil in ("x4", "x1a"):
        f = os.path.join(trab, f"{perfil}.pdf")
        if shutil.which("qpdf"):
            r = subprocess.run(["qpdf", "--check", f], capture_output=True, text=True)
            verificar(r.returncode in (0, 3), f"{perfil}: qpdf --check ({r.returncode})")
            usadas.append("qpdf")
        if shutil.which("gs"):
            png = os.path.join(trab, f"{perfil}-gs.png")
            r = subprocess.run(["gs", "-q", "-dNOPAUSE", "-dBATCH", "-sDEVICE=png16m", "-r40", "-dFirstPage=1", "-dLastPage=1", f"-sOutputFile={png}", f], capture_output=True, text=True)
            verificar(r.returncode == 0 and os.path.getsize(png) > 3000, f"{perfil}: Ghostscript abre y rasteriza la página 1 ({r.returncode} {r.stderr[:80]})")
            usadas.append("gs")
        if shutil.which("pdftotext"):
            t = subprocess.run(["pdftotext", f, "-"], capture_output=True, text=True).stdout
            verificar("Fin de la historia" in t, f"{perfil}: pdftotext extrae el texto")
            usadas.append("pdftotext")
        if shutil.which("pdffonts"):
            out = subprocess.run(["pdffonts", f], capture_output=True, text=True).stdout.splitlines()[2:]
            verificar(out and all(l.split()[-5] == "yes" for l in out), f"{perfil}: pdffonts, todas incrustadas")
            usadas.append("pdffonts")
    print("  herramientas externas usadas:", sorted(set(usadas)) or "ninguna (no están en este equipo: qpdf, Ghostscript y poppler)")
    return trab


def parte_saguios(trab):
    pen = criar_pendrive("h498-pen", rotulo="PDFX")
    doc, jpg = h496.documento_rico()
    rico = os.path.join(SAIDA, "h498-rico.quati")
    json.dump(doc, open(rico, "w", encoding="utf-8"), ensure_ascii=False)
    mtools(pen, "mcopy", "-o", rico, "p:/rico.quati")
    extras = ["-device", "usb-ehci,id=ehci"] + pendrive_qemu(pen)

    def sacar(nome):
        local = os.path.join(SAIDA, "h498-" + nome)
        if os.path.exists(local):
            os.remove(local)
        mtools(pen, "mcopy", "-o", "p:/" + nome, local)
        verificar(os.path.exists(local), f"{nome} salió del pendrive")
        return open(local, "rb").read()

    with Maquina("h498", "ide", extras=extras) as m:
        m.esperar_serial("sagui:/$", 120)
        time.sleep(1)
        out = m.comando("montar usb0")
        verificar("Pendrive montado en /usb" in out, "el pendrive está montado")
        for perfil in ("x4", "x1a"):
            out = m.comando(f"quati --abrir /usb/rico.quati --pdfx {perfil} --pdf /usb/{perfil}.pdf --sobreimprimir", 240)
            verificar("preflight 0 errores" in out, f"SaguiOS {perfil}: el comprobador previo no da errores ({out[-200:]})")
            info = pdf_validar.validar_pdfx(sacar(f"{perfil}.pdf"), perfil)
            verificar(info["paginas"] == 3 and info["incrustadas"], f"SaguiOS {perfil}: PDF/X válido, fuentes incrustadas")
            verificar("Findelahistoria." in re.sub(r"\s+", "", " ".join(h496.texto_pdf(info))), f"SaguiOS {perfil}: el texto se extrae entero")
        x1 = pdf_validar.analizar(sacar("x1a.pdf"))
        verificar(all(i["espacio"] == "DeviceCMYK" for i in x1["imagenes"]) and len(x1["imagenes"]) == 3, "SaguiOS X-1a: las imágenes y lo aplanado salen en CMYK")
        verificar(b"0.000 0.000 0.000 1.000 k" in b"".join(x1["contenidos"]), "SaguiOS X-1a: el negro de texto es K 100 %")
        out = m.comando("quati --abrir /usb/rico.quati --preflight --pdfx x1a", 120)
        verificar("20 ppp efectivos" in out and "aplanar" in out, "SaguiOS: el comprobador previo avisa de la poca resolución y del aplanado")

        # ---- la ventana: Archivo > Exportar a PDF para imprenta
        m.comando("quati /usb/rico.quati &")
        m.esperar_serial("quati: pronto", 30)
        time.sleep(1.5)
        w = h496.janela(m.serial(), "Quati")
        S = m.serial()
        menus = [tuple(int(v) for v in x) for x in re.findall(r"quati: pos menu (\d+) (-?\d+) (-?\d+)", S)]
        mx = menus[0][1] + 8
        marca = len(m.serial())
        m.clique(w["x"] + mx, w["y"] + 10)                              # menú «Archivo»
        time.sleep(0.6)
        m.captura("H498-1-menu-archivo")
        # «Exportar a PDF para imprenta...»: cinco líneas, un separador, dos líneas, otro separador y la línea de «Exportar a PDF» por encima (194 px)
        m.clique(w["x"] + mx + 20, w["y"] + 23 + 194 + 11)
        m.esperar_serial('"Exportar a PDF para imprenta"', 15)
        time.sleep(0.5)
        m.tecla("ret", 0.6)                                             # sangrado: 3 mm (el valor del documento)
        m.esperar_serial('"Quati"', 15)
        time.sleep(0.5)
        m.tecla("esc", 0.6)                                             # sin marcas de corte
        m.esperar_serial('"Perfil de imprenta"', 15)
        time.sleep(0.5)
        m.captura("H498-2-perfil")
        m.tecla("ret", 0.6)                                             # PDF/X-4 (el primer botón)
        m.esperar_serial('"Perfil ICC de salida"', 15)
        time.sleep(0.5)
        m.tecla("ret", 0.6)                                             # sin perfil propio: el de Quati
        m.esperar_serial("Comprobaci", 15)
        time.sleep(0.5)
        m.captura("H498-3-preflight")
        m.tecla("ret", 0.6)                                             # exportar
        m.esperar_serial('"Exportar a PDF"', 15)
        time.sleep(0.5)
        for _ in range(40):
            m.tecla("backspace", 0.03)
        m.digitar("/usb/xp.pdf", 0.05)
        m.tecla("ret", 0.6)
        h496.esperar(m, r"quati: pdf /usb/xp.pdf \d+ bytes", 40, marca)
        info = pdf_validar.validar_pdfx(sacar("xp.pdf"), "x4")
        verificar(info["paginas"] == 3 and abs(info["mediabox"][0] * 20 - (11906 + 340)) < 1, "el PDF/X-4 exportado con la ventana lleva el sangrado de 3 mm y valida")
        m.captura("H498-4-exportado")
    print("H498 SaguiOS OK")


def principal():
    trab = os.path.join(SAIDA, "h498-portable")
    if not os.environ.get("H498_SIN_PORTABLE"):
        trab = parte_portable()
    if not os.environ.get("H498_SOLO_PORTABLE"):
        parte_saguios(trab)
    print("H498 OK")


if __name__ == "__main__":
    principal()
