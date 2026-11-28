// SPDX-License-Identifier: GPL-2.0-or-later
/* r600_v4.h - los programas de gpu3d v4 para las Radeon R6xx/R7xx (D491).
 *
 * Con estas tarjetas la libsgl no manda TGSI (D480): traduce la RI de cada sombreador (sgl_r600.c) al código
 * máquina de la R600/R700 y lo entrega por GPU3D_OP_V4_PROGRAMA en este formato; el driver (gpu3d_r600.c) lo
 * comprueba palabra a palabra (r6v4_validar: solo instrucciones de flujo, ALU, lecturas de textura y de vértices y
 * exportaciones a la pantalla; nada que escriba en la memoria) y lo copia a la VRAM. gpu3d_v4_caps_t.formato
 * dice el formato (G3D4_FMT_R600) y formato_info la familia (R6V4_CAPS_*), porque la codificación cambia entre
 * R6xx y R7xx y el tamaño de la pila depende de la onda.
 *
 * Un programa = cabecera + npal palabras de 32 bits + una palabra 0 (la capa exige un 0 al final, como en el texto
 * de TGSI). El código empieza en la palabra 0 con las instrucciones de flujo (CF); las direcciones de las
 * cláusulas son de 64 bits desde ahí, como en la tarjeta. Se escribe sin cambios en la VRAM salvo las lecturas de
 * los atributos (vértices): el driver pone su formato (1 a 4 floats) según el dibujo (variantes por formato).
 *
 * Reparto de registros:
 *   vértices:   R0.x = índice del vértice; el atributo k en R(1 + k) (recurso 160 + k); exporta POS0 y nparam PARAM
 *               con la semántica sem[j]; las texturas son los recursos 16 + i (160 + 16 + i) y los muestreadores i
 *               (18 + i en el banco).
 *   fragmentos: las nparam entradas interpoladas en R0.. (sem[i]), gl_FragCoord en pos_gpr y gl_FrontFacing en
 *               face_gpr; exporta el color 0; texturas = recursos y muestreadores 0..7.
 *   uniformes:  el «constant file» (origen 256 + i): en vértices la constante 256 + i del banco, en fragmentos la i.
 * Solo tipos de C sin cabeceras (lo incluyen el kernel, la libsgl y las pruebas del PC). */
#ifndef SAGUI_R600_V4_H
#define SAGUI_R600_V4_H

#define R6V4_MAGIA      0x34563652u    /* «R6V4» */
#define R6V4_VERSAO     1u
#define R6V4_MAX_ATRIB  16
#define R6V4_MAX_PARAM  16
#define R6V4_MAX_AMOST  8
#define R6V4_MAX_GPR    120            /* los 4 últimos (124-127) son temporales de cláusula */
#define R6V4_MAX_GPR_VS 56             /* lo que el estado base da a los vértices (SQ_GPR_RESOURCE_MGMT_1) */
#define R6V4_MAX_PILHA  32
#define R6V4_RES_TEX_VS 16             /* primer recurso de textura en el sombreador de vértices */
#define R6V4_NADA       0xFFu

#define R6V4_F_KILL     0x01u          /* fragmentos con discard: Z después del sombreador y KILL_ENABLE */
#define R6V4_F_R7       0x02u          /* codificado para R7xx (si no, R6xx) */

/* gpu3d_v4_caps_t.formato_info con G3D4_FMT_R600: la familia (los números R63D_* de r600_3d.h) y la generación */
#define R6V4_CAPS_FAMILIA(x)  ((x) & 0xFFu)
#define R6V4_CAPS_R7          0x100u

typedef struct {
    unsigned int   magia, versao;
    unsigned int   tipo;                      /* 0 vértices, 1 fragmentos */
    unsigned int   flags;                     /* R6V4_F_* */
    unsigned int   npal;                      /* palabras del programa (detrás de la cabecera) */
    unsigned int   ngpr;                      /* SQ_PGM_RESOURCES_*.NUM_GPRS */
    unsigned int   pilha;                     /* SQ_PGM_RESOURCES_*.STACK_SIZE (entradas) */
    unsigned int   nuni;                      /* vectores del «constant file» que puede leer */
    unsigned int   natrib;                    /* vértices: atributos (el k en R(1 + k)) */
    unsigned int   nparam;                    /* vértices: PARAM exportados; fragmentos: entradas interpoladas */
    unsigned int   pos_gpr, face_gpr;         /* fragmentos (R6V4_NADA: no se usan) */
    unsigned int   namost;                    /* samplers */
    unsigned short vtx_pal[R6V4_MAX_ATRIB];   /* vértices: palabra de la lectura del atributo k (0xFFFF: no se lee) */
    unsigned char  sem[R6V4_MAX_PARAM];       /* semántica del SPI de cada PARAM o entrada */
    unsigned char  amost_cubo[R6V4_MAX_AMOST];/* 1: el sampler i es de cubo */
    unsigned int   reservado[4];
} r6v4_cab_t;

/* Semántica del SPI del varying k (0 .. 7) y la de relleno (un PARAM o una entrada que no empareja con nada). */
#define R6V4_SEM_VARY(k)  ((unsigned char)(1u + (k)))
#define R6V4_SEM_RELLENO  0xFEu

#endif
