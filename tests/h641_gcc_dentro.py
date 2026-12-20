#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""H641 - GCC dentro del SaguiOS (D647): binutils, gcc, g++, patch y pkg-config en /apps.

Partes (por defecto todas; o las que se pidan: h641_gcc_dentro.py pc binutils gcc):
  pc        lo que se construye en el PC: los ELF32 estáticos de /apps/bin, el árbol de /apps/gcc (specs, crt1.o,
            libc.a, cabeceras, ejemplos, licencias), las fuentes fuera de git, la fila de docs/terceros.md, la D647 y
            el tamaño que añade a /apps.
  binutils  fase 1, dentro del SaguiOS: as ensambla hola.s, ld lo enlaza con crt1.o y la libc del SaguiOS y el
            programa corre; nm, objdump, readelf, size, strip, ar, addr2line y c++filt sobre ese objeto.
  gcc       fase 2: gcc compila hola.c (y un .s con gcc) y los programas corren; errores de compilación con línea.
  gxx       fase 3: g++ compila hola.cpp (iostream, vector, string, map, excepciones) y corre.
  utiles    fase 4: patch aplica un parche unificado y pkg-config lee un .pc.
  cmake     fase 5 (D648): cmake configura y compila con GNU make un proyecto de C (try_compile, check_function_exists,
            configure_file, biblioteca) y otro de C++ (hilos, fichero generado, subcarpeta); file(DOWNLOAD) dice por
            qué no; recompila solo lo cambiado.
  memoria   cuánta memoria piden cc1plus y cmake (getrusage, ejemplos/medir.c) y g++ y cmake con 256 MB de RAM.
