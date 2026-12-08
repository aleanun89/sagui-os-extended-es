#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H632 (D636) - Administrador de tareas: la frecuencia de cada núcleo también en AMD (Carrizo, 15h).

Las cajas de cada núcleo lógico (pestaña Rendimiento > CPU, y «tareas -t») usaban solo el estado P y su frecuencia
nominal. En el HP 745 G3 (AMD A8-8600B) el kernel sabe más: el boost llega a 3000 MHz por encima de P0 (1600) y la
frecuencia efectiva por CPU (APERF/MPERF, D613) es la que importa. Ahora el texto usa la efectiva y añade «turbo».

En el anfitrión (tareas_freq.h con gcc -DSAGUI_HOST), con los datos reales de `infopc -t` del HP:
  - P0 1600 con efectiva 2607 -> «P0 2607 MHz turbo»; P2 1200 con efectiva 2709 -> «P2 2709 MHz turbo»;
  - Intel/simulado sin efectiva: «P3 2400 MHz» como siempre; efectiva dentro del 5 % de la nominal: sin «turbo»;
  - estado P ilegible (AMD sin driver por CPU) con efectiva: «2498 MHz turbo»; sin nada: vacío; tope de texto corto.
En QEMU (driver simulado, --smp 4): «tareas -t» da «P0 2100 MHz» en cada CPU (sin turbo: efectiva = nominal).
"""
import os
import re
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, RAIZ, SAIDA  # noqa: E402

HARNESS = r"""
#include "tareas_freq.h"
#define T(rot, nome, khz, real, nom, max) do { char b[64]; tareas_freq_texto(nome, khz, real, nom, b, max); printf("%s=%s\n", rot, b); } while (0)
int main(void) {
    T("carrizo_p0", "P0", 1600000, 2607000, 1600000, 64);
    T("carrizo_p2", "P2", 1200000, 2709000, 1600000, 64);
    T("carrizo_p2_baja", "P2", 1200000, 1199000, 1600000, 64);
    T("intel", "P3", 2400000, 0, 2400000, 64);
    T("sim", "P0", 2100000, 2100000, 2100000, 64);
    T("cinco", "P0", 2100000, 2200000, 2100000, 64);      /* +4,7 %: sin turbo */
    T("seis", "P0", 2100000, 2230000, 2100000, 64);       /* +6,2 %: turbo */
    T("sin_estado", NULL, 0, 2498000, 1597000, 64);
    T("nada", NULL, 0, 0, 0, 64);
    T("solo_estado", "P1", 0, 0, 0, 64);
    T("sin_nominal", "P0", 1600000, 3000000, 0, 64);
    T("corto", "P0", 1600000, 2607000, 1600000, 8);
    return 0;
}
"""

ESPERADO = {
    "carrizo_p0": "P0 2607 MHz turbo", "carrizo_p2": "P2 2709 MHz turbo", "carrizo_p2_baja": "P2 1199 MHz",
    "intel": "P3 2400 MHz", "sim": "P0 2100 MHz", "cinco": "P0 2200 MHz", "seis": "P0 2230 MHz turbo",
    "sin_estado": "2498 MHz turbo", "nada": "", "solo_estado": "P1", "sin_nominal": "P0 3000 MHz", "corto": "P0 2607",
}


def logica_no_anfitriao():
    d = tempfile.mkdtemp(dir=SAIDA, prefix="h632-")
    c, exe = os.path.join(d, "harness.c"), os.path.join(d, "harness")
    with open(c, "w") as f:
        f.write('#include <stdio.h>\n' + HARNESS)
    r = subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-DSAGUI_HOST", "-I", os.path.join(RAIZ, "userland", "programas"),
                        "-o", exe, c], capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, f"compila en el anfitrión {r.stderr[:400]}")
    saida = subprocess.run([exe], capture_output=True, text=True, check=True).stdout
    obtido = dict(l.split("=", 1) for l in saida.strip("\n").split("\n"))
    erros = [f"{k}: {obtido.get(k)!r} != {v!r}" for k, v in ESPERADO.items() if obtido.get(k) != v]
    verificar(not erros, f"texto de frecuencia por núcleo: efectiva, turbo, Intel, sin estado, tope ({len(ESPERADO)} casos) {erros}")


def em_qemu():
    img = imagem_de_teste("", ["--vesa", "--console", "--frecuencia-simulada", "--smp"])
    with Maquina("h632", "ide", imagem=img, nucleos=4) as m:
        m.esperar_serial("sagui:/$", 180)
        time.sleep(1)
        antes = len(m.serial())
        m.comando("tareas -t", 30)
        fim = time.time() + 30
        while time.time() < fim and not re.search(r"\(tareas\) terminou", m.serial()[antes:]):
            time.sleep(0.3)
        out = m.serial()[antes:].replace("\r", "").replace("\x1b[K", "")
        for k in range(4):
            verificar(re.search(rf"CPU {k}: \d+,\d %  \w+  \(n\S+cleo \d+, hilo \d+\)  P0 2100 MHz\n", out),
                      f"tareas -t: CPU {k} en «P0 2100 MHz» (efectiva = nominal: sin «turbo»)")


def main():
    logica_no_anfitriao()
    em_qemu()
    return 0


if __name__ == "__main__":
    sys.exit(main())
