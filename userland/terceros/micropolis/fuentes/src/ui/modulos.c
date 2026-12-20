/* SPDX-License-Identifier: GPL-3.0-only */
/* modulos.c
 *
 * Micropolis para SaguiOS (D664) -- lo que se ve de los módulos de ampliación: avenidas, autovías, semáforos,
 * rotondas, paradas y vía del tranvía en la superficie; tuberías, edificios del agua, túneles y estaciones en la
 * vista del subsuelo (con la superficie en transparencia), y los vehículos del transporte público moviéndose por sus
 * redes. Pixel art de datos/modulos.png (tools/micropolis_modulos_arte.py): hojas del mantenedor (CC BY 4.0; agua,
 * carreteras, servicios y, con metro_subsuelo.png, vía, andenes, boca y tren del metro) y el autobús de MinZiin (CC BY
 * 4.0). Sin la hoja, o con una sin el metro, lo que falta se dibuja vectorial con pintura.c.
 * D674: datos/educacion.png (tools/micropolis_educacion_arte.py, hojas del mantenedor, CC BY 4.0) trae los edificios
 * de la educación, el aparcamiento, tres hoteles (según lo que ha crecido) y la central solar; sin ella, vectoriales.
 *
 * Se dibuja encima de la vista que compone vista.c, solo en las casillas visibles; nada de esto toca la simulación
 * (los vehículos son decorado: los viajes los cuenta el motor).
 */

#include "ui.h"
#include "mp_idioma.h"
#include "pintura.h"
#include "mp_ext.h"
#include "mp_budget.h"
#include "mp_tool.h"

#include <SDL_image.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------ */
/* Sprites (uno por zoom, generados la primera vez que se piden)        */
/* ------------------------------------------------------------------ */

enum {
    S_TUBO = 0,                     /* 16 piezas: S_TUBO + máscara de vecinas (1 N, 2 E, 4 S, 8 O) */
    S_BUS = 16,                     /* este, oeste, norte, sur */
    S_SEMAFORO = 20, S_ROTONDA, S_PBUS, S_PTRANVIA, S_BOCA,
    S_BOMBA, S_DEPOSITO, S_DEPURADORA, S_ESTACION,
    S_TRANVIA_H, S_TRANVIA_V, S_METRO_H, S_METRO_V,
    S_FURGO,                        /* este, oeste, norte, sur (cuatro) */
    S_AVENIDA = S_FURGO + 4,        /* 16 piezas por máscara de vecinas */
    S_AUTOVIA = S_AVENIDA + 16,     /* 16 piezas */
    S_BOMBEROS = S_AUTOVIA + 16, S_POLICIA, S_HOSPITAL,      /* 3x3 casillas */
    S_VIA_METRO,                    /* 16 piezas por máscara de vecinas (hoja del metro, y = 544) */
    S_ANDEN_H = S_VIA_METRO + 16, S_ANDEN_V, S_BOCA_M, S_TREN_H, S_TREN_V,
    S_HOTEL,                        /* D666: 3x3 casillas (D674: pixel art pequeño, mediano y torre) */
    S_HOTEL2, S_HOTEL3,
    S_SOLAR,                        /* D669: central solar, 3x3 casillas */
    S_EDIF,                         /* D674: S_EDIF + MPX_ED_* (su huella) */
    S_N = S_EDIF + MPX_ED_N
};

/* D674: datos/educacion.png (1024x320, 64 px por casilla): dónde está cada dibujo (x, y, ancho, alto). */
#define EDU_W 1024
#define EDU_H 320
static const struct { int16_t id, x, y, w, h; } k_edu[] = {
    { S_EDIF + MPX_ED_UNIVERSIDAD, 0, 0, 256, 192 },
    { S_HOTEL, 256, 0, 192, 192 }, { S_HOTEL2, 448, 0, 192, 192 }, { S_HOTEL3, 640, 0, 192, 192 },
    { S_SOLAR, 832, 0, 192, 192 },
    { S_EDIF + MPX_ED_COLEGIO, 0, 192, 192, 128 }, { S_EDIF + MPX_ED_INSTITUTO, 192, 192, 192, 128 },
    { S_EDIF + MPX_ED_BIBLIOTECA, 384, 192, 128, 128 }, { S_EDIF + MPX_ED_PISTAS, 512, 192, 128, 128 },
    { S_EDIF + MPX_ED_APARCAMIENTO, 640, 192, 192, 128 },
};
static uint32_t *g_edu;                        /* datos/educacion.png en ARGB (o NULL: vectoriales) */

static int celda_edu(int id)
{
    int i;
    for (i = 0; i < (int)(sizeof(k_edu) / sizeof(k_edu[0])); i++)
        if (k_edu[i].id == id) return i;
    return -1;
}

/* datos/modulos.png (tools/micropolis_modulos_arte.py): y = 0, las 16 tuberías en celdas de 64; y = 64, celdas de 64
 * con bomba, depósito, depuradora, estación, semáforo, parada de autobús y de tranvía; y = 128, celdas de 96 con el
 * autobús y la furgoneta hacia el este, oeste, norte y sur; y = 224 y 288, las 16 piezas de avenida y de autovía en
 * celdas de 64; la rotonda en la celda 7 de y = 64; y = 352, celdas de 192 con bomberos, policía y hospital.
 * Con el metro (hoja metro_subsuelo.png del mantenedor) mide 1024x928: y = 544, las 16 piezas de la vía; y = 608, celdas
 * de 64 con el andén horizontal y vertical y la boca; y = 672, el tren hacia el este (256x48) y en x = 256 hacia el sur
 * (48x256). Una hoja de 1024x544 (sin el metro) sigue valiendo: el metro se dibuja entonces por programa. */
#define HOJA_W 1024
#define HOJA_H 544
#define HOJA_H_METRO 928

static uint32_t *g_hoja;                       /* datos/modulos.png en ARGB (o NULL: se dibuja sin el pixel art) */
static int g_metro;                            /* la hoja trae las filas del metro */
static SDL_Texture *g_tex[ARTE_NZOOM][S_N];
static int g_tw[ARTE_NZOOM][S_N], g_th[ARTE_NZOOM][S_N];

static Lienzo L;
static float K;                                /* lado / 32 */

static void circ(float x, float y, float r, uint32_t c) { lz_circulo(&L, x * K, y * K, r * K, c); }
static void anillo(float x, float y, float r, float g, uint32_t c) { lz_anillo(&L, x * K, y * K, r * K, g * K, c); }
static void rect(float x0, float y0, float x1, float y1, float r, uint32_t c) { lz_rect(&L, x0 * K, y0 * K, x1 * K, y1 * K, r * K, c); }
static void linea(float x0, float y0, float x1, float y1, float g, uint32_t c) { lz_linea(&L, x0 * K, y0 * K, x1 * K, y1 * K, g * K, c); }

/* Un vagón visto desde arriba, en horizontal, de (x0, y0) a (x1, y1) en unidades de 32 por casilla. */
static void vagon(float x0, float y0, float x1, float y1, uint32_t cuerpo, uint32_t franja, uint32_t ventana)
{
    float w = x1 - x0, h = y1 - y0;
    float x;
    rect(x0 + 1, y0 + 1.5f, x1 + 1, y1 + 1.5f, h * 0.35f, 0x50000000u);
    rect(x0, y0, x1, y1, h * 0.35f, cuerpo);
    rect(x0 + 1, y0 + h * 0.18f, x1 - 1, y0 + h * 0.36f, 0.6f, franja);
    rect(x0 + 1, y1 - h * 0.36f, x1 - 1, y1 - h * 0.18f, 0.6f, franja);
    for (x = x0 + 3; x + 3 < x1 - 2; x += 5) rect(x, y0 + h * 0.42f, x + 3, y1 - h * 0.42f, 0.5f, ventana);
    (void)w;
}

