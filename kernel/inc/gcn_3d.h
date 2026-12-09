// SPDX-License-Identifier: GPL-2.0-or-later
/* gcn_3d.h - el 3D de base por el anillo GFX de Carrizo (D638): lógica pura. Los sombreadores fijos (ISA de GCN 3, con
 * el codificador de gcn_isa.c), los descriptores (V# de búfer, T# de imagen, S# de muestreador), el estado en paquetes
 * PM4 (destino de color, Z, mezcla, textura, dibujo desde un búfer de vértices) y la escena de la autoprueba con su
 * imagen de referencia. El driver (gpu3d_gcn.c) pone la memoria, las entregas y las vallas; tests/gcn_3d_unidad.c lo
 * prueba con una GPU de software escrita aparte.
 *
 * Los vértices son los de la capa gpu3d (abi.h): gpu3d_vert_t (8 palabras: x y z rhw en float, cor y espec en
 * 0xAARRGGBB, u v) o gpu3d_vert2_t (22 palabras). La GPU los lee tal cual de un búfer con tres descriptores (float4,
 * ubyte4 normalizado con los canales en orden B G R A y float2/float4) y el VS los transforma: de píxeles del destino
 * a coordenadas de recorte (x*2/W - 1, y*2/H - 1, z) multiplicadas por w = 1/rhw, para que la GPU interpole con
 * perspectiva. El PS: color (+ especular), o textura x color (+ especular), con prueba de alfa y niebla opcionales.
 *
 * Números y secuencias (D073; código propio): Mesa radeonsi (si_state.c, si_descriptors.c, si_state_shaders.c), las
 * pruebas de libdrm (tests/amdgpu/basic_tests.c: ps_tex y sus registros) y Linux gfx_v8_0.c y gfx_8_0_sh_mask.h; MIT. */
#ifndef SAGUI_GCN_3D_H
#define SAGUI_GCN_3D_H

#include "gcn_pm4.h"
#include "gcn_isa.h"

/* ---- sombreadores ---- */
#define GCN3D_VS_V1        0u    /* vértices de 32 bytes (gpu3d_vert_t) */
#define GCN3D_VS_V2        1u    /* vértices de 88 bytes (gpu3d_vert2_t): tc[0] (s t r q) como float4 */
/* D640 (gpu3d v3): del 2 en adelante, las variantes del VS que transforma (gcn3d_vs3): GCN3D_VS_V3 + bits. */
#define GCN3D_VS_V3        2u
#define GCN3D_V3_COR_CONST 0x01u /* el color no viene en un array: el de las constantes */
#define GCN3D_V3_TC_CONST  0x02u /* las coordenadas de textura no vienen en un array (o no hay textura) */
#define GCN3D_V3_TEX_MAT   0x04u /* las coordenadas se multiplican por la matriz de textura */
#define GCN3D_V3_NEB(m)    ((uint32_t)(m) << 3)   /* 0 sin niebla, 1 el factor en el alfa del especular, 2 mezclada en el vértice */
#define GCN3D_V3_VARIANTES 24u
#define GCN3D_N_VS         (GCN3D_VS_V3 + GCN3D_V3_VARIANTES)
/* Variantes del PS: bits. */
#define GCN3D_PS_TEX       0x01u /* textura (T# en s[0:7], S# en s[8:11]) x color; sin él, solo el color */
#define GCN3D_PS_ALFA      0x02u /* prueba de alfa: descarta lo que no cumple alfa <cmp> referencia (s12; la función va en la variante) */
#define GCN3D_PS_NEBLINA   0x04u /* niebla: mezcla con el color de s[13:15] por el alfa del especular */
#define GCN3D_PS_SUBST     0x08u /* con textura: el RGB del texel sustituye al del color (GL_REPLACE) en vez de modularlo */
#define GCN3D_PS_SUBST_A   0x10u /* con textura: el alfa del texel sustituye al del color */
#define GCN3D_PS_PREV_A    0x20u /* con textura: el alfa del color pasa tal cual (textura sin alfa) */
#define GCN3D_PS_COMB      0x40u /* con textura: la combinación general de gcn3d_comb_t en vez de modular o sustituir */
#define GCN3D_PS_TODOS     0x7Fu
/* Una combinación de textura como la de gpu3d v2 (GL_COMBINE de una unidad; los mismos números que G3D_CB_*, G3D_FT_* y
 * G3D_OPD_* de abi.h): resultado = escala x func(arg0, arg1, arg2), saturado a 0..1, para el color y para el alfa. */
