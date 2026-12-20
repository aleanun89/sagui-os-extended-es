/* iconos.c
 *
 * Micropolis para SaguiOS (D660) -- iconos vectoriales (ver iconos.h). Coordenadas en una rejilla de 32.
 */

#include "iconos.h"
#include "pintura.h"

#include <string.h>

static Lienzo L;
static float K;   /* lado / 32 */

#define B 0xffffffffu   /* blanco (iconos de interfaz) */

static void circ(float x, float y, float r, uint32_t c) { lz_circulo(&L, x * K, y * K, r * K, c); }
static void anillo(float x, float y, float r, float g, uint32_t c) { lz_anillo(&L, x * K, y * K, r * K, g * K, c); }
static void rect(float x0, float y0, float x1, float y1, float r, uint32_t c) { lz_rect(&L, x0 * K, y0 * K, x1 * K, y1 * K, r * K, c); }
static void marco(float x0, float y0, float x1, float y1, float r, float g, uint32_t c) { lz_marco(&L, x0 * K, y0 * K, x1 * K, y1 * K, r * K, g * K, c); }
static void linea(float x0, float y0, float x1, float y1, float g, uint32_t c) { lz_linea(&L, x0 * K, y0 * K, x1 * K, y1 * K, g * K, c); }
static void arco(float x, float y, float r, float a0, float a1, float g, uint32_t c) { lz_arco(&L, x * K, y * K, r * K, a0, a1, g * K, c); }
static void letra(char ch, float x, float y, float h, uint32_t c) { lz_letra(&L, ch, x * K, y * K, h * K, c); }

static void pol(const float *xy, int n, uint32_t c)
{
    float q[32];
    int i;
    for (i = 0; i < 2 * n && i < 32; i++) q[i] = xy[i] * K;
    lz_poligono(&L, q, n, c);
}

/* Sombra suave bajo los iconos de color. */
static void sombra_red(float x0, float y0, float x1, float y1, float r) { rect(x0 + 1, y0 + 1.5f, x1 + 1, y1 + 1.5f, r, 0x45000000u); }

static void insignia(uint32_t fondo, char ch)
{
    sombra_red(4, 4, 28, 28, 6);
    rect(4, 4, 28, 28, 6, fondo);
    rect(4, 4, 28, 16, 6, 0x22ffffffu);
    letra(ch, 16, 16, 13, 0xffffffffu);
}

static void arbol(float x, float y, float r, uint32_t c)
{
    rect(x - 1.2f, y, x + 1.2f, y + r + 3, 0.6f, 0xff7a5a3cu);
    circ(x + 0.8f, y + 1.2f, r, 0x40000000u);
    circ(x, y, r, c);
    circ(x - r * 0.3f, y - r * 0.3f, r * 0.45f, 0x30ffffffu);
}

