/* dirent.h - lectura de carpetas (sobre listar() del SaguiOS) (D184).
 *
 * Parte de la libc común (userland/libc, D210; nació con NetSurf, D184)
 * sobre la libsagui; las funciones están en los .c de userland/libc/. */
#ifndef NS_DIRENT_H
#define NS_DIRENT_H

#include <sys/types.h>
#define DT_UNKNOWN 0
#define DT_DIR     4
#define DT_REG     8
/* D671: los demás tipos de POSIX (el SaguiOS solo da DT_DIR y DT_REG; la libstdc++ los nombra). */
#define DT_FIFO    1
#define DT_CHR     2
#define DT_BLK     6
#define DT_LNK     10
#define DT_SOCK    12
struct dirent {
    ino_t d_ino;
    unsigned char d_type;
    char d_name[256];
};
typedef struct ns_pasta DIR;
DIR           *opendir(const char *caminho);
struct dirent *readdir(DIR *d);
int            closedir(DIR *d);
/* D648: dirfd da un descriptor de verdad (ABRIR_PASTA), que se abre la primera vez que se pide y cierra closedir;
 * fdopendir se queda con el suyo. */
int            dirfd(DIR *d);
DIR           *fdopendir(int fd);
void           rewinddir(DIR *d);
int scandir(const char *caminho, struct dirent ***lista,
            int (*filtro)(const struct dirent *),
            int (*cmp)(const struct dirent **, const struct dirent **));
int alphasort(const struct dirent **a, const struct dirent **b);
#endif
