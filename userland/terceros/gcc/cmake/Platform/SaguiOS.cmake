# SPDX-License-Identifier: GPL-3.0-or-later
# Platform/SaguiOS.cmake - el SaguiOS para CMake (D647): un unix de 32 bits con ejecutables estáticos, sin
# bibliotecas compartidas (las .so del SaguiOS, D378, no se ofrecen a lo que se compila con CMake).
set(UNIX 1)
set(CMAKE_DL_LIBS "")
set(CMAKE_SHARED_LIBRARY_PREFIX "lib")
set(CMAKE_SHARED_LIBRARY_SUFFIX ".so")
set(CMAKE_STATIC_LIBRARY_PREFIX "lib")
set(CMAKE_STATIC_LIBRARY_SUFFIX ".a")
set(CMAKE_EXECUTABLE_SUFFIX "")
set_property(GLOBAL PROPERTY TARGET_SUPPORTS_SHARED_LIBS FALSE)
include(Platform/UnixPaths)

# Las aplicaciones, sus cabeceras y sus bibliotecas viven en /apps; las cabeceras de la libc, en
# /apps/gcc/sagui/include (las pone el «specs» de GCC: no hay que repetirlas con -I).
list(APPEND CMAKE_SYSTEM_PREFIX_PATH /apps)
list(APPEND CMAKE_SYSTEM_INCLUDE_PATH /apps/gcc/sagui/include)
list(APPEND CMAKE_PLATFORM_IMPLICIT_INCLUDE_DIRECTORIES /apps/gcc/sagui/include)

# «make install» sin decir dónde: /apps, no /usr/local (que está en el disco de memoria y se pierde al apagar).
if(CMAKE_INSTALL_PREFIX_INITIALIZED_TO_DEFAULT)
  set(CMAKE_INSTALL_PREFIX /apps CACHE PATH "Donde instala make install" FORCE)
endif()