static void pintar_vectorial(int id)
{
    switch (id) {
        case S_SEMAFORO: {
            /* líneas de parada y dos semáforos en esquinas opuestas */
            int i;
            for (i = 0; i < 2; i++) {
                float cx = i ? 27 : 5, cy = i ? 27 : 5;
                rect(cx - 2.8f, cy - 4.6f, cx + 2.8f, cy + 4.6f, 1.4f, 0xff20242au);
                circ(cx, cy - 2.4f, 1.3f, 0xffe2553du);
                circ(cx, cy, 1.3f, 0xff6b5a2au);
                circ(cx, cy + 2.4f, 1.3f, 0xff3fd08cu);
            }
            break;
        }
        case S_ROTONDA:
            circ(16, 16, 14.5f, 0xff4a4f57u);
            anillo(16, 16, 14.5f, 1.0f, 0xffbab5a9u);
            anillo(16, 16, 10.5f, 0.7f, 0xc0e6dcb2u);
            circ(16, 16, 7, 0xffbab5a9u);
            circ(16, 16, 6, 0xff5fa457u);
            circ(15, 15, 2.6f, 0xff3f7a3au);
            break;
        case S_PBUS:
            rect(14, 16, 18, 31, 1, 0xff6b737cu);
            rect(2, 2, 30, 22, 5, 0xff2f74c9u);
            rect(7, 6, 25, 17, 2.5f, 0xffffffffu);
            rect(8.8f, 7.6f, 23.2f, 11.5f, 1, 0xff2f74c9u);
            circ(11, 17, 2, 0xff2f74c9u); circ(21, 17, 2, 0xff2f74c9u);
            break;
        case S_PTRANVIA:
            rect(14, 16, 18, 31, 1, 0xff6b737cu);
            rect(2, 2, 30, 22, 5, 0xffd9503fu);
            rect(8, 6.5f, 24, 17.5f, 3, 0xffffffffu);
            rect(10, 8.5f, 22, 12, 1, 0xffd9503fu);
            linea(16, 6.5f, 16, 3, 1.4f, 0xffffffffu);
            break;
        case S_BOCA:
            rect(1, 1, 31, 31, 6, 0xff22489au);
            anillo(16, 16, 14.5f, 1.2f, 0xffffffffu);
            linea(9, 23, 9, 9, 3, 0xffffffffu); linea(9, 9, 16, 17, 3, 0xffffffffu);
            linea(16, 17, 23, 9, 3, 0xffffffffu); linea(23, 9, 23, 23, 3, 0xffffffffu);
            break;
        case S_BOMBA:
            rect(3, 3, 29, 29, 4, 0xff2c5c88u);
            rect(3, 3, 29, 12, 4, 0x30ffffffu);
            circ(16, 17, 8.5f, 0xff9fd3f0u);
            circ(16, 17, 2.5f, 0xff1d2a38u);
            linea(16, 17, 22, 12, 2.4f, 0xff1d2a38u); linea(16, 17, 10, 22, 2.4f, 0xff1d2a38u);
            linea(16, 17, 11, 11.5f, 2.4f, 0xff1d2a38u); linea(16, 17, 21, 22.5f, 2.4f, 0xff1d2a38u);
            break;
        case S_DEPOSITO:
            circ(16.8f, 17, 14, 0x60000000u);
            circ(16, 16, 14, 0xffb9c3cdu);
            circ(16, 16, 11.5f, 0xff3f93cdu);
            anillo(16, 16, 7, 1, 0x70ffffffu);
            anillo(16, 16, 3.5f, 1, 0x50ffffffu);
            circ(12, 11.5f, 2.6f, 0x90ffffffu);
            break;
        case S_DEPURADORA:
            rect(1, 2, 31, 30, 3, 0xff8f9787u);
            circ(9, 11, 6.5f, 0xffb9c3b0u); circ(9, 11, 5.3f, 0xff3f8f7au);
            circ(23, 11, 6.5f, 0xffb9c3b0u); circ(23, 11, 5.3f, 0xff4e9c86u);
            linea(4, 11, 14, 11, 1, 0xffd8e7c9u); linea(18, 11, 28, 11, 1, 0xffd8e7c9u);
            rect(4, 20, 28, 28, 1.5f, 0xff5a8fb0u);
            linea(6, 24, 26, 24, 0.8f, 0x80ffffffu);
            break;
        case S_ESTACION:
            rect(1, 6, 31, 26, 2, 0xff3a404au);
            rect(1, 6, 31, 9, 1, 0xfff0c93au);
            rect(1, 23, 31, 26, 1, 0xfff0c93au);
            rect(10, 10.5f, 22, 21.5f, 2.5f, 0xff22489au);
            linea(12.5f, 19, 12.5f, 13, 1.6f, 0xffffffffu); linea(12.5f, 13, 16, 17, 1.6f, 0xffffffffu);
            linea(16, 17, 19.5f, 13, 1.6f, 0xffffffffu); linea(19.5f, 13, 19.5f, 19, 1.6f, 0xffffffffu);
            break;
        case S_TRANVIA_H:
            vagon(1, 2, 53, 14, 0xffd9503fu, 0xfff3e4c9u, 0xff26343fu);
            linea(27, 4, 27, 12, 1.2f, 0xff20242au);
            break;
        case S_TRANVIA_V: {
            /* el mismo vagón girado: se pinta a mano en vertical */
            float y;
            rect(3, 2, 15, 54, 4, 0x50000000u);
            rect(2, 1, 14, 53, 4, 0xffd9503fu);
            rect(4.2f, 2, 6.2f, 52, 0.6f, 0xfff3e4c9u);
            rect(9.8f, 2, 11.8f, 52, 0.6f, 0xfff3e4c9u);
            for (y = 4; y + 3 < 51; y += 5) rect(7, y, 9, y + 3, 0.5f, 0xff26343fu);
            linea(4, 27, 12, 27, 1.2f, 0xff20242au);
            break;
        }
        case S_METRO_H:
            vagon(1, 2, 28, 15, 0xffc9ced4u, 0xff2f74c9u, 0xff26343fu);
            vagon(30, 2, 57, 15, 0xffc9ced4u, 0xff2f74c9u, 0xff26343fu);
            break;
        case S_METRO_V: {
            int k;
            for (k = 0; k < 2; k++) {
                float y0 = 1 + k * 29, y;
                rect(3, y0 + 1, 16, y0 + 28, 4, 0x50000000u);
                rect(2, y0, 15, y0 + 27, 4, 0xffc9ced4u);
                rect(4.3f, y0 + 1, 6.3f, y0 + 26, 0.6f, 0xff2f74c9u);
                rect(10.7f, y0 + 1, 12.7f, y0 + 26, 0.6f, 0xff2f74c9u);
                for (y = y0 + 3; y + 3 < y0 + 25; y += 5) rect(7.5f, y, 9.5f, y + 3, 0.5f, 0xff26343fu);
            }
            break;
        }
        default:
            break;
    }
}

/* D666: el hotel visto desde arriba, en unidades de 96 para sus 3x3 casillas: patio, edificio con azotea y letrero,
 * piscina con tumbonas y palmeras. */
static void pintar_hotel(void)
{
    int i;
    static const float palmeras[4][2] = { { 72, 14 }, { 88, 30 }, { 14, 86 }, { 40, 88 } };
    rect(2, 2, 94, 94, 7, 0xffd8cfbcu);                            /* patio */
    rect(4, 4, 92, 92, 6, 0xffe4dccbu);
    rect(55, 53, 91, 89, 6, 0xfff2f5f7u);                          /* piscina con borde */
    rect(58, 56, 88, 86, 5, 0xff3fa9d8u);
    rect(60, 58, 86, 66, 4, 0x40ffffffu);
    for (i = 0; i < 3; i++) {                                      /* tumbonas */
        rect(61 + i * 9, 45, 67 + i * 9, 50, 1.5f, 0xfff0f0f0u);
        circ(64 + i * 9, 43, 3.2f, i == 1 ? 0xffe2553du : 0xfff2c14eu);
    }
    rect(11, 10, 53, 78, 4, 0x55000000u);                          /* sombra del edificio */
    rect(8, 6, 50, 74, 4, 0xffd9825bu);                            /* edificio */
    rect(12, 10, 46, 70, 3, 0xffc46f4au);                          /* azotea */
    rect(14, 52, 24, 66, 1.5f, 0xff9aa3adu);                       /* máquinas de la azotea */
    rect(34, 54, 44, 64, 1.5f, 0xff9aa3adu);
    circ(29, 30, 12, 0xff2f74c9u);                                 /* letrero «H» */
    anillo(29, 30, 12, 1.4f, 0xffffffffu);
    linea(24, 23, 24, 37, 2.8f, 0xffffffffu);
    linea(34, 23, 34, 37, 2.8f, 0xffffffffu);
    linea(24, 30, 34, 30, 2.8f, 0xffffffffu);
    rect(24, 74, 34, 80, 1, 0xff5a3424u);                          /* entrada con toldo */
    rect(20, 74, 38, 77, 1, 0xffe2553du);
    for (i = 0; i < 4; i++) {                                      /* palmeras */
        float x = palmeras[i][0], y = palmeras[i][1];
        circ(x + 1.5f, y + 2, 7, 0x40000000u);
        circ(x - 3, y, 4.5f, 0xff3f9a4au); circ(x + 3, y, 4.5f, 0xff3f9a4au);
        circ(x, y - 3, 4.5f, 0xff56b35eu); circ(x, y + 3, 4.5f, 0xff348a42u);
        circ(x, y, 1.8f, 0xff8a6a3cu);
    }
}

/* D669: la central solar vista desde arriba, en unidades de 96 para sus 3x3 casillas: grava y valla, tres filas de
 * paneles (azul oscuro con la rejilla de las células y un brillo en diagonal), el inversor con su rayo y un camino. */
static void pintar_solar(void)
{
    int f, i;
    rect(1, 1, 95, 95, 5, 0xff8f9a86u);                            /* terreno */
    rect(3, 3, 93, 93, 4, 0xffa7ad97u);
    linea(4, 4, 92, 4, 1.2f, 0xff6b737cu);                         /* valla */
    linea(4, 92, 92, 92, 1.2f, 0xff6b737cu);
    linea(4, 4, 4, 92, 1.2f, 0xff6b737cu);
    linea(92, 4, 92, 92, 1.2f, 0xff6b737cu);
    rect(8, 82, 88, 88, 1, 0xffc9bfa5u);                           /* camino */
    for (f = 0; f < 3; f++) {
        float y0 = 9 + f * 24;
        rect(10, y0 + 2.5f, 74, y0 + 20.5f, 1.5f, 0x50000000u);    /* sombra de la fila */
        rect(8, y0, 72, y0 + 18, 1.5f, 0xff1d3f73u);               /* marco */
        rect(9.5f, y0 + 1.5f, 70.5f, y0 + 16.5f, 1, 0xff2a5fa8u);  /* células */
        for (i = 1; i < 8; i++) linea(9.5f + i * 7.625f, y0 + 1.5f, 9.5f + i * 7.625f, y0 + 16.5f, 0.6f, 0xff9cc8f0u);
        linea(9.5f, y0 + 9, 70.5f, y0 + 9, 0.6f, 0xff9cc8f0u);
        linea(14 + f * 6, y0 + 15, 26 + f * 6, y0 + 3, 2.2f, 0x50ffffffu);   /* brillo */
    }
    rect(78, 12, 90, 40, 2, 0x50000000u);                          /* inversor */
    rect(77, 10, 89, 38, 2, 0xffd9dde2u);
    rect(78.5f, 11.5f, 87.5f, 20, 1, 0xffb9c0c8u);
    {
        float rx = 83, ry = 27;                                    /* rayo */
        linea(rx + 1.5f, ry - 6, rx - 1.5f, ry, 1.6f, 0xfff2c14eu);
        linea(rx - 1.5f, ry, rx + 1.5f, ry, 1.6f, 0xfff2c14eu);
        linea(rx + 1.5f, ry, rx - 1.5f, ry + 6, 1.6f, 0xfff2c14eu);
    }
    linea(83, 38, 83, 82, 1.4f, 0xff6b737cu);                      /* cable al camino */
}

/* D674: sin educacion.png, un edificio sencillo del color de su tipo visto desde arriba (unidades de 32 por casilla en
 * el lado corto). */
static void pintar_edif(int tipo, float w, float h)
{
    static const uint32_t techo[MPX_ED_N] = { 0xffd9825bu, 0xffc46f4au, 0xff9aa3adu, 0xffb9a27au, 0xff3aa6a0u, 0xff5b6470u };
    rect(1, 1, w - 1, h - 1, 3, 0xffa7ad97u);
    if (tipo == MPX_ED_PISTAS) {
        rect(4, 4, w - 4, h - 4, 2, 0xff3aa6a0u);
        rect(7, 7, w - 7, h - 7, 1, 0xffe07a3fu);
        linea(w / 2, 7, w / 2, h - 7, 1.2f, 0xf0ffffffu);
        anillo(w / 2, h / 2, 5, 1.2f, 0xf0ffffffu);
    } else if (tipo == MPX_ED_APARCAMIENTO) {
        float x;
        rect(3, 3, w - 3, h - 3, 2, 0xff5b6470u);
        for (x = 10; x < w - 6; x += 8) {
            linea(x, 5, x, h / 2 - 4, 1, 0xffe8e8e8u);
            linea(x, h / 2 + 4, x, h - 5, 1, 0xffe8e8e8u);
        }
    } else {
        rect(6, 6, w - 3, h - 3, 3, 0x50000000u);
        rect(4, 4, w - 5, h - 6, 3, techo[tipo]);
        rect(8, 8, w - 9, h - 10, 2, 0x30ffffffu);
    }
}

