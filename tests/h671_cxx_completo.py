#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H671 - el C++ completo del SaguiOS: la libstdc++ de GCC 13.3.0 sobre la libc común (D671).

tests/cxx20_completo.cpp usa C++20 (variant, optional, string_view, span, concepts, ranges, <format>,
chrono, unordered_map y demás contenedores, iostream/sstream/fstream, filesystem, regex, thread, mutex,
condition_variable, atomic, future, shared_mutex), excepciones (también entre hilos) y RTTI.
Partes (por defecto todas; o las que se pidan: h671_cxx_completo.py pc sistema puertos):
  pc        el mismo fuente con el g++ y la libstdc++ del PC: «todo bien» (comprueba la propia prueba).
  sistema   /apps/testes/cxx20 (userland/libstdcxx/libstdcxx.mk) dentro del SaguiOS (QEMU): «todo bien»,
            sin faltas de página ni std::terminate.
  puertos   los ports de C++ de antes (con el C++ mínimo, userland/libcxx) siguen compilados y no se
            mezclan con la libstdc++: OpenJazz, Vanilla Conquer, DOSBox, Cube, glmark2, Gearsystem, LaiNES.
  sin-datos D671 fase 3: sin los datos del RCT2 (imagen pública), /apps/bin/openrct2 arranca, dice en español que le
            faltan y dónde ponerlos (cuadro de mensaje) y no cae. Captura H671-1-sin-datos (sin nada comercial).
  saguios   D671 fase 3: /apps/bin/openrct2 (OpenRCT2 0.5.8) arranca en SaguiOS con los datos de RCT2 en /jogos/RCT2
            y carga un escenario: «[OPENRCT2] parque cargado» y fotogramas por segundo en la serie. Los datos de RCT2
            son comerciales y PRIVADOS: solo se copian a una imagen temporal; la captura queda en build/ (nunca en
            docs/capturas ni en git). Sin el programa (sin fuentes: tools/openrct2_fuentes.sh) o sin los datos
            (RCT2_DATOS, por defecto input_share/games/RCT2 del árbol principal), se salta.
Sin las fuentes de la libstdc++ (tools/libstdcxx_fuentes.sh) o sin g++, se salta «sistema».
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
from qemu import Maquina, verificar, imagem_de_teste, SAIDA, BUILD, APPS_RAIZ  # noqa: E402

KVM = os.environ.get("SAGUI_KVM") == "1"
FONTE = os.path.join(RAIZ, "tests", "cxx20_completo.cpp")
RCT2 = os.environ.get("RCT2_DATOS", "/home/aanun/SO/sagui-os-main/input_share/games/RCT2")
ESCENARIO = os.environ.get("RCT2_ESCENARIO", "Africa - Oasis.SC6")
PUERTOS = ("openjazz", "conquer", "dosbox", "cube", "glmark2-es2", "gearsystem", "laines")


def pc():
    d = tempfile.mkdtemp(prefix="h671-", dir=SAIDA if os.path.isdir(SAIDA) else None)
    exe = os.path.join(d, "cxx20")
    env = dict(os.environ)
    env.pop("CPATH", None)
    r = subprocess.run(["g++", "-std=gnu++20", "-O2", "-Wall", "-Wextra", "-pthread", "-o", exe, FONTE],
                       capture_output=True, text=True, env=env)
    if r.returncode != 0 or r.stderr.strip():
        print(r.stderr[-2500:])
    verificar(r.returncode == 0, "[PC] compila con el g++ del anfitrión")
    verificar(not r.stderr.strip(), "[PC] sin avisos del compilador")
    r = subprocess.run([exe, d], capture_output=True, text=True, timeout=300)
    print("    [PC] %s" % (r.stdout.strip().split("\n") or [""])[-1])
    verificar(r.returncode == 0 and "todo bien" in r.stdout, "[PC] todo bien")


