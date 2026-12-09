#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H634 (D638) - 3D de base y backend gpu3d de la APU Carrizo por el anillo GFX («kconfig gfx_gcn=3d»).

QEMU no emula ninguna Radeon GCN: se prueba la lógica en el PC y que nada cambia sin ella.

  fuentes  sin QEMU: gfx_gcn admite 4 (3d) en el kernel, en libsagui y en mkimagem.py; el driver solo
           se elige con gfx_gcn=3d y en 1002:9874; cada espera con plazo y sin dormir; si una valla no
           llega, diagnóstico, anillo parado y G3D_FALHA; los ajustes del fichero no pueden tocar las
           direcciones ni los recortes; v2 solo con la escena superada; sin coma flotante; documentos;
  unidad   en el PC: tests/gcn_3d_unidad.c: la lógica pura (sombreadores, descriptores, estado, la
           escena) con una GPU de software escrita aparte (PM4, ISA de GCN 3, rasterizador): la escena
           sale píxel a píxel y la comparación nota lo que falta; vértices v2, sustituir, tijera,
           máscaras, funciones de Z;
  std      -vga std con gfx_gcn=3d: ninguna línea del GFX, el 3D sigue «sin GPU», «acel2d gcn escena»
           dice que no y nada se rompe.

Uso: h634_gcn_3d.py [fuentes] [unidad] [std]
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, RAIZ, SAIDA, FalhaTeste  # noqa: E402

DIR = os.path.join(SAIDA, "h634")
DISP = os.path.join(RAIZ, "kernel", "dispositivos")


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8") as f:
        return f.read()


def sem_comentarios(s):
    return re.sub(r"/\*.*?\*/", "", s, flags=re.S)


def trecho(s, ini, fim):
    return s[s.index(ini):s.index(fim, s.index(ini) + 1)]


