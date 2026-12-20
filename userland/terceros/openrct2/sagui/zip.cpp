// SPDX-License-Identifier: GPL-3.0-or-later
// zip.cpp - el IZipArchive de OpenRCT2 en el SaguiOS, sin libzip (D671).
//
// OpenRCT2 lee de zip los objetos (.parkobj), los paquetes de sonido y música (.parkap) y las
// secuencias del título (.parkseq), y solo escribe en zip al editar una secuencia del título.
// Lectura: el directorio central y los métodos 0 (guardado) y 8 (deflate, con la zlib).
// Escritura: el zip entero se carga en memoria, los cambios se hacen allí y al cerrar se vuelve
// a escribir (sin comprimir) en un fichero nuevo que sustituye al viejo.
#include <openrct2/core/IStream.hpp>
#include <openrct2/core/MemoryStream.h>
#include <openrct2/core/Zip.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <zlib.h>

using namespace OpenRCT2;

namespace
{
    uint16_t Le16(const uint8_t* p)
    {
        return static_cast<uint16_t>(p[0] | (p[1] << 8));
    }
    uint32_t Le32(const uint8_t* p)
    {
        return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
    }
    void PorLe16(std::vector<uint8_t>& v, uint16_t x)
    {
        v.push_back(static_cast<uint8_t>(x));
        v.push_back(static_cast<uint8_t>(x >> 8));
    }
    void PorLe32(std::vector<uint8_t>& v, uint32_t x)
    {
        for (int i = 0; i < 4; i++)
            v.push_back(static_cast<uint8_t>(x >> (8 * i)));
    }

    struct Entrada
    {
        std::string nome;
        uint16_t metodo = 0;
        uint32_t comprimido = 0;
        uint32_t tamanho = 0;
        uint32_t deslocamentoLocal = 0;
        bool carregada = false;            // dados ya descomprimidos (escritura o entrada nueva)
        std::vector<uint8_t> dados;
    };

    class ArquivoZip final : public IZipArchive
    {
        std::string _caminho;
        ZipAccess _acesso;
        std::vector<uint8_t> _ficheiro;
        std::vector<Entrada> _entradas;
        bool _mudado = false;

        void LerDiretorio()
        {
            const auto& f = _ficheiro;
            if (f.size() < 22)
                throw IOException("Unable to open zip file.");
            // El final del directorio central: la firma 0x06054b50 en los últimos 64 KB + 22 bytes.
            size_t fim = std::string::npos;
            size_t limite = f.size() > 65557 ? f.size() - 65557 : 0;
            for (size_t i = f.size() - 22 + 1; i-- > limite;)
            {
                if (Le32(&f[i]) == 0x06054b50)
                {
                    fim = i;
                    break;
                }
            }
            if (fim == std::string::npos)
                throw IOException("Unable to open zip file.");
            uint16_t n = Le16(&f[fim + 10]);
            uint32_t dir = Le32(&f[fim + 16]);
            size_t p = dir;
            for (uint16_t k = 0; k < n; k++)
            {
                if (p + 46 > f.size() || Le32(&f[p]) != 0x02014b50)
                    throw IOException("Corrupt zip file.");
                Entrada e;
                e.metodo = Le16(&f[p + 10]);
                e.comprimido = Le32(&f[p + 20]);
                e.tamanho = Le32(&f[p + 24]);
                uint16_t lNome = Le16(&f[p + 28]), lExtra = Le16(&f[p + 30]), lComent = Le16(&f[p + 32]);
                e.deslocamentoLocal = Le32(&f[p + 42]);
                if (p + 46 + lNome > f.size())
                    throw IOException("Corrupt zip file.");
                e.nome.assign(reinterpret_cast<const char*>(&f[p + 46]), lNome);
                p += 46 + lNome + lExtra + lComent;
                _entradas.push_back(std::move(e));
            }
        }

