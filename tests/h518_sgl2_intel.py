#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H518 (D518) - SaguiGL 2.0 por las EU de Intel Gen9 y Gen12: traductor de la RI a la ISA de las EU
(userland/libsgl/sgl_intel.c), comprobador del kernel y dibujo v4 (kernel/dispositivos/intel9_3d_pacotes.c,
gpu3d_intel9_v4.inc) y su validación sin hardware (QEMU no emula ninguna GPU de Intel).

  fuentes    sin otros alfabetos; el traductor en la libsgl (Makefile y h475); sgl2_gpu.c traduce con G3D4_FMT_INTEL; el driver
             comprueba cada programa sobre una copia antes de copiarlo, solo anuncia v4 con «inicio fff0 1000000» y no espera sin
             plazo; sgl2diag sabe --intel;
  unidad     tests/intel_v4_unidad.c en el PC (comprobador, una tanda con dibujos v4 en Gen9 y Gen12, conversiones), con ASan y UBSan;
  simulador  es20conf, es20demo, es20ext y los 44 sombreadores de glmark2 con SGL2_INTEL: cada programa se traduce para Gen9 y
             Gen12, pasa por el comprobador del kernel y se ejecuta en tests/sgl/intel_sim.c contra la CPU; ningún «DIF»;
  qemu       en el SaguiOS (sin Intel): sgl2diag --intel corre entero y es20conf sigue sin fallos por la CPU.

Uso: h518_sgl2_intel.py [fuentes] [unidad] [simulador] [qemu]   (sin nada: todo)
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
TMP = os.path.join(RAIZ, "build", "h518")
SIM = [os.path.join(RAIZ, f) for f in ("tests/sgl/intel_sim.c", "kernel/dispositivos/intel9_3d_pacotes.c")]
EXTRA = ["-DSGL_ES2", "-DINTEL9_ANFITRION", "-I" + os.path.join(RAIZ, "kernel", "inc")]


def ler(caminho):
    with io.open(os.path.join(RAIZ, caminho), encoding="utf-8") as f:
        return f.read()


def fuentes():
    for f in ("userland/libsgl/sgl_intel.c", "userland/libsgl/sgl_intel.h", "kernel/inc/intel_v4.h", "kernel/dispositivos/gpu3d_intel9_v4.inc",
              "tests/sgl/intel_sim.c", "tests/intel_v4_unidad.c", "userland/programas/sgl2diag.c", "tests/h518_sgl2_intel.py"):
        verificar(not re.search(ALFABETOS, ler(f)), f"{f}: sin otros alfabetos")
    verificar("## D518." in ler("docs/decisoes.md"), "la decisión D518 está en docs/decisoes.md")
    verificar(re.search(r"^SGL2_SOLO :=.*\bsgl_intel\b", ler("Makefile"), re.M), "el traductor está en la libsgl de ES 2.0 (SGL2_SOLO)")
    verificar('"sgl_intel"' in ler("tests/h475_saguigl2.py"), "y en la lista de fuentes de las pruebas del PC (h475)")
    g = ler("userland/libsgl/sgl2_gpu.c")
    verificar("G3D4_FMT_INTEL" in g and "sgl_intel_gerar" in g, "sgl2_gpu.c traduce para Intel cuando el driver lo pide")
    v = ler("kernel/dispositivos/gpu3d_intel9_v4.inc")
    verificar(not re.search(r"\bwr\(", v), "el v4 del driver no escribe registros por MMIO")
    verificar(not re.search(r"while\s*\(\s*rd\(", v), "ni espera leyendo registros sin plazo")
    verificar("i4v4_validar(cv" in v and "i4v4_validar(cf" in v and v.index("i4v4_validar(cf") < v.index("memcpy(d, cv"),
              "cada programa se comprueba (sobre una copia del kernel) antes de copiarlo a la memoria de la GPU")
    verificar("FL_COM_V4" in v and "if (!sim) return G3D_NAO;" in v, "v4 solo se anuncia con «inicio fff0 1000000»")
    verificar("D = *du" in v and "usuario_ok" in v, "el dibujo se copia y sus punteros se vuelven a comprobar")
    i9 = ler("kernel/dispositivos/gpu3d_intel9.c")
    verificar('#include "gpu3d_intel9_v4.inc"' in i9 and "&i9_v4" in i9, "el driver de Intel Gen9-12 tiene v4")
    verificar("--intel" in ler("userland/programas/sgl2diag.c") and "inicio fff0 " in ler("userland/programas/sgl2diag.c"), "sgl2diag --intel")


