<!-- categoria: Programación/C; orden: 12; titulo: GCC -->
# GCC en SaguiOS (C y C++)

**GCC** es el compilador de C y de C++ de GNU. En SaguiOS va la versión 13.3.0, dentro del propio sistema: puedes
escribir un programa, compilarlo y ejecutarlo sin salir de SaguiOS. Además de `gcc` (C) trae `g++` (C++), las
herramientas de ensamblador y enlazado (binutils), `patch` y `pkg-config`.

Para empezar con C, la guía más sencilla es [C en SaguiOS](c.md), que usa el compilador propio `cc`. Esta guía
explica el GCC completo, que es más grande y lento, pero entiende más lenguaje y trae C++.

## Qué trae

Todo está en `/apps/bin` (la partición de aplicaciones), así que basta con escribir el nombre en el Terminal:

| Orden | Para qué sirve |
|-------|----------------|
| `gcc` | compilar C |
| `g++` | compilar C++ (con la biblioteca estándar completa de C++20) |
| `as` | ensamblar un archivo `.s` (ensamblador de 32 bits, sintaxis AT&T) |
| `ld` | enlazar los archivos objeto para formar un programa |
| `ar`, `ranlib` | crear y ordenar bibliotecas (`.a`) |
| `nm`, `objdump`, `readelf`, `size`, `strip`, `strings` | mirar y reducir los archivos binarios |
| `addr2line`, `c++filt` | convertir direcciones a líneas y nombres de C++ a legibles |
| `patch` | aplicar un parche (un archivo `diff -u`) a un texto |
| `pkg-config` | dar las opciones de compilación de una biblioteca |
| `cmake` | preparar y compilar proyectos con `CMakeLists.txt` |

GCC no tiene icono en el menú Inicio: se usa desde el **Terminal**. Los programas que salen son **estáticos**: llevan
dentro todo lo que necesitan, con la biblioteca de C de SaguiOS (`<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<math.h>`,
`<pthread.h>`, los sockets...). Las cabeceras de SaguiOS `<sagui.h>` y `<gui.h>` también están, pero las ventanas con este GCC no están probadas todavía: para ventanas, la vía probada es [TCC](../tcc.md).

**Aviso de memoria:** el compilador de C++ (`cc1plus`) necesita bastante RAM. Para programas medianos, de 256 a 512 MB;
las pruebas se hicieron con 512 MB. Para programas grandes, es mejor compilar en el PC.

## Tu primer programa en C

Copia los ejemplos a una carpeta de trabajo, por ejemplo `/tmp/ej`:

```sh
cp -r /apps/gcc/ejemplos /tmp/ej
cd /tmp/ej
```

Compila y ejecuta el programa `hola.c`, con dos argumentos (el programa cuenta también su propio nombre, así que son 3):

```sh
gcc -O2 -Wall -o hola hola.c
./hola uno dos
```

La salida es esta:

```text
Hola desde gcc dentro del SaguiOS (3 argumentos)
  argumento 1: uno (3 letras)
  argumento 2: dos (3 letras)
10! = 3628800
```

`-O2` activa las optimizaciones y `-Wall` muestra los avisos. El programa cuenta sus argumentos, los recorre y calcula
un factorial con una función recursiva.

Si el programa tiene un error, GCC dice el archivo, la línea y la columna. Por ejemplo, con un archivo `mal.c` que usa
una variable que no existe, la orden termina con un código de error 1:

```sh
gcc -c mal.c; echo SALIDA=$?
```

## Ensamblador y enlazado

`hola.s` es un «hola mundo» escrito en ensamblador de 32 bits. Puedes ensamblarlo y enlazarlo a mano, con `as` y
`ld`, o dejar que `gcc` haga los dos pasos.

A mano (las rutas son las de la biblioteca de GCC de SaguiOS):

```sh
as -o hola.o hola.s
ld -m elf_i386 -T /apps/gcc/sagui/programa.ld -o holas /apps/lib/gcc/i686-pc-linux-gnu/13.3.0/crt1.o hola.o /apps/lib/gcc/i686-pc-linux-gnu/13.3.0/libc.a
./holas
```

Con `gcc`, en un paso:

```sh
gcc -o hola2 hola.s && ./hola2
```

Las dos formas imprimen `Hola desde as y ld dentro del SaguiOS`.

Para ver lo que hay dentro de un programa:

```sh
nm hola.o
objdump -d hola.o | head -12
size hola2
```

## Programas en C++