/* Celda de 64 de la fila y = 64 de la hoja con el pixel art de este sprite, o -1 si se dibuja por programa. */
static int celda_hoja(int id)
{
    switch (id) {
        case S_BOMBA: return 0;
        case S_DEPOSITO: return 1;
        case S_DEPURADORA: return 2;
        case S_ESTACION: return 3;
        case S_SEMAFORO: return 4;
        case S_PBUS: return 5;
        case S_PTRANVIA: return 6;
        case S_ROTONDA: return 7;
        default: return -1;
    }
}

/* Tamaño del sprite en píxeles para el lado de casilla l. */
static void medida(int id, int l, int *w, int *h)
{
    if ((id >= S_HOTEL && id <= S_SOLAR)) { *w = *h = 3 * l; return; }
    if (id >= S_EDIF) {             /* D674: su huella */
        int cw, ch;
        mp_ext_edif_medida(id - S_EDIF, &cw, &ch);
        *w = cw * l;
        *h = ch * l;
        return;
    }
    if ((id >= S_BUS && id < S_BUS + 4) || (id >= S_FURGO && id < S_FURGO + 4)) { *w = *h = l * 3 / 2; return; }
    if (id >= S_VIA_METRO) {
        switch (id) {
            case S_BOCA_M: *w = *h = l * 3 / 4 < 10 ? 10 : l * 3 / 4; return;
            case S_TREN_H: *w = l * 5 / 2; *h = l * 15 / 32; return;
            case S_TREN_V: *w = l * 15 / 32; *h = l * 5 / 2; return;
            default: *w = *h = l; return;
        }
    }
    if (id >= S_AVENIDA && id < S_BOMBEROS) { *w = *h = l; return; }
    if (id >= S_BOMBEROS && id <= S_HOSPITAL) { *w = *h = 3 * l; return; }
    if (g_hoja != NULL && celda_hoja(id) >= 0) {
        switch (id) {
            case S_SEMAFORO: *w = *h = l * 3 / 4 < 10 ? 10 : l * 3 / 4; return;
            case S_PBUS: case S_PTRANVIA: *w = *h = l * 3 / 4 < 10 ? 10 : l * 3 / 4; return;
            default: *w = *h = l; return;
        }
    }
    switch (id) {
        case S_PBUS: case S_PTRANVIA: *w = *h = l / 2 < 8 ? 8 : l / 2; return;
        case S_BOCA: *w = *h = l * 5 / 8 < 9 ? 9 : l * 5 / 8; return;
        case S_TRANVIA_H: *w = l * 54 / 32; *h = l / 2; return;
        case S_TRANVIA_V: *w = l / 2; *h = l * 54 / 32; return;
        case S_METRO_H: *w = l * 58 / 32; *h = l / 2; return;
        case S_METRO_V: *w = l / 2; *h = l * 58 / 32; return;
        default: *w = *h = l; return;
    }
}

/* Reduce una celda w x h de la hoja a nw x nh con filtro de área (alfa premultiplicado). */
static void reducir(const uint32_t *src, int stride, int w, int h, uint32_t *dst, int nw, int nh)
{
    int i, j, x, y;
    for (j = 0; j < nh; j++) {
        int y0 = j * h / nh, y1 = (j + 1) * h / nh;
        if (y1 <= y0) y1 = y0 + 1;
        for (i = 0; i < nw; i++) {
            int x0 = i * w / nw, x1 = (i + 1) * w / nw;
            unsigned long r = 0, g = 0, b = 0, al = 0, n = 0;
            if (x1 <= x0) x1 = x0 + 1;
            for (y = y0; y < y1; y++) {
                for (x = x0; x < x1; x++) {
                    uint32_t p = src[y * stride + x], a = p >> 24;
                    r += ((p >> 16) & 255) * a; g += ((p >> 8) & 255) * a; b += (p & 255) * a; al += a; n++;
                }
            }
            dst[j * nw + i] = al ? ((uint32_t)(al / n) << 24) | ((uint32_t)(r / al) << 16) | ((uint32_t)(g / al) << 8) |
                                   (uint32_t)(b / al) : 0;
        }
    }
}

static SDL_Texture *sprite(App *a, int z, int id, int *w, int *h)
{
    int l = arte_lado[z];
    uint32_t *px;
    SDL_Texture *t;

    if (g_tex[z][id] != NULL) {      /* D674c: g_tw / g_th guardan el tamaño lógico (la textura va al real) */
        *w = g_tw[z][id];
        *h = g_th[z][id];
        return g_tex[z][id];
    }
    medida(id, l, w, h);
    px = (uint32_t *)calloc((size_t)*w * *h, 4);
    if (px == NULL) return NULL;
    if (g_edu != NULL && celda_edu(id) >= 0) {   /* D674: pixel art del mantenedor */
        int c = celda_edu(id);
        reducir(g_edu + k_edu[c].y * EDU_W + k_edu[c].x, EDU_W, k_edu[c].w, k_edu[c].h, px, *w, *h);
    } else if (id >= S_EDIF) {
        L.px = px; L.w = *w; L.h = *h;
        K = arte_lado[z] / 32.0f;
        pintar_edif(id - S_EDIF, *w / K, *h / K);
    } else if (id >= S_HOTEL && id <= S_SOLAR) {      /* D666, D669: vectoriales sin educacion.png */
        L.px = px; L.w = *w; L.h = *h;
        K = *w / 96.0f;
        if (id == S_SOLAR) pintar_solar();
        else pintar_hotel();
    } else if (((id < S_BUS + 4 || id >= S_FURGO) && g_hoja == NULL) || (id >= S_VIA_METRO && !g_metro)) {
        free(px);                                                       /* solo hay versión en pixel art */
        return NULL;
    } else if (id >= S_VIA_METRO) {
        if (id < S_ANDEN_H) reducir(g_hoja + 544 * HOJA_W + (id - S_VIA_METRO) * 64, HOJA_W, 64, 64, px, *w, *h);
        else if (id <= S_BOCA_M) reducir(g_hoja + 608 * HOJA_W + (id - S_ANDEN_H) * 64, HOJA_W, 64, 64, px, *w, *h);
        else if (id == S_TREN_H) reducir(g_hoja + 672 * HOJA_W, HOJA_W, 256, 48, px, *w, *h);
        else reducir(g_hoja + 672 * HOJA_W + 256, HOJA_W, 48, 256, px, *w, *h);
    } else if (id < 16) {                          /* tubería: celda de 64, con filtro de área */
        reducir(g_hoja + id * 64, HOJA_W, 64, 64, px, *w, *h);
    } else if (id < S_BUS + 4) {
        reducir(g_hoja + 128 * HOJA_W + (id - S_BUS) * 96, HOJA_W, 96, 96, px, *w, *h);
    } else if (id >= S_BOMBEROS) {
        reducir(g_hoja + 352 * HOJA_W + (id - S_BOMBEROS) * 192, HOJA_W, 192, 192, px, *w, *h);
    } else if (id >= S_AVENIDA) {
        reducir(g_hoja + (id >= S_AUTOVIA ? 288 : 224) * HOJA_W + ((id - S_AVENIDA) & 15) * 64, HOJA_W, 64, 64, px, *w, *h);
    } else if (id >= S_FURGO) {
        reducir(g_hoja + 128 * HOJA_W + (4 + id - S_FURGO) * 96, HOJA_W, 96, 96, px, *w, *h);
    } else if (g_hoja != NULL && celda_hoja(id) >= 0) {
        reducir(g_hoja + 64 * HOJA_W + celda_hoja(id) * 64, HOJA_W, 64, 64, px, *w, *h);
    } else {
        L.px = px; L.w = *w; L.h = *h;
        K = (id == S_TRANVIA_V || id == S_METRO_V) ? *w / 16.0f : *h / 16.0f;
        if (id == S_PBUS || id == S_PTRANVIA || id == S_BOCA || id < S_TRANVIA_H) K = *w / 32.0f;
        pintar_vectorial(id);
    }
    t = SDL_CreateTexture(a->ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STATIC, *w, *h);
    if (t != NULL) {
        SDL_UpdateTexture(t, NULL, px, *w * 4);
        SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND);
    }
    free(px);
    if (a->k4 > 4) { *w = (*w * 4 + a->k4 / 2) / a->k4; *h = (*h * 4 + a->k4 / 2) / a->k4; }   /* D674c: tamaño lógico */
    g_tex[z][id] = t;
    g_tw[z][id] = *w;
    g_th[z][id] = *h;
    return t;
}

static void poner(App *a, int id, int cx, int cy)     /* centrado en (cx, cy) */
{
    int w, h;
    SDL_Texture *t = sprite(a, a->zoom, id, &w, &h);
    if (t != NULL) SDL_RenderCopy(a->ren, t, NULL, &(SDL_Rect){ cx - w / 2, cy - h / 2, w, h });
}

