#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H623 (D625) - el arranque del anillo GFX de Carrizo y el DPM libre del SMU tras la prueba del
HP EliteBook 745 G3 (2026-12-04): el CP se colgaba (PFP ocupado, CP_STAT 90008200) porque se
arrancaba con el RLC parado y el «clock/power gating» de la BIOS encendidos; y con smu_gcn=libre
la SCLK no subía (la BIOS deja CG_FREQ_TRAN_VOTING_0 sin los votantes de amdgpu y la medida era
demasiado corta para el SMU).

QEMU no emula ninguna Radeon GCN: se prueba la lógica en el PC y que nada cambia sin ella.

  fuentes  sin QEMU: el orden de gcn_gfx_iniciar (relojes, RLC, reinicio si colgado, CP, anillo,
           arranque del CP, pruebas 0 y 1) como gfx_v8_0_hw_init; devolver() para el RLC antes del
           reinicio y deja relojes y RLC como la BIOS; todo detrás de kconfig gfx_gcn=anillo; los
           votantes del SMU solo en dpm/libre y con vuelta; documentos (D625, nota en D618);
  unidad   en el PC: tests/gcn_gfx_unidad.c compila el driver de verdad (acel_gcn_gfx.c) con un CP
           de software que se cuelga como el del 745 G3 si se arranca como antes (paquetes del
           arranque palabra a palabra, nombres de CP_STAT, bits del reinicio, vuelta a la BIOS), y
           tests/gcn3d_unidad.c (SMU simulado con CG_FREQ_TRAN_VOTING_0);
  std      -vga std: ninguna línea del GFX ni del SMU, también con smu_gcn=libre gfx_gcn=anillo.

Uso: h623_gcn_gfx_arranque.py [fuentes] [unidad] [std]
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, RAIZ, SAIDA, FalhaTeste  # noqa: E402

DIR = os.path.join(SAIDA, "h623")
DISP = os.path.join(RAIZ, "kernel", "dispositivos")


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8") as f:
        return f.read()


def sem_comentarios(s):
    return re.sub(r"/\*.*?\*/", "", s, flags=re.S)


def trecho(s, ini, fim):
    return s[s.index(ini):s.index(fim, s.index(ini) + 1)]


