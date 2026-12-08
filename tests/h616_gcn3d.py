#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H616 (D618) - r3 de las APU GCN 1.2 (Carrizo, Stoney; el HP EliteBook 745 G3): la GART del
contexto 0 para que el SDMA lea y escriba la RAM (r3a), la SCLK por el SMU (r3b) y lo que hay
del 3D por el CP (r3c).

QEMU no emula ninguna Radeon: aquí se comprueba la lógica pura en el PC (con un MC, un SDMA y
un SMU de software), las reglas de seguridad del driver y que con las tarjetas que QEMU sí
emula nada cambia. Lo demás, en el 745 G3 (docs/gpus.md).

  fuentes  sin QEMU: reglas de la GART (solo APU VI, comprobaciones antes de tocar el MC, todo
           se guarda y vuelve, lectura de prueba antes de escribir), de la medida de la memoria
           robada (solo lee) y del SMU (apagado de serie, doce mensajes, plazos, nada tras un
           silencio, deshacer al apagar); interruptores (kconfig smu_gcn, mkimagem --smu-gcn,
           opcoes_kernel); documentos (D618, gpus.md, gpu3d.md, kconfig.md, terceros.md);
  unidad   en el PC (tests/gcn3d_unidad.c): valores de la GART con las máscaras de Linux, orden
           de la secuencia, entradas, copias por la tabla, protección de las páginas de solo
           lectura, el SMU simulado (8 casos) y, con la r3c, PM4 e ISA contra LLVM;
  std      -vga std: la CPU como siempre, ninguna línea del driver ni del SMU, y `kconfig`
           lista smu_gcn.

Uso: h616_gcn3d.py [fuentes] [unidad] [std]
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste, RAIZ, SAIDA, FalhaTeste  # noqa: E402

DIR = os.path.join(SAIDA, "h616")


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8") as f:
        return f.read()


def sem_comentarios(s):
    return re.sub(r"/\*.*?\*/", "", s, flags=re.S)


def trecho(s, ini, fim):
    return s[s.index(ini):s.index(fim, s.index(ini) + 1)]