/* D674: la hoja de la educación, los hoteles y la central solar (datos/educacion.png). */
static void cargar_edu(const char *dir_datos)
{
    char ruta[256];
    SDL_Surface *su, *cv;
    int y;

    snprintf(ruta, sizeof(ruta), "%s/educacion.png", dir_datos);
    if ((su = IMG_Load(ruta)) == NULL) {
        fprintf(stderr, "micropolis: sin %s: educación, hoteles y central solar vectoriales\n", ruta);
        return;
    }
    cv = SDL_ConvertSurfaceFormat(su, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(su);
    if (cv == NULL) return;
    if (cv->w == EDU_W && cv->h == EDU_H && (g_edu = (uint32_t *)malloc((size_t)EDU_W * EDU_H * 4)) != NULL) {
        SDL_LockSurface(cv);
        for (y = 0; y < EDU_H; y++) memcpy(g_edu + y * EDU_W, (const uint8_t *)cv->pixels + y * cv->pitch, EDU_W * 4);
        SDL_UnlockSurface(cv);
    }
    SDL_FreeSurface(cv);
}

int mod_iniciar(App *a, const char *dir_datos)
{
    char ruta[256];
    SDL_Surface *su, *cv;
    int y;

    (void)a;
    cargar_edu(dir_datos);
    snprintf(ruta, sizeof(ruta), "%s/modulos.png", dir_datos);
    su = IMG_Load(ruta);
    if (su == NULL) {
        fprintf(stderr, "micropolis: sin %s: tuberías y autobuses sin pixel art\n", ruta);
        return -1;
    }
    cv = SDL_ConvertSurfaceFormat(su, SDL_PIXELFORMAT_ARGB8888, 0);
    SDL_FreeSurface(su);
    if (cv == NULL) return -1;
    if (cv->w == HOJA_W && (cv->h == HOJA_H || cv->h == HOJA_H_METRO) &&
        (g_hoja = (uint32_t *)malloc((size_t)HOJA_W * cv->h * 4)) != NULL) {
        SDL_LockSurface(cv);
        for (y = 0; y < cv->h; y++) memcpy(g_hoja + y * HOJA_W, (const uint8_t *)cv->pixels + y * cv->pitch, HOJA_W * 4);
        SDL_UnlockSurface(cv);
        g_metro = cv->h == HOJA_H_METRO;
    }
    SDL_FreeSurface(cv);
    return g_hoja ? 0 : -1;
}

/* ------------------------------------------------------------------ */
/* Redes vistas desde el cliente                                        */
/* ------------------------------------------------------------------ */

static int red_bus(const MpSim *s, int x, int y) { return mp_ext_es_carretera(s, x, y) && mp_ext_tipo_via(s, x, y) != MPX_AUTOVIA; }
static int red_tranvia(const MpSim *s, int x, int y) { return mp_ext_es_carretera(s, x, y) && (mp_ext_via(s, x, y) & MPX_V_TRANVIA); }
static int red_metro(const MpSim *s, int x, int y) { return (mp_ext_sub(s, x, y) & MPX_S_TUNEL) != 0; }
static int red_agua(const MpSim *s, int x, int y)
{
    uint8_t v = mp_ext_sub(s, x, y);
    int ed = (v & MPX_S_EDIF) >> MPX_S_EDIF_SH;
    return (v & MPX_S_TUBO) || (ed >= MPX_E_BOMBA && ed <= MPX_E_DEPURADORA);
}

static int en_red(const MpSim *s, int modo, int x, int y)
{
    return modo == MPX_BUS ? red_bus(s, x, y) : (modo == MPX_TRANVIA_M ? red_tranvia(s, x, y) : red_metro(s, x, y));
}

static int mascara(const MpSim *s, int (*f)(const MpSim *, int, int), int x, int y)
{
    return (f(s, x, y - 1) ? 1 : 0) | (f(s, x + 1, y) ? 2 : 0) | (f(s, x, y + 1) ? 4 : 0) | (f(s, x - 1, y) ? 8 : 0);
}

/* Media banda (del centro de la casilla al borde del lado d) de ancho g, desplazada o del eje. */
static void media_banda(App *a, int px, int py, int l, int d, float g, float o, Uint32 col, int alfa)
{
    int c = l / 2, gw = (int)(g * l + 0.5f), off = (int)(o * l);
    SDL_Rect r;
    if (gw < 1) gw = 1;
    switch (d) {
        case 0: r = (SDL_Rect){ px + c - gw / 2 + off, py, gw, c + gw / 2 }; break;
        case 1: r = (SDL_Rect){ px + c - gw / 2, py + c - gw / 2 + off, l - c + gw / 2, gw }; break;
        case 2: r = (SDL_Rect){ px + c - gw / 2 + off, py + c - gw / 2, gw, l - c + gw / 2 }; break;
        default: r = (SDL_Rect){ px, py + c - gw / 2 + off, c + gw / 2, gw }; break;
    }
    ui_rect_a(a, r, col, alfa);
}

/* ------------------------------------------------------------------ */
/* Vehículos (decorado)                                                 */
/* ------------------------------------------------------------------ */

typedef struct Veh {
    int modo;
    int sx, sy, dx, dy;       /* casilla de salida y dirección */
    float t;                  /* 0..1 hacia la siguiente */
    float espera;
} Veh;

#define MAX_VEH 72
static Veh g_veh[MAX_VEH];
static int g_nveh;
static uint32_t g_azar = 0x1234567u;
static float g_reloj;

static uint32_t azar(void)
{
    g_azar = g_azar * 1103515245u + 12345u;
    return (g_azar >> 16) & 0x7fffu;
}

void mod_olvidar(void)
{
    g_nveh = 0;
}

/* D674c: al cambiar la escala de la interfaz, los sprites (hechos al lado real de la casilla) se rehacen. */
void mod_soltar_texturas(App *a)
{
    int z, i;
    (void)a;
    for (z = 0; z < ARTE_NZOOM; z++) {
        for (i = 0; i < S_N; i++) {
            if (g_tex[z][i] != NULL) SDL_DestroyTexture(g_tex[z][i]);
            g_tex[z][i] = NULL;
        }
    }
}

static void elegir(const MpSim *s, Veh *v)
{
    static const int ddx[4] = { 0, 1, 0, -1 }, ddy[4] = { -1, 0, 1, 0 };
    int ops[4], n = 0, d, recto = -1;
    for (d = 0; d < 4; d++) {
        if (ddx[d] == -v->dx && ddy[d] == -v->dy && (v->dx || v->dy)) continue;
        if (en_red(s, v->modo, v->sx + ddx[d], v->sy + ddy[d])) {
            if (ddx[d] == v->dx && ddy[d] == v->dy) recto = d;
            ops[n++] = d;
        }
    }
    if (n == 0) {                                    /* fin de línea: media vuelta */
        if (en_red(s, v->modo, v->sx - v->dx, v->sy - v->dy) && (v->dx || v->dy)) {
            v->dx = -v->dx;
            v->dy = -v->dy;
            v->espera = 0.6f;
        } else {
            v->dx = v->dy = 0;
        }
        return;
    }
    d = (recto >= 0 && (azar() % 100) < 60) ? recto : ops[azar() % (uint32_t)n];
    v->dx = ddx[d];
    v->dy = ddy[d];
}

static int es_parada_de(const MpSim *s, int modo, int x, int y)
{
    if (modo == MPX_BUS) return (mp_ext_via(s, x, y) & MPX_V_BUS) != 0;
    if (modo == MPX_TRANVIA_M) return (mp_ext_via(s, x, y) & MPX_V_PTRANVIA) != 0;
    return ((mp_ext_sub(s, x, y) & MPX_S_EDIF) >> MPX_S_EDIF_SH) == MPX_E_ESTACION;
}

void mod_mover(App *a, float dt)
{
    static const float vel[MPX_NMODOS] = { 1.3f, 1.0f, 2.6f, 2.6f };
    static const float k_vel[4] = { 0.0f, 0.6f, 1.0f, 1.6f };
    MpSim *s = a->sim;
    MpExt *e = mp_ext(s);
    int i, modo;

    if (e == NULL || !(e->modulos & MPX_TRANSPORTE)) {
        g_nveh = 0;
        return;
    }
    /* cuántos hay de cada modo: uno por cada dos paradas activas (como mucho 24) */
    g_reloj += dt;
    if (g_reloj > 0.5f || g_nveh == 0) {
        g_reloj = 0;
        for (modo = 0; modo < MPX_NMODOS; modo++) {
            int quiere = 0, hay = 0, k;
            if (modo == MPX_TREN) continue;           /* los trenes los dibuja el motor (sus sprites) */
            /* D665: los vehículos comprados de las líneas que funcionan */
            for (k = 0; k < MPX_MAX_LINEAS; k++) {
                if (e->lineas[k].usada && e->lineas[k].modo == modo && e->lineas[k].activa) quiere += e->lineas[k].vehiculos;
            }
            if (quiere > 24) quiere = 24;
            for (i = 0; i < g_nveh; i++) hay += g_veh[i].modo == modo;
            for (i = g_nveh - 1; i >= 0 && hay > quiere; i--) {
                if (g_veh[i].modo == modo) { g_veh[i] = g_veh[--g_nveh]; hay--; }
            }
            while (hay < quiere && g_nveh < MAX_VEH) {
                const MpxParada *p = &e->paradas[modo][azar() % (uint32_t)e->n_paradas[modo]];
                Veh *v;
                if (!p->activa) { hay++; continue; }      /* lo intenta en el próximo repaso */
                v = &g_veh[g_nveh++];
                memset(v, 0, sizeof(*v));
                v->modo = modo;
                v->sx = p->x;
                v->sy = p->y;
                v->espera = (azar() % 100) / 50.0f;
                elegir(s, v);
                hay++;
            }
        }
    }
    for (i = 0; i < g_nveh; i++) {
        Veh *v = &g_veh[i];
        float paso = vel[v->modo] * k_vel[s->sim_speed & 3] * dt;
        if (!en_red(s, v->modo, v->sx, v->sy)) {       /* le quitaron la vía */
            g_veh[i--] = g_veh[--g_nveh];
            continue;
        }
        if (v->espera > 0) {
            if (s->sim_speed) v->espera -= dt;
            continue;
        }
        if (v->dx == 0 && v->dy == 0) {
            elegir(s, v);
            continue;
        }
        v->t += paso;
        if (v->t >= 1.0f) {
            v->t -= 1.0f;
            v->sx += v->dx;
            v->sy += v->dy;
            if (!en_red(s, v->modo, v->sx, v->sy)) { g_veh[i--] = g_veh[--g_nveh]; continue; }
            if (es_parada_de(s, v->modo, v->sx, v->sy)) { v->espera = v->modo == MPX_METRO ? 0.8f : 1.2f; v->t = 0; }
            elegir(s, v);
        }
    }
}

static void dibujar_vehiculos(App *a, SDL_Rect vista, int subsuelo)
{
    int i, l = mapa_lado(a);
    for (i = 0; i < g_nveh; i++) {
        Veh *v = &g_veh[i];
        int px, py, cx, cy, id;
        if ((v->modo == MPX_METRO) != subsuelo) continue;
        mapa_a_pantalla(a, vista, v->sx, v->sy, &px, &py);
        cx = px + l / 2 + (int)(v->dx * v->t * l);
        cy = py + l / 2 + (int)(v->dy * v->t * l);
        if (cx < vista.x - 2 * l || cy < vista.y - 2 * l || cx > vista.x + vista.w + 2 * l || cy > vista.y + vista.h + 2 * l) continue;
        if (v->modo == MPX_BUS) {
            /* se circula por la derecha */
            cx += (int)(-v->dy * 0.17f * l);
            cy += (int)(v->dx * 0.17f * l);
            id = v->dx > 0 ? 0 : (v->dx < 0 ? 1 : (v->dy < 0 ? 2 : 3));
            id += (i % 3 == 2) ? S_FURGO : S_BUS;          /* uno de cada tres, una furgoneta de reparto */
        } else if (v->modo == MPX_TRANVIA_M) {
            id = v->dx ? S_TRANVIA_H : S_TRANVIA_V;
        } else if (g_metro) {
            id = v->dx ? S_TREN_H : S_TREN_V;
        } else {
            id = v->dx ? S_METRO_H : S_METRO_V;
        }
        poner(a, id, cx, cy);
    }
}

/* ------------------------------------------------------------------ */
/* Dibujo                                                               */
/* ------------------------------------------------------------------ */

/* D665: la autovía de dos casillas de ancho. Una casilla es de la franja doble si forma un bloque de 2x2 de autovía
 * con alguna de sus vecinas (las autovías de una casilla de ciudades antiguas siguen con sus piezas). */
static int es_autovia(const MpSim *s, int x, int y)
{
    return mp_ext_es_carretera(s, x, y) && mp_ext_tipo_via(s, x, y) == MPX_AUTOVIA;
}

static int autovia_doble(const MpSim *s, int x, int y)
{
    int i;
    for (i = 0; i < 4; i++) {
        int bx = x - (i & 1), by = y - (i >> 1);
        if (es_autovia(s, bx, by) && es_autovia(s, bx + 1, by) && es_autovia(s, bx, by + 1) && es_autovia(s, bx + 1, by + 1)) {
            return 1;
        }
    }
    return 0;
}

/* Media calzada: por fuera el arcén (o abierta si da a una calle o avenida: se acoplan solas), por dentro la mediana
 * amarilla y en medio la línea discontinua de los carriles. */
static void autovia_media(App *a, int x, int y, int px, int py, int l)
{
    static const int dx[4] = { 0, 1, 0, -1 }, dy[4] = { -1, 0, 1, 0 };
    MpSim *s = a->sim;
    int d, m = 0, g = l / 16 > 0 ? l / 16 : 1;

    for (d = 0; d < 4; d++) if (es_autovia(s, x + dx[d], y + dy[d])) m |= 1 << d;
    ui_rect_a(a, (SDL_Rect){ px, py, l, l }, 0x2b2f35u, 245);
    for (d = 0; d < 4; d++) {
        int ex = (d == 1) ? px + l - g : px, ey = (d == 2) ? py + l - g : py, hor = (d & 1) == 0;
        int dentro = (d + 2) & 3;
        if (m & (1 << d)) {
            /* mediana: lado interior de una franja doble (fuera, al lado opuesto, no hay autovía; ni tras la pareja) */
            if (!(m & (1 << dentro)) && !es_autovia(s, x + 2 * dx[d], y + 2 * dy[d])) {
                int mx = (d == 1) ? px + l - 2 * g : (d == 3 ? px + g : px), my = (d == 2) ? py + l - 2 * g : (d == 0 ? py + g : py);
                ui_rect_a(a, hor ? (SDL_Rect){ px, my, l, g } : (SDL_Rect){ mx, py, g, l }, 0xf0c93au, 235);
                /* carriles: discontinua en el centro, a lo largo de la franja */
                if ((hor ? x : y) & 1) {
                    ui_rect_a(a, hor ? (SDL_Rect){ px + l / 8, py + l / 2 - g / 2, l * 3 / 4, g }
                                     : (SDL_Rect){ px + l / 2 - g / 2, py + l / 8, g, l * 3 / 4 }, 0xe9eef3u, 200);
                }
            }
            continue;
        }
        if (mp_ext_es_carretera(s, x + dx[d], y + dy[d])) continue;      /* acople con una calle o avenida */
        /* arcén: borde gris y línea blanca continua */
        ui_rect_a(a, hor ? (SDL_Rect){ px, ey, l, g } : (SDL_Rect){ ex, py, g, l }, 0x8a929bu, 255);
        ui_rect_a(a, hor ? (SDL_Rect){ px, d == 0 ? py + 2 * g : py + l - 3 * g, l, g }
                         : (SDL_Rect){ d == 3 ? px + 2 * g : px + l - 3 * g, py, g, l }, 0xe9eef3u, 230);
    }
}

static void superficie(App *a, SDL_Rect vista, int x0, int y0, int x1, int y1)
{
    MpSim *s = a->sim;
    uint32_t mods = mp_ext_modulos(s);
    int x, y, l = mapa_lado(a), d;

    for (x = x0; x <= x1; x++) {
        for (y = y0; y <= y1; y++) {
            uint8_t v = mp_ext_via(s, x, y), sb = mp_ext_sub(s, x, y);
            int px, py, m, n;
            if (v == 0 && !(sb & MPX_S_EDIF)) continue;
            mapa_a_pantalla(a, vista, x, y, &px, &py);
            if (v && mp_ext_es_carretera(s, x, y)) {
                n = mp_ext_vecinas(s, x, y, &m);
                if (m == 0) m = 10;                              /* suelta: en horizontal */
                if ((mods & MPX_CARRETERAS) && (v & MPX_V_TIPO) == MPX_AUTOVIA && autovia_doble(s, x, y)) {
                    autovia_media(a, x, y, px, py, l);
                } else if ((mods & MPX_CARRETERAS) && g_hoja != NULL && (v & MPX_V_TIPO) != MPX_CALLE) {
                    int mk;
                    mp_ext_vecinas(s, x, y, &mk);
                    poner(a, ((v & MPX_V_TIPO) == MPX_AUTOVIA ? S_AUTOVIA : S_AVENIDA) + mk, px + l / 2, py + l / 2);
                } else if ((mods & MPX_CARRETERAS) && (v & MPX_V_TIPO) == MPX_AUTOVIA) {
                    for (d = 0; d < 4; d++) if (m & (1 << d)) {
                        media_banda(a, px, py, l, d, 0.86f, 0, 0x2b2f35u, 235);
                        media_banda(a, px, py, l, d, 0.03f, -0.36f, 0xf0c93au, 230);
                        media_banda(a, px, py, l, d, 0.03f, 0.36f, 0xf0c93au, 230);
                        if (n < 3) media_banda(a, px, py, l, d, 0.07f, 0, 0xc2c8cfu, 255);
                        if (n < 3) media_banda(a, px, py, l, d, 0.025f, -0.18f, 0xe9eef3u, (d + x + y) & 1 ? 200 : 60);
                        if (n < 3) media_banda(a, px, py, l, d, 0.025f, 0.18f, 0xe9eef3u, (d + x + y) & 1 ? 60 : 200);
                    }
                } else if ((mods & MPX_CARRETERAS) && (v & MPX_V_TIPO) == MPX_AVENIDA && n < 3) {
                    for (d = 0; d < 4; d++) if (m & (1 << d)) {
                        media_banda(a, px, py, l, d, 0.12f, 0, 0x5fa457u, 240);
                        media_banda(a, px, py, l, d, 0.03f, -0.08f, 0xe6dcb2u, 150);
                        media_banda(a, px, py, l, d, 0.03f, 0.08f, 0xe6dcb2u, 150);
                    }
                }
                if (v & MPX_V_TRANVIA) {
                    int mt = mascara(s, red_tranvia, x, y);
                    if (mt == 0) mt = (m & 5) ? 5 : 10;
                    for (d = 0; d < 4; d++) if (mt & (1 << d)) {
                        media_banda(a, px, py, l, d, 0.045f, -0.16f, 0xaab3bdu, 255);
                        media_banda(a, px, py, l, d, 0.045f, 0.16f, 0xaab3bdu, 255);
                    }
                }
                if ((mods & MPX_CONTROL) && (v & MPX_V_ROTONDA)) poner(a, S_ROTONDA, px + l / 2, py + l / 2);
                else if ((mods & MPX_CONTROL) && (v & MPX_V_SEMAFORO)) {
                    if (g_hoja != NULL) poner(a, S_SEMAFORO, px + l - l / 5, py + l / 4);   /* en la esquina */
                    else poner(a, S_SEMAFORO, px + l / 2, py + l / 2);
                }
                if (g_hoja != NULL) {                    /* marquesinas en la acera de arriba (bus) y la de abajo */
                    if (v & MPX_V_BUS) poner(a, S_PBUS, px + l / 2, py + l / 6);
                    if (v & MPX_V_PTRANVIA) poner(a, S_PTRANVIA, px + l / 2, py + l - l / 6);
                } else {
                    if (v & MPX_V_BUS) poner(a, S_PBUS, px + l / 5, py + l / 5);
                    if (v & MPX_V_PTRANVIA) poner(a, S_PTRANVIA, px + l - l / 5, py + l / 5);
                }
            }
            if ((v & MPX_V_ETREN) && !mp_ext_es_carretera(s, x, y)) {
                /* D665: estación de tren: andenes a los lados de la vía y una marquesina */
                int hor = mp_ext_es_parada(s, MPX_TREN, x, y) &&
                          (((s->map[x > 0 ? x - 1 : x][y] & MP_LOMASK) >= MP_RAILBASE && (s->map[x > 0 ? x - 1 : x][y] & MP_LOMASK) <= MP_LASTRAIL) ||
                           ((s->map[x < MP_WORLD_W - 1 ? x + 1 : x][y] & MP_LOMASK) >= MP_RAILBASE && (s->map[x < MP_WORLD_W - 1 ? x + 1 : x][y] & MP_LOMASK) <= MP_LASTRAIL));
                int g = l / 5 > 1 ? l / 5 : 1;
                if (hor) {
                    ui_rect_a(a, (SDL_Rect){ px, py, l, g }, 0xc9ced4u, 255);
                    ui_rect_a(a, (SDL_Rect){ px, py + l - g, l, g }, 0xc9ced4u, 255);
                    ui_rect_a(a, (SDL_Rect){ px + l / 4, py, l / 2, g / 2 + 1 }, 0x2f8a5au, 255);
                    ui_rect_a(a, (SDL_Rect){ px + l / 4, py + l - g / 2 - 1, l / 2, g / 2 + 1 }, 0x2f8a5au, 255);
                } else {
                    ui_rect_a(a, (SDL_Rect){ px, py, g, l }, 0xc9ced4u, 255);
                    ui_rect_a(a, (SDL_Rect){ px + l - g, py, g, l }, 0xc9ced4u, 255);
                    ui_rect_a(a, (SDL_Rect){ px, py + l / 4, g / 2 + 1, l / 2 }, 0x2f8a5au, 255);
                    ui_rect_a(a, (SDL_Rect){ px + l - g / 2 - 1, py + l / 4, g / 2 + 1, l / 2 }, 0x2f8a5au, 255);
                }
            }
            {
                int ed = (sb & MPX_S_EDIF) >> MPX_S_EDIF_SH, t = s->map[x][y] & MP_LOMASK;
                if (ed == MPX_E_ESTACION && t == MPX_T_METRO) {
                    /* D669: estación en un solar: plaza y la boca grande en medio */
                    ui_rect_a(a, (SDL_Rect){ px + 1, py + 1, l - 2, l - 2 }, 0xb9b3a5u, 255);
                    ui_rect_a(a, (SDL_Rect){ px + l / 6, py + l / 6, l - l / 3, l - l / 3 }, 0xd6d0c2u, 255);
                    poner(a, g_metro ? S_BOCA_M : S_BOCA, px + l / 2, py + l / 2);
                } else if (ed == MPX_E_ESTACION) {
                    poner(a, g_metro ? S_BOCA_M : S_BOCA, px + l - l / 4, py + l - l / 4);   /* la boca, en la acera */
                } else if (ed != MPX_E_NADA && t == MPX_T_AGUA) {
                    /* D669: bomba, depósito y depuradora ocupan su casilla en la superficie */
                    static const int spr[MPX_E_N] = { 0, S_BOMBA, S_DEPOSITO, S_DEPURADORA, S_ESTACION };
                    ui_rect_a(a, (SDL_Rect){ px, py, l, l }, 0xa7ad97u, 255);
                    poner(a, spr[ed], px + l / 2, py + l / 2);
                }
                if (ed != MPX_E_NADA && (sb & MPX_S_SUPERF) && !mp_ext_edificio_funciona(s, x * MP_WORLD_H + y)) {
                    ui_circulo(a, px + l - l / 5, py + l / 5, l / 7 + 2, 0x000000u, 140);      /* sin calle: no funciona */
                    ui_circulo(a, px + l - l / 5, py + l / 5, l / 7, C_MALO, 240);
                }
            }
        }
    }
    dibujar_vehiculos(a, vista, 0);
}

/* ------------------------------------------------------------------ */
/* D665: las líneas de transporte en el mapa                            */
/* ------------------------------------------------------------------ */

static const Uint32 k_colores_linea[16] = {
    0xe6433bu, 0x2f7fd8u, 0x3fae5au, 0xf2a93bu, 0x9b59d0u, 0x1fb5b5u, 0xe0679fu, 0x8c6d3fu,
    0xd4d93au, 0x5a6fe0u, 0xef7d32u, 0x48c09cu, 0xb94a4au, 0x6fa8dcu, 0xa3c94au, 0x7d7d8cu,
};

Uint32 mod_color_linea(int c)
{
    return k_colores_linea[c & 15];
}

int mod_parada_cerca(App *a, int modo, int tx, int ty, int *px, int *py)
{
    int dx, dy, mejor = 99;
    for (dx = -1; dx <= 1; dx++) {
        for (dy = -1; dy <= 1; dy++) {
            int d = abs(dx) + abs(dy);
            if (d < mejor && mp_ext_es_parada(a->sim, modo, tx + dx, ty + dy)) {
                mejor = d;
                *px = tx + dx;
                *py = ty + dy;
            }
        }
    }
    return mejor < 99;
}

/* D674b: la ruta de la línea va por la red (carretera, vía o túnel), casilla a casilla; nunca en recta entre paradas. */
static void ruta_linea(App *a, SDL_Rect vista, const MpxLinea *L, int grueso, Uint32 col, int alfa, int desp)
{
    int l = mapa_lado(a), i, ux = -1, uy = -1;

    for (i = 0; i < L->ruta_n; i++) {
        int x, y, px, py;
        if (L->ruta[i] == 0xffffu) { ux = -1; continue; }
        x = L->ruta[i] / MP_WORLD_H; y = L->ruta[i] % MP_WORLD_H;
        mapa_a_pantalla(a, vista, x, y, &px, &py);
        px += l / 2 + desp; py += l / 2 + desp;
        if (ux >= 0) {
            int qx, qy;
            mapa_a_pantalla(a, vista, ux, uy, &qx, &qy);
            qx += l / 2 + desp; qy += l / 2 + desp;
            ui_rect_a(a, (SDL_Rect){ (px < qx ? px : qx) - grueso / 2, (py < qy ? py : qy) - grueso / 2,
                                     abs(px - qx) + grueso, abs(py - qy) + grueso }, col, alfa);
        }
        ux = x; uy = y;
    }
}

static void lineas(App *a, SDL_Rect vista)
{
    MpExt *e = mp_ext(a->sim);
    int l, i, lado = mapa_lado(a), g = lado / 8 > 2 ? lado / 8 : 2;

    if (e == NULL || !(e->modulos & MPX_TRANSPORTE)) return;
    /* al elegir paradas: todas las del modo, con un anillo, para ver dónde tocar */
    if (a->linea_edit >= 0 && a->linea_edit < MPX_MAX_LINEAS && e->lineas[a->linea_edit].usada) {
        int modo = e->lineas[a->linea_edit].modo, k;
        for (k = 0; k < e->n_paradas[modo]; k++) {
            int px, py;
            mapa_a_pantalla(a, vista, e->paradas[modo][k].x, e->paradas[modo][k].y, &px, &py);
            ui_circulo(a, px + lado / 2, py + lado / 2, lado / 2, 0xffffffu, 70);
        }
    }
    for (l = 0; l < MPX_MAX_LINEAS; l++) {
        const MpxLinea *L = &e->lineas[l];
        int resalta = l == a->linea_edit || (a->ventana == VEN_TRANSPORTE && l == a->linea_sel);
        Uint32 col = mod_color_linea(L->color);
        if (!L->usada || L->n_paradas == 0) continue;
        if (!resalta && ((L->modo == MPX_METRO) != (a->subsuelo != 0))) continue;
        /* las líneas que comparten calle se desplazan un poco en diagonal (cada eje, un lado) para no taparse */
        ruta_linea(a, vista, L, resalta ? g + 2 : g, col, resalta ? 235 : (L->activa ? 150 : 70), ((l % 3) - 1) * g);
        for (i = 0; i < L->n_paradas; i++) {
            int px, py;
            mapa_a_pantalla(a, vista, L->px[i], L->py[i], &px, &py);
            ui_circulo(a, px + lado / 2, py + lado / 2, resalta ? lado / 4 + 3 : lado / 5 + 1, 0xffffffu, 255);
            ui_circulo(a, px + lado / 2, py + lado / 2, resalta ? lado / 4 : lado / 5, col, 255);
            if (resalta && lado >= 24) {
                char n[8];
                snprintf(n, sizeof(n), "%d", i + 1);
                ui_texto_c(a, a->f_xs, n, (SDL_Rect){ px, py + lado / 2 - 8, lado, 16 }, 0xffffffu);
            }
        }
    }
}

SDL_Rect mod_aviso_rect(App *a, SDL_Rect vista)
{
    int w = vista.w - 24 < 660 ? vista.w - 24 : 660;
    return (SDL_Rect){ vista.x + (vista.w - w) / 2, vista.y + 10, w, 50 };
}

void mod_editar_linea(App *a, SDL_Rect vista)
{
    MpExt *e = mp_ext(a->sim);
    const MpxLinea *L;
    SDL_Rect r;
    char b[160];
    int ventana = a->ventana;

    if (a->linea_edit < 0) return;
    if (e == NULL || a->linea_edit >= MPX_MAX_LINEAS || !e->lineas[a->linea_edit].usada) {
        a->linea_edit = -1;
        return;
    }
    L = &e->lineas[a->linea_edit];
    r = mod_aviso_rect(a, vista);
    ui_redondo(a, r, 10, 0x0b0e12u, 225);
    ui_redondo(a, (SDL_Rect){ r.x + 10, r.y + 13, 24, 24 }, 6, mod_color_linea(L->color), 255);
    snprintf(b, sizeof(b), TR("%s %d: toca las paradas para añadirlas o quitarlas (%d)"), mp_ext_nombre_modo(L->modo), L->numero,
             L->n_paradas);
    ui_texto(a, a->f_n, b, r.x + 44, r.y + 8, C_TEXTO);
    ui_texto(a, a->f_xs, L->n_paradas < 2 ? TR("Hacen falta dos paradas de la misma red") :
             (L->validas < L->n_paradas ? TR("Alguna parada no está en la misma red que la primera") : TR("En orden: la línea va de una a la siguiente")),
             r.x + 44, r.y + 30, L->validas < L->n_paradas ? C_AVISO : C_TENUE);
    a->bloquea = 0;
    if (ui_boton(a, (SDL_Rect){ r.x + r.w - 96, r.y + 8, 86, 34 }, TR("Hecho"), 1, NULL)) {
        a->linea_edit = -1;
        a->ventana = VEN_TRANSPORTE;
    }
    a->bloquea = ventana != VEN_NINGUNA;
}

static void subsuelo(App *a, SDL_Rect vista, int x0, int y0, int x1, int y1)
{
    MpSim *s = a->sim;
    MpExt *e = mp_ext(s);
    int x, y, l = mapa_lado(a), d;

    /* la superficie, en transparencia */
    ui_rect_a(a, vista, 0x0a0f15u, 200);
    for (x = x0; x <= x1; x++) {
        for (y = y0; y <= y1; y++) {
            uint8_t sb = mp_ext_sub(s, x, y);
            int px, py, ag = mp_ext_agua(s, x, y), ed = (sb & MPX_S_EDIF) >> MPX_S_EDIF_SH;
            mapa_a_pantalla(a, vista, x, y, &px, &py);
            if (ag == 2) ui_rect_a(a, (SDL_Rect){ px, py, l, l }, 0x2f86c9u, 46);
            if (l >= 24 && ((x + y) & 1) == 0 && sb == 0) ui_rect_a(a, (SDL_Rect){ px + l / 2, py + l / 2, 1, 1 }, 0x56606du, 255);
            if ((sb & MPX_S_TUNEL) && g_metro) {
                int mt = mascara(s, red_metro, x, y);
                poner(a, S_VIA_METRO + (mt ? mt : 10), px + l / 2, py + l / 2);
            } else if (sb & MPX_S_TUNEL) {
                int mt = mascara(s, red_metro, x, y);
                ui_rect_a(a, (SDL_Rect){ px + l / 2 - l * 3 / 10, py + l / 2 - l * 3 / 10, l * 3 / 5, l * 3 / 5 }, 0x262b33u, 255);
                for (d = 0; d < 4; d++) if (mt & (1 << d)) {
                    media_banda(a, px, py, l, d, 0.6f, 0, 0x262b33u, 255);
                    media_banda(a, px, py, l, d, 0.04f, -0.13f, 0x8d96a1u, 255);
                    media_banda(a, px, py, l, d, 0.04f, 0.13f, 0x8d96a1u, 255);
                }
            }
            if (red_agua(s, x, y) && ed == MPX_E_NADA) {
                int w, h;
                SDL_Texture *t = sprite(a, a->zoom, S_TUBO + mascara(s, red_agua, x, y), &w, &h);
                if (t != NULL) {
                    if (ag == 3) SDL_SetTextureColorMod(t, 120, 120, 130);      /* sin agua: apagada */
                    SDL_RenderCopy(a->ren, t, NULL, &(SDL_Rect){ px, py, l, l });
                    if (ag == 3) SDL_SetTextureColorMod(t, 255, 255, 255);
                } else {
                    for (d = 0; d < 4; d++) if (mascara(s, red_agua, x, y) & (1 << d))
                        media_banda(a, px, py, l, d, 0.3f, 0, ag == 3 ? 0x5c636bu : 0x9aa4aeu, 255);
                }
            }
            if (ed == MPX_E_ESTACION && g_metro) {
                /* andenes en el sentido de la vía: vertical si solo sigue al norte o al sur */
                int mt = mascara(s, red_metro, x, y);
                poner(a, (mt & 5) && !(mt & 10) ? S_ANDEN_V : S_ANDEN_H, px + l / 2, py + l / 2);
            } else if (ed != MPX_E_NADA) {
                static const int spr[MPX_E_N] = { 0, S_BOMBA, S_DEPOSITO, S_DEPURADORA, S_ESTACION };
                poner(a, spr[ed], px + l / 2, py + l / 2);
            }
            /* zona sin agua: una gota roja sobre su centro */
            if (e && (e->modulos & MPX_AGUA) && (s->map[x][y] & MP_ZONEBIT)) {
                int t = s->map[x][y] & MP_LOMASK;
                if (((t >= MP_RESBASE && t < MP_HOSPITAL) || (t >= MP_COMBASE && t < MP_PORTBASE)) &&
                    !e->zona_agua[x * MP_WORLD_H + y]) {
                    ui_circulo(a, px + l / 2, py + l / 2, l / 5 + 2, 0x000000u, 120);
                    ui_circulo(a, px + l / 2, py + l / 2, l / 5, C_MALO, 235);
                }
            }
        }
    }
    dibujar_vehiculos(a, vista, 1);
}

/* Edificios de servicio clásicos con el pixel art del mantenedor, encima del mapa (solo dibujo: la simulación no
 * cambia). Se busca el centro de cada edificio de 3x3 en lo visible, más un margen de una casilla. */
static void servicios(App *a, SDL_Rect vista, int x0, int y0, int x1, int y1)
{
    MpSim *s = a->sim;
    int x, y, l = mapa_lado(a);
    for (x = x0 > 0 ? x0 - 1 : 0; x <= x1 + 1 && x < MP_WORLD_W; x++) {
        for (y = y0 > 0 ? y0 - 1 : 0; y <= y1 + 1 && y < MP_WORLD_H; y++) {
            int t = s->map[x][y] & MP_LOMASK, id, px, py;
            if (t == MP_FIRESTATION) id = S_BOMBEROS;
            else if (t == MP_POLICESTATION) id = S_POLICIA;
            else if (t == MP_HOSPITAL) id = S_HOSPITAL;
            else continue;
            mapa_a_pantalla(a, vista, x, y, &px, &py);
            poner(a, id, px + l / 2, py + l / 2);
        }
    }
}

/* D666: los hoteles encima de su zona comercial (los vacíos o sin corriente, medio transparentes). */
static void hoteles(App *a, SDL_Rect vista, int x0, int y0, int x1, int y1)
{
    const MpExt *e = mp_ext(a->sim);
    int i, l = mapa_lado(a), w, h, px, py;

    if (e == NULL || !(e->modulos & MPX_TURISMO)) return;
    for (i = 0; i < e->n_hoteles; i++) {
        const MpxHotel *ho = &e->hoteles[i];
        /* D674: con la hoja de la educación, el hotel crece con la zona (plazas 20 + 30 por nivel): pequeño hasta el
         * nivel 2, mediano en el 3 y el 4, torre en el 5 */
        int nivel = ho->plazas > 0 ? (ho->plazas - 20) / 30 : 0;
        int id = g_edu == NULL || nivel <= 2 ? S_HOTEL : (nivel <= 4 ? S_HOTEL2 : S_HOTEL3);
        SDL_Texture *t;
        if (ho->x < x0 - 2 || ho->x > x1 + 2 || ho->y < y0 - 2 || ho->y > y1 + 2) continue;
        if ((t = sprite(a, a->zoom, id, &w, &h)) == NULL) continue;
        mapa_a_pantalla(a, vista, ho->x, ho->y, &px, &py);
        SDL_SetTextureAlphaMod(t, ho->plazas > 0 ? 255 : 150);
        SDL_RenderCopy(a->ren, t, NULL, &(SDL_Rect){ px + l / 2 - w / 2, py + l / 2 - h / 2, w, h });
        SDL_SetTextureAlphaMod(t, 255);
    }
}

/* D674: los edificios de la educación y los aparcamientos sobre sus casillas (los que no funcionan, medio
 * transparentes y con un punto rojo). */
static void edificios(App *a, SDL_Rect vista, int x0, int y0, int x1, int y1)
{
    const MpExt *e = mp_ext(a->sim);
    int i, l = mapa_lado(a), w, h, px, py;

    if (e == NULL || !(e->modulos & (MPX_EDUCACION | MPX_APARCAMIENTOS))) return;
    for (i = 0; i < e->n_edif; i++) {
        const MpxEdif *b = &e->edif[i];
        SDL_Texture *t;
        int ok = (b->estado & MPX_EDIF_FUNCIONA) != 0;
        if (b->x > x1 + 1 || b->y > y1 + 1 || b->x + 4 < x0 || b->y + 3 < y0) continue;
        if ((t = sprite(a, a->zoom, S_EDIF + b->tipo, &w, &h)) == NULL) continue;
        mapa_a_pantalla(a, vista, b->x, b->y, &px, &py);
        SDL_SetTextureAlphaMod(t, ok ? 255 : 150);
        SDL_RenderCopy(a->ren, t, NULL, &(SDL_Rect){ px, py, w, h });
        SDL_SetTextureAlphaMod(t, 255);
        if (!ok) ui_circulo(a, px + w / 2, py + h / 2, l / 4 < 3 ? 3 : l / 4, C_MALO, 235);
    }
}

/* D669: las centrales solares encima de sus nueve casillas. */
static void solares(App *a, SDL_Rect vista, int x0, int y0, int x1, int y1)
{
    const MpExt *e = mp_ext(a->sim);
    int i, l = mapa_lado(a), w, h, px, py;
    SDL_Texture *t;

    if (e == NULL || !(e->modulos & MPX_SOLAR) || e->n_solares == 0) return;
    t = sprite(a, a->zoom, S_SOLAR, &w, &h);
    if (t == NULL) return;
    for (i = 0; i < e->n_solares; i++) {
        const MpxSolar *so = &e->solares[i];
        if (so->x < x0 - 2 || so->x > x1 + 2 || so->y < y0 - 2 || so->y > y1 + 2) continue;
        mapa_a_pantalla(a, vista, so->x, so->y, &px, &py);
        SDL_RenderCopy(a->ren, t, NULL, &(SDL_Rect){ px + l / 2 - w / 2, py + l / 2 - h / 2, w, h });
    }
}

void mod_dibujar(App *a, SDL_Rect vista)
{
    int ox, oy, l = mapa_lado(a), x0, y0, x1, y1;

    mapa_origen(a, vista, &ox, &oy);
    x0 = ox / l - 1; y0 = oy / l - 1;
    x1 = (ox + vista.w) / l + 1; y1 = (oy + vista.h) / l + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= MP_WORLD_W) x1 = MP_WORLD_W - 1;
    if (y1 >= MP_WORLD_H) y1 = MP_WORLD_H - 1;
    if (a->moderno && g_hoja != NULL && !a->subsuelo) {
        SDL_RenderSetClipRect(a->ren, &vista);
        servicios(a, vista, x0, y0, x1, y1);
        SDL_RenderSetClipRect(a->ren, NULL);
    }
    if (a->sim->ext == NULL) {
        return;
    }
    mapa_origen(a, vista, &ox, &oy);
    x0 = ox / l - 1; y0 = oy / l - 1;
    x1 = (ox + vista.w) / l + 1; y1 = (oy + vista.h) / l + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 >= MP_WORLD_W) x1 = MP_WORLD_W - 1;
    if (y1 >= MP_WORLD_H) y1 = MP_WORLD_H - 1;
    SDL_RenderSetClipRect(a->ren, &vista);
    if (a->subsuelo) subsuelo(a, vista, x0, y0, x1, y1);
    else {
        superficie(a, vista, x0, y0, x1, y1);
        hoteles(a, vista, x0, y0, x1, y1);
        solares(a, vista, x0, y0, x1, y1);
        edificios(a, vista, x0, y0, x1, y1);          /* D674 */
    }
    lineas(a, vista);                       /* D665 */
    SDL_RenderSetClipRect(a->ren, NULL);
}

