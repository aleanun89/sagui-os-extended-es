#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H638 (D642) - SaguiGL 2.0 (OpenGL ES 2.0) por la GPU en la APU AMD Carrizo (Radeon GCN de gfx8, 1002:9874): traductor de
la RI a la ISA de GCN 3 (userland/libsgl/sgl_gcn.c), comprobador del kernel y estado del dibujo v4
(kernel/dispositivos/gcn_v4.c), driver (gpu3d_gcn_v4.inc) y su validación sin hardware (QEMU no emula ninguna Radeon).

  fuentes    sin otros alfabetos; el traductor en la libsgl (Makefile y h475); sgl2_gpu.c traduce con G3D4_FMT_GCN y tiene su
             autoprueba por escenas; el driver comprueba cada programa sobre una copia antes de copiarlo, anuncia v4
             de serie en Carrizo (o «inicio 28ffc 40»; «80» lo quita) y con la escena del arranque superada, no escribe registros por MMIO ni espera sin plazo; la
             decisión y los documentos;
  unidad     tests/gcn_v4_unidad.c en el PC (el comprobador con sus mutaciones, conversiones, disposición de las texturas,
             descriptores y los paquetes de un dibujo v4), también con ASan y UBSan;
  simulador  es20conf, es20demo, es20ext y los 44 sombreadores de glmark2 con SGL2_GCN: cada programa se traduce, pasa por el
             comprobador del kernel y se ejecuta en tests/sgl/gcn_sim.c contra la CPU; ningún «DIF»; y otra vez con piezas
             apagadas (G4V4_SEM_*): lo que las usa va por la CPU y el resto sigue igual;
  qemu       en el SaguiOS (sin Radeon): es20conf sigue sin fallos por la CPU y no hay rastro del driver de GCN.