#define GCN3D_CB_SUBST     0u    /* arg0 */
#define GCN3D_CB_MODULAR   1u    /* arg0 x arg1 */
#define GCN3D_CB_SOMAR     2u    /* arg0 + arg1 */
#define GCN3D_CB_SOMAR_S   3u    /* arg0 + arg1 - 0,5 */
#define GCN3D_CB_INTERP    4u    /* arg0 x arg2 + arg1 x (1 - arg2) */
#define GCN3D_CB_SUBTRAIR  5u    /* arg0 - arg1 */
#define GCN3D_FT_TEX       0u
#define GCN3D_FT_CONST     1u
#define GCN3D_FT_PRIM      2u
#define GCN3D_FT_ANT       3u    /* con una sola unidad, la primaria */
#define GCN3D_OPD_COR      0u
#define GCN3D_OPD_INV_COR  1u
#define GCN3D_OPD_ALFA     2u
#define GCN3D_OPD_INV_ALFA 3u
typedef struct {
    uint8_t  rgb_func, a_func;                    /* GCN3D_CB_* */
    uint8_t  rgb_esc, a_esc;                      /* 1, 2 o 4 */
    uint8_t  rgb_f[3], rgb_o[3], a_f[3], a_o[3];  /* GCN3D_FT_*, GCN3D_OPD_* (en el alfa, solo ALFA o INV_ALFA) */
    uint32_t constante;                           /* 0xAARRGGBB: va como literales en el sombreador */
} gcn3d_comb_t;
/* Deja «c» en su forma canónica (lo que la función no usa, a cero; la constante a cero si nadie la usa) para poder
 * comparar dos combinaciones byte a byte. false si algo no vale. */
bool gcn3d_comb_normalizar(gcn3d_comb_t *c);
#define GCN3D_SOMBRA_DW    224u  /* lo más que ocupa uno */
#define GCN3D_SOMBRA_BYTES 1024u /* cada uno en su trozo (su dirección va en unidades de 256), con relleno a cero */

/* VS: el descriptor de posición en s[0:3], el de colores en s[4:7], el de coordenadas de textura en s[8:11], 2/W en
 * s12 y 2/H en s13; el índice del vértice en v0. Exporta pos0, param0 (color), param1 (coordenadas) y param2 (especular).
 * Devuelve las palabras (0 si no cabe). */
uint32_t gcn3d_vs(uint32_t *p, uint32_t cap, uint32_t tipo);
/* PS: «bits» = GCN3D_PS_*; func_alfa = comparación (orden de GL: 0 nunca ... 7 siempre) con GCN3D_PS_ALFA.
 * 12 SGPR de usuario para el T# y el S# (los use o no), la referencia del alfa en s12 y el color de la niebla en
 * s[13:15]: 16 de usuario; la máscara de primitivas llega en s16. Exporta mrt0 comprimido (FP16_ABGR). */
uint32_t gcn3d_ps(uint32_t *p, uint32_t cap, uint32_t bits, uint32_t func_alfa);
/* Lo mismo con GCN3D_PS_COMB: «c» ya normalizada. */
uint32_t gcn3d_ps_comb(uint32_t *p, uint32_t cap, uint32_t bits, uint32_t func_alfa, const gcn3d_comb_t *c);
#define GCN3D_PS_USER_SGPR   16u
#define GCN3D_VS_USER_SGPR   14u
/* D640: el VS de gpu3d v3 (variante «var» = GCN3D_V3_*). Los descriptores de posición, color y coordenadas en s[0:3],
 * s[4:7] y s[8:11], como el fijo, y en s[12:15] el del bloque de constantes (gcn3d_v3_consts: 16 registros float4):
 * 16 SGPR de usuario. recorte = mvp x posición (las columnas una a una, en el orden de g3d_v3_cpu); color saturado a
 * 0..1; niebla lineal por la distancia al ojo (mv x posición); coordenadas por su matriz. Exporta lo mismo que el VS
 * fijo: pos0 (en coordenadas de recorte: el hardware recorta, divide y aplica la vista), param0 color, param1
 * coordenadas y param2 especular con el factor de niebla en el alfa. Todas las cargas son buffer_load_format_xyzw con
 * índice (la forma probada en el 745 G3): las constantes, con el índice en un VGPR. Usa hasta v55. */
