// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_v4d.h - gpu3d v4 en las Radeon GCN de gfx8 (Carrizo; D642), la parte del driver: la disposición de las texturas con
 * niveles, los descriptores, el estado de un dibujo v4 en paquetes PM4 y las conversiones sin coma flotante. Lógica pura
 * (gcn_v4.c); el formato de los programas y su comprobador están en gcn_v4.h. */
#ifndef SAGUI_GCN_V4D_H
#define SAGUI_GCN_V4D_H

#include "gcn_3d.h"
#include "gcn_v4.h"

/* ---- conversiones (los float van como bits) ---- */
uint32_t g4v4_f_de_double(uint32_t lo, uint32_t hi);      /* un double a float (hacia cero; fuera de rango, saturado) */
uint32_t g4v4_unorm8(uint32_t f);                         /* un float de 0 a 1 a un byte (0..255), redondeado */
uint32_t g4v4_f_pot2(uint32_t f, int k);                  /* f x 2^k */
uint32_t g4v4_f_meio(int32_t v);                          /* v / 2 */

/* ---- texturas 2D con niveles: lineal alineada (índice 8), 8_8_8_8 ----
 * La disposición es la que el hardware deduce de la dirección del nivel 0 (la de addrlib para gfx6-gfx8, que es la que
 * usa radeonsi): con más de un nivel, el nivel 0 se rellena a potencias de 2 (POW2_PAD); el paso de cada nivel es el del
 * nivel 0 desplazado, alineado a 16 píxeles (64 bytes: medido en el 745 G3; con 64 píxeles la GPU leía la mitad de las
 * filas de otro sitio); las filas de los niveles 1 en adelante, sin relleno (las del nivel 0, a múltiplos de 8); los
 * niveles van seguidos. Los niveles de menos de 4 píxeles de lado no se guardan (niveis sale recortado). */
#define G4V4_NIVEIS 12u
typedef struct {
    uint32_t niveis;
    uint32_t off[G4V4_NIVEIS];       /* bytes desde el principio */
    uint32_t passo_px[G4V4_NIVEIS];
    uint32_t filas[G4V4_NIVEIS];     /* filas reservadas (múltiplo de 8) */
    uint32_t bytes;
} g4v4_disp_t;
bool g4v4_disposicao(uint32_t larg, uint32_t alt, uint32_t niveis, g4v4_disp_t *o);
/* Lo mismo con otra regla para los niveles 1 en adelante (para dar con la del hardware sin recompilar: bits 0x10000 a
 * 0x100000 de las banderas de gpu3d-gcn.conf): bits 0-1 = a cuánto se alinea el paso (0: 16 píxeles, 1: 64, 2: 8, 3: sin
 * alinear); bit 2 = las filas sin alinear a 4 y con todos los niveles; bit 3 = el paso sale del ancho (y no del paso del nivel 0); bit 4 = sin
 * POW2_PAD en el T# (lo mira quien monta el descriptor). */
#define G4V4_VAR_PASSO(v)   ((v) & 3u)
#define G4V4_VAR_FILAS1     0x04u
#define G4V4_VAR_DE_LARG    0x08u
#define G4V4_VAR_SEM_POW2   0x10u
bool g4v4_disposicao_v(uint32_t larg, uint32_t alt, uint32_t niveis, uint32_t variante, g4v4_disp_t *o);
/* T#: «niveis» = los que se muestrean (1: solo el 0); pow2: la textura se creó con más de un nivel. */
void g4v4_tdesc(uint32_t d[8], uint64_t mc, uint32_t larg, uint32_t alt, uint32_t passo_px, uint32_t niveis, bool pow2);
/* S#: env 0 repetir, 1 al borde, 2 espejo; mip 0 sin niveles, 1 el más cercano, 2 lineal. */
void g4v4_sdesc(uint32_t d[4], uint32_t env_s, uint32_t env_t, bool lin_mag, bool lin_min, uint32_t mip, uint32_t niveis);

