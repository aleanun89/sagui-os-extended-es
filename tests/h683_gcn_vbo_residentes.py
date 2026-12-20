#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H683 (D685) - búferes de vértices residentes en la GPU de GCN (APU AMD Carrizo, gpu3d v4): glBufferData y glBufferSubData
suben los datos una vez a la memoria robada (zona 3) y cada dibujo solo manda una tabla de descriptores de atributos (V#) en el
anillo (G4V4_F_ATAB). QEMU no emula ninguna Radeon: se comprueba en el PC (comprobador, huecos libres, simulador).

  fuentes    sin otros alfabetos; el driver tiene .bufer, la reserva de la zona 3, los zombis y DEP_SEM_BUF; el comprobador
             del kernel exige el prólogo de la tabla; el traductor lo emite salvo con G4V4_SEM_ATAB; la libsgl tiene la
             escena «buferes residentes» en su autoprueba y la vuelta sin la tabla; la decisión y los documentos;
  unidad     tests/gcn_v4_unidad.c (el de H638): descriptores de atributos con su alineación, tabla en el dibujo y la lista
             de huecos libres contra un mapa de bytes (20000 operaciones al azar), también con ASan y UBSan;
  simulador  es20conf, es20demo, es20ext y glmark2 en tests/sgl/gcn_sim.c: con la tabla, todos los programas leen sus
             atributos por ella (V# en una memoria simulada con 6 disposiciones de búfer) e iguales a la CPU; con
             SGL2_GCN_SEM=80 (sin la tabla), lo de antes, igual de bien.

Uso: h683_gcn_vbo_residentes.py [fuentes] [unidad] [simulador]   (sin nada: todo)
"""
import io
import os
import re
import sys

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
from qemu import FalhaTeste, verificar  # noqa: E402
import h638_gcn_v4 as h638  # noqa: E402

bs = chr(92)
ALFABETOS = "[" + bs + "u0370-" + bs + "u03ff" + bs + "u0400-" + bs + "u04ff" + bs + "u3000-" + bs + "u9fff]"


def ler(caminho):
    with io.open(os.path.join(RAIZ, caminho), encoding="utf-8") as f:
        return f.read()


def fuentes():
    for f in ("kernel/inc/gcn_v4.h", "kernel/inc/gcn_v4d.h", "kernel/dispositivos/gcn_v4.c", "kernel/dispositivos/gpu3d_gcn_v4.inc",
              "userland/libsgl/sgl_gcn.c", "userland/libsgl/sgl2_gpu.c", "tests/sgl/gcn_sim.c", "tests/gcn_v4_unidad.c",
              "tests/h683_gcn_vbo_residentes.py"):
        verificar(not re.search(ALFABETOS, ler(f)), f"{f}: sin otros alfabetos")
    verificar("## D685." in ler("docs/decisoes.md"), "la decisión D685 está en docs/decisoes.md")
    verificar(all("D685" in ler(d) for d in ("docs/gpus.md", "docs/gpu3d.md", "docs/saguigl2.md", "ayudame.md")),
              "docs: D685 en gpus.md, gpu3d.md, saguigl2.md y ayudame.md")
    h = ler("kernel/inc/gcn_v4.h")
    verificar(re.search(r"#define G4V4_F_ATAB\s+0x10u", h) and re.search(r"#define G4V4_SEM_ATAB\s+0x80u", h) and "G4V4_S_ATR" in h,
              "gcn_v4.h: la marca de la tabla de atributos, su pieza apagable (80) y los SGPR de sus descriptores")
    k = ler("kernel/dispositivos/gcn_v4.c")
    verificar("g4v4_vdesc_atrib" in k and "g4v4_livres_tomar" in k and "g4v4_livres_por" in k, "gcn_v4.c: descriptores de atributos y lista de huecos libres")
    verificar("(al - 1u)" in k, "el descriptor exige la alineación del formato (buffer_load_format)")
    verificar("G4V4_F_ATAB" in k and "s_load_dwordx4" in k, "el comprobador conoce el prólogo de la tabla")
    v = ler("kernel/dispositivos/gpu3d_gcn_v4.inc")
    verificar(".bufer = v4_bufer" in v, "el driver v4 de GCN tiene la operación de búferes")
    verificar("DEP_SEM_BUF" in v and "V4_BUF_RESERVA" in v and "V4_BUF_ZUMBIS" in v and "ger_uso" in v,
              "búferes en la zona 3 con reserva, zombis (no se reusa lo que la GPU aún lee) y «inicio ... 8000» los apaga")
    verificar("x_bytes >= V4_BUF_TROZO + V4_BUF_RESERVA" in v, "solo con memoria robada de sobra")
    verificar("v4_nzumbis < V4_BUF_ZUMBIS && v4_buf_alocar(b, g->tam)" in v,
              "revisión: renombrar solo con sitio en la lista de zombis (si no, se espera a la GPU y no se pierde el hueco viejo)")
    verificar(not re.search(r"\bwr\(|\brd\(", v) and not re.search(r"while\s*\(", v), "sin registros por MMIO ni bucles de espera propios")
    verificar("v4_buf_mc" in v and "g4v4_atrib_bytes" in v, "cada atributo de un búfer se comprueba contra su tamaño antes de dibujar")
    g = ler("userland/libsgl/sgl2_gpu.c")
    verificar("ap_buferes" in g and '"buferes residentes"' in g, "la autoprueba de la libsgl tiene la escena de los búferes residentes")
    verificar("G4V4_SEM_ATAB" in g and "G.caps.bits &= ~G3D4_C_BUFERES" in g, "si no cuadra, vuelve sin la tabla y sin búferes (como antes)")
    verificar("G4V4_SEM_ATAB" in ler("userland/libsgl/sgl_gcn.c"), "el traductor emite el prólogo salvo con G4V4_SEM_ATAB")
    verificar("G4V4_F_ATAB" in ler("tests/sgl/gcn_sim.c"), "el simulador lee los atributos por la tabla")
    verificar("bufer" in ler("kernel/gui/gpu3d.c"), "la capa gpu3d exige la operación de búferes al driver v4")


def unidad():
    h638.unidad()


def simulador():
    con = sin = 0
    for nome, (r, lin, minimo, out) in h638.pasada().items():
        oks = [l for l in lin if l.startswith("OK ")]
        dif = [l for l in lin if l.startswith("DIF")]
        verificar(not dif, f"{nome}: ningún programa distinto ({dif[:2]})")
        sem_tab = [l for l in oks if "por la tabla de atributos" not in l]
        verificar(not sem_tab, f"{nome}: todos los programas leen sus atributos por la tabla ({sem_tab[:1]})")
        con += len(oks)
    print(f"    con la tabla de atributos: {con} programas iguales a la CPU")
    verificar(con >= 90, "90 programas o más por la tabla")
    for nome, (r, lin, minimo, out) in h638.pasada("80").items():
        oks = [l for l in lin if l.startswith("OK ")]
        dif = [l for l in lin if l.startswith("DIF")]
        verificar(not dif, f"{nome} sin la tabla (SGL2_GCN_SEM=80): ningún programa distinto ({dif[:2]})")
        verificar(not [l for l in oks if "por la tabla" in l], f"{nome}: sin la tabla nadie la usa")
        if nome == "es20conf":
            verificar("conformidad: 156 bien, 0 mal" in r.stdout, "es20conf sigue 156/0 sin la tabla")
        sin += len(oks)
    print(f"    sin la tabla (como antes de la D685): {sin} programas iguales a la CPU")
    verificar(sin >= 90, "y sin ella, los mismos de antes")


def main():
    pedidas = sys.argv[1:] or ["fuentes", "unidad", "simulador"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H683 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
