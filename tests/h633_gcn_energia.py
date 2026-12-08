#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H633 (D637) - la energía de la APU AMD Carrizo: «clock gating» del GFX, UVD/VCE apagados por el SMU,
la tabla de niveles de la SCLK y las medidas («kconfig smu_gcn=ahorro», «acel2d gcn …»).

QEMU no emula ninguna Radeon GCN: se prueba la lógica en el PC y que nada cambia sin ella.

  fuentes  sin QEMU: smu_gcn admite 5 (ahorro) en el kernel, en libsagui y en mkimagem.py; con
           automático o «no» no se lee la tabla ni se manda nada; el «clock gating» solo con el anillo
           en marcha y con una valla de comprobación después (si no llega, se deshace); se apaga antes
           de parar el CP; UVD/VCE vuelven al apagar el 2D; los mensajes nuevos están en la lista
           cerrada; las operaciones 60-69 solo con el driver gcnsdma; documentos (D637, gpus.md);
  unidad   en el PC: tests/gcn_energia_unidad.c con un RLC y un SMU simulados y una BIOS ATOM de
           juguete; y las unidades de h623/h630 (el driver de verdad con el CP simulado) siguen bien;
  std      -vga std con smu_gcn=ahorro: ninguna línea del SMU ni del GFX, «acel2d gcn» dice que no
           hay, y el administrador de tareas no se entera.

Uso: h633_gcn_energia.py [fuentes] [unidad] [std]
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, RAIZ, SAIDA  # noqa: E402

DIR = os.path.join(SAIDA, "h633")
DISP = os.path.join(RAIZ, "kernel", "dispositivos")


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8") as f:
        return f.read()


def sem_comentarios(s):
    return re.sub(r"/\*.*?\*/", "", s, flags=re.S)


def trecho(s, ini, fim):
    return s[s.index(ini):s.index(fim, s.index(ini) + 1)]


