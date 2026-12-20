// SPDX-License-Identifier: GPL-3.0-or-later
// sagui_orct.h - lo que el port de OpenRCT2 al SaguiOS pone en lugar de ICU, libpng y libzip (D671).
//
// Las funciones viven en userland/terceros/openrct2/sagui/*.cpp (código propio) y las llaman los
// parches de userland/terceros/openrct2/parches/ desde String.cpp, Imaging.cpp y Zip.cpp.
#pragma once

#include <cstdint>
#include <istream>
#include <ostream>
#include <string>
#include <string_view>
#include <vector>

namespace SaguiOrct
{
    // Cadenas (sustituyen a ICU). Los caracteres anchos son UTF-32 (wchar_t de 32 bits).
    std::string AmploParaUtf8(std::wstring_view origem);
    std::wstring Utf8ParaAmplo(std::string_view origem);
    // De una página de códigos de Windows a UTF-8: 1252 y UTF-8 de verdad; las asiáticas (932, 936,
    // 949, 950) solo en su parte ASCII (lo demás sale como «?»): no hay tablas en el SaguiOS.
    std::string ParaUtf8(std::string_view origem, int paginaCodigos);
    // Mayúsculas de ASCII, Latin-1 y Latin Extended-A (lo de las lenguas instaladas).
    std::string Maiusculas(std::string_view origem);
    // De UTF-8 a ISO-8859-1, el juego de caracteres de las ventanas del sistema (cuadros de mensaje de la SDL):
    // comillas y guiones tipográficos pasan a los de ASCII; lo demás que no cabe, a «?».
    std::string ParaLatin1(std::string_view origem);

    // PNG (sustituye a libpng). Lê como libpng con PNG_TRANSFORM_STRIP_16 | PNG_TRANSFORM_PACKING
    // y, si expandir32, además GRAY_TO_RGB | EXPAND: 8 bits con índices de paleta intactos o 32 bits RGBA.
    struct ImagemPng
    {
        uint32_t largura = 0;
        uint32_t altura = 0;
        uint32_t profundidade = 0; // 8 o 32
        std::vector<uint8_t> pixels;
    };
    ImagemPng LerPng(std::istream& entrada, bool expandir32);
    // Escribe 8 bits con paleta (paleta: 256 entradas BGRA, índice 0 transparente) o 32 bits RGBA.
    void EscreverPng(
        std::ostream& saida, uint32_t largura, uint32_t altura, uint32_t profundidade, const uint8_t* pixels, uint32_t passo,
        const uint8_t* paletaBgra, const char* programa);

    // Registro del sistema (la serie, como el AOEN_LOG): «[OPENRCT2] texto». Lo usan las pruebas (h671 saguios).
    void Registro(const char* formato, ...) __attribute__((format(printf, 1, 2)));

    // D682: la escala de la ventana (window_scale) por defecto para esta máquina: banco de pruebas de la CPU y tamaño de la
    // pantalla (sagui/escala.h). La usa Platform::GetDefaultScale cuando el config.ini no trae window_scale.
    float EscalaPorDefectoDeLaMaquina();

    // D682: ciclos del TSC que gasta cada fase de un fotograma (el registro «estado» los pasa a microsegundos por
    // fotograma): pintar = el motor dibuja en su búfer de 8 bits; conv = de la paleta a 32 bits; copiar = la SDL
    // amplía la textura al lienzo (SDL_RenderCopy); presentar = SDL_RenderPresent (lienzo a ventana y compositor).
    struct CiclosFotograma
    {
        uint64_t pintar = 0, conv = 0, copiar = 0, presentar = 0;
    };
    extern CiclosFotograma gCiclos;
    inline uint64_t Ciclos()
    {
        uint32_t lo, hi;
        __asm__ volatile("rdtsc" : "=a"(lo), "=d"(hi));
        return (uint64_t(hi) << 32) | lo;
    }
} // namespace SaguiOrct