        std::vector<uint8_t> Descomprimir(const Entrada& e) const
        {
            if (e.carregada)
                return e.dados;
            const auto& f = _ficheiro;
            size_t l = e.deslocamentoLocal;
            if (l + 30 > f.size() || Le32(&f[l]) != 0x04034b50)
                throw IOException("Corrupt zip file.");
            size_t inicio = l + 30 + Le16(&f[l + 26]) + Le16(&f[l + 28]);
            if (inicio + e.comprimido > f.size())
                throw IOException("Corrupt zip file.");
            std::vector<uint8_t> r(e.tamanho);
            if (e.metodo == 0)
            {
                std::memcpy(r.data(), &f[inicio], std::min(e.comprimido, e.tamanho));
                return r;
            }
            if (e.metodo != 8)
                throw IOException("Unsupported zip compression method.");
            z_stream z{};
            if (inflateInit2(&z, -MAX_WBITS) != Z_OK)
                throw IOException("zlib");
            z.next_in = const_cast<Bytef*>(&f[inicio]);
            z.avail_in = e.comprimido;
            z.next_out = r.data();
            z.avail_out = e.tamanho;
            int ret = inflate(&z, Z_FINISH);
            size_t saiu = e.tamanho - z.avail_out;
            inflateEnd(&z);
            if ((ret != Z_STREAM_END && !(ret == Z_BUF_ERROR && saiu == e.tamanho)) || saiu != e.tamanho)
                throw IOException("Corrupt zip file.");
            return r;
        }

        void Gravar()
        {
            std::vector<uint8_t> s, dir;
            for (const auto& e : _entradas)
            {
                auto dados = Descomprimir(e);
                uint32_t crc = static_cast<uint32_t>(crc32(0, dados.data(), static_cast<uInt>(dados.size())));
                uint32_t local = static_cast<uint32_t>(s.size());
                // Cabecera local: versión 2.0, sin banderas, método 0, sin fecha.
                PorLe32(s, 0x04034b50);
                PorLe16(s, 20);
                PorLe16(s, 0);
                PorLe16(s, 0);
                PorLe32(s, 0);
                PorLe32(s, crc);
                PorLe32(s, static_cast<uint32_t>(dados.size()));
                PorLe32(s, static_cast<uint32_t>(dados.size()));
                PorLe16(s, static_cast<uint16_t>(e.nome.size()));
                PorLe16(s, 0);
                s.insert(s.end(), e.nome.begin(), e.nome.end());
                s.insert(s.end(), dados.begin(), dados.end());
                PorLe32(dir, 0x02014b50);
                PorLe16(dir, 20);
                PorLe16(dir, 20);
                PorLe16(dir, 0);
                PorLe16(dir, 0);
                PorLe32(dir, 0);
                PorLe32(dir, crc);
                PorLe32(dir, static_cast<uint32_t>(dados.size()));
                PorLe32(dir, static_cast<uint32_t>(dados.size()));
                PorLe16(dir, static_cast<uint16_t>(e.nome.size()));
                PorLe16(dir, 0);
                PorLe16(dir, 0);
                PorLe16(dir, 0);
                PorLe16(dir, 0);
                PorLe32(dir, 0);
                PorLe32(dir, local);
                dir.insert(dir.end(), e.nome.begin(), e.nome.end());
            }
            uint32_t inicioDir = static_cast<uint32_t>(s.size());
            s.insert(s.end(), dir.begin(), dir.end());
            PorLe32(s, 0x06054b50);
            PorLe16(s, 0);
            PorLe16(s, 0);
            PorLe16(s, static_cast<uint16_t>(_entradas.size()));
            PorLe16(s, static_cast<uint16_t>(_entradas.size()));
            PorLe32(s, static_cast<uint32_t>(dir.size()));
            PorLe32(s, inicioDir);
            PorLe16(s, 0);
            // Primero a un fichero nuevo y después se cambia por el viejo: un corte no deja un zip a medias.
            std::string novo = _caminho + ".novo";
            FILE* fp = std::fopen(novo.c_str(), "wb");
            if (fp == nullptr)
                return;
            bool bem = std::fwrite(s.data(), 1, s.size(), fp) == s.size();
            bem = (std::fclose(fp) == 0) && bem;
            if (bem)
                std::rename(novo.c_str(), _caminho.c_str());
            else
                std::remove(novo.c_str());
        }

