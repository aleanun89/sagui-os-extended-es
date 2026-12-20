/* SPDX-License-Identifier: LGPL-2.1-or-later */
/* endian.h de Luanti en SaguiOS (D675): el de la libc común más las conversiones de BSD y glibc que faltan en él. */
#ifndef SAGUI_LUANTI_ENDIAN_H
#define SAGUI_LUANTI_ENDIAN_H
#include_next <endian.h>
#ifndef be16toh
#define htobe16(x) __builtin_bswap16(x)
#define htobe32(x) __builtin_bswap32(x)
#define htobe64(x) __builtin_bswap64(x)
#define be16toh(x) __builtin_bswap16(x)
#define be32toh(x) __builtin_bswap32(x)
#define be64toh(x) __builtin_bswap64(x)
#define htole16(x) (x)
#define htole32(x) (x)
#define htole64(x) (x)
#define le16toh(x) (x)
#define le32toh(x) (x)
#define le64toh(x) (x)
#endif
#endif
