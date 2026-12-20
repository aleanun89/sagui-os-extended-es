#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H490 (D490) - SaguiGL 2.0, fase 3a: OpenGL ES 2.0 por la GPU en las Radeon R5xx (la X1400 del Amilo), sin la tarjeta.

  fuentes    lo que tiene que estar: la RI aplanada, el traductor RI -> R500, el formato G3D4_FMT_R500 en abi.h, gpu3d v4 en el
             driver de la R5xx (sin esperas sin plazo), la autoprueba escena a escena de la libsgl, D490 en decisoes.md,
             docs/saguigl2.md, docs/gpus.md y el ROADMAP;
  traduccion en el PC: los sombreadores de es20conf, es20demo y es20ext (y los de glmark2 si están en build/h490, de la parte
             «glmark2») se traducen a la R500 sin errores (solo van por la CPU gl_PointCoord, gl_FrontFacing, las texturas en
             vértices y lo que no cabe en las 512 instrucciones de fragmentos del RV515) y el simulador de la R500 (tests/sgl/r500_sim.h) da lo mismo que el intérprete de la CPU: en fp32 sin
             ningún píxel de más de 2/255; con fp24 aproximado, se informa (y como mucho un 2 % de píxeles distintos);
  unidad     en el PC: tests/r500_v4_unidad.c (el comprobador de programas del kernel acepta todo el corpus traducido y rechaza las
             mutaciones; disposición de texturas, montón, estado, tiras y abanicos);
  falso      en el PC: es20conf, es20ext y es20demo con una R500 de mentira (tests/sgl/r500_falso.c: el simulador más un
             rasterizador sencillo enchufados en sgl2_gpu.c) pasan por todo el camino de la libsgl de la R500 (traducción en el
             primer dibujo, variantes, constantes, limpiezas, autoprueba escena a escena): la conformidad 156/0 y 106/0, las
             escenas como la CPU salvo bordes, la autoprueba BIEN en las once escenas (D678: con la NPOT repetida y el control de flujo partido en condiciones y discard), también con ASan/UBSan; y con una
             «tarjeta» de otras convenciones (seno en radianes, derivada vertical al revés) la autoprueba las encuentra;
  glmark2    en QEMU (KVM, sin GPU): las 33 escenas de glmark2 con SGL2_FONTES, el corpus se trae al PC y se traduce y simula
             como arriba (se omite si glmark2 no está construido);
  qemu       en QEMU sin Radeon: es20conf sigue sin fallos (la GPU no está: todo por la CPU) y es20demo --informe dice que no hay
             gpu3d v4, sin excepciones.