def fuentes():
    # La opción: un valor más de gfx_gcn (los huecos de kconfig están llenos).
    verificar(re.search(r'"gfx_gcn",\s*KC_GFX_GCN,\s*KCONF_LISTA,\s*CAB_GCN_GFX,\s*0,\s*1, 1, 4 \}', ler("kernel/nucleo/kconf.c")),
              "kconf.c: gfx_gcn de 1 a 4")
    ok = ler("userland/libsagui/opcoes_kernel.c")
    verificar('{ "no", "anillo", "triangulo", "3d" }' in ok and ok.count("i < 4; i++)\n            if (compara_texto(t, modos_gfx[i])") == 1,
              "libsagui: «kconfig gfx_gcn=3d»")
    mk = ler("tools/mkimagem.py")
    verificar('"3d": 4}[a.gfx_gcn]' in mk and '"triangulo", "3d"]' in mk, "mkimagem.py --gfx-gcn 3d")
    # Con automático nada cambia: la capa solo elige el driver con gfx_gcn=3d y en 1002:9874.
    capa = ler("kernel/gui/gpu3d.c")
    verificar("d2 == &acel_gcn_sdma && disp.fabricante == 0x1002 && disp.modelo == 0x9874 && gpu3d_gcn_disponible()" in capa,
              "gpu3d.c: gpu3d_gcn solo en Carrizo 1002:9874 y con la opción")
    drv = sem_comentarios(ler("kernel/dispositivos/gpu3d_gcn.c"))
    verificar("return gcn_gfx_modo(kconf_valor(KC_GFX_GCN)) != 4 ? 0 :" in drv, "gpu3d_gcn_disponible: 0 sin gfx_gcn=3d")
    # D640 (de serie): automático (0) es 3d; «no» (1), anillo (2) y triangulo (3) siguen como eran.
    gh = ler("kernel/inc/gcn_gfx.h")
    verificar("static inline uint32_t gcn_gfx_modo(uint32_t kc) { return kc == 0u ? 4u : kc; }" in gh, "gcn_gfx_modo: automático = 3d, lo demás igual")
    gi0 = trecho(drv, "static int gcn_iniciar(", "\nstatic void gcn_desligar")
    verificar(gi0.index("d->fabricante != 0x1002 || d->modelo != 0x9874") < gi0.index("return ligar(m, nm)") and
              gi0.index("gcn_gfx_modo(kconf_valor(KC_GFX_GCN)) != 4") < gi0.index("return ligar(m, nm)"), "iniciar: el modelo exacto y la opción antes de tocar nada")
    ini = trecho(drv, "static int ligar(", "\nstatic int gcn_iniciar")
    verificar(ini.index("gcn_tri_zerar(&lt)") < ini.index("gcn3d_base(&lt)") < ini.index("terminar(GPU3D_PRAZO_MS)"),
              "iniciar: el contexto a cero (D634), el estado fijo y su valla con plazo")
    sd = sem_comentarios(ler("kernel/dispositivos/acel_gcn_sdma.c"))
    gi = trecho(sd, "static void gfx_iniciar(void)", "\n}\n")
    verificar("if (v != 2 && v != 3 && v != 4)" in gi and "if (v == 4) { gpu3d_gcn_arranque(); return; }" in gi and "janela_mapear" not in gi and
              "janela_mapear_tipo(m3d_bar" in trecho(sd, "static bool gfx_m3d(", "\n}\n"),
              "acel_gcn_sdma.c: la escena al arrancar solo con gfx_gcn=3d; las ventanas del 3D, solo cuando se pide")
    # Esperas: con plazo, cediendo, sin dormir.
    esp = trecho(drv, "static bool vala_esperar(", "\n}\n")
    verificar("prazo_ms(ms)" in esp and "prazo_vencido(&p)" in esp and "gpu3d_respirar()" in esp and "gcn_gfx_ativo()" in esp, "la espera a una valla: con plazo y cediendo")
    sub = trecho(drv, "static bool submeter(void)", "\n}\n")
    verificar("prazo_ms(GPU3D_PRAZO_MS)" in sub and "prazo_vencido(&p)" in sub, "la espera a sitio en el anillo: con plazo")
    for f in ("kernel/dispositivos/gpu3d_gcn.c", "kernel/dispositivos/gcn_3d.c"):
        t = sem_comentarios(ler(f))
        verificar(not re.search(r"\b(dormir|cpu_espera|tarefa_dormir|relogio_esperar|hlt)\b", t), f"{f}: no duerme (D637)")
        verificar(not re.search(r"\b(float|double)\b", t), f"{f}: sin float ni double")
    verificar("acel_prazo(" not in drv, "los plazos del 3D no son los de acel_prazo (recortados a 30 ms en sesión, D244)")
    # Si falla: diagnóstico, anillo parado y G3D_FALHA.
    fa = trecho(drv, "static int falhou(", "\n}\n")
    verificar("gcn_gfx_3d_fallo(que)" in fa and "ligado = false" in fa and "return G3D_FALHA" in fa, "una valla que no llega: diagnóstico, anillo parado y G3D_FALHA")
    gfx = sem_comentarios(ler("kernel/dispositivos/acel_gcn_gfx.c"))
    ff = trecho(gfx, "void gcn_gfx_3d_fallo(", "\n}\n")
    verificar("diagnostico(que)" in ff and "gcn_gfx_parar(que)" in ff, "gcn_gfx_3d_fallo: diagnóstico del CP y anillo parado")
    tm = trecho(gfx, "bool gcn_gfx_3d_tomar(", "\n}\n")
    verificar(tm.index("if (!ativo)") < tm.index("wr(GCN_mmGB_TILE_MODE8") and "o_tile8 = t8" in tm and "tri_pronto = false" in tm,
              "tomar: solo con el anillo en marcha; GB_TILE_MODE8 guardado (vuelve al parar)")
    # Nada fuera del destino: recortes siempre al destino y ajustes sin direcciones.
    l3 = sem_comentarios(ler("kernel/dispositivos/gcn_3d.c"))
    al = trecho(l3, "bool gcn3d_alvo(", "\n}\n")
    verificar("gcn_pm4_reg(b, 0xA00Du, br) && gcn_pm4_reg(b, 0xA082u, br) && gcn_pm4_reg(b, 0xA091u, br) && gcn_pm4_regs(b, 0xA094u, vs, 2)" in al,
              "los cuatro recortes al tamaño visible del destino")
    verificar("r >= 0xA318u && r <= 0xA38Fu" in drv and "r == 0x2C08u" in drv and "!aj_proibido(gpu3d_ajustes.reg[i] / 4u)" in drv,
              "los ajustes del fichero no tocan las bases del CB/DB, los recortes ni las direcciones de los sombreadores")
    # Los sombreadores: tras escribir uno, la caché de instrucciones se invalida antes de usarlo (745 G3).
    verificar("sh_sujo = true;" in trecho(drv, "static bool sh_por(", "\n}\n") and "if (sh_sujo) { gcn3d_invalidar_sombras(&lt); sh_sujo = false; }" in drv and
              "gcn3d_invalidar_sombras(&lt);" in ini, "SH_ICACHE invalidada tras escribir un sombreador y al encender")
    # v2 solo con la escena.
    cp = trecho(drv, "static void gcn_capacidades(", "\n}\n")
    verificar(cp.index("if (!cena_bem) return;") < cp.index("c->bits ="), "v2 (alfa, niebla...) solo se anuncia con la escena superada")
    verificar("NULL, NULL, NULL, NULL, NULL" not in drv and "gcn_capacidades, gcn_desenhar2, gcn_textura2, gcn_limpar2, NULL," in drv, "el driver tiene v2 sin destino = textura")
    # Órdenes y documentos.
    verificar("ptr >= 60 && ptr <= 75" in ler("kernel/nucleo/chamadas_processos.c"), "INFO_ACEL2D_CTL deja pasar las órdenes 70 y 71 (en el 745 G3 no llegaban)")
    verificar("op >= 70 && op <= 75" in ler("kernel/gui/acel2d.c") and '"escena-pasos"' in ler("userland/programas/acel2d.c"), "«acel2d gcn escena | escena-pasos»")
    dec = ler("docs/decisoes.md")
    verificar("## D638." in dec and "D638" in ler("docs/gpus.md") and "3d" in ler("docs/kconfig.md") and "D638" in ler("docs/gpu3d.md") and
              "D638" in ler("docs/terceros.md"), "docs: D638 en decisoes.md, gpus.md, kconfig.md, gpu3d.md y terceros.md")


