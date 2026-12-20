# SPDX-License-Identifier: GPL-3.0-or-later
# Un proyecto de C++ con CMake dentro del SaguiOS (D648): hilos, un fichero generado al compilar y dos carpetas.
#   cp -r /apps/gcc/ejemplos/cmake-cpp /tmp/pp; cd /tmp/pp; cmake -B o; cmake --build o; o/lista
cmake_minimum_required(VERSION 3.16)
project(Lista CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Threads REQUIRED)

add_custom_command(OUTPUT generado.cpp
  COMMAND ${CMAKE_COMMAND} -DSALIDA=generado.cpp -P "${CMAKE_CURRENT_SOURCE_DIR}/generar.cmake"
  DEPENDS generar.cmake)
add_subdirectory(palabras)
add_executable(lista principal.cpp "${CMAKE_CURRENT_BINARY_DIR}/generado.cpp")
target_link_libraries(lista PRIVATE palabras Threads::Threads)