/* ------------------------------------------------------------------ */
/* Muestra para las pruebas y las capturas (--demo-modulos)             */
/* ------------------------------------------------------------------ */

/* D669: pone el edificio a r o menos de (x, y) y lo une a (x, y) con la herramienta `unir` (tubería o túnel). */
static int poner_cerca(MpSim *s, int tool, int x, int y, int r, int unir)
{
    int d, dx, dy;
    for (d = 0; d <= r; d++)
        for (dx = -d; dx <= d; dx++)
            for (dy = -d; dy <= d; dy++) {
                if (abs(dx) != d && abs(dy) != d) continue;
                if (mp_ext_herramienta(s, tool, x + dx, y + dy) == MP_TOOLRESULT_OK) {
                    if (unir && (dx || dy)) mp_ext_arrastrar(s, unir, x + dx, y + dy, x, y);
                    return 1;
                }
            }
    return 0;
}

static int fila_con_mas_carreteras(MpSim *s, int cx, int cy, int r, int evitar, int vertical)
{
    /* la fila (o columna) con el tramo continuo de calle más largo, para que las paradas queden en la misma red */
    int k, mejor = -1, n_mejor = 0, i;
    for (k = -r; k <= r; k++) {
        int c = (vertical ? cx : cy) + k, n = 0, larga = 0;
        if (evitar >= 0 && abs(c - evitar) < 4) continue;
        for (i = -r; i <= r; i++) {
            int x = vertical ? c : cx + i, y = vertical ? cy + i : c;
            n = mp_ext_es_carretera(s, x, y) ? n + 1 : 0;
            if (n > larga) larga = n;
        }
        if (larga > n_mejor || (larga == n_mejor && abs(k) < abs(mejor - (vertical ? cx : cy)))) {
            n_mejor = larga;
            mejor = c;
        }
    }
    return mejor;
}

