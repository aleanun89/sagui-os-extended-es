#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H682 - Decodificadores de imagen con SSE2 elegido en ejecución (D684).

Criterio:
  - /testes/imgbench decodifica un corpus de JPEG, PNG y WebP (hecho con ffmpeg) y da la suma FNV de
    los píxeles de cada uno;
  - la suma sale IGUAL con la ruta SSE2 (CPU normal), con la ruta escalar forzada (--escalar) y en una
    CPU sin SSE2 (-cpu pentium2): el resultado no depende de la CPU;
  - con SAGUI_BENCH=1 imprime además la tabla de milisegundos por imagen (lo que se mide en D684).
Sin ffmpeg en el anfitrión la prueba se omite.
"""
import os
import re
import sys
import tempfile
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, criar_pendrive, pendrive_qemu  # noqa: E402
import imagem_corpus  # noqa: E402

BENCH = os.environ.get("SAGUI_BENCH") == "1"


def correr(nome, rutas, cpu=None, extra="", vueltas=1, tempo=600):
    arqs = {os.path.basename(r): open(r, "rb").read() for r in rutas}
    pen = criar_pendrive(nome + "-pen", mb=96, rotulo="IMG", arquivos=arqs)
    extras = ["-device", "usb-ehci,id=ehci"] + pendrive_qemu(pen)
    if cpu:
        extras += ["-cpu", cpu]
    with Maquina(nome, "ide", extras=extras) as m:
        m.esperar_serial("sagui:/$", 180)
        time.sleep(1)
        out = m.comando("montar usb0")
        verificar("Pendrive montado en /usb" in out, f"[{nome}] pendrive montado")
        if cpu == "pentium2":
            out = m.comando("/testes/sse2", tempo=120)
            verificar("la CPU no tiene SSE2" in out, f"[{nome}] la CPU del invitado no tiene SSE2 (la ruta SSE2 no puede usarse)")
        lista = " ".join("/usb/" + os.path.basename(r) for r in rutas)
        out = m.comando(f"/testes/imgbench -n {vueltas} {extra} {lista}", tempo=tempo)
        verificar("imgbench: fin\r" in out + "\r" or "imgbench: fin" in out, f"[{nome}] imgbench termina")
        res = {}
        for f, w, h, ms, soma in re.findall(r"IMG /usb/(\S+) (\d+)x(\d+) ([\d.]+) ms suma=([0-9a-f]+)", out):
            res[f] = (float(ms), soma)
        verificar(len(res) == len(rutas), f"[{nome}] decodifica las {len(rutas)} imágenes ({len(res)})")
        return res


def main():
    d = tempfile.mkdtemp()
    kvm = os.environ.get("SAGUI_KVM") == "1"
    lado = (1280, 960) if BENCH else (320, 240)
    rutas = imagem_corpus.generar(d, lado)
    if rutas is None:
        print("  (sin ffmpeg: prueba omitida)")
        return
    vueltas = int(os.environ.get("SAGUI_BENCH_N", "5")) if BENCH else 1
    normal = correr("h682n", rutas, vueltas=vueltas)
    escalar = correr("h682e", rutas, extra="--escalar", vueltas=vueltas)
    p2 = correr("h682p", rutas, cpu="pentium2", vueltas=1) if (not BENCH or not kvm) else {}
    for f in sorted(normal):
        verificar(escalar.get(f, (0, ""))[1] == normal[f][1], f"{f}: la suma con --escalar es igual que con SSE2")
        if p2:
            verificar(p2.get(f, (0, ""))[1] == normal[f][1], f"{f}: la suma en pentium2 (sin SSE2) es igual")
    if BENCH:
        print("\n  imagen            SSE2 ms   escalar ms")
        for f in sorted(normal):
            print("  %-16s %8.2f %10.2f" % (f, normal[f][0], escalar[f][0]))
    print("H682 OK")


if __name__ == "__main__":
    main()