def sistema():
    prog = os.path.join(BUILD, "userland", "testes-cxx", "cxx20")
    if not os.path.exists(prog):
        print("AVISO: sin %s (sin las fuentes de la libstdc++: tools/libstdcxx_fuentes.sh): se salta «sistema»" % prog)
        return
    with Maquina("h671", "ide", imagem=imagem_de_teste("/apps/testes/cxx20")) as m:
        m.esperar_serial("cxx20: fin:", 300 if KVM else 900)
        s = m.serial().replace("\r", "")
    for l in s.split("\n"):
        if l.startswith("cxx20:") or l.startswith("== ") or "FALLO" in l or "EXCECAO" in l:
            print("    %s" % l.strip())
    verificar("todo bien" in s and "FALLO" not in s, "dentro del SaguiOS: todo bien")
    verificar("EXCECAO" not in s and "terminate" not in s, "sin excepciones del kernel ni std::terminate")


def puertos():
    nm = subprocess.run(["which", "nm"], capture_output=True, text=True).stdout.strip() or "nm"
    for p in PUERTOS:
        elf = os.path.join(BUILD, "userland", "bin", p + ".elf")
        if not os.path.exists(elf):
            print("AVISO: no está %s (¿sin datos/fuentes o sin g++?)" % elf)
            continue
        simbolos = subprocess.run([nm, elf], capture_output=True, text=True).stdout
        # El C++ mínimo trae su __gxx_personality_v0 (rt/excecoes.cpp); la libstdc++, la suya (eh_personality.cc)
        # y símbolos que el mínimo no tiene (std::ios_base::Init). Un port no debe llevar los dos.
        verificar("__gxx_personality_v0" in simbolos, "%s: compilado, con su runtime de C++" % p)
        verificar("_ZNSt8ios_base4InitC1Ev" not in simbolos, "%s: sin la libstdc++ (sigue con el C++ mínimo)" % p)


def jogos_rct2():
    """Copia temporal (en build/, fuera de git) de lo que OpenRCT2 necesita de RCT2: sin la música (css2..css46, 380 MB),
    con los sonidos (css1.dat). El escenario va también como /jogos/prueba.sc6 para no escribir espacios en el terminal."""
    d = tempfile.mkdtemp(prefix="h671-rct2-", dir=SAIDA if os.path.isdir(SAIDA) else None)
    r = os.path.join(d, "RCT2")
    os.makedirs(os.path.join(r, "Data"))
    for f in os.listdir(os.path.join(RCT2, "Data")):
        if re.fullmatch(r"css\d+\.dat", f, re.I) and f.lower() != "css1.dat":
            continue
        shutil.copy(os.path.join(RCT2, "Data", f), os.path.join(r, "Data", f))
    for sub in ("ObjData", "Scenarios", "Tracks"):
        shutil.copytree(os.path.join(RCT2, sub), os.path.join(r, sub))
    shutil.copy(os.path.join(RCT2, "Scenarios", ESCENARIO), os.path.join(d, "prueba.sc6"))
    return d


def sin_datos():
    from h60_barra_tareas import esperar
    import h136_opentyrian as h136
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "openrct2")):
        print("AVISO: la imagen no lleva openrct2 (sin fuentes: tools/openrct2_fuentes.sh; o sin make): se salta «sin-datos»")
        return
    img = imagem_de_teste("", ["--vesa", "--apps", APPS_RAIZ])
    with Maquina("h671-orct-sin", "ide", imagem=img, memoria="512M") as m:
        esperar(m, r"sagui:/\$", 150)
        time.sleep(4)
        h136.focar_terminal(m)
        marca = len(m.serial())
        m.digitar("/apps/bin/openrct2", 0.04)
        m.tecla("ret")
        esperar(m, r"\[SDL2\] mensaje|\(openrct2\) terminou", 120 if KVM else 600, desde=marca)
        time.sleep(3)
        s = m.serial()[marca:].replace("\r", "")
        msg = re.search(r"\[SDL2\] mensaje: (.*)", s)
        print("    %s" % (msg.group(0)[:200] if msg else "(sin mensaje)"))
        verificar(msg is not None, "OpenRCT2 avisa con un cuadro de mensaje de que faltan los datos del RCT2")
        verificar("EXCECAO" not in s and "Fallo de p" not in s and "terminate" not in s, "no cae")
        m.captura("H671-1-sin-datos")