def correr_unidad(pasta=DIR):
    """Compila y ejecuta tests/gcn_3d_unidad.c (D640: con la transformación por la CPU del kernel, gpu3d_v3.c, como
    referencia de las escenas v3; va aparte porque usa las cabeceras del kernel). Devuelve (código, salida)."""
    os.makedirs(pasta, exist_ok=True)
    exe = os.path.join(pasta, "gcn_3d_unidad")
    objs = []
    for f in ("gpu3d_v3", "gpu3d_mem"):
        o = os.path.join(pasta, f + ".o")
        r = subprocess.run(["gcc", "-O2", "-fno-builtin", "-Wno-builtin-declaration-mismatch", "-I", os.path.join(RAIZ, "kernel", "inc"), "-c", "-o", o,
                            os.path.join(RAIZ, "kernel", "gui", f + ".c")], capture_output=True, text=True)
        verificar(r.returncode == 0, f"{f}.c compila en el PC\n" + r.stderr[-2000:])
        objs.append(o)
    fontes = [os.path.join(RAIZ, "tests", "gcn_3d_unidad.c")] + [os.path.join(DISP, x) for x in (
        "gcn_3d.c", "gcn_isa.c", "gcn_pm4.c", "gcn_tri.c", "gcn_sdma.c", "gcn_dma.c", "r600_dma_pacotes.c")]
    r = subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-DR600_ANFITRION", "-I", os.path.join(RAIZ, "kernel", "inc"), "-o", exe] + fontes + objs + ["-lm"],
                       capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, "gcn_3d_unidad compila sin avisos\n" + r.stderr)
    r = subprocess.run([exe], capture_output=True, text=True)
    return r.returncode, r.stdout


def unidad():
    os.makedirs(DIR, exist_ok=True)
    codigo, s = correr_unidad()
    print("   ", "\n    ".join(x for x in s.splitlines() if x.startswith("FALLO ") or "todo bien" in x or x.startswith("escena")))
    verificar(codigo == 0 and "): todo bien (0 fallos)" in s, "la lógica del 3D con la GPU de software")
    verificar("escena: 4096 pixeles iguales" in s, "la escena de la autoprueba, píxel a píxel")
    # El driver del anillo sigue compilando y pasando su prueba con lo añadido (la API del 3D).
    exe2 = os.path.join(DIR, "gcn_gfx_unidad")
    fontes = [os.path.join(RAIZ, "tests", "gcn_gfx_unidad.c")] + [os.path.join(DISP, x) for x in (
        "acel_gcn_gfx.c", "gcn_pm4.c", "gcn_smu8.c", "gcn_sdma.c", "gcn_dma.c", "r600_dma_pacotes.c", "gcn_isa.c", "gcn_tri.c")]
    r = subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-DR600_ANFITRION", "-I", os.path.join(RAIZ, "tests", "gcn_gfx_stub"),
                        "-I", os.path.join(RAIZ, "kernel", "inc"), "-o", exe2] + fontes, capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, "gcn_gfx_unidad sigue compilando sin avisos\n" + r.stderr)


def std():
    import h161_acel2d as h161
    img = imagem_de_teste("", ["--vesa", "--gfx-gcn", "3d"])
    with Maquina("h634s", "ide", imagem=img) as m:
        h161.arrancar(m)
        out = m.comando("kconfig; acel2d probar --detalle; gpu3d", 60)
        s = m.serial()
        verificar(re.search(r"gfx_gcn\s+3d", out), "kconfig enseña gfx_gcn=3d (el valor de la imagen)")
        verificar("[GPU3D] gcn" not in s, "sin GCN: ni el anillo ni la escena")
        verificar("Carrizo" not in out, "el 3D no elige el driver de GCN sin la tarjeta")
        out = m.comando("acel2d gcn escena", 30)
        verificar("FALLO o no disponible" in out, "«acel2d gcn escena» dice que no hay")
        out = m.comando("kconfig gfx_gcn=triangulo; kconfig gfx_gcn=3d", 30)
        verificar("gfx_gcn: guardado" in out and "3d" in out.split("guardado")[-1], "«kconfig gfx_gcn=3d» se acepta")
        m.comando("kconfig gfx_gcn=defecto", 30)
        s = m.serial()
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
