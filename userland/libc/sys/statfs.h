/* sys/statfs.h - la forma de Linux de statvfs (D648). f_type es siempre 0: el SaguiOS no numera los sistemas de
 * ficheros. Parte de la libc común (userland/libc, D210). Funciones en recursos.c. */
#ifndef SAGUI_SYS_STATFS_H
#define SAGUI_SYS_STATFS_H
#include <sys/types.h>
struct statfs {
    long          f_type, f_bsize;
    unsigned long f_blocks, f_bfree, f_bavail, f_files, f_ffree;
    long          f_namelen, f_frsize;
};
int statfs(const char *caminho, struct statfs *s);
int fstatfs(int fd, struct statfs *s);
#endif
