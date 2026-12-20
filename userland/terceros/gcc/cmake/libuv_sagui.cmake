# SPDX-License-Identifier: GPL-3.0-or-later
# libuv_sagui.cmake - lo incluye CMake justo después de «project(libuv C)» en Utilities/cmlibuv (por
# CMAKE_PROJECT_libuv_INCLUDE, D647). La libuv que trae CMake no conoce el SaguiOS: al acabar ese directorio se le
# añaden los ficheros «posix» de la propia libuv (los que usan QNX o Haiku) y libuv_sagui.c, sin tocar sus fuentes.
set(_sagui_uv "${CMAKE_CURRENT_SOURCE_DIR}/src/unix")
set(_sagui_c "${CMAKE_CURRENT_LIST_DIR}/libuv_sagui.c")
function(_sagui_libuv_fuentes)
  target_sources(cmlibuv PRIVATE
    "${_sagui_uv}/posix-poll.c" "${_sagui_uv}/posix-hrtime.c"
    "${_sagui_uv}/no-fsevents.c" "${_sagui_uv}/no-proctitle.c" "${_sagui_c}")
endfunction()
cmake_language(DEFER CALL _sagui_libuv_fuentes)
