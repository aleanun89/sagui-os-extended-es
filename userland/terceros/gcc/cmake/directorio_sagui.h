/* SPDX-License-Identifier: GPL-3.0-or-later
 * directorio_sagui.h - solo para Source/kwsys/Directory.cxx de CMake (D648, con -include desde proyecto_sagui.cmake).
 * El readdir del SaguiOS no da «.» ni «..» (POSIX lo permite), y CMake cuenta con los dos: para el porcentaje de
 * progreso resta 3 a los ficheros de una carpeta (esos dos y count.txt) y salía «[-25%]». Aquí se dan primero. */
#ifndef DIRECTORIO_SAGUI_H
#define DIRECTORIO_SAGUI_H
#include <cstring>
#include <dirent.h>

struct SaguiDir {
  DIR *real;
  int puntos;
  struct dirent e;
};

static inline SaguiDir *sagui_opendir(const char *ruta)
{
  DIR *d = opendir(ruta);
  if (!d) return nullptr;
  SaguiDir *s = new SaguiDir;
  s->real = d;
  s->puntos = 0;
  std::memset(&s->e, 0, sizeof s->e);
  s->e.d_type = DT_DIR;
  return s;
}

static inline struct dirent *sagui_readdir(SaguiDir *s)
{
  if (s->puntos < 2) {
    std::strcpy(s->e.d_name, s->puntos++ ? ".." : ".");
    return &s->e;
  }
  return readdir(s->real);
}

static inline int sagui_closedir(SaguiDir *s)
{
  int r = closedir(s->real);
  delete s;
  return r;
}

#define DIR SaguiDir
#define opendir sagui_opendir
#define readdir sagui_readdir
#define closedir sagui_closedir
#endif
