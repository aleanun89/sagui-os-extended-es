// SPDX-License-Identifier: LGPL-2.1-or-later
// anchos.h - caracteres anchos de Luanti en SaguiOS (D675), incluido a la fuerza (-include): la libc común no tiene <wchar.h> y la libstdc++ va sin wchar_t (D671); std::wstring
// sí existe (es una plantilla). Aquí, lo poco que Luanti e IrrlichtMt piden además, en línea.
#pragma once
#include <cwchar>
#include <cwctype>
#include <cctype>
#include <cstddef>
#include <cstdlib>
#include <cerrno>
#include <string>
inline size_t wcslen(const wchar_t *s) { size_t n = 0; while (s[n]) n++; return n; }
inline int wcscmp(const wchar_t *a, const wchar_t *b) { while (*a && *a == *b) { a++; b++; } return *a < *b ? -1 : *a > *b; }
inline unsigned long wcstoul(const wchar_t *s, wchar_t **fin, int base)
{
	// Los números son ASCII: se copian a una cadena estrecha y se cuenta lo que consumió strtoul.
	char t[48]; size_t n = 0;
	while (n < sizeof t - 1 && s[n] > 0 && s[n] < 128) { t[n] = (char)s[n]; n++; }
	t[n] = 0;
	char *f; unsigned long v = strtoul(t, &f, base);
	if (fin) *fin = const_cast<wchar_t *>(s) + (f - t);
	return v;
}
// La configuración regional del SaguiOS es «C» con textos ISO-8859-1: cada byte es su carácter.
inline size_t mbstowcs(wchar_t *d, const char *s, size_t n) { size_t i = 0; for (; i < n; i++) { d[i] = (unsigned char)s[i]; if (!s[i]) break; } return i; }
namespace std { using ::wcslen; using ::wcscmp; using ::wcstoul; }
#ifndef _GLIBCXX_USE_WCHAR_T
namespace std {
inline wstring sagui_ancha(const string &s) { return wstring(s.begin(), s.end()); }
inline wstring to_wstring(int v) { return sagui_ancha(to_string(v)); }
inline wstring to_wstring(unsigned v) { return sagui_ancha(to_string(v)); }
inline wstring to_wstring(long v) { return sagui_ancha(to_string(v)); }
inline wstring to_wstring(unsigned long v) { return sagui_ancha(to_string(v)); }
}
#endif

// Las clases de caracteres, en ASCII y Latin-1 (lo demás cuenta como letra).
#ifndef WEOF
typedef unsigned int wint_t;
#define WEOF ((wint_t)-1)
#endif
inline int iswspace(wint_t c) { return c < 128 ? isspace((int)c) : c == 0xA0 || c == 0x2028 || c == 0x2029 || c == 0x3000 || (c >= 0x2000 && c <= 0x200A); }
inline int iswcntrl(wint_t c) { return c < 32 || (c >= 127 && c < 160); }
inline int iswpunct(wint_t c) { return c < 128 ? ispunct((int)c) : (c >= 0xA1 && c <= 0xBF) || c == 0xD7 || c == 0xF7 || (c >= 0x2010 && c <= 0x205E); }
inline int iswalnum(wint_t c) { return c < 128 ? isalnum((int)c) : !iswspace(c) && !iswcntrl(c) && !iswpunct(c); }
namespace std { using ::iswspace; using ::iswcntrl; using ::iswpunct; using ::iswalnum; }
