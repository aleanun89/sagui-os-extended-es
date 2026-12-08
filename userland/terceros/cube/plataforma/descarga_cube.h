// SPDX-License-Identifier: zlib
/* descarga_cube.h - la ventana «Descargar los datos originales de Cube» (D543, ampliación). */
#ifndef DESCARGA_CUBE_H
#define DESCARGA_CUBE_H

#define CUBE_DATOS_URL    "https://sourceforge.net/projects/cube/files/cube/2005_08_29/cube_2005_08_29_unix.tar.gz/download"
#define CUBE_DATOS_WEB    "https://cubeengine.com/"
#define CUBE_DATOS_SHA256 "f531fdeaa30e5af430b1c9c8eaeb44c92e349490d6235261368049e3915720c4"
#define CUBE_DATOS_TAM    30412318u      /* bytes del paquete (la barra de progreso y el aviso) */
#define CUBE_DATOS_DEST   "/jogos/Cube"

typedef struct {
    const char *url;       /* NULL = CUBE_DATOS_URL */
    const char *sha256;    /* 64 cifras hexadecimales; NULL = CUBE_DATOS_SHA256 */
    unsigned    tam;       /* 0 = CUBE_DATOS_TAM */
    const char *cacert;    /* autoridad PEM extra para wget (solo pruebas); NULL = la del sistema */
    const char *destino;   /* NULL = CUBE_DATOS_DEST */
    int         auto_iniciar;   /* empieza a bajar sin esperar el botón (solo pruebas) */
} descarga_cfg_t;

/* Abre la ventana. Devuelve 1 si se instalaron los datos y la persona pulsó «Jugar»; 0 en otro caso. */
int descarga_cube(const descarga_cfg_t *cfg);

#endif
