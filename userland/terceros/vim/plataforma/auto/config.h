/* SPDX-License-Identifier: GPL-3.0-only */
/* auto/config.h - la que ./configure de Vim generaría, escrita a mano para SaguiOS (D627).
 * Vim para terminal, sin GUI, sin X, sin intérpretes externos, sin tlib: usa solo sus termcaps incorporados
 * (xterm, ansi...), que es lo que el Terminal de SaguiOS entiende (D320). Los tipos de la libc común son de 32 bits. */
#ifndef VIM_SAGUI_CONFIG_H
#define VIM_SAGUI_CONFIG_H

#define UNIX 1
#define FEAT_NORMAL 1
#define VIM_SIZEOF_INT 4
#define VIM_SIZEOF_LONG 4
#define SIZEOF_OFF_T 4
#define SIZEOF_TIME_T 4
#define USEMEMMOVE 1
#define SYS_SELECT_WITH_SYS_TIME 1
#define SELECT_TYPE_ARG234 (fd_set *)
#define HAVE_ATTRIBUTE_UNUSED 1
#define HAVE_DATE_TIME 1
#define TGETENT_ZERO_ERR 0

/* funciones de la libc común */
#define HAVE_FSEEKO 1
#define HAVE_FSYNC 1
#define HAVE_FTRUNCATE 1
#define HAVE_GETCWD 1
#define HAVE_GETPWNAM 1
#define HAVE_GETPWUID 1
#define HAVE_GETTIMEOFDAY 1
#define HAVE_LOCALTIME_R 1
#define HAVE_LSTAT 1
#define HAVE_MEMSET 1
#define HAVE_OPENDIR 1
#define HAVE_PUTENV 1
#define HAVE_QSORT 1
#define HAVE_READLINK 1
#define HAVE_RENAME 1
#define HAVE_SELECT 1
#define HAVE_SETENV 1
#define HAVE_SIGACTION 1
#define HAVE_SIGPROCMASK 1
#define HAVE_STRCASECMP 1
#define HAVE_STRERROR 1
#define HAVE_STRFTIME 1
#define HAVE_STRNCASECMP 1
#define HAVE_STRPBRK 1
#define HAVE_STRTOL 1
#define HAVE_UNSETENV 1
#define HAVE_USLEEP 1
#define HAVE_UTIME 1
#define HAVE_FD_CLOEXEC 1
#define HAVE_ISINF 1
#define HAVE_ISNAN 1
#define HAVE_SETSID 1
#define HAVE_SETPGID 1
#define HAVE_ST_BLKSIZE 1

/* cabeceras */
#define HAVE_DIRENT_H 1
#define HAVE_ERRNO_H 1
#define HAVE_FCNTL_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_LOCALE_H 1
#define HAVE_MATH_H 1
#define HAVE_POLL_H 1
#define HAVE_PWD_H 1
#define HAVE_SETJMP_H 1
#define HAVE_STDINT_H 1
#define HAVE_STRINGS_H 1
#define HAVE_SYS_IOCTL_H 1
#define HAVE_SYS_PARAM_H 1
#define HAVE_SYS_POLL_H 1
#define HAVE_SYS_RESOURCE_H 1
#define HAVE_SYS_SELECT_H 1
#define HAVE_SYS_TIME_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_SYS_UTSNAME_H 1
#define HAVE_TERMIOS_H 1
#define HAVE_UNISTD_H 1
#define HAVE_UTIME_H 1
#define HAVE_SYS_WAIT_H 1
#define HAVE_STDLIB_H 1
#define HAVE_STRING_H 1

#endif
