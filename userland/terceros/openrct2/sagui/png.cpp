// SPDX-License-Identifier: GPL-3.0-or-later
// png.cpp - lector y escritor de PNG del port de OpenRCT2 al SaguiOS, en lugar de libpng (D671).
//
// OpenRCT2 necesita los índices de la paleta tal cual (los objetos y los sprites de resources/ son PNG
// de 8 bits con la paleta del juego, y los índices llevan los colores intercambiables): por eso no
// sirven el decodificador de la libsagui ni stb_image, que pasan todo a RGB. Este lee lo que lee
// Imaging.cpp con libpng (PNG_TRANSFORM_STRIP_16 | PNG_TRANSFORM_PACKING y, con expandir32, además
// GRAY_TO_RGB | EXPAND) y escribe PNG de 8 bits con paleta o de 32 bits, con la zlib.
#include "sagui_orct.h"

#include <cstring>
#include <stdexcept>
#include <zlib.h>

namespace SaguiOrct
{
    static uint32_t Be32(const uint8_t* p)
    {
        return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | p[3];
    }

    static void Falha(const char* msg)
    {
        throw std::runtime_error(std::string("PNG: ") + msg);
    }

    static uint8_t Paeth(int a, int b, int c)
    {
        int p = a + b - c;
        int pa = p > a ? p - a : a - p;
        int pb = p > b ? p - b : b - p;
        int pc = p > c ? p - c : c - p;
        if (pa <= pb && pa <= pc)
            return static_cast<uint8_t>(a);
        if (pb <= pc)
            return static_cast<uint8_t>(b);
        return static_cast<uint8_t>(c);
    }

    // Quita los filtros de una imagen (o pasada de Adam7) de w x h, con bpp bytes por píxel
    // (redondeado a 1) y linha bytes por fila. dados: filas con su byte de filtro delante.
    static void Desfiltrar(uint8_t* dados, uint32_t h, size_t linha, size_t bpp)
    {
        std::vector<uint8_t> zero(linha, 0);
        uint8_t* anterior = zero.data();
        for (uint32_t y = 0; y < h; y++)
        {
            uint8_t* f = dados + y * (linha + 1);
            uint8_t tipo = f[0];
            uint8_t* l = f + 1;
            for (size_t x = 0; x < linha; x++)
            {
                int a = x >= bpp ? l[x - bpp] : 0;
                int b = anterior[x];
                int c = x >= bpp ? anterior[x - bpp] : 0;
                switch (tipo)
                {
                    case 0:
                        break;
                    case 1:
                        l[x] = static_cast<uint8_t>(l[x] + a);
                        break;
                    case 2:
                        l[x] = static_cast<uint8_t>(l[x] + b);
                        break;
                    case 3:
                        l[x] = static_cast<uint8_t>(l[x] + ((a + b) >> 1));
                        break;
                    case 4:
                        l[x] = static_cast<uint8_t>(l[x] + Paeth(a, b, c));
                        break;
                    default:
                        Falha("filtro desconocido");
                }
            }
            anterior = l;
        }
    }