uint32_t gcn3d_vs3(uint32_t *p, uint32_t cap, uint32_t var);
#define GCN3D_VS3_USER_SGPR  16u
#define GCN3D_V3_CONST_DW    64u
#define GCN3D_V3_CONST_BYTES (GCN3D_V3_CONST_DW * 4u)
typedef struct {
    const uint32_t *mvp, *mv, *tex;      /* 16 float (bits) cada una, por columnas; tex puede ser NULL (identidad) */
    const uint32_t *tc;                  /* 4 float: las coordenadas constantes */
    uint32_t neb_a, neb_b;               /* float (bits) */
    uint32_t neb_cor;                    /* 0x00RRGGBB */
    uint32_t cor;                        /* 0xAARRGGBB: el color constante */
} gcn3d_v3_transf_t;
void gcn3d_v3_consts(uint32_t c[GCN3D_V3_CONST_DW], const gcn3d_v3_transf_t *t);

/* ---- descriptores ---- */
#define GCN3D_FMT_FLOAT4   0u
#define GCN3D_FMT_FLOAT2   1u    /* z = 0, w = 1 */
#define GCN3D_FMT_BGRA8    2u    /* 0xAARRGGBB en memoria: sale r g b a de 0 a 1 */
#define GCN3D_FMT_FLOAT3   3u    /* D640: w = 1 */
#define GCN3D_FMT_RGBA8    4u    /* D640: cuatro bytes R G B A (el orden de GL): sale r g b a de 0 a 1 */
uint32_t gcn3d_fmt_bytes(uint32_t fmt);
/* V#: búfer en «mc» de «bytes», registros de «passo» bytes. */
void gcn3d_vdesc(uint32_t d[4], uint64_t mc, uint32_t bytes, uint32_t passo, uint32_t fmt);
/* T#: textura 2D ARGB8888 (0xAARRGGBB) lineal alineada (índice 8 de la tabla de mosaicos), sin niveles. */
void gcn3d_tdesc(uint32_t d[8], uint64_t mc, uint32_t larg, uint32_t alt, uint32_t passo_px);
/* S#: env 0 repetir, 1 al borde, 2 espejo; linear: bilineal al ampliar / al reducir. */
void gcn3d_sdesc(uint32_t d[4], uint32_t env_s, uint32_t env_t, bool lin_mag, bool lin_min);

/* ---- el estado ---- */
typedef struct {
    uint64_t cor_mc;             /* color: BGRA8 lineal alineado; alineada a 256 */
    uint32_t passo_px;           /* múltiplo de 64 */
    uint32_t larg, alt;          /* lo visible (los recortes): nunca más que el búfer */
    uint32_t alt_buf;            /* filas del búfer: múltiplo de 8 */
    uint64_t z_mc;               /* Z en mosaico 1D (0: sin Z); mismas medidas que el color */
    uint32_t zbits;              /* 16 o 24 */
    bool     rgba;               /* el color en memoria R G B A (el triángulo de la D634) en vez de B G R A */
} gcn3d_alvo_t;