def fuentes():
    cod = sem_comentarios(ler("kernel/dispositivos/acel_gcn_sdma.c"))
    gart = sem_comentarios(ler("kernel/dispositivos/gcn_gart.c"))
    smu8 = sem_comentarios(ler("kernel/dispositivos/gcn_smu8.c"))

    # r3a: la GART.
    prep = trecho(cod, "static bool gv_preparar", "static bool gv_mapear")
    i_vi = prep.index("!e_vi() || !fam->apu")
    i_bm = prep.index("pci_le32(&disp, 0x04)")
    i_c0 = prep.index("rd(GCN_VM_CONTEXT0_CNTL) & 1u")
    i_le = prep.index("gart_ler(&gart_antes)")
    i_pl = prep.index("gcn_gart_planejar(")
    i_ap = prep.index("gart_aplicar(true)")
    i_pr = prep.index('prova_pacote("GART"')
    verificar(i_vi < i_bm < i_c0 < i_le < i_pl < i_ap < i_pr,
              "GART: solo APU VI, bus maestro y contexto 0 comprobados, registros guardados y plan antes de escribir el MC")
    verificar("pci_escreve32" not in prep, "la GART no enciende el bus maestro por su cuenta")
    verificar(prep.index("gart_pte(i, gart_relleno())") < i_ap, "la tabla entera apunta a la página de relleno antes de encenderla")
    verificar("gv_soltar();" in prep[i_pr:] and "return false;" in prep[i_pr:],
              "si la lectura de prueba falla, se suelta la GART y la capa común sigue con la CPU")
    verificar("gcn_gart_pte(fp & ~(fis_t)0xFFF, false)" in cod and "gcn_gart_pte(pag[i], true)" in cod,
              "el volcado se apunta solo de lectura; solo la región 2 (vuelta) lleva escritura")
    verificar(cod.count("gart_invalidar();") >= 6 and "wr(GCN_VM_INVALIDATE_REQ, 1u)" in cod,
              "cada cambio de la tabla se invalida (HDP y TLB del contexto 0)")
    inv = trecho(cod, "static void gart_invalidar", "static void gart_aplicar")
    verificar("acel_prazo(&p, 2)" in inv and "acel_prazo_esgotado(&p)" in inv, "la espera de la invalidación tiene plazo")
    verificar("gcn_gart_seq_desligar(&gart_antes" in cod, "al soltar, el MC vuelve a lo que dejó la BIOS")
    des = trecho(cod, "static void g_desligar", "static uint32_t bar_mem")
    verificar("gv_soltar();" in des and "smu_restaurar();" in des, "al apagar el 2D se suelta la GART y se restaura el SMU")
    verificar(".volcado" in cod or "&gcn_volcado" in cod, "el driver ofrece el volcado de la capa común")
    seq = trecho(gart, "int gcn_gart_seq_ligar", "int gcn_gart_seq_desligar")
    verificar(seq.rindex("GCN_VM_CONTEXT0_CNTL,") > seq.index("GCN_VM_CTX0_PT_BASE"),
              "el contexto 0 se enciende el último (con la tabla ya puesta)")
    verificar("0xFF00000000" in ler("kernel/inc/gcn_gart.h") or "0xFF00000000ull" in ler("kernel/inc/gcn_gart.h"),
              "la GART en MC 0xFF00000000, fuera de la VRAM del 745 G3 (0xF400000000-0xF41FFFFFFF)")
    ac = ler("kernel/gui/acel2d.c")
    conf = re.search(r"volcado_confirmadas\[\]\s*=\s*\{(.*?)\};", ac, re.S)
    verificar(conf is None or "0x9874" not in sem_comentarios(conf.group(1)),
              "el 745 G3 no está en volcado_confirmadas: el volcado sigue a mano («acel2d volcado encender»)")

    # r3a: la medida de la memoria robada solo lee.
    rob = trecho(cod, "static void medir_robada", "static smu8_estado_t smu;")
    verificar("wr(" not in rob and "msr_escrever" not in rob and "msr_ler_seguro" in cod, "la medida de la memoria robada solo lee")
    verificar("clflush" in rob.lower(), "la lectura directa invalida antes con CLFLUSH")

    # r3b: el SMU.
    sub = trecho(cod, "static bool smu_subir", "static void r3_detalle")
    verificar("kconf_valor(KC_SMU_GCN)" in sub and "smu_da_familia()" in sub, "el SMU solo con smu_gcn=alto|dpm y en Carrizo/Stoney")
    verificar("smu_modo = v == 2 ? SMU8_MODO_ALTO : v == 3 ? SMU8_MODO_DPM : v == 4 || v == 5 ? SMU8_MODO_LIVRE : 0;" in sub and
              sub.index("if (!smu_modo)") < sub.index("smu8_subir(") and "return false;" in sub[sub.index("if (!smu_modo)"):sub.index("smu8_subir(")],
              "automático (0) y «no» no mandan mensajes al SMU (solo se lee el nivel)")
    msgs = set(re.findall(r"SMU8_MSG_[A-Z_]+", smu8))
    verificar(msgs <= {"SMU8_MSG_ESTADO", "SMU8_MSG_HABILITAR", "SMU8_MSG_DESABILITAR", "SMU8_MSG_SOFT_MIN", "SMU8_MSG_SOFT_MAX",
                       "SMU8_MSG_MAX_NIVEL", "SMU8_MSG_ATIV_GFX", "SMU8_MSG_ATIV_GIO", "SMU8_MSG_DRAM_HI", "SMU8_MSG_DRAM_LO",
                       "SMU8_MSG_INIT_JOBS", "SMU8_MSG_EXEC_JOB",
                       # D637: apagar y encender UVD y VCE (solo smu8_multimedia_*, con smu_gcn=ahorro o «acel2d gcn»).
                       "SMU8_MSG_UVD_OFF", "SMU8_MSG_UVD_ON", "SMU8_MSG_VCE_OFF", "SMU8_MSG_VCE_ON"},
              f"solo dieciséis mensajes conocidos al SMU (D637: más los cuatro de UVD/VCE): los dos de actividad (D629) solo leen y los cuatro de la carga del "
              f"microcódigo del GFX (D629) solo los manda smu8_carregar_ucode ({sorted(msgs)})")
    men = trecho(smu8, "int smu8_mensagem", "uint32_t smu8_ler_ind")
    verificar("e->mudo" in men and men.index("SMU8_PRAZO_ANTES") < men.index("SMU8_MSG,"),
              "se espera a que el SMU termine el mensaje anterior antes de escribir (y nada tras un silencio)")
    verificar(not re.search(r"while\s*\([^)]*\)\s*;", smu8) and "esgotado" in smu8, "toda espera del SMU tiene plazo")
    verificar("wr(SMU8_" not in cod and "SMU8_MSG" not in cod.replace("SMU8_MSG_", ""),
              "el driver no escribe el buzón del SMU por su cuenta (solo gcn_smu8.c)")
    i_med1 = cod.index('medir_motor("relojes de la BIOS")')
    i_rob = cod.index("medir_robada();", i_med1)
    i_smu = cod.index("smu_subir()", i_rob)
    verificar(i_med1 < i_rob < i_smu < cod.index('"SCLK alta por el SMU"', i_smu),
              "medida con los relojes de la BIOS, la memoria robada y luego la SCLK alta con su medida")

    # r3c: el microcódigo del CP y del RLC (como el del SDMA: linux-firmware 20241110, SHA-256, tamaño y CRC-32).
    import hashlib
    guion = ler("tools/firmware_amdgpu.sh")
    for n in ("carrizo_pfp.bin", "carrizo_me.bin", "carrizo_ce.bin", "carrizo_rlc.bin"):
        m = re.search(rf"^{re.escape(n)} amdgpu/{re.escape(n)} ([0-9a-f]{{64}})$", guion, re.M)
        p = os.path.join(RAIZ, "firmware", "amdgpu", n)
        verificar(m and os.path.isfile(p) and hashlib.sha256(open(p, "rb").read()).hexdigest() == m.group(1),
                  f"firmware/amdgpu/{n} con el SHA-256 de linux-firmware 20241110")
        verificar(f'"amdgpu/{n}"' in ler("kernel/dispositivos/gcn_sdma.c"), f"{n}: tamaño y CRC-32 en gcn_fw_conhecido")
    verificar("carrizo_mec" not in guion, "el MEC (cómputo, 256 KB) no va: no hace falta para el 3D")
    verificar("carrizo_pfp.bin" in ler("docs/terceros.md"), "docs/terceros.md: el microcódigo del CP")
    pm4 = sem_comentarios(ler("kernel/dispositivos/gcn_pm4.c"))
    rl = pm4[pm4.index("bool gcn_cp_carregar_rlc"):]
    verificar(rl.index("GCN_RLC_F32") < rl.index("carregar_um("), "el RLC solo se carga si su F32 está parado")
    cc = pm4[pm4.index("void gcn_cp_carregar("):pm4.index("bool gcn_cp_carregar_rlc")]
    verificar(cc.index("GCN_CP_ME_CNTL_PARADO") < cc.index("carregar_um("), "el CP se para antes de cargar su microcódigo")

    # r3c: el anillo GFX en el driver (acel_gcn_gfx.c), apagado de serie.
    gfx = sem_comentarios(ler("kernel/dispositivos/acel_gcn_gfx.c"))
    gi = cod[cod.index("static void gfx_iniciar"):cod.index("static void r3_detalle(const char *fase)\n{")]
    verificar("kconf_valor(KC_GFX_GCN)" in gi and "fam->fam != GCN_FAM_CARRIZO" in gi and "if (v != 2 && v != 3 && v != 4)" in gi and
              gi.index("if (v != 2 && v != 3 && v != 4)") < gi.index("gcn_gfx_iniciar("), "el anillo GFX solo en Carrizo y con gfx_gcn=anillo (o triangulo, D634; o 3d, D638)")
    verificar(cod.index("smu_subir()", cod.index("medir_robada();")) < cod.index("gfx_iniciar();"), "el GFX, tras el SDMA y el SMU")
    des = trecho(cod, "static void g_desligar", "static uint32_t bar_mem")
    verificar(des.index("gcn_gfx_parar(") < des.index("gv_soltar();"), "al apagar el 2D, el CP se para antes de soltar la GART")
    ini = gfx[gfx.index("bool gcn_gfx_iniciar"):gfx.index("void gcn_gfx_parar")]
    i_est = ini.index('estado("antes (BIOS)")')
    i_ocup = ini.index("GCN_GRBM_GUI_ATIVO")
    i_fw = ini.index('fw_ler("amdgpu/carrizo_me.bin"')
    i_sav = ini.index("o_me_cntl = me;")
    i_carga = ini.index("gcn_cp_carregar(")
    verificar(i_est < i_ocup < i_fw < i_sav < i_carga, "leer, comprobar que la GPU no está ocupada, el microcódigo y guardar antes de escribir")
    verificar("gcn_fw_conhecido(rel, n, f->crc32)" in gfx, "el microcódigo del CP debe ser el de linux-firmware (tamaño y CRC-32)")
    # D625 (sustituye la revisión de D618): el RLC va antes que el CP, con CG y PG apagados como gfx_v8_0_hw_init, y los
    # reinicios están en gcn_pm4.c: el del RLC (gfx_v8_0_rlc_reset) y el del CP solo si está colgado (gfx_v8_0_soft_reset);
    # nada del SRBM. Los detalles los prueba h623.
    pm4 = sem_comentarios(ler("kernel/dispositivos/gcn_pm4.c"))
    verificar("SRBM_SOFT_RESET" not in gfx and "SRBM_SOFT_RESET" not in pm4 and "GCN_mmGRBM_SOFT_RESET" not in gfx.replace("rd(GCN_mmGRBM_SOFT_RESET)", "") and
              "sr | GCN_GRBM_REINICIO_RLC" in pm4 and "sr & ~GCN_GRBM_REINICIO_RLC" in pm4 and "if (!bits) return;" in pm4,
              "reinicios: el del RLC y el del CP solo si está colgado, nada del SRBM")
    verificar(ini.index("gcn_gfx_relogios_fixar(") < ini.index("gcn_rlc_arrancar(") < ini.index("gcn_cp_carregar(") and
              "gcn_gfx_relogios_devolver(" in gfx, "el RLC se enciende con CG y PG apagados, antes que el CP (y vuelven a lo de la BIOS)")
    verificar(not re.search(r"while\s*\([^)]*\)\s*;", gfx) and "acel_prazo(&pz, PRAZO_MS)" in gfx and "4000000u" in gfx,
              "toda espera del GFX tiene plazo (y la pausa, también un tope de vueltas)")
    verificar("o_rlc_cntl & GCN_RLC_F32" in ini and "if (io->rd(io->ctx, GCN_mmRLC_CNTL) & GCN_RLC_F32) return false;" in pm4,
              "el RLC solo si estaba parado")
    dv = gfx[gfx.index("static void devolver(void)"):gfx.index("static void ligar_anel")]
    verificar(dv.index("parar_cp();") == dv.index("parar_cp") and "o_me_cntl | GCN_CP_ME_CNTL_PARADO" in dv and
              "wr(GCN_mmCP_ME_CNTL, o_me_cntl)" not in dv, "al devolver, el CP queda parado y sus registros como estaban")
    verificar("wr(GCN_mmCP_RB_DOORBELL_CTRL, 0)" in gfx and "wr(GCN_mmCP_INT_CNTL_RING0, 0)" in gfx, "sin doorbell ni interrupciones")
    verificar(ini.index("devolver();") > ini.index("medir_vallas("), "si una prueba falla, todo como estaba")
    # D629 (cuarta prueba): las pruebas 0 y 1 con sus variantes (registro por SET_UCONFIG_REG y WRITE_DATA, memoria, valla
    # y COPY_DATA), cada una con su línea [GPU3D] gcn:.
    verificar("prueba %d%c (%s), %s: %s en %u us" in gfx and "SET_UCONFIG_REG a SCRATCH_REG0" in gfx and
              "WRITE_DATA del ME a la memoria" in gfx and "valla EVENT_WRITE_EOP a la memoria" in gfx and "COPY_DATA de SCRATCH_REG0" in gfx,
              "las pruebas del anillo con su línea [GPU3D] gcn:")
    verificar("origem_mc40" in ler("kernel/inc/acel2d.h") and "gv_retornar, NULL, true }" in cod and "vops->origem_mc40" in ler("kernel/gui/acel2d.c"),
              "la vuelta acepta orígenes de 40 bits del MC solo en los drivers que lo dicen (GCN)")

    # Revisión tras la prueba en el 745 G3 (75 °C con la SCLK fija): modo «libre» y suelo solo con trabajo 3D.
    i_lv = smu8.index("if (modo == SMU8_MODO_LIVRE) {")
    lv = smu8[i_lv:smu8.index("return true;", i_lv)]
    verificar("SMU8_MSG_SOFT_MIN, 0," in lv and "SMU8_MSG_SOFT_MAX, max," in lv and "esperar_nivel" not in lv,
              "libre: DPM encendido y todo el margen al SMU, sin forzar ni esperar nivel")
    pi = smu8[smu8.index("bool smu8_piso"):]
    verificar("!e->tocado || e->mudo || !(e->dpm_antes || e->dpm_ligado)" in pi and "nivel > e->nivel_max" in pi,
              "el suelo solo con la SCLK en nuestras manos, el DPM encendido y sin pasar del máximo")
    verificar("smu_modo != SMU8_MODO_LIVRE || !smu.tocado" in cod, "gcn_smu_carga_3d solo en modo libre")
    verificar('"libre"' in ler("tools/mkimagem.py") and '"libre"' in ler("userland/libsagui/opcoes_kernel.c") and
              re.search(r'"smu_gcn",\s*KC_SMU_GCN,\s*KCONF_LISTA,\s*CAB_GCN_SMU,\s*0,\s*1, 1, [45] \}', ler("kernel/nucleo/kconf.c")),
              "smu_gcn=libre en kconfig, mkimagem y opcoes_kernel")

    # Interruptores.
    verificar(re.search(r'"smu_gcn",\s*KC_SMU_GCN,\s*KCONF_LISTA,\s*CAB_GCN_SMU', ler("kernel/nucleo/kconf.c")) and
              "KC_SMU_GCN" in ler("kernel/inc/kconf.h"), "kconfig smu_gcn")
    verificar("#define CAB_GCN_SMU" in ler("kernel/inc/bootinfo.h") and re.search(r"CAB_GCN_SMU\s+170", ler("kernel/inc/bootinfo.h")),
              "byte 170 de la cabecera")
    mk = ler("tools/mkimagem.py")
    verificar("--smu-gcn" in mk and '"alto"' in mk and '"dpm"' in mk, "mkimagem.py --smu-gcn no|alto|dpm")
    verificar('"smu_gcn"' in ler("userland/libsagui/opcoes_kernel.c"), "texto de la opción en opcoes_kernel.c")
    verificar(re.search(r'"gfx_gcn",\s*KC_GFX_GCN,\s*KCONF_LISTA,\s*CAB_GCN_GFX', ler("kernel/nucleo/kconf.c")) and
              re.search(r"CAB_GCN_GFX\s+171", ler("kernel/inc/bootinfo.h")) and "--gfx-gcn" in mk and '"gfx_gcn"' in ler("userland/libsagui/opcoes_kernel.c"),
              "kconfig gfx_gcn (byte 171, mkimagem --gfx-gcn, opcoes_kernel)")

    # Documentos.
    dec = ler("docs/decisoes.md")
    verificar("## D618" in dec and "r3a" in dec and "r3b" in dec and "r3c" in dec, "D618 con las tres fases")
    verificar("D618" in ler("docs/gpus.md") and "[GCN-SMU]" in ler("docs/gpus.md"), "docs/gpus.md: qué mirar en el 745 G3")
    verificar("D618" in ler("docs/gpu3d.md"), "docs/gpu3d.md: el plan del 3D de GCN 1.2")
    verificar("`smu_gcn`" in ler("docs/kconfig.md"), "docs/kconfig.md")
    verificar("D618" in ler("docs/terceros.md"), "docs/terceros.md: las referencias de la r3")


