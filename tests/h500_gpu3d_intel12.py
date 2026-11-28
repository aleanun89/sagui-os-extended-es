# SPDX-License-Identifier: GPL-2.0-or-later
"""H500 (D500) - 3D por la GPU en Intel Gen12 (Tiger Lake, Xe-LP; la Iris Xe 8086:9a49) con el driver de
Gen9 (gpu3d_intel9, D438): EXPERIMENTAL, apagado hasta «gpu3d probar».

QEMU no emula ninguna GPU de Intel: nada de aquí ejecuta el driver contra una tarjeta (eso se prueba en el
portátil del mantenedor, docs/gpu3d.md «Intel Gen12 (Xe-LP)»). Lo que se comprueba:

  unidad   en el PC: tests/intel12_3d_unidad.c (el ensamblador de Gen12 contra instrucciones emitidas por Mesa,
           los sombreadores de Gen12 iguales a los de Gen9 instrucción a instrucción y con las reglas de SWSB,
           la tanda de Gen12 recorrida con las longitudes de gen12.xml y los workarounds de Tiger Lake), también
           con ASan/UBSan; y la de Gen9 (tests/intel9_3d_unidad.c), que no debe cambiar;
  fuentes  sin QEMU: la capa deja Gen12 apagada y marcada EXPERIMENTAL; el driver sigue mirando el modelo exacto
           antes de leer la tarjeta, niega las BAR por encima de 4 GB con su motivo, manda por ELSQ en Gen11+,
           usa el modo sin anillo heredado, las MOCS globales y el PAT de Gen12, y al agotarse un plazo deja en el
           log el anillo alrededor de HEAD;
  docs     D500, docs/gpu3d.md, docs/gpus.md y docs/terceros.md.

Uso: h500_gpu3d_intel12.py [unidad] [fuentes] [docs]
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import FalhaTeste, verificar, RAIZ  # noqa: E402

DIR = os.path.join(RAIZ, "build", "h500")
DRIVER = "kernel/dispositivos/gpu3d_intel9.c"
PACOTES = "kernel/dispositivos/intel9_3d_pacotes.c"


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8") as f:
        return f.read()


def sin_comentarios(s):
    return re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", s, flags=re.S))


def funcion(codigo, nome):
    i = codigo.index(nome)
    j = codigo.index("\n}\n", i)
    return codigo[i:j]


def unidad():
    os.makedirs(DIR, exist_ok=True)
    inc = ["-DINTEL9_ANFITRION", "-I", os.path.join(RAIZ, "kernel", "inc")]
    for fonte in ("intel12_3d_unidad", "intel9_3d_unidad"):
        fontes = [os.path.join(RAIZ, "tests", fonte + ".c"), os.path.join(RAIZ, PACOTES)]
        for nome, flags in ((fonte, ["-O2", "-Wall", "-Wextra", "-Werror"]),
                            (fonte + "_asan", ["-O1", "-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all"])):
            exe = os.path.join(DIR, nome)
            r = subprocess.run(["gcc"] + flags + inc + ["-o", exe] + fontes + ["-lm"], capture_output=True, text=True)
            verificar(r.returncode == 0, f"{nome} compila\n" + r.stderr)
            r = subprocess.run([exe], capture_output=True, text=True)
            print("   ", (r.stdout + r.stderr).strip().replace("\n", "\n    "))
            verificar(r.returncode == 0 and "todo bien" in r.stdout, f"{nome}: todo bien")


def fuentes():
    drv = sin_comentarios(ler(DRIVER))
    capa = sin_comentarios(ler("kernel/gui/gpu3d.c"))
    ini = capa[capa.index("void gpu3d_iniciar(void)"):capa.index("const char *gpu3d_resumo")]
    g12 = ini[ini.index("d2 == &acel_intel_exec && geracao == 12"):]
    g12 = g12[:g12.index("} else if (d2 == &acel_r600")]
    verificar("drv = &gpu3d_intel9;" in g12 and "estado = GPU3D_APAGADO;" in g12 and "pedido == GPU3D_CAB_INTEL" in g12 and
              g12.count("EXPERIMENTAL") == 2, "la Gen12 arranca apagada y marcada EXPERIMENTAL: solo «gpu3d probar/encender» o --gpu3d=intel")
    verificar("geracao == 11" not in ini, "Gen11 sigue sin driver 3D")
    ini9 = funcion(drv, "static int i9_iniciar(")
    verificar(ini9.index("intel_variante_exec(d->modelo") < ini9.index("geracao != 9 && geracao != 12") < ini9.index("pci_le32(d, 0x10)"),
              "mira la lista exacta de IDs y la generación (9 o 12) antes de leer los BAR")
    verificar("(uint64_t)pci_le32(d, 0x14) << 32" in ini9 and "(uint64_t)pci_le32(d, 0x1C) << 32" in ini9 and
              "paginacao_limite_endereco()" in ini9 and ini9.index("D510: sin PAE") < ini9.index("janela_mapear_tipo("),
              "lee las BAR de 64 bits enteras y, si no se pueden mapear (sin PAE o fuera de MAXPHYADDR), lo dice antes de mapear nada (D510)")
    verificar("t->fb_fis64" in ini9 and "uint64_t cpu_fis = fb + z_off" in ini9 and "static uint64_t mmio_fis" in drv,
              "la pantalla, el MMIO y la apertura se llevan en 64 bits")
    a2d = sin_comentarios(ler("kernel/gui/acel2d.c"))
    alta = a2d[a2d.index("if (video_fb_alto()) {"):]
    alta = alta[:alta.index("return;")]
    verificar("tela_alta_identificar()" in alta and "drv =" not in alta and "->iniciar(" not in alta,
              "con la pantalla por encima de 4 GB el 2D solo apunta la tarjeta: no elige ni inicia ningún driver")
    verificar("alta_placa->drv == &acel_intel_exec" in funcion(a2d, "bool acel2d_placa("),
              "y solo el 3D de Intel Gen9-12 (que sabe de BAR de 64 bits) puede preguntar por ella")
    env = funcion(drv, "static void enviar_metade(")
    verificar("intel_envio_seq(desc, gen >= 11, off, val)" in env and "wr(RCS + EX_RING_ELSQ_CTRL, EX_EL_CTRL_LOAD)" in env,
              "Gen11+ manda por la cola ELSQ y EXECLIST_CONTROL (como el 2D, D434)")
    verificar("gen >= 11 ? EX_GFX_MODE_SEM_LEGADO : EX_GFX_MODE_LISTA" in ini9, "modo execlists de Gen11+ (sin el modo heredado)")
    verificar("MOCS_GLOBAL12" in drv and "PAT4_GEN12" in drv and "reg_mocs(0)" in ini9 and "reg_pat4()" in ini9 and
              "0xC800u, 0x1u" not in ini9, "MOCS globales (0x4000) y PAT por índice (0x4810) en Gen12")
    verificar("pci_le32(d, gen >= 11 ? 0xC0 : 0x5C)" in drv and "intel_robada9(gen, gmch, bsm, bsm_hi" in drv,
              "la base de la memoria robada de Gen11+ se lee de 0xC0/0xC4 (64 bits)")
    verificar("i9_passo_est12(larg)" in drv, "el esténcil de Gen12 se reserva en mosaico Y")
    esp = funcion(drv, "static bool esperar_tanda(")
    verificar(esp.count("log_anel(") == 2 and "static void log_anel(" in drv, "con el plazo agotado o un error, el anillo alrededor de HEAD va al log")
    anel = funcion(drv, "static void log_anel(")
    verificar(" wr(" not in anel and "] =" not in anel, "log_anel solo lee")
    whiles = len(re.findall(r"\bwhile\s*\(", drv)) + len(re.findall(r"for\s*\(\s*;\s*;\s*\)", drv))
    plazos = len(re.findall(r"prazo_vencido\(", drv))
    verificar(plazos >= whiles, f"cada bucle de espera sigue con su plazo ({whiles} bucles, {plazos} comprobaciones)")
    verificar("0x941" not in drv.lower() and "gdrst" not in drv.lower(), "nunca reinicia la GPU")
    escritas = re.findall(r"\bwr\(([^,]+),", drv)
    malas = [e for e in escritas if re.match(r"\s*(0x[67][0-9A-Fa-f]{4}\b|INTEL_DSP|INTEL_STOLEN|0x9424|0x13)", e)]
    verificar(not malas, f"no escribe registros de la pantalla, del reloj ni de energía ({len(escritas)} escrituras)")
    verificar("SPDX-License-Identifier: GPL-2.0-or-later" in ler("tests/intel12_3d_unidad.c"), "tests/intel12_3d_unidad.c lleva su SPDX")


def docs():
    verificar("## D500." in ler("docs/decisoes.md"), "la decisión D500 está en docs/decisoes.md")
    guia = ler("docs/gpu3d.md")
    verificar(re.search(r"^### Intel Gen12 \(Xe-LP\)", guia, re.M) and "gpu3d probar --detalle" in guia, "docs/gpu3d.md: sección de Gen12 y qué probar")
    verificar("D500" in ler("docs/gpus.md") and "9a49" in ler("docs/gpus.md"), "docs/gpus.md dice el 3D de Gen12 (D500)")
    verificar("D500" in ler("docs/terceros.md"), "docs/terceros.md registra las referencias de Gen12")


def main():
    partes = sys.argv[1:] or ["unidad", "fuentes", "docs"]
    for p in partes:
        print(f"== {p}")
        {"unidad": unidad, "fuentes": fuentes, "docs": docs}[p]()
    print("H500 OK")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except FalhaTeste as e:
        print("FALHOU:", e)
        sys.exit(1)
