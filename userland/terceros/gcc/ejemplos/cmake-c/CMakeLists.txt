# SPDX-License-Identifier: GPL-3.0-or-later
# Un proyecto de C con CMake dentro del SaguiOS (D648): una biblioteca, un programa y preguntas al compilador.
#   cp -r /apps/gcc/ejemplos/cmake-c /tmp/pc; cd /tmp/pc; cmake -B o; cmake --build o; o/saludo
cmake_minimum_required(VERSION 3.16)
project(Saludo C)
set(CMAKE_C_STANDARD 11)

include(CheckCSourceCompiles)
include(CheckFunctionExists)
include(CheckTypeSize)
check_c_source_compiles("int main(void) { int x = __builtin_popcount(7); return x - 3; }" TIENE_POPCOUNT)
check_c_source_compiles("int main(void) { return no_declarada; }" TIENE_DISPARATE)
check_function_exists(socketpair TIENE_SOCKETPAIR)
check_function_exists(funcion_que_no_existe TIENE_INVENTADA)
check_type_size("void *" BYTES_PUNTERO)
configure_file(config.h.in config.h)

add_library(cuentas STATIC cuentas.c)
target_include_directories(cuentas PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
add_executable(saludo principal.c)
target_include_directories(saludo PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")
target_link_libraries(saludo PRIVATE cuentas m)