def fuentes():
    gfx = sem_comentarios(ler("kernel/dispositivos/acel_gcn_gfx.c"))
    ini = trecho(gfx, "bool gcn_gfx_iniciar", "void gcn_gfx_parar")
    pos = [ini.index(x) for x in ("estado(\"antes (BIOS)\")", "memoria_gfx(\"antes (BIOS)\")", "gcn_gfx_relogios_fixar(",
                                  "fixar_ouro();", "reiniciar_se_colgado(", "cx.smu_gfx_manter(", "gcn_rlc_arrancar(",
                                  "cx.com_rlc()", "gcn_cp_carregar(", "ler_todos(\"cargado por registros\")",
                                  "anel_e_prova0(\"cargado por registros\")", "reiniciar_se_colgado(\"tras la prueba",
                                  "carregar_por_smu(", "anel_e_prova0(smu_ok", "provar_variantes(1, true)",
                                  "medir_vallas(")]
    verificar(pos == sorted(pos), "gcn_gfx_iniciar: solo leer, relojes, registros de oro (D629), reinicio si colgado, el GFX "
              "encendido por el SMU, RLC, medida con el RLC, CP y su lectura de vuelta, la carga por el SMU, anillo, arranque, CP "
              "sin paquetes y pruebas 0 y 1, en ese orden (gfx_v8_0_hw_init)")
    # D629 (tercera prueba): la carga por el SMU con el CP y el RLC parados, la tabla montada en la zona y vaciada al MC
    # antes del mensaje, y el RLC otra vez en marcha después (sin cargar si lo cargó el SMU).
    cps = trecho(gfx, "static bool carregar_por_smu", "static bool fw_ler")
    pos = [cps.index(x) for x in ("parar_cp();", "gcn_rlc_parar(", "zona_imagem(", "smu8_toc_montar(", "cx.hdp_vaciar();",
                                  "cx.smu_carregar(", "gcn_rlc_arrancar(&cp_io, ok ? NULL")]
    verificar(pos == sorted(pos), "carga por el SMU: CP y RLC parados, imágenes y tabla en la zona, al MC, mensaje, RLC otra vez")
    zi = trecho(gfx, "static bool zona_imagem", "static bool carregar_por_smu")
    verificar("*off + pag > GCN_GFX_BYTES" in zi, "las imágenes solo si caben en la zona del GFX")
    verificar("if (!(v0 & V_TODAS) && !lido_ok && cx.smu_carregar)" in ini,
              "la carga por el SMU solo si en la prueba 0 no llega nada, lo leído de vuelta no es lo cargado y hay SMU")
    # D629 (cuarta prueba): las variantes de las pruebas 0 y 1, cada una con su plazo; la 1 solo si el CP no se quedó con
    # un paquete; para usar el anillo, SET_UCONFIG_REG, la memoria y la valla.
    verificar("if (v0 & V_ATASCADO)" in ini and "1u << V_UCONFIG | 1u << V_MEM | 1u << V_VALLA" in ini,
              "la prueba 1 solo sin el CP atascado; el anillo solo con UCONFIG, memoria y valla")
    var = trecho(gfx, "static bool variante(", "static uint32_t provar_variantes")
    for x in ("gcn_pm4_reg(&b, alvo, valor)", "gcn_pm4_escrever_reg(&b, alvo, valor, false)", "gcn_pm4_escrever_reg(&b, alvo, valor, true)",
              "gcn_pm4_escrever(&b", "gcn_pm4_valla(&b", "gcn_pm4_copiar_reg(&b, GCN_mmSCRATCH_REG0", "esperar_que(", "*atascado = !cp_terminou()"):
        verificar(x in var, "variante: " + x)
    # D629 (sexta prueba, 2026-12-08): «terminado» = RPTR en WPTR y CP_STAT 0, esperando con plazo a las dos cosas (mirar
    # CP_STAT una vez justo cuando el RPTR llega daba «NO LO TERMINA» con el ME aún acabando el paquete).
    ct = trecho(gfx, "static bool cp_terminou(void)", "static bool variante(")
    verificar(ct.index("esperar_que(true, GCN_mmCP_RB0_RPTR") < ct.index("esperar_que(true, GCN_mmCP_STAT, 0xFFFFFFFFu, 0u, true"),
              "cp_terminou: espera con plazo a que el RPTR alcance WPTR y luego a CP_STAT 0")
    pv = trecho(gfx, "static uint32_t provar_variantes", "static bool medir_vallas")
    verificar("else if (atascado)" in pv and "return bem | V_ATASCADO;" in pv, "las variantes paran si el CP se queda con un paquete")
    rs = trecho(gfx, "static void rlc_sondar", "static void rlc_corre")
    verificar(rs.index("GCN_RLC_SEGURO_CMD | 1u << 1") < rs.index("esperar_que(true, GCN_mmRLC_SAFE_MODE") and
              "if (!saiu) wr(GCN_mmRLC_SAFE_MODE, 0);" in rs, "modo seguro del RLC con plazo, salida o la petición retirada")
    pmx = sem_comentarios(ler("kernel/dispositivos/gcn_pm4.c"))
    gb = trecho(pmx, "uint32_t gcn_gfx_ouro_aplicar", "void gcn_gfx_ouro_devolver")
    verificar("GCN_mmHDP_ADDR_CONFIG" not in gb and "== 0) ouro_um(io, o, GCN_mmGB_ADDR_CONFIG, GCN_GB_ADDR_CONFIG_CZ)" in gb,
              "GB_ADDR_CONFIG solo si es 0, con el de oro (nunca el del HDP: tercera prueba)")
    verificar("o_rlc_cntl & GCN_RLC_F32" in ini, "el RLC solo se carga si estaba parado")
    ap = trecho(gfx, "static uint32_t anel_e_prova0", "bool gcn_gfx_iniciar")
    pos = [ap.index(x) for x in ("ligar_anel();", "arrancar_cp();", "CP soltado y sin paquetes", "provar_variantes(0, false)")]
    verificar(pos == sorted(pos), "anillo, CP soltado sin paquetes y prueba 0, en ese orden")
    dev = trecho(gfx, "static void devolver(void)", "static void ligar_anel")
    pos = [dev.index(x) for x in ("parar_cp();", "gcn_rlc_parar(", "reiniciar_se_colgado(", "devolver_ouro();", "cx.smu_gfx_soltar()",
                                  "wr(GCN_mmRLC_CNTL, o_rlc_cntl)", "gcn_gfx_relogios_devolver(", "o_me_cntl | GCN_CP_ME_CNTL_PARADO")]
    verificar(pos == sorted(pos), "devolver: CP y RLC parados, reinicio si colgado, el SMU como estaba, RLC y relojes de la BIOS, CP parado")
    lig = trecho(gfx, "static void ligar_anel", "static bool enviar")
    verificar("GCN_mmCP_RB_WPTR_POLL_ADDR_LO" in lig and "GCN_mmCP_RB_WPTR_POLL_ADDR_HI" in lig,
              "el anillo pone CP_RB_WPTR_POLL_ADDR (gfx_v8_0_cp_gfx_resume)")
    env = trecho(gfx, "static bool enviar", "static bool esperar_que(bool reg, uint32_t i, uint32_t masc, uint32_t v, bool igual, uint32_t *us, uint32_t *ultimo)\n{")
    verificar(env.index("cx.cpu[CTRL_WPTR] = wptr") < env.index("wr(GCN_mmCP_RB0_WPTR"),
              "la copia del puntero de escritura en memoria antes que el registro")
    esp = trecho(gfx, "static bool esperar_que(bool reg, uint32_t i, uint32_t masc, uint32_t v, bool igual, uint32_t *us, uint32_t *ultimo)\n{",
                 "static void arrancar_cp")
    verificar("acel_prazo(&pz, PRAZO_MS)" in esp and "acel_prazo_esgotado(&pz)" in esp, "las esperas del CP tienen plazo")
    pm4 = sem_comentarios(ler("kernel/dispositivos/gcn_pm4.c"))
    rei = trecho(pm4, "void gcn_cp_reiniciar", "static void juntar")
    verificar(rei.index("GCN_GMCON_GFX_PARAR") < rei.index("sr | bits") < rei.index("sr & ~bits"),
              "el reinicio del CP como gfx_v8_0_soft_reset (GMCON_DEBUG antes, bits puestos y quitados)")
    sdma = sem_comentarios(ler("kernel/dispositivos/acel_gcn_sdma.c"))
    gi = trecho(sdma, "static void gfx_iniciar", "static void r3_detalle")
    verificar("v != 2" in gi and "GCN_FAM_CARRIZO" in gi, "el anillo GFX solo con kconfig gfx_gcn=anillo y en Carrizo")
    verificar("smu_modo == SMU8_MODO_LIVRE" in sdma and "medir_dpm_carga(rd(GCN_RLC_CNTL_B)" in sdma and "if (smu_modo != SMU8_MODO_LIVRE || !smu.tocado" in sdma, "la carga sostenida solo en modo libre")
    smu = sem_comentarios(ler("kernel/dispositivos/gcn_smu8.c"))
    sub = trecho(smu, "bool smu8_subir", "bool smu8_restaurar")
    verificar("if (modo == SMU8_MODO_DPM || modo == SMU8_MODO_LIVRE) votacao_amdgpu(io, e);" in sub,
              "los votantes de amdgpu solo en dpm y libre")
    verificar(sub.index("votacao_amdgpu(io, e)") < sub.index("SMU8_MSG_HABILITAR"), "los votantes antes de EnableAllSmuFeatures")
    res = trecho(smu, "bool smu8_restaurar", "bool smu8_piso")
    verificar("smu8_escrever_ind(io, SMU8_IX_VOTACAO, e->votacao_antes)" in res, "al soltar vuelven los votantes de la BIOS")
    verificar("0x3FFFC102u" in ler("kernel/inc/gcn_smu8.h"), "SMU8_VOTINGRIGHTSCLIENTS_DFLT0 de Linux 6.6")
    # D629: los registros de oro son los de Linux (cz_golden_settings_a11 sin RLC_CGCG, cz_golden_common_all) y vuelven;
    # el SMU solo manda mensajes de la lista (los dos de la actividad solo leen).
    pm4c = ler("kernel/dispositivos/gcn_pm4.c")
    for x in ("GCN_mmTCC_CTRL,                0x00100000u, 0xF31FFF7Fu", "GCN_mmTCP_CHAN_STEER_LO,       0xFFFFFFFFu, 0x00001302u",
              "GCN_mmTCP_ADDR_CONFIG,         0x0000000Fu, 0x000000F3u", "GCN_mmGRBM_GFX_INDEX,          0xFFFFFFFFu, 0xE0000000u"):
        verificar(x in pm4c, "registro de oro de Linux: " + x.split(",")[0])
    verificar("GCN_mmRLC_CGCG_CGLS_CTRL" not in trecho(pm4c, "static const uint32_t ouro_cz", "};"),
              "RLC_CGCG_CGLS_CTRL no está en la tabla de oro (lo lleva gcn_gfx_relogios_fixar)")
    dev_o = trecho(gfx, "static void devolver_ouro", "static void devolver(")
    verificar("o_gmcon" in dev_o and "o_mec_cntl" in dev_o and "gcn_gfx_ouro_devolver" in dev_o, "devolver_ouro: GMCON, MEC y oro")
    lista = trecho(smu, "int smu8_mensagem", "uint32_t smu8_ler_ind")
    verificar("SMU8_MSG_ATIV_GFX" in lista and "SMU8_MSG_ATIV_GIO" in lista and "0x37" not in lista and "SMU8_MSG_EXEC_JOB" in lista,
              "el SMU: solo los mensajes de la lista, con los dos de la actividad y los cuatro de la carga (D629)")
    car = trecho(smu, "bool smu8_carregar_ucode", "\n}\n")
    pos = [car.index(x) for x in ("SMU8_IX_UCODE_ESTADO, 0)", "SMU8_MSG_DRAM_HI", "SMU8_MSG_DRAM_LO", "SMU8_MSG_INIT_JOBS",
                                  "SMU8_MSG_EXEC_JOB", "io->prazo(io->ctx, SMU8_PRAZO_CARGA_MS)")]
    verificar(pos == sorted(pos) and "e->tocado" not in car, "la carga por el SMU en el orden de smu8_request_smu_load_fw, con plazo, sin tocar la SCLK")
    man = trecho(smu, "bool smu8_gfx_manter", "void smu8_gfx_soltar")
    verificar("SMU8_MSG_HABILITAR" not in man and "SMU8_VDDGFX" in man, "el GFX encendido: solo DisableAllSmuFeatures (más energía, nunca menos)")
    verificar("gcn_gfx_ctx_t c = { mmio" in sdma and "s ? gfx_smu_carregar : NULL" in sdma and "kconf_valor(KC_SMU_GCN) != 1" in sdma,
              "el SMU para el GFX solo sin smu_gcn=no")
    # D629 (quinta revisión, 745 G3 del 2026-12-07): todos los registros del GFX dentro de la ventana mapeada del BAR 5.
    # Con 128 KB, SCRATCH_REG0, el RLC, GRBM_GFX_INDEX, los CGTT y los UCODE_DATA se leían y escribían en la memoria de al lado.
    pm4h = ler("kernel/inc/gcn_pm4.h")
    gfxh = ler("kernel/inc/gcn_gfx.h")
    m = re.search(r"#define GCN_GFX_MMIO_TAM\s+\((\d+)u \* 1024u\)", gfxh)
    verificar(m is not None, "GCN_GFX_MMIO_TAM definido")
    tam = int(m.group(1)) * 1024
    regs = {n: int(v, 16) for n, v in re.findall(r"#define (GCN_mm\w+)\s+(0x[0-9A-Fa-f]+)u?", pm4h)}
    fora = sorted(n for n, v in regs.items() if v * 4 + 4 > tam)
    verificar(len(regs) > 40 and not fora, "todos los GCN_mm* del GFX dentro de %u KB (%d registros; fuera: %s)" % (tam >> 10, len(regs), fora))
    verificar(max(regs.values()) * 4 >= 0x20000, "hay registros del GFX por encima de 128 KB (el motivo de mapear 256 KB)")
    verificar(re.search(r"#define MMIO_TAM\s+GCN_GFX_MMIO_TAM", sdma) is not None, "el 2D mapea el BAR 5 con GCN_GFX_MMIO_TAM")
    verificar("R(reg_dw) < GCN_GFX_MMIO_TAM" in gfx, "rd/wr del GFX nunca fuera de la ventana")
    # D629: el gobernador del 2D.
    gov = trecho(sdma, "static void gov_piso", "void gcn_smu_carga_3d")
    verificar("int_salva_desliga()" in gov and "smu8_piso(" in gov and "tarefa_kernel(\"gcn-sclk\"" in gov and
              "GOV_REPOUSO_MS" in gov and "if (smu_modo != SMU8_MODO_LIVRE" in gov,
              "gobernador del 2D: solo en modo libre, con su tarea y con las interrupciones cerradas")
    pac = trecho(sdma, "static bool pacote", "static bool esperar_valla")
    verificar("gov_trabalho();" in pac, "el trabajo del SDMA sube el suelo")
    verificar(trecho(sdma, "static void smu_restaurar(void)\n{", "\n}\n").index("gov_parar();") <
              trecho(sdma, "static void smu_restaurar(void)\n{", "\n}\n").index("smu8_restaurar("), "el gobernador se para antes de soltar el SMU")
    gi2 = trecho(sdma, "medir_motor(\"relojes de la BIOS\")", "const acel_driver_t acel_gcn_sdma")
    verificar(gi2.index("gfx_iniciar();") < gi2.index("gov_iniciar();"), "el gobernador tras las medidas y el GFX")
    verificar(sub.index("SMU8_MSG_HABILITAR") < sub.index("e->funcoes_depois"), "GetFeatureStatus otra vez tras encender el DPM")
    verificar("gfx_com_rlc" in sdma and "medir_dpm_carga(\"con el RLC en marcha\", false)" in sdma,
              "la carga sostenida otra vez con el RLC en marcha (D629)")
    dec = ler("docs/decisoes.md")
    verificar("## D625." in dec and "D625" in trecho(dec, "## D618.", "## D625."), "docs/decisoes.md: D625 y la nota en D618")
    verificar("D625" in ler("docs/gpus.md"), "docs/gpus.md: qué mirar en el 745 G3")
    verificar("## D629." in dec and "D629" in ler("docs/gpus.md"), "docs/decisoes.md y docs/gpus.md: D629")


