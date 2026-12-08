#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H622 (D624) - paneles táctiles: reconocimiento robusto (HP EliteBook 745 G3), clickpad, pulgar e inercia.

QEMU no emula ningún panel táctil: la parte del panel se prueba en el PC con paneles simulados byte a byte y en
QEMU se comprueba que el ratón PS/2 sigue igual y que lo nuevo llega al kernel.

  unidad   tests/painel_unidad.c (incluye las de h408): reconocer con dispositivos PS/2 simulados (el ratón de
           QEMU, un Synaptics 8.2 clickpad como el del HP, uno que no contesta a E8 hasta reiniciarlo y tarda 900 ms
           en dar AA 00, uno que tarda 2,5 s, bytes tardíos en la cola, ALPS y Elantech), con una línea [PAINEL] en
           cada salida; clickpad (botón por la zona y por los dedos), la franja del pulgar, inercia del
           desplazamiento (se frena y para; natural; un dedo la para; despacio no; apagada), aceleración por tiempo,
           paquetes AGM por tipo. tests/i2c_hid_unidad.c (D514) con el pulgar que pulsa en un clickpad I2C.
  qemu     el ratón PS/2 de QEMU: una línea «raton PS/2 comun» al primer intento, sin reinicio, IntelliMouse
           (id 3) y la rueda como antes; «panel» enseña inercia=1 y «panel inercia=0» llega al kernel.

Uso: h622_panel_tactil2.py [unidad] [qemu]
"""
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, SAIDA, RAIZ  # noqa: E402


def unidad():
    os.makedirs(SAIDA, exist_ok=True)
    exe = os.path.join(SAIDA, "painel_unidad_h622")
    r = subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined", "-o", exe,
                        os.path.join(RAIZ, "tests", "painel_unidad.c")], capture_output=True, text=True)
    verificar(r.returncode == 0, "painel_unidad compila sin avisos\n" + r.stderr)
    r = subprocess.run([exe], capture_output=True, text=True, timeout=60)
    print("   ", r.stdout.strip().replace("\n", "\n    "), r.stderr)
    verificar(r.returncode == 0 and "todo bien" in r.stdout,
              "reconocimiento con paneles simulados, clickpad, pulgar, inercia y gestos de D407")
    exe = os.path.join(SAIDA, "i2c_hid_unidad_h622")
    r = subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-fsanitize=address,undefined", "-DSAGUI_HOST",
                        "-I", os.path.join(RAIZ, "kernel", "inc"), "-o", exe,
                        os.path.join(RAIZ, "tests", "i2c_hid_unidad.c"),
                        os.path.join(RAIZ, "kernel", "lib", "hid_informe.c")], capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, "i2c_hid_unidad compila sin avisos\n" + r.stderr)
    r = subprocess.run([exe], capture_output=True, text=True, timeout=60)
    print("   ", r.stdout.strip().replace("\n", "\n    "), r.stderr)
    verificar(r.returncode == 0 and "todo bien" in r.stdout, "I2C-HID (D514) con el pulgar del clickpad")


def qemu():
    with Maquina("h622", "ide") as m:
        m.esperar_serial("sagui:/$", 180)
        time.sleep(1)
        s = m.serial()
        verificar("EXCECAO" not in s and "PANICO" not in s, "arranque sin excepciones")
        verificar(re.search(r"\[I8042\] .*-> ligado", s) is not None, "el i8042 dice que el ratón respondió")
        verificar(re.search(r"\[PAINEL\] intento 1: identificar Synaptics contesta \(00 00 64\), informe E6 contesta "
                            r"\(00 02 64\), 0 sin respuesta, 0 bytes tardios: raton PS/2 comun", s) is not None,
                  "una línea [PAINEL] dice qué contestó el ratón de QEMU (al primer intento)")
        verificar("[PAINEL] sin panel tactil reconocido (nenhum, 1 intento(s))" in s, "y la salida sin panel también deja línea")
        verificar("reinicio del raton" not in s and "intento 2" not in s, "el ratón de QEMU no se reinicia")
        verificar("IntelliMouse (id 3)" in s, "la rueda IntelliMouse sigue (id 3)")
        verificar("modo absoluto:" not in s, "el ratón de QEMU no se toma por un panel")
        d = len(m.serial())
        m.clique(400, 300)
        g = re.findall(r"\[MOUSE\] botao esquerdo apertado em \((\d+),(\d+)\)", m.serial()[d:])
        verificar(g and abs(int(g[-1][0]) - 400) <= 2 and abs(int(g[-1][1]) - 300) <= 2, f"clic en (400,300): {g[-1:] if g else None}")
        d = len(m.serial())
        m.monitor("mouse_move 0 0 -1")
        time.sleep(0.6)
        verificar(re.search(r"\[MOUSE\] roda 1 em", m.serial()[d:]) is not None, "la rueda llega")
        out = m.comando("panel")
        verificar("inercia=1" in out, "panel: inercia=1 de serie\n" + out)
        d = len(m.serial())
        out = m.comando("panel inercia=0")
        verificar("panel: aplicado (0)" in out, "panel inercia=0\n" + out)
        verificar(re.search(r"\[PAINEL\] opciones: .*inercia 0", m.serial()[d:]) is not None, "el kernel recibe inercia 0")
        verificar("inercia=0" in m.comando("touchpad"), "touchpad ve inercia=0")
        m.comando("panel restablecer")
        verificar("inercia=1" in m.comando("panel"), "panel restablecer: inercia=1")

        # «panel sondear» (D624): el sondeo crudo con tiempos; después el ratón sigue
        d = len(m.serial())
        out = m.comando("panel sondear", tempo=60)
        if "solo el administrador" in out:
            verificar("[SONDA]" not in m.serial()[d:], "panel sondear sin ser root: se niega y no toca el ratón")
        else:
            verificar("sondeo hecho (0)" in out, "panel sondear\n" + out)
            verificar("Guardado" not in out, "panel sondear no guarda nada en sagui.conf\n" + out)
            t = m.serial()[d:]
            verificar(re.search(r"\[SONDA\] reinicio \(FF: FA AA 00\): ff>fa \| aa 00 \(", t) is not None,
                      "sondeo: el reinicio con FA AA 00 y el tiempo")
            verificar(re.search(r"\[SONDA\] identificar sin E6 \(00\): e8>fa 00>fa e8>fa 00>fa e8>fa 00>fa e8>fa 00>fa e9>fa \| 00 00 64 \(", t)
                      is not None, "sondeo: la identificación del ratón de QEMU (00 00 64), sin bytes de más")
            verificar(t.count("[SONDA] consulta") == 10 and "[SONDA] fin del sondeo" in t, "sondeo: las 10 consultas y el final")
            verificar(re.search(r"\[SONDA\] raton otra vez en marcha", t) is not None, "sondeo: el ratón vuelve")
            d = len(m.serial())
            m.clique(300, 200)
            g = re.findall(r"\[MOUSE\] botao esquerdo apertado em \((\d+),(\d+)\)", m.serial()[d:])
            verificar(g and abs(int(g[-1][0]) - 300) <= 2 and abs(int(g[-1][1]) - 200) <= 2, f"tras el sondeo el clic llega: {g[-1:] if g else None}")


def main():
    partes = sys.argv[1:] or ["unidad", "qemu"]
    if "unidad" in partes:
        print("== unidad")
        unidad()
    if "qemu" in partes:
        print("== qemu")
        qemu()
    print("H622 OK")


if __name__ == "__main__":
    main()
