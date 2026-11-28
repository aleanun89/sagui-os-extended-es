#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""extraer_arranque.py - saca de una imagen de SaguiOS su zona de arranque (D492).

    tools/extraer_arranque.py IMAGEN [-o SALIDA.sgza] [--nota TEXTO] [--info]

Deja en SALIDA (por defecto, IMAGEN sin .img + «.sgza») lo que «actualizar-arranque» necesita para cambiar
la zona de arranque de una máquina que ya corre SaguiOS sin volver a grabar el disco: el MBR con la tabla
de particiones, la cabecera de arranque (LBA 1), la etapa 2, el kernel, el ramdisk y los EBR de las
particiones lógicas (para comparar la tabla). Unos pocos MB en vez de la imagen entera.

Formato (el mismo que la copia que guarda «actualizar-arranque» para --volver; little-endian):
    sector 0   "SGZONA1\\0", u32 versión (1), u32 piezas, u32 sectores de la imagen, u32 0,
               sha256 de los datos (32 bytes, desde el byte 24), nota (72 bytes, desde el 56) y, desde el
               byte 128, hasta 32 piezas (u32 LBA, u32 sectores)
    después    los sectores de cada pieza, seguidos y en el mismo orden

--info IMAGEN_O_EXTRACTO: solo dice qué lleva (versión y sha256 del kernel, sitios y tamaños).
--kernel F / --ramdisk F: además deja el kernel.bin y el ramdisk sueltos en F (para «arranque probar», D392: el
kernel de prueba que se arranca una sola vez; tools/actualizar_remoto.sh --probar).
"""
import argparse
import hashlib
import os
import re
import struct
import sys

SETOR = 512
MAGIA = b"SGZONA1\0"
MAX_PECAS = 32
CAB_ASSIN = 0x44484753
E2_MARCA = b"SGE2"
TIPOS_EXT = (0x05, 0x0F, 0x85)
MAX_LOG = 16


class Imagem:
    """Lee sectores de una imagen .img o de un extracto .sgza."""

    def __init__(self, caminho):
        self.caminho = caminho
        self.f = open(caminho, "rb")
        cab = self.f.read(SETOR)
        self.zona = cab[:8] == MAGIA
        self.pecas = []
        self.nota = ""
        if self.zona:
            ver, n, self.setores_img = struct.unpack_from("<III", cab, 8)
            if ver != 1 or not 0 < n <= MAX_PECAS:
                sys.exit(f"extraer_arranque: {caminho}: extracto no válido (versión {ver}, {n} piezas)")
            self.sha = cab[24:56]
            self.nota = cab[56:128].split(b"\0")[0].decode("latin-1")
            desl = 1
            for i in range(n):
                lba, q = struct.unpack_from("<II", cab, 128 + 8 * i)
                self.pecas.append((lba, q, desl))
                desl += q
            h = hashlib.sha256()
            while True:
                b = self.f.read(1 << 20)
                if not b:
                    break
                h.update(b)
            if h.digest() != self.sha:
                sys.exit(f"extraer_arranque: {caminho}: el sha256 de los datos no es el que dice el extracto")

    def ler(self, lba, n):
        if self.zona:
            for ini, q, desl in self.pecas:
                if ini <= lba and lba + n <= ini + q:
                    self.f.seek((desl + lba - ini) * SETOR)
                    return self.f.read(n * SETOR)
            raise KeyError(f"los sectores {lba}-{lba + n - 1} no están en el extracto")
        self.f.seek(lba * SETOR)
        b = self.f.read(n * SETOR)
        if len(b) != n * SETOR:
            raise KeyError(f"la imagen acaba antes del sector {lba + n - 1}")
        return b


def ebrs(img, mbr):
    """Los sectores de los EBR de la cadena de lógicas (como userland/libsagui/particoes.c)."""
    ext = [struct.unpack_from("<II", mbr, 446 + 16 * i + 8) for i in range(4) if mbr[446 + 16 * i + 4] in TIPOS_EXT]
    if not ext:
        return []
    ini, n = ext[0]
    fim, rel, lista = ini + n, 0, []
    for _ in range(MAX_LOG + 1):
        ebr = ini + rel
        if not ini <= ebr < fim:
            break
        s = img.ler(ebr, 1)
        if s[510:512] != b"\x55\xAA":
            break
        lista.append(ebr)
        tipo_sig = s[462 + 4]
        if not tipo_sig or tipo_sig not in TIPOS_EXT:
            break
        sig = struct.unpack_from("<I", s, 462 + 8)[0]
        if sig <= rel:
            break
        rel = sig
    return lista


def versao_kernel(k):
    m = re.search(rb"versi\xf3n (v[\x21-\x7e]+)\x00", k)
    return m.group(1).decode() if m else ""


def analisar(img):
    """Comprueba la zona de arranque y devuelve (piezas, info)."""
    mbr = img.ler(0, 1)
    cab = img.ler(1, 1)
    if mbr[510:512] != b"\x55\xAA":
        sys.exit(f"extraer_arranque: {img.caminho}: sin tabla de particiones MBR")
    v = struct.unpack_from("<IHHIIIIIIIIIIIIII", cab, 0)
    (assin, versao, opcoes, e2_lba, e2_set, k_lba, k_set, k_bytes, _k_end, r_lba, r_set, r_bytes, _r_end,
     _img_set, _k_entr, k_soma, r_soma) = v
    if assin != CAB_ASSIN or versao != 1:
        sys.exit(f"extraer_arranque: {img.caminho}: el LBA 1 no es una cabecera de arranque de SaguiOS")
    if opcoes & 8:
        sys.exit(f"extraer_arranque: {img.caminho}: es una imagen de CD (OPC_CD): no vale para un disco")
    e2 = img.ler(e2_lba, e2_set)
    if e2[0] != 0xEB or e2[2:6] != E2_MARCA:
        sys.exit(f"extraer_arranque: {img.caminho}: la etapa 2 no lleva la marca SGE2 (D392)")
    k = img.ler(k_lba, k_set)[:k_bytes]
    if sum(k) & 0xFFFFFFFF != k_soma:
        sys.exit(f"extraer_arranque: {img.caminho}: el kernel no suma lo que dice la cabecera")
    r = img.ler(r_lba, r_set)[:r_bytes]
    if sum(r) & 0xFFFFFFFF != r_soma or r[:4] != b"SGFS":
        sys.exit(f"extraer_arranque: {img.caminho}: el ramdisk no es un SGFS que sume lo que dice la cabecera")
    tramos = [(0, 2), (e2_lba, e2_set), (k_lba, k_set), (r_lba, r_set)] + [(e, 1) for e in ebrs(img, mbr)]
    # se juntan los que van seguidos (en una imagen recién hecha, MBR, cabecera, etapa 2, kernel y ramdisk)
    tramos.sort()
    pecas = []
    for lba, n in tramos:
        if pecas and lba <= pecas[-1][0] + pecas[-1][1]:
            fim = max(pecas[-1][0] + pecas[-1][1], lba + n)
            pecas[-1] = (pecas[-1][0], fim - pecas[-1][0])
        else:
            pecas.append((lba, n))
    if len(pecas) > MAX_PECAS:
        sys.exit(f"extraer_arranque: {img.caminho}: demasiadas piezas ({len(pecas)})")
    info = {"versao": versao_kernel(k), "k_sha": hashlib.sha256(k).hexdigest(), "k_bytes": k_bytes,
            "r_bytes": r_bytes, "kernel": k, "ramdisk": r, "e2": (e2_lba, e2_set), "k": (k_lba, k_set), "r": (r_lba, r_set)}
    return pecas, info


def commit_junto(imagem):
    """El commit del VERSION.txt que deja gerar_versao.sh junto a las imágenes, si lo hay."""
    vt = os.path.join(os.path.dirname(os.path.abspath(imagem)), "VERSION.txt")
    try:
        with open(vt, encoding="utf-8", errors="replace") as f:
            for linha in f:
                if linha.startswith("Commit:"):
                    return linha.split(":", 1)[1].strip()
    except OSError:
        pass
    return ""


def main():
    ap = argparse.ArgumentParser(description="Saca la zona de arranque de una imagen de SaguiOS (D492).")
    ap.add_argument("imagem")
    ap.add_argument("-o", "--saida")
    ap.add_argument("--nota", help="texto que acompaña al extracto (por defecto, versión, commit y nombre)")
    ap.add_argument("--info", action="store_true", help="solo decir qué lleva la imagen o el extracto")
    ap.add_argument("--kernel", help="dejar también el kernel.bin suelto en este fichero")
    ap.add_argument("--ramdisk", help="dejar también el ramdisk suelto en este fichero")
    a = ap.parse_args()
    img = Imagem(a.imagem)
    pecas, info = analisar(img)
    print(f"kernel {info['versao'] or '?'}: {info['k_bytes']} bytes, sha256 {info['k_sha']}")
    print(f"etapa 2 LBA {info['e2'][0]} ({info['e2'][1]} sectores), kernel LBA {info['k'][0]} ({info['k'][1]}), "
          f"ramdisk LBA {info['r'][0]} ({info['r'][1]}, {info['r_bytes']} bytes)")
    if img.zona:
        print(f"extracto: {img.nota}")
    for destino, dados in ((a.kernel, info["kernel"]), (a.ramdisk, info["ramdisk"])):
        if destino:
            with open(destino, "wb") as f:
                f.write(dados)
            print(f"suelto: {destino} ({len(dados)} bytes)")
    if a.info:
        return
    if img.zona:
        sys.exit("extraer_arranque: eso ya es un extracto (usa --info para verlo)")
    nota = a.nota
    if nota is None:
        c = commit_junto(a.imagem)
        nota = " ".join(x for x in (info["versao"], c, os.path.basename(a.imagem)) if x)
    nota_b = nota.encode("latin-1", "replace")[:71]
    dados = b"".join(img.ler(lba, n) for lba, n in pecas)
    tam_img = os.path.getsize(a.imagem) // SETOR
    cab = bytearray(SETOR)
    cab[0:8] = MAGIA
    struct.pack_into("<IIII", cab, 8, 1, len(pecas), min(tam_img, 0xFFFFFFFF), 0)
    cab[24:56] = hashlib.sha256(dados).digest()
    cab[56:56 + len(nota_b)] = nota_b
    for i, (lba, n) in enumerate(pecas):
        struct.pack_into("<II", cab, 128 + 8 * i, lba, n)
    saida = a.saida or (a.imagem[:-4] if a.imagem.endswith(".img") else a.imagem) + ".sgza"
    tmp = saida + ".tmp"
    with open(tmp, "wb") as f:
        f.write(bytes(cab))
        f.write(dados)
    os.replace(tmp, saida)
    print(f"extracto: {saida} ({(SETOR + len(dados)) // 1024} KB, {len(pecas)} piezas): {nota}")


if __name__ == "__main__":
    main()
