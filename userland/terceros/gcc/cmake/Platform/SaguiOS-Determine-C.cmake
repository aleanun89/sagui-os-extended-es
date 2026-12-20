# SPDX-License-Identifier: GPL-3.0-or-later
# El compilador de C por defecto: gcc. El `cc` del SaguiOS es otro (el suyo, pequeño) y CMake lo probaría primero.
# Manda lo que se pida con CC o con -DCMAKE_C_COMPILER.
if(EXISTS /apps/bin/gcc AND NOT CMAKE_GENERATOR_CC)
  set(CMAKE_GENERATOR_CC /apps/bin/gcc)
endif()
