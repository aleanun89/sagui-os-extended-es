#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H630 (D634) - el primer triángulo por el anillo GFX de Carrizo («kconfig gfx_gcn=triangulo»).

QEMU no emula ninguna Radeon GCN: se prueba la lógica en el PC y que nada cambia sin ella.

  fuentes  sin QEMU: gfx_gcn admite 3 (triangulo) en el kernel, en libsagui y en mkimagem.py; el
           triángulo solo se intenta con el anillo en marcha y con gfx_gcn=triangulo; cada entrega
           (estado, dibujo, SURFACE_SYNC) con su valla y, si no termina, diagnóstico y anillo parado;
           GB_TILE_MODE8 y PA_SC_FIFO_SIZE vuelven al parar; el destino y los sombreadores caben en
           la zona libre; sin coma flotante en el kernel; documentos (D634, gpus.md, kconfig.md);
  unidad   en el PC: tests/gcn_gfx_unidad.c compila el driver de verdad con una GPU de software
           (intérprete de la ISA de GCN 3 escrito aparte del codificador y rasterizador que usa el
           estado recibido): el triángulo sale; el dibujo cuelga el CP; la GPU no escribe; los
           píxeles solo llegan con SURFACE_SYNC; sale reflejado o de otro color;
  std      -vga std con gfx_gcn=triangulo: ninguna línea del GFX.

Uso: h630_gcn_triangulo.py [fuentes] [unidad] [std]
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, RAIZ, SAIDA, FalhaTeste  # noqa: E402

DIR = os.path.join(SAIDA, "h630")
DISP = os.path.join(RAIZ, "kernel", "dispositivos")


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8") as f:
        return f.read()


def sem_comentarios(s):
    return re.sub(r"/\*.*?\*/", "", s, flags=re.S)


def trecho(s, ini, fim):
    return s[s.index(ini):s.index(fim, s.index(ini) + 1)]


