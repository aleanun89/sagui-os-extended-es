// SPDX-License-Identifier: GPL-3.0-only
/* xfs_godown.c - apaga de golpe un XFS montado en el Linux de pruebas (h621, D623): pide al
 * kernel que deje de escribir en el volumen como tras un corte de luz, con el diario ya en el
 * disco pero sin los metadatos en su sitio. Así se fabrican discos con el diario sucio sin
 * root en el PC (se ejecuta dentro de la máquina virtual Linux de tests/xfs_linux.py).
 *
 * La orden es la ioctl pública «going down» de XFS (_IOR('X', 125, uint32_t)); el argumento
 * dice qué se graba antes: 0 = el superbloque y el diario, 1 = solo el diario, 2 = nada.
 * Uso: xfs_godown CARPETA_MONTADA [0|1|2] */
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/ioctl.h>

int main(int argc, char **argv)
{
    if (argc < 2) { fprintf(stderr, "uso: xfs_godown CARPETA [0|1|2]\n"); return 2; }
    int fd = open(argv[1], O_RDONLY);
    if (fd < 0) { perror(argv[1]); return 2; }
    uint32_t modo = argc > 2 ? (uint32_t)atoi(argv[2]) : 1;
    int r = ioctl(fd, 0x8004587DUL, &modo);
    printf("xfs_godown %s %u: %d\n", argv[1], modo, r);
    return r ? 1 : 0;
}