def unidad():
    os.makedirs(DIR, exist_ok=True)
    exe = os.path.join(DIR, "gcn3d_unidad")
    disp = os.path.join(RAIZ, "kernel", "dispositivos")
    fontes = [os.path.join(RAIZ, "tests", "gcn3d_unidad.c")] + [os.path.join(disp, f) for f in (
        "gcn_gart.c", "gcn_smu8.c", "gcn_sdma.c", "gcn_dma.c", "r600_dma_pacotes.c", "gcn_pm4.c", "gcn_isa.c")]
    r = subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-DR600_ANFITRION", "-I", os.path.join(RAIZ, "kernel", "inc"),
                        "-o", exe] + fontes, capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, "la prueba de unidad compila sin avisos\n" + r.stderr)
    r = subprocess.run([exe, os.path.join(RAIZ, "firmware", "amdgpu")], capture_output=True, text=True)
    print("   ", r.stdout.strip().replace("\n", "\n    "))
    verificar(r.returncode == 0 and "todo bien" in r.stdout, "GART, copias, SMU simulado, ISA frente a LLVM, PM4 y microcódigo del CP dan lo esperado")


def std():
    import h161_acel2d as h161
    img = imagem_de_teste("", ["--vesa"])
    with Maquina("h616s", "ide", imagem=img) as m:
        h161.arrancar(m)
        s = m.serial()
        verificar(re.search(r"\[ACEL2D\] CPU: la tarjeta 1234:1111 no es de una familia con acelerador", s),
                  "-vga std: la CPU, como antes")
        out = m.comando("kconfig", 30)
        verificar(re.search(r"smu_gcn\b", out) and re.search(r"gfx_gcn\b", out), f"`kconfig` lista smu_gcn y gfx_gcn: {out[-400:]!r}")
        # Revisión (745 G3: «kconfig smu_gcn=alto» decía «fuera de rango»): el kconfig del sistema conoce los nombres.
        out = m.comando("kconfig smu_gcn=libre gfx_gcn=anillo; kconfig", 30)
        verificar("fuera de rango" not in out and re.search(r"smu_gcn\b.*libre", out) and re.search(r"gfx_gcn\b.*anillo", out),
                  f"kconfig acepta smu_gcn=libre y gfx_gcn=anillo por su nombre: {out[-500:]!r}")
        out = m.comando("kconfig smu_gcn=alto; kconfig smu_gcn=dpm; kconfig smu_gcn=no; kconfig gfx_gcn=no; "
                        "kconfig smu_gcn=defecto gfx_gcn=defecto", 30)
        verificar("fuera de rango" not in out and "no vale" not in out, f"alto, dpm, no y defecto también: {out[-400:]!r}")
        out = m.comando("acel2d probar --detalle", 60)
        s = m.serial()
        verificar("gcnsdma" not in s and "GCN-SMU" not in s and "GCN-SMU" not in out and "[GPU3D] gcn" not in s, "ni el SDMA, ni el SMU, ni el CP se tocan")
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
