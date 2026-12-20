#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""H642 - lo de POSIX que faltaba para CMake (D648): socketpair con paso de descriptores (SCM_RIGHTS), carpetas como
descriptores (fchdir, openat, dirfd), getrusage de verdad, prioridades, pthread_atfork, dup3, semáforos, sendmsg,
getifaddrs y statvfs.

Criterio (userland/testes/locais.c, en C con la libc común):
  normal    /testes/locais (estático, como root; lo de una cuenta normal, en un hijo con otro uid): todas sus comprobaciones.
  dinamico  el mismo programa enlazado con /lib/libc.so.1 y /lib/libsagui.so.1: exporta lo nuevo, y el símbolo
            «getrusage» de antes escribe solo los 20 bytes de la estructura vieja.
  smp       con 4 CPU.
  ninguna deja excepciones del kernel, páginas liberadas dos veces ni descriptores perdidos.
Partes: h642_posix_locais.py [normal dinamico smp]. Con SAGUI_KVM=1, con KVM.
"""
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from qemu import Maquina, verificar, imagem_de_teste  # noqa: E402

TEMPO = 180 if os.environ.get("SAGUI_KVM") == "1" else 900
VARIANTES = {
    "normal": ("/testes/locais", [], 1),
    "dinamico": ("/apps/testes/locais_din", [], 1),
    "smp": ("/testes/locais", ["--smp"], 4),
}


def rodar(et):
    prog, extras, nucleos = VARIANTES[et]
    with Maquina("h642-" + et, "ide", imagem=imagem_de_teste(prog, list(extras)), nucleos=nucleos) as m:
        m.esperar_serial("falhas)", TEMPO)   # la línea entera, no solo su principio
        s = m.serial().replace("\r", "")
    for i, l in enumerate(s.split("\n")):
        if l.startswith("LOCAIS") or "[FALHA]" in l or "errno " in l or "EXCECAO" in l:
            print("    %s" % l.strip())
    verificar("RESULTADO locais: SUCESSO (0 falhas)" in s, "[%s] %s pasó sus %d comprobaciones" % (et, prog, s.count("[ok]")))
    verificar("EXCECAO" not in s and "liberando pagina fisica invalida" not in s, "[%s] sin fallos del kernel" % et)


def main():
    for et in sys.argv[1:] or list(VARIANTES):
        rodar(et)
    return 0


if __name__ == "__main__":
    sys.exit(main())