/* ---- D685: los atributos por la tabla (G4V4_F_ATAB) ----
 * El V# de un atributo: en «mc» (la dirección del primer vértice), «bytes» legibles desde ahí (NUM_RECORDS: en gfx8, con
 * VMEM y sin SWIZZLE_ENABLE, en bytes; lo que pase de ahí la GPU lo lee como 0), «passo» bytes entre vértices (0: el mismo
 * valor para todos, una constante), «comps» de 1 a 4 de formato G4V4_AT_* (los de abi.h: 0 floats, 1 bytes sin signo
 * normalizados); lo que falta sale (0, 0, 0, 1) como en GL. false si no vale (floats sin alinear a 4, paso de más de
 * 16383, comps fuera de 1-4, dirección de más de 48 bits o nula). */
#define G4V4_AT_FLOAT   0u
#define G4V4_AT_UNORM8  1u
bool g4v4_vdesc_atrib(uint32_t d[4], uint64_t mc, uint32_t bytes, uint32_t passo, uint32_t comps, uint32_t fmt);
/* Bytes que lee la GPU por vértice con ese formato (los de 3 bytes leen 4: no hay formato 8_8_8). */
uint32_t g4v4_atrib_bytes(uint32_t comps, uint32_t fmt);
/* D685: la lista ordenada de huecos libres de un trozo de memoria (los búferes residentes; en gcn_v4.c para probarla en el
 * PC). tomar: el primer hueco en el que cabe «tam» (sin redondear: quien llama alinea). por: devuelve un trozo,
 * juntándolo con sus vecinos; false si la lista está llena y no se pudo juntar (ese trozo se pierde). */
typedef struct { uint32_t off, tam; } g4v4_faixa_t;
typedef struct { uint32_t n, max; g4v4_faixa_t *l; } g4v4_livres_t;
void g4v4_livres_iniciar(g4v4_livres_t *L, g4v4_faixa_t *mem, uint32_t max, uint32_t total);
bool g4v4_livres_tomar(g4v4_livres_t *L, uint32_t tam, uint32_t *off);
bool g4v4_livres_por(g4v4_livres_t *L, uint32_t off, uint32_t tam);

/* ---- el dibujo ---- */
typedef struct {
    const g4v4_cab_t *vs, *ps;
    uint64_t vs_mc, ps_mc;                  /* el código, alineado a 256 bytes */
    uint64_t vert_mc; uint32_t vert_bytes;  /* los atributos intercalados (16 bytes cada uno); con G4V4_F_ATAB, la tabla de V# */
    uint64_t uni_mc[2]; uint32_t uni_bytes[2];
    uint64_t tab_mc[2];                     /* la tabla de texturas de cada etapa (con G4V4_F_TAB) */
    uint32_t tex[8], amo[4];                /* fragmentos con una sola textura: su T# y su S# */
    uint8_t  modo;                          /* 0 triángulos, 1 tira, 2 abanico */
    uint32_t n;
    uint64_t idx_mc; bool idx32;            /* idx_mc 0: sin índices */
    bool     z_on, z_escrita; uint8_t z_func;
    bool     mez; uint8_t src_rgb, dst_rgb, src_a, dst_a, eq_rgb, eq_a;   /* los números de gpu3d_v4_estado_t */
    uint32_t cor_mez[4];
    uint8_t  mascara;
    uint8_t  cull;                          /* bit 0 las de frente, bit 1 las de espaldas */
    bool     frente_ccw;
    bool     off_on; uint32_t off_fator, off_unid; uint8_t zbits;
    uint16_t tx0, ty0, tx1, ty1;            /* la tijera, ya dentro del destino (vacía: x1 = x0) */
    uint32_t vp[6];                         /* escala y desplazamiento de x, y, z */
} g4v4_des_t;
/* Todo el estado del dibujo (lo que v1-v3 no ponen o ponen de otra manera) y el dibujo. El destino ya está puesto
 * (gcn3d_alvo); tem_z: tiene Z. false si algo no vale. */
bool g4v4_desenho(gcn_pm4_t *b, const g4v4_des_t *q, bool tem_z);
#define G4V4_DESENHO_DW 200u
/* De vuelta a v1-v3: lo que el dibujo v4 cambió del estado fijo. */
bool g4v4_sair(gcn_pm4_t *b, const gcn3d_alvo_t *a);
#define G4V4_SAIR_DW    64u
/* La vista de ES 2.0 (x, y, ancho, alto; z_escala y z_trasl en float) a los seis registros. */
void g4v4_vista(int32_t x, int32_t y, int32_t l, int32_t a, uint32_t z_escala, uint32_t z_trasl, uint32_t vp[6]);

#endif