void mod_demo(App *a, int cx, int cy)
{
    MpSim *s = a->sim;
    uint32_t m = mp_ext_modulos(s);
    int r = 16, i, x, y, f1, f2, c1, nb = 0;

    if (s->total_funds < 200000) mp_set_funds(s, 200000);
    f1 = fila_con_mas_carreteras(s, cx, cy, r, -1, 0);
    f2 = fila_con_mas_carreteras(s, cx, cy, r, f1, 0);
    c1 = fila_con_mas_carreteras(s, cx, cy, r, -1, 1);
    for (i = -r; i <= r; i++) {
        if (f1 >= 0 && (m & MPX_CARRETERAS) && mp_ext_es_carretera(s, cx + i, f1)) mp_ext_herramienta(s, i > 2 ? MPX_H_AUTOVIA : MPX_H_AVENIDA, cx + i, f1);   /* y al este, autovía */
        if (c1 >= 0 && (m & MPX_TRANSPORTE) && mp_ext_es_carretera(s, c1, cy + i) && ((i + r) % 5) == 0) {
            mp_ext_herramienta(s, MPX_H_PARADA_BUS, c1, cy + i);
        }
    }
    if (f2 >= 0 && (m & MPX_TRANSPORTE)) {
        /* el tranvía va por el tramo continuo de calle más largo de la fila: con huecos, cada trozo sería una red
         * distinta y las paradas no formarían línea */
        int ini = 0, lon = 0, a0 = -1, n = 0;
        for (i = -r; i <= r + 1; i++) {
            if (i <= r && mp_ext_es_carretera(s, cx + i, f2)) {
                if (n++ == 0) a0 = i;
            } else {
                if (n > lon) { lon = n; ini = a0; }
                n = 0;
            }
        }
        for (i = 0; i < lon; i++) {
            mp_ext_herramienta(s, MPX_H_TRANVIA, cx + ini + i, f2);
            if (i == 0 || i == lon - 1 || i % 6 == 3) mp_ext_herramienta(s, MPX_H_PARADA_TRANVIA, cx + ini + i, f2);
        }
    }
    for (x = cx - r; x <= cx + r; x++) {
        for (y = cy - r; y <= cy + r; y++) {
            if ((m & MPX_CONTROL) && mp_ext_es_carretera(s, x, y) && mp_ext_vecinas(s, x, y, NULL) >= 3) {
                mp_ext_herramienta(s, ((x + y) & 3) == 0 ? MPX_H_ROTONDA : MPX_H_SEMAFORO, x, y);
            }
            if ((m & MPX_TRANSPORTE) && mp_ext_es_carretera(s, x, y) && ((x * 7 + y * 3) % 11) == 0 && x != c1) {
                mp_ext_herramienta(s, MPX_H_PARADA_BUS, x, y);
            }
            if (m & MPX_AGUA) {
                if ((y - cy) % 3 == 0 || x == cx) mp_ext_herramienta(s, MPX_H_TUBERIA, x, y);
            }
        }
    }
    if (m & MPX_AGUA) {
        /* D669: los edificios ocupan su casilla arriba (libre y con calle al lado): se buscan cerca de la red */
        for (x = cx - r; x <= cx + r && nb < 6; x += 7) {
            if (mp_map_world_get(&s->power_grid_map, x, cy) && poner_cerca(s, MPX_H_BOMBA, x, cy, 3, MPX_H_TUBERIA)) nb++;
        }
        poner_cerca(s, MPX_H_DEPOSITO, cx, cy - 3, 4, MPX_H_TUBERIA);
        poner_cerca(s, MPX_H_DEPURADORA, cx, cy + 3, 4, MPX_H_TUBERIA);
        if (nb == 0 && poner_cerca(s, MPX_H_BOMBA, cx, cy, 8, MPX_H_TUBERIA)) nb++;
    }
    if (m & MPX_TRANSPORTE) {
        /* metro: una línea en L con estaciones cada 6 casillas (en la calle o en un solar con calle, unidas al túnel) */
        mp_ext_arrastrar(s, MPX_H_TUNEL, cx - r, cy + 1, cx + r, cy + 1);
        mp_ext_arrastrar(s, MPX_H_TUNEL, cx + 4, cy - r, cx + 4, cy + 1);
        for (i = -r; i <= r; i += 6) poner_cerca(s, MPX_H_ESTACION, cx + i, cy + 1, 2, MPX_H_TUNEL);
        poner_cerca(s, MPX_H_ESTACION, cx + 4, cy - r, 2, MPX_H_TUNEL);
    }
    if (m & MPX_SOLAR) {            /* D669: una central solar en el primer solar libre de 3x3 cerca del centro */
        int hecha = 0, d;
        for (d = 2; d < 40 && !hecha; d++)
            for (x = cx - d; x <= cx + d && !hecha; x++)
                for (y = cy - d; y <= cy + d && !hecha; y++)
                    if ((abs(x - cx) == d || abs(y - cy) == d) && mp_ext_herramienta(s, MPX_H_SOLAR, x, y) == MP_TOOLRESULT_OK) {
                        mp_tool_drag(s, MP_TOOL_WIRE, x + 2, y, x + 6, y);
                        hecha = 1;
                    }
    }
    mp_ext_fase(s, 11);
    /* D669: desde la D665 las líneas las crea el jugador; el escaparate las crea de sus paradas (las automáticas de la
     * ventana Transporte), o no habría viajes en autobús, tranvía ni metro */
    if (m & MPX_TRANSPORTE) mp_ext_lineas_automaticas(s);
    a->cam_x = a->tgt_x = (float)cx;
    a->cam_y = a->tgt_y = (f1 >= 0 && f2 >= 0) ? (float)(f1 + f2 + 2) / 2.0f : (float)cy;   /* que se vean las dos filas */
    printf("micropolis: demo de módulos en (%d,%d): avenida y=%d, tranvía y=%d, autobús x=%d, %d bombas\n", cx, cy, f1, f2,
           c1, nb);
}

