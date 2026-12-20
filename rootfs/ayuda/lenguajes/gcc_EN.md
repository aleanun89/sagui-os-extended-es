<!-- categoria: Programación/C; orden: 12; titulo: GCC -->
# GCC on SaguiOS (C and C++)

**GCC** is the GNU compiler for C and C++. SaguiOS ships version 13.3.0, inside the system itself: you can write a
program, compile it and run it without leaving SaguiOS. Besides `gcc` (C) it includes `g++` (C++), the assembler and
linker tools (binutils), `patch` and `pkg-config`.

For a first step in C, the simplest guide is [C on SaguiOS](c_EN.md), which uses the built-in compiler `cc`. This guide
covers the full GCC, which is bigger and slower but understands more of the language and includes C++.

## What it includes

Everything is in `/apps/bin` (the applications partition), so you only have to type the name in the Terminal:

| Command | What it is for |
|---------|----------------|
| `gcc` | compile C |
| `g++` | compile C++ (with the complete C++20 standard library) |
| `as` | assemble a `.s` file (32-bit assembler, AT&T syntax) |
| `ld` | link object files into a program |
| `ar`, `ranlib` | create and index libraries (`.a`) |
| `nm`, `objdump`, `readelf`, `size`, `strip`, `strings` | look inside and reduce binary files |
| `addr2line`, `c++filt` | turn addresses into lines and C++ names into readable ones |
| `patch` | apply a patch (a `diff -u` file) to a text |
| `pkg-config` | give the compilation options of a library |
| `cmake` | prepare and build projects with a `CMakeLists.txt` |

GCC has no icon in the Start menu: you use it from the **Terminal**. The programs it produces are **static**: they carry
inside everything they need, with the SaguiOS C library (`<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<math.h>`,
`<pthread.h>`, sockets...). The SaguiOS headers `<sagui.h>` and `<gui.h>` are there too.

**Memory warning:** the C++ compiler (`cc1plus`) needs a fair amount of RAM. For medium programs, 256 to 512 MB; the
tests were run with 512 MB. For large programs, it is better to compile on the PC.

## Your first C program

Copy the examples to a work folder, for example `/tmp/ej`:

```sh
cp -r /apps/gcc/ejemplos /tmp/ej
cd /tmp/ej
```

Compile and run the program `hola.c`, with two arguments (the program also counts its own name, so there are 3):

```sh
gcc -O2 -Wall -o hola hola.c
./hola uno dos
```

The output is:

```text
Hola desde gcc dentro del SaguiOS (3 argumentos)
  argumento 1: uno (3 letras)
  argumento 2: dos (3 letras)
10! = 3628800
```

`-O2` turns on the optimizations and `-Wall` shows the warnings. The program counts its arguments, goes through them and
computes a factorial with a recursive function.

If the program has an error, GCC tells you the file, the line and the column. For example, with a file `mal.c` that uses
a variable that does not exist, the command ends with the error code 1:

```sh
gcc -c mal.c; echo SALIDA=$?
```

## Assembler and linking

`hola.s` is a "hello world" written in 32-bit assembler. You can assemble and link it by hand, with `as` and `ld`, or let
`gcc` do both steps.

By hand (the paths are those of the GCC library of SaguiOS):

```sh
as -o hola.o hola.s
ld -m elf_i386 -T /apps/gcc/sagui/programa.ld -o holas /apps/lib/gcc/i686-pc-linux-gnu/13.3.0/crt1.o hola.o /apps/lib/gcc/i686-pc-linux-gnu/13.3.0/libc.a
./holas
```

With `gcc`, in one step:

```sh
gcc -o hola2 hola.s && ./hola2
```

Both ways print `Hola desde as y ld dentro del SaguiOS`.

To look inside a program:

```sh
nm hola.o
objdump -d hola.o | head -12
size hola2
```

## C++ programs

`hola.cpp` uses `iostream`, `string`, `vector`, `map`, algorithms and exceptions:

```sh
g++ -O2 -o holacpp hola.cpp && ./holacpp
```

The output starts with `Hola desde g++ dentro del SaguiOS`, then the sorted words, the sum from 1 to 10 (55), and it ends
with `bien: excepcion capturada`. The example does not name the standard; if you want to fix C++20, add `-std=c++20`.

## Threads and thread_local

`hilos.cpp` starts four threads with `std::thread`, protects a total with `std::mutex` and uses `thread_local`:

```sh
g++ -O2 -o hilos hilos.cpp && ./hilos
```

The program prints `total 2002030, propio del principal 7`. SaguiOS does not set up per-thread storage (TLS):
`thread_local` works, but it is an emulated copy and runs slower than a normal variable.

## Patches and pkg-config

`patch` applies a file of changes made with `diff -u`:

```sh
printf 'uno\ndos\ntres\n' > a.txt
printf 'uno\nDOS\ntres\n' > b.txt
diff -u a.txt b.txt > c.patch
patch a.txt < c.patch && cat a.txt
```

`pkg-config` reads a `.pc` file and tells you which options a library needs. First create a test `.pc` file,
`pc/hola.pc`:

```sh
mkdir -p pc
printf 'Name: hola\nDescription: prueba\nVersion: 1.2\nCflags: -I/opt/hola\nLibs: -lhola\n' > pc/hola.pc
```

Then:

```sh
PKG_CONFIG_PATH=/tmp/ej/pc pkg-config --cflags --libs hola
```

With that file, the output includes `-I/opt/hola` and `-lhola`, and `--modversion` gives `1.2`.

## Projects with CMake

`cmake` (version 3.28.3) prepares and builds projects that come with a `CMakeLists.txt`, using GNU make underneath. There
are two examples: `cmake-c` and `cmake-cpp`.

```sh
cp -r /apps/gcc/ejemplos/cmake-cpp /tmp/pp && cd /tmp/pp
cmake -B o
cmake --build o
o/lista
```

`cmake -B o` prepares the project in the folder `o` and `cmake --build o` builds it. If you change a file and repeat the
second command, only what has changed is built.

- Use a folder with a **short path** (about 30 characters): SaguiOS accepts paths of up to 127 characters, and CMake creates
  very deep folders inside it.
- CMake does not download files: `file(DOWNLOAD)` and `FetchContent` with an internet address fail and say so. Download
  them first with `curl`.
- `ctest`, `cpack` and `ccmake` are not included.

## Limits to know

- **There is no debugger** (`gdb`) and no shared libraries: everything goes inside each program.
- **No LTO**, no plugins and no memory sanitizers.
- GCC's error messages are in **English**.
- In the Terminal, `printf` is interpreted by the shell itself: if you write a `%` into a file with `printf`, write `%%`.
- `thread_local` is emulated, as said above.

## Where things are

- `/apps/bin`: the programs (`gcc`, `g++`, `as`, `ld`...).
- `/apps/libexec/gcc`: the compiler components (`cc1`, `cc1plus`, `collect2`).
- `/apps/lib/gcc`: the start-up and link libraries (`crt1.o`, `libc.a`, `libgcc.a`, `libstdc++.a`, `specs`).
- `/apps/include/c++`: the C++ standard library.
- `/apps/gcc`: the examples (`ejemplos/`), the SaguiOS headers (`sagui/include/`), the `leeme.txt` and the licenses.

## Licenses

GCC and the binutils are GPL-3.0-or-later. The runtime libraries (libgcc and libstdc++) carry the GCC exception, so the
program you compile can have the license you want. GMP, MPFR and MPC are LGPL-3.0-or-later.

## Other guides

- [C on SaguiOS](c_EN.md) and [TCC](../tcc.md): the built-in compiler and the Tiny C Compiler (for windows, games and memory errors).
- [Make](../make.md): to compile projects with many files.
- [Programming on SaguiOS](indice_EN.md): the other languages.
