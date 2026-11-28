// SPDX-License-Identifier: GPL-2.0-or-later
/* intel_v4.h - los programas de gpu3d v4 para Intel Gen9 y Gen12 (D518).
 *
 * Con estas GPU la libsgl no manda TGSI (D480): traduce la RI de cada sombreador (userland/libsgl/sgl_intel.c) a la
 * ISA de las EU, SIMD8 y escalarizada por componente, y la entrega por GPU3D_OP_V4_PROGRAMA en este formato. El driver
 * (kernel/dispositivos/gpu3d_intel9_v4.inc) la comprueba instrucción a instrucción (i4v4_validar, en
 * intel9_3d_pacotes.c: solo las operaciones del traductor, todo dentro de g0-g127, mensajes solo al muestreador, a la URB
 * o al RT write, saltos dentro del programa) y la copia tal cual a la memoria de instrucciones.
 * gpu3d_v4_caps_t.formato = G3D4_FMT_INTEL y formato_info = la generación (9 o 12: la codificación cambia).
 *
 * Un programa = cabecera + 4 x ninst palabras (instrucciones sin compactar) + una palabra 0 (la capa exige un 0 al final,
 * como en el texto de TGSI).
 *
 * Registros (lo que el driver programa en 3DSTATE_VS/3DSTATE_PS según la cabecera):
 *   vértices:   g0 cabecera, g1 asideros de la URB; npush GRF de constantes desde g2; los natrib atributos detrás, 4 GRF
 *               cada uno (x, y, z, w de los 8 vértices); la salida, la VUE de nranuras (0 cabecera, 1 gl_Position, 2 + k el
 *               varying k), en mensajes URB de dos ranuras.
 *   fragmentos: g0, g1, g2-g3 baricéntricas de perspectiva; si I4_F_ZW, g4 profundidad y g5 w de origen; las npush GRF de
 *               constantes; detrás los datos de interpolación del varying k (2 GRF cada uno, k = 0 .. nvary - 1). Salida: el
 *               color en g120-g123 (RT write SIMD8 a la superficie 0).
 *   constantes: el uniforme u (vec4) en el GRF de constantes u / 2, floats (u % 2) * 4 .. + 3; npush = (uniformes + 1) / 2.
 *   texturas:   fragmentos: superficie 1 + i y muestreador i; vértices: superficie i y muestreador i (i < namost).
 * Solo tipos de C sin cabeceras (lo incluyen el kernel, la libsgl y las pruebas del PC). */
#ifndef SAGUI_INTEL_V4_H
#define SAGUI_INTEL_V4_H

#define I4V4_MAGIA      0x34563449u    /* «I4V4» */
#define I4V4_VERSAO     1u
#define I4V4_MAX_INST   4096u          /* instrucciones de un programa (64 KB) */
#define I4V4_MAX_ATRIB  16
#define I4V4_MAX_VARY   8
#define I4V4_MAX_PUSH   32             /* GRF de constantes empujadas (64 vectores) */
#define I4V4_MAX_AMOST  8
#define I4V4_GRF_EOT    112            /* un SEND con EOT lee desde g112 o más */
#define I4V4_GRF_COR    120            /* el color (RT write) */

#define I4V4_F_KILL     0x01u          /* fragmentos con discard: PixelShaderKillsPixel; el RT write va predicado con f1.0 */
#define I4V4_F_ZW       0x02u          /* fragmentos: pide la profundidad y la w de origen (gl_FragCoord.z / .w) en g4, g5 */
#define I4V4_F_FACE     0x04u          /* fragmentos: lee gl_FrontFacing */
#define I4V4_F_COORD    0x08u          /* fragmentos: lee gl_FragCoord.xy */

/* gpu3d_v4_caps_t.formato_info con G3D4_FMT_INTEL: la generación de las EU (9 o 12) */
#define I4V4_CAPS_GEN(x)  ((x) & 0xFFu)

typedef struct {
    unsigned int  magia, versao;
    unsigned int  tipo;                       /* 0 vértices, 1 fragmentos */
    unsigned int  gen;                        /* 9 o 12 */
    unsigned int  flags;                      /* I4V4_F_* */
    unsigned int  ninst;                      /* instrucciones (4 palabras cada una) */
    unsigned int  npush;                      /* GRF de constantes (0 .. I4V4_MAX_PUSH) */
    unsigned int  nuni;                       /* vectores de uniformes que lee (<= 2 * npush) */
    unsigned int  natrib;                     /* vértices: atributos (4 GRF cada uno, desde g2 + npush) */
    unsigned int  nvary;                      /* vértices: varyings que escribe (ranuras 2 .. 1 + nvary de la VUE);
                                               * fragmentos: varyings que interpola (datos desde el GRF de entrada) */
    unsigned int  nranuras;                   /* vértices: ranuras de la VUE escritas (2 + nvary redondeado a par) */
    unsigned int  namost;                     /* samplers */
    unsigned int  cubo;                       /* bit i: el sampler i es de cubo */
    unsigned int  grf_ent;                    /* primer GRF de las entradas de la URB (vértices: g2; fragmentos: 4 o 6) */
    unsigned int  grf_max;                    /* el mayor GRF usado + 1 */
    unsigned int  reservado[5];
} i4v4_cab_t;

/* El comprobador (i4v4_validar) está en intel9_3d.h: es lógica del kernel (intel9_3d_pacotes.c). */

#endif
