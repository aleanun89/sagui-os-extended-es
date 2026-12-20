#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H684 (D685) - presentar el cuadro de ES 2.0 sin volver a la RAM: con la ventana a pantalla completa (el compositor cede
la pantalla, D432), eglSwapBuffers pide GPU3D_OP_APRESENTAR con la fuente GPU3D_FONTE_V4 | recurso (el framebuffer por
defecto de v4, la fila 0 abajo) y el driver lo pone en la pantalla: en GCN (APU Carrizo) lo copia la GPU con un cuadro
texturizado sobre la pantalla y se comprueba solo; en VirGL, la CPU desde la zona de paso. En ventana, o si algo no
cuadra, el cuadro vuelve por la RAM como antes.

  fuentes  sin otros alfabetos; ABI (GPU3D_FONTE_V4, G3D4_C_APRESENTAR), la capa gpu3d (tamaño de cada recurso de color,
           rectángulo comprobado), GCN (v4_apresentar: pitch de la pantalla, el destino repuesto, comprobación de píxeles y
           «acel2d gcn presentar-no» / «inicio ... 400000» lo apagan), VirGL, la libsgl (vuelta por la RAM, pausa tras un «no»)
           y EGL; la decisión y los documentos;
  qemu     con VirGL (se omite sin pantalla con GL): es20demo -f a pantalla completa presenta directo (el kernel lo cuenta y
           dice «fuente recurso v4 (D685)»), con SGL2_PRESENTAR=0 y en ventana vuelve por la RAM, sin quejas del kernel por
           los «ahora no» y sin excepciones. QEMU no emula ninguna Radeon: lo de GCN, en el HP (ver docs/gpu3d.md).