def fuentes():
    # La opción: 5 = ahorro en los tres sitios.
    verificar(re.search(r'"smu_gcn",\s*KC_SMU_GCN,\s*KCONF_LISTA,\s*CAB_GCN_SMU,\s*0,\s*1, 1, 5 \}', ler("kernel/nucleo/kconf.c")),
              "kconf.c: smu_gcn de 1 a 5")
    op = ler("userland/libsagui/opcoes_kernel.c")
    verificar('modos_smu[] = { "no", "alto", "dpm", "libre", "ahorro" }' in op and "v >= 1 && v <= 5)" in op and
              "i < 5; i++)\n            if (compara_texto(t, modos_smu[i])" in op, "libsagui: «kconfig smu_gcn=ahorro»")
    mk = ler("tools/mkimagem.py")
    verificar('"libre": 4, "ahorro": 5}[a.smu_gcn]' in mk and '"libre", "ahorro"]' in mk, "mkimagem.py --smu-gcn ahorro")
    sdma = sem_comentarios(ler("kernel/dispositivos/acel_gcn_sdma.c"))
    # Con automático (0) o «no» (1): ni la tabla ni un mensaje.
    ei = trecho(sdma, "static void en_iniciar", "bool gcn_energia_resumo")
    verificar("kconf_valor(KC_SMU_GCN) < 2) return;" in ei and ei.index("< 2) return;") < ei.index("en_ler_tabela()") and
              "kconf_valor(KC_SMU_GCN) != 5) return;" in ei and ei.index("!= 5) return;") < ei.index("en_multimedia(true)"),
              "al arrancar: nada con automático o «no»; UVD/VCE y los relojes solo con ahorro")
    verificar("v == 4 || v == 5 ? SMU8_MODO_LIVRE" in sdma, "ahorro lleva el DPM libre de la D629")
    er = trecho(sdma, "bool gcn_energia_resumo", "static void r3_detalle")
    verificar("kconf_valor(KC_SMU_GCN) < 2 || smu.mudo) return false;" in er, "el resumen para el monitor: nada si el SMU no es nuestro")
    eo = trecho(sdma, "bool gcn_energia_op", "static void en_iniciar")
    verificar("if (!smu_da_familia() || !mmio || !programado)" in eo, "«acel2d gcn»: solo Carrizo/Stoney con el 2D en marcha")
    verificar("en_soltar();" in trecho(sdma, "static void smu_restaurar(void)\n{", "static void medir") or
              "en_soltar();" in sdma[sdma.index("static void smu_restaurar(void)\n{"):][:400], "UVD/VCE vuelven al soltar el SMU")
    # Las llamadas al sistema corren con las interrupciones cerradas (D165): ni dormir ni esperas largas en el driver.
    en = sdma[sdma.index("static smu8_mm_t en_mm;"):sdma.index("static void r3_detalle(const char *fase)\n{")]
    pieza = re.search(r"#define EN_CARGA_MS\s+(\d+)u", en)
    sesion = re.search(r"#define PRAZO_SESION_MS\s+(\d+)", ler("kernel/gui/acel2d.c"))
    verificar("relogio_dormir_ms" not in en and "cpu_espera" not in en and pieza and sesion and int(pieza.group(1)) < int(sesion.group(1)),
              "la energía no duerme dentro del kernel (así se colgó el 745 G3) y cada pieza de carga cabe en el plazo de "
              "la sesión (revisión D637: con 250 ms, acel_prazo la recortaba a 30 sin avisar)")
    verificar("dormir((unsigned)fases[f].ms)" in ler("userland/programas/acel2d.c"), "«acel2d gcn medir»: quien duerme es el programa")
    ec = trecho(sdma, "static bool en_cg", "static bool en_muestra")
    verificar("if (!gcn_gfx_ativo())" in ec and ec.index("gcn_gfx_ativo()") < ec.index("gcn_gfx_cg("), "los relojes, solo con el anillo en marcha")
    # El driver del GFX: valla tras cambiar los relojes y apagado antes de parar el CP.
    gfx = sem_comentarios(ler("kernel/dispositivos/acel_gcn_gfx.c"))
    cg = trecho(gfx, "bool gcn_gfx_cg(bool ligar", "bool gcn_gfx_carga(")
    verificar("if (!ativo)" in cg and "if (!valla_viva(&us))" in cg and "gcn_cg_desligar(&cp_io, &cg" in cg and
              "gcn_gfx_parar(" in cg and "GCN_mmIH_RB_CNTL" in cg and "GCN_mmIH_CNTL" in cg,
              "gcn_gfx_cg: valla de comprobación, vuelta atrás, y los avisos de reposo solo con el IH apagado")
    dv = trecho(gfx, "static void devolver(void)", "static void ligar_anel")
    verificar(dv.index("gcn_cg_desligar(") < dv.index("parar_cp();") < dv.index("gcn_rlc_parar("), "al soltar: los relojes antes que el CP y el RLC")
    ca = trecho(gfx, "bool gcn_gfx_carga(", "bool gcn_gfx_carga_pronta")
    verificar("if (!ativo || !tri_pronto) return false;" in ca and "esperar(CTRL_VALLA, seq, &us)" in ca and "gcn_gfx_parar(" in ca and
              "if (ms > 1000u) ms = 1000u;" in ca, "la carga: solo con el triángulo bien, cada entrega con su valla y su plazo, y con tope")
    # La lógica pura: nada sin el modo seguro; topes en las esperas.
    pm4 = sem_comentarios(ler("kernel/dispositivos/gcn_pm4.c"))
    lg = trecho(pm4, "bool gcn_cg_ligar", "bool gcn_cg_desligar")
    verificar(lg.index("if (!cg_seguro(io, e, true))") < lg.index("cg_mudar(") and "GCN_RLC_F32" in lg, "gcn_cg_ligar: primero el modo seguro")
    verificar("k < GCN_CG_VOLTAS" in pm4 and re.search(r"#define GCN_CG_VOLTAS\s+1000u", ler("kernel/inc/gcn_pm4.h")), "esperas con tope")
    # Los números de Linux (gfx_8_0_d.h, gfx_v8_0.c, cz_ppsmc.h, smu_8_0_d.h, vi.c).
    h = ler("kernel/inc/gcn_pm4.h")
    for nome, val in (("GCN_mmRLC_MEM_SLP_CNTL", "0xEC06u"), ("GCN_mmRLC_SERDES_WR_CU_MASK", "0xEC5Du"), ("GCN_mmRLC_SERDES_WR_NONCU_MASK", "0xEC5Eu"),
                      ("GCN_mmRLC_SERDES_WR_CTRL", "0xEC5Fu"), ("GCN_mmRLC_SERDES_CU_BUSY", "0xEC61u"), ("GCN_mmRLC_SERDES_NONCU_BUSY", "0xEC62u"),
                      ("GCN_mmCGTS_SM_CTRL_REG", "0xF000u"), ("GCN_mmCB_CGTT_SCLK_CTRL", "0xF0A8u"), ("GCN_mmIH_RB_CNTL", "0x0E30u"),
                      ("GCN_mmIH_CNTL", "0x0E36u"), ("GCN_CGTS_OURO_CZ", "0x96E00200u"), ("GCN_CGCG_OURO_CZ", "0x0020003Cu"),
                      ("GCN_CP_INT_REPOSO", "0x003C0000u"), ("GCN_SERDES_NONCU_OCUPADO", "0x000DFFFFu")):
        verificar(re.search(rf"#define {nome}\s+{val}", h), f"{nome} = {val}")
    hs = ler("kernel/inc/gcn_smu8.h")
    for nome, val in (("SMU8_MSG_UVD_OFF", "0x007u"), ("SMU8_MSG_UVD_ON", "0x008u"), ("SMU8_MSG_VCE_OFF", "0x009u"), ("SMU8_MSG_VCE_ON", "0x00Au"),
                      ("SMU8_UVD_DPM", "0x00010000u"), ("SMU8_VCE_DPM", "0x00400000u"), ("SMU8_IX_REV", "0xC0014044u"),
                      ("SMU8_IX_TEMP", "0xD8200CA4u")):
        verificar(re.search(rf"#define {nome}\s+{val}", hs), f"{nome} = {val}")
    smu = sem_comentarios(ler("kernel/dispositivos/gcn_smu8.c"))
    verificar("msg != SMU8_MSG_UVD_OFF && msg != SMU8_MSG_UVD_ON && msg != SMU8_MSG_VCE_OFF && msg != SMU8_MSG_VCE_ON)" in smu,
              "los cuatro mensajes nuevos, en la lista cerrada (y ninguno más)")
    # Las operaciones: solo con el driver gcnsdma y solo el administrador (INFO_ACEL2D_CTL ya lo es).
    a2 = sem_comentarios(ler("kernel/gui/acel2d.c"))
    verificar("if (op >= 60 && op <= 69)" in a2 and "drv != &acel_gcn_sdma" in a2, "acel2d.c: 60-67 solo con gcnsdma")
    verificar("(ptr >= 60 && ptr <= 75)" in ler("kernel/nucleo/chamadas_processos.c"), "la llamada deja pasar 60-69 (y 70-71, D638)")
    verificar('compara_texto(argv[1], "gcn") == 0' in ler("userland/programas/acel2d.c"), "«acel2d gcn»")
    ge = sem_comentarios(ler("kernel/gui/gpu_energia.c"))
    verificar("if (!drv) {" in ge and "gcn_energia_resumo(" in ge, "INFO_GPU_ENERGIA: el resumen de la APU solo si no hay driver ATOM")
    # Sin coma flotante en el kernel y documentos.
    for f in ("kernel/dispositivos/gcn_pm4.c", "kernel/dispositivos/gcn_smu8.c", "kernel/dispositivos/acel_gcn_gfx.c"):
        verificar(not re.search(r"\b(float|double)\b", sem_comentarios(ler(f))), f"{f}: sin coma flotante")
    verificar("## D637." in ler("docs/decisoes.md"), "docs/decisoes.md: D637")
    verificar("D637" in ler("docs/gpus.md"), "docs/gpus.md: D637")
    print("    fuentes: bien")


