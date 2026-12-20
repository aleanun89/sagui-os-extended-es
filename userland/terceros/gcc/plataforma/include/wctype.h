/* SPDX-License-Identifier: GPL-3.0-or-later */
/* wctype.h - lo mínimo de <wctype.h> para las binutils (D647): towlower/towupper solo de ASCII. */
#ifndef SAGUI_GCC_WCTYPE_H
#define SAGUI_GCC_WCTYPE_H
#include <wchar.h>
static inline wint_t towlower(wint_t c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }
static inline wint_t towupper(wint_t c) { return (c >= 'a' && c <= 'z') ? c - 32 : c; }
#endif
