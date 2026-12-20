#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H681 (D683) - el instalador deja elegir qué aplicaciones de /apps se instalan (catálogo /etc/apps.catalogo).

Desde una live, con «instalar» en el terminal (como h626):
K. El catálogo: cada ejecutable de /apps/bin y cada carpeta de /apps de la imagen está en el catálogo (o es de lo que se
   copia siempre: lo que no está listado), y «instalar --lista-apps» lo imprime con los tamaños.
A. «instalar hdb --apps basicas»: el disco instalado arranca; en /apps/bin están las básicas (cipo, pluma, visorpdf) y las
   fuentes, y NO hay ni macaco, ni el compilador, ni un juego; sigue habiendo base (terminal, Archivos...).
B. «instalar hdb --apps macaco,cmake,chatia»: macaco, y por dependencias make, gcc (con sus bibliotecas), ia; no hay juegos
   ni NetSurf; las básicas siguen. Lo compartido (/apps/make) llega una sola vez.
C. «instalar --anadir-apps» (origen = /apps de la propia live como medio local; destino /tmp/h681/apps): la lista de lo
   que se puede añadir, y añadir «snake,chatia» copia snake, chatia y su dependencia ia, y no repite lo que ya está.
D. El asistente: se llega al paso «Aplicaciones» (con pestañas por categoría y casillas), se captura, «Solo básicas» deja
   las casillas de las opcionales sin marcar y el plan sigue siendo válido; luego «Todo».
E. Un juego libre con datos y dependencias: «--apps opentyrian,recreativa» copia el binario, /jogos/opentyrian, y el motor dosbox
   (dependencia de recreativa); el disco instalado arranca y el juego corre.
