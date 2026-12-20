// SPDX-License-Identifier: GPL-3.0-or-later
// cadenas.cpp - conversiones de texto del port de OpenRCT2 al SaguiOS, en lugar de ICU (D671).
#include "sagui_orct.h"

namespace SaguiOrct
{
    // Añade a destino el punto de código cp en UTF-8.
    static void PorUtf8(std::string& destino, uint32_t cp)
    {
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            cp = 0xFFFD;
        if (cp < 0x80)
        {
            destino += static_cast<char>(cp);
        }
        else if (cp < 0x800)
        {
            destino += static_cast<char>(0xC0 | (cp >> 6));
            destino += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            destino += static_cast<char>(0xE0 | (cp >> 12));
            destino += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            destino += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else
        {
            destino += static_cast<char>(0xF0 | (cp >> 18));
            destino += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            destino += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            destino += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }

    // Lee un punto de código UTF-8 desde i (que avanza). Una secuencia mala da U+FFFD y avanza un byte.
    static uint32_t DeUtf8(std::string_view s, size_t& i)
    {
        auto b = static_cast<uint8_t>(s[i]);
        int resto;
        uint32_t cp;
        if (b < 0x80)
        {
            i++;
            return b;
        }
        if ((b & 0xE0) == 0xC0)
        {
            cp = b & 0x1F;
            resto = 1;
        }
        else if ((b & 0xF0) == 0xE0)
        {
            cp = b & 0x0F;
            resto = 2;
        }
        else if ((b & 0xF8) == 0xF0)
        {
            cp = b & 0x07;
            resto = 3;
        }
        else
        {
            i++;
            return 0xFFFD;
        }
        if (i + resto >= s.size())
        {
            i++;
            return 0xFFFD;
        }
        for (int k = 1; k <= resto; k++)
        {
            auto c = static_cast<uint8_t>(s[i + k]);
            if ((c & 0xC0) != 0x80)
            {
                i++;
                return 0xFFFD;
            }
            cp = (cp << 6) | (c & 0x3F);
        }
        i += 1 + resto;
        return cp;
    }

    std::string AmploParaUtf8(std::wstring_view origem)
    {
        std::string r;
        r.reserve(origem.size());
        for (auto c : origem)
            PorUtf8(r, static_cast<uint32_t>(c));
        return r;
    }

    std::string ParaLatin1(std::string_view origem)
    {
        std::string r;
        for (size_t i = 0; i < origem.size();)
        {
            uint32_t cp = DeUtf8(origem, i);
            if (cp < 0x100)
                r += static_cast<char>(cp);
            else if (cp == 0x2018 || cp == 0x2019 || cp == 0x201A)
                r += '\'';
            else if (cp == 0x201C || cp == 0x201D || cp == 0x201E)
                r += '"';
            else if (cp == 0x2013 || cp == 0x2014)
                r += '-';
            else if (cp == 0x2026)
                r += "...";
            else
                r += '?';
        }
        return r;
    }

    std::wstring Utf8ParaAmplo(std::string_view origem)
    {
        std::wstring r;
        for (size_t i = 0; i < origem.size();)
            r += static_cast<wchar_t>(DeUtf8(origem, i));
        return r;
    }

    // Windows-1252, de 0x80 a 0x9F (lo demás coincide con Latin-1). 0 = sin definir.
    static constexpr uint16_t kCp1252[32] = {
        0x20AC, 0,      0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
        0x2039, 0x0152, 0,      0x017D, 0,      0,      0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
        0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0,      0x017E, 0x0178,
    };

    std::string ParaUtf8(std::string_view origem, int paginaCodigos)
    {
        if (paginaCodigos == 65001)
            return std::string(origem);
        std::string r;
        r.reserve(origem.size());
        for (size_t i = 0; i < origem.size(); i++)
        {
            auto b = static_cast<uint8_t>(origem[i]);
            if (b < 0x80)
            {
                r += static_cast<char>(b);
            }
            else if (paginaCodigos == 1252)
            {
                uint32_t cp = b;
                if (b < 0xA0)
                    cp = kCp1252[b - 0x80] ? kCp1252[b - 0x80] : 0xFFFD;
                PorUtf8(r, cp);
            }
            else
            {
                // Páginas de dos bytes (932, 936, 949, 950): sin tablas; se salta el segundo byte.
                r += '?';
                if (i + 1 < origem.size())
                    i++;
            }
        }
        return r;
    }

    static uint32_t MaiusculaDe(uint32_t cp)
    {
        if (cp >= 'a' && cp <= 'z')
            return cp - 32;
        if ((cp >= 0xE0 && cp <= 0xFE && cp != 0xF7))
            return cp - 32;
        if (cp == 0xFF)
            return 0x178;
        // Latin Extended-A: pares mayúscula/minúscula alternos (salvo los huecos de siempre).
        if ((cp >= 0x100 && cp <= 0x137) || (cp >= 0x14A && cp <= 0x177))
            return (cp & 1) ? cp - 1 : cp;
        if ((cp >= 0x139 && cp <= 0x148) || (cp >= 0x179 && cp <= 0x17E))
            return (cp & 1) ? cp : cp - 1;
        return cp;
    }

    std::string Maiusculas(std::string_view origem)
    {
        std::string r;
        r.reserve(origem.size());
        for (size_t i = 0; i < origem.size();)
            PorUtf8(r, MaiusculaDe(DeUtf8(origem, i)));
        return r;
    }
} // namespace SaguiOrct

// Sin ICU no hay escritura de derecha a izquierda: el texto se queda como está (como en Windows sin FriBidi).
std::string FixRTL(std::string& input)
{
    return input;
}
