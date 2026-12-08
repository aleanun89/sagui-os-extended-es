#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H607 (D608) - 2D por el SDMA de las Radeon GCN 1.1-1.2 (Bonaire, Hawaii, Kaveri, Kabini,
Mullins, Tonga, Fiji, Carrizo, Stoney), con el microcódigo de linux-firmware.

QEMU no emula ninguna Radeon: aquí se comprueba que el driver está bien enganchado y es
prudente, la lógica pura en el PC (con un SDMA de software) y que con las tarjetas que
QEMU sí emula nada cambia. Lo demás, en el HP EliteBook 745 G3 (docs/gpus.md).

  fuentes  sin QEMU: filas de la tabla común y familias; el microcódigo (archivos, SHA-256,
           licencia, Makefile, initramfs, terceros.md); reglas de seguridad del driver
           (modelo y microcódigo comprobados antes de tocar nada, interruptor antes de leer
           el firmware, SRBM_SOFT_RESET solo se lee, sin SDMA 1, sin interrupciones ni
           doorbell, relojes y energía solo leídos, bus maestro solo en dedicadas, toda
           espera con plazo, al apagar se para el motor); interruptores (kconfig, mkimagem,
           Configuración, ABI); documentos (D608 con el plan de la r3, gpus.md, ROADMAP,
           kconfig.md);
  unidad   en el PC (tests/gcn_sdma_unidad.c): paquetes campo a campo con las macros de
           Linux, cabecera del microcódigo con los archivos de verdad y copias estropeadas,
           detección por PCI, controladores de DCE 8/10/11 y el SDMA de software;
  std      -vga std con --sin-sdma-gcn: la CPU como siempre, ninguna línea del driver,
           `kconfig` lista sdma_gcn en «no» y el initramfs de la imagen lleva el microcódigo.

