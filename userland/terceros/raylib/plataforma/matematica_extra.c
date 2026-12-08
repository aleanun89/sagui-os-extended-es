// SPDX-License-Identifier: GPL-3.0-only
/* matematica_extra.c - lo que raylib usa de la libm y la libc de SaguiOS no trae (D639). Débiles: si la libc lo trae algún día, gana ella. */
#include <math.h>

__attribute__((weak)) float hypotf(float x, float y) { return sqrtf(x * x + y * y); }
