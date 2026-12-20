/* sys/statvfs.h - tamaño y sitio libre del volumen de una ruta (D648).
 *
 * Parte de la libc común (userland/libc, D210). De INFO_MONTAGENS; para lo que vive en la RAM del sistema (/tmp, /),
 * la memoria. Los nodos (f_files...) no se cuentan: 0. Funciones en recursos.c. */
#ifndef SAGUI_SYS_STATVFS_H
#define SAGUI_SYS_STATVFS_H
#include <sys/types.h>
typedef unsigned long fsblkcnt_t;
typedef unsigned long fsfilcnt_t;
struct statvfs {
    unsigned long f_bsize, f_frsize;
    fsblkcnt_t    f_blocks, f_bfree, f_bavail;
    fsfilcnt_t    f_files, f_ffree, f_favail;
    unsigned long f_fsid, f_flag, f_namemax;
};
#define ST_RDONLY 1
#define ST_NOSUID 2
int statvfs(const char *caminho, struct statvfs *s);
int fstatvfs(int fd, struct statvfs *s);   /* solo carpetas abiertas (open, dirfd); con ficheros, ENOTSUP */
#endif
