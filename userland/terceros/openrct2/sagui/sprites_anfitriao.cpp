// SPDX-License-Identifier: GPL-3.0-or-later
// sprites_anfitriao.cpp - el «openrct2-cli sprite build» de OpenRCT2, solo eso, para el PC (D671).
//
// Los ficheros g2.dat, fonts.dat, palettes.dat y tracks.dat de OpenRCT2 se construyen al compilar desde
// los PNG y los JSON de resources/. Upstream lo hace el propio openrct2-cli; aquí el SaguiOS no puede
// ejecutar lo que compila, así que este programa del anfitrión enlaza solo lo necesario del motor
// (SpriteBuild.cpp, SpriteFile.cpp, ImageImporter.cpp, Imaging.cpp, Json, Path, String...) y el PNG
// propio (png.cpp), con el mismo resultado.
//
//   sprites-anfitriao SALIDA.dat sprites.json
#include <openrct2/Context.h>
#include <openrct2/command_line/sprite/SpriteCommands.h>
#include <openrct2/core/Imaging.h>
#include <openrct2/platform/Platform.h>

#include "sagui_orct.h"

#include <cstdarg>
#include <cstdio>
#include <sys/stat.h>

// En el PC no hay registro del sistema: los avisos del motor (Diagnostic.cpp) salen por stderr.
void SaguiOrct::Registro(const char* formato, ...)
{
    va_list ap;
    va_start(ap, formato);
    std::vfprintf(stderr, formato, ap);
    va_end(ap);
    std::fputc('\n', stderr);
}

// Lo poco de SpriteCommands.cpp y de la capa de plataforma que usa «sprite build» (sin arrastrar el motor).
namespace OpenRCT2::CommandLine::Sprite
{
    std::optional<Image> SpriteImageLoad(u8string_view path, ImageImportMeta meta)
    {
        try
        {
            return Imaging::ReadFromFile(path, meta.palette == Palette::keepIndices ? ImageFormat::png : ImageFormat::png32);
        }
        catch (const std::exception& e)
        {
            std::fprintf(stderr, "%s\n", e.what());
            return std::nullopt;
        }
    }
} // namespace OpenRCT2::CommandLine::Sprite

namespace OpenRCT2
{
    // Sin contexto: la consola escribe solo si lo hay (aquí, nunca: el resultado lo dice la salida).
    IContext* GetContext()
    {
        return nullptr;
    }
} // namespace OpenRCT2

namespace OpenRCT2::Platform
{
    bool ShouldIgnoreCase()
    {
        return false;
    }
    uint64_t GetLastModified(std::string_view path)
    {
        struct stat st;
        return stat(std::string(path).c_str(), &st) == 0 ? static_cast<uint64_t>(st.st_mtime) : 0;
    }
    uint64_t GetFileSize(std::string_view path)
    {
        struct stat st;
        return stat(std::string(path).c_str(), &st) == 0 ? static_cast<uint64_t>(st.st_size) : 0;
    }
    bool IsPathSeparator(char c)
    {
        return c == '/';
    }
    std::string ResolveCasing(std::string_view path, bool)
    {
        return std::string(path);
    }
    AssetCheckResult CheckAssetDirectoryExists(u8string_view)
    {
        return AssetCheckResult::notApplicable;
    }
    AssetCheckResult CheckAssetExists(u8string_view)
    {
        return AssetCheckResult::notApplicable;
    }
    AssetFileOpenResult OpenAssetFile(u8string_view)
    {
        return AssetFileOpenResult{ AssetCheckResult::notApplicable, nullptr, 0 };
    }
    void CloseAssetFile(AssetHandle)
    {
    }
    uint64_t GetAssetPosition(AssetHandle)
    {
        return 0;
    }
    void SeekAsset(AssetHandle, int64_t, StreamSeekOrigin)
    {
    }
    uint64_t ReadAsset(AssetHandle, void*, uint64_t)
    {
        return 0;
    }
    uint64_t TryReadAsset(AssetHandle, void*, uint64_t)
    {
        return 0;
    }
} // namespace OpenRCT2::Platform

int main(int argc, char** argv)
{
    if (argc != 3)
    {
        std::fprintf(stderr, "uso: %s SALIDA.dat sprites.json\n", argv[0]);
        return 2;
    }
    const char* args[] = { "build", argv[1], argv[2], "silent" };
    auto r = OpenRCT2::CommandLine::Sprite::build(args, 4, OpenRCT2::Drawing::ImportMode::standard);
    return r == OpenRCT2::CommandLine::ExitCode::ok ? 0 : 1;
}