`hola.cpp` usa `iostream`, `string`, `vector`, `map`, algoritmos y excepciones:

```sh
g++ -O2 -o holacpp hola.cpp && ./holacpp
```

La salida empieza con `Hola desde g++ dentro del SaguiOS`, sigue con las palabras ordenadas, la suma de 1 a 10 (55) y
termina con `bien: excepcion capturada`. El ejemplo no indica el estándar; si quieres fijar C++20, añade `-std=c++20`.

## Hilos y thread_local

`hilos.cpp` crea cuatro hilos con `std::thread`, protege un total con `std::mutex` y usa `thread_local`:

```sh
g++ -O2 -o hilos hilos.cpp && ./hilos
```

El programa imprime `total 2002030, propio del principal 7`. El SaguiOS no prepara el almacenamiento por hilo (TLS):
`thread_local` funciona, pero es una copia emulada y va más despacio que una variable normal.

## Parches y pkg-config

`patch` aplica un archivo de cambios hecho con `diff -u`:

```sh
printf 'uno\ndos\ntres\n' > a.txt
printf 'uno\nDOS\ntres\n' > b.txt
diff -u a.txt b.txt > c.patch
patch a.txt < c.patch && cat a.txt
```

`pkg-config` lee un archivo `.pc` y dice qué opciones necesita una biblioteca. Crea primero un archivo de prueba,
`pc/hola.pc`:

```sh
mkdir -p pc
printf 'Name: hola\nDescription: prueba\nVersion: 1.2\nCflags: -I/opt/hola\nLibs: -lhola\n' > pc/hola.pc
```

Y después pregunta por él:

```sh
PKG_CONFIG_PATH=/tmp/ej/pc pkg-config --cflags --libs hola
```

Con ese archivo, la salida incluye `-I/opt/hola` y `-lhola`, y `--modversion` da `1.2`.

## Proyectos con CMake

`cmake` (versión 3.28.3) prepara y compila proyectos que traen un `CMakeLists.txt`, con GNU make por debajo. Hay dos
ejemplos: `cmake-c` y `cmake-cpp`.

```sh
cp -r /apps/gcc/ejemplos/cmake-cpp /tmp/pp && cd /tmp/pp
cmake -B o
cmake --build o
o/lista
```

`cmake -B o` prepara el proyecto en la carpeta `o` y `cmake --build o` lo compila. Si cambias un archivo y repites la
segunda orden, solo se compila lo que ha cambiado.

- Usa una carpeta con una **ruta corta** (unos 30 caracteres): SaguiOS admite rutas de 127 como mucho y CMake crea carpetas
  muy hondas dentro de ella.
- CMake no descarga archivos: `file(DOWNLOAD)` y `FetchContent` con una dirección de internet fallan y lo dicen. Bájalos
  antes con `curl`.
- No están `ctest`, `cpack` ni `ccmake`.

## Límites que conviene saber

- **No hay depurador** (`gdb`) ni bibliotecas compartidas: todo va dentro de cada programa.
- **Sin LTO**, sin complementos ni sanitizadores de memoria.
- Los mensajes de error de GCC salen en **inglés**.
- En el Terminal, `printf` lo interpreta el propio shell: si escribes un `%` en un archivo con `printf`, escribe `%%`.
- `thread_local` es emulado, como se dijo antes.

## Dónde está cada cosa

- `/apps/bin`: los programas (`gcc`, `g++`, `as`, `ld`...).
- `/apps/libexec/gcc`: los componentes del compilador (`cc1`, `cc1plus`, `collect2`).
- `/apps/lib/gcc`: las bibliotecas de arranque y de enlace (`crt1.o`, `libc.a`, `libgcc.a`, `libstdc++.a`, `specs`).
- `/apps/include/c++`: la biblioteca estándar de C++.
- `/apps/gcc`: los ejemplos (`ejemplos/`), las cabeceras de SaguiOS (`sagui/include/`), el `leeme.txt` y las licencias.

## Licencias

GCC y las binutils son GPL-3.0-or-later. La biblioteca de ejecución (libgcc y libstdc++) lleva la excepción de GCC,
así que el programa que compiles puede tener la licencia que quieras. GMP, MPFR y MPC son LGPL-3.0-or-later.

## Otras guías

- [C en SaguiOS](c.md) y [TCC](../tcc.md): el compilador propio y el Tiny C Compiler (para ventanas, juegos y errores de memoria).
- [Make](../make.md): para compilar proyectos con muchos archivos.
- [Programar en SaguiOS](indice.md): los demás lenguajes.