def compilar(nome, fontes, extra=()):
    exe = os.path.join(DIR, nome)
    r = subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-DR600_ANFITRION"] + list(extra) +
                       ["-I", os.path.join(RAIZ, "kernel", "inc"), "-o", exe] + fontes, capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, f"{nome} compila sin avisos\n" + r.stderr)
    return exe


def unidad():
    os.makedirs(DIR, exist_ok=True)
    d = lambda *f: [os.path.join(DISP, x) for x in f]  # noqa: E731
    exe = compilar("gcn_gfx_unidad", [os.path.join(RAIZ, "tests", "gcn_gfx_unidad.c")] +
                   d("acel_gcn_gfx.c", "gcn_pm4.c", "gcn_smu8.c", "gcn_sdma.c", "gcn_dma.c", "r600_dma_pacotes.c", "gcn_isa.c", "gcn_tri.c"),
                   ["-I", os.path.join(RAIZ, "tests", "gcn_gfx_stub")])
    r = subprocess.run([exe, os.path.join(RAIZ, "firmware")], capture_output=True, text=True)
    print("   ", r.stdout.strip().replace("\n", "\n    "))
    verificar(r.returncode == 0 and "todo bien" in r.stdout, "el driver del GFX con el CP simulado del 745 G3")
    exe = compilar("gcn3d_unidad", [os.path.join(RAIZ, "tests", "gcn3d_unidad.c")] +
                   d("gcn_gart.c", "gcn_smu8.c", "gcn_sdma.c", "gcn_dma.c", "r600_dma_pacotes.c", "gcn_pm4.c", "gcn_isa.c"))
    r = subprocess.run([exe, os.path.join(RAIZ, "firmware", "amdgpu")], capture_output=True, text=True)
    print("   ", r.stdout.strip().replace("\n", "\n    "))
    verificar(r.returncode == 0 and "todo bien" in r.stdout, "el SMU simulado con los votantes (y lo demás de h616)")


def std():
    import h161_acel2d as h161
    img = imagem_de_teste("", ["--vesa"])
    with Maquina("h623s", "ide", imagem=img) as m:
        h161.arrancar(m)
        out = m.comando("kconfig smu_gcn=libre gfx_gcn=anillo; acel2d probar --detalle", 60)
        s = m.serial()
        verificar("[GPU3D] gcn" not in s and "GCN-SMU" not in s and "GCN-SMU" not in out, "sin GCN: ni el CP ni el SMU se tocan")
        m.comando("kconfig smu_gcn=defecto gfx_gcn=defecto", 30)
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