Sin las fuentes (tools/gcc_fuentes.sh) o sin la libstdc++ (tools/libstdcxx_fuentes.sh), se salta.
Capturas: docs/capturas/H641-*.png (solo texto de la terminal, sin datos de nadie).
"""
import os
import re
import subprocess
import sys
import time

RAIZ = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(RAIZ, "tests"))
from qemu import Maquina, imagem_de_teste, verificar, APPS_RAIZ, BUILD  # noqa: E402

KVM = os.environ.get("SAGUI_KVM") == "1"
LENTO = 1 if KVM else 4
FUENTES = os.path.join(RAIZ, "userland", "terceros", "gcc", "fuentes", ".preparado")
TRIPLE = "i686-pc-linux-gnu"
VER = "13.3.0"
LIBD = "/apps/lib/gcc/%s/%s" % (TRIPLE, VER)
BINUTILS = ("as", "ld", "ar", "ranlib", "nm", "objdump", "objcopy", "readelf", "strip", "size", "addr2line",
            "strings", "c++filt")


def esperar(m, padrao, tempo, desde):
    fim = time.time() + tempo
    while time.time() < fim:
        g = re.findall(padrao, m.serial()[desde:])
        if g:
            return g[-1]
        time.sleep(0.3)
    raise AssertionError("tiempo agotado esperando %r (%r)" % (padrao, m.serial()[desde:][-600:]))


def orden(m, texto, tempo):
    """Escribe una orden en el Terminal y espera al prompt siguiente; devuelve lo que salió."""
    marca = len(m.serial())
    m.digitar(texto, 0.03)
    m.tecla("ret")
    esperar(m, r"sagui:[^\n]*\$", tempo, marca + len(texto))
    out = m.serial()[marca:].replace("\r", "")
    # El aviso del kernel de cada proceso que acaba sale por la misma línea serie y puede partir una palabra.
    return re.sub(r"\[SAGUI\] processo \d+ \([^)\n]*\) terminou com codigo -?\d+\n", "", out)


def marca(out, texto):
    """La marca sale sola en su línea (la orden escrita la lleva pegada a lo que sigue)."""
    return re.search(r"(^|\n)%s\r?\n" % re.escape(texto), out) is not None


def hay(nombre):
    return os.path.isfile(os.path.join(APPS_RAIZ, "bin", nombre))


def pc():
    for p in BINUTILS:
        verificar(hay(p), "la imagen lleva /apps/bin/%s" % p)
    h = subprocess.run(["readelf", "-hl", "-W", os.path.join(APPS_RAIZ, "bin", "ld")],
                       capture_output=True, text=True).stdout
    verificar("ELF32" in h and "Intel 80386" in h and "INTERP" not in h, "/apps/bin/ld: ELF32 estático de i386")
    for f in ("../lib/gcc/%s/%s/crt1.o" % (TRIPLE, VER), "../lib/gcc/%s/%s/libc.a" % (TRIPLE, VER),
              "sagui/programa.ld", "sagui/include/stdio.h", "sagui/include/sagui/sagui.h", "sagui/include/cxx/stdio.h",
              "ejemplos/hola.s", "ejemplos/hola.c", "ejemplos/hola.cpp", "leeme.txt", "licencias/COPYING3",
              "licencias/COPYING.RUNTIME"):
        verificar(os.path.isfile(os.path.join(APPS_RAIZ, "gcc", f)), "/apps/gcc/%s" % f)
    if hay("cmake"):
        for f in ("Modules/Platform/SaguiOS.cmake", "Modules/CMakeCInformation.cmake", "Templates/TestDriver.cxx.in",
                  "licencias/cmake.txt", "licencias/libuv.txt"):
            verificar(os.path.isfile(os.path.join(APPS_RAIZ, "share", "cmake-3.28", f)), "/apps/share/cmake-3.28/%s" % f)
    if hay("gcc"):
        for f in ("../lib/gcc/%s/%s/specs" % (TRIPLE, VER), "../libexec/gcc/%s/%s/cc1" % (TRIPLE, VER),
                  "../lib/gcc/%s/%s/libgcc.a" % (TRIPLE, VER), "../lib/gcc/%s/%s/include/stddef.h" % (TRIPLE, VER),
                  "../include/c++/%s/iostream" % VER, "../include/c++/%s/%s/bits/c++config.h" % (VER, TRIPLE)):
            verificar(os.path.isfile(os.path.join(APPS_RAIZ, "gcc", f)), "/apps/gcc/%s" % f)
    t = open(os.path.join(RAIZ, "docs", "terceros.md"), encoding="utf-8").read()
    verificar("binutils" in t and "GCC 13.3.0" in t, "docs/terceros.md tiene las filas de GCC y binutils")
    ig = subprocess.run(["git", "ls-files", "userland/terceros/gcc"], cwd=RAIZ, capture_output=True, text=True).stdout
    verificar("fuentes/" not in ig, "las fuentes de GCC no van en git")
    d = open(os.path.join(RAIZ, "docs", "decisoes.md"), encoding="utf-8").read()
    verificar("## D647." in d, "D647 está en docs/decisoes.md")
    total = 0
    for d in ("gcc", "lib/gcc", "libexec/gcc", "include/c++", "share/cmake-3.28"):
        for raiz, _, fs in os.walk(os.path.join(APPS_RAIZ, d)):
            total += sum(os.path.getsize(os.path.join(raiz, f)) for f in fs)
    bins = sum(os.path.getsize(os.path.join(APPS_RAIZ, "bin", p)) for p in
               BINUTILS + ("gcc", "g++", "cpp", "patch", "pkg-config", "cmake") if hay(p))
    print("    /apps/gcc, lib/gcc, libexec/gcc, include/c++, share/cmake-3.28: %.1f MB; ejecutables en /apps/bin: %.1f MB" % (total / 1e6, bins / 1e6))


def maquina(memoria="512M"):
    img = imagem_de_teste("", ["--vesa", "--apps", APPS_RAIZ, "--jogos-mb", "64"])
    return Maquina("h641" if memoria == "512M" else "h641-" + memoria, "ide", imagem=img, memoria=memoria)


def preparar(m):
    import h136_opentyrian as h136
    esperar(m, r"sagui:/\$", 150, 0)
    time.sleep(4)
    h136.focar_terminal(m)
    orden(m, "cp -r /apps/gcc/ejemplos /tmp/ej", 60)
    orden(m, "cd /tmp/ej", 30)


def binutils(m):
    out = orden(m, "as --version", 30)
    verificar("GNU assembler (GNU Binutils) 2.42" in out, "as --version (%r)" % out[-200:])
    out = orden(m, "ld --version", 30)
    verificar("GNU ld (GNU Binutils) 2.42" in out, "ld --version (%r)" % out[-200:])
    out = orden(m, "as -o hola.o hola.s && echo AS_BIEN", 60 * LENTO)
    verificar(marca(out, "AS_BIEN"), "as ensambla hola.s (%r)" % out[-300:])
    out = orden(m, "ld -m elf_i386 -T /apps/gcc/sagui/programa.ld -o holas %s/crt1.o hola.o %s/libc.a && echo LD_BIEN"
                % (LIBD, LIBD), 120 * LENTO)
    verificar(marca(out, "LD_BIEN"), "ld enlaza con crt1.o y la libc del SaguiOS (%r)" % out[-400:])
    out = orden(m, "./holas", 30)
    verificar("Hola desde as y ld dentro del SaguiOS" in out, "el programa ensamblado corre (%r)" % out[-200:])
    m.captura("H641-1-as-ld")
    out = orden(m, "nm hola.o", 30)
    verificar(re.search(r"T main", out) and re.search(r"U puts", out), "nm: main definido y puts pendiente (%r)" % out[-200:])
    out = orden(m, "objdump -d hola.o | head -12", 30)
    verificar("<main>:" in out and "call" in out, "objdump -d desensambla (%r)" % out[-300:])
    out = orden(m, "readelf -h holas | head -12", 30)
    verificar("ELF32" in out and "Intel 80386" in out and "0x80000000" in out, "readelf -h (%r)" % out[-300:])
    out = orden(m, "size holas", 30)
    verificar("text" in out and "holas" in out, "size (%r)" % out[-200:])
    out = orden(m, "ar rcs libhola.a hola.o && ar t libhola.a", 30)
    verificar("hola.o" in out, "ar crea y lista una biblioteca (%r)" % out[-200:])
    out = orden(m, "addr2line -e holas -f 0x80000000", 30)
    verificar("??" in out or "_inicio" in out or "_start" in out, "addr2line responde (%r)" % out[-200:])
    out = orden(m, "c++filt _ZNSt6vectorIiSaIiEE9push_backERKi", 30)
    verificar("std::vector<int, std::allocator<int> >::push_back(int const&)" in out, "c++filt (%r)" % out[-200:])
    out = orden(m, "strip holas && ./holas && strings holas | grep SaguiOS", 60)
    verificar(out.count("Hola desde as y ld dentro del SaguiOS") >= 2, "strip deja el programa funcionando y strings lo encuentra (%r)" % out[-300:])


def gcc(m):
    out = orden(m, "gcc --version", 30)
    verificar("gcc (GCC) 13.3.0" in out, "gcc --version (%r)" % out[-200:])
    t0 = time.time()
    out = orden(m, "gcc -O2 -Wall -o hola hola.c && echo GCC_BIEN", 300 * LENTO)
    print("    gcc -O2 hola.c en %.1f s (%s)" % (time.time() - t0, "KVM" if KVM else "TCG"))
    verificar(marca(out, "GCC_BIEN") and "warning" not in out, "gcc compila hola.c sin avisos (%r)" % out[-500:])
    out = orden(m, "./hola uno dos", 30)
    verificar("Hola desde gcc dentro del SaguiOS (3 argumentos)" in out and "10! = 3628800" in out
              and "argumento 2: dos (3 letras)" in out, "el programa de gcc corre (%r)" % out[-300:])
    m.captura("H641-2-gcc")
    out = orden(m, "gcc -o hola2 hola.s && ./hola2", 120 * LENTO)
    verificar("Hola desde as y ld dentro del SaguiOS" in out, "gcc ensambla y enlaza un .s (%r)" % out[-300:])
    orden(m, "echo 'int main(void) { return x; }' > mal.c", 20)
    out = orden(m, "gcc -c mal.c; echo SALIDA=$?", 120 * LENTO)
    verificar("mal.c:1:" in out and "error" in out and marca(out, "SALIDA=1"), "un error de compilación dice dónde (%r)" % out[-300:])


def gxx(m):
    t0 = time.time()
    out = orden(m, "g++ -O2 -o holacpp hola.cpp && echo GXX_BIEN", 900 * LENTO)
    print("    g++ -O2 hola.cpp en %.1f s (%s)" % (time.time() - t0, "KVM" if KVM else "TCG"))
    verificar(marca(out, "GXX_BIEN"), "g++ compila hola.cpp (%r)" % out[-600:])
    out = orden(m, "./holacpp", 60)
    verificar("Hola desde g++ dentro del SaguiOS" in out and "ordenadas: c++ compila dentro gcc sagui" in out
              and "suma 1..10 = 55" in out and "bien: excepcion capturada" in out, "el programa de g++ corre (%r)" % out[-400:])
    # hilos y thread_local (emulado: el SaguiOS no tiene TLS)
    out = orden(m, "g++ -O2 -o hilos hilos.cpp && ./hilos && echo HILOS_BIEN", 900 * LENTO)
    verificar(marca(out, "HILOS_BIEN") and "total 2002030, propio del principal 7" in out,
              "std::thread y thread_local (%r)" % out[-400:])
    m.captura("H641-3-gxx")


def utiles(m):
    if hay("patch"):
        orden(m, "printf 'uno\\ndos\\ntres\\n' > a.txt; printf 'uno\\nDOS\\ntres\\n' > b.txt", 20)
        orden(m, "diff -u a.txt b.txt > c.patch", 20)
        out = orden(m, "patch a.txt < c.patch && cat a.txt", 60)
        verificar("DOS" in out, "patch aplica un diff unificado (%r)" % out[-300:])
    if hay("pkg-config"):
        orden(m, "mkdir -p pc; printf 'Name: hola\\nDescription: prueba\\nVersion: 1.2\\nCflags: -I/opt/hola\\nLibs: -lhola\\n' > pc/hola.pc", 20)
        # --modversion va sola: con él, pkgconf no escribe las demás
        out = orden(m, "PKG_CONFIG_PATH=/tmp/ej/pc pkg-config --modversion hola", 30)
        verificar("1.2" in out, "pkg-config --modversion (%r)" % out[-300:])
        out = orden(m, "PKG_CONFIG_PATH=/tmp/ej/pc pkg-config --cflags --libs hola", 30)
        verificar("-I/opt/hola" in out and "-lhola" in out, "pkg-config --cflags --libs (%r)" % out[-300:])
    m.captura("H641-4-patch-pkg-config")


def cmake(m):
    out = orden(m, "cmake --version", 60)
    verificar("cmake version 3.28.3" in out, "cmake --version (%r)" % out[-200:])
    orden(m, "cp -r /tmp/ej/cmake-c /tmp/pc; cp -r /tmp/ej/cmake-cpp /tmp/pp; cd /tmp/pc", 30)
    t0 = time.time()
    out = orden(m, "cmake -B o && echo CONF_BIEN", 900 * LENTO)
    t1 = time.time()
    verificar(marca(out, "CONF_BIEN") and "The C compiler identification is GNU 13.3.0" in out
              and "Detecting C compiler ABI info - done" in out, "cmake configura el proyecto de C (%r)" % out[-900:])
    verificar("TIENE_POPCOUNT - Success" in out and "TIENE_DISPARATE - Failed" in out, "try_compile distingue lo que compila de lo que no")
    verificar("Looking for socketpair - found" in out and "funcion_que_no_existe - not found" in out, "check_function_exists enlaza de verdad")
    out = orden(m, "cmake --build o && echo OBRA_BIEN", 900 * LENTO)
    print("    proyecto de C: configurar %.1f s, compilar %.1f s (%s)" % (t1 - t0, time.time() - t1, "KVM" if KVM else "TCG"))
    verificar(marca(out, "OBRA_BIEN") and "Built target saludo" in out, "cmake --build compila con GNU make (%r)" % out[-600:])
    verificar("[-" not in out and "[100%] Built target saludo" in out, "el progreso llega al 100 % y nunca es negativo")
    out = orden(m, "o/saludo", 30)
    verificar("hecho con CMake en SaguiOS (32 bits)" in out and "10! = 3628800, raiz de 2 = 1.4142" in out
              and "compilador: bien" in out, "el programa de C corre (%r)" % out[-300:])
    m.captura("H641-5-cmake")
    out = orden(m, "sleep 1; touch cuentas.c; make -C o", 300 * LENTO)
    verificar("cuentas.c.o" in out and "principal.c.o" not in out, "make recompila solo lo cambiado (%r)" % out[-500:])
    orden(m, "cd /tmp/pp", 20)
    t0 = time.time()
    out = orden(m, "cmake -B o && echo CONF_BIEN", 900 * LENTO)
    t1 = time.time()
    verificar(marca(out, "CONF_BIEN") and "The CXX compiler identification is GNU 13.3.0" in out
              and "Found Threads: TRUE" in out, "cmake configura el proyecto de C++ (%r)" % out[-900:])
    out = orden(m, "cmake --build o -j 2 && o/lista && echo OBRA_BIEN", 900 * LENTO)
    print("    proyecto de C++: configurar %.1f s, compilar y correr %.1f s (%s)" % (t1 - t0, time.time() - t1, "KVM" if KVM else "TCG"))
    verificar(marca(out, "OBRA_BIEN") and "generado por cmake 3.28.3" in out
              and "cmake gcc make sagui suma de los hilos 10" in out, "el proyecto de C++ compila y corre (%r)" % out[-600:])
    orden(m, "mkdir /tmp/ps; cd /tmp/ps; cp /tmp/pc/cuentas.* .; echo 'project(S C)' > CMakeLists.txt; "
             "echo 'add_library(c SHARED cuentas.c)' >> CMakeLists.txt", 20)
    out = orden(m, "cmake -B o && cmake --build o && ls o", 300 * LENTO)
    verificar("Building a STATIC library instead" in out and "libc.a" in out, "SHARED: avisa y sale estatica (%r)" % out[-400:])
    orden(m, "echo 'file(DOWNLOAD http://localhost/x /tmp/x STATUS s)' > d.cmake; echo 'message(STATUS ${s})' >> d.cmake", 20)
    out = orden(m, "cmake -P d.cmake", 60)
    verificar("no lleva curl" in out, "file(DOWNLOAD) falla y dice por que (%r)" % out[-400:])


def medido(m, texto, tempo):
    out = orden(m, "./medir " + texto, tempo)
    g = re.search(r"medir: maximo de un proceso (\d+) KB, usuario (\S+) s, sistema (\S+) s, salida (\d+)", out)
    verificar(g is not None and g.group(4) == "0", "%s (%r)" % (texto, out[-500:]))
    print("    %-44s %6.1f MB, usuario %s s, sistema %s s" % (texto, int(g.group(1)) / 1024, g.group(2), g.group(3)))
    return int(g.group(1))


def memoria():
    """Con 256 MB de RAM (la swap comprimida de la D350 incluida, como de serie)."""
    with maquina("256M") as m:
        preparar(m)
        orden(m, "gcc -O2 -o medir medir.c", 300 * LENTO)
        medido(m, "gcc -O2 -o hola hola.c", 300 * LENTO)
        kb = medido(m, "g++ -O2 -o holacpp hola.cpp", 900 * LENTO)
        verificar(8 * 1024 < kb < 256 * 1024, "lo medido de cc1plus tiene sentido (%d KB)" % kb)
        out = orden(m, "./holacpp", 60)
        verificar("bien: excepcion capturada" in out, "con 256 MB, g++ compila y el programa corre (%r)" % out[-300:])
        if hay("cmake"):
            medido(m, "cmake -S cmake-cpp -B o", 900 * LENTO)
            medido(m, "cmake --build o", 900 * LENTO)
            out = orden(m, "o/lista", 60)
            verificar("suma de los hilos 10" in out, "con 256 MB, cmake configura y compila el proyecto de C++ (%r)" % out[-300:])
        verificar("EXCECAO" not in m.serial() and "sin memoria" not in m.serial().lower(), "256 MB: sin fallos ni falta de memoria")


def main():
    if not os.path.exists(FUENTES):
        print("AVISO: faltan las fuentes (tools/gcc_fuentes.sh): h641 se salta")
        return 0
    if not hay("as"):
        print("AVISO: la imagen no lleva las binutils (¿sin la libstdc++, tools/libstdcxx_fuentes.sh?): h641 se salta")
        return 0
    partes = sys.argv[1:] or ["pc", "binutils", "gcc", "gxx", "utiles", "cmake", "memoria"]
    if "pc" in partes:
        pc()
    dentro = [p for p in partes if p not in ("pc", "memoria")]
    if "cmake" in dentro and not hay("cmake"):
        print("AVISO: sin /apps/bin/cmake (falta cmake en el PC al construir, o CMAKE_DENTRO=0): se salta cmake")
        dentro.remove("cmake")
    if "gcc" in dentro and not hay("gcc"):
        print("AVISO: sin /apps/bin/gcc: se saltan gcc y gxx")
        dentro = [p for p in dentro if p not in ("gcc", "gxx")]
    if dentro:
        with maquina() as m:
            preparar(m)
            for p in dentro:
                {"binutils": binutils, "gcc": gcc, "gxx": gxx, "utiles": utiles, "cmake": cmake}[p](m)
            verificar("EXCECAO" not in m.serial(), "sin excepciones del kernel")
    if "memoria" in partes and hay("gcc"):
        memoria()
    return 0


if __name__ == "__main__":
    sys.exit(main())