Uso: h681_instalar_apps.py [k] [a] [b] [c] [d] [e]
"""
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import h615_reparto_instalar as h  # noqa: E402
import h318_instalador as g  # noqa: E402
from qemu import (Maquina, verificar, imagem_de_teste, particoes_img, debugfs, APPS_RAIZ, FalhaTeste, SAIDA, RAIZ, BUILD)  # noqa: E402

BASICAS = ["cipo", "pluma", "visorpdf"]


def catalogo():
    """{id: dict(basica, bins, dirs, deps)} leído de rootfs/etc/apps.catalogo (el mismo fichero que lee el instalador)."""
    r = {}
    for linea in open(os.path.join(RAIZ, "rootfs", "etc", "apps.catalogo"), encoding="ascii"):
        linea = linea.rstrip("\n")
        if not linea or linea.startswith("#"):
            continue
        f = linea.split("|")
        assert len(f) == 8, f"catálogo: línea mal formada: {linea}"
        r[f[0]] = dict(cat=f[1], basica=f[2] == "1", bins=[x for x in f[4].split(",") if x], dirs=[x for x in f[5].split(",") if x],
                       deps=[x for x in f[6].split(",") if x], origen=f[7])
    return r


def cubierto(cat, rel):
    for a in cat.values():
        if rel.startswith("bin/"):
            n = rel[4:]
            if any(n == b or (b.endswith("*") and n.startswith(b[:-1])) for b in a["bins"]):
                return True
        elif rel in a["dirs"]:
            return True
    return False


def parte_k(origem):
    cat = catalogo()
    verificar(len(cat) > 40, f"K: el catálogo tiene entradas ({len(cat)})")
    verificar(all(a["origen"] == "local" for a in cat.values()), "K: todas las entradas son de origen «local» (el remoto queda reservado)")
    for a in cat.values():
        for d in a["deps"]:
            verificar(d in cat, f"K: la dependencia {d} existe en el catálogo")
    verificar(all(x in cat and cat[x]["basica"] for x in BASICAS), "K: las básicas son cipo, pluma y visorpdf")
    sin = []
    for base, sub in (("bin", True), ("", False)):
        d = os.path.join(APPS_RAIZ, base)
        for n in sorted(os.listdir(d)):
            rel = f"bin/{n}" if sub else n
            if rel == "bin" or cubierto(cat, rel):
                continue
            sin.append(rel)
    print("    sin catalogar (se copian siempre):", sin)
    for id_, a in cat.items():
        faltan = [d for d in a["dirs"] if not os.path.exists(os.path.join(APPS_RAIZ, d))]
        if faltan:
            print(f"    aviso: {id_}: rutas que esta compilación no trae: {faltan}")
    # lo que queda fuera es lo común: no puede ser un ejecutable de /apps/bin
    verificar(not [x for x in sin if x.startswith("bin/")], f"K: todos los ejecutables de /apps/bin están en el catálogo ({[x for x in sin if x.startswith('bin/')]})")
    with Maquina("h681-k", "ide", imagem=origem) as m:
        h.esperar_prompt(m, "K (origen)")
        out = m.comando("instalar --lista-apps", 120)
        verificar("cipo" in out and "Total del catálogo" in out and " B " in out, f"K: --lista-apps lista el catálogo ({out.strip()[-300:]})")
        out = m.comando("instalar --apps nada hdb -s", 60)
        verificar("desconocida" in out, f"K: una aplicación desconocida se niega ({out.strip()[-200:]})")


def apps_instaladas(dest):
    """Los nombres de /apps/bin y de /apps del disco instalado (la raíz SAGUI-RAIZ), leídos con debugfs."""
    for _n, tipo, ini, q in particoes_img(dest):
        if tipo == 0x83 and h.rotulo_ext2(dest, ini) == "SAGUI-RAIZ":
            p = h.extrair_particao(dest, ini, q // 2048, os.path.join(SAIDA, "h681.part"))
            binn = debugfs(p, "ls -p /apps/bin").decode("latin-1")
            top = debugfs(p, "ls -p /apps").decode("latin-1")
            lib = debugfs(p, "ls -p /apps/lib").decode("latin-1")
            f = lambda t: {x.split("/")[5] for x in t.splitlines() if x.count("/") >= 6}  # noqa: E731
            return f(binn), f(top), f(lib), p
    raise FalhaTeste("no hay SAGUI-RAIZ en el disco instalado")


def arrancar(dest, rot):
    with Maquina(f"h681-{rot}-arranca", "ide", imagem=dest, snapshot=False, memoria="512M") as m:
        h.esperar_prompt(m, f"{rot} (arranque)")
        verificar(re.search(r"\[RAIZ\] hda\d+ \(LABEL=SAGUI-RAIZ, ext2\) montada en / \[rw\]", m.serial()), f"{rot}: arranca del disco instalado")
        out = m.comando("ls /apps/bin", 60)
        return out


def instalar_con(origem, rot, args):
    dest = h.disco_vazio(f"h681-{rot}", 2048)
    with Maquina(f"h681-{rot}-inst", "ide", imagem=origem, extras=["-drive", f"file={dest},if=ide,index=1,format=raw"]) as m:
        h.esperar_prompt(m, f"{rot} (origen)")
        out = m.comando(f"instalar hdb {args} -s", 2400)
        verificar("SaguiOS instalado en" in out and "verificado" in out, f"{rot}: «instalar hdb {args}» termina y verifica ({out.strip()[-400:]})")
        s = m.serial()
        verificar("instalar: aplicaciones:" in s, f"{rot}: el registro dice qué aplicaciones van")
    return dest


def parte_a(origem):
    dest = instalar_con(origem, "a", "--apps basicas")
    binn, top, lib, p = apps_instaladas(dest)
    print("    /apps/bin:", sorted(binn))
    verificar(all(b in binn for b in BASICAS), f"A: las básicas están ({sorted(binn)})")
    for ausente in ("macaco", "gcc", "tzar", "doom", "openrct2", "chocolate-doom", "netsurf", "dosbox"):
        verificar(ausente not in binn and ausente not in top, f"A: {ausente} no se instala con «solo básicas»")
    verificar("fuentes" in top, "A: las fuentes (de las básicas) están")
    out = arrancar(dest, "a")
    verificar("cipo" in out and "pluma" in out and "macaco" not in out, "A: el disco instalado arranca y /apps/bin lleva solo las básicas")
    os.remove(dest)


def parte_b(origem):
    cat = catalogo()
    dest = instalar_con(origem, "b", "--apps macaco,cmake,chatia")
    binn, top, lib, p = apps_instaladas(dest)
    print("    /apps/bin:", sorted(binn), " /apps:", sorted(top))
    esperadas = set(BASICAS) | {"macaco", "cmake", "chatia", "ia", "make", "gcc", "g++", "ld"}
    for e in esperadas:
        verificar(e in binn, f"B: {e} está (elegida, básica o por dependencia)")
    for ausente in ("tzar", "chocolate-doom", "netsurf", "openrct2", "dosbox", "snake"):
        verificar(ausente not in binn, f"B: {ausente} no se instala")
    verificar("make" in top and "gcc" in lib, f"B: las rutas de las dependencias llegan (/apps/make, /apps/lib/gcc: {sorted(lib)})")
    verificar("openrct2" not in top and "doom" not in top, "B: ni los datos de los juegos no elegidos")
    os.remove(dest)


def parte_c(origem):
    with Maquina("h681-c", "ide", imagem=origem) as m:
        h.esperar_prompt(m, "C (origen)")
        m.comando("mkdir /tmp/h681")
        m.comando("mkdir /tmp/h681/apps")
        out = m.comando("instalar --anadir-apps /apps --destino-apps /tmp/h681/apps", 120)
        verificar("Aplicaciones que trae /apps" in out and "snake" in out and "chatia" in out, f"C: la lista de lo que se puede añadir ({out.strip()[-300:]})")
        out = m.comando("instalar --anadir-apps /apps --destino-apps /tmp/h681/apps --apps snake,chatia", 300)
        verificar("Añadidas" in out, f"C: añade ({out.strip()[-300:]})")
        out = m.comando("ls /tmp/h681/apps/bin", 60)
        verificar("snake" in out and "chatia" in out and "ia" in out.split() and "macaco" not in out, f"C: snake, chatia y su dependencia ia, y nada más ({out.strip()})")
        out = m.comando("instalar --anadir-apps /apps --destino-apps /tmp/h681/apps", 120)
        verificar("  snake " not in out and "  chatia " not in out, "C: lo que ya está no se vuelve a ofrecer")
        out = m.comando("instalar --anadir-apps /apps --destino-apps /apps", 30)
        verificar("misma carpeta" in out, f"C: origen y destino iguales se niegan ({out.strip()[-120:]})")


def parte_d(origem):
    dest = h.disco_vazio("h681-d", 2048)
    extras = ["-drive", f"file={dest},if=ide,index=1,format=raw"]
    with Maquina("h681-d", "ide", extras=extras) as m:   # la imagen normal, con escritorio (como h318)
        m.esperar_serial("sagui:/$", 180)
        time.sleep(2)
        a = g.Asistente(m)
        m.digitar("instalar --ventana\n", 0.04)
        a.esperar_pagina(0)
        a.origen()
        a.pulsar("siguiente")
        a.esperar_pagina(1)
        a.pulsar("disco1")
        a.pulsar("siguiente")
        a.esperar_pagina(2)
        a.pulsar("tipo-entero")
        a.escribir("confirmar", "hdb")
        a.pulsar("siguiente")
        a.esperar_pagina(3)
        a.pulsar("siguiente")
        a.esperar_pagina(4)
        a.escribir("nombre", "h681pc")
        a.escribir("clave-root", "clave681")
        a.escribir("clave-root2", "clave681")
        a.pulsar("siguiente")
        a.esperar_pagina(5)
        a.pulsar("siguiente")
        a.esperar_pagina(6)
        z = a.zonas()
        verificar("cat-0" in z and "ap-todo" in z and "ap-basicas" in z, f"D: el paso de aplicaciones tiene pestañas y botones ({sorted(z)[:12]})")
        # la pestaña «Juegos» (la 4.ª): captura con casillas
        a.pulsar("cat-3")
        time.sleep(0.5)
        m.captura("H681-1-aplicaciones-todo")
        a.pulsar("ap-basicas")
        time.sleep(1.5)
        a.pulsar("cat-1")
        time.sleep(0.5)
        m.captura("H681-2-aplicaciones-basicas")
        s = m.serial()
        verificar("instalar: plan ok" in s[s.rfind("instalar: pagina 6"):], "D: el plan sigue siendo válido con solo las básicas")
        a.pulsar("siguiente")
        a.esperar_pagina(7)
        verificar("instalar: zona siguiente" in m.serial(), "D: el resumen aparece tras elegir aplicaciones")
        m.captura("H681-3-resumen")
        a.pulsar("cancelar")
    os.remove(dest)


def parte_e(origem):
    """E: un juego libre con datos y con una dependencia (motor): se copia todo y arranca en el sistema instalado."""
    cat = catalogo()
    verificar("@jogos/opentyrian" in cat["opentyrian"]["dirs"] and cat["recreativa"]["deps"] == ["dosbox"],
              "E: el catálogo declara los datos de /jogos del juego y el motor del que depende otro")
    # el medio de instalación con la partición de juegos (los datos libres de OpenTyrian en /jogos/opentyrian)
    origem = imagem_de_teste("", ["--vesa", "--uefi", h.UEFI_DIR, "--jogos", os.path.join(BUILD, "jogos", "raiz")])
    dest = instalar_con(origem, "e", "--apps opentyrian,recreativa")
    binn, top, lib, p = apps_instaladas(dest)
    for e in ("opentyrian", "recreativa", "dosbox"):
        verificar(e in binn, f"E: {e} está en /apps/bin (el motor, por dependencia)")
    verificar("dosbox" in top, "E: y los datos del motor (/apps/dosbox)")
    jog = debugfs(p, "ls -p /jogos/opentyrian").decode("latin-1")
    verificar("tyrian1.lvl" in jog, f"E: los datos del juego (/jogos/opentyrian) se copian con él ({jog[:200]!r})")
    verificar("macaco" not in binn and "openrct2" not in top and "quake" not in debugfs(p, "ls -p /jogos").decode("latin-1"),
              "E: y nada de lo no elegido, tampoco datos de otros juegos")
    with Maquina("h681-e-arranca", "ide", imagem=dest, snapshot=False, memoria="512M") as m:
        h.esperar_prompt(m, "E (arranque)")
        out = m.comando("ls /jogos/opentyrian", 60)
        verificar("tyrian1.lvl" in out, "E: el disco instalado ve los datos del juego")
        desde = len(m.serial())
        m.comando("timeout 10 /apps/bin/opentyrian --no-xmas", 90)
        s = m.serial()[desde:]
        verificar("executar /apps/bin/opentyrian" in s and "Fallo de página" not in s and "failed to initialize" not in s,
                  f"E: el juego arranca y corre sin fallos en el sistema instalado ({s[-300:]!r})")
    os.remove(dest)


def main():
    partes = sys.argv[1:] or ["k", "a", "b", "c", "d", "e"]
    origem = imagem_de_teste("", ["--vesa", "--console", "--uefi", h.UEFI_DIR])
    for p in partes:
        print(f"== H681 parte {p.upper()}")
        {"k": parte_k, "a": parte_a, "b": parte_b, "c": parte_c, "d": parte_d, "e": parte_e}[p](origem)
    print("H681 OK")


if __name__ == "__main__":
    main()
