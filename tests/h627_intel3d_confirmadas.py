# SPDX-License-Identifier: GPL-2.0-or-later
"""H627 (D630) - 3D activo por defecto en las Intel ya probadas en hardware.

QEMU no emula ninguna GPU de Intel: aquí no se ejecuta el driver (eso se prueba en el Dell UHD 620 y en el Fujitsu
U7411 con «gpu3d probar»). Lo que se comprueba en las fuentes:

  fuentes  kernel/gui/gpu3d.c tiene la lista intel3d_confirmadas con 8086:9a49 y 8086:3ea0 (y nada más sin revisar);
           en Gen9 y en Gen12 una tarjeta confirmada queda GPU3D_SIN_PROBAR (se prueba con el primer uso) y las demás
           siguen GPU3D_APAGADO; --gpu3d=intel se mira antes; al arrancar no se inicia ningún driver; el modo seguro y
           --gpu3d=no siguen teniendo prioridad (se deciden antes de mirar la tarjeta);
  docs     D630 en docs/decisoes.md, docs/gpu3d.md y docs/gpus.md.

Uso: h627_intel3d_confirmadas.py [fuentes] [docs]
"""
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import FalhaTeste, verificar, RAIZ  # noqa: E402

CONFIRMADAS = {(0x8086, 0x9A49), (0x8086, 0x3EA0)}


def ler(rel):
    with open(os.path.join(RAIZ, rel), encoding="utf-8") as f:
        return f.read()


def sin_comentarios(s):
    return re.sub(r"//[^\n]*", "", re.sub(r"/\*.*?\*/", "", s, flags=re.S))


def rama(ini, cabeza):
    r = ini[ini.index(cabeza):]
    return r[:r.index("} else if (d2 == &acel_r600")]


def fuentes():
    capa = sin_comentarios(ler("kernel/gui/gpu3d.c"))
    m = re.search(r"intel3d_confirmadas\[\]\s*=\s*\{(.*?)\};", capa, re.S)
    verificar(m is not None, "gpu3d.c tiene la lista intel3d_confirmadas")
    pares = {(int(a, 16), int(b, 16)) for a, b in re.findall(r"\{\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*\}", m.group(1))}
    verificar(pares == CONFIRMADAS, f"la lista es exactamente Iris Xe 8086:9a49 y UHD 620 8086:3ea0 (hay {sorted(pares)})")
    verificar(re.search(r"static bool intel3d_confirmada\(const pci_disp_t \*d\)", capa) is not None and
              "d->fabricante" in capa and "d->modelo" in capa, "intel3d_confirmada compara fabricante y modelo exactos")

    ini = capa[capa.index("void gpu3d_iniciar(void)"):capa.index("const char *gpu3d_resumo")]
    verificar("->iniciar(" not in ini, "al arrancar la capa no inicia ningún driver")
    verificar(ini.index("pedido = GPU3D_CAB_NAO") < ini.index("OPC_BOOT_SGL_SOFTWARE") < ini.index("intel3d_confirmada("),
              "el modo seguro, --gpu3d=no y SGL_MOTOR=software se deciden antes de mirar la lista")
    for g in (9, 12):
        r = rama(ini, f"d2 == &acel_intel_exec && geracao == {g}")
        verificar("drv = &gpu3d_intel9;" in r, f"Gen{g}: driver gpu3d_intel9")
        i_pedido, i_conf, i_apag = r.index("pedido == GPU3D_CAB_INTEL"), r.index("intel3d_confirmada(&disp)"), r.index("estado = GPU3D_APAGADO;")
        verificar(i_pedido < i_conf < i_apag, f"Gen{g}: --gpu3d=intel, después la lista y si no, apagado")
        conf = r[i_conf:i_apag]
        verificar("estado = GPU3D_SIN_PROBAR;" in conf and "D630" in conf and "primer uso" in conf,
                  f"Gen{g}: la tarjeta confirmada queda «sin probar» y se prueba con el primer uso")
    g12 = rama(ini, "d2 == &acel_intel_exec && geracao == 12")
    verificar(g12.count("EXPERIMENTAL") == 2, "Gen12 sin confirmar sigue marcada EXPERIMENTAL (h500)")


def docs():
    dec = ler("docs/decisoes.md")
    verificar("## D630." in dec and "intel3d_confirmadas" in dec, "D630 en docs/decisoes.md")
    g = ler("docs/gpu3d.md")
    verificar("D630" in g and "intel3d_confirmadas" in g, "docs/gpu3d.md explica la lista")
    verificar("D630" in ler("docs/gpus.md"), "docs/gpus.md lo dice en la fila de Intel")


def main():
    partes = sys.argv[1:] or ["fuentes", "docs"]
    for p in partes:
        print(f"== {p}")
        {"fuentes": fuentes, "docs": docs}[p]()
    print("H627 OK")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except FalhaTeste as e:
        print("FALHOU:", e)
        sys.exit(1)