def unidad():
    os.makedirs(TMP, exist_ok=True)
    fontes = ["tests/intel_v4_unidad.c", "kernel/dispositivos/intel9_3d_pacotes.c"]
    for nome, extra in (("intel_v4_unidad", ["-O2"]), ("intel_v4_unidad_asan", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"])):
        exe = os.path.join(TMP, nome)
        subprocess.run(["gcc", "-Wall", "-DINTEL9_ANFITRION", "-I" + os.path.join(RAIZ, "kernel", "inc")] + extra + ["-o", exe] +
                       [os.path.join(RAIZ, f) for f in fontes], check=True)
        r = subprocess.run([exe], capture_output=True, text=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
        m = re.search(r"intel v4: (\d+) comprobaciones, (\d+) fallos", r.stdout)
        print("   ", m.group(0) if m else r.stdout[-800:])
        verificar(r.returncode == 0 and m and m.group(2) == "0" and int(m.group(1)) >= 80 and "runtime error" not in r.stderr,
                  f"{nome}: sin fallos" + ("" if r.returncode == 0 else ":\n" + (r.stdout + r.stderr)[-2000:]))


def simulador():
    os.makedirs(TMP, exist_ok=True)
    total = {"gen9": 0, "gen12": 0}
    progs = (("es20conf", "tests/sgl/es20_conformidad.c", [], 41), ("es20demo", "userland/programas/es20demo.c", [], 4),
             ("es20ext", "tests/sgl/es20_ext486.c", [], 3), ("glmark2", "tests/sgl/r600_glmark2.c", [os.path.join(RAIZ, "tests/sgl/glmark2_sombreadores.txt")], 43))
    for nome, fonte, args, minimo in progs:
        exe = h475.compilar("h518_" + nome, os.path.join(RAIZ, fonte), h475.SGL2 + SIM + ["-lm"], EXTRA)
        out = os.path.join(TMP, nome + ".txt")
        if os.path.exists(out):
            os.remove(out)
        r = subprocess.run([exe] + args, capture_output=True, text=True, cwd=RAIZ, timeout=1800,
                           env=dict(os.environ, SGL2_INTEL=out, SGL2_INTEL_RI="1"))
        lin = [l for l in io.open(out, encoding="utf-8").read().splitlines() if l and not l.startswith("#")] if os.path.exists(out) else []
        ok = {g: sum(1 for l in lin if l.startswith("OK " + g + " ")) for g in total}
        dif = [l for l in lin if l.startswith("DIF")]
        cpu = [l for l in lin if l.startswith("CPU")]
        desc = [l for l in lin if l.startswith("DESC")]
        for g in total:
            total[g] += ok[g]
        print(f"    {nome}: {ok['gen9']} programas bien en Gen9 y {ok['gen12']} en Gen12; {len(cpu)} por la CPU, "
              f"{len(desc)} sin comparar bastante, {len(dif)} distintos")
        verificar(r.returncode == 0 or nome != "glmark2", f"{nome}: el programa termina bien ({r.returncode})")
        if nome == "es20conf":
            verificar("conformidad: 156 bien, 0 mal" in r.stdout, "es20conf sigue 156/0 por la CPU")
        verificar(not dif, f"{nome}: ningún programa distinto de la CPU en el simulador ({dif[:3]}; detalle en {out})")
        verificar(all("gl_PointCoord" in l or "registros" in l for l in cpu), f"{nome}: solo gl_PointCoord o falta de registros va por la CPU ({cpu[:2]})")
        verificar(len(desc) <= 2, f"{nome}: casi todos con pruebas suficientes ({desc[:2]})")
        verificar(ok["gen9"] >= minimo and ok["gen12"] >= minimo, f"{nome}: al menos {minimo} programas traducidos y bien en las dos generaciones")
    print(f"    total: {total['gen9']} programas (Gen9) y {total['gen12']} (Gen12) iguales a la CPU en el simulador")
    verificar(total["gen9"] >= 90 and total["gen12"] >= 90, "90 programas o más comprobados en cada generación")


def qemu():
    with Maquina("h518", "ide", imagem=imagem_console()) as m:
        m.esperar_serial("sagui:/$", 120)
        out = m.comando("sgl2diag --intel", 900)
        verificar("== resumen" in out and "fin: dmesg" in out, "sgl2diag --intel llega al final" + ("" if "== resumen" in out else ":\n" + out[-2000:]))
        verificar("gpu3d-intel9.conf" in out, "sgl2diag --intel pide v4 en el fichero del driver de Intel")
        g = re.search(r"conformidad: (\d+) bien, (\d+) mal", out)
        verificar(g and g.group(2) == "0", "es20conf (por la CPU: QEMU no tiene Intel) sin fallos dentro de sgl2diag")
        ser = m.serial()
        verificar("EXCECAO" not in ser and "PANICO" not in ser, "sin excepciones")


def main():
    pedidas = sys.argv[1:] or ["fuentes", "unidad", "simulador", "qemu"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H518 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