Uso: h490_saguigl2_r500.py [fuentes] [traduccion] [unidad] [falso] [glmark2] [qemu]   (sin nada: todo)
"""
import io
import os
import re
import subprocess
import sys
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
from qemu import Maquina, FalhaTeste, imagem_de_teste, verificar, APPS_RAIZ  # noqa: E402
import h475_saguigl2 as h475  # noqa: E402

DIR = os.path.join(RAIZ, "build", "h490")
LIB = os.path.join(RAIZ, "userland", "libsgl")
CORPUS = os.path.join(DIR, "corpus.txt")
CORPUS_GM = os.path.join(DIR, "glmark2-corpus.txt")
bs = chr(92)
ALFABETOS = "[" + bs + "u0370-" + bs + "u03ff" + bs + "u0400-" + bs + "u04ff" + bs + "u3000-" + bs + "u9fff]"   # griego, cirílico, CJK
# lo que va por la CPU a propósito: lo que la R500 no tiene o no cabe en el RV515 (512 instrucciones de fragmentos)
PERMITIDOS = ("gl_PointCoord", "gl_FrontFacing", "texturas en el sombreador de vertices", "no cabe")


def ler(caminho):
    with io.open(os.path.join(RAIZ, caminho), encoding="utf-8") as f:
        return f.read()


def fuentes():
    nuevos = ("userland/libsgl/sgl_ri_plano.c", "userland/libsgl/sgl_ri_plano.h", "userland/libsgl/sgl_r500.c", "userland/libsgl/sgl_r500.h",
              "tests/sgl/r500_sim.h", "tests/sgl/es20_r500.c", "tests/h490_saguigl2_r500.py")
    for f in nuevos + ("kernel/dispositivos/r500_v4.h", "tests/r500_v4_unidad.c"):
        t = ler(f)
        verificar("SPDX-License-Identifier:" in t, f"{f}: licencia")
        verificar(not re.search(ALFABETOS, t), f"{f}: sin otros alfabetos")
    abi = ler("kernel/inc/abi.h")
    for n in ("G3D4_FMT_R500", "gpu3d_r5_prog_t", "G3D4_R5_MAGIA_VS", "G3D4_R5_MAGIA_FS", "unsigned int formato;"):
        verificar(n in abi, f"abi.h: {n}")
    d = ler("kernel/dispositivos/gpu3d_r500.c")
    for n in ("&r5_v4", "r5v4_validar_vs", "r5v4_validar_fs", "static int r5v4_desenhar(", "static int r5v4_limpar(", "static int r5v4_ler(",
              "v4_sair(&f)", "R5D_SEM_V4"):
        verificar(n in d, f"gpu3d_r500.c: {n}")
    v4 = d[d.index("gpu3d v4 (D490)"):]
    verificar("while (1)" not in v4 and "for (;;)" not in v4, "gpu3d_r500.c (v4): ninguna espera sin plazo")
    verificar("wr(" not in v4.split("const gpu3d_driver_t gpu3d_r500")[0], "gpu3d_r500.c (v4): nada escrito por MMIO, todo por la cola del CP")
    g = ler("userland/libsgl/sgl2_gpu.c")
    for n in ("G3D4_FMT_R500", "sgl_r5_traduzir", "r5_provas", "sgl2_gpu_informe", "R5S_MIP"):
        verificar(n in g, f"sgl2_gpu.c: {n}")
    verificar("## D490." in ler("docs/decisoes.md"), "la decisión D490 está en docs/decisoes.md")
    verificar("D490" in ler("docs/saguigl2.md") and "R500" in ler("docs/saguigl2.md"), "docs/saguigl2.md habla de la fase 3a")
    verificar("D490" in ler("docs/gpus.md"), "docs/gpus.md habla de D490")
    verificar("D490" in ler("docs/ROADMAP.md"), "docs/ROADMAP.md habla de D490")
    verificar("es20demo --informe" in ler("docs/saguigl2.md"), "docs/saguigl2.md dice qué ejecutar en el Amilo")


def construir():
    os.makedirs(DIR, exist_ok=True)
    fl = ["-O1", "-g", "-msse2", "-mfpmath=sse", "-ffp-contract=off", "-fno-math-errno", "-w", "-DSGL_ANFITRIAO", "-DSGL_ES2",
          "-I" + os.path.join(RAIZ, "userland", "inc"), "-I" + LIB]
    exe = os.path.join(DIR, "es20_r500")
    subprocess.run(["gcc"] + fl + ["-o", exe, os.path.join(RAIZ, "tests/sgl/es20_r500.c")] +
                   [os.path.join(LIB, f + ".c") for f in ("sgl_glsl", "sgl_ri", "sgl_ri_cpu", "sgl_ri_plano", "sgl_r500")] + ["-lm"], check=True)
    return exe


def corpus_pc():
    """Las fuentes de todos los programas que enlazan es20conf, es20demo y es20ext en el PC."""
    if os.path.exists(CORPUS):
        os.remove(CORPUS)
    env = dict(os.environ, SGL2_FONTES=CORPUS)
    for nome, fonte, args in (("es20conf", "tests/sgl/es20_conformidad.c", [[]]), ("es20ext", "tests/sgl/es20_ext486.c", [[]]),
                              ("es20demo", "userland/programas/es20demo.c", [["-c", str(n)] for n in range(1, 5)])):
        exe = h475.compilar("h490_" + nome, os.path.join(RAIZ, fonte), h475.SGL2, ["-DSGL_ES2"])
        for a in args:
            subprocess.run([exe] + a, capture_output=True, text=True, env=env, check=False)
    n = io.open(CORPUS, encoding="utf-8", errors="replace").read().count("; VS\n")
    verificar(n >= 50, f"corpus de es20conf, es20demo y es20ext: {n} programas enlazados")
    return CORPUS


def resumen(out):
    r = re.search(r"r500: (\d+) programas, (\d+) traducidos, (\d+) por la CPU, (\d+) mal, (\d+) errores del simulador; VS error relativo max (\S+); "
                  r"FS (\d+) de (\d+) pixeles distintos \(max (\d+)/255\), (\d+) descartes distintos", out)
    return r


def comprobar(exe, ficheros, nome, blobs=None):
    for extra, modo in (([], "fp32"), (["--fp24"], "fp24")):
        args = [exe] + extra + (["--blobs", blobs] if blobs and modo == "fp32" else []) + ficheros
        p = subprocess.run(args, capture_output=True, text=True, timeout=1800)
        r = resumen(p.stdout)
        print(f"    {nome} ({modo}): {r.group(0) if r else p.stdout[-400:]}")
        verificar(r is not None, f"{nome}: el comprobador termina ({p.stderr[-200:]})")
        cpu = re.findall(r"por la CPU: (.*)$", p.stdout, re.M)
        raros = [c for c in cpu if not any(k in c for k in PERMITIDOS)]
        if raros:
            print("    por la CPU:", sorted(set(raros))[:8])
        progs, trad, ncpu, mal, sim = (int(r.group(i)) for i in range(1, 6))
        pix, tot, maxd = int(r.group(7)), int(r.group(8)), int(r.group(9))
        if modo == "fp32":
            verificar(not raros, f"{nome}: solo van por la CPU gl_PointCoord, gl_FrontFacing, texturas en vértices y lo que no cabe ({raros[:3]})")
            verificar(sim == 0, f"{nome}: el simulador no encuentra programas mal formados ({sim})")
            verificar(mal == 0 and pix * 1000 <= tot, f"{nome}: en fp32 la R500 simulada da lo mismo que la CPU ({pix} de {tot} píxeles, {mal} programas mal)")
        else:
            verificar(sim == 0 and pix * 50 <= tot, f"{nome}: con fp24 aproximado, como mucho un 2 % de píxeles distintos ({pix} de {tot})")
        if modo == "fp32":
            verificar(trad >= progs - ncpu and trad > 0, f"{nome}: {trad} de {progs} programas traducidos")


def traduccion():
    exe = construir()
    corpus_pc()
    fic = [CORPUS]
    if os.path.exists(CORPUS_GM):
        fic.append(CORPUS_GM)
        print("    con el corpus de glmark2 de", CORPUS_GM)
    comprobar(exe, [CORPUS], "es20conf + es20demo + es20ext", os.path.join(DIR, "blobs.bin"))
    if len(fic) > 1:
        comprobar(exe, [CORPUS_GM], "glmark2", os.path.join(DIR, "blobs-glmark2.bin"))


def unidad():
    blobs = os.path.join(DIR, "blobs.bin")
    if not os.path.exists(blobs):
        traduccion()
    exe = os.path.join(DIR, "r500_v4_unidad")
    r = subprocess.run(["gcc", "-O1", "-fno-builtin", "-Wall", "-Wno-builtin-declaration-mismatch", "-I", os.path.join(RAIZ, "kernel", "inc"),
                        "-I", os.path.join(RAIZ, "kernel", "dispositivos"), "-o", exe, os.path.join(RAIZ, "tests", "r500_v4_unidad.c"),
                        os.path.join(RAIZ, "kernel/gui/gpu3d_mem.c"), "-lm"], capture_output=True, text=True)
    verificar(r.returncode == 0, "r500_v4_unidad compila: " + r.stderr[-400:])
    for b in (blobs, os.path.join(DIR, "blobs-glmark2.bin")):
        if not os.path.exists(b):
            continue
        p = subprocess.run([exe, b], capture_output=True, text=True)
        print("   ", p.stdout.strip().splitlines()[-1] if p.stdout.strip() else p.stderr[-300:])
        verificar(p.returncode == 0 and "todo bien" in p.stdout, f"r500_v4_unidad con {os.path.basename(b)}: " + p.stdout[-600:])


def falso():
    L = LIB
    fl = ["-O1", "-g", "-msse2", "-mfpmath=sse", "-ffp-contract=off", "-fno-math-errno", "-w", "-DSGL_ANFITRIAO", "-DSGL_ES2",
          "-I" + os.path.join(RAIZ, "userland", "inc"), "-I" + L, "-I" + os.path.join(RAIZ, "tests", "sgl")]
    src = [os.path.join(L, f + ".c") for f in ("sgl", "sgl_fixo", "sgl_egl", "sgl2", "sgl2_desenho", "sgl2_despacho", "sgl2_gpu", "sgl_glsl",
                                                 "sgl_ri", "sgl_ri_cpu", "sgl_tgsi", "sgl_r600", "sgl_ri_plano", "sgl_r500", "sgl_intel", "sgl_gcn")] + [os.path.join(RAIZ, "tests/sgl/r500_falso.c")]
    os.makedirs(DIR, exist_ok=True)
    exes = {}
    for nome, fonte in (("es20conf", "tests/sgl/es20_conformidad.c"), ("es20ext", "tests/sgl/es20_ext486.c"), ("es20demo", "userland/programas/es20demo.c")):
        for asan in (0, 1):
            exe = os.path.join(DIR, nome + ("_asan" if asan else "_falso"))
            extra = ["-fsanitize=address,undefined", "-fno-sanitize-recover=undefined"] if asan else []
            subprocess.run(["gcc"] + fl + extra + ["-o", exe, os.path.join(RAIZ, fonte)] + src + ["-lm"], check=True)
            exes[(nome, asan)] = exe
    env = dict(os.environ, SGL2_R500_FALSO="1", SGL2_R500_FALSO_LOG="1", ASAN_OPTIONS="detect_leaks=0")
    for asan in (0, 1):
        for nome, total in (("es20conf", 156), ("es20ext", 106)):
            p = subprocess.run([exes[(nome, asan)]], capture_output=True, text=True, env=env, timeout=1200)
            g = re.search(r"conformidad: (\d+) bien, (\d+) mal", p.stdout)
            gp = re.search(r"gpu: estado (-?\d+), (\d+) dibujos", p.stdout)
            print(f"    {nome}{' (ASan)' if asan else ''}: {g.group(0) if g else '?'}; {gp.group(0) if gp else '?'}")
            verificar(g and int(g.group(1)) == total and int(g.group(2)) == 0, f"{nome} por la R500 de mentira: {total}/0 ({p.stdout[-300:]})")
            verificar(gp and int(gp.group(2)) > 20, f"{nome}: la GPU dibujó ({gp.group(0) if gp else '-'})")
            verificar("ERROR: AddressSanitizer" not in p.stderr and "runtime error" not in p.stderr, f"{nome}: sin errores de memoria ({p.stderr[-400:]})")
            esc = re.findall(r"autoprueba R500, ([^:]+): (BIEN|MAL)", p.stderr)
            verificar(len(esc) == 11 and all(b == "BIEN" for _, b in esc), f"{nome}: la autoprueba R500, once escenas BIEN ({esc})")
    for n, nome in ((1, "triangulo"), (2, "cubo"), (3, "fbo"), (4, "plasma")):
        p = subprocess.run([exes[("es20demo", 0)], "-d", str(n)], capture_output=True, text=True, env=env, timeout=600)
        r = re.search(r"gpu-vs-cpu: (\d+) pixeles distintos.*gpu (\d)", p.stdout)
        print(f"    es20demo {nome}: {r.group(0) if r else p.stdout[-200:]}")
        verificar(r and r.group(2) == "1" and int(r.group(1)) <= 320 * 240 // 50, f"es20demo {nome}: por la GPU y como la CPU salvo bordes")
    # la R6xx/R7xx no tiene Z de 16 con esténcil (el EGL de es20conf): la libsgl pide el de 24 y casi todo sigue por la GPU
    # (en el dv7, sin esto, 6 dibujos por la GPU y 74 a la CPU); cada vuelta a la CPU dice su motivo
    p0 = subprocess.run([exes[("es20conf", 0)]], capture_output=True, text=True, env=env, timeout=1200)
    pz = subprocess.run([exes[("es20conf", 0)]], capture_output=True, text=True, env=dict(env, SGL2_R500_FALSO_SEM_Z16E="1"), timeout=1200)
    d0 = re.search(r"gpu: estado -?\d+, (\d+) dibujos.*?(\d+) dibujos que", p0.stdout)
    dz = re.search(r"gpu: estado -?\d+, (\d+) dibujos.*?(\d+) dibujos que", pz.stdout)
    print(f"    es20conf sin Z de 16 con esténcil: {dz.group(0) if dz else '?'} (con él: {d0.group(0) if d0 else '?'})")
    print("    " + "\n    ".join(l for l in pz.stdout.splitlines() if "por la CPU:" in l))
    verificar("conformidad: 156 bien, 0 mal" in pz.stdout and d0 and dz and int(dz.group(1)) == int(d0.group(1)) and int(dz.group(2)) == int(d0.group(2)),
              "sin Z de 16 con esténcil en el driver, es20conf 156/0 con los mismos dibujos por la GPU (se pide el Z de 24)")
    verificar("Z de 16 con estencil" not in pz.stdout and "por la CPU:" in p0.stdout, "los motivos de la CPU salen contados (y no el del Z)")
    env2 = dict(env, SGL2_R500_FALSO_SENO_RAD="1", SGL2_R500_FALSO_DDY_NEG="1")
    p = subprocess.run([exes[("es20conf", 0)]], capture_output=True, text=True, env=env2, timeout=1200)
    otras = re.findall(r"autoprueba R500, (seno|derivadas): BIEN .*con la otra conven", p.stderr)
    verificar(sorted(otras) == ["derivadas", "seno"] and "conformidad: 156 bien, 0 mal" in p.stdout,
              f"con otras convenciones de la tarjeta, la autoprueba las encuentra y la conformidad sigue 156/0 ({otras})")


def glmark2():
    if not os.path.exists(os.path.join(RAIZ, "build", "userland", "bin", "glmark2-es2")):
        print("    omitida: glmark2 no está (tools/glmark2_fuentes.sh)")
        return
    img = imagem_de_teste("", ["--vesa", "--apps", APPS_RAIZ])
    import h161_acel2d as h161
    with Maquina("h490g", "ide", imagem=img) as m:
        h161.arrancar(m)
        out = m.comando("export SGL2_FONTES=/home/gm.txt; glmark2-es2 -s 64x48 -b :duration=0.1", 900)
        verificar("glmark2 Score" in out, "glmark2 termina con el volcado de las fuentes: " + out[-300:])
        txt = m.comando("cat /home/gm.txt; echo FIN-DEL-CORPUS", 600)
        verificar("FIN-DEL-CORPUS" in txt, "el corpus se lee entero")
    corpo = txt.replace("\r\n", "\n")
    i = corpo.find("; VS\n")
    corpo = corpo[i:corpo.rfind("FIN-DEL-CORPUS")] if i >= 0 else ""
    n = corpo.count("; VS\n")
    verificar(n >= 30, f"glmark2: {n} programas en el corpus")
    with io.open(CORPUS_GM, "w", encoding="utf-8") as f:
        f.write(corpo)
    exe = construir()
    comprobar(exe, [CORPUS_GM], "glmark2", os.path.join(DIR, "blobs-glmark2.bin"))


def qemu():
    img = imagem_de_teste("", ["--vesa", "--apps", APPS_RAIZ])
    with Maquina("h490q", "ide", imagem=img) as m:
        m.esperar_serial("area de trabalho no ar", 180)
        time.sleep(2)
        out = m.comando("es20conf", 900)
        g = re.search(r"conformidad: (\d+) bien, (\d+) mal", out)
        verificar(g and int(g.group(2)) == 0, f"es20conf sin fallos sin GPU ({g.group(0) if g else out[-300:]})")
        out = m.comando("/apps/bin/es20demo --informe", 600)
        print("   ", "\n    ".join(out.strip().splitlines()[-12:]))
        verificar("informe" in out and "estado -1" in out, "es20demo --informe dice que no hay gpu3d v4")
        verificar("EXCECAO" not in m.serial() and "PANICO" not in m.serial(), "sin excepciones")


def main():
    partes = sys.argv[1:] or ["fuentes", "traduccion", "unidad", "falso", "glmark2", "qemu"]
    for p in partes:
        print(f"== {p}")
        {"fuentes": fuentes, "traduccion": traduccion, "unidad": unidad, "falso": falso, "glmark2": glmark2, "qemu": qemu}[p]()
    print("H490: BIEN")
    return 0


if __name__ == "__main__":
    sys.exit(main())
