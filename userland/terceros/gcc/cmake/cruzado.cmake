# SPDX-License-Identifier: GPL-3.0-or-later
# cruzado.cmake - fichero de herramientas (toolchain) de CMake para compilar EN EL PC programas que corren en el
# SaguiOS (D647), con userland/terceros/gcc/cruzado.sh. Lo usa gcc.mk para construir el propio CMake de dentro.
# Los compiladores (SAGUI_CRUZADO_CC y SAGUI_CRUZADO_CXX, dos envoltorios de cruzado.sh) los pone gcc.mk.
set(CMAKE_SYSTEM_NAME SaguiOS)
set(CMAKE_SYSTEM_PROCESSOR i686)
# Platform/SaguiOS.cmake: un unix sin bibliotecas compartidas.
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}")
set(CMAKE_C_COMPILER "${SAGUI_CRUZADO_CC}")
set(CMAKE_CXX_COMPILER "${SAGUI_CRUZADO_CXX}")
set(CMAKE_AR ar)
set(CMAKE_RANLIB ranlib)
# Nada del PC: las cabeceras y bibliotecas las pone cruzado.sh.
set(CMAKE_FIND_ROOT_PATH "${CMAKE_CURRENT_LIST_DIR}/vacio")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
