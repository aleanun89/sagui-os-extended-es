#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""micropolis_idiomas.py - los idiomas de Micropolis (D670).

El texto en español del código es la clave: TR("texto") se traduce en el momento y N_("texto") solo lo marca. Esta
herramienta:

  extraer      busca TR() y N_() en fuentes/src y pone al día userland/terceros/micropolis/idiomas/<idioma>.po (añade lo
               nuevo con msgstr vacío, conserva lo traducido y quita lo que ya no está en el código)
  generar      escribe fuentes/src/ext/mp_idioma_tablas.c (pares español -> traducción ordenados como strcmp)
  comprobar    lista lo que falta traducir en cada idioma y sale con 1 si hay algo; también avisa si la traducción no
               lleva los mismos %d, %s... que el original (el printf se rompería)
  todo         extraer + generar + comprobar

Los .po son los estándar (UTF-8; se pueden editar con Poedit o Weblate). Sin código de GNU gettext.
"""
import os
import re
import sys

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MPL = os.path.join(RAIZ, "userland", "terceros", "micropolis")
SRC = os.path.join(MPL, "fuentes", "src")
DIR_PO = os.path.join(MPL, "idiomas")
TABLAS = os.path.join(SRC, "ext", "mp_idioma_tablas.c")
# El orden es el de mp_idioma.h (MP_IDIOMA_EN..IT); el español es el original.
IDIOMAS = [("en", "English"), ("pt", "Português"), ("fr", "Français"), ("it", "Italiano")]

MARCA = re.compile(r'\b(?:TR|N_)\(\s*((?:"(?:[^"\\\n]|\\.)*"\s*)+)\)')
LITERAL = re.compile(r'"((?:[^"\\\n]|\\.)*)"')
FORMATO = re.compile(r"%[-+#0]*\d*(?:\.\d+)?(?:hh|h|ll|l|z)?[diouxXcsfgeEp%]")


def quitar_comentarios(s):
    """Quita los comentarios de C sin tocar las cadenas."""
    out, i, n = [], 0, len(s)
    while i < n:
        c = s[i]
        if c == '"' or c == "'":
            j = i + 1
            while j < n and s[j] != c:
                j += 2 if s[j] == "\\" else 1
            out.append(s[i:j + 1])
            i = j + 1
        elif s.startswith("/*", i):
            j = s.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("\n" * s.count("\n", i, j))
            i = j
        elif s.startswith("//", i):
            j = s.find("\n", i)
            i = n if j < 0 else j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def extraer_claves():
    """Las claves (texto C con sus escapes, tal cual) en orden de aparición, con dónde salen."""
    claves, donde = [], {}
    for base, _, ficheros in sorted(os.walk(SRC)):
        for f in sorted(ficheros):
            if not f.endswith(".c") or f == "mp_idioma_tablas.c":
                continue
            ruta = os.path.join(base, f)
            s = quitar_comentarios(open(ruta, encoding="utf-8").read())
            for m in MARCA.finditer(s):
                clave = "".join(LITERAL.findall(m.group(1)))
                if not clave:
                    continue
                linea = s.count("\n", 0, m.start()) + 1
                if clave not in donde:
                    claves.append(clave)
                    donde[clave] = []
                donde[clave].append("%s:%d" % (os.path.relpath(ruta, os.path.join(MPL, "fuentes")), linea))
    return claves, donde


def bytes_c(texto):
    """El texto C (con escapes) como bytes UTF-8, para ordenar como strcmp."""
    out, i = bytearray(), 0
    raw = texto.encode("utf-8")
    while i < len(raw):
        b = raw[i]
        if b == 0x5C and i + 1 < len(raw):
            e = chr(raw[i + 1])
            if e in "01234567":
                j = i + 1
                while j < len(raw) and j < i + 4 and chr(raw[j]) in "01234567":
                    j += 1
                out.append(int(raw[i + 1:j], 8) & 0xFF)
                i = j
                continue
            if e == "x":
                j = i + 2
                while j < len(raw) and chr(raw[j]) in "0123456789abcdefABCDEF":
                    j += 1
                out.append(int(raw[i + 2:j], 16) & 0xFF)
                i = j
                continue
            out.append({"n": 10, "t": 9, "r": 13, "\\": 92, '"': 34, "'": 39, "a": 7, "b": 8, "f": 12, "v": 11, "?": 63}.get(e, ord(e)))
            i += 2
        else:
            out.append(b)
            i += 1
    return bytes(out)


def leer_po(ruta):
    """{clave: traducción} (las dos con los escapes de C) y las marcadas «fuzzy»."""
    tr, dudosas = {}, set()
    if not os.path.exists(ruta):
        return tr, dudosas
    ent, campo, fuzzy = {}, None, False

    def cerrar():
        if "msgid" in ent and ent["msgid"]:
            tr[ent["msgid"]] = ent.get("msgstr", "")
            if fuzzy:
                dudosas.add(ent["msgid"])

    for linea in open(ruta, encoding="utf-8"):
        linea = linea.rstrip("\n")
        if not linea.strip():
            cerrar()
            ent, campo, fuzzy = {}, None, False
            continue
        if linea.startswith("#,") and "fuzzy" in linea:
            fuzzy = True
        if linea.startswith("#"):
            continue
        m = re.match(r'(msgid|msgstr)\s+"(.*)"\s*$', linea)
        if m:
            campo = m.group(1)
            ent[campo] = m.group(2)
        elif linea.startswith('"') and campo:
            ent[campo] += linea.strip()[1:-1]
    cerrar()
    return tr, dudosas


def escribir_po(ruta, codigo, nombre, claves, donde, tr, dudosas):
    with open(ruta, "w", encoding="utf-8") as f:
        f.write("# Micropolis para SaguiOS (D670): traducción al %s.\n" % nombre)
        f.write("# Generado y puesto al día por tools/micropolis_idiomas.py; se edita el msgstr de cada texto.\n")
        f.write('msgid ""\nmsgstr ""\n"Content-Type: text/plain; charset=UTF-8\\n"\n"Language: %s\\n"\n\n' % codigo)
        for c in claves:
            f.write("#: %s\n" % " ".join(donde[c][:3]))
            if c in dudosas:
                f.write("#, fuzzy\n")
            f.write('msgid "%s"\nmsgstr "%s"\n\n' % (c, tr.get(c, "")))


def extraer():
    claves, donde = extraer_claves()
    os.makedirs(DIR_PO, exist_ok=True)
    for codigo, nombre in IDIOMAS:
        ruta = os.path.join(DIR_PO, codigo + ".po")
        tr, dudosas = leer_po(ruta)
        escribir_po(ruta, codigo, nombre, claves, donde, tr, dudosas)
    print("micropolis_idiomas: %d textos" % len(claves))
    return claves


def generar():
    claves, _ = extraer_claves()
    with open(TABLAS, "w", encoding="utf-8") as f:
        f.write("/* SPDX-License-Identifier: GPL-3.0-only */\n")
        f.write("/* mp_idioma_tablas.c -- GENERADO por tools/micropolis_idiomas.py desde userland/terceros/micropolis/idiomas/<idioma>.po\n")
        f.write(" * (D670). No se edita a mano: se cambian los .po y se vuelve a generar. */\n\n")
        f.write("#include \"mp_idioma.h\"\n\ntypedef struct MpTraduccion { const char *es, *tr; } MpTraduccion;\n\n")
        nombres = []
        for codigo, _ in IDIOMAS:
            tr, dudosas = leer_po(os.path.join(DIR_PO, codigo + ".po"))
            pares = sorted(((bytes_c(c), c, tr[c]) for c in claves if tr.get(c) and c not in dudosas), key=lambda p: p[0])
            nombre = "k_" + codigo
            nombres.append((nombre, len(pares)))
            f.write("static const MpTraduccion %s[] = {\n" % nombre)
            for _, c, t in pares:
                f.write('    { "%s", "%s" },\n' % (c, t))
            if not pares:
                f.write('    { "", "" },\n')
            f.write("};\n\n")
        f.write("const MpTraduccion *const mp_idioma_tablas[MP_IDIOMA_N] = { 0, %s };\n" % ", ".join(n for n, _ in nombres))
        f.write("const int mp_idioma_tablas_n[MP_IDIOMA_N] = { 0, %s };\n" % ", ".join(str(k) for _, k in nombres))
    print("micropolis_idiomas: %s" % os.path.relpath(TABLAS, RAIZ))


def comprobar():
    claves, donde = extraer_claves()
    malo = 0
    for codigo, nombre in IDIOMAS:
        tr, dudosas = leer_po(os.path.join(DIR_PO, codigo + ".po"))
        faltan = [c for c in claves if not tr.get(c) or c in dudosas]
        formatos = [c for c in claves if tr.get(c) and FORMATO.findall(c) != FORMATO.findall(tr[c])]
        print("%s: %d de %d traducidos" % (codigo, len(claves) - len(faltan), len(claves)))
        for c in faltan[:20]:
            print("  falta: %s  (%s)" % (c, donde[c][0]))
        for c in formatos:
            print("  formato distinto: %s -> %s" % (c, tr[c]))
        malo |= bool(faltan) or bool(formatos)
    return 1 if malo else 0


def main():
    orden = sys.argv[1] if len(sys.argv) > 1 else "todo"
    if orden == "extraer":
        extraer()
    elif orden == "generar":
        generar()
    elif orden == "comprobar":
        sys.exit(comprobar())
    elif orden == "todo":
        extraer()
        generar()
        sys.exit(comprobar())
    else:
        print(__doc__)
        sys.exit(2)


if __name__ == "__main__":
    main()
