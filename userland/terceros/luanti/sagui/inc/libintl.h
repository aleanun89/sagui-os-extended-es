/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* libintl.h - la parte de gettext que usa Luanti (D675), hecha en sagui/intl_sagui.cpp: lee el .po del idioma tal cual. */
#ifndef SAGUI_LIBINTL_H
#define SAGUI_LIBINTL_H
#ifdef __cplusplus
extern "C" {
#endif
char *gettext(const char *msgid);
char *dgettext(const char *domain, const char *msgid);
char *ngettext(const char *msgid, const char *msgid_plural, unsigned long n);
char *bindtextdomain(const char *domain, const char *dir);
char *textdomain(const char *domain);
char *bind_textdomain_codeset(const char *domain, const char *codeset);
#ifdef __cplusplus
}
#endif
#endif
