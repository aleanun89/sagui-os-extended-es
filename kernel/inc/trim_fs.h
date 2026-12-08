// SPDX-License-Identifier: GPL-2.0-or-later
/* trim_fs.h - TRIM del espacio libre de un sistema de archivos montado (D621).
 *
 * Cada sistema de archivos que sabe recorrer su mapa de bloques libres (ext2, FAT32) ofrece
 * "trim": una función que mira UN trozo (un grupo de bloques, un tramo de la FAT) con el
 * cerrojo de los sistemas de archivos (trava_fs) ya tomado y manda los descartes de los tramos
 * libres que encuentre con trim_fs_tramo. trim_fs_montagem la llama en bucle soltando el
 * cerrojo y cediendo la CPU entre trozos: el sistema no se congela. */
#ifndef SAGUI_TRIM_FS_H
#define SAGUI_TRIM_FS_H
#include "tipos.h"
#include "disco.h"

struct montagem;

typedef struct {
    uint32_t min_setores;   /* tramos más cortos no se descartan */
    uint32_t tramos;        /* tramos descartados */
    uint64_t bytes;         /* bytes descartados */
    int      erro;          /* primer error del disco (se sigue hasta el final del trozo, no más) */
} trim_est_t;

/* Descarta [lba, lba+n) del volumen "vol" (sectores del volumen), con trava_fs tomado y todo lo
 * pendiente del volumen ya en el disco. El tramo se encoge hacia dentro hasta los bloques de 4 KB
 * de la caché de discos (sector múltiplo de 8 del disco entero): jamás se descarta nada fuera de
 * lo pedido. Los tramos más cortos que est->min_setores se ignoran. Devuelve 0 o un ERRO_*. */
int trim_fs_tramo(disco_t *vol, uint32_t lba, uint32_t n, trim_est_t *est);

/* Vacía todo lo pendiente de este volumen hasta el dispositivo: antes de mirar el mapa de
 * bloques libres, los metadatos (y los datos) que lo dejarían distinto en el disco ya tienen
 * que haberse grabado. */
int trim_fs_sincronizar(disco_t *vol);

/* El punto de entrada (llamada al sistema): el montaje exacto "ponto". min_kb = 0: 1024. */
int trim_fs_montagem(const char *ponto, uint32_t min_kb, uint32_t *tramos, uint32_t *kb);

#endif
