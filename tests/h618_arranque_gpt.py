#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""H618 (D620) - «arranque» y «actualizar-arranque» en un disco GPT instalado por UEFI (el caso del HP 745 G3).

Un disco vacío se instala desde una live arrancada por UEFI (OVMF x64) con «instalar hdb -s»: GPT con ESP, la
partición de SaguiOS (la cabecera de arranque en su primer sector) y SAGUI-RAIZ con todo «/» (D617). Ese disco,
arrancado por UEFI con la raíz montada del mismo disco:
  1. «arranque estado» ve la cabecera en la partición (GPT) y el cargador UEFI nuevo; «probar» un kernel distinto:
     el cargador borra la marca en la cabecera de la partición y lo arranca UNA vez; el siguiente, el original.
  2. Un kernel que se cuelga nada más entrar: ese arranque se cuelga y el siguiente es el original.
  3. «probar» y «confirmar»: queda como último bueno; otro «probar» arranca una vez y vuelve el último bueno;
     «original» vuelve al de la imagen. La cabecera de la imagen (bytes 0-255) no cambia nunca.
  4. «actualizar-arranque --si» con un extracto de una imagen con otro kernel (fijo) y «--volver».
En todo momento la GPT (principal y respaldo), el MBR protector y la ESP siguen iguales byte a byte: nada se
escribe fuera de la partición de SaguiOS (el kernel solo lo deja ahí, D620).
"""
import hashlib
import json
import os
import struct
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import (Maquina, verificar, imagem_de_teste, criar_pendrive, pendrive_qemu, achar_ovmf,  # noqa: E402
                  FalhaTeste, BUILD, SAIDA, RAIZ)

UEFI_DIR = os.path.join(BUILD, "boot", "uefi")
KERNEL = os.path.join(BUILD, "kernel.bin")
EXTRAER = os.path.join(RAIZ, "tools", "extraer_arranque.py")
MB = 1024 * 1024
TIPO_SAGUI = "53414755-494F-4F53-8001-534147554953"
TIPO_ESP = "C12A7328-F81F-11D2-BA4B-00A0C93EC93B"
# OVMF sin la ventana de 64 bits: si no, pone las BAR de 64 bits (xHCI, NVMe) por encima de 4 GB.
FW_CFG = ["-fw_cfg", "name=opt/ovmf/X-PciMmio64Mb,string=0"]
# Cada kernel de prueba cambia las mayúsculas de la línea del firmware (mismo tamaño): el registro dice cuál arrancó.
NORMAL = b"[BOOT] firmware=uefi-"
MARCAS = {"A": b"[BOOT] firmware=UEFI-", "B": b"[BOOT] firmware=Uefi-"}
AVISO_PRUEBA = "[BOOT] kernel de prueba (arranque probar, D392)"
AVISO_UNA = "esta vez, el siguiente arranque es el ultimo bueno"
AVISO_BOM = "el ultimo bueno (confirmado)"
PR, PB = 256, 392


def gpt(img):
    r = subprocess.run(["sfdisk", "--json", img], capture_output=True, text=True, check=True)
    t = json.loads(r.stdout)["partitiontable"]
    return t, [(p["start"], p["size"], p["type"].upper()) for p in t["partitions"]]


def ler(img, lba, n):
    with open(img, "rb") as f:
        f.seek(lba * 512)
        return f.read(n * 512)


def sha(b):
    return hashlib.sha256(b).hexdigest()


class Disco:
    def __init__(self, img, pen):
        self.img, self.pen, self.n = img, pen, 0
        t, ps = gpt(img)
        sag = [p for p in ps if p[2] == TIPO_SAGUI]
        esp = [p for p in ps if p[2] == TIPO_ESP]
        verificar(len(sag) == 1 and len(esp) == 1 and t["label"] == "gpt", f"el disco instalado es GPT con ESP y SaguiOS ({ps})")
        self.cab_lba = sag[0][0]
        self.esp = esp[0]
        tot = os.path.getsize(img) // 512
        self.zonas = [(0, 34), (tot - 33, 33), (self.esp[0], self.esp[1])]   # GPT, respaldo y la ESP
        self.fora = self.huella()

    def cab(self):
        return ler(self.img, self.cab_lba, 1)

    def huella(self):
        return [sha(ler(self.img, a, n)) for a, n in self.zonas]

    def fora_igual(self, rot):
        verificar(self.huella() == self.fora, f"{rot}: la GPT (principal y respaldo), el MBR protector y la ESP no han cambiado")

    def maquina(self):
        self.n += 1
        extras = ["-device", "usb-ehci,id=ehci"] + pendrive_qemu(self.pen) + FW_CFG
        return Maquina(f"h618-{self.n}", "ide", imagem=self.img, extras=extras, snapshot=False, firmware="x64", memoria="512M")


def kernels():
    k = open(KERNEL, "rb").read()
    verificar(k.count(NORMAL) == 1, f"el kernel lleva una vez {NORMAL!r}")
    ks = {n: k.replace(NORMAL, m) for n, m in MARCAS.items()}
    cuelga = bytearray(k)
    cuelga[16:18] = b"\xEB\xFE"   # justo tras mov ecx,_bss_fim: jmp $ con las interrupciones cerradas
    return ks, bytes(cuelga)


def qual(m):
    s = m.serial()
    vistos = [n for n, mc in MARCAS.items() if mc.decode().strip() in s]
    if NORMAL.decode() in s:
        vistos.append("normal")
    verificar(len(vistos) == 1, f"arranca un solo kernel reconocible ({vistos})")
    return vistos[0]


def arranca(m, rot, quem, como):
    m.esperar_serial("sagui:/$", 400)
    out = m.comando("montar", 30)
    if "montado" not in out:
        m.comando("ls /usb", 30)
    k = qual(m)
    s = m.serial()
    verificar(k == quem, f"{rot}: arranca el kernel {quem} (arrancó {k})")
    verificar("firmware=uefi-x64" in s.lower(), f"{rot}: arrancó por UEFI x64")
    verificar("(GPT, sector" in s, f"{rot}: el cargador lee la cabecera de la partición de SaguiOS (GPT)")
    if como == "original":
        verificar(AVISO_PRUEBA not in s, f"{rot}: es el kernel original, sin aviso de prueba")
    elif como == "una":
        verificar(AVISO_PRUEBA in s and AVISO_UNA in s, f"{rot}: arranca como prueba de una vez (y lo dice)")
    else:
        verificar(AVISO_PRUEBA in s and AVISO_BOM in s, f"{rot}: arranca como el último bueno (y lo dice)")


def ordem(m, texto, tempo):
    """Una orden; si el terminal perdió teclas al escribirla («comando no encontrado»), se repite una vez."""
    out = m.comando(texto, tempo)
    if "comando no encontrado" in out:
        time.sleep(2)
        out = m.comando(texto, tempo)
    return out


def reiniciar(m, rot):
    m.comando("sync")
    m.digitar("reiniciar\n", 0.04)
    fim = time.time() + 120
    while m.proc.poll() is None and time.time() < fim:
        time.sleep(0.3)
    verificar(m.proc.poll() is not None, f"[{rot}] reiniciar: el QEMU sale (-no-reboot)")


def instalar_gpt(origem):
    dest = os.path.join(SAIDA, "h618-disco.img")
    if os.path.exists(dest):
        os.remove(dest)
    with open(dest, "wb") as f:
        f.truncate(1536 * MB)
    with Maquina("h618-inst", "ide", imagem=origem, firmware="x64", memoria="512M",
                 extras=["-drive", f"file={dest},if=ide,index=1,format=raw"] + FW_CFG) as m:
        m.esperar_serial("sagui:/$", 400)
        verificar("firmware=uefi-x64" in m.serial(), "la live arrancó por UEFI x64")
        out = m.comando("instalar hdb -s", 2400)
        verificar("SaguiOS instalado en" in out and "verificado" in out, f"instalar termina y verifica ({out.strip()[-500:]})")
        verificar("Tabla de particiones: GPT" in out, "instala con GPT (arrancó por UEFI)")
    return dest


def extracto_b(origem, kb):
    """El extracto (actualizar-arranque) de una copia de la imagen con el kernel B (mismo tamaño y su suma)."""
    img = os.path.join(SAIDA, "h618-imagem-b.img")
    subprocess.run(["cp", "--sparse=always", origem, img], check=True)
    with open(img, "r+b") as f:
        f.seek(512)
        c = bytearray(f.read(512))
        k_lba, _ks, k_bytes = struct.unpack_from("<III", c, 16)
        verificar(k_bytes == len(kb), "el kernel B mide lo mismo que el de la imagen")
        f.seek(k_lba * 512)
        f.write(kb)
        struct.pack_into("<I", c, 56, sum(kb) & 0xFFFFFFFF)
        f.seek(512)
        f.write(c)
    zona = os.path.join(SAIDA, "h618-zona-b.sgza")
    r = subprocess.run(["python3", EXTRAER, img, "-o", zona], capture_output=True, text=True)
    verificar(r.returncode == 0, "extraer_arranque.py saca la zona de la imagen B\n" + r.stdout + r.stderr)
    os.remove(img)
    return open(zona, "rb").read()


def main():
    os.makedirs(SAIDA, exist_ok=True)
    if not achar_ovmf("x64"):
        print("AVISO: sin OVMF de 64 bits (bash tools/entorno-local.sh): H618 no se puede probar")
        return 1
    ks, cuelga = kernels()
    origem = imagem_de_teste("", ["--vesa", "--console", "--uefi", UEFI_DIR])
    zona = extracto_b(origem, ks["B"])
    pen = criar_pendrive("h618-pen", 128, "H618", {"ka.bin": ks["A"], "kb.bin": ks["B"], "kh.bin": cuelga, "zona.sgza": zona})
    d = Disco(instalar_gpt(origem), pen)
    imagem = d.cab()[:256]
    verificar(d.cab()[256:] == bytes(256), "el disco instalado no lleva ranuras (instalar las deja a cero)")
    print(f"    cabecera en el sector {d.cab_lba}; ESP en {d.esp[0]} ({d.esp[1]} sectores)")

    # 1. una vez y vuelta al original
    with d.maquina() as m:
        arranca(m, "G1", "normal", "original")
        out = ordem(m, "arranque estado", 120)
        verificar(f"Cabecera: sector {d.cab_lba}" in out and "Cargador UEFI (x64): sabe arrancar el kernel de prueba" in out
                  and "(por UEFI)" in out and "SUMA MAL" not in out, f"G1: estado en el disco GPT ({out.strip()[-900:]})")
        out = ordem(m, "arranque etapa2 /usb/ka.bin", 60)
        verificar("disco GPT" in out, f"G1: «etapa2» se niega en GPT ({out.strip()[-300:]})")
        out = ordem(m, "arranque probar /usb/ka.bin", 180)
        verificar("Kernel de prueba preparado" in out and "vuelve el original" in out, f"G1: probar A con la raíz montada ({out.strip()[-500:]})")
        verificar("GPT, D620" in m.serial(), "G1: el kernel deja escribir en la partición de SaguiOS del disco GPT (D620)")
        reiniciar(m, "G1")
    verificar(d.cab()[PR + 4] & 1 and d.cab()[:256] == imagem, "G1: la marca de una vez está en la cabecera de la partición")
    d.fora_igual("G1")
    with d.maquina() as m:
        arranca(m, "G2", "A", "una")
        verificar(not d.cab()[PR + 4] & 1 and d.cab()[PR + 4] & 2, "G2: el cargador UEFI borró la marca en la cabecera de la partición")
        out = ordem(m, "arranque estado", 120)
        verificar("KERNEL DE PRUEBA (una vez)" in out and "ya se arrancó una vez" in out, f"G2: estado lo sabe ({out.strip()[-500:]})")
        reiniciar(m, "G2")
    # 2. un kernel que se cuelga
    with d.maquina() as m:
        arranca(m, "G3", "normal", "original")
        out = ordem(m, "arranque probar /usb/kh.bin", 180)
        verificar("Kernel de prueba preparado" in out, f"G3: probar el kernel que se cuelga ({out.strip()[-300:]})")
        reiniciar(m, "G3")
    with d.maquina() as m:
        time.sleep(60)
        s = m.serial()
        verificar(m.proc.poll() is None and "[BOOT]" not in s and "Kernel de prueba: esta vez" in s,
                  "G4: el kernel de prueba se cuelga (el cargador lo arrancó, sin una línea del kernel)")
    verificar(not d.cab()[PR + 4] & 1, "G4: la marca ya no está (se borró antes de cargarlo)")
    # 3. confirmar, probar encima del último bueno y original
    with d.maquina() as m:
        arranca(m, "G5", "normal", "original")
        out = ordem(m, "arranque probar /usb/ka.bin", 180)
        verificar("preparado" in out, f"G5: probar A otra vez ({out.strip()[-300:]})")
        reiniciar(m, "G5")
    with d.maquina() as m:
        arranca(m, "G6", "A", "una")
        out = ordem(m, "arranque confirmar", 120)
        verificar("es ahora el último bueno" in out, f"G6: confirmar A ({out.strip()[-300:]})")
        reiniciar(m, "G6")
    c = d.cab()
    verificar(c[PB:PB + 4] == b"SGPR" and c[PB + 4] == 4 and c[PR:PR + 4] == bytes(4) and c[:256] == imagem,
              "G6: A en la ranura del último bueno; la de prueba vacía; la cabecera de la imagen intacta")
    with d.maquina() as m:
        arranca(m, "G7", "A", "bom")
        out = ordem(m, "arranque probar /usb/kb.bin", 180)
        verificar("preparado" in out and "vuelve el último bueno" in out, f"G7: probar B con A fijado ({out.strip()[-300:]})")
        reiniciar(m, "G7")
    with d.maquina() as m:
        arranca(m, "G8", "B", "una")
        reiniciar(m, "G8")
    with d.maquina() as m:
        arranca(m, "G9", "A", "bom")
        out = ordem(m, "arranque original", 120)
        verificar("kernel original" in out, f"G9: arranque original ({out.strip()[-300:]})")
        reiniciar(m, "G9")
    c = d.cab()
    verificar(c[256:] == bytes(256) and c[:256] == imagem, "G9: sin ranuras y la cabecera de la imagen intacta")
    d.fora_igual("G9")
    # 4. actualizar-arranque fijo y --volver
    with d.maquina() as m:
        arranca(m, "G10", "normal", "original")
        out = ordem(m, "actualizar-arranque --comprobar /usb/zona.sgza", 180)
        verificar("Comprobación correcta" in out and "Tabla de particiones: GPT" in out, f"G10: --comprobar en GPT ({out.strip()[-900:]})")
        out = ordem(m, "actualizar-arranque --si /usb/zona.sgza", 300)
        verificar("Hecho:" in out, f"G10: actualizar-arranque escribe la zona nueva ({out.strip()[-900:]})")
        reiniciar(m, "G10")
    c = d.cab()
    verificar(c[256:] == bytes(256) and c[144:156] == imagem[144:156] and c[:4] == b"SGHD", "G10: cabecera nueva en la partición, mismo identificador")
    d.fora_igual("G10")
    with d.maquina() as m:
        arranca(m, "G11", "B", "original")
        out = ordem(m, "actualizar-arranque --estado", 120)
        verificar("Disco GPT (D620)" in out and "con la cabecera que hay ahora" in out, f"G11: --estado ({out.strip()[-600:]})")
        out = ordem(m, "actualizar-arranque --volver --si", 300)
        verificar("Hecho:" in out, f"G11: --volver ({out.strip()[-600:]})")
        reiniciar(m, "G11")
    verificar(d.cab()[:4] == b"SGHD" and d.cab()[16:64] != c[16:64], "G11: --volver cambia la cabecera otra vez")
    with d.maquina() as m:
        arranca(m, "G12", "normal", "original")
        out = ordem(m, "arranque estado", 120)
        verificar("SUMA MAL" not in out and "Último bueno: ninguno" in out, f"G12: estado, todo bien ({out.strip()[-500:]})")
    d.fora_igual("G12")
    print("H618: OK")
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except FalhaTeste as e:
        print(f"H618 FALLA: {e}")
        sys.exit(1)