Uso: h684_gcn_presentar.py [fuentes] [qemu]   (sin nada: todo)
"""
import io
import os
import re
import sys
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
from qemu import Maquina, FalhaTeste, imagem_de_teste, tem_gl, verificar  # noqa: E402
from h480_saguigl2_virgl import GL, APPS_RAIZ  # noqa: E402

bs = chr(92)
ALFABETOS = "[" + bs + "u0370-" + bs + "u03ff" + bs + "u0400-" + bs + "u04ff" + bs + "u3000-" + bs + "u9fff]"


def ler(caminho):
    with io.open(os.path.join(RAIZ, caminho), encoding="utf-8") as f:
        return f.read()


def fuentes():
    for f in ("kernel/inc/abi.h", "kernel/gui/gpu3d.c", "kernel/dispositivos/gpu3d_gcn.c", "kernel/dispositivos/gpu3d_gcn_v4.inc",
              "kernel/dispositivos/gpu3d_virgl.c", "userland/libsgl/sgl2_gpu.c", "userland/libsgl/sgl_egl.c",
              "userland/programas/es20demo.c", "tests/h684_gcn_presentar.py"):
        verificar(not re.search(ALFABETOS, ler(f)), f"{f}: sin otros alfabetos")
    verificar("## D685." in ler("docs/decisoes.md") and "D685" in ler("docs/gpu3d.md") and "D685" in ler("docs/saguigl2.md"),
              "la decisión D685 y los documentos")
    a = ler("kernel/inc/abi.h")
    verificar(re.search(r"#define GPU3D_FONTE_V4\s+0x40000000u", a) and re.search(r"#define G3D4_C_APRESENTAR\s+0x20u", a),
              "abi.h: la fuente v4 de APRESENTAR y su capacidad")
    g = ler("kernel/gui/gpu3d.c")
    verificar("v4_rec_l[g.id]" in g and "!v4_rec_l[rec]" in g and "v4_apres_ok" in g, "la capa comprueba el recurso y su tamaño")
    verificar("if (!drv->apresentar) c.bits &= ~G3D4_C_APRESENTAR;" in g, "sin presentar en el driver, sin la capacidad")
    verificar("if (g.v4rec) v4_apres_ok = false;" in g, "revisión: el «no» del driver con un recurso v4 apaga la presentación en ese proceso")
    verificar("q->op != GPU3D_OP_APRESENTAR || r != GPU3D_SEM_SUPORTE" in g, "el «ahora no» de APRESENTAR no gasta las líneas de diagnóstico")
    d = ler("kernel/dispositivos/gpu3d_gcn.c")
    verificar("if (p->v4rec) return v4_apresentar(p);" in d and "DEP_SEM_APRES_V4" in d and "tela_serve_v4" in d,
              "GCN: los recursos v4 van por v4_apresentar; «inicio ... 400000» lo apaga; la pantalla tiene que servir de destino")
    v = ler("kernel/dispositivos/gpu3d_gcn_v4.inc")
    verificar("static int v4_apresentar(const g3d_apres_t *p)" in v and "v4_apres_permitida" in v, "GCN: v4_apresentar")
    verificar("LA PANTALLA NO TIENE LO COPIADO" in v and "apres_v4_mal = true" in v, "GCN: comprueba píxeles de la pantalla y se apaga si no cuadran")
    verificar(not re.search(r"\bwr\(|\brd\(", v) and not re.search(r"while\s*\(", v), "GCN: sin registros por MMIO ni bucles de espera propios")
    i = v.index("static int v4_apresentar(const g3d_apres_t *p)")
    corpo = v[i:v.index("\n}\n", i)]
    verificar(corpo.count("terminar(") >= 2, "GCN: espera a la GPU (con plazo) antes y después de copiar")
    verificar("tem_alvo = false" in corpo or "tinha" in corpo, "GCN: el destino de dibujo se repone tras presentar")
    w = ler("kernel/dispositivos/gpu3d_virgl.c")
    verificar("if (p->v4rec) return v4_apresentar(p);" in w and "G3D4_C_APRESENTAR" in w and "xmapa" in w, "VirGL: presenta recursos v4")
    s = ler("userland/libsgl/sgl2_gpu.c")
    verificar("int sgl2_gpu_apresentar(" in s and 'env_zero("SGL2_PRESENTAR")' in s and "apres_espera" in s and "sgl2_gpu_sincronizar_resto" in s,
              "libsgl: presentar, SGL2_PRESENTAR=0 lo apaga, pausa tras un «no» y las texturas se siguen trayendo")
    verificar("c->gpu_pend = resta || c->gdef.sujo" in s, "libsgl: tras presentar directo la pantalla sigue pendiente de leer si la CPU la pide")
    e = ler("userland/libsgl/sgl_egl.c")
    verificar("sgl2_gpu_apresentar(atual->c2" in e and e.index("sgl2_gpu_apresentar(atual->c2") < e.index("sgl2_gpu_sincronizar_tela(atual->c2)"),
              "eglSwapBuffers prueba a presentar directo antes de leer el cuadro")
    verificar("jan_tela_cheia(j, true)" in ler("userland/programas/es20demo.c"), "es20demo -f: a pantalla completa")


def directos(out):
    g = re.search(r"presentar en la pantalla \(D432\): si; (\d+) cuadros directos, (\d+) por la RAM", out)
    return (int(g.group(1)), int(g.group(2))) if g else None


def qemu():
    if not tem_gl():
        print("    OMITIDA: este QEMU no puede abrir una pantalla con GL (virtio-vga-gl, display sdl,gl=on)")
        return
    img = imagem_de_teste("", ["--vesa", "--apps", APPS_RAIZ])
    with Maquina("h684", "ide", imagem=img, extras=GL) as m:
        m.esperar_serial("area de trabalho no ar", 150)
        time.sleep(3)
        d0 = directos(m.comando("gpu3d", 30)) or (0, 0)    # antes de usar la GPU no lo dice
        # 1. a pantalla completa: directo
        k = len(m.serial())
        out = m.comando("SGL2_PERFIL=1 /apps/bin/es20demo -n 200 -f", 300)
        lin = re.findall(r"es20demo: (\w+) 200 cuadros en \d+ ms, (\d+) fps \(GPU\) a pantalla completa", out)
        print("    a pantalla completa:", ", ".join("%s %s fps" % x for x in lin))
        verificar(len(lin) == 4, "es20demo -f: las cuatro escenas por la GPU a pantalla completa (" + out[-300:] + ")")
        s = m.serial()[k:]
        verificar("fuente recurso v4 (D685)" in s, "el kernel presenta el recurso v4 (D685)")
        p = re.findall(r"perfil 200 \(D685\): pres (\d+) x (\d+) kc", s)
        verificar(p and p[-1][0] == "1", "el perfil cuenta una presentación por cuadro (%s)" % (p[-1:] or "-"))
        d1 = directos(m.comando("gpu3d", 30))
        verificar(d1 is not None, "gpu3d dice cuántos cuadros se presentaron directos")
        print("    cuadros directos: %d -> %d" % (d0[0], d1[0]))
        verificar(d1[0] - d0[0] >= 700, "casi todos los cuadros van directos a la pantalla")
        # 2. apagado con SGL2_PRESENTAR=0 y en ventana: por la RAM, como antes
        k = len(m.serial())
        out = m.comando("SGL2_PRESENTAR=0 /apps/bin/es20demo -n 100 -f", 300)
        verificar(len(re.findall(r"\(GPU\) a pantalla completa", out)) == 4, "con SGL2_PRESENTAR=0 sigue a pantalla completa")
        out = m.comando("/apps/bin/es20demo -n 100", 300)
        verificar(len(re.findall(r"cuadros en \d+ ms, \d+ fps \(GPU\)", out)) == 4, "en ventana: las cuatro escenas por la GPU")
        d2 = directos(m.comando("gpu3d", 30))
        verificar(d2[0] == d1[0], "con SGL2_PRESENTAR=0 y en ventana nada va directo (%d -> %d)" % (d1[0], d2[0]))
        s = m.serial()[k:]
        verificar("la orden 14 " not in s, "los «ahora no» de la ventana no llenan el registro del kernel")
        s = m.serial()
        verificar("EXCECAO" not in s and "PANICO" not in s, "sin excepciones")


def main():
    pedidas = sys.argv[1:] or ["fuentes", "qemu"]
    for p in pedidas:
        print("==", p)
        globals()[p]()
    print("H684 OK")


if __name__ == "__main__":
    try:
        main()
    except FalhaTeste as e:
        print("FALLO:", e)
        sys.exit(1)
