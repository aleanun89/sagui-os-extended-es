#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H514 (D514) - paneles táctiles por I2C-HID (PNP0C50, DesignWare I2C del LPSS de Intel).

QEMU no emula ni el LPSS ni un dispositivo HID over I2C:

  unidad   tests/i2c_hid_unidad.c: un DesignWare simulado (colas, parada, NACK, plazo) con un panel HID over
           I2C detrás: cuentas del reloj, transferencias, descriptor HID, órdenes (bytes exactos), el
           analizador con Feature, el panel de precisión y el ratón extraídos, el modo de entrada, y los
           informes (uno y dos dedos, palma, «hybrid», clickpad) con los gestos de painel_logica.h;
           además las pruebas de unidad de los mandos (h307) y de los paneles PS/2 (h408), que comparten
           el analizador HID y los gestos;
  qemu     con uACPI (--uacpi, q35): la tarea de uACPI busca los PNP0C50, no hay ninguno, lo dice y el
           sistema sigue (sin excepciones; «configuracion panel» sigue diciendo que no hay panel);
  depurar  /sistema/conf/acpi-depurar.conf (por SAGUI-CONF) con «registro si», «uacpi_hasta nombres» e
           «i2c_hid no»: se lee antes de acpi_iniciar, la carga de uACPI se para tras el espacio de nombres,
           el sistema sigue, y el registro del kernel queda en /home/arranque-kernel.txt con los pasos;
  pit      «pit_parado si» (el LIFEBOOK U7411 para el 8254 al pasar al modo ACPI): el tic de la CPU 0 pasa al
           temporizador de su APIC local (vector 0x85), la IRQ 0 del PIC se enmascara y el sistema sigue
           contando el tiempo («sleep» termina, el reloj avanza); con y sin --smp.

Uso: h514_i2c_hid.py [unidad] [qemu] [depurar] [pit]
"""
import os
import re
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, SAIDA, RAIZ  # noqa: E402

DIR = os.path.join(SAIDA, "h514")


def unidad():
    os.makedirs(DIR, exist_ok=True)
    exe = os.path.join(DIR, "i2c_hid_unidad")
    r = subprocess.run(["gcc", "-O1", "-g", "-Wall", "-Wextra", "-fsanitize=address,undefined", "-DSAGUI_HOST",
                        "-I", os.path.join(RAIZ, "kernel", "inc"), "-o", exe,
                        os.path.join(RAIZ, "tests", "i2c_hid_unidad.c"),
                        os.path.join(RAIZ, "kernel", "lib", "hid_informe.c")],
                       capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, "la prueba de unidad compila sin avisos\n" + r.stderr)
    r = subprocess.run([exe], capture_output=True, text=True, timeout=60)
    print("   ", r.stdout.strip().replace("\n", "\n    "), r.stderr)
    verificar(r.returncode == 0 and "todo bien" in r.stdout,
              "DesignWare simulado, HID over I2C, panel de precisión, ratón y gestos")
    for prueba in ("h307_mandos.py", "h408_panel_tactil.py"):
        r = subprocess.run([sys.executable, os.path.join(RAIZ, "tests", prueba), "unidad"], capture_output=True, text=True,
                           timeout=300)
        verificar(r.returncode == 0, f"{prueba} unidad (analizador HID y gestos compartidos)\n" + r.stdout[-1500:] + r.stderr[-1500:])


def qemu():
    with Maquina("h514", "ide", imagem=imagem_de_teste("", ["--uacpi"])) as m:
        m.esperar_serial("sagui:/$", 180)
        m.esperar_serial("[I2CHID]", 90)
        s = m.serial()
        verificar("EXCECAO" not in s and "PANICO" not in s, "arranque sin excepciones")
        verificar("[I2CHID] ningun PNP0C50 usable en ACPI" in s, "sin PNP0C50: lo dice y no crea la tarea")
        out = m.comando("configuracion panel", 30)
        verificar("no se ha reconocido ninguno" in out, "configuracion panel: sin panel")


def depurar():
    conf = os.path.join(DIR, "conf-extra")   # la raíz de SAGUI-CONF, que se monta en /sistema/conf
    import shutil
    shutil.rmtree(conf, ignore_errors=True)
    os.makedirs(conf, exist_ok=True)
    with open(os.path.join(conf, "acpi-depurar.conf"), "w") as f:
        f.write("# prueba h514\nregistro si\nuacpi_hasta nombres\ni2c_hid no\n")
    img = imagem_de_teste("", ["--uacpi", "--conf-extra", conf])
    with Maquina("h514d", "ide", imagem=img) as m:
        m.esperar_serial("sagui:/$", 180)
        m.esperar_serial("[UACPI] parado tras", 90)
        s = m.serial()
        verificar("EXCECAO" not in s and "PANICO" not in s, "arranque sin excepciones")
        verificar("[DEPURAR] /sistema/conf/acpi-depurar.conf: registro=si uacpi_hasta=nombres i2c_hid=no" in s,
                  "acpi-depurar.conf leído antes de acpi_iniciar")
        verificar("[UACPI] parado tras \"nombres\"" in s and "[I2CHID]" not in s, "uacpi_hasta nombres: se para ahí")
        time.sleep(3)
        out = m.comando("grep -c DEPURAR /home/arranque-kernel.txt", 30)
        n = [int(x) for x in re.findall(r"^\s*(\d+)\s*$", out, re.M)]
        verificar(n and n[-1] >= 3, "el registro del kernel en /home/arranque-kernel.txt con los pasos\n" + out)
        out = m.comando("ls /", 30)
        verificar("home" in out, "el sistema sigue respondiendo")


def pit():
    for smp in ([], ["--smp"]):
        conf = os.path.join(DIR, "conf-pit")
        import shutil
        shutil.rmtree(conf, ignore_errors=True)
        os.makedirs(conf, exist_ok=True)
        with open(os.path.join(conf, "acpi-depurar.conf"), "w") as f:
            f.write("# prueba h514 pit\nregistro no\npit_parado si\ni2c_hid no\n")
        img = imagem_de_teste("", ["--uacpi", "--conf-extra", conf] + smp)
        with Maquina("h514p" + ("s" if smp else ""), "ide", imagem=img) as m:
            m.esperar_serial("sagui:/$", 180)
            s = m.serial()
            verificar("EXCECAO" not in s and "PANICO" not in s, "arranque sin excepciones %s" % smp)
            verificar("(PIT parado simulado); tic de la CPU 0 por el APIC local" in s,
                      "PIT parado (simulado): el tic de la CPU 0 por el APIC local %s" % smp)
            t0 = time.time()
            out = m.comando("sleep 3; echo pit-listo", 60)
            dt = time.time() - t0
            verificar("pit-listo" in out, "sleep termina con el tic del APIC local %s" % smp)
            verificar(dt >= 2.5, "sleep 3 dura de verdad (%.1f s) %s" % (dt, smp))
            m.esperar_serial("[UACPI]", 60)
            verificar("[UACPI] el sistema no esta en modo ACPI" not in m.serial(), "uACPI arranca en modo ACPI %s" % smp)


def main():
    partes = sys.argv[1:] or ["unidad", "qemu", "depurar"]
    if "unidad" in partes:
        print("== unidad")
        unidad()
    if "qemu" in partes:
        print("== qemu")
        qemu()
    if "depurar" in partes:
        print("== depurar")
        depurar()
    if "pit" in partes:
        print("== pit")
        pit()
    print("H514 OK")


if __name__ == "__main__":
    main()