typedef struct {
    bool     z_teste, z_escrita;
    uint8_t  z_func;             /* orden de GL: 0 nunca, 1 menor, 2 igual, 3 menor o igual ... 7 siempre */
    bool     mezcla;
    uint8_t  orig_rgb, dest_rgb, orig_a, dest_a;   /* G3D_F_* de abi.h (0..10) */
    uint8_t  eq_rgb, eq_a;       /* 0 suma, 1 origen - destino, 2 destino - origen */
    uint8_t  mascara_cor;        /* bits R 1, G 2, B 4, A 8 */
    bool     tijera;
    uint16_t tx, ty, tl, ta;
    uint32_t ps;                 /* GCN3D_PS_* */
    uint8_t  func_alfa;          /* con GCN3D_PS_ALFA */
    gcn3d_comb_t comb;           /* con GCN3D_PS_COMB (normalizada) */
    uint32_t ref_alfa_f;         /* float (bits) */
    uint32_t neblina_f[3];       /* r g b en float (bits) */
} gcn3d_estado_t;

/* Las direcciones de los sombreadores en uso. */
typedef struct { uint64_t vs_mc, ps_mc; } gcn3d_progs_t;

/* El estado fijo, tras gcn_tri_zerar: CONTEXT_CONTROL y todo lo que no cambia de un dibujo a otro. */
bool gcn3d_base(gcn_pm4_t *b);
#define GCN3D_BASE_DW      400u
/* El destino: CB 0, DB, ventana y los cuatro recortes al tamaño visible; y 2/W y 2/H para el VS. false si las medidas
 * no valen (alineación, tamaño). */
bool gcn3d_alvo(gcn_pm4_t *b, const gcn3d_alvo_t *a);
#define GCN3D_ALVO_DW      96u
/* Z, mezcla, máscaras, tijera (dentro del destino) y los sombreadores (con sus constantes). */
bool gcn3d_estado(gcn_pm4_t *b, const gcn3d_alvo_t *a, const gcn3d_estado_t *e, const gcn3d_progs_t *pr, uint32_t vs_tipo);
#define GCN3D_ESTADO_DW    72u
/* Tras escribir (o cambiar) un sombreador en la memoria: SURFACE_SYNC con SH_ICACHE_ACTION_ENA y SH_KCACHE_ACTION_ENA
 * (radeonsi, SI_CONTEXT_INV_ICACHE): cada CU guarda en su caché las instrucciones que ya ejecutó de esas direcciones.
 * D638 (745 G3): sin esto, al reutilizar un trozo con otra variante del PS unas ondas corrían el sombreador viejo y
 * otras el nuevo (bloques de 8x8 con el color sin textura en Cube; la copia a la pantalla revuelta). */
bool gcn3d_invalidar_sombras(gcn_pm4_t *b);
#define GCN3D_INV_DW       5u
/* La textura del PS: T# y S# en sus SGPR de usuario. */
bool gcn3d_textura(gcn_pm4_t *b, const uint32_t t[8], const uint32_t s[4]);
#define GCN3D_TEXTURA_DW   16u
/* Un dibujo: los tres V# sobre el búfer («mc», «nvert» vértices del tipo dado) y DRAW_INDEX_AUTO (lista de
 * triángulos). */
bool gcn3d_desenho(gcn_pm4_t *b, uint64_t mc, uint32_t nvert, uint32_t vs_tipo);
#define GCN3D_DESENHO_DW   32u
uint32_t gcn3d_vert_bytes(uint32_t vs_tipo);

/* ---- gpu3d v3 (D640): la GPU transforma ----
 * El rasterizador para un dibujo v3: el recorte del hardware al volumen de vista de GL (-w <= x, y, z <= w), la vista
 * (x = ndc.x * escala[0] + desloc[0]...; la capa ya comprobó que cae dentro del destino, y los cuatro recortes siguen
 * al tamaño del destino) y el descarte de caras por el signo del área en la pantalla (1: > 0 no se dibuja; 2: < 0;
 * «inv»: la otra convención, para diagnosticar). */
bool gcn3d_v3_raster(gcn_pm4_t *b, const uint32_t escala[3], const uint32_t desloc[3], uint32_t descarte, bool inv);
#define GCN3D_V3_RASTER_DW 16u
/* De vuelta a los vértices ya en la pantalla (v1 y v2): sin recorte en Z, sin descarte, la vista del destino y 2/W y
 * 2/H en s12 y s13 del VS (el dibujo v3 los pisó con el descriptor de las constantes). */