/* D666: escaparate del turismo (--demo-turismo): si la ciudad no tiene hoteles, seis zonas comerciales repartidas pasan
 * a serlo; la cámara va al primero. */
void mod_demo_turismo(App *a)
{
    MpSim *s = a->sim;
    MpExt *e = mp_ext(s);
    int x, y, i, lejos;

    if (e == NULL || !(e->modulos & MPX_TURISMO)) return;
    if (e->n_hoteles > 0) x = MP_WORLD_W;       /* la ciudad ya tiene hoteles: solo se centra la cámara */
    else x = 2;
    for (; x < MP_WORLD_W - 2 && e->n_hoteles < 6; x++) {
        for (y = 2; y < MP_WORLD_H - 2 && e->n_hoteles < 6; y++) {
            MapValue v = s->map[x][y];
            int t = v & MP_LOMASK;
            if (!(v & MP_ZONEBIT) || t < MP_COMBASE || t > MP_COMLAST) continue;
            for (lejos = 1, i = 0; i < e->n_hoteles; i++) {
                if (abs(e->hoteles[i].x - x) + abs(e->hoteles[i].y - y) < 12) lejos = 0;
            }
            if (!lejos) continue;
            memset(&e->hoteles[e->n_hoteles], 0, sizeof(e->hoteles[0]));
            e->hoteles[e->n_hoteles].x = (int16_t)x;
            e->hoteles[e->n_hoteles].y = (int16_t)y;
            e->n_hoteles++;
        }
    }
    mp_ext_poner_tasa_hotel(s, 6);
    if ((e->modulos & MPX_IMPUESTOS) && e->tasa[0] + e->tasa[1] + e->tasa[2] == 0) {   /* ciudades con impuesto 0 */
        mp_ext_poner_tasa(s, MPX_SECTOR_RES, 6);
        mp_ext_poner_tasa(s, MPX_SECTOR_COM, 8);
        mp_ext_poner_tasa(s, MPX_SECTOR_IND, 10);
    }
    mp_ext_fase(s, 11);
    if (e->n_hoteles > 0) {
        a->cam_x = a->tgt_x = e->hoteles[0].x + 0.5f;
        a->cam_y = a->tgt_y = e->hoteles[0].y + 0.5f;
    }
}