Uso: h607_gcn_sdma.py [fuentes] [unidad] [std]
"""
import hashlib
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, FalhaTeste, verificar, imagem_de_teste, RAIZ, SAIDA  # noqa: E402

DIR = os.path.join(SAIDA, "h607")
FW = ["carrizo_sdma.bin", "carrizo_sdma1.bin", "stoney_sdma.bin", "tonga_sdma.bin", "fiji_sdma.bin",
      "bonaire_sdma.bin", "hawaii_sdma.bin", "kaveri_sdma.bin", "kabini_sdma.bin", "mullins_sdma.bin"]


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8") as f:
        return f.read()


def sem_comentarios(s):
    return re.sub(r"/\*.*?\*/", "", s, flags=re.S)


def fuentes():
    comum = ler("kernel/gui/acel2d.c")
    filas = re.findall(r"\{\s*0x1002,\s*0x([0-9A-Fa-f]{4}),\s*0x([0-9A-Fa-f]{4}),\s*&acel_gcn_sdma,\s*(\d+),\s*\"([^\"]+)\"", comum)
    nomes = " ".join(f[3] for f in filas)
    verificar(len(filas) == 9 and all(f[2] in ("11", "12") for f in filas), f"9 filas por el SDMA en la tabla común ({len(filas)})")
    for fam in ("Bonaire", "Hawaii", "Kaveri", "Kabini", "Mullins", "Tonga", "Fiji", "Carrizo", "Stoney"):
        verificar(fam in nomes, f"fila de {fam}")
    verificar(any(int(a, 16) <= 0x9874 <= int(b, 16) and g == "12" for a, b, g, _ in filas), "1002:9874 (PRO A8-8600B) cae en Carrizo, gen. 12")
    verificar(re.search(r"0x67C0,\s*0x67DF,\s*&acel_gcn,\s*12", comum) and re.search(r"0x6860,\s*0x687F,\s*&acel_gcn,\s*13", comum),
              "Polaris y Vega siguen en acel_gcn (solo diagnóstico, v11)")
    conf = re.search(r"confirmadas\[\]\s*=\s*\{(.*?)\};", comum, re.S).group(1)
    verificar(not re.search(r"0x(9874|98E4|13[0-9A-F]{2}|98[3-5][0-9A-F]|66[45][0-9A-F]|67[AB][0-9A-F]|69[23][0-9A-F]|730[0F])\b",
                            sem_comentarios(conf)), "ninguna GCN 1.1-1.2 en «confirmadas»: autoprueba completa")

    # El microcódigo: archivos, SHA-256 de tools/firmware_amdgpu.sh, licencia, Makefile, initramfs, terceros.
    guion = ler("tools/firmware_amdgpu.sh")
    for n in FW + ["LICENSE.amdgpu.txt"]:
        m = re.search(rf"^{re.escape(n)} \S+ ([0-9a-f]{{64}})$", guion, re.M)
        p = os.path.join(RAIZ, "firmware", "amdgpu", n)
        verificar(m and os.path.isfile(p) and hashlib.sha256(open(p, "rb").read()).hexdigest() == m.group(1),
                  f"firmware/amdgpu/{n} con el SHA-256 de linux-firmware 20241110")
    verificar("ETIQUETA=20241110" in guion, "etiqueta fija de linux-firmware")
    mk = ler("Makefile")
    verificar("FIRMWARE_AMDGPU := $(wildcard firmware/amdgpu/*.bin) firmware/amdgpu/LICENSE.amdgpu.txt" in mk and
              re.search(r"ifeq \(\$\(SEM_FIRMWARE\),1\)\nFIRMWARE_RAMDISK :=\nFIRMWARE_RADEON :=\nFIRMWARE_AMDGPU :=", mk) and
              '"$$d/lib/firmware/amdgpu"' in mk, "Makefile: /lib/firmware/amdgpu, fuera con SEM_FIRMWARE=1")
    verificar('os.path.join(a.rootfs, "lib", "firmware", "amdgpu")' in ler("tools/mkinitramfs.py"),
              "el initramfs lleva el microcódigo (el 2D lo lee antes de montar la raíz)")
    ter = ler("docs/terceros.md")
    verificar("Microcódigo del SDMA de las Radeon GCN 1.1-1.2" in ter and "SDMA de las Radeon GCN 1.1-1.2" in ter and "D608" in ter,
              "docs/terceros.md: el microcódigo y las referencias")

    # El driver.
    puro = sem_comentarios(ler("kernel/dispositivos/gcn_sdma.c"))
    cod = sem_comentarios(ler("kernel/dispositivos/acel_gcn_sdma.c"))
    verificar("SDMA_FILL_DW" in puro and "0x8000u" in ler("kernel/inc/gcn_sdma.h"), "CONSTANT_FILL de palabras de 32 bits")
    verificar("gcn_fw_conhecido" in puro and "0xC438A53Cu" in puro, "tamaño y CRC-32 de linux-firmware en la tabla")
    i_mod = cod.index("gcn_sdma_do_modelo(d->modelo)")
    i_kc = cod.index("CAB_ACEL_SIN_SDMA_GCN", i_mod)
    i_fw = cod.index("firmware_ramdisk(fam->fw", i_mod)
    i_an = cod.index("gcn_fw_analisar(bfw", i_mod)
    i_con = cod.index("if (!conhecido)", i_mod)
    i_map = cod.index("janela_mapear_tipo(mmio_fis", i_mod)
    i_wr = cod.index("wr(", i_mod)
    i_pci = cod.index("pci_escreve32(d, 0x04", i_mod)
    i_load = cod.index("wr(SDMA_UCODE_DATA", i_mod)
    i_on = cod.index("ligar_anel(ib);", i_mod)
    verificar("cntl_rb | RB_ENABLE" in cod[cod.index("static void ligar_anel"):cod.index("static int provar_motor")],
              "el anillo se enciende en ligar_anel")
    verificar(i_mod < i_kc < i_fw < i_an < i_con < i_map < i_wr,
              "modelo, interruptor y microcódigo (analizado y conocido) antes de mapear o escribir nada")
    verificar(i_con < i_pci < i_load < i_on, "el bus maestro y la carga, después de todas las comprobaciones")
    verificar("!fam->apu &&" in cod[i_pci - 80:i_pci], "el bus maestro solo se apaga en las dedicadas")
    verificar(not re.search(r"wr\(SRBM_SOFT_RESET", cod) and "rd(SRBM_SOFT_RESET)" in cod and "SOFT_RESET_SDMA" in cod,
              "SRBM_SOFT_RESET solo se lee y se comprueba")
    verificar(not re.search(r"wr\(SDMA_(CLK_CTRL|POWER_CNTL|TILING_CONFIG)", cod), "relojes, energía y mosaico solo se leen")
    verificar(not re.search(r"0xD[89A-F][0-9A-Fa-f]{2}\b", cod), "el SDMA 1 (0xD800) no se toca")
    verificar(not re.search(r"\b(irq\w*|msi\w*|pci_msi\w*)\b", cod, re.I) and "SDMA_CNTL_TRAP" in cod, "sin interrupciones")
    verificar("o_doorbell & ~DOORBELL_ENABLE" in cod and "o_poll & ~1u" in cod, "sin doorbell ni sondeo del puntero")
    verificar("vm0 & 1" in cod and "rb & RB_ENABLE" in cod and "st2 & SRBM2_SDMA_OCUPADO" in cod and "0xFFFFFFFFu" in cod,
              "memoria virtual apagada, anillo apagado, motor libre y que responda")
    verificar("acel_prazo(&" in cod and not re.search(r"while\s*\([^)]*\)\s*;", cod), "toda espera tiene plazo")
    verificar("parar_motor();" in cod[cod.index("static void g_desligar"):] and "wr(SDMA_F32_CNTL, o_f32)" in cod,
              "al apagar se para el motor y se deja como estaba")
    verificar("usar_encher = bem" in cod and "prueba 4, COPY lineal" in cod, "las cuatro pruebas del motor, una por una")
    verificar("acel_gcn_sdma" in ler("kernel/inc/acel2d.h"), "declarado en acel2d.h")
    # Revisión del depurador (2026-12-02): por UEFI la memoria sale de CONFIG_MEMSIZE (sin VBE el anillo no cabía
    # nunca); en una APU con el bus maestro apagado, si la prueba del anillo falla, se enciende y se repite una vez;
    # cualquier fallo de las pruebas para el motor y copia la CPU.
    verificar(re.search(r"t->memoria <= t->pitch \* \(uint32_t\)t->alt && memsize >= \(16u << 20\)", cod) and
              "memsize - (1u << 20)" in cod, "por UEFI (sin VBE) la zona del SDMA sale de CONFIG_MEMSIZE menos 1 MB")
    i_rep = cod.index("if (r == 1 && fam->apu && !(cmd & 0x04))")
    verificar(cod.index("parar_motor();", i_rep) < cod.index("pci_escreve32(d, 0x04, (cmd & 0xFFFFu) | 0x06u)", i_rep) <
              cod.index("ligar_anel(ib);", i_rep) < cod.index("provar_motor(m, nm)", i_rep),
              "APU: bus maestro encendido solo tras fallar la prueba del anillo, con el motor parado, y una sola repetición")
    verificar(cod.count("provar_motor(m, nm)") == 3 and "if (r) {" in cod[i_rep:], "si las pruebas fallan, g_iniciar devuelve false")
    # Revisión de velocidad (2026-12-03, 745 G3: GPU 896 us frente a CPU 339 us). El puntero de lectura no se relee
    # en cada paquete; el anillo va en WC con vuelta a UC si así no pasa las pruebas (vaciado con SFENCE antes del
    # puntero de escritura); la subventana solo tras su prueba con márgenes; medida y cuentas en el registro.
    res = cod[cod.index("static bool reservar"):cod.index("static bool pacote")]
    verificar("livre_anel >= pede" in res and res.index("livre_anel >= pede") < res.index("livre()"),
              "reservar: el puntero de lectura solo se relee si lo que ya se sabe libre no basta")
    verificar("if (livre_anel) livre_anel--;" in cod and "livre_anel = 0;" in cod[cod.index("static void limpar_area"):],
              "emitir descuenta lo libre; limpar_area obliga a leer el puntero")
    vac = cod[cod.index("static void hdp_vaciar"):cod.index("static void hdp_invalidar")]
    verificar('if (anel_wc) __asm__ volatile("sfence"' in vac and vac.index("sfence") < vac.index("wr(HDP_MEM_COHERENCY_FLUSH"),
              "con el anillo en WC, SFENCE antes del vaciado del HDP (y este antes del puntero de escritura)")
    verificar("janela_mapear_tipo(fis, RING_BYTES, PG_PWT)" in cod and "wc_ativo() && wc_via()[0] == 'P'" in cod and
              "janela_mapear_tipo(area_fis, tam, PG_PCD | PG_PWT)" in cod, "anillo en WC solo con la PAT de wc.c; control sin caché")
    i_wc = cod.index("if (r && anel_wc) {")
    verificar(cod.index("parar_motor();", i_wc) < cod.index("mapear_anel(fis, false)", i_wc) < cod.index("ligar_anel(ib);", i_wc) <
              cod.index("provar_motor(m, nm)", i_wc), "anillo en WC con las pruebas fallidas: motor parado, UC y una repetición")
    pm = cod[cod.index("static int provar_motor"):cod.index("static void medir_motor")]
    verificar("usar_janela = erros == 0;" in pm and "CTRL_JAN_FIM" in pm and "prueba 5, COPY_LINEAR_SUB_WINDOW" in pm,
              "prueba 5: la subventana se usa solo si da lo esperado y todo lo demás de la página sigue a 0")
    verificar("usar_janela ? gcn_copiar_ret_janela(" in cod and "usar_janela = false;" in cod[cod.index("static void limpar_area"):],
              "las copias van por subventana solo tras la prueba 5")
    verificar(cod.index("medir_motor(\"relojes de la BIOS\");") > cod.index("if (r) {", i_wc) and "gcnsdma: medida:" in cod and "cuentas (%s)" in cod and
              'contas("al apagar")' in cod and "contas(fase);" in cod, "medida tras las pruebas; cuentas en --detalle y al apagar")
    verificar(not re.search(r"wr\(SDMA_(CLK_CTRL|POWER_CNTL)|SMU_MP1|SMC_IND", cod), "la revisión no toca relojes, energía ni el SMU")
    # Segunda prueba en el 745 G3: la medida no salía (COPY de 2 MB > SDMA_MAX_BYTES, paquete 0 sin aviso).
    mm = cod[cod.index("static void medir_motor"):cod.index("static bool mapear_anel")]
    verificar("if (n > (1u << 20)) n = 1u << 20;" in mm and (1 << 20) <= 0x1FFFE0 and mm.count("medida_falha(") >= 8 and
              "medir_franjas(" in mm, "la medida cabe en un paquete y cada salida antes de tiempo deja una línea")
    ac = ler("kernel/gui/acel2d.c")
    verificar("#define RONDAS_VELOC 3" in ac and "comparar_velocidade_1(ram, &veloc_gpu[r], &veloc_cpu[r])" in ac and
              "la mejor de %d" in ac, "la medida de velocidad de la capa común: 3 rondas alternas, la mejor de cada una")
    # Modo mixto (tercera prueba en el 745 G3: copias del SDMA a ~3,5 GB/s, rellenos a ~8,7, CPU por WC ~5,6).
    verificar("if (ok && lenta && !pode_volcado && drv->preencher) {" in ac and "acel_decidir_modo(us_gpu_boot, us_cpu_boot, pode_volcado, rel_medidos, us_rel_boot)" in ac,
              "los rellenos solo se miden con las copias lentas y sin volcado; decide acel_decidir_modo")
    verificar("bool acel2d_ativo(void) { return ativo && !copias_cpu && !so_rellenos; }" in ac and
              "if (!ativo || copias_cpu || so_rellenos) return false;" in ac and "modo mixto, rellenos por la GPU" in ac,
              "en modo mixto las copias van por la CPU y el resto del sistema ve el 2D en la CPU")
    vd = ler("kernel/dispositivos/video.c")
    verificar(vd.count("acel2d_modo_mixto()") == 2 and "cursor_depois_da_gpu(x, y, x1 - x, y1 - y, 0, 0)" in vd,
              "video.c: solo video_retangulo y video_rolar usan el modo mixto (con el cursor redibujado)")
    ins = ler("userland/programas/instalar.c")
    verificar("p->home_vieja_ini >= p->ext_ini + (2 + ult) * MB" in ins and "(3 + ult)" not in ins and
              "mb_raiz_minimo()" in ins, "instalar: la /home conservada deja 2 MB de EBR delante (no 3) y la raíz se ajusta al hueco")

    # Interruptores.
    verificar('"sdma_gcn",           KC_SDMA_GCN,' in ler("kernel/nucleo/kconf.c") and "KC_SDMA_GCN,                     /* v8.5.9r2 (D608): 21 */" in ler("kernel/inc/kconf.h"),
              "kconfig sdma_gcn en el hueco 21")
    verificar("#define CAB_ACEL_SIN_SDMA_GCN    0x80" in ler("kernel/inc/bootinfo.h"), "bit 7 de CAB_ACEL_OPC")
    verificar("--sin-sdma-gcn" in ler("tools/mkimagem.py") and "0x80 if a.sin_sdma_gcn" in ler("tools/mkimagem.py"), "mkimagem.py --sin-sdma-gcn")
    verificar("unsigned int gcn_sdma;" in ler("kernel/inc/abi.h") and "v->gcn_sdma = placa && placa->drv == &acel_gcn_sdma" in comum,
              "INFO_ACEL2D dice si la tarjeta va por el SDMA")
    cfg = ler("userland/programas/configuracion.c")
    verificar("if (ac2.gcn_sdma)" in cfg and '"sdma_gcn"' in cfg, "Configuración > Aceleración gráfica: casilla del SDMA (solo con esas tarjetas)")
    verificar('"sdma_gcn"' in ler("userland/libsagui/opcoes_kernel.c"), "texto de la opción en opcoes_kernel.c")

    # Documentos.
    dec = ler("docs/decisoes.md")
    verificar("## D608" in dec and "### Siguiente paso: r3" in dec, "D608 con el plan de la r3")
    gpus = ler("docs/gpus.md")
    verificar("🟡 **v8.5.9r2, 2D por SDMA, sin probar en hardware**" in gpus and "HP EliteBook 745 G3" in gpus and
              "### GCN 1.1-1.2 por el SDMA (D608" in gpus, "docs/gpus.md: fila y qué probar en el 745 G3")
    rm = ler("docs/ROADMAP.md")
    verificar("| **v8.5.9r2** |" in rm and "| **v8.5.9r3** (plan, tras probar la r2 en el 745 G3) |" in rm, "ROADMAP: r2 y plan de la r3")
    verificar("`sdma_gcn`" in ler("docs/kconfig.md"), "docs/kconfig.md")


def unidad():
    os.makedirs(DIR, exist_ok=True)
    exe = os.path.join(DIR, "gcn_sdma_unidad")
    r = subprocess.run(["gcc", "-O2", "-Wall", "-Wextra", "-DR600_ANFITRION", "-I", os.path.join(RAIZ, "kernel", "inc"), "-o", exe,
                        os.path.join(RAIZ, "tests", "gcn_sdma_unidad.c"),
                        os.path.join(RAIZ, "kernel", "dispositivos", "gcn_sdma.c"),
                        os.path.join(RAIZ, "kernel", "dispositivos", "gcn_dma.c"),
                        os.path.join(RAIZ, "kernel", "dispositivos", "r600_dma_pacotes.c")],
                       capture_output=True, text=True)
    verificar(r.returncode == 0 and "warning" not in r.stderr, "la prueba de unidad compila sin avisos\n" + r.stderr)
    r = subprocess.run([exe, os.path.join(RAIZ, "firmware", "amdgpu")], capture_output=True, text=True)
    print("   ", r.stdout.strip().replace("\n", "\n    "))
    verificar(r.returncode == 0 and "todo bien" in r.stdout,
              "paquetes, microcódigo, detección, controladores y el SDMA de software dan lo mismo que la CPU")


def std():
    ini = os.path.join(RAIZ, "build", "initramfs.sgfs")
    if os.path.isfile(ini):
        with open(ini, "rb") as f:
            d = f.read()
        verificar(b"lib/firmware/amdgpu/carrizo_sdma.bin" in d and b"lib/firmware/amdgpu/LICENSE.amdgpu.txt" in d,
                  "el initramfs de la imagen lleva el microcódigo de Carrizo y la licencia")
    import h161_acel2d as h161
    img = imagem_de_teste("", ["--vesa", "--sin-sdma-gcn"])
    with Maquina("h607s", "ide", imagem=img) as m:
        h161.arrancar(m)
        s = m.serial()
        verificar(re.search(r"\[ACEL2D\] CPU: la tarjeta 1234:1111 no es de una familia con acelerador", s),
                  "-vga std: la CPU, como antes")
        out = m.comando("kconfig", 30)
        verificar(re.search(r"sdma_gcn\b.*\bno\b", out), f"`kconfig` lista sdma_gcn en «no» (--sin-sdma-gcn): {out[-400:]!r}")
        out = m.comando("acel2d probar --detalle", 60)
        s = m.serial()
        verificar("gcnsdma" not in s and "gcnsdma" not in out, "el driver no se toca (ni con --detalle)")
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
