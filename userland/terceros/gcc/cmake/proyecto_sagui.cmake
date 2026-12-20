# SPDX-License-Identifier: GPL-3.0-or-later
# proyecto_sagui.cmake - lo incluye CMake justo después de «project(CMake ...)» (por CMAKE_PROJECT_CMake_INCLUDE,
# D648) al construir el CMake de dentro del SaguiOS: en vez de la libcurl y la nghttp2 que trae, la biblioteca
# «cmcurl» es sin_curl.c. Con CMAKE_USE_SYSTEM_CURL no se puede: obliga a una zlib «del sistema». Se cambia la
# orden add_subdirectory solo para esas dos carpetas; las fuentes de CMake no se tocan.
set(SAGUI_SIN_CURL "${CMAKE_CURRENT_LIST_DIR}/sin_curl.c")
macro(add_subdirectory _sagui_dir)
  if("${_sagui_dir}" STREQUAL "Utilities/cmcurl")
    add_library(cmcurl STATIC "${SAGUI_SIN_CURL}")
    target_include_directories(cmcurl PRIVATE "${CMake_SOURCE_DIR}/Utilities")
    add_library(LIBCURL INTERFACE)
  elseif("${_sagui_dir}" STREQUAL "Utilities/cmnghttp2")
    add_library(cmnghttp2 INTERFACE)
  else()
    _add_subdirectory("${_sagui_dir}" ${ARGN})
  endif()
endmacro()

# Reenlazar el cmake cuando cambia la libc común o la libstdc++ (SAGUI_REENLACE, de gcc.mk): cruzado.sh las añade al
# enlace por su cuenta y los Makefile de CMake no las ven.
function(_sagui_reenlace)
  set_property(TARGET cmake APPEND PROPERTY LINK_DEPENDS "${SAGUI_REENLACE}")
endfunction()
cmake_language(DEFER CALL _sagui_reenlace)

# «.» y «..» al listar carpetas (directorio_sagui.h).
set(SAGUI_DIRECTORIO "${CMAKE_CURRENT_LIST_DIR}/directorio_sagui.h")
function(_sagui_directorio)
  set_property(SOURCE "${CMake_SOURCE_DIR}/Source/kwsys/Directory.cxx" DIRECTORY "${CMake_SOURCE_DIR}/Source/kwsys"
    APPEND PROPERTY COMPILE_OPTIONS -include "${SAGUI_DIRECTORIO}")
endfunction()
cmake_language(DEFER CALL _sagui_directorio)
