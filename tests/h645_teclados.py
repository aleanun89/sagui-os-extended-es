#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H645 (D645) - distribuciones de teclado: LA, PT, US, US-Intl, UK, FR, DE e IT.

Parte 1 (autoteste del kernel «teclado_<id>»): en QEMU se pulsan teclas por su posición física
(el QEMU las nombra como en un teclado US) y se comprueba lo que sale en Latin-1: ñ, ç, ü, ß, é con
tecla muerta, @, £, la ¤ (el euro no existe en Latin-1), AZERTY a/q y QWERTZ y/z, AltGr y Bloq Mayús.
Parte 2 (imagen con shell): `teclado --lista`, los alias (ca = es), el rechazo de nombres falsos,
la repetición de teclas y el atajo Alt+Mayús entre dos distribuciones.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, imagem_console  # noqa: E402

# (teclas del QEMU, salida esperada en Latin-1, descripción)
LA = [
    (["semicolon", "shift-semicolon"], "ñÑ", "ñ Ñ"),
    (["alt_r-q", "shift-2", "shift-7"], "@\"/", "AltGr+Q = @; Mayús+2 = \"; Mayús+7 = /"),
    (["apostrophe", "shift-apostrophe"], "{[", "{ ["),
    (["bracket_left", "a", "bracket_left", "e"], "áé", "´ + vocales"),
    (["shift-bracket_left", "u"], "ü", "¨ + u"),
    (["minus", "equal", "shift-equal"], "'¿¡", "' ¿ ¡"),
    (["alt_r-minus", "alt_r-1"], "\\|", "AltGr: \\ |"),
    (["alt_r-7", "alt_r-0"], "{}", "AltGr: { }"),
    (["caps_lock", "semicolon", "caps_lock", "x"], "Ñx", "Bloq Mayús y la ñ"),
]
PT = [
    (["semicolon", "shift-semicolon"], "çÇ", "ç Ç"),
    (["apostrophe", "shift-apostrophe"], "ºª", "º ª"),
    (["backslash", "a", "backslash", "o"], "ãõ", "~ + a o"),
    (["shift-backslash", "e"], "ê", "^ + e"),
    (["bracket_right", "e", "shift-bracket_right", "a"], "éà", "´ + e; ` + a"),
    (["alt_r-2", "alt_r-8", "alt_r-9"], "@[]", "AltGr: @ [ ]"),
    (["shift-2", "shift-6", "equal", "shift-equal"], "\"&«»", "\" & « »"),
    (["alt_r-e"], "\xa4", "AltGr+E = ¤ (el euro sin Latin-1)"),
]
US = [
    (["grave_accent", "shift-grave_accent"], "`~", "` ~"),
    (["shift-2", "shift-3", "shift-6"], "@#^", "@ # ^"),
    (["apostrophe", "shift-apostrophe", "semicolon", "shift-semicolon"], "'\";:", "' \" ; :"),
    (["apostrophe", "a"], "'a", "sin teclas muertas"),
    (["bracket_left", "bracket_right", "backslash", "shift-backslash"], "[]\\|", "[ ] \\ |"),
    (["z", "y", "a", "q"], "zyaq", "QWERTY"),
    (["alt_r-e"], "", "AltGr no da nada"),
]
USINTL = [
    (["apostrophe", "a", "apostrophe", "e"], "áé", "´ + a e"),
    (["shift-apostrophe", "u"], "ü", "¨ + u"),
    (["grave_accent", "e"], "è", "` + e"),
    (["shift-grave_accent", "n"], "ñ", "~ + n"),
    (["shift-6", "o"], "ô", "^ + o"),
    (["apostrophe", "c", "apostrophe", "shift-c"], "çÇ", "' + c = ç"),
    (["apostrophe", "spc", "shift-apostrophe", "spc"], "'\"", "acento + espacio = el signo"),
    (["alt_r-q", "alt_r-s", "alt_r-n", "alt_r-comma"], "äßñç", "AltGr: ä ß ñ ç"),
    (["alt_r-4", "alt_r-5"], "£\xa4", "AltGr: £ ¤"),
]
UK = [
    (["shift-3", "shift-2", "shift-apostrophe"], "£\"@", "£ \" @"),
    (["backslash", "shift-backslash", "less", "shift-less"], "#~\\|", "# ~ \\ |"),
    (["shift-grave_accent"], "¬", "¬"),
    (["alt_r-e", "alt_r-4"], "é\xa4", "AltGr: é ¤"),
]
FR = [
    (["q", "w", "a", "z"], "azqw", "AZERTY: a z q w"),
    (["m", "comma", "dot", "slash", "shift-slash"], ",;:!§", ", ; : ! §"),
    (["semicolon", "apostrophe", "backslash"], "mù*", "m ù *"),
    (["1", "2", "7", "9", "0"], "&éèçà", "fila de números sin Mayús"),
    (["shift-1", "shift-2", "shift-0"], "120", "dígitos con Mayús"),
    (["minus", "equal", "bracket_right"], ")=$", ") = $"),
    (["alt_r-0", "alt_r-3", "alt_r-4", "alt_r-minus"], "@#{]", "AltGr: @ # { ]"),
    (["bracket_left", "e", "shift-bracket_left", "u"], "êü", "^ + e; ¨ + u"),
    (["alt_r-2", "n", "alt_r-e"], "ñ\xa4", "~ muerta + n; AltGr+E = ¤"),
    (["caps_lock", "2", "q", "caps_lock", "z"], "éAw", "Bloq Mayús: la é de la fila de números no cambia"),
]
DE = [
    (["y", "z"], "zy", "QWERTZ: z y"),
    (["bracket_left", "semicolon", "apostrophe", "minus"], "üöäß", "ü ö ä ß"),
    (["shift-minus", "slash", "backslash"], "?-#", "? - #"),
    (["shift-2", "shift-3", "shift-7"], "\"§/", "\" § /"),
    (["alt_r-q", "alt_r-7", "alt_r-minus", "alt_r-less"], "@{\\|", "AltGr: @ { \\ |"),
    (["equal", "e", "shift-equal", "a"], "éà", "´ + e; ` + a"),
    (["grave_accent", "o", "shift-grave_accent"], "ô°", "^ + o; °"),
    (["alt_r-bracket_right", "n", "alt_r-m", "alt_r-e"], "ñµ\xa4", "~ + n; AltGr: µ ¤"),
    (["caps_lock", "bracket_left", "minus", "caps_lock"], "Üß", "Bloq Mayús: Ü; la ß no cambia"),
]
IT = [
    (["semicolon", "shift-semicolon", "apostrophe", "shift-apostrophe"], "òçà°", "ò ç à °"),
    (["backslash", "bracket_left", "shift-bracket_left"], "ùèé", "ù è é"),
    (["equal", "shift-equal", "minus"], "ì^'", "ì ^ '"),
    (["shift-3", "shift-2"], "£\"", "£ \""),
    (["alt_r-semicolon", "alt_r-apostrophe", "alt_r-bracket_left", "alt_r-bracket_right"], "@#[]", "AltGr: @ # [ ]"),
    (["shift-alt_r-bracket_left", "shift-alt_r-bracket_right"], "{}", "AltGr+Mayús: { }"),
    (["grave_accent", "shift-grave_accent", "alt_r-e"], "\\|\xa4", "\\ | ¤"),
    (["caps_lock", "semicolon", "caps_lock", "bracket_left"], "Òè", "Bloq Mayús: Ò"),
]

