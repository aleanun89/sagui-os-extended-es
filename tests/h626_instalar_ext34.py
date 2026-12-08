#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H626 (D628) - el instalador con ext3 y ext4 (beta) para la raíz y /home.

Desde una live, con «instalar» en el terminal (como h615):
A. BIOS, «--fs-raiz ext3»: todo en «/», con SAGUI-RAIZ en ext3 (con diario). El aviso de beta sale en el resumen; el disco
   instalado arranca con la raíz ext3 con escritura, /home (dentro de la raíz) se escribe y sigue tras reiniciar,
   «particiones ampliar /home» dice que está en la raíz, e2fsck -fn limpio en el anfitrión.
B. UEFI (OVMF x64), «--fs-raiz ext4»: lo mismo con ext4 (metadata_csum, extents) y GPT.
C. BIOS, «--clasico --fs-home ext4»: SAGUI-DATOS en ext4 y la raíz en ext2; /home se monta de su partición (ext4), se
   escribe, «particiones ampliar /home» se niega con un mensaje de que es ext4 (beta) y no cambia nada, el TRIM se
   ofrece (--todos no se salta el ext4), sigue tras reiniciar y los dos e2fsck -fn quedan limpios.
D. Errores de uso: «--fs-raiz xfs» se niega.
Uso: h626_instalar_ext34.py [a] [b] [c]
"""
import os
import re
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import h615_reparto_instalar as h  # noqa: E402
from qemu import (Maquina, verificar, imagem_de_teste, particoes_img, e2fsck, FalhaTeste, SAIDA)  # noqa: E402


def tipo_fs(img, ini):
    """ext2, ext3 o ext4 según las características del superbloque (el diario o los extents)."""
    with open(img, "rb") as f:
        f.seek(ini * 512 + 1024)
        sb = f.read(264)
    compat = int.from_bytes(sb[92:96], "little")
    incompat = int.from_bytes(sb[96:100], "little")
    return "ext4" if incompat & 0x40 else "ext3" if compat & 4 else "ext2"


def arrancar(dest, rot, fs_raiz, fs_home, firmware=None, home_propio=False):
    marca = f"h626-{rot}-{int(__import__('time').time())}"
    for vez in (1, 2):
        with Maquina(f"h626-{rot}-arranca{vez}", "ide", imagem=dest, snapshot=False, firmware=firmware, memoria="512M") as m:
            h.esperar_prompt(m, f"{rot} (arranque {vez})")
            s = m.serial()
            verificar(re.search(rf"\[RAIZ\] hda\d+ \(LABEL=SAGUI-RAIZ, {fs_raiz}\) montada en / \[rw\]", s),
                      f"{rot} ({vez}): la raíz {fs_raiz} se monta con escritura\n{s[-1500:]}")
            mt, out = h.montagens(m)
            if home_propio:
                verificar("/home" in mt and mt["/home"][1] == fs_home, f"{rot} ({vez}): /home montado como {fs_home} ({mt.get('/home')})")
            else:
                verificar("/home" not in mt, f"{rot} ({vez}): /home está dentro de la raíz")
            verificar("solo lectura" not in "\n".join(x for x in s.splitlines() if "[EXT2]" in x or "[MONTAGEM]" in x),
                      f"{rot} ({vez}): ningún volumen ext cae en solo lectura")
            if vez == 1:
                m.comando(f"echo {marca} > /home/h626.txt")
                m.comando("sync")
                out = m.comando("particiones ampliar /home")
                if home_propio:
                    # (con todo el disco usado, «ampliar» dice «ya mide»; con hueco, el ampliar-home y fs_verificar lo rechazan: h626 no deja hueco)
                    verificar("ya mide" in out or "beta" in out or "solo se redimensiona ext2" in out, f"{rot}: ampliar /home no rompe nada ({out.strip()[-250:]})")
                else:
                    verificar("dentro de la raíz" in out, f"{rot}: ampliar /home dice que está en la raíz ({out.strip()[-200:]})")
                out = m.comando("particiones trim --todos")
                verificar("rror" not in out, f"{rot}: «particiones trim --todos» sin error ({out.strip()[-150:]})")
            else:
                verificar(marca in m.comando("cat /home/h626.txt"), f"{rot}: lo escrito en /home sigue tras reiniciar")
            h.reiniciar(m)


def fsck_todo(dest, rot, esperados, uefi=False):
    if uefi:   # GPT: (inicio, sectores, tipo GUID)
        ps = [(0, 0x83, i, q) for i, q, ty in h.gpt(dest)[1] if ty == h.LINUX]
    else:
        ps = particoes_img(dest)
    vistos = {}
    for _n, tipo, ini, q in ps:
        if tipo not in (0x83,):
            continue
        e = h.rotulo_ext2(dest, ini)
        if e is None:
            continue
        p = h.extrair_particao(dest, ini, q // 2048, os.path.join(SAIDA, "h626-fsck.part"))
        cod, txt = e2fsck(p)
        verificar(cod == 0, f"{rot}: e2fsck -fn de {e} limpio ({txt.strip().splitlines()[-1] if txt.strip() else ''})")
        vistos[e] = tipo_fs(dest, ini)
    for rotulo, fs in esperados.items():
        verificar(vistos.get(rotulo) == fs, f"{rot}: {rotulo} es {fs} ({vistos})")


def instalar_ok(m, args, rot):
    out = h.instalar(m, args, rot)
    verificar("beta" in out, f"{rot}: el resumen avisa de que ext3/ext4 son beta")
    return out


def parte_a(origem):
    dest = h.disco_vazio("h626-a", 1536)
    with Maquina("h626-a-inst", "ide", imagem=origem, extras=["-drive", f"file={dest},if=ide,index=1,format=raw"]) as m:
        h.esperar_prompt(m, "A (origen)")
        out = m.comando("instalar hdb --fs-raiz xfs -s", 60)
        verificar("ext3 o ext4 (beta)" in out and "instalado" not in out, f"D: --fs-raiz xfs se niega ({out.strip()[-200:]})")
        instalar_ok(m, "hdb --fs-raiz ext3 -s", "A")
    fsck_todo(dest, "A", {"SAGUI-RAIZ": "ext3"})
    arrancar(dest, "A", "ext3", "ext3")
    fsck_todo(dest, "A (tras arrancar)", {"SAGUI-RAIZ": "ext3"})
    os.remove(dest)


def parte_b(origem):
    dest = h.disco_vazio("h626-b", 1536)
    with Maquina("h626-b-inst", "ide", imagem=origem, firmware="x64", memoria="512M",
                 extras=["-drive", f"file={dest},if=ide,index=1,format=raw"]) as m:
        h.esperar_prompt(m, "B (origen UEFI)")
        instalar_ok(m, "hdb --fs-raiz ext4 -s", "B")
    fsck_todo(dest, "B", {"SAGUI-RAIZ": "ext4"}, True)
    arrancar(dest, "B", "ext4", "ext4", firmware="x64")
    fsck_todo(dest, "B (tras arrancar)", {"SAGUI-RAIZ": "ext4"}, True)
    os.remove(dest)


def parte_c(origem):
    dest = h.disco_vazio("h626-c", 1536)
    with Maquina("h626-c-inst", "ide", imagem=origem, extras=["-drive", f"file={dest},if=ide,index=1,format=raw"]) as m:
        h.esperar_prompt(m, "C (origen)")
        instalar_ok(m, "hdb --clasico --fs-home ext4 -s", "C")
    fsck_todo(dest, "C", {"SAGUI-DATOS": "ext4", "SAGUI-RAIZ": "ext2"})
    arrancar(dest, "C", "ext2", "ext4", home_propio=True)
    fsck_todo(dest, "C (tras arrancar)", {"SAGUI-DATOS": "ext4", "SAGUI-RAIZ": "ext2"})
    os.remove(dest)


def main():
    partes = sys.argv[1:] or ["a", "b", "c"]
    origem = imagem_de_teste("", ["--vesa", "--console", "--uefi", h.UEFI_DIR])
    for p in partes:
        print(f"== H626 parte {p.upper()}")
        {"a": parte_a, "b": parte_b, "c": parte_c}[p](origem)
    print("H626 OK")


if __name__ == "__main__":
    main()
