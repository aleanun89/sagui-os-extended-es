<!-- categoria: Programación/C; orden: 12; titulo: GCC -->
# GCC no SaguiOS (C e C++)

O **GCC** é o compilador de C e de C++ do projeto GNU. O SaguiOS traz a versão 13.3.0, dentro do próprio sistema:
você pode escrever um programa, compilá-lo e executá-lo sem sair do SaguiOS. Além de `gcc` (C), inclui `g++` (C++), as
ferramentas de montagem e ligação (binutils), `patch` e `pkg-config`.

Para dar o primeiro passo em C, o guia mais simples é [C no SaguiOS](c_PT.md), que usa o compilador próprio `cc`. Este
guia explica o GCC completo, que é maior e mais lento, mas entende mais da linguagem e traz C++.

## O que traz

Tudo fica em `/apps/bin` (a partição de aplicativos), então basta digitar o nome no Terminal:

| Comando | Para que serve |
|---------|----------------|
| `gcc` | compilar C |
| `g++` | compilar C++ (com a biblioteca padrão completa de C++20) |
| `as` | montar um arquivo `.s` (montador de 32 bits, sintaxe AT&T) |
| `ld` | ligar os arquivos objeto para formar um programa |
| `ar`, `ranlib` | criar e indexar bibliotecas (`.a`) |
| `nm`, `objdump`, `readelf`, `size`, `strip`, `strings` | ver e reduzir arquivos binários |
| `addr2line`, `c++filt` | converter endereços em linhas e nomes de C++ em nomes legíveis |
| `patch` | aplicar um patch (um arquivo `diff -u`) a um texto |
| `pkg-config` | dar as opções de compilação de uma biblioteca |
| `cmake` | preparar e compilar projetos com `CMakeLists.txt` |

O GCC não tem ícone no menu Iniciar: usa-se pelo **Terminal**. Os programas que ele gera são **estáticos**: levam dentro
tudo o que precisam, com a biblioteca C do SaguiOS (`<stdio.h>`, `<stdlib.h>`, `<string.h>`, `<math.h>`,
`<pthread.h>`, sockets...). Os cabeçalhos do SaguiOS `<sagui.h>` e `<gui.h>` também estão.

**Aviso de memória:** o compilador de C++ (`cc1plus`) precisa de bastante RAM. Para programas médios, de 256 a 512 MB;
os testes foram feitos com 512 MB. Para programas grandes, é melhor compilar no PC.

## Seu primeiro programa em C

Copie os exemplos para uma pasta de trabalho, por exemplo `/tmp/ej`:

```sh
cp -r /apps/gcc/ejemplos /tmp/ej
cd /tmp/ej
```

Compile e execute o programa `hola.c`, com dois argumentos (o programa também conta o próprio nome, então são 3):

```sh
gcc -O2 -Wall -o hola hola.c
./hola uno dos
```

A saída é:

```text
Hola desde gcc dentro del SaguiOS (3 argumentos)
  argumento 1: uno (3 letras)
  argumento 2: dos (3 letras)
10! = 3628800
```

`-O2` liga as otimizações e `-Wall` mostra os avisos. O programa conta os argumentos, percorre-os e calcula um fatorial
com uma função recursiva.

Se o programa tiver um erro, o GCC diz o arquivo, a linha e a coluna. Por exemplo, com um arquivo `mal.c` que usa uma
variável que não existe, o comando termina com o código de erro 1:

```sh
gcc -c mal.c; echo SALIDA=$?
```

## Montagem e ligação

`hola.s` é um "olá mundo" escrito em montador de 32 bits. Você pode montá-lo e ligá-lo à mão, com `as` e `ld`, ou deixar
o `gcc` fazer as duas etapas.

À mão (os caminhos são os da biblioteca do GCC do SaguiOS):

```sh
as -o hola.o hola.s
ld -m elf_i386 -T /apps/gcc/sagui/programa.ld -o holas /apps/lib/gcc/i686-pc-linux-gnu/13.3.0/crt1.o hola.o /apps/lib/gcc/i686-pc-linux-gnu/13.3.0/libc.a
./holas
```

Com o `gcc`, em uma etapa:

```sh
gcc -o hola2 hola.s && ./hola2
```

As duas formas imprimem `Hola desde as y ld dentro del SaguiOS`.

Para ver o que há dentro de um programa:

```sh
nm hola.o
objdump -d hola.o | head -12
size hola2
```

## Programas em C++

`hola.cpp` usa `iostream`, `string`, `vector`, `map`, algoritmos e exceções:

```sh
g++ -O2 -o holacpp hola.cpp && ./holacpp
```

A saída começa com `Hola desde g++ dentro del SaguiOS`, depois as palavras ordenadas, a soma de 1 a 10 (55) e termina com
`bien: excepcion capturada`. O exemplo não indica o padrão; se quiser fixar C++20, acrescente `-std=c++20`.

## Threads e thread_local

`hilos.cpp` cria quatro threads com `std::thread`, protege um total com `std::mutex` e usa `thread_local`:

```sh
g++ -O2 -o hilos hilos.cpp && ./hilos
```

O programa imprime `total 2002030, propio del principal 7`. O SaguiOS não prepara o armazenamento por thread (TLS):
`thread_local` funciona, mas é uma cópia emulada e roda mais devagar que uma variável comum.

## Patches e pkg-config

O `patch` aplica um arquivo de mudanças feito com `diff -u`:

```sh
printf 'uno\ndos\ntres\n' > a.txt
printf 'uno\nDOS\ntres\n' > b.txt
diff -u a.txt b.txt > c.patch
patch a.txt < c.patch && cat a.txt
```

O `pkg-config` lê um arquivo `.pc` e diz quais opções uma biblioteca precisa. Primeiro crie um arquivo `.pc` de teste,
`pc/hola.pc`:

```sh
mkdir -p pc
printf 'Name: hola\nDescription: prueba\nVersion: 1.2\nCflags: -I/opt/hola\nLibs: -lhola\n' > pc/hola.pc
```

Depois:

```sh
PKG_CONFIG_PATH=/tmp/ej/pc pkg-config --cflags --libs hola
```

Com esse arquivo, a saída inclui `-I/opt/hola` e `-lhola`, e `--modversion` dá `1.2`.

## Projetos com CMake

O `cmake` (versão 3.28.3) prepara e compila projetos que trazem um `CMakeLists.txt`, usando o GNU make por baixo. Há dois
exemplos: `cmake-c` e `cmake-cpp`.

```sh
cp -r /apps/gcc/ejemplos/cmake-cpp /tmp/pp && cd /tmp/pp
cmake -B o
cmake --build o
o/lista
```

`cmake -B o` prepara o projeto na pasta `o` e `cmake --build o` o compila. Se você mudar um arquivo e repetir o segundo
comando, só é compilado o que mudou.

- Use uma pasta com um **caminho curto** (uns 30 caracteres): o SaguiOS aceita caminhos de no máximo 127 caracteres e o CMake
  cria pastas muito fundas dentro dela.
- O CMake não baixa arquivos: `file(DOWNLOAD)` e `FetchContent` com um endereço da internet falham e avisam. Baixe-os antes
  com o `curl`.
- Não há `ctest`, `cpack` nem `ccmake`.

## Limites que convém conhecer

- **Não há depurador** (`gdb`) nem bibliotecas compartilhadas: tudo fica dentro de cada programa.
- **Sem LTO**, sem plugins e sem sanitizadores de memória.
- As mensagens de erro do GCC saem em **inglês**.
- No Terminal, o `printf` é interpretado pelo próprio shell: se você escrever um `%` num arquivo com `printf`, escreva `%%`.
- O `thread_local` é emulado, como foi dito antes.

## Onde fica cada coisa

- `/apps/bin`: os programas (`gcc`, `g++`, `as`, `ld`...).
- `/apps/libexec/gcc`: os componentes do compilador (`cc1`, `cc1plus`, `collect2`).
- `/apps/lib/gcc`: as bibliotecas de início e de ligação (`crt1.o`, `libc.a`, `libgcc.a`, `libstdc++.a`, `specs`).
- `/apps/include/c++`: a biblioteca padrão de C++.
- `/apps/gcc`: os exemplos (`ejemplos/`), os cabeçalhos do SaguiOS (`sagui/include/`), o `leeme.txt` e as licenças.

## Licenças

O GCC e as binutils são GPL-3.0-or-later. As bibliotecas de execução (libgcc e libstdc++) têm a exceção do GCC, então o
programa que você compilar pode ter a licença que quiser. GMP, MPFR e MPC são LGPL-3.0-or-later.

## Outros guias

- [C no SaguiOS](c_PT.md) e [TCC](../tcc.md): o compilador próprio e o Tiny C Compiler (para janelas, jogos e erros de memória).
- [Make](../make.md): para compilar projetos com muitos arquivos.
- [Programar no SaguiOS](indice_PT.md): as outras linguagens.