def unidad():
    os.makedirs(DIR, exist_ok=True)
    exe = os.path.join(DIR, "gcn_energia_unidad")
    fontes = [os.path.join(RAIZ, "tests", "gcn_energia_unidad.c")] + [os.path.join(DISP, x) for x in ("gcn_pm4.c", "gcn_smu8.c")]
    r = subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-DR600_ANFITRION", "-I", os.path.join(RAIZ, "kernel", "inc"), "-o", exe] + fontes,
                       capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, "gcn_energia_unidad compila sin avisos\n" + r.stderr)
    r = subprocess.run([exe], capture_output=True, text=True)
    print("   ", r.stdout.strip().replace("\n", "\n    "))
    verificar(r.returncode == 0 and "todo bien" in r.stdout, "clock gating, UVD/VCE, temperatura y tabla de la SCLK")
    # El driver de verdad con el CP simulado (h623/h630) sigue compilando y pasando con lo añadido.
    exe = os.path.join(DIR, "gcn_gfx_unidad")
    fontes = [os.path.join(RAIZ, "tests", "gcn_gfx_unidad.c")] + [os.path.join(DISP, x) for x in (
        "acel_gcn_gfx.c", "gcn_pm4.c", "gcn_smu8.c", "gcn_sdma.c", "gcn_dma.c", "r600_dma_pacotes.c", "gcn_isa.c", "gcn_tri.c")]
    r = subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-DR600_ANFITRION", "-I", os.path.join(RAIZ, "tests", "gcn_gfx_stub"),
                        "-I", os.path.join(RAIZ, "kernel", "inc"), "-o", exe] + fontes, capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, "gcn_gfx_unidad compila sin avisos\n" + r.stderr)
    r = subprocess.run([exe, os.path.join(RAIZ, "firmware")], capture_output=True, text=True)
    print("   ", r.stdout.strip().split("\n")[-1])
    verificar(r.returncode == 0 and "todo bien" in r.stdout, "el driver del GFX con la GPU de software: «clock gating», carga y vuelta a la BIOS")


