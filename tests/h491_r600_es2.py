#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H491 (D491) - SaguiGL 2.0 por la GPU en las Radeon R6xx/R7xx (HD 4500 del HP dv7, RV710): traductor de la RI al código
de la R600/R700 (userland/libsgl/sgl_r600.c), gpu3d v4 en el driver (kernel/dispositivos/gpu3d_r600_v4.inc) y su
validación sin hardware (QEMU no emula ninguna Radeon).

  fuentes    la D491 y su documentación (saguigl2.md, gpus.md, ROADMAP), sin otros alfabetos; el traductor en la libsgl
             (Makefile y la lista de h475); en el driver ninguna escritura por MMIO, ninguna espera sin plazo, el comprobador
             de programas antes de copiar nada a la VRAM y v4 sin anunciar salvo «inicio 28ffc 40»;
  unidad     tests/r600_v4_unidad.c en el PC (disposición de las texturas contra la cuenta de Linux, el comprobador acepta lo
             del driver y rechaza exportaciones a memoria, kcache, llamadas, saltos fuera..., formatos, estado de ES 2.0),
             también con ASan y UBSan;
  simulador  es20conf, es20demo, es20ext y los 44 sombreadores de glmark2 (tests/sgl/glmark2_sombreadores.txt) en el PC con
             SGL2_R600: cada programa se traduce para la RV710 (R7xx) y la RV610 (R6xx), pasa por el comprobador del kernel y
             se ejecuta en el simulador de tests/sgl/r600_sim.c contra el intérprete de la RI con entradas al azar; ningún
             «DIF», solo gl_PointCoord va por la CPU;
  qemu       en el SaguiOS (sin Radeon): sgl2diag corre entero (ejecuta los programas, pasa su salida al registro y hace
             el resumen) y es20conf sigue sin fallos por la CPU.

Uso: h491_r600_es2.py [fuentes] [unidad] [simulador] [qemu]   (sin nada: todo)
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
TMP = os.path.join(RAIZ, "build", "h491")
SIM = [os.path.join(RAIZ, f) for f in ("tests/sgl/r600_sim.c", "kernel/dispositivos/r600_v4_pacotes.c", "kernel/dispositivos/r600_3d_pacotes.c")]
EXTRA = ["-DSGL_ES2", "-DR600_ANFITRION", "-I" + os.path.join(RAIZ, "kernel", "inc")]


def ler(caminho):
    with io.open(os.path.join(RAIZ, caminho), encoding="utf-8") as f:
        return f.read()


def fuentes():
    for f in ("userland/libsgl/sgl_r600.c", "userland/libsgl/sgl_r600.h", "kernel/inc/r600_v4.h", "kernel/dispositivos/r600_v4_pacotes.c",
              "kernel/dispositivos/gpu3d_r600_v4.inc", "tests/sgl/r600_sim.c", "tests/sgl/r600_glmark2.c", "tests/r600_v4_unidad.c",
              "userland/programas/sgl2diag.c", "tests/h491_r600_es2.py", "docs/saguigl2.md", "docs/gpus.md"):
        verificar(not re.search(ALFABETOS, ler(f)), f"{f}: sin otros alfabetos")
    verificar("## D491." in ler("docs/decisoes.md"), "la decisión D491 está en docs/decisoes.md")
    sg = ler("docs/saguigl2.md")
    verificar("D491" in sg and "sgl_r600" in sg and "sgl2diag" in sg, "docs/saguigl2.md explica la fase 3b (D491)")
    verificar("D491" in ler("docs/gpus.md"), "docs/gpus.md dice lo de la HD 4500 con ES 2.0 (D491)")
    verificar("D491" in ler("docs/ROADMAP.md"), "docs/ROADMAP.md habla de la D491")
    mk = ler("Makefile")
    verificar(re.search(r"^SGL2_SOLO :=.*\bsgl_r600\b", mk, re.M), "el traductor está en la libsgl de ES 2.0 (SGL2_SOLO)")
    verificar('"sgl_r600"' in ler("tests/h475_saguigl2.py"), "y en la lista de fuentes de las pruebas del PC (h475)")
    g = ler("userland/libsgl/sgl2_gpu.c")
    verificar("G3D4_FMT_R600" in g and "sgl_r600_gerar" in g, "sgl2_gpu.c traduce a R600 cuando el driver lo pide")
    verificar("G3D4_FMT_R600" in ler("kernel/inc/abi.h"), "abi.h: el formato de los programas v4 (gpu3d_v4_caps_t.formato)")
    v = ler("kernel/dispositivos/gpu3d_r600_v4.inc")
    verificar(not re.search(r"\bwr\(", v), "el v4 del driver no escribe registros por MMIO (todo por la cola del CP)")
    verificar(not re.search(r"while\s*\(\s*rd\(", v), "ni espera leyendo registros sin plazo (usa r3_esperar/r3_ocioso)")
    verificar("r6v4_validar(cv" in v and "r6v4_validar(cf" in v and v.index("r6v4_validar(cv") < v.index("r3_escrever(p->mc_fs"),
              "cada programa se comprueba (sobre una copia del kernel) antes de copiarlo a la VRAM")
    verificar("R3D_COM_V4" in v and "v4_confirmadas" in v and "if (!sim) return G3D_NAO;" in v, "v4 solo se anuncia con «inicio 28ffc 40» o en una tarjeta confirmada")
    verificar("usuario_ok" in v and "D = *du" in v, "el dibujo se copia y sus punteros se vuelven a comprobar")
    p = ler("kernel/dispositivos/r600_v4_pacotes.c")
    verificar("V_CF_EXPORT" in p and "exportacion" in p and "kcache" in p, "el comprobador de programas: exportaciones y kcache")
    r6 = ler("kernel/dispositivos/gpu3d_r600.c")
    verificar('#include "gpu3d_r600_v4.inc"' in r6 and "&r3_v4" in r6, "el driver de las R6xx/R7xx tiene v4")
    verificar(r6.count("if (modo_sh == 4) r6v4_sair(&l)") >= 3, "v1, v2, v3 y la presentación deshacen el estado de v4")


