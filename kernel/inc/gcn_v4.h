// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_v4.h - los programas de gpu3d v4 para las Radeon GCN de gfx8 (Carrizo 1002:9874; D642).
 *
 * Con estas GPU la libsgl no manda TGSI (D480): traduce la RI de cada sombreador (userland/libsgl/sgl_gcn.c) a la ISA
 * de GCN 3, escalarizada por componente (un VGPR por componente de cada registro de la RI), y la entrega por
 * GPU3D_OP_V4_PROGRAMA en este formato. El driver (kernel/dispositivos/gpu3d_gcn_v4.inc) la comprueba palabra a palabra
 * sobre una copia (g4v4_validar, en gcn_v4.c: solo las instrucciones del traductor, registros dentro de los declarados,
 * los descriptores solo de donde el driver los pone, saltos dentro del programa, nada que escriba en la memoria) y la
 * copia tal cual a la memoria de sombreadores. gpu3d_v4_caps_t.formato = G3D4_FMT_GCN y formato_info = G4V4_CAPS_*.
 *
 * Un programa = cabecera + ndw palabras de 32 bits + una palabra 0 (la capa exige un 0 al final, como en el texto de
 * TGSI).
 *
 * Registros (lo que el driver programa según la cabecera):
 *   vértices:   v0 = índice del vértice. s[0:3] = V# de los vértices del dibujo (el driver los deja intercalados, un
 *               float4 por atributo: el atributo k en el desplazamiento 16 k; paso 16 x natrib); s[4:7] = V# de los
 *               uniformes (float4, paso 16); s[8:9] = dirección de la tabla de texturas (solo con G4V4_F_TAB).
 *               D685, con G4V4_F_ATAB: s[0:1] = dirección de la tabla de atributos (un V# de 16 bytes por atributo, con
 *               su formato, su paso y su búfer: residente, copiado al anillo o constante con paso 0); el programa los
 *               carga al empezar con s_load_dwordx4 en s[G4V4_S_ATR + 4 k : ...], espera (lgkmcnt 0), lee cada atributo
 *               con buffer_load_format_xyzw de su V# y espera (vmcnt 0) antes de cualquier otra cosa: después esos
 *               SGPR son del control de flujo.
 *               Exporta pos0 y PARAM 0 .. nparam - 1 (el varying k en PARAM k).
 *   fragmentos: v0, v1 = i, j (perspectiva, centro); con G4V4_F_POS, v2-v5 = x, y, z, w de la pantalla; con
 *               G4V4_F_FACE, el registro siguiente = cara de delante (todos los bits). s16 = máscara de primitivas.
 *               Una sola textura: T# en s[0:7] y S# en s[8:11] (la forma probada en la D638); con G4V4_F_TAB,
 *               s[0:1] = dirección de la tabla. s[12:15] = V# de los uniformes. Exporta mrt0 comprimido (FP16).
 *   la tabla de texturas: 48 bytes por sampler (T# de 8 palabras y S# de 4); el programa los carga con s_load_dwordx8
 *               y s_load_dwordx4 al empezar en s[52 + 12 i : ...] (T#) y s[60 + 12 i : ...] (S#).
 *   s[18:19] = los píxeles cubiertos al empezar; s[20:21] = los descartados; s[22:23] = EXEC guardado; s24 en
 *               adelante, máscaras del control de flujo y contadores de los bucles (hasta el 51 con tabla, hasta el
 *               99 sin ella).
 * Solo tipos de C sin cabeceras (lo incluyen el kernel, la libsgl y las pruebas del PC). */
#ifndef SAGUI_GCN_V4_H
#define SAGUI_GCN_V4_H

#define G4V4_MAGIA      0x34563447u    /* «G4V4» */
#define G4V4_VERSAO     1u
#define G4V4_MAX_DW     8000u          /* palabras de un programa (la capa admite 32 KB por etapa) */
#define G4V4_MAX_ATRIB  16
#define G4V4_MAX_VARY   8
#define G4V4_MAX_AMOST  4
#define G4V4_MAX_UNI    256
#define G4V4_MAX_VGPR   240

#define G4V4_S_VERT     0u             /* vértices: V# de los atributos */
#define G4V4_S_UNI_VS   4u             /* vértices: V# de los uniformes */
#define G4V4_S_TAB_VS   8u             /* vértices: dirección de la tabla de texturas */
#define G4V4_S_TEX_PS   0u             /* fragmentos: T# (una textura) o dirección de la tabla */
#define G4V4_S_AMO_PS   8u             /* fragmentos: S# (una textura) */
#define G4V4_S_UNI_PS   12u            /* fragmentos: V# de los uniformes */
#define G4V4_S_USER     16u            /* SGPR de usuario (y en fragmentos, s16 = máscara de primitivas) */
#define G4V4_S_VIVO     18u
#define G4V4_S_MORTO    20u
#define G4V4_S_TMP      22u            /* s[22:23]: EXEC guardado mientras se abre al cuadrado entero (derivadas y texturas) */
#define G4V4_S_CF       24u            /* primer SGPR del control de flujo */
#define G4V4_S_TAB      52u            /* primer SGPR de los descriptores cargados de la tabla */
#define G4V4_S_ATR      24u            /* D685: primer SGPR de los V# de los atributos (con G4V4_F_ATAB; 4 por atributo, hasta s87) */
#define G4V4_ATR_BYTES  16u            /* D685: un V# por atributo en la tabla */
#define G4V4_S_FIM      100u           /* SGPR declarados: 104 (los de 100 a 103 no se usan) */
#define G4V4_TAB_BYTES  48u            /* por sampler */
#define G4V4_VOLTAS     16384u         /* vueltas de un bucle en una entrada: después, fuera */

#define G4V4_F_KILL     0x01u          /* fragmentos con discard: KILL_ENABLE */
#define G4V4_F_POS      0x02u          /* fragmentos: lee gl_FragCoord (POS_X..W_FLOAT_ENA) */
#define G4V4_F_FACE     0x04u          /* fragmentos: lee gl_FrontFacing (FRONT_FACE_ENA, todos los bits) */
#define G4V4_F_TAB      0x08u          /* las texturas, por la tabla (s_load_dwordx8/x4) */
#define G4V4_F_ATAB     0x10u          /* D685: vértices: los atributos, por la tabla de V# (búferes residentes) */

/* gpu3d_v4_caps_t.formato_info con G3D4_FMT_GCN: lo que el traductor NO debe usar (lo quita gpu3d-gcn.conf, o la libsgl
 * si su autoprueba ve mal esa pieza): un programa que lo necesite va por la CPU. */
#define G4V4_SEM_FLUXO  0x01u          /* bucles (saltos) */
#define G4V4_SEM_DERIV  0x02u          /* dFdx/dFdy (instrucciones DPP) */
#define G4V4_SEM_TAB    0x04u          /* la tabla de texturas (SMEM): más de una textura, o texturas en vértices */
#define G4V4_SEM_POS    0x08u          /* gl_FragCoord */
#define G4V4_SEM_FACE   0x10u          /* gl_FrontFacing */
#define G4V4_SEM_TRIG   0x20u          /* sin, cos, exp2, log2, pow */
#define G4V4_SEM_IND    0x40u          /* uniformes con índice dinámico */
#define G4V4_SEM_ATAB   0x80u          /* D685: la tabla de atributos (sin ella, sin búferes residentes: G3D4_C_BUFERES) */

typedef struct {
    unsigned int magia, versao;
    unsigned int tipo;                 /* 0 vértices, 1 fragmentos */
    unsigned int flags;                /* G4V4_F_* */
    unsigned int ndw;                  /* palabras del programa (detrás de la cabecera) */
    unsigned int nvgpr;                /* VGPR usados (el mayor + 1) */
    unsigned int nuni;                 /* vectores de uniformes que puede leer (el V# los limita) */
    unsigned int natrib;               /* vértices: atributos */
    unsigned int nparam;               /* vértices: PARAM exportados (>= 1); fragmentos: el mayor PARAM interpolado + 1 */
    unsigned int ent_masc;             /* fragmentos: bit k = interpola el PARAM k */
    unsigned int namost;               /* samplers */
    unsigned int cubo;                 /* bit i: el sampler i es de cubo (hoy siempre 0: los cubos van por la CPU) */
    unsigned int reservado[4];
} g4v4_cab_t;

/* El comprobador del kernel (gcn_v4.c; lógica pura). blob = cabecera + código + palabra 0, de «bytes» bytes.
 * Devuelve 1 si se puede copiar a la GPU; si no, 0 con el motivo en m. */
int g4v4_validar(const void *blob, unsigned bytes, int tipo, char *m, int nm);

#endif