bool gcn3d_v3_sair(gcn_pm4_t *b, const gcn3d_alvo_t *a);
#define GCN3D_V3_SAIR_DW   20u
/* Un array de un dibujo v3: «bytes» es lo que la GPU puede leer desde «mc» (va a NUM_RECORDS: fuera de eso lee ceros). */
typedef struct { uint64_t mc; uint32_t bytes, passo, fmt; } gcn3d_v3_atrib_t;
/* El dibujo: los descriptores (posición, color y coordenadas; con «bytes» 0, un descriptor vacío) y el de las
 * constantes, el tipo de primitiva (modo: 0 triángulos, 1 tira, 2 abanico) y DRAW_INDEX_AUTO de «n» vértices o, con
 * idx_mc, DRAW_INDEX_2 de «n» índices de 16 bits (idx_max: los que hay desde idx_mc). */
bool gcn3d_desenho3(gcn_pm4_t *b, const gcn3d_v3_atrib_t at[3], uint64_t const_mc, uint32_t modo, uint32_t n, uint64_t idx_mc, uint32_t idx_max);
#define GCN3D_DESENHO3_DW  36u

/* Los bits de un float de num/den (enteros positivos, den > 0; redondeo al más cercano). */
uint32_t gcn3d_f_razao(uint32_t num, uint32_t den);

/* ---- la escena de la autoprueba (64x64) ----
 * Un fondo, un triángulo con textura (la mitad de arriba a la izquierda, z 0,5), otro de color liso (la otra mitad,
 * z 0,75), un cuadrado verde en medio a z 0,625 (solo se ve sobre el segundo: prueba de Z), un cuadrado azul
 * semitransparente mezclado encima, dos con prueba de alfa (uno no debe salir y el otro sí, amarillo) y uno blanco con
 * niebla azul a la mitad. La textura es de 8x8 con un texel distinto en cada sitio (rojo = columna, verde =
 * fila, azul = damero): dice si sale reflejada o con los canales cambiados. */
#define GCN3D_CENA_LADO     64u
#define GCN3D_CENA_PX       (GCN3D_CENA_LADO * GCN3D_CENA_LADO)
#define GCN3D_CENA_TEX      8u
#define GCN3D_CENA_FUNDO    0x00203040u
#define GCN3D_CENA_VERTS    36u
#define GCN3D_CENA_DESENHOS 7u
#define GCN3D_CENA_NEBLINA  0x000000FFu     /* el color de la niebla del dibujo 6 */
#define GCN3D_CENA_REF_ALFA 0x3F000000u     /* 0,5: pasa lo que tiene más alfa */
#define GCN3D_CENA_TOL      4
/* Los texels (0xAARRGGBB), 64 palabras. */
void gcn3d_cena_textura(uint32_t *t);
/* Los vértices (gpu3d_vert_t: 8 palabras cada uno) y, por dibujo, el primero, cuántos y su estado. */
typedef struct { uint32_t primeiro, n; bool tex, z, mezcla, alfa, neblina; } gcn3d_cena_des_t;
void gcn3d_cena_vertices(uint32_t *v, gcn3d_cena_des_t d[GCN3D_CENA_DESENHOS]);
/* La imagen esperada (0x00RRGGBB): en la diagonal compartida vale el color de cualquiera de los dos triángulos; «b» es
 * la otra posibilidad (igual que «a» fuera de la diagonal). */
void gcn3d_cena_referencia(uint32_t *a, uint32_t *b);
typedef struct {
    uint32_t iguais, diferentes, fundo;      /* fundo: píxeles que siguen con el color del borrado donde no deben */
    uint32_t x, y, lido, esperado;           /* el primero distinto */
    uint32_t por_zona[7];                    /* distintos en: textura, liso, cuadrado con Z, mezcla, alfa que no debe salir, alfa que sale, niebla */
    bool bem;
} gcn3d_cena_res_t;
void gcn3d_cena_comparar(const uint32_t *px, gcn3d_cena_res_t *r);
/* Una fila del mapa de 32x16 caracteres: '.' igual, 'X' distinto. */
void gcn3d_cena_linha(const uint32_t *px, uint32_t fila, char t[33]);

#endif