def unidad():
    os.makedirs(TMP, exist_ok=True)
    fontes = ["tests/r600_v4_unidad.c", "kernel/dispositivos/r600_v4_pacotes.c", "kernel/dispositivos/r600_3d_pacotes.c"]
    for nome, extra in (("r600_v4_unidad", ["-O2"]), ("r600_v4_unidad_asan", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"])):
        exe = os.path.join(TMP, nome)
        subprocess.run(["gcc", "-Wall", "-DR600_ANFITRION", "-I" + os.path.join(RAIZ, "kernel", "inc")] + extra + ["-o", exe] +
                       [os.path.join(RAIZ, f) for f in fontes] + ["-lm"], check=True)
        r = subprocess.run([exe], capture_output=True, text=True, env=dict(os.environ, ASAN_OPTIONS="detect_leaks=0"))
        m = re.search(r"r600 v4: (\d+) comprobaciones, (\d+) fallos", r.stdout)
        print("   ", m.group(0) if m else r.stdout[-800:])
        verificar(r.returncode == 0 and m and m.group(2) == "0" and int(m.group(1)) > 20000 and "runtime error" not in r.stderr,
                  f"{nome}: sin fallos" + ("" if r.returncode == 0 else ":\n" + (r.stdout + r.stderr)[-2000:]))


def resultados(fichero):
    lin = [l for l in io.open(fichero, encoding="utf-8").read().splitlines() if l and not l.startswith("#")]
    return lin


def simulador():
    os.makedirs(TMP, exist_ok=True)
    total = {"rv710": 0, "rv610": 0}
    progs = (("es20conf", "tests/sgl/es20_conformidad.c", [], 40), ("es20demo", "userland/programas/es20demo.c", [], 4),
             ("es20ext", "tests/sgl/es20_ext486.c", [], 3), ("glmark2", "tests/sgl/r600_glmark2.c", [os.path.join(RAIZ, "tests/sgl/glmark2_sombreadores.txt")], 44))
    for nome, fonte, args, minimo in progs:
        exe = h475.compilar("h491_" + nome, os.path.join(RAIZ, fonte), h475.SGL2 + SIM + ["-lm"], EXTRA)
        out = os.path.join(TMP, nome + ".txt")
        if os.path.exists(out):
            os.remove(out)
        r = subprocess.run([exe] + args, capture_output=True, text=True, cwd=RAIZ, timeout=1800,
                           env=dict(os.environ, SGL2_R600=out, SGL2_R600_RI="1"))
        lin = resultados(out) if os.path.exists(out) else []
        ok = {g: sum(1 for l in lin if l.startswith("OK " + g)) for g in total}
        dif = [l for l in lin if l.startswith("DIF")]
        cpu = [l for l in lin if l.startswith("CPU")]
        desc = [l for l in lin if l.startswith("DESC")]
        for g in total:
            total[g] += ok[g]
        print(f"    {nome}: {ok['rv710']} programas bien en la RV710 y {ok['rv610']} en la RV610; {len(cpu)} por la CPU, "
              f"{len(desc)} sin comparar bastante, {len(dif)} distintos")
        verificar(r.returncode == 0 or nome != "glmark2", f"{nome}: el programa termina bien ({r.returncode})")
        verificar(not dif, f"{nome}: ningún programa distinto de la CPU en el simulador ({dif[:3]}; detalle en {out})")
        verificar(all("gl_PointCoord" in l for l in cpu), f"{nome}: solo gl_PointCoord va por la CPU ({cpu[:2]})")
        verificar(len(desc) <= 2, f"{nome}: casi todos con pruebas suficientes ({desc[:2]})")
        verificar(ok["rv710"] >= minimo and ok["rv610"] >= minimo, f"{nome}: al menos {minimo} programas traducidos y bien en las dos generaciones")
    print(f"    total: {total['rv710']} programas (RV710) y {total['rv610']} (RV610) iguales a la CPU en el simulador")
    verificar(total["rv710"] >= 90, "más de 90 programas comprobados")


def qemu():
    with Maquina("h491", "ide", imagem=imagem_console()) as m:
        m.esperar_serial("sagui:/$", 120)
        out = m.comando("sgl2diag", 900)
        verificar("== resumen" in out and "fin: dmesg" in out, "sgl2diag llega al final" + ("" if "== resumen" in out else ":\n" + out[-2000:]))
        verificar(re.search(r"paso \d+: /bin/es20conf", out) and re.search(r"paso \d+: /apps/bin/es20demo -d 4", out) and "gpu3d probar --detalle" in out,
                  "sgl2diag ejecuta es20conf, es20demo -d 1..4, -m y gpu3d probar")
        g = re.search(r"conformidad: (\d+) bien, (\d+) mal", out)
        verificar(g and g.group(2) == "0", "es20conf (por la CPU: QEMU no tiene Radeon) sin fallos dentro de sgl2diag")
        ser = m.serial()
        verificar("sgl2diag: == paso" in ser and "sgl2diag resumen:" in ser, "las líneas de sgl2diag van al registro del sistema")
        verificar("EXCECAO" not in ser and "PANICO" not in ser, "sin excepciones")


def main():
    pedidas = sys.argv[1:] or ["fuentes", "unidad", "simulador", "qemu"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H491 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
