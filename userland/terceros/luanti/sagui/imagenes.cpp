// SPDX-License-Identifier: LGPL-2.1-or-later
// imagenes.cpp - PNG y JPEG de IrrlichtMt sin libpng ni libjpeg (D675): lee con stb_image (userland/terceros/stbimage,
// dominio público o MIT) y escribe PNG (las capturas) con la zlib. No hay escritor de JPEG: CNullDriver no lo registra y
// pedir una captura .jpg falla con el aviso normal de Irrlicht. Diferencia con libpng: no se aplica la gamma del fichero.
#include "IImageLoader.h"
#include "IImageWriter.h"
#include "IReadFile.h"
#include "IWriteFile.h"
#include "CImage.h"
#include "coreutil.h"
#include "os.h"
#include <cstring>
#include <string>
#include <vector>
#include <zlib.h>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_THREAD_LOCALS
#include "stb_image.h"

namespace video
{

class LectorStb : public IImageLoader
{
	bool m_png;
public:
	explicit LectorStb(bool png) : m_png(png) {}
	bool isALoadableFileExtension(const io::path &n) const override
	{
		return m_png ? core::hasFileExtension(n, "png") : core::hasFileExtension(n, "jpg", "jpeg");
	}
	bool isALoadableFileFormat(io::IReadFile *f) const override
	{
		u8 b[8];
		if (!f || f->read(b, 8) != 8)
			return false;
		return m_png ? !memcmp(b, "\x89PNG\r\n\x1a\n", 8) : (b[0] == 0xff && b[1] == 0xd8);
	}
	IImage *loadImage(io::IReadFile *f) const override
	{
		if (!f)
			return nullptr;
		f->seek(0);
		std::vector<u8> d(f->getSize());
		if (d.empty() || f->read(d.data(), d.size()) != d.size())
			return nullptr;
		int l, a, n;
		u8 *px = nullptr;
		if (stbi_info_from_memory(d.data(), d.size(), &l, &a, &n) && checkImageDimensions(l, a))
			px = stbi_load_from_memory(d.data(), d.size(), &l, &a, &n, 4);
		if (!px) {
			os::Printer::log(m_png ? "LOAD PNG: no se puede leer" : "LOAD JPG: no se puede leer", f->getFileName(), ELL_ERROR);
			return nullptr;
		}
		// Como la libpng: con alfa, A8R8G8B8; sin él (n impar), R8G8B8.
		IImage *im = new CImage((n & 1) ? ECF_R8G8B8 : ECF_A8R8G8B8, core::dimension2d<u32>(l, a));
		u8 *dst = static_cast<u8 *>(im->getData());
		const size_t total = (size_t)l * a;
		if (n & 1)
			for (size_t i = 0; i < total; i++)
				memcpy(dst + 3 * i, px + 4 * i, 3);
		else
			for (size_t i = 0; i < total; i++) {
				dst[4 * i] = px[4 * i + 2]; dst[4 * i + 1] = px[4 * i + 1];
				dst[4 * i + 2] = px[4 * i]; dst[4 * i + 3] = px[4 * i + 3];
			}
		stbi_image_free(px);
		return im;
	}
};

IImageLoader *createImageLoaderPNG() { return new LectorStb(true); }
IImageLoader *createImageLoaderJPG() { return new LectorStb(false); }

static void trozo(std::string &s, const char *tipo, const std::string &datos)
{
	auto u32be = [](u32 v) { char b[4] = {char(v >> 24), char(v >> 16), char(v >> 8), char(v)}; return std::string(b, 4); };
	std::string c = tipo + datos;
	s += u32be(datos.size()) + c + u32be(crc32(0, reinterpret_cast<const Bytef *>(c.data()), c.size()));
}

class EscritorPng : public IImageWriter
{
public:
	bool isAWriteableFileExtension(const io::path &n) const override { return core::hasFileExtension(n, "png"); }
	bool writeImage(io::IWriteFile *f, IImage *im, u32) const override
	{
		if (!f || !im)
			return false;
		const u32 l = im->getDimension().Width, a = im->getDimension().Height;
		std::string filas;
		filas.reserve((size_t)(l * 4 + 1) * a);
		for (u32 y = 0; y < a; y++) {
			filas += '\0';
			for (u32 x = 0; x < l; x++) {
				SColor c = im->getPixel(x, y);
				const char p[4] = {char(c.getRed()), char(c.getGreen()), char(c.getBlue()), char(c.getAlpha())};
				filas.append(p, 4);
			}
		}
		uLongf n = compressBound(filas.size());
		std::string z(n, '\0');
		if (compress2(reinterpret_cast<Bytef *>(&z[0]), &n, reinterpret_cast<const Bytef *>(filas.data()), filas.size(), 6) != Z_OK)
			return false;
		z.resize(n);
		const char cab[13] = {char(l >> 24), char(l >> 16), char(l >> 8), char(l), char(a >> 24), char(a >> 16), char(a >> 8),
			char(a), 8, 6, 0, 0, 0};
		std::string s("\x89PNG\r\n\x1a\n", 8);
		trozo(s, "IHDR", std::string(cab, 13));
		trozo(s, "IDAT", z);
		trozo(s, "IEND", "");
		return f->write(s.data(), s.size()) == s.size();
	}
};

IImageWriter *createImageWriterPNG() { return new EscritorPng; }

} // namespace video