def fuentes():
    # La opción: 3 = triangulo en los tres sitios.
    verificar(re.search(r'"gfx_gcn",\s*KC_GFX_GCN,\s*KCONF_LISTA,\s*CAB_GCN_GFX,\s*0,\s*1, 1, 4 \}', ler("kernel/nucleo/kconf.c")),
              "kconf.c: gfx_gcn de 1 a 4 (D638: 3d)")
    op = ler("userland/libsagui/opcoes_kernel.c")
    verificar('modos_gfx[] = { "no", "anillo", "triangulo", "3d" }' in op and "i < 4; i++)\n            if (compara_texto(t, modos_gfx[i])" in op,
              "libsagui: «kconfig gfx_gcn=triangulo»")
    mk = ler("tools/mkimagem.py")
    verificar('"triangulo": 3, "3d": 4}[a.gfx_gcn]' in mk and 'choices=["", "no", "anillo", "triangulo", "3d"]' in mk, "mkimagem.py --gfx-gcn triangulo")
    # Quién lo llama: solo con el anillo en marcha y con el valor 3.
    sdma = sem_comentarios(ler("kernel/dispositivos/acel_gcn_sdma.c"))
    gi = trecho(sdma, "static void gfx_iniciar", "static void r3_detalle")
    verificar(gi.index("if (!gcn_gfx_iniciar(") < gi.index("if (v == 3 && !gcn_gfx_triangulo(") and "return; }" in
              gi[gi.index("if (!gcn_gfx_iniciar("):gi.index("if (v == 3")], "el triángulo, solo si el anillo arrancó y con gfx_gcn=triangulo")
    gfx = sem_comentarios(ler("kernel/dispositivos/acel_gcn_gfx.c"))
    tri = gfx[gfx.index("bool gcn_gfx_triangulo"):]
    verificar(tri.index("if (!ativo)") < tri.index("wr(GCN_mmGB_TILE_MODE8"), "sin el anillo en marcha no se escribe nada")
    pos = [tri.index(x) for x in ("rd(GCN_mmGB_TILE_MODE8)", "o_tile8 = t8;", "wr(GCN_mmGB_TILE_MODE8, GCN_TILE_LINEAR_ALINHADO)",
                                  "tri_sombra(GCN_TRI_OFF_VS", "gcn_tri_estado(&b, &e)", 'tri_entregar("A, el estado"',
                                  "rd(tri_tab[i].reg)", "gcn_pm4_copiar_reg(&b, pelo_cp[i].reg", "gcn_tri_desenho(&b, cx.mc + CTRL_ESTAT * 4u)",
                                  'tri_entregar("B, el dibujo', "tri_tuberia();",
                                  'tri_ler("tras la valla"', "gcn_pm4_sincronizar_cb(&b)", 'tri_ler("tras SURFACE_SYNC"', "tri_mapa();")]
    verificar(pos == sorted(pos), "el triángulo: leer, guardar, configuración, memoria, estado (A), lectura de vuelta, dibujo (B), "
              "comprobación, SURFACE_SYNC (C) solo si hace falta y el mapa, en ese orden")
    verificar("if (fifo == 0) wr(GCN_mmPA_SC_FIFO_SIZE, GCN_FIFO_SIZE_LINUX)" in tri, "PA_SC_FIFO_SIZE solo si la BIOS lo dejó a 0")
    # Tras la tercera prueba en el 745 G3: el contexto entero a 0 antes del estado, y ningún recorte mayor que el destino.
    verificar(tri.index("gcn_tri_zerar(&b)") < tri.index("gcn_tri_estado(&b, &e)") and 'tri_entregar("A0, los registros de contexto a cero"' in tri,
              "el contexto a cero (A0) antes del estado (A)")
    tc0 = sem_comentarios(ler("kernel/dispositivos/gcn_tri.c"))
    verificar("0x40004000" not in tc0 and "0x40004000" not in gfx and tc0.count("BR_ALVO, ") == 4 and
              '{ 0xA08Du, 0, "PA_SU_HARDWARE_SCREEN_OFFSET" }' in tc0, "los cuatro recortes al tamaño del destino y sin desplazamiento de pantalla")
    # Tras la primera prueba en el 745 G3: los registros del repartidor de trabajo, con su índice.
    tc = sem_comentarios(ler("kernel/dispositivos/gcn_tri.c"))
    verificar("gcn_pm4_reg_idx(b, GCN_mmVGT_PRIMITIVE_TYPE, 1, prim)" in tc and
              '{ GCN_mmIA_MULTI_VGT_PARAM, 0x2010007Fu, "IA_MULTI_VGT_PARAM" }' in tc and
              "reg == GCN_mmIA_MULTI_VGT_PARAM ? 1u : reg == GCN_mmVGT_LS_HS_CONFIG ? 2u : 0u" in tc and "gcn_tri_idx(t[i].reg)" in tc,
              "VGT_PRIMITIVE_TYPE e IA_MULTI_VGT_PARAM con índice 1, VGT_LS_HS_CONFIG con 2 (radeonsi, libdrm)")
    # Cada entrega que no termina: diagnóstico y anillo parado (el reinicio del CP colgado lo hace devolver()).
    for que in ('"A, el estado"', '"A2, registros', '"B, el dibujo', '"C, SURFACE_SYNC'):
        t = tri[tri.index("tri_entregar(" + que):]
        t = t[:t.index("return false;")]
        verificar("diagnostico(" in t and "gcn_gfx_parar(" in t, f"entrega {que}: si no termina, diagnóstico y anillo parado")
    ent = trecho(gfx, "static bool tri_entregar", "static void tri_ler")
    verificar("gcn_pm4_valla(" in ent and "esperar(CTRL_VALLA, seq, &us)" in ent, "cada entrega termina en una valla con plazo")
    dev = trecho(gfx, "static void devolver(void)\n{", "\n}\n")
    verificar("wr(GCN_mmGB_TILE_MODE8, o_tile8)" in dev and "wr(GCN_mmPA_SC_FIFO_SIZE, o_fifo)" in dev and
              dev.index("o_tile8") < dev.index("devolver_ouro()"), "al parar, GB_TILE_MODE8 y PA_SC_FIFO_SIZE como estaban")
    # Sin coma flotante en el kernel (se compila con -mgeneral-regs-only): los float van como bits.
    for f in ("kernel/dispositivos/gcn_tri.c", "kernel/inc/gcn_tri.h", "kernel/dispositivos/acel_gcn_gfx.c"):
        verificar(not re.search(r"\b(float|double)\b", sem_comentarios(ler(f))), f"{f}: sin float ni double")
    # La zona.
    h = ler("kernel/inc/gcn_tri.h")
    verificar("GCN_TRI_OFF_ALVO    (96u * 1024u)" in h and "GCN_TRI_LADO        64u" in h, "destino de 64x64 en 96 KB de la zona")
    regs = {n: int(v, 16) for n, v in re.findall(r"#define (GCN_mm\w+)\s+(0x[0-9A-Fa-f]+)u?", h)}
    verificar(regs and max(regs.values()) * 4 + 4 <= 256 * 1024, "los registros del triángulo, dentro de la ventana de 256 KB")
    # Documentos.
    dec = ler("docs/decisoes.md")
    verificar("## D634." in dec and "D634" in ler("docs/gpus.md") and "triangulo" in ler("docs/kconfig.md") and
              "D634" in ler("docs/terceros.md"), "docs: D634 en decisoes.md, gpus.md, kconfig.md y terceros.md")


