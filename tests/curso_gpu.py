#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Anexo «Cómo se programa una GPU de verdad» (D456): prueba en el PC, sin QEMU.

Comprueba rootfs/ayuda/sistemas-operativos/anexo-gpu{,_EN,_PT}.md:
  - cada cita «ruta:línea» o «ruta:línea-línea» apunta a un fichero y a líneas que existen;
  - los ficheros de la r3 de las Radeon GCN (D608 y D618) pueden no estar en esta rama: se leen entonces de la rama
    v8.5.9r3-gcn3d con `git show`; si esa rama tampoco existe, se avisa y se saltan (no es un fallo);
  - las anclas dicen lo que el anexo afirma (fichero, línea y texto que debe contener);
  - los fragmentos de código copiados del kernel (sin comentarios) coinciden con las líneas citadas;
  - las cuentas de los ejercicios (anillo, GART, punto de equilibrio, vuelta del cuadro) dan lo que dicen las soluciones.
Uso: python3 tests/curso_gpu.py   (sale con 0 si todo bien, 1 si algo falla)
"""
import io
import os
import re
import subprocess
import sys

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DIR = os.path.join(RAIZ, "rootfs", "ayuda", "sistemas-operativos")
BASE = "anexo-gpu"
SUFIJOS = ["", "_EN", "_PT"]
RAMA_R3 = "v8.5.9r3-gcn3d"
CITA = re.compile(r"(?<![\w/.])((?:boot|kernel|userland|rootfs|tests|docs|tools)/[\w./-]+\.(?:c|h|inc|py|md|sh)):(\d+)(?:-(\d+))?")

# Anclas: línea y texto de las citas clave. Si el código cambia de sitio, esta prueba avisa y el anexo se corrige.
ANCLAS = [
    ("kernel/dispositivos/gcn_sdma.c", 56, "gcn_sdma_crtc_mostra"),
    ("kernel/dispositivos/gcn_sdma.c", 70, "gcn_crc32"),
    ("kernel/dispositivos/gcn_sdma.c", 83, "fw_analisar"),
    ("kernel/dispositivos/gcn_sdma.c", 134, "conhecidos"),
    ("kernel/dispositivos/gcn_sdma.c", 135, "carrizo_sdma.bin"),
    ("kernel/dispositivos/gcn_sdma.c", 165, "sdma_pkt_copiar"),
    ("kernel/dispositivos/gcn_sdma.c", 199, "sdma_pkt_valla"),
    ("kernel/dispositivos/gcn_pm4.c", 116, "gcn_pm4_valla"),
    ("kernel/dispositivos/gcn_pm4.c", 120, "CACHE_FLUSH_AND_INV_TS"),
    ("kernel/dispositivos/acel_gcn_sdma.c", 275, "rptr_lido"),
    ("kernel/dispositivos/acel_gcn_sdma.c", 290, "submeter"),
    ("kernel/dispositivos/acel_gcn_sdma.c", 334, "esperar_valla"),
    ("kernel/dispositivos/acel_gcn_sdma.c", 221, "livre_anel"),
    ("kernel/dispositivos/gcn_gart.c", 41, "gcn_gart_pte"),
    ("kernel/dispositivos/gcn_gart.c", 47, "gcn_gart_planejar"),
    ("kernel/dispositivos/gcn_gart.c", 104, "gcn_gart_seq_ligar"),
    ("kernel/dispositivos/gcn_isa.c", 31, "sopp"),
    ("kernel/dispositivos/gcn_isa.c", 37, "gcn_s_endpgm"),
    ("kernel/inc/gcn_sdma.h", 91, "SDMA_CABECA"),
    ("kernel/inc/gcn_pm4.h", 23, "GCN_PM4"),
    ("kernel/gui/acel2d.c", 867, "comparar_velocidade"),
    ("kernel/gui/acel2d.c", 1238, "lenta = us_gpu_boot > us_cpu_boot + us_cpu_boot / 2"),
    ("kernel/dispositivos/acel_radeon.c", 255, "D387"),
    ("kernel/dispositivos/acel_radeon.c", 407, "gart_tlb"),
    ("kernel/dispositivos/acel_radeon.c", 503, "gart_vaciar"),
    ("kernel/mem/wc.c", 4, "UC"),
    ("kernel/gui/gpu_energia.c", 4, "Modos"),
    ("tests/gcn3d_unidad.c", 559, "s_endpgm"),
]

# Fragmentos: marca (primera línea del bloque del anexo) y rango del kernel de donde salen, sin comentarios ni líneas en blanco.
FRAGMENTOS = [
    ("static uint32_t rptr_lido(void)", "kernel/dispositivos/acel_gcn_sdma.c", 275, 295),
    ("static bool esperar_valla(uint32_t ms)", "kernel/dispositivos/acel_gcn_sdma.c", 334, 346),
    ("uint64_t gcn_gart_pte(uint64_t fis, bool escrita)", "kernel/dispositivos/gcn_gart.c", 41, 45),
    ("static bool sopp(gcn_isa_t *b, uint32_t op, uint32_t simm16)", "kernel/dispositivos/gcn_isa.c", 31, 37),
]

fallos = []
avisos = []
cache = {}


def verificar(cond, texto):
    if cond:
        print("ok    " + texto)
    else:
        print("FALLO " + texto)
        fallos.append(texto)


def leer(ruta):
    with io.open(ruta, encoding="utf-8") as f:
        return f.read()


def lineas_de(rel):
    """Líneas de un fichero del árbol o, si no está, de la rama de la r3; None si no se encuentra en ninguna."""
    if rel in cache:
        return cache[rel]
    res = None
    ruta = os.path.join(RAIZ, rel)
    if os.path.isfile(ruta):
        res = leer(ruta).split("\n")
    else:
        try:
            r = subprocess.run(["git", "-C", RAIZ, "show", "%s:%s" % (RAMA_R3, rel)], capture_output=True, timeout=30)
            if r.returncode == 0:
                res = r.stdout.decode("utf-8").split("\n")
        except (OSError, subprocess.SubprocessError):
            res = None
    cache[rel] = res
    return res


def sin_comentarios(lineas):
    """Líneas de código sin comentarios de bloque y de línea, sin sangrado y sin líneas en blanco."""
    texto = "\n".join(lineas)
    texto = re.sub(r"/\*.*?\*/", "", texto, flags=re.S)
    texto = re.sub(r"//[^\n]*", "", texto)
    return [l.strip() for l in texto.split("\n") if l.strip()]


def main():
    textos = {}
    for s in SUFIJOS:
        ruta = os.path.join(DIR, BASE + s + ".md")
        verificar(os.path.isfile(ruta), "existe %s%s.md" % (BASE, s))
        if os.path.isfile(ruta):
            textos[s] = leer(ruta)
    if fallos:
        return 1

    for s, texto in sorted(textos.items()):
        nombre = BASE + s + ".md"
        for m in CITA.finditer(texto):
            rel, ini, fin = m.group(1), int(m.group(2)), int(m.group(3) or m.group(2))
            l = lineas_de(rel)
            if l is None:
                msg = "%s cita %s:%d: el fichero no está en esta rama ni en %s" % (nombre, rel, ini, RAMA_R3)
                if rel.startswith("kernel/dispositivos/gcn_") or rel.endswith(("acel_gcn_sdma.c", "gcn_sdma.h", "gcn_pm4.h", "gcn3d_unidad.c")):
                    print("AVISO " + msg)
                    avisos.append(msg)
                else:
                    verificar(False, msg)
                continue
            verificar(ini <= fin <= len(l), "%s cita %s:%d-%d (el fichero tiene %d líneas)" % (nombre, rel, ini, fin, len(l)))

    for rel, linea, texto in ANCLAS:
        l = lineas_de(rel)
        if l is None:
            print("AVISO ancla %s:%d: fichero no disponible" % (rel, linea))
            continue
        verificar(len(l) >= linea and texto in l[linea - 1], "ancla %s:%d contiene «%s»" % (rel, linea, texto))

    es = textos[""]
    bloques = re.findall(r"```[a-z]*\n(.*?)```", es, re.S)
    for marca, rel, ini, fin in FRAGMENTOS:
        bloque = next((b for b in bloques if b.startswith(marca)), None)
        verificar(bloque is not None, "hay un bloque que empieza por «%s»" % marca)
        l = lineas_de(rel)
        if bloque is None or l is None:
            continue
        a = sin_comentarios(bloque.split("\n"))
        b = sin_comentarios(l[ini - 1:fin])
        verificar(a == b, "el bloque «%s» es el código de %s:%d-%d" % (marca, rel, ini, fin))

    # Cuentas de los ejercicios y las soluciones.
    n = 16384
    verificar(((95 - 100 - 1) & (n - 1)) == 16378, "ejercicio 1: wptr 100, rptr 95 -> 16 378 palabras libres")
    verificar(((10 - 5 - 1) & (n - 1)) == 4, "ejercicio 1: wptr 5, rptr 10 -> 4 palabras libres")
    verificar(64 * 1024 * 1024 // 4096 == 16384 and 16384 * 8 == 128 * 1024, "ejercicio 4: 16 384 entradas y 128 KB")
    verificar(2 ** 20 * 4 == 4 * 1024 * 1024 and (4 * 1024 * 1024) // (128 * 1024) == 32, "ejercicio 4: 4 MB en x86 de 32 bits, 32 veces más")
    t = 10 / (1 / 5000 - 1 / 8000)
    verificar(abs(t - 133333.3) < 1, "ejercicio 5: punto de equilibrio 133 333 bytes (%.1f)" % t)
    verificar(1 / 5000 - 1 / 4000 < 0, "ejercicio 5: a 4 GB/s la GPU nunca gana")
    cuadro = 1024 * 768 * 4
    verificar(cuadro == 3145728, "ejercicio 6: el cuadro mide 3 145 728 bytes")
    verificar(5.9 < cuadro / 521e-6 / 1e9 < 6.1, "ejercicio 6: unos 6 GB/s por la GPU (521 us)")
    verificar(22.0 < cuadro / 141e-3 / 1e6 < 22.6, "ejercicio 6: unos 22 MB/s por la CPU (141 ms)")
    verificar(269 < 141000 / 521 < 272, "apartado 4.1: unas 270 veces más lento")
    verificar(47 < 10.6 * 4.5 < 49, "apartado 6: 10,6 us x 4,5 GB/s = unos 48 KB")
    verificar(0xBF800000 | 1 << 16 == 0xBF810000, "apartado 7: s_endpgm = 0xBF810000")

    if fallos:
        print("\n%d comprobación(es) fallida(s)" % len(fallos))
        return 1
    if avisos:
        print("\n%d aviso(s): citas a ficheros de la rama %s que aquí no se pudieron leer" % (len(avisos), RAMA_R3))
    print("\nanexo de GPU: todo bien")
    return 0


if __name__ == "__main__":
    sys.exit(main())