Uso: h638_gcn_v4.py [fuentes] [unidad] [simulador] [qemu]   (sin nada: todo)
"""
import io
import os
import re
import subprocess
import sys

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
from qemu import Maquina, FalhaTeste, imagem_console, verificar  # noqa: E402
import h475_saguigl2 as h475  # noqa: E402

bs = chr(92)
ALFABETOS = "[" + bs + "u0370-" + bs + "u03ff" + bs + "u0400-" + bs + "u04ff" + bs + "u3000-" + bs + "u9fff]"
TMP = os.path.join(RAIZ, "build", "h638")
DISP = os.path.join(RAIZ, "kernel", "dispositivos")
SIM = [os.path.join(RAIZ, f) for f in ("tests/sgl/gcn_sim.c", "kernel/dispositivos/gcn_v4.c", "kernel/dispositivos/gcn_3d.c", "kernel/dispositivos/gcn_isa.c",
                                       "kernel/dispositivos/gcn_pm4.c", "kernel/dispositivos/gcn_tri.c")]
EXTRA = ["-DSGL_ES2", "-DR600_ANFITRION", "-I" + os.path.join(RAIZ, "kernel", "inc")]


def ler(caminho):
    with io.open(os.path.join(RAIZ, caminho), encoding="utf-8") as f:
        return f.read()


def fuentes():
    for f in ("userland/libsgl/sgl_gcn.c", "userland/libsgl/sgl_gcn.h", "kernel/inc/gcn_v4.h", "kernel/inc/gcn_v4d.h", "kernel/dispositivos/gcn_v4.c",
              "kernel/dispositivos/gpu3d_gcn_v4.inc", "tests/sgl/gcn_sim.c", "tests/gcn_v4_unidad.c", "tests/h638_gcn_v4.py"):
        verificar(not re.search(ALFABETOS, ler(f)), f"{f}: sin otros alfabetos")
    verificar("## D642." in ler("docs/decisoes.md"), "la decisión D642 está en docs/decisoes.md")
    verificar("D642" in ler("docs/gpus.md") and "D642" in ler("docs/gpu3d.md") and "D642" in ler("docs/saguigl2.md") and "D642" in ler("docs/terceros.md"),
              "docs: D642 en gpus.md, gpu3d.md, saguigl2.md y terceros.md")
    verificar(re.search(r"^SGL2_SOLO :=.*\bsgl_gcn\b", ler("Makefile"), re.M), "el traductor está en la libsgl de ES 2.0 (SGL2_SOLO)")
    verificar('"sgl_gcn"' in ler("tests/h475_saguigl2.py"), "y en la lista de fuentes de las pruebas del PC (h475)")
    g = ler("userland/libsgl/sgl2_gpu.c")
    verificar("G3D4_FMT_GCN" in g and "sgl_gcn_gerar" in g and "gcn_provas" in g, "sgl2_gpu.c traduce para GCN cuando el driver lo pide y hace su autoprueba por escenas")
    verificar(re.search(r"#define G3D4_FMT_GCN\s+4u", ler("kernel/inc/abi.h")), "G3D4_FMT_GCN = 4 en abi.h")
    v = ler("kernel/dispositivos/gpu3d_gcn_v4.inc")
    verificar(not re.search(r"\bwr\(|\brd\(", v), "el v4 del driver no toca registros por MMIO")
    verificar("cpu_espera" not in v and "dormir" not in v and "cli(" not in v, "ni duerme ni cierra interrupciones (D637)")
    verificar(not re.search(r"while\s*\(", v), "ni tiene bucles de espera propios (todo por terminar(), con plazo)")
    verificar("g4v4_validar(v4_cv" in v and "g4v4_validar(v4_cf" in v and v.index("g4v4_validar(v4_cf") < v.index("escrever(d, v4_cv"),
              "cada programa se comprueba (sobre una copia del kernel) antes de copiarlo a la memoria de la GPU")
    verificar("memcpy(v4_cv, vs, nvs)" in v, "la copia del kernel se hace antes de comprobar")
    verificar("DEP_COM_V4" in v and "DEP_SEM_V4" in v and "cena_bem" in v and "if (!sim) return G3D_NAO;" in v and "static bool v4_confirmada(void) { return true; }" in v,
              "v4 de serie en Carrizo (revisión de la D642), «inicio 28ffc 80» lo quita y hace falta la escena del arranque superada")
    verificar("D = *du" in v and v.count("usuario_ok") >= 3, "el dibujo se copia y sus punteros se vuelven a comprobar")
    verificar("sh_sujo = true" in v and "gcn3d_invalidar_sombras" in v, "tras escribir un programa se invalida la caché de instrucciones antes de usarlo (D638)")
    d = ler("kernel/dispositivos/gpu3d_gcn.c")
    verificar('#include "gpu3d_gcn_v4.inc"' in d and "&gcn_v4" in d, "el driver de GCN tiene v4")
    verificar("g4v4_sair(&lt, &alvo)" in d, "v1-v3 reponen su estado tras un dibujo v4")
    k = ler("kernel/dispositivos/gcn_v4.c")
    verificar("#include <" not in k and "float " not in k.replace("float sin float", ""), "gcn_v4.c: lógica pura, sin coma flotante")


def unidad():
    os.makedirs(TMP, exist_ok=True)
    fontes = [os.path.join(RAIZ, "tests", "gcn_v4_unidad.c")] + [os.path.join(DISP, x) for x in (
        "gcn_v4.c", "gcn_3d.c", "gcn_isa.c", "gcn_pm4.c", "gcn_tri.c", "gcn_sdma.c", "gcn_dma.c", "r600_dma_pacotes.c")]
    for nome, extra in (("gcn_v4_unidad", ["-O2"]), ("gcn_v4_unidad_asan", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"])):
        exe = os.path.join(TMP, nome)
        r = subprocess.run(["gcc", "-Wall", "-Wextra", "-DR600_ANFITRION", "-I" + os.path.join(RAIZ, "kernel", "inc")] + extra + ["-o", exe] + fontes + ["-lm"],
                           capture_output=True, text=True)
        verificar(r.returncode == 0 and "warning" not in r.stderr, f"{nome} compila sin avisos\n" + r.stderr[-2000:])
        r = subprocess.run([exe], capture_output=True, text=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
        m = re.search(r"gcn v4: (\d+) comprobaciones, (\d+) fallos", r.stdout)
        print("   ", m.group(0) if m else r.stdout[-800:])
        verificar(r.returncode == 0 and m and m.group(2) == "0" and int(m.group(1)) >= 400 and "runtime error" not in r.stderr,
                  f"{nome}: sin fallos" + ("" if r.returncode == 0 else ":\n" + (r.stdout + r.stderr)[-2000:]))


PROGS = (("es20conf", "tests/sgl/es20_conformidad.c", [], 40), ("es20demo", "userland/programas/es20demo.c", [], 4),
         ("es20ext", "tests/sgl/es20_ext486.c", [], 3), ("glmark2", "tests/sgl/r600_glmark2.c", [os.path.join(RAIZ, "tests/sgl/glmark2_sombreadores.txt")], 43))
# lo único que puede ir por la CPU con todo encendido
CPU_OK = ("gl_PointCoord", "texturas cubo", "demasiadas texturas", "registros")


def pasada(sem=None):
    os.makedirs(TMP, exist_ok=True)
    res = {}
    for nome, fonte, args, minimo in PROGS:
        exe = h475.compilar("h638_" + nome, os.path.join(RAIZ, fonte), h475.SGL2 + SIM + ["-lm"], EXTRA)
        out = os.path.join(TMP, nome + (".sem.txt" if sem else ".txt"))
        if os.path.exists(out):
            os.remove(out)
        env = dict(os.environ, SGL2_GCN=out, SGL2_GCN_RI="1")
        if sem:
            env["SGL2_GCN_SEM"] = sem
        r = subprocess.run([exe] + args, capture_output=True, text=True, cwd=RAIZ, timeout=1800, env=env)
        lin = [l for l in io.open(out, encoding="utf-8", errors="replace").read().splitlines() if l and not l.startswith("#")] if os.path.exists(out) else []
        res[nome] = (r, lin, minimo, out)
    return res


def simulador():
    total = 0
    for nome, (r, lin, minimo, out) in pasada().items():
        ok = sum(1 for l in lin if l.startswith("OK "))
        dif = [l for l in lin if l.startswith("DIF")]
        cpu = [l for l in lin if l.startswith("CPU")]
        desc = [l for l in lin if l.startswith("DESC")]
        total += ok
        print(f"    {nome}: {ok} programas iguales a la CPU; {len(cpu)} por la CPU, {len(desc)} sin comparar bastante, {len(dif)} distintos")
        verificar(r.returncode == 0 or nome != "glmark2", f"{nome}: el programa termina bien ({r.returncode})")
        if nome == "es20conf":
            verificar("conformidad: 156 bien, 0 mal" in r.stdout, "es20conf sigue 156/0 por la CPU")
        verificar(not dif, f"{nome}: ningún programa distinto de la CPU en el simulador ({dif[:3]}; detalle en {out})")
        verificar(all(any(k in l for k in CPU_OK) for l in cpu), f"{nome}: solo gl_PointCoord, los cubos o la falta de registros van por la CPU ({cpu[:2]})")
        verificar(len(desc) <= 2, f"{nome}: casi todos con pruebas suficientes ({desc[:2]})")
        verificar(ok >= minimo, f"{nome}: al menos {minimo} programas traducidos e iguales")
    print(f"    total: {total} programas iguales a la CPU en el simulador")
    verificar(total >= 90, "90 programas o más comprobados")
    # con todo lo que se puede apagar, apagado: nada distinto, y lo que usa esas piezas va por la CPU con su motivo
    n_cpu = n_ok = 0
    for nome, (r, lin, minimo, out) in pasada("7f").items():
        dif = [l for l in lin if l.startswith("DIF")]
        verificar(not dif, f"{nome} con las piezas apagadas: ningún programa distinto ({dif[:3]})")
        n_cpu += sum(1 for l in lin if l.startswith("CPU"))
        n_ok += sum(1 for l in lin if l.startswith("OK "))
        verificar(all("apagad" in l or any(k in l for k in CPU_OK) for l in lin if l.startswith("CPU")), f"{nome}: los que van por la CPU dicen qué pieza apagada les falta")
    print(f"    con las piezas apagadas (SGL2_GCN_SEM=7f): {n_ok} iguales, {n_cpu} por la CPU")
    verificar(n_cpu >= 10 and n_ok >= 50, "apagar piezas manda a la CPU solo los programas que las usan")


def qemu():
    with Maquina("h638", "ide", imagem=imagem_console()) as m:
        m.esperar_serial("sagui:/$", 120)
        out = m.comando("es20conf", 900)
        g = re.search(r"conformidad: (\d+) bien, (\d+) mal", out)
        verificar(g and g.group(2) == "0", "es20conf (por la CPU: QEMU no tiene Radeon) sin fallos" + ("" if g else ":\n" + out[-1500:]))
        ser = m.serial()
        verificar("[GPU3D] gcn" not in ser, "sin GCN: ni rastro del driver")
        verificar("EXCECAO" not in ser and "PANICO" not in ser, "sin excepciones")


def main():
    pedidas = sys.argv[1:] or ["fuentes", "unidad", "simulador", "qemu"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H638 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