def unidad():
    os.makedirs(DIR, exist_ok=True)
    exe = os.path.join(DIR, "gcn_gfx_unidad")
    fontes = [os.path.join(RAIZ, "tests", "gcn_gfx_unidad.c")] + [os.path.join(DISP, x) for x in (
        "acel_gcn_gfx.c", "gcn_pm4.c", "gcn_smu8.c", "gcn_sdma.c", "gcn_dma.c", "r600_dma_pacotes.c", "gcn_isa.c", "gcn_tri.c")]
    r = subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-DR600_ANFITRION", "-I", os.path.join(RAIZ, "tests", "gcn_gfx_stub"),
                        "-I", os.path.join(RAIZ, "kernel", "inc"), "-o", exe] + fontes, capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, "gcn_gfx_unidad compila sin avisos\n" + r.stderr)
    r = subprocess.run([exe, os.path.join(RAIZ, "firmware")], capture_output=True, text=True,
                       env=dict(os.environ, GCN_GFX_VERBOSO="1"))
    s = r.stdout
    print("   ", "\n    ".join(x for x in s.splitlines() if x.startswith("FALLO ") or "todo bien" in x or x.endswith(" fallos")))
    verificar(r.returncode == 0 and "primer triangulo con una GPU de software" in s and "): todo bien" in s, "el triángulo con la GPU de software")
    verificar("triangulo: BIEN: 2016 pixeles del color ff4080ff dentro y 2080 de fondo fuera" in s and
              "[GPU3D] gcn:   ################................" in s, "el registro del triángulo que sale (resultado y mapa)")
    verificar("NO TERMINA" in s and "triangulo: FALLO" in s and "pero REFLEJADO en y" in s, "y el de los que no salen")
    # Ninguna línea del registro pasa de lo que cabe (el kernel corta a 511).
    largas = [x for x in s.splitlines() if x.startswith("[GPU3D] gcn: triangulo") and len(x) > 480]
    verificar(not largas, "las líneas del triángulo caben en el registro del kernel: " + (largas[0][:80] if largas else ""))


def std():
    import h161_acel2d as h161
    img = imagem_de_teste("", ["--vesa", "--gfx-gcn", "triangulo"])
    with Maquina("h630s", "ide", imagem=img) as m:
        h161.arrancar(m)
        out = m.comando("kconfig; acel2d probar --detalle", 60)
        s = m.serial()
        verificar(re.search(r"gfx_gcn\s+triangulo", out), "kconfig enseña gfx_gcn=triangulo (el valor de la imagen)")
        verificar("[GPU3D] gcn" not in s, "sin GCN: ni el CP ni el triángulo")
        out = m.comando("kconfig gfx_gcn=anillo; kconfig gfx_gcn=triangulo", 30)
        verificar("gfx_gcn: guardado" in out and "triangulo" in out.split("guardado")[-1], "«kconfig gfx_gcn=triangulo» se acepta")
        m.comando("kconfig gfx_gcn=defecto", 30)
        verificar("EXCECAO" not in s and "PANICO" not in s, "sin excepciones")


def main():
    partes = sys.argv[1:] or ["fuentes", "unidad", "std"]
    for p in partes:
        print(f"== {p}")
        {"fuentes": fuentes, "unidad": unidad, "std": std}[p]()
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except FalhaTeste as e:
        print("FALHOU:", e)
        sys.exit(1)