def saguios():
    from h60_barra_tareas import esperar
    import h136_opentyrian as h136
    if not os.path.isfile(os.path.join(APPS_RAIZ, "bin", "openrct2")):
        print("AVISO: la imagen no lleva openrct2 (sin fuentes: tools/openrct2_fuentes.sh; o sin make): se salta «saguios»")
        return
    if not os.path.isfile(os.path.join(RCT2, "Data", "g1.dat")):
        print("AVISO: sin los datos de RCT2 (%s): se salta «saguios»" % RCT2)
        return
    if not os.path.isdir(os.path.join(APPS_RAIZ, "openrct2", "object")):
        # sin ellos carga el parque a medias («Object not found») y parece un fallo del programa (pasó en D648)
        print("AVISO: sin los datos libres de OpenRCT2 (tools/openrct2_fuentes.sh --datos-libres): se salta «saguios»")
        return
    jogos = jogos_rct2()
    try:
        img = imagem_de_teste("", ["--vesa", "--apps", APPS_RAIZ, "--jogos", jogos, "--jogos-mb", "320"])
        lento = 1 if KVM else 6
        with Maquina("h671-orct", "ide", imagem=img, memoria="1024M") as m:
            esperar(m, r"sagui:/\$", 150)
            time.sleep(4)
            h136.focar_terminal(m)
            marca = len(m.serial())
            m.digitar("/apps/bin/openrct2 /jogos/prueba.sc6", 0.04)
            m.tecla("ret")
            # termina antes si el programa cae o saca un cuadro de mensaje (no se espera al plazo)
            esperar(m, r"\[OPENRCT2\] (parque cargado|pantalla de titulo)|\(openrct2\) terminou|\[SDL2\] mensaje", 300 * lento, desde=marca)
            s = m.serial()[marca:].replace("\r", "")
            for l in s.split("\n"):
                if "[OPENRCT2]" in l:
                    print("    %s" % l.strip()[:160])
            verificar("parque cargado: /jogos/prueba.sc6" in s, "OpenRCT2 carga el escenario %s" % ESCENARIO)
            esperar(m, r"\[OPENRCT2\] estado fps=\d+", 60 * lento, desde=marca)
            time.sleep(10)
            s = m.serial()[marca:].replace("\r", "")
            est = [(int(a), int(b)) for a, b in re.findall(r"\[OPENRCT2\] estado fps=(\d+) tics=(\d+)", s)]
            print("    fotogramas y tics por segundo: %s" % est)
            verificar(est and max(e[0] for e in est) > 0, "dibuja (%s fotogramas por segundo)" % (est[-1][0] if est else "?"))
            verificar(est and max(e[1] for e in est) > 0, "el juego avanza (%s tics por segundo; 40 a velocidad normal)"
                      % (est[-1][1] if est else "?"))
            verificar("EXCECAO" not in s and "terminate" not in s, "sin excepciones del kernel ni std::terminate")
            # captura con datos comerciales: solo en build/, nunca en docs/capturas
            print("    captura (privada): %s" % m.captura("h671-openrct2-privada", guardar=False))
    finally:
        shutil.rmtree(jogos, ignore_errors=True)


if __name__ == "__main__":
    partes = sys.argv[1:] or ["pc", "puertos", "sistema", "sin-datos", "saguios"]
    for p in partes:
        {"pc": pc, "sistema": sistema, "puertos": puertos, "sin-datos": sin_datos, "saguios": saguios}[p]()
    print("H671: OK")