def std():
    import h161_acel2d as h161
    img = imagem_de_teste("", ["--vesa", "--smu-gcn", "ahorro", "--gfx-gcn", "triangulo"])
    with Maquina("h633s", "ide", imagem=img) as m:
        h161.arrancar(m)
        out = m.comando("kconfig", 30)
        verificar(re.search(r"smu_gcn\s+ahorro", out), f"kconfig enseña smu_gcn=ahorro (el valor de la imagen): {out[-400:]!r}")
        out = m.comando("kconfig smu_gcn=libre; kconfig smu_gcn=ahorro", 30)
        verificar("fuera de rango" not in out and "smu_gcn: guardado" in out, f"«kconfig smu_gcn=ahorro» se acepta: {out[-300:]!r}")
        m.comando("kconfig smu_gcn=defecto", 30)
        out = m.comando("acel2d gcn; acel2d gcn medir; acel2d gcn ahorro-si; acel2d gcn nada", 60)
        verificar(out.count("FALLO o no disponible") == 3 and "uso: acel2d gcn" in out, f"«acel2d gcn» sin Carrizo: no disponible: {out[-500:]!r}")
        out = m.comando("acel2d energia", 30)
        verificar("gcn-smu8" not in out, "la energía de la GPU, como antes")
        s = m.serial()
        verificar("[GCN-SMU]" not in s and "[GPU3D] gcn" not in s and "[ACEL2D] gcnsdma:" not in s, "ni el SMU ni el GFX se tocan")
        verificar("EXCECAO" not in s and "PANICO" not in s, "sin excepciones")
    print("    std: bien")


if __name__ == "__main__":
    que = sys.argv[1:] or ["fuentes", "unidad", "std"]
    if "fuentes" in que:
        fuentes()
    if "unidad" in que:
        unidad()
    if "std" in que:
        std()
    print("H633: bien")