    public:
        ArquivoZip(std::string_view caminho, ZipAccess acesso)
            : _caminho(caminho)
            , _acesso(acesso)
        {
            FILE* fp = std::fopen(_caminho.c_str(), "rb");
            if (fp == nullptr)
            {
                if (acesso == ZipAccess::write)
                    return; // zip nuevo (como ZIP_CREATE)
                throw IOException("Unable to open zip file.");
            }
            std::fseek(fp, 0, SEEK_END);
            long n = std::ftell(fp);
            std::fseek(fp, 0, SEEK_SET);
            if (n > 0)
            {
                _ficheiro.resize(static_cast<size_t>(n));
                if (std::fread(_ficheiro.data(), 1, _ficheiro.size(), fp) != _ficheiro.size())
                {
                    std::fclose(fp);
                    throw IOException("Unable to read zip file.");
                }
            }
            std::fclose(fp);
            LerDiretorio();
            if (acesso == ZipAccess::write)
            {
                for (auto& e : _entradas)
                {
                    e.dados = Descomprimir(e);
                    e.carregada = true;
                }
                _ficheiro.clear();
            }
        }

        ~ArquivoZip() override
        {
            if (_acesso == ZipAccess::write && _mudado)
            {
                try
                {
                    Gravar();
                }
                catch (...)
                {
                }
            }
        }

        size_t GetNumFiles() const override
        {
            return _entradas.size();
        }

        std::string GetFileName(size_t index) const override
        {
            return index < _entradas.size() ? _entradas[index].nome : std::string();
        }

        uint64_t GetFileSize(size_t index) const override
        {
            if (index >= _entradas.size())
                return 0;
            return _entradas[index].carregada ? _entradas[index].dados.size() : _entradas[index].tamanho;
        }

        std::vector<uint8_t> GetFileData(std::string_view path) const override
        {
            auto i = GetIndexFromPath(path);
            if (!i.has_value())
                return {};
            return Descomprimir(_entradas[*i]);
        }

        std::unique_ptr<IStream> GetFileStream(std::string_view path) const override
        {
            auto i = GetIndexFromPath(path);
            if (!i.has_value())
                return nullptr;
            return std::make_unique<MemoryStream>(Descomprimir(_entradas[*i]));
        }

        void SetFileData(std::string_view path, std::vector<uint8_t>&& data) override
        {
            auto i = GetIndexFromPath(path);
            if (i.has_value())
            {
                _entradas[*i].dados = std::move(data);
                _entradas[*i].carregada = true;
            }
            else
            {
                Entrada e;
                e.nome = std::string(path);
                e.dados = std::move(data);
                e.carregada = true;
                _entradas.push_back(std::move(e));
            }
            _mudado = true;
        }

        void DeleteFile(std::string_view path) override
        {
            auto i = GetIndexFromPath(path);
            if (i.has_value())
            {
                _entradas.erase(_entradas.begin() + static_cast<std::ptrdiff_t>(*i));
                _mudado = true;
            }
        }

        void RenameFile(std::string_view path, std::string_view newPath) override
        {
            auto i = GetIndexFromPath(path);
            if (i.has_value())
            {
                _entradas[*i].nome = std::string(newPath);
                _mudado = true;
            }
        }
    };
} // namespace

namespace OpenRCT2::Zip
{
    std::unique_ptr<IZipArchive> Open(std::string_view path, ZipAccess access)
    {
        return std::make_unique<ArquivoZip>(path, access);
    }

    std::unique_ptr<IZipArchive> TryOpen(std::string_view path, ZipAccess access)
    {
        try
        {
            return std::make_unique<ArquivoZip>(path, access);
        }
        catch (const std::exception&)
        {
        }
        return nullptr;
    }
} // namespace OpenRCT2::Zip
