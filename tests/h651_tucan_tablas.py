#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H651 - Tucán: selección de texto en los cuadros y tablas amigables (D654, D655; issues #59 y #58).

Parte A (sin ventana): el formato .tcn. Un TUCAN 1 antiguo (tabla sin estilo ni anchos) se abre y queda con el estilo de
siempre (tabest=7); uno nuevo con estilo y anchos de columna los conserva al reescribirse; el PPTX lleva los anchos en
gridCol y el estilo en tblPr; todo se reimporta.

Parte B (1024x768, `tucan --cinta-log`): en un cuadro de texto, arrastrar selecciona (no mueve el objeto), Mayús+flechas
extienden la selección, Ctrl+A/C/X/V, escribir sobre la selección; en una tabla, un clic edita la celda (resaltada), arrastrar
selecciona dentro de la celda, Insertar > Editar tabla añade y quita filas y columnas y cambia el estilo, arrastrar el borde
entre columnas cambia su ancho, y Insertar > Tabla abre la rejilla de filas y columnas. Se guarda en el pendrive y se comprueba
el .tcn en el anfitrión. Datos sintéticos.
"""
import io
import os
import re
import sys
import time
import zipfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, criar_pendrive, pendrive_qemu, mtools, imagem_de_teste, SAIDA  # noqa: E402
from h337_cinta import esperar, janela, bloque, clic_tab, foco_terminal  # noqa: E402
import tucan_pptx_validar as tv  # noqa: E402

US = "\\x1f"   # el separador de celdas dentro de la línea «txt» (se escribe tal cual: \x1f)


def tcn(version, tabla_extra="", celdas=None, texto="Hola mundo feliz"):
    celdas = celdas or ["A", "B", "C", "uno", "dos", "tres", "", "", ""]
    lineas = [
        "TUCAN %d" % version,
        "deck ancho=960 alto=540 tema=0 num=0 pie=0 auto=0 ftit= fcue=",
        "pietxt ",
        "diap layout=0 trans=0 oculta=0 fondo=0 f1=ffffff f2=cccccc fm=-1 auto=0 dur=0",
        "obj tipo=1 forma=0 rol=0 anim=0 alin=0 va=0 lista=0 est=0 tam=28 borde=0 rell=0 wa=0 graf=0 filas=0 cols=0 x=60 y=40 w=600 h=60 g=0 medio=-1 fuente=",
        "txt " + texto.replace(" ", "\\s"),
        "obj tipo=5 forma=0 rol=0 anim=0 alin=0 va=0 lista=0 est=0 tam=18 borde=0 rell=0 wa=0 graf=0 filas=3 cols=3 x=60 y=200 w=840 h=150 g=0 medio=-1 fuente=" + tabla_extra,
        "txt " + US.join(c.replace(" ", "\\s") for c in celdas),
    ]
    datos = ("\n".join(lineas) + "\n").encode("latin-1")
    b = io.BytesIO()
    with zipfile.ZipFile(b, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("tucan.txt", datos)
    return b.getvalue()


def sacar(pen, nombre):
    local = os.path.join(SAIDA, "h651-" + nombre)
    mtools(pen, "mcopy", "-o", "p:/" + nombre, local)
    verificar(os.path.exists(local), "%s salió del pendrive" % nombre)
    with open(local, "rb") as f:
        return f.read()


def texto_tcn(datos):
    return zipfile.ZipFile(io.BytesIO(datos)).read("tucan.txt").decode("latin-1")


def obj_tabla(txt):
    return [l for l in txt.splitlines() if l.startswith("obj tipo=5")][0]


def parte_a():
    ficheros = {
        "viejo.tcn": tcn(1),
        "nuevo.tcn": tcn(2, " tabest=2 tabcw=50,100,150"),
    }
    pen = criar_pendrive("h651-a", rotulo="TUCAN", arquivos=ficheros)
    extras = ["-device", "usb-ehci,id=ehci"] + pendrive_qemu(pen)
    with Maquina("h651a", "ide", extras=extras) as m:
        m.esperar_serial("sagui:/$", 120)
        time.sleep(1)
        out = m.comando("montar usb0")
        verificar("Pendrive montado en /usb" in out, "A: el pendrive está montado")
        for ent, sal in (("viejo.tcn", "viejo2.tcn"), ("nuevo.tcn", "nuevo2.tcn"), ("nuevo.tcn", "nuevo.pptx"), ("nuevo.pptx", "nuevo3.tcn"), ("viejo.tcn", "viejo.png")):
            out = m.comando("tucan --convertir /usb/%s /usb/%s" % (ent, sal), 90)
            verificar("rc=0" in out, "A: tucan --convertir %s %s (%s)" % (ent, sal, out.strip()[-120:]))
    v2 = texto_tcn(sacar(pen, "viejo2.tcn"))
    verificar(v2.startswith("TUCAN 2\n"), "A: lo escrito es TUCAN 2")
    t = obj_tabla(v2)
    verificar("tabest=7" in t and "tabcw" not in t, "A: el TUCAN 1 antiguo queda con el estilo de siempre (tabest=7) y columnas iguales: %s" % t[-40:])
    n2 = obj_tabla(texto_tcn(sacar(pen, "nuevo2.tcn")))
    verificar("tabest=2" in n2 and "tabcw=50,100,150" in n2, "A: el estilo y los anchos de columna sobreviven a un guardado: %s" % n2[-50:])
    z = zipfile.ZipFile(io.BytesIO(sacar(pen, "nuevo.pptx")))
    xml = z.read("ppt/slides/slide1.xml").decode("utf-8")
    anchos = [int(v) for v in re.findall(r'<a:gridCol w="(\d+)"', xml)]
    verificar(len(anchos) == 3 and abs(anchos[1] - 2 * anchos[0]) < 4 * 12700 and abs(anchos[2] - 3 * anchos[0]) < 4 * 12700,
              "A: el PPTX lleva los anchos de columna 1:2:3 (%s)" % anchos)
    verificar('firstRow="0"' in xml and 'bandRow="1"' in xml, "A: el PPTX refleja el estilo (sin encabezado, con bandas)")
    r = tv.validar_pptx(sacar(pen, "nuevo.pptx"))
    verificar(r["diapositivas"][0]["tablas"] == 1, "A: el PPTX válido lleva la tabla")
    n3 = texto_tcn(sacar(pen, "nuevo3.tcn"))
    verificar("tipo=5" in n3 and "dos" in n3, "A: la tabla se reimporta desde el PPTX")
    png = sacar(pen, "viejo.png")
    verificar(png[:8] == b"\x89PNG\r\n\x1a\n", "A: la diapositiva con la tabla antigua se dibuja")


def logs(m, desde, patron):
    return re.findall(patron, m.serial()[desde:])


def esperar_log(m, patron, desde, tiempo=15):
    return esperar(m, patron, tiempo, desde)


def parte_b():
    pen = criar_pendrive("h651-b", rotulo="TUCAN", arquivos={"t.tcn": tcn(1)})
    img = imagem_de_teste("", ["--vesa", "--resolucao", "1024x768"])
    extras = ["-device", "usb-ehci,id=ehci"] + pendrive_qemu(pen)
    with Maquina("h651b", "ide", imagem=img, snapshot=False, extras=extras) as m:
        m.esperar_serial("sagui:/$", 180)
        time.sleep(8)
        out = m.comando("montar usb0", 60)
        verificar("Pendrive montado en /usb" in out, "B: el pendrive está montado")
        n0 = len(m.serial())
        m.comando("tucan --cinta-log /usb/t.tcn &", 20)
        esperar_log(m, r"tucan: abierto /usb/t.tcn", n0, 40)
        time.sleep(3)
        w = janela(m, "Presentación1 - Tucán", n0)
        g = re.findall(r"tucan: layout base=(\d+) mini=(\d+),(\d+),(\d+),(\d+) lienzo=.* diap=(\d+),(\d+),(\d+),(\d+) ", m.serial()[n0:])[-1]
        base, mx, my, mw, mh, dx, dy, dw, dh = (int(v) for v in g)
        PX = lambda pt: w["x"] + dx + pt * dw // 960
        PY = lambda pt: w["y"] + dy + pt * dh // 540
        m.captura("H651-1-abierta")

        # ---- (1) cuadro de texto: doble clic edita; arrastrar selecciona, no mueve
        k = len(m.serial())
        m.clique(PX(100), PY(70), duplo=True)
        time.sleep(0.8)
        m.arrastar(PX(60 + 9), PY(70), PX(60 + 590), PY(70))
        esperar_log(m, r"tucan: seleccion de texto 0 a 16", k)
        verificar(not logs(m, k, r"tucan: objetos movidos"), "B: arrastrar dentro del cuadro en edición selecciona el texto y no mueve el objeto")
        m.captura("H651-2-seleccion")
        m.digitar("Z", 0.06)
        esperar_log(m, r"texto editado \[Z\|?[^\]]*\]", k)
        verificar(True, "B: escribir sobre la selección la sustituye (queda «Z»)")
        # Mayús+flechas
        k = len(m.serial())
        m.digitar("abcdef", 0.06)
        m.tecla("home")
        m.tecla("shift-right"); m.tecla("shift-right"); m.tecla("shift-right")
        m.captura("H651-3-mayus-flechas")
        m.digitar("Q", 0.06)
        esperar_log(m, r"texto editado \[Qcdef\]", k)
        verificar(True, "B: Mayús+flecha x3 y escribir: «Zabcdef» pasa a «Qcdef»")
        # Ctrl+A, Ctrl+C, Fin, Ctrl+V; Ctrl+X
        k = len(m.serial())
        m.tecla("ctrl-a"); m.tecla("ctrl-c"); m.tecla("end"); m.tecla("ctrl-v")
        esperar_log(m, r"texto editado \[QcdefQcdef\]", k)
        verificar(True, "B: Ctrl+A, Ctrl+C, Fin y Ctrl+V duplican el texto")
        k = len(m.serial())
        m.tecla("ctrl-a"); m.tecla("ctrl-x")
        esperar_log(m, r"texto editado \[\]", k)
        m.tecla("ctrl-v")
        esperar_log(m, r"texto editado \[QcdefQcdef\]", k)
        verificar(True, "B: Ctrl+X corta la selección y Ctrl+V la devuelve")
        m.tecla("esc")
        time.sleep(0.5)

        # ---- (2) tabla: un clic edita la celda, resaltada
        k = len(m.serial())
        m.clique(PX(60 + 420), PY(200 + 75))
        esperar_log(m, r"tucan: celda 1,1", k)
        time.sleep(0.5)
        m.captura("H651-4-celda-activa")
        m.digitar("X", 0.06)
        esperar_log(m, r"texto editado \[A/B/C/uno/dosX/tres///\]", k)
        verificar(True, "B: un clic en una celda de la tabla la edita (celda 1,1)")
        k = len(m.serial())
        m.arrastar(PX(60 + 280 + 9), PY(275), PX(60 + 560 - 9), PY(275))
        esperar_log(m, r"tucan: seleccion de texto 10 a 14", k)
        m.digitar("k", 0.06)
        esperar_log(m, r"texto editado \[A/B/C/uno/k/tres///\]", k)
        verificar(True, "B: arrastrar dentro de la celda selecciona su texto y escribir lo sustituye")
        m.captura("H651-5-tabla")

        # ---- (3) Insertar > Editar tabla
        n1 = len(m.serial())
        clic_tab(m, w, bloque(m, n0), "Insertar")
        time.sleep(1)
        b = bloque(m, n0)
        cid, cx, cy, cl, ca = b["ctrl"]["Editar tabla"]

        def menu_tabla(indice, patron):
            kk = len(m.serial())
            m.clique(w["x"] + cx + cl // 2, w["y"] + cy + 20)
            time.sleep(1.2)
            # las líneas separadoras (índices 6 y 11) miden la mitad de una entrada
            desp = 13 + 22 * indice - 11 * (indice > 6) - 11 * (indice > 11)
            m.clique(w["x"] + cx + 30, w["y"] + cy + ca + desp)
            esperar_log(m, patron, kk)
            time.sleep(0.6)

        menu_tabla(1, r"tucan: tabla 4x3 \(orden 1 en 1,1\)")
        verificar(True, "B: Insertar fila abajo: 4x3")
        menu_tabla(3, r"tucan: tabla 4x4 \(orden 3 en 2,1\)")
        verificar(True, "B: Insertar columna a la derecha: 4x4")
        m.captura("H651-6-tabla-4x4")
        menu_tabla(4, r"tucan: tabla 3x4 \(orden 4 en 2,2\)")
        menu_tabla(5, r"tucan: tabla 3x3 \(orden 5 en 2,2\)")
        verificar(True, "B: quitar fila y columna: vuelve a 3x3")
        menu_tabla(9, r"tucan: tabla estilo 3")
        menu_tabla(13, r"tucan: tabla estilo 19")
        verificar(True, "B: sin bordes y esquema gris (estilo 19)")
        m.captura("H651-7-estilo")

        # ---- (4) ancho de columna arrastrando el borde (60 + 280 = 340 pt)
        k = len(m.serial())
        m.arrastar(PX(340), PY(230), PX(340) + 60, PY(230))
        a, bb = (int(v) for v in esperar_log(m, r"tucan: columna 1 ancho (\d+),(\d+)", k).groups())
        verificar(a > bb and a + bb == 200, "B: arrastrar el borde ensancha la columna 1 (%d,%d)" % (a, bb))
        m.captura("H651-8-columna-ancha")

        # ---- (5) Insertar > Tabla: la rejilla
        k = len(m.serial())
        bl = bloque(m, n0)
        cid, tx, ty, tl, ta = bl["ctrl"]["Tabla"]
        m.clique(w["x"] + tx + tl // 2, w["y"] + ty + ta // 2)
        gx, gy, cel, cols = (int(v) for v in esperar_log(m, r"tucan: rejilla (\d+) (\d+) (\d+) (\d+)", k).groups())
        time.sleep(1)
        w2 = janela(m, "Insertar tabla", n0)
        m.clique(w2["x"] + gx + 4 * cel + cel // 2, w2["y"] + gy + 3 * cel + cel // 2)
        esperar_log(m, r"tucan: tabla nueva 4x5", k)
        verificar(True, "B: la rejilla elige 4 filas x 5 columnas")
        time.sleep(1)
        m.captura("H651-9-rejilla")

        # ---- (6) guardar y comprobar en el anfitrión
        k = len(m.serial())
        m.tecla("esc")
        m.tecla("ctrl-s")   # abierto desde /usb/t.tcn: guarda ahí mismo
        esperar_log(m, r"tucan: guardado /usb/t.tcn", k, 20)
        verificar(True, "B: guardado en el pendrive")
        time.sleep(1)
    t = texto_tcn(sacar(pen, "t.tcn"))
    tablas = [l for l in t.splitlines() if l.startswith("obj tipo=5")]
    verificar(len(tablas) == 2, "B: el .tcn guardado lleva las dos tablas (%d)" % len(tablas))
    verificar("tabest=19" in tablas[0], "B: el estilo de la primera tabla se guardó (tabest=19)")
    m_ = re.search(r"tabcw=(\d+),(\d+),(\d+)", tablas[0])
    verificar(m_ is not None and int(m_.group(1)) > int(m_.group(2)), "B: los anchos de columna se guardaron (%s)" % (m_.group(0) if m_ else None))
    verificar("filas=4 cols=5" in tablas[1], "B: la tabla de la rejilla es de 4x5")
    verificar("txt Qcdef" in t or "Qcdef" in t, "B: el texto editado se guardó")


if __name__ == "__main__":
    if "--solo-b" not in sys.argv:
        parte_a()
    parte_b()
    print("H651 OK")
