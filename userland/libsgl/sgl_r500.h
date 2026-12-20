// SPDX-License-Identifier: GPL-3.0-only
/* sgl_r500.h - SaguiGL 2.0, fase 3a (D490): la RI de un programa enlazado -> código de la Radeon R500 (X1300-X1950, la
 * Mobility X1400 del Amilo): el programa de vértices para el PVS y el de fragmentos para el US, en el formato de gpu3d v4
 * con G3D4_FMT_R500 (gpu3d_r5_prog_t en abi.h).
 *
 * Pasos (cada etapa): ri_aplanar (sin saltos: sgl_ri_plano.h) -> bajadas propias de la R500 (lo que la ALU no tiene) ->
 * código muerto -> reparto de registros (por intervalos de vida, sin control de flujo es exacto) -> emisión. Las reglas de
 * la máquina (de Mesa 25.2.5, src/gallium/drivers/r300, MIT; solo valores y reglas, el código es propio):
 *   - PVS: una instrucción no lee dos entradas distintas ni dos constantes distintas (r3xx_vertprog.c,
 *     transform_source_conflicts) y una MAD con tres temporales distintos usa la macro de dos ciclos (ei_mad); un CMP con
 *     tres temporales distintos se baja a MUL/MAD (r500_nir_lower_fcsel.c); seno y coseno con el argumento en [-pi, pi]
 *     (r300_nir_algebraic.py, transform_trig_input_vs_r500); los orígenes que no se usan repiten el registro del primero con
 *     ceros (D386);
 *   - US: la instrucción es una mitad de color (rgb) y una de alfa con tres orígenes compartidos (radeon_pair_translate.c);
 *     las funciones (RCP, RSQ, EX2, LG2, SIN, COS) solo están en la de alfa y el color las copia (SOP); CMP lleva los
 *     argumentos al revés; MOV es MAX(a, a) sin modificador de salida; SIN/COS toman fract(x / 2pi)
 *     (transform_trig_input_fs_r500); DDX/DDY son MDH/MDV con B = -1 y la instrucción anterior lleva NOP
 *     (r500_fragprog_emit.c); SLT/SGE/SEQ/SNE se bajan a CMP; las lecturas de textura van en bloques y solo la última de
 *     cada bloque lleva TEX_SEM_WAIT y TEX_SEM_ACQUIRE (radeon_pair_schedule.c; D426); una lectura que depende de otra del
 *     mismo bloque abre otro;
 *   - límites del RV515: PVS 1024 instrucciones y 32 temporales; US 512 instrucciones y 128 temporales; 256 constantes por
 *     etapa; 8 coordenadas interpoladas (las varyings, más gl_FragCoord si se usa).
 * Lo que no se puede (gl_FrontFacing, gl_PointCoord, texturas en vértices, un bucle sin final conocido, un índice que varía
 * por píxel, no cabe) devuelve 0 con el motivo: ese programa sigue por la CPU. */
#ifndef SAGUI_SGL_R500_H
#define SAGUI_SGL_R500_H
#include "sgl_ri.h"

/* de dónde sale cada vector de constantes de una etapa */
enum { SGL_R5_K_UNI = 0, SGL_R5_K_IMED, SGL_R5_K_VP_ESC, SGL_R5_K_VP_DESL };
typedef struct { uint8_t tipo; uint16_t ind; } sgl_r5_k_t;

/* opciones de traducción (las decide la autoprueba v4 de la libsgl si la tarjeta no hace lo que dice Mesa) */
#define SGL_R5_OP_DDX_NEG   0x01u   /* MDH da la derivada con el otro signo */
#define SGL_R5_OP_DDY_NEG   0x02u
#define SGL_R5_OP_SENO_RAD  0x04u   /* SIN/COS del US toman radianes en [-pi, pi] (no fract(x / 2pi)) */
/* lo que la autoprueba vio mal en esta tarjeta: los programas que lo usan van por la CPU */
#define SGL_R5_OP_SEM_TRIG  0x100u   /* seno y coseno (en fragmentos) */
#define SGL_R5_OP_SEM_DERIV 0x200u   /* dFdx, dFdy */
#define SGL_R5_OP_SEM_FCOORD 0x400u  /* gl_FragCoord */
#define SGL_R5_OP_SEM_KILL  0x800u   /* discard */
#define SGL_R5_OP_SEM_PRED  0x1000u  /* IF y bucles con condiciones que cambian de un píxel o vértice a otro */

typedef struct {
    uint8_t   *vs, *fs; int nvs, nfs;          /* los dos binarios para GPU3D_OP_V4_PROGRAMA (con el 0 final) */
    sgl_r5_k_t k[2][256]; int nk[2];           /* [etapa][constante] */
    float    (*imed[2])[4]; int nimed[2];      /* los inmediatos de cada etapa (los de SGL_R5_K_IMED) */
    uint32_t   dep[2][8];                      /* uniformes (registros) que decidieron saltos o índices: si cambian, otra variante */
    int        ndep;
    int        ntc, fragcoord;                 /* coordenadas interpoladas y si una es gl_FragCoord */
    int        vs_inst, fs_inst, vs_temps, fs_temps, fs_tex;
    uint32_t   amost, cubo;                    /* unidades de textura del FS */
    char       motivo[96];
} sgl_r5_prog_t;

typedef struct {
    const ri_prog_t *pv, *pf;
    const int *mapa_vary;            /* registro de entrada de fragmentos -> registro de salida de vértices (-1: ninguno) */
    const int *vary_ent; int nvary;  /* entradas GENERICO de fragmentos, en el orden en que se interpolan */
    const float (*uv)[4], (*uf)[4];  /* valores de los uniformes de cada etapa (NULL: no se saben) */
    uint32_t opcoes;                 /* SGL_R5_OP_* */
    uint32_t envolver;               /* D678: 4 bits por unidad (0-7): S en los bits 0-1 y T en los 2-3 (SGL_R5_ENV_*): la
                                      * repetición de una textura NPOT, hecha en el sombreador */
} sgl_r5_entrada_t;

/* D678: lo que el sombreador hace con la coordenada de una unidad cuya textura es NPOT (el hardware solo recorta) */
#define SGL_R5_ENV_REPETIR 1u
#define SGL_R5_ENV_REFLEJAR 2u

int  sgl_r5_traduzir(const sgl_r5_entrada_t *e, sgl_r5_prog_t *o);
void sgl_r5_liberar(sgl_r5_prog_t *o);
/* los vectores de constantes de una etapa para un dibujo: uni = los uniformes de la etapa (nuni registros);
 * vp = escala (x, y, z, 0) y desplazamiento (x, y, z, 0) de la ventana, para gl_FragCoord */
void sgl_r5_constantes(const sgl_r5_prog_t *o, int etapa, const float (*uni)[4], int nuni, const float vp[8], float (*out)[4]);

#endif