PRUEBAS = [("teclado_la", LA), ("teclado_pt", PT), ("teclado_us", US), ("teclado_usintl", USINTL),
           ("teclado_uk", UK), ("teclado_fr", FR), ("teclado_de", DE), ("teclado_it", IT)]


def rodar(autoteste, roteiro):
    img = imagem_de_teste(autoteste)
    with Maquina("h645", "ide", imagem=img) as m:
        m.esperar_serial("[TESTE] teclado pronto", 60)
        esperado = ""
        for teclas, saida, _ in roteiro:
            for t in teclas:
                m.tecla(t, 0.05)
            esperado += saida
        m.tecla("ret")
        m.esperar_serial("[TESTE] teclado linha=", 30)
        linha = m.serial().split("[TESTE] teclado linha=")[1].split()[0]
        obtido = bytes.fromhex(linha).decode("latin-1")
        pos = 0
        for teclas, saida, desc in roteiro:
            pedaco = obtido[pos:pos + len(saida)]
            verificar(pedaco == saida, f"{autoteste}: {desc}: {saida!r} (obtido {pedaco!r})")
            pos += len(saida)
        verificar(obtido == esperado, f"{autoteste}: línea completa idéntica a la esperada")


def parte_shell():
    with Maquina("h645s", "ide", imagem=imagem_console()) as m:
        m.esperar_serial("[SAGUI] shell iniciado: processo", 120)
        m.esperar_serial("sagui:/$", 30)
        out = m.comando("teclado --lista")
        for c in ("es", "abnt2", "la", "pt", "us", "us-intl", "uk", "fr", "de", "it"):
            verificar(f" {c} " in out, f"teclado --lista incluye {c}")
        out = m.comando("teclado ca")
        verificar("Distribución del teclado: es" in out, "ca (catalán) es un alias de es")
        out = m.comando("teclado nada")
        verificar("uso: teclado" in out, "una distribución desconocida muestra el uso")
        out = m.comando("teclado --repeticion 2 8")
        out = m.comando("teclado --repeticion")
        verificar("retardo 2, velocidad 8" in out, f"la repetición se guarda ({out.strip()[-160:]!r})")
        out = m.comando("teclado --repeticion 9 1")
        verificar("teclado:" in out, "retardo fuera de rango rechazado")
        out = m.comando("teclado --atajo us it")
        verificar("us y it" in out, "atajo fijado")
        m.comando("teclado us")
        m.tecla("alt-shift", 0.3)
        verificar("[TECLADO] atajo Alt+May" in m.serial(), "el kernel vio Alt+Mayús: " + repr(m.serial()[-300:]))
        out = m.comando("teclado")
        verificar("Distribución del teclado: it" in out, f"Alt+Mayús pasa a la otra ({out.strip()[-160:]!r})")
        m.tecla("alt-shift", 0.3)
        out = m.comando("teclado")
        verificar("Distribución del teclado: us" in out, "Alt+Mayús vuelve a la primera")
        # la distribución activa ya es US: el «-» se pulsa con la tecla del guion de un teclado US
        m.digitar("teclado ", 0.05)
        m.tecla("minus"); m.tecla("minus")
        out0 = m.comando("atajo no")
        verificar("desactivado" in out0, f"atajo desactivado {out0.strip()[:200]!r}")
        m.tecla("alt-shift", 0.3)
        out = m.comando("teclado")
        verificar("Distribución del teclado: us" in out, f"sin atajo, Alt+Mayús no cambia nada {out.strip()[-200:]!r}")


def main():
    for nome, roteiro in PRUEBAS:
        rodar(nome, roteiro)
    parte_shell()
    return 0


if __name__ == "__main__":
    sys.exit(main())