    ImagemPng LerPng(std::istream& entrada, bool expandir32)
    {
        std::vector<uint8_t> f((std::istreambuf_iterator<char>(entrada)), std::istreambuf_iterator<char>());
        static const uint8_t kAssinatura[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
        if (f.size() < 8 || std::memcmp(f.data(), kAssinatura, 8) != 0)
            Falha("no es un PNG");

        uint32_t w = 0, h = 0;
        int prof = 0, tipo = 0, entrelacado = 0;
        uint8_t paleta[256][4];
        int nPaleta = 0;
        for (auto& e : paleta)
        {
            e[0] = e[1] = e[2] = 0;
            e[3] = 255;
        }
        bool temTrnsCor = false;
        uint16_t trnsCor[3] = { 0, 0, 0 };
        std::vector<uint8_t> idat;
        bool temIhdr = false;

        size_t pos = 8;
        while (pos + 12 <= f.size())
        {
            uint32_t len = Be32(&f[pos]);
            const uint8_t* t = &f[pos + 4];
            if (len > f.size() - pos - 12)
                Falha("trozo cortado");
            const uint8_t* d = &f[pos + 8];
            if (!std::memcmp(t, "IHDR", 4) && len >= 13)
            {
                w = Be32(d);
                h = Be32(d + 4);
                prof = d[8];
                tipo = d[9];
                entrelacado = d[12];
                temIhdr = true;
            }
            else if (!std::memcmp(t, "PLTE", 4))
            {
                nPaleta = static_cast<int>(len / 3);
                if (nPaleta > 256)
                    nPaleta = 256;
                for (int i = 0; i < nPaleta; i++)
                {
                    paleta[i][0] = d[i * 3];
                    paleta[i][1] = d[i * 3 + 1];
                    paleta[i][2] = d[i * 3 + 2];
                }
            }
            else if (!std::memcmp(t, "tRNS", 4))
            {
                if (tipo == 3)
                {
                    for (uint32_t i = 0; i < len && i < 256; i++)
                        paleta[i][3] = d[i];
                }
                else if (tipo == 0 && len >= 2)
                {
                    temTrnsCor = true;
                    trnsCor[0] = static_cast<uint16_t>((d[0] << 8) | d[1]);
                }
                else if (tipo == 2 && len >= 6)
                {
                    temTrnsCor = true;
                    for (int k = 0; k < 3; k++)
                        trnsCor[k] = static_cast<uint16_t>((d[k * 2] << 8) | d[k * 2 + 1]);
                }
            }
            else if (!std::memcmp(t, "IDAT", 4))
            {
                idat.insert(idat.end(), d, d + len);
            }
            else if (!std::memcmp(t, "IEND", 4))
            {
                break;
            }
            pos += 12 + len;
        }
        if (!temIhdr || w == 0 || h == 0 || w > 32768 || h > 32768)
            Falha("cabecera mala");

        int canais;
        switch (tipo)
        {
            case 0:
                canais = 1;
                break;
            case 2:
                canais = 3;
                break;
            case 3:
                canais = 1;
                break;
            case 4:
                canais = 2;
                break;
            case 6:
                canais = 4;
                break;
            default:
                Falha("tipo de color desconocido");
                return {};
        }
        if (prof != 1 && prof != 2 && prof != 4 && prof != 8 && prof != 16)
            Falha("profundidad de bits desconocida");

        // Las pasadas (una sin entrelazado; siete con Adam7).
        static const int kX0[7] = { 0, 4, 0, 2, 0, 1, 0 }, kY0[7] = { 0, 0, 4, 0, 2, 0, 1 };
        static const int kDx[7] = { 8, 8, 4, 4, 2, 2, 1 }, kDy[7] = { 8, 8, 8, 4, 4, 2, 2 };
        int nPassadas = entrelacado ? 7 : 1;
        size_t bitsPixel = static_cast<size_t>(canais) * prof;
        size_t bpp = (bitsPixel + 7) / 8;

        size_t total = 0;
        for (int p = 0; p < nPassadas; p++)
        {
            uint32_t pw = entrelacado ? (w - kX0[p] + kDx[p] - 1) / kDx[p] : w;
            uint32_t ph = entrelacado ? (h - kY0[p] + kDy[p] - 1) / kDy[p] : h;
            if (w <= static_cast<uint32_t>(kX0[p]) && entrelacado)
                pw = 0;
            if (h <= static_cast<uint32_t>(kY0[p]) && entrelacado)
                ph = 0;
            if (pw && ph)
                total += ph * ((pw * bitsPixel + 7) / 8 + 1);
        }
        std::vector<uint8_t> cru(total);
        {
            z_stream z{};
            if (inflateInit(&z) != Z_OK)
                Falha("zlib");
            z.next_in = idat.data();
            z.avail_in = static_cast<uInt>(idat.size());
            z.next_out = cru.data();
            z.avail_out = static_cast<uInt>(cru.size());
            int ret = inflate(&z, Z_FINISH);
            size_t saiu = cru.size() - z.avail_out;
            inflateEnd(&z);
            if ((ret != Z_STREAM_END && ret != Z_OK && ret != Z_BUF_ERROR) || saiu < cru.size())
                Falha("datos comprimidos malos");
        }

        // Muestras de 8 bits por canal (16 -> 8; 1, 2 y 4 -> un byte por muestra, como PACKING).
        // Para gris de menos de 8 bits con EXPAND, libpng escala a 0..255.
        auto amostra = [&](const uint8_t* linha, uint32_t x, int c, bool escalar) -> uint16_t {
            size_t idx = static_cast<size_t>(x) * canais + c;
            if (prof == 8)
                return linha[idx];
            if (prof == 16)
                return static_cast<uint16_t>((linha[idx * 2] << 8) | linha[idx * 2 + 1]);
            size_t bit = idx * prof;
            int v = (linha[bit / 8] >> (8 - prof - (bit % 8))) & ((1 << prof) - 1);
            if (escalar)
                v = v * 255 / ((1 << prof) - 1);
            return static_cast<uint16_t>(v);
        };

        ImagemPng img;
        img.largura = w;
        img.altura = h;
        bool saida32 = expandir32 || tipo == 2 || tipo == 6 || tipo == 4;
        // Como Imaging.cpp con libpng: la profundidad dice si se pidió expandir, no lo que trae el fichero.
        img.profundidade = expandir32 ? 32 : 8;
        img.pixels.assign(static_cast<size_t>(w) * h * (saida32 ? 4 : 1), 0);
        if (!expandir32 && tipo == 4)
            Falha("PNG must either have 8-bit paletted, or 24-bit/32-bit full colour data. ");

        size_t desl = 0;
        for (int p = 0; p < nPassadas; p++)
        {
            uint32_t x0 = entrelacado ? kX0[p] : 0, y0 = entrelacado ? kY0[p] : 0;
            uint32_t dx = entrelacado ? kDx[p] : 1, dy = entrelacado ? kDy[p] : 1;
            uint32_t pw = w > x0 ? (w - x0 + dx - 1) / dx : 0;
            uint32_t ph = h > y0 ? (h - y0 + dy - 1) / dy : 0;
            if (!pw || !ph)
                continue;
            size_t linha = (pw * bitsPixel + 7) / 8;
            uint8_t* base = cru.data() + desl;
            Desfiltrar(base, ph, linha, bpp);
            desl += ph * (linha + 1);
            for (uint32_t yy = 0; yy < ph; yy++)
            {
                const uint8_t* l = base + yy * (linha + 1) + 1;
                uint32_t y = y0 + yy * dy;
                for (uint32_t xx = 0; xx < pw; xx++)
                {
                    uint32_t x = x0 + xx * dx;
                    size_t o = static_cast<size_t>(y) * w + x;
                    auto a8 = [&](int c) -> uint8_t {
                        uint16_t v = amostra(l, xx, c, tipo == 0);
                        return static_cast<uint8_t>(prof == 16 ? v >> 8 : v);
                    };
                    if (!saida32)
                    {
                        // 8 bits: el índice de la paleta, o el gris.
                        img.pixels[o] = static_cast<uint8_t>(amostra(l, xx, 0, false) & 0xFF);
                        if (tipo == 0 && prof == 16)
                            img.pixels[o] = static_cast<uint8_t>(amostra(l, xx, 0, false) >> 8);
                        continue;
                    }
                    uint8_t* q = &img.pixels[o * 4];
                    switch (tipo)
                    {
                        case 0:
                        {
                            uint8_t g = a8(0);
                            q[0] = q[1] = q[2] = g;
                            q[3] = (temTrnsCor && amostra(l, xx, 0, false) == trnsCor[0]) ? 0 : 255;
                            break;
                        }
                        case 2:
                            q[0] = a8(0);
                            q[1] = a8(1);
                            q[2] = a8(2);
                            q[3] = (temTrnsCor && amostra(l, xx, 0, false) == trnsCor[0]
                                    && amostra(l, xx, 1, false) == trnsCor[1] && amostra(l, xx, 2, false) == trnsCor[2])
                                ? 0
                                : 255;
                            break;
                        case 3:
                        {
                            int i = amostra(l, xx, 0, false);
                            if (expandir32)
                            {
                                q[0] = paleta[i][0];
                                q[1] = paleta[i][1];
                                q[2] = paleta[i][2];
                                q[3] = paleta[i][3];
                            }
                            break;
                        }
                        case 4:
                        {
                            uint8_t g = a8(0);
                            q[0] = q[1] = q[2] = g;
                            q[3] = a8(1);
                            break;
                        }
                        case 6:
                            q[0] = a8(0);
                            q[1] = a8(1);
                            q[2] = a8(2);
                            q[3] = a8(3);
                            break;
                    }
                }
            }
        }
        (void)nPaleta;
        return img;
    }

    static uint32_t kCrc[256];
    static bool crcPronta = false;

    static uint32_t Crc(const uint8_t* d, size_t n, uint32_t c = 0xFFFFFFFFu)
    {
        if (!crcPronta)
        {
            for (uint32_t i = 0; i < 256; i++)
            {
                uint32_t v = i;
                for (int k = 0; k < 8; k++)
                    v = (v & 1) ? 0xEDB88320u ^ (v >> 1) : v >> 1;
                kCrc[i] = v;
            }
            crcPronta = true;
        }
        for (size_t i = 0; i < n; i++)
            c = kCrc[(c ^ d[i]) & 0xFF] ^ (c >> 8);
        return c;
    }

    static void Trozo(std::ostream& s, const char* tipo, const std::vector<uint8_t>& dados)
    {
        std::vector<uint8_t> t(4 + dados.size());
        std::memcpy(t.data(), tipo, 4);
        if (!dados.empty())
            std::memcpy(t.data() + 4, dados.data(), dados.size());
        uint32_t n = static_cast<uint32_t>(dados.size());
        uint8_t be[4] = { uint8_t(n >> 24), uint8_t(n >> 16), uint8_t(n >> 8), uint8_t(n) };
        s.write(reinterpret_cast<const char*>(be), 4);
        s.write(reinterpret_cast<const char*>(t.data()), static_cast<std::streamsize>(t.size()));
        uint32_t c = Crc(t.data(), t.size()) ^ 0xFFFFFFFFu;
        uint8_t cb[4] = { uint8_t(c >> 24), uint8_t(c >> 16), uint8_t(c >> 8), uint8_t(c) };
        s.write(reinterpret_cast<const char*>(cb), 4);
    }

    void EscreverPng(
        std::ostream& saida, uint32_t largura, uint32_t altura, uint32_t profundidade, const uint8_t* pixels, uint32_t passo,
        const uint8_t* paletaBgra, const char* programa)
    {
        static const uint8_t kAssinatura[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
        saida.write(reinterpret_cast<const char*>(kAssinatura), 8);
        std::vector<uint8_t> ihdr = { uint8_t(largura >> 24), uint8_t(largura >> 16), uint8_t(largura >> 8), uint8_t(largura),
                                      uint8_t(altura >> 24),  uint8_t(altura >> 16),  uint8_t(altura >> 8),  uint8_t(altura),
                                      8, uint8_t(profundidade == 8 ? 3 : 6), 0, 0, 0 };
        Trozo(saida, "IHDR", ihdr);
        if (profundidade == 8)
        {
            std::vector<uint8_t> plte(256 * 3);
            for (int i = 0; i < 256; i++)
            {
                plte[i * 3] = paletaBgra[i * 4 + 2];
                plte[i * 3 + 1] = paletaBgra[i * 4 + 1];
                plte[i * 3 + 2] = paletaBgra[i * 4];
            }
            Trozo(saida, "PLTE", plte);
            Trozo(saida, "tRNS", std::vector<uint8_t>{ 0 });
        }
        if (programa)
        {
            std::vector<uint8_t> texto(reinterpret_cast<const uint8_t*>("Software"), reinterpret_cast<const uint8_t*>("Software") + 9);
            texto.insert(texto.end(), programa, programa + std::strlen(programa));
            Trozo(saida, "tEXt", texto);
        }
        size_t linha = static_cast<size_t>(largura) * (profundidade == 8 ? 1 : 4);
        std::vector<uint8_t> cru((linha + 1) * altura);
        for (uint32_t y = 0; y < altura; y++)
        {
            cru[y * (linha + 1)] = 0;
            std::memcpy(&cru[y * (linha + 1) + 1], pixels + static_cast<size_t>(y) * passo, linha);
        }
        uLongf n = compressBound(static_cast<uLong>(cru.size()));
        std::vector<uint8_t> comp(n);
        if (compress2(comp.data(), &n, cru.data(), static_cast<uLong>(cru.size()), 6) != Z_OK)
            Falha("zlib al comprimir");
        comp.resize(n);
        Trozo(saida, "IDAT", comp);
        Trozo(saida, "IEND", {});
    }
} // namespace SaguiOrct