/* D674: pone el edificio en el primer sitio libre (con calle al lado) a d0..d1 casillas de (cx, cy); 1 si lo puso. */
/* Para la demo: ¿hay corriente cerca del edificio que se pondría con el clic en (cx, cy)? Un centro de zona con
 * electricidad o una casilla de la red a dos casillas o menos de su huella; así el escaparate sale funcionando. El
 * aparcamiento no necesita corriente. */
static int luz_cerca(const MpSim *s, int tool, int cx, int cy)
{
    int w, h, x0, y0, x, y;
    if (tool == MPX_H_APARCAMIENTO) return 1;
    herr_medida(tool, &w, &h);
    x0 = cx - (w - 1) / 2;
    y0 = cy - (h - 1) / 2;
    for (x = x0 - 3; x < x0 + w + 3; x++)
        for (y = y0 - 3; y < y0 + h + 3; y++) {
            if (!mp_test_bounds(x, y)) continue;
            if ((s->map[x][y] & (MP_PWRBIT | MP_ZONEBIT)) == (MP_PWRBIT | MP_ZONEBIT)) return 1;
            if (mp_map_world_get(&s->power_grid_map, x, y)) return 1;
        }
    return 0;
}

static int poner_anillo(MpSim *s, int tool, int cx, int cy, int d0, int d1, int *ox, int *oy)
{
    int d, x, y;
    for (d = d0; d <= d1; d++)
        for (x = cx - d; x <= cx + d; x++)
            for (y = cy - d; y <= cy + d; y++)
                if ((abs(x - cx) == d || abs(y - cy) == d) && luz_cerca(s, tool, x, y) &&
                    mp_ext_herramienta(s, tool, x, y) == MP_TOOLRESULT_OK) {
                    if (ox) { *ox = x; *oy = y; }
                    return 1;
                }
    return 0;
}

/* D674: escaparate de la educación y los aparcamientos (--demo-educacion): la universidad en el primer sitio libre
 * cerca del centro de la vista, el resto alrededor y dos aparcamientos junto a comercios; la cámara va a la
 * universidad. */
void mod_demo_educacion(App *a)
{
    static const int tools[] = { MPX_H_INSTITUTO, MPX_H_COLEGIO, MPX_H_BIBLIOTECA, MPX_H_PISTAS, MPX_H_COLEGIO,
                                 MPX_H_PISTAS };
    MpSim *s = a->sim;
    uint32_t m = mp_ext_modulos(s);
    int cx = (int)a->cam_x, cy = (int)a->cam_y, ux = cx, uy = cy, n = 0, i, x, y, np = 0;

    if (s->total_funds < 100000) mp_set_funds(s, 100000);
    if (m & MPX_EDUCACION) {
        if (poner_anillo(s, MPX_H_UNIVERSIDAD, cx, cy, 0, 40, &ux, &uy)) n++;
        for (i = 0; i < (int)(sizeof(tools) / sizeof(tools[0])); i++) n += poner_anillo(s, tools[i], ux, uy, 2, 30, NULL, NULL);
    }
    if (m & MPX_APARCAMIENTOS) {
        for (x = ux - 20; x <= ux + 20 && np < 2; x++)
            for (y = uy - 15; y <= uy + 15 && np < 2; y++) {
                MapValue v;
                if (!mp_test_bounds(x, y)) continue;
                v = s->map[x][y];
                if ((v & MP_ZONEBIT) && (v & MP_LOMASK) >= MP_COMBASE && (v & MP_LOMASK) <= MP_COMLAST &&
                    mp_ext_edif_de(s, x, y) < 0 && poner_anillo(s, MPX_H_APARCAMIENTO, x, y, 2, 4, NULL, NULL)) {
                    np++;
                    x += 6;
                }
            }
    }
    mp_ext_fase(s, 11);
    a->cam_x = a->tgt_x = ux + 1.5f;
    a->cam_y = a->tgt_y = uy + 1.0f;
    printf("micropolis: demo de educacion en (%d,%d): %d edificios, %d aparcamientos\n", ux, uy, n, np);
}