void icono_pintar(int id, uint32_t *px, int lado)
{
    L.px = px; L.w = lado; L.h = lado;
    K = lado / 32.0f;
    memset(px, 0, (size_t)lado * lado * 4);

    switch (id) {
        case ICO_CONSULTA:
            linea(19, 19, 27, 27, 4.5f, 0xff8a6a3cu);
            circ(13.5f, 13.5f, 9.5f, 0xffdde9f2u);
            circ(13.5f, 13.5f, 7.0f, 0xff7fb3dcu);
            circ(11.5f, 11.0f, 2.6f, 0xb0ffffffu);
            break;
        case ICO_BULLDOZER:
            rect(3, 21, 23, 27, 3, 0xff2c3036u);
            circ(7, 24, 1.6f, 0xff8b939cu); circ(13, 24, 1.6f, 0xff8b939cu); circ(19, 24, 1.6f, 0xff8b939cu);
            rect(5, 12, 21, 21, 2, 0xffe7b43au);
            rect(8, 6, 17, 13, 2, 0xffe7b43au);
            rect(10, 8, 15, 12, 1, 0xff2a3a4cu);
            {
                static const float pala[] = { 22, 12, 29, 10, 29, 27, 24, 27 };
                pol(pala, 4, 0xffb7bec6u);
            }
            break;
        case ICO_RES: insignia(0xff3fa65bu, 'R'); break;
        case ICO_COM: insignia(0xff3d82cfu, 'C'); break;
        case ICO_IND: insignia(0xffd99a2eu, 'I'); break;
        case ICO_CARRETERA:
            sombra_red(9, 2, 23, 30, 2);
            rect(9, 2, 23, 30, 2, 0xff4a4f57u);
            rect(7, 2, 9, 30, 0, 0xffbab5a9u); rect(23, 2, 25, 30, 0, 0xffbab5a9u);
            rect(15, 4, 17, 10, 0.8f, 0xffe6dcb2u); rect(15, 13, 17, 19, 0.8f, 0xffe6dcb2u); rect(15, 22, 17, 28, 0.8f, 0xffe6dcb2u);
            break;
        case ICO_VIA: {
            int i;
            rect(8, 2, 24, 30, 2, 0xff8a8073u);
            for (i = 0; i < 6; i++) rect(7, 3.5f + i * 4.6f, 25, 5.8f + i * 4.6f, 0.8f, 0xff6b5644u);
            rect(11, 1, 13, 31, 0.6f, 0xffd6dce1u); rect(19, 1, 21, 31, 0.6f, 0xffd6dce1u);
            break;
        }
        case ICO_PUERTO:
            circ(16, 16, 14, 0xff2f6aa3u);
            anillo(16, 8, 2.6f, 1.8f, 0xffffffffu);
            linea(16, 10.5f, 16, 25, 2.2f, 0xffffffffu);
            linea(11, 14, 21, 14, 2.0f, 0xffffffffu);
            arco(16, 17, 8, 0.35f, 2.79f, 2.2f, 0xffffffffu);
            break;
        case ICO_AEROPUERTO: {
            static const float avion[] = { 16, 2, 18, 5, 18, 12, 29, 19, 29, 21, 18, 17, 18, 25, 22, 28, 22, 30, 16, 28,
                                            10, 30, 10, 28, 14, 25, 14, 17, 3, 21, 3, 19, 14, 12, 14, 5 };
            float s[36];
            int i;
            for (i = 0; i < 36; i += 2) { s[i] = avion[i] + 1; s[i + 1] = avion[i + 1] + 1.5f; }
            pol(s, 16, 0x45000000u);
            pol(avion, 16, 0xffe9eef3u);
            pol(avion, 4, 0xff6d9fcfu);
            break;
        }
        case ICO_CABLE: {
            static const float rayo[] = { 18, 2, 7, 18, 15, 18, 12, 30, 25, 12, 17, 12, 21, 2 };
            static const float rayo_s[] = { 19, 3.5f, 8, 19.5f, 16, 19.5f, 13, 31.5f, 26, 13.5f, 18, 13.5f, 22, 3.5f };
            pol(rayo_s, 7, 0x45000000u);
            pol(rayo, 7, 0xfff0c93au);
            break;
        }
        case ICO_CARBON:
            circ(23, 7, 3.4f, 0xc0c9ced4u); circ(27, 4, 2.6f, 0x90c9ced4u);
            sombra_red(3, 14, 29, 29, 1.5f);
            rect(19, 6, 24, 20, 1, 0xff8d6a52u);
            {
                static const float fab[] = { 3, 29, 3, 14, 10, 18, 10, 14, 17, 18, 17, 14, 29, 14, 29, 29 };
                pol(fab, 8, 0xffb9563fu);
            }
            rect(6, 22, 9, 25, 0.5f, 0xfff3d27au); rect(13, 22, 16, 25, 0.5f, 0xfff3d27au); rect(21, 22, 24, 25, 0.5f, 0xfff3d27au);
            break;
        case ICO_NUCLEAR: {
            static const float torre[] = { 7, 29, 9.5f, 18, 8, 7, 24, 7, 22.5f, 18, 25, 29 };
            circ(14, 5, 3.6f, 0xb0e9eef3u); circ(19, 3.5f, 3.0f, 0x90e9eef3u);
            sombra_red(7, 7, 25, 29, 2);
            pol(torre, 6, 0xffc9ced4u);
            rect(8, 7, 24, 9, 1, 0xffa7afb8u);
            circ(16, 21, 4.5f, 0xfff0c93au);
            circ(16, 21, 1.3f, 0xff2d3138u);
            arco(16, 21, 3.0f, -2.6f, -1.6f, 2.0f, 0xff2d3138u);
            arco(16, 21, 3.0f, -0.5f, 0.5f, 2.0f, 0xff2d3138u);
            arco(16, 21, 3.0f, 1.6f, 2.6f, 2.0f, 0xff2d3138u);
            break;
        }
        case ICO_POLICIA: {
            static const float esc[] = { 16, 2, 28, 6, 27, 17, 16, 30, 5, 17, 4, 6 };
            static const float esc_s[] = { 17, 3.5f, 29, 7.5f, 28, 18.5f, 17, 31.5f, 6, 18.5f, 5, 7.5f };
            pol(esc_s, 6, 0x45000000u);
            pol(esc, 6, 0xff3561b8u);
            {
                static const float est[] = { 16, 8, 17.8f, 13, 23, 13.2f, 18.9f, 16.4f, 20.4f, 21.6f, 16, 18.6f, 11.6f, 21.6f,
                                             13.1f, 16.4f, 9, 13.2f, 14.2f, 13 };
                pol(est, 10, 0xfff0c93au);
            }
            break;
        }
        case ICO_BOMBEROS: {
            static const float llama[] = { 16, 2, 22, 10, 26, 18, 24, 26, 16, 30, 8, 26, 6, 18, 10, 11, 12, 16, 14, 8 };
            static const float dentro[] = { 16, 14, 20, 20, 19.5f, 26, 16, 28, 12.5f, 26, 12, 21 };
            pol(llama, 10, 0xffe2553du);
            pol(dentro, 6, 0xfff3b23au);
            break;
        }
        case ICO_HOSPITAL:
            sombra_red(4, 4, 28, 28, 6);
            rect(4, 4, 28, 28, 6, 0xfff2f4f6u);
            rect(13, 8, 19, 24, 1, 0xffe0484au);
            rect(8, 13, 24, 19, 1, 0xffe0484au);
            break;
        case ICO_IGLESIA: {
            static const float tejado[] = { 4, 16, 16, 7, 28, 16 };
            sombra_red(6, 15, 26, 29, 1);
            rect(6, 15, 26, 29, 1, 0xffe8e0cfu);
            pol(tejado, 3, 0xff9a5b46u);
            linea(16, 1, 16, 8, 2.2f, 0xfff0c93au);
            linea(13, 3.5f, 19, 3.5f, 2.2f, 0xfff0c93au);
            rect(13.5f, 21, 18.5f, 29, 2.4f, 0xff7a5a3cu);
            break;
        }
        case ICO_ESTADIO:
            sombra_red(2, 6, 30, 26, 10);
            rect(2, 6, 30, 26, 10, 0xffb9bec5u);
            rect(6, 10, 26, 22, 6, 0xff4f9a4fu);
            linea(16, 10, 16, 22, 1.2f, 0xe0ffffffu);
            anillo(16, 16, 3, 1.2f, 0xe0ffffffu);
            break;
        case ICO_PARQUE:
            rect(3, 22, 29, 29, 3.5f, 0xff7cab5bu);
            arbol(16, 13, 9, 0xff4f9a45u);
            break;
        case ICO_ARBOLES:
            arbol(10, 14, 7.5f, 0xff3f7a3au);
            arbol(22, 11, 8, 0xff4f9a45u);
            arbol(17, 20, 6.5f, 0xff5aa04eu);
            break;

        /* ---- módulos de ampliación (D664) ---- */
        case ICO_AVENIDA:
            sombra_red(5, 2, 27, 30, 2);
            rect(5, 2, 27, 30, 2, 0xff4a4f57u);
            rect(3, 2, 5, 30, 0, 0xffbab5a9u); rect(27, 2, 29, 30, 0, 0xffbab5a9u);
            rect(14.5f, 2, 17.5f, 30, 1, 0xff5fa457u);
            rect(9.5f, 4, 11, 10, 0.6f, 0xffe6dcb2u); rect(9.5f, 14, 11, 20, 0.6f, 0xffe6dcb2u); rect(9.5f, 24, 11, 30, 0.6f, 0xffe6dcb2u);
            rect(21, 4, 22.5f, 10, 0.6f, 0xffe6dcb2u); rect(21, 14, 22.5f, 20, 0.6f, 0xffe6dcb2u); rect(21, 24, 22.5f, 30, 0.6f, 0xffe6dcb2u);
            break;
        case ICO_AUTOVIA:
            sombra_red(2, 2, 30, 30, 2);
            rect(2, 2, 30, 30, 2, 0xff353a42u);
            rect(3.5f, 2, 5, 30, 0, 0xfff0c93au); rect(27, 2, 28.5f, 30, 0, 0xfff0c93au);
            rect(15, 2, 17, 30, 0.5f, 0xffc2c8cfu);
            rect(9.5f, 4, 10.7f, 11, 0.5f, 0xffffffffu); rect(9.5f, 17, 10.7f, 24, 0.5f, 0xffffffffu);
            rect(21.3f, 8, 22.5f, 15, 0.5f, 0xffffffffu); rect(21.3f, 21, 22.5f, 28, 0.5f, 0xffffffffu);
            break;
        case ICO_SEMAFORO:
            rect(14.5f, 22, 17.5f, 31, 1, 0xff6b737cu);
            sombra_red(9, 1, 23, 24, 3);
            rect(9, 1, 23, 24, 3, 0xff2a2f36u);
            circ(16, 6.5f, 3.2f, 0xffe2553du); circ(16, 12.5f, 3.2f, 0xfff0c93au); circ(16, 18.5f, 3.2f, 0xff3fd08cu);
            break;
        case ICO_ROTONDA:
            circ(17, 17.5f, 13.5f, 0x45000000u);
            circ(16, 16, 13.5f, 0xff4a4f57u);
            circ(16, 16, 6.5f, 0xff5fa457u);
            anillo(16, 16, 10, 0.9f, 0xd0e6dcb2u);
            arco(16, 16, 10, -1.2f, 0.2f, 2.2f, 0xffffffffu);
            break;
        case ICO_PARADA_BUS:
            rect(14.5f, 20, 17.5f, 31, 1, 0xff6b737cu);
            sombra_red(4, 2, 28, 22, 5);
            rect(4, 2, 28, 22, 5, 0xff2f74c9u);
            rect(8.5f, 6, 23.5f, 17, 2.5f, 0xffffffffu);
            rect(10, 7.5f, 22, 11.5f, 1, 0xff2f74c9u);
            circ(11.5f, 17, 1.8f, 0xff2f74c9u); circ(20.5f, 17, 1.8f, 0xff2f74c9u);
            break;
        case ICO_TRANVIA:
            rect(6, 2, 26, 30, 2, 0xff4a4f57u);
            rect(10, 2, 12, 30, 0.5f, 0xffc9ced4u); rect(20, 2, 22, 30, 0.5f, 0xffc9ced4u);
            sombra_red(8, 6, 24, 26, 4);
            rect(8, 6, 24, 26, 4, 0xffd9503fu);
            rect(10.5f, 9, 21.5f, 14, 1.5f, 0xffcfe6f5u);
            rect(10.5f, 19, 21.5f, 23, 1.5f, 0xfff3e4c9u);
            linea(16, 6, 16, 1, 1.4f, 0xff2a2f36u);
            break;
        case ICO_PARADA_TRANVIA:
            rect(14.5f, 20, 17.5f, 31, 1, 0xff6b737cu);
            sombra_red(4, 2, 28, 22, 5);
            rect(4, 2, 28, 22, 5, 0xffd9503fu);
            rect(9.5f, 6.5f, 22.5f, 17.5f, 3, 0xffffffffu);
            rect(11.5f, 8.5f, 20.5f, 12, 1, 0xffd9503fu);
            linea(16, 6.5f, 16, 3, 1.2f, 0xffffffffu);
            break;
        case ICO_TUBERIA:
            sombra_red(2, 12, 30, 21, 2);
            rect(2, 12, 30, 21, 2, 0xff9aa4aeu);
            rect(2, 13, 30, 15.5f, 1, 0x55ffffffu);
            rect(8, 10, 12, 23, 1.2f, 0xff5c656eu); rect(20, 10, 24, 23, 1.2f, 0xff5c656eu);
            circ(16, 26.5f, 2.2f, 0xff4fb7e6u); circ(16, 6.5f, 2.2f, 0xff4fb7e6u);
            break;
        case ICO_BOMBA:
            sombra_red(3, 8, 29, 28, 3);
            rect(3, 8, 29, 28, 3, 0xff3e6f9eu);
            circ(16, 18, 7.5f, 0xff9fd3f0u);
            circ(16, 18, 2.2f, 0xff2a3a4cu);
            linea(16, 18, 21, 13.5f, 2.2f, 0xff2a3a4cu); linea(16, 18, 11, 22.5f, 2.2f, 0xff2a3a4cu);
            rect(12, 2, 20, 8, 1, 0xffa8324au);
            break;
        case ICO_DEPOSITO:
            circ(17, 17.5f, 13, 0x45000000u);
            circ(16, 16, 13, 0xffb9c3cdu);
            circ(16, 16, 10.5f, 0xff4fa3d8u);
            anillo(16, 16, 6, 1, 0x80ffffffu);
            circ(12.5f, 12, 2.5f, 0x90ffffffu);
            break;
        case ICO_DEPURADORA:
            sombra_red(2, 4, 30, 28, 3);
            rect(2, 4, 30, 28, 3, 0xffa6ad9au);
            circ(10, 16, 6.5f, 0xff3f8f7au); circ(22, 16, 6.5f, 0xff3f8f7au);
            linea(5, 16, 15, 16, 1.2f, 0xffd8e7c9u); linea(17, 16, 27, 16, 1.2f, 0xffd8e7c9u);
            circ(10, 16, 1.6f, 0xffe9eef3u); circ(22, 16, 1.6f, 0xffe9eef3u);
            break;
        case ICO_TUNEL:
            arco(16, 20, 12, -3.14159f, 0, 5, 0xff6b737cu);
            rect(4, 20, 9, 30, 0.5f, 0xff6b737cu); rect(23, 20, 28, 30, 0.5f, 0xff6b737cu);
            rect(9, 14, 23, 30, 1, 0xff1c2026u);
            rect(11, 22, 12.5f, 30, 0.3f, 0xffc9ced4u); rect(19.5f, 22, 21, 30, 0.3f, 0xffc9ced4u);
            break;
        case ICO_ESTACION:
            sombra_red(3, 3, 29, 29, 6);
            rect(3, 3, 29, 29, 6, 0xff22489au);
            linea(9, 23, 9, 9, 2.6f, 0xffffffffu); linea(9, 9, 16, 17, 2.6f, 0xffffffffu);
            linea(16, 17, 23, 9, 2.6f, 0xffffffffu); linea(23, 9, 23, 23, 2.6f, 0xffffffffu);
            break;
        case ICO_EST_TREN:      /* D665: el frente de un tren sobre la vía */
            rect(3, 27, 29, 29, 0.5f, 0xff6b737cu);
            linea(9, 31, 9, 26, 1.4f, 0xff6b737cu); linea(23, 31, 23, 26, 1.4f, 0xff6b737cu);
            sombra_red(6, 3, 26, 26, 6);
            rect(6, 3, 26, 26, 6, 0xff2f8a5au);
            rect(9, 7, 23, 15, 2, 0xffcfe6f5u);
            circ(11, 20.5f, 1.8f, 0xfff3d36au); circ(21, 20.5f, 1.8f, 0xfff3d36au);
            rect(13, 18.5f, 19, 22, 1, 0xff1f5e3eu);
            break;
        case ICO_HOTEL:         /* D666: un hotel con su letrero y una palmera */
            sombra_red(7, 4, 25, 30, 2);
            rect(7, 6, 25, 30, 2, 0xffd9825bu);
            rect(5, 4, 27, 8, 1.5f, 0xffa85a3cu);
            {
                int fx, fy;
                for (fy = 0; fy < 4; fy++)
                    for (fx = 0; fx < 3; fx++) rect(9.5f + fx * 5, 11 + fy * 4, 12.5f + fx * 5, 13.5f + fy * 4, 0.5f, 0xffcfe6f5u);
            }
            rect(13, 25, 19, 30, 1, 0xff5a3424u);
            rect(10, 0.5f, 22, 4.5f, 1.2f, 0xff2f74c9u);
            linea(13.5f, 1.5f, 13.5f, 3.5f, 1.1f, 0xffffffffu); linea(18.5f, 1.5f, 18.5f, 3.5f, 1.1f, 0xffffffffu);
            linea(13.5f, 2.5f, 18.5f, 2.5f, 1.1f, 0xffffffffu);
            linea(28.5f, 30, 28.5f, 19, 1.4f, 0xff8a6a3cu);
            circ(26.5f, 18.5f, 2.6f, 0xff3f9a4au); circ(30.5f, 18.5f, 2.6f, 0xff3f9a4au); circ(28.5f, 16.5f, 2.6f, 0xff56b35eu);
            break;
        case ICO_SOLAR:         /* D669: un panel solar inclinado con su rejilla y el sol */
            circ(25, 6, 4.2f, 0xfff3c43au);
            linea(25, 0.5f, 25, 1.8f, 1.2f, 0xfff3c43au); linea(30.5f, 6, 29.2f, 6, 1.2f, 0xfff3c43au);
            linea(29, 2, 28.1f, 2.9f, 1.2f, 0xfff3c43au);
            sombra_red(3, 12, 27, 30, 1.5f);
            {
                static const float panel[] = { 7, 12, 27, 12, 24, 28, 3, 28 };
                int i;
                pol(panel, 4, 0xff1f4f8au);
                for (i = 1; i < 4; i++) linea(7 - i * 1.0f, 12 + i * 4, 27 - i * 0.75f, 12 + i * 4, 0.8f, 0xff8fc3f0u);
                for (i = 1; i < 4; i++) linea(7 + i * 5, 12, 3 + i * 5.25f, 28, 0.8f, 0xff8fc3f0u);
            }
            rect(13, 28, 15, 31, 0.5f, 0xff6b737cu);
            break;
        case ICO_COLEGIO: {     /* D674: una escuela con su tejado, el reloj y la puerta */
            static const float frontis[] = { 10, 11, 16, 5, 22, 11 };
            sombra_red(3, 11, 29, 29, 1.5f);
            rect(3, 11, 29, 29, 1.5f, 0xffe9c98au);
            pol(frontis, 3, 0xffd9825bu);
            rect(3, 10, 29, 13, 1, 0xff9aa3adu);
            circ(16, 17, 3.2f, 0xfff2f4f6u);
            linea(16, 17, 16, 15, 0.9f, 0xff3a3f45u);
            linea(16, 17, 17.6f, 17, 0.9f, 0xff3a3f45u);
            rect(6, 16, 10, 20, 0.6f, 0xff3f74c9u); rect(22, 16, 26, 20, 0.6f, 0xff3f74c9u);
            rect(6, 23, 10, 27, 0.6f, 0xff3f74c9u); rect(22, 23, 26, 27, 0.6f, 0xff3f74c9u);
            rect(13.5f, 22.5f, 18.5f, 29, 1, 0xff7a5a3cu);
            break;
        }
        case ICO_INSTITUTO:     /* edificio de cuatro plantas con la entrada de cristal */
            sombra_red(4, 4, 28, 29, 1.5f);
            rect(4, 4, 28, 29, 1.5f, 0xffe4cf9fu);
            rect(4, 4, 28, 7, 1, 0xff9aa3adu);
            {
                int fx, fy;
                for (fy = 0; fy < 4; fy++)
                    for (fx = 0; fx < 4; fx++)
                        if (fx != 1 && fx != 2) rect(6.5f + fx * 5.5f, 9 + fy * 4.5f, 9.5f + fx * 5.5f, 11.5f + fy * 4.5f, 0.5f, 0xff3f74c9u);
            }
            rect(12.5f, 9, 19.5f, 29, 1, 0xff7fb6e6u);
            linea(16, 9, 16, 29, 0.8f, 0xffcfe6f5u);
            break;
        case ICO_UNIVERSIDAD: { /* birrete */
            static const float tabla[] = { 2, 12, 16, 6, 30, 12, 16, 18 };
            sombra_red(8, 14, 24, 25, 3);
            rect(8, 14, 24, 25, 4, 0xff2b3a55u);
            pol(tabla, 4, 0xff34476au);
            circ(16, 12, 1.6f, 0xfff2c14eu);
            linea(16, 12, 26, 15, 1.1f, 0xfff2c14eu);
            linea(26, 15, 26, 23, 1.1f, 0xfff2c14eu);
            circ(26, 24, 1.8f, 0xfff2c14eu);
            break;
        }
        case ICO_BIBLIOTECA:    /* libros en un estante */
            sombra_red(3, 26, 29, 29, 1);
            rect(3, 26, 29, 29, 1, 0xff8a6a3cu);
            rect(5, 8, 10, 26, 1, 0xffe2553du);
            rect(11, 5, 16, 26, 1, 0xff3f74c9u);
            rect(17, 10, 21, 26, 1, 0xff3f9a4au);
            {
                static const float inclinado[] = { 22, 11, 26, 9.5f, 30, 25, 26, 26 };
                pol(inclinado, 4, 0xfff2c14eu);
            }
            linea(6, 12, 9, 12, 0.9f, 0xfff2f4f6u); linea(12, 9, 15, 9, 0.9f, 0xfff2f4f6u);
            linea(18, 14, 20, 14, 0.9f, 0xfff2f4f6u);
            break;
        case ICO_PISTAS:        /* pista de baloncesto con el balón */
            sombra_red(2, 5, 30, 27, 2);
            rect(2, 5, 30, 27, 2, 0xff3aa6a0u);
            rect(4, 7, 28, 25, 1, 0xffe07a3fu);
            linea(16, 7, 16, 25, 1, 0xf0ffffffu);
            anillo(16, 16, 3.5f, 1, 0xf0ffffffu);
            anillo(4, 16, 5, 1, 0xf0ffffffu);
            anillo(28, 16, 5, 1, 0xf0ffffffu);
            circ(22, 11, 3.6f, 0xffe86a1cu);
            linea(18.6f, 11, 25.4f, 11, 0.7f, 0xff3a2a1au);
            linea(22, 7.6f, 22, 14.4f, 0.7f, 0xff3a2a1au);
            break;
        case ICO_APARCAMIENTO:  /* la señal azul con la «P» */
            insignia(0xff2f74c9u, 'P');
            break;
        case ICO_EXCAVAR:
            linea(8, 26, 22, 8, 3, 0xff8a6a3cu);
            {
                static const float pala[] = { 18, 4, 28, 2, 30, 6, 28, 14, 24, 12 };
                pol(pala, 5, 0xffb7bec6u);
            }
            rect(2, 24, 16, 30, 2, 0xff6b5644u);
            break;
        case ICO_QUITAR:
            rect(9, 2, 23, 30, 2, 0xff4a4f57u);
            circ(16, 16, 9, 0xffe85d55u);
            linea(11.5f, 11.5f, 20.5f, 20.5f, 2.6f, 0xffffffffu); linea(20.5f, 11.5f, 11.5f, 20.5f, 2.6f, 0xffffffffu);
            break;

        /* ---- interfaz (blanco) ---- */
        case ICO_NUEVA:
            marco(7, 3, 25, 29, 2.5f, 2.2f, B);
            linea(16, 10, 16, 22, 2.4f, B); linea(10, 16, 22, 16, 2.4f, B);
            break;
        case ICO_ABRIR: {
            static const float tapa[] = { 3, 27, 7, 14, 29, 14, 25, 27 };
            marco(3, 6, 25, 27, 2, 2.2f, B);
            rect(3, 6, 12, 10, 1.5f, B);
            pol(tapa, 4, B);
            break;
        }
        case ICO_GUARDAR:
            marco(4, 4, 28, 28, 3, 2.2f, B);
            rect(9, 4, 21, 12, 1, B);
            marco(9, 17, 23, 28, 1.5f, 2.0f, B);
            break;
        case ICO_ESCENARIOS: {
            static const float band[] = { 8, 4, 27, 8, 8, 16 };
            linea(7, 3, 7, 29, 2.6f, B);
            pol(band, 3, B);
            break;
        }
        case ICO_PRESUPUESTO:
            marco(2, 7, 30, 25, 3, 2.2f, B);
            anillo(16, 16, 5, 2.2f, B);
            circ(7, 16, 1.6f, B); circ(25, 16, 1.6f, B);
            break;
        case ICO_EVALUACION:
            rect(4, 17, 9, 28, 1.2f, B); rect(13.5f, 10, 18.5f, 28, 1.2f, B); rect(23, 4, 28, 28, 1.2f, B);
            break;
        case ICO_AYUDA:
            anillo(16, 16, 13, 2.4f, B);
            letra('?', 16, 16.5f, 14, B);
            break;
        case ICO_PAUSA:
            rect(9, 7, 14, 25, 1.5f, B); rect(18, 7, 23, 25, 1.5f, B);
            break;
        case ICO_PLAY1: {
            static const float t[] = { 11, 7, 24, 16, 11, 25 };
            pol(t, 3, B);
            break;
        }
        case ICO_PLAY2: {
            static const float t1[] = { 5, 8, 16, 16, 5, 24 }, t2[] = { 16, 8, 27, 16, 16, 24 };
            pol(t1, 3, B); pol(t2, 3, B);
            break;
        }
        case ICO_PLAY3: {
            static const float t1[] = { 1, 9, 10.5f, 16, 1, 23 }, t2[] = { 11, 9, 20.5f, 16, 11, 23 }, t3[] = { 21, 9, 30.5f, 16, 21, 23 };
            pol(t1, 3, B); pol(t2, 3, B); pol(t3, 3, B);
            break;
        }
        case ICO_CERRAR:
            linea(9, 9, 23, 23, 2.6f, B); linea(23, 9, 9, 23, 2.6f, B);
            break;
        case ICO_MONEDA:
            anillo(16, 16, 12, 2.4f, B);
            letra('$', 16, 16, 13, B);
            break;
        case ICO_PERSONAS:
            circ(12, 10, 4.5f, B);
            rect(4, 17, 20, 28, 6, B);
            circ(22, 11, 3.6f, 0xb0ffffffu);
            rect(19, 18, 29, 27, 5, 0xb0ffffffu);
            break;
        case ICO_CALENDARIO:
            marco(4, 6, 28, 28, 3, 2.2f, B);
            rect(4, 6, 28, 12, 3, B);
            rect(9, 3, 12, 9, 1, B); rect(20, 3, 23, 9, 1, B);
            rect(9, 16, 13, 19, 0.8f, B); rect(14.5f, 16, 18.5f, 19, 0.8f, B); rect(20, 16, 24, 19, 0.8f, B);
            rect(9, 21.5f, 13, 24.5f, 0.8f, B); rect(14.5f, 21.5f, 18.5f, 24.5f, 0.8f, B);
            break;
        case ICO_CAPAS: {
            static const float c1[] = { 16, 4, 29, 11, 16, 18, 3, 11 };
            pol(c1, 4, B);
            linea(4, 16, 16, 22.5f, 2.2f, B); linea(16, 22.5f, 28, 16, 2.2f, B);
            linea(4, 21.5f, 16, 28, 2.2f, B); linea(16, 28, 28, 21.5f, 2.2f, B);
            break;
        }
        case ICO_IZQ:
            linea(20, 7, 11, 16, 3, B); linea(11, 16, 20, 25, 3, B);
            break;
        case ICO_DER:
            linea(12, 7, 21, 16, 3, B); linea(21, 16, 12, 25, 3, B);
            break;
        case ICO_AVISO: {
            static const float tri[] = { 16, 3, 30, 28, 2, 28 };
            pol(tri, 3, B);
            rect(14.5f, 11, 17.5f, 20, 1.4f, 0xff000000u);
            circ(16, 24, 1.8f, 0xff000000u);
            break;
        }
        case ICO_INFO:
            circ(16, 16, 13, B);
            rect(14.3f, 13.5f, 17.7f, 24, 1.5f, 0xff000000u);
            circ(16, 9.5f, 2.1f, 0xff000000u);
            break;
        case ICO_MAS:
            linea(16, 6, 16, 26, 3, B); linea(6, 16, 26, 16, 3, B);
            break;
        case ICO_MENOS:
            linea(6, 16, 26, 16, 3, B);
            break;
        case ICO_LUPA_MAS:
        case ICO_LUPA_MENOS:
            anillo(13, 13, 8.5f, 2.6f, B);
            linea(19.5f, 19.5f, 27, 27, 3.4f, B);
            linea(9, 13, 17, 13, 2.2f, B);
            if (id == ICO_LUPA_MAS) linea(13, 9, 13, 17, 2.2f, B);
            break;
        case ICO_SUBSUELO: {
            static const float c1[] = { 16, 3, 29, 9, 16, 15, 3, 9 };
            pol(c1, 4, 0x70ffffffu);
            rect(5, 19, 27, 29, 2, B);
            linea(9, 24, 23, 24, 2.2f, 0xff000000u);
            break;
        }
        case ICO_SUPERFICIE: {
            static const float c1[] = { 16, 4, 29, 11, 16, 18, 3, 11 };
            pol(c1, 4, B);
            linea(4, 20, 16, 26.5f, 2.2f, 0x70ffffffu); linea(16, 26.5f, 28, 20, 2.2f, 0x70ffffffu);
            break;
        }
        case ICO_MARCA:
            linea(6, 17, 13, 24, 3.2f, B); linea(13, 24, 26, 9, 3.2f, B);
            break;
        case ICO_AJUSTES: {      /* engranaje: aro y ocho dientes */
            static const float d[8][2] = { { 1, 0 }, { .7071f, .7071f }, { 0, 1 }, { -.7071f, .7071f },
                                           { -1, 0 }, { -.7071f, -.7071f }, { 0, -1 }, { .7071f, -.7071f } };
            int k;
            anillo(16, 16, 8, 4.2f, B);
            for (k = 0; k < 8; k++) linea(16 + d[k][0] * 10, 16 + d[k][1] * 10, 16 + d[k][0] * 14, 16 + d[k][1] * 14, 4.2f, B);
            break;
        }
        case ICO_PANTALLA:       /* D674c: cuatro esquinas que se abren (pantalla completa) */
            linea(4, 4, 12, 4, 3, B); linea(4, 4, 4, 12, 3, B);
            linea(28, 4, 20, 4, 3, B); linea(28, 4, 28, 12, 3, B);
            linea(4, 28, 12, 28, 3, B); linea(4, 28, 4, 20, 3, B);
            linea(28, 28, 20, 28, 3, B); linea(28, 28, 28, 20, 3, B);
            break;
        default:
            break;
    }
}
